#!/bin/bash
# Runs openfx-gmic's Natron tests (see README.md): headless_*.py with NatronRenderer -t, test_*.py
# (GUI) with Natron --test.
# Usage: run_tests.sh [test.py ...]   (default: every headless_*.py and test_*.py of functional/ and
#        regression/; a test's .gmic and .json files are next to it)
# Environment:
#   NATRON_BIN_DIR       the directory of the Natron and NatronRenderer launchers (required)
#   GMIC_PLUGIN_DIR      the directory holding GMICn.ofx.bundle (required)
#   NATRON_TEST_PLUGINS  more plug-in directories (colon-separated), e.g. openfx-misc's, for its
#                        Constant generator (optional); OFX_PLUGIN_PATH is ignored: Natron gets only
#                        these and GMIC_PLUGIN_DIR (not its bundled plug-ins, the default OpenFX
#                        locations nor the user's Natron settings), and no other GMIC*.ofx.bundle
#                        may be found
#   NATRON_COMMIT        the Natron commit whose Tests/gui helpers are fetched (default RB-2.6)
#   NATRON_TEST_WRAPPER  a command to run Natron and NatronRenderer with, e.g. a debugger script (optional)
#   OUT                  the work directory (default ./natron-tests): logs, screenshots, caches
#   TEST_TIMEOUT         seconds per test (default 600)
#   NATRON_TESTS_NO_SKIP 1: a skipped test (exit status 77) is a failure, as in CI
# Exit status: 1 if a test failed, 77 if Natron is missing or every test was skipped, else 0.
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$PWD/natron-tests}
tmo=${TEST_TIMEOUT:-600}
natron=${NATRON_BIN_DIR:-}/Natron
renderer=${NATRON_BIN_DIR:-}/NatronRenderer
if [ -z "${NATRON_BIN_DIR:-}" ] || [ ! -x "$renderer" ]; then
  echo "SKIP: no NatronRenderer in NATRON_BIN_DIR (${NATRON_BIN_DIR:-unset})"
  exit 77
fi
bundle=$(cd "${GMIC_PLUGIN_DIR:-/nonexistent}" 2>/dev/null && echo GMIC*.ofx.bundle)
[ -n "${GMIC_PLUGIN_DIR:-}" ] && [ -d "$GMIC_PLUGIN_DIR/$bundle" ] || { echo "FAIL: not one GMICn.ofx.bundle in GMIC_PLUGIN_DIR (${GMIC_PLUGIN_DIR:-unset}): $bundle"; exit 1; }
no_skip=${NATRON_TESTS_NO_SKIP:-0}
plugin_path=$GMIC_PLUGIN_DIR${NATRON_TEST_PLUGINS:+:$NATRON_TEST_PLUGINS}
# another GMICn.ofx.bundle could be loaded instead of the one under test: in the other plug-in
# directories (Natron skips its bundled plug-ins and the default OpenFX locations, see
# natron_settings below)
IFS=: read -r -a others <<< "${NATRON_TEST_PLUGINS:-}"
for d in ${others[@]+"${others[@]}"}; do
  if [ -n "$d" ] && ls -d "$d"/GMIC*.ofx.bundle >/dev/null 2>&1; then
    echo "FAIL: $(ls -d "$d"/GMIC*.ofx.bundle) could be loaded instead of $GMIC_PLUGIN_DIR/$bundle"
    exit 1
  fi
done
# shellcheck disable=SC2206  # a command and its arguments
wrapper=(${NATRON_TEST_WRAPPER:-})
# Natron's default settings (--test implies --no-settings; NatronRenderer would read the user's, with
# their OpenFX plug-in paths), with its "Enable default OpenFX plugins location" preference off: no
# plug-ins from the default OpenFX locations (/usr/OFX/Plugins, /Library/OFX/Plugins or
# Common Files\OFX\Plugins, nor /usr/OFX/Natron, /usr/OFX/Nuke and their equivalents), which would
# change what the tests run with, or clutter their logs with load errors (#285); and its "Use
# bundled plug-ins" preference off: not the plug-ins bundled with Natron, e.g. another
# GMICn.ofx.bundle, in ../Plugins/OFX/Natron from the directory of the Natron binary with its
# symbolic links resolved (#298)
natron_settings=(--setting useStdOFXPluginsLocation=False --setting useBundledPlugins=False)

# the tests and Natron's helpers in one directory, which Natron puts on sys.path
scripts=$out/scripts
rm -rf "$scripts" && mkdir -p "$scripts" "$out/empty-natron-path" || exit 1
shopt -s nullglob
cases=("$here"/functional/*.py "$here"/functional/*.gmic "$here"/regression/*.py "$here"/regression/*.gmic)
shopt -u nullglob
cp "$here"/*.py "${cases[@]}" "$scripts/" || exit 1
for f in natrontest.py natronheadless.py; do
  curl -fsSL --retry 3 -o "$scripts/$f" \
    "https://raw.githubusercontent.com/NatronGitHub/Natron/${NATRON_COMMIT:-RB-2.6}/Tests/gui/$f" ||
    { echo "FAIL: cannot fetch Tests/gui/$f of Natron ${NATRON_COMMIT:-RB-2.6}"; exit 1; }
done

if [ $# = 0 ]; then
  shopt -s nullglob
  set -- "$here"/functional/headless_*.py "$here"/regression/headless_*.py \
    "$here"/functional/test_*.py "$here"/regression/test_*.py
  shopt -u nullglob
fi
gui_display=1
case "$(uname -s)" in
  Linux) [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ] || gui_display=0 ;;
esac
for t in "$@"; do
  [ -f "$t" ] || { echo "FAIL: no test $t (give the path of a test of functional/ or regression/)"; exit 1; }
done
pass=0 fail=0 skip=0 summary=""
for t in "$@"; do
  name=$(basename "$t" .py)
  dir=$(cd "$(dirname "$t")" && pwd)
  o=$out/$name
  rm -rf "$o" && mkdir -p "$o/home/.config/gmic"
  # no user filter file but the test's own (the user's would change the plug-ins)
  [ -f "$dir/$name.gmic" ] && cp "$dir/$name.gmic" "$o/home/.config/gmic/gmic_ofx.gmic"
  # and the test's G'MIC-Qt faves, if any
  [ -f "$dir/$name.json" ] && cp "$dir/$name.json" "$o/home/.config/gmic/gmic_qt_faves.json"
  # the OpenFX plug-in cache is in the disk cache: shared, except with a user filter file
  cache=$out/cache
  [ -f "$dir/$name.gmic" ] && cache=$o/cache
  start=$(date +%s)
  case "$name" in
    headless_*) cmd=("$renderer" --no-settings "${natron_settings[@]}" -t "$scripts/$name.py") ;;
    *)
      if [ $gui_display = 0 ] || [ ! -x "$natron" ]; then
        cmd=()
      else
        cmd=("$natron" "${natron_settings[@]}" --test "$scripts/$name.py")
      fi ;;
  esac
  if [ ${#cmd[@]} = 0 ]; then
    rc=77; echo "no display or no Natron GUI: skipped" > "$o/log.txt"
  else
    ( cd "$o" && unset XDG_CONFIG_HOME XDG_CACHE_HOME XDG_DATA_HOME GMIC_PATH && HOME="$o/home" OFX_PLUGIN_PATH="$plugin_path" NATRON_PLUGIN_PATH="$out/empty-natron-path" \
        NATRON_DISK_CACHE_PATH="$cache" GMIC_TEST_OUT="$o" NATRON_GUI_TESTS=1 NATRON_TEST_TIMEOUT="$tmo" \
        timeout -s TERM -k 60 $((tmo + 60)) ${wrapper[@]+"${wrapper[@]}"} "${cmd[@]}" < /dev/null > "$o/log.txt" 2>&1 )
    rc=$?
  fi
  case $rc in
    0) r=PASS; pass=$((pass + 1)) ;;
    77) if [ "$no_skip" = 1 ]; then r="FAIL (skipped, NATRON_TESTS_NO_SKIP=1)"; fail=$((fail + 1))
        else r=SKIP; skip=$((skip + 1)); fi ;;
    *) r="FAIL (exit status $rc)"; fail=$((fail + 1)) ;;
  esac
  line="$name: $r, $(($(date +%s) - start)) s"
  echo "$line"
  summary="$summary$line"$'\n'
  case $rc in
    0) ;;
    77) grep -m 3 "SKIP\|skip" "$o/log.txt" | sed 's/^/    /' ;;
    *) tail -n 40 "$o/log.txt" | sed 's/^/    /' ;;
  esac
done
echo "--- $pass passed, $fail failed, $skip skipped (logs and screenshots in $out)"
printf '%s' "$summary" > "$out/summary.txt"
[ $fail = 0 ] || exit 1
[ $pass -gt 0 ] || exit 77
exit 0
