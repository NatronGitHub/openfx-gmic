#!/bin/bash
# shellcheck disable=SC2016 # (the G'MIC expressions are in single quotes on purpose)
# Checks the local fixes of G'MIC, CImg and gmic-community bugs (patches/*.sh, gmic_hotfixes.gmic)
# with a G'MIC command-line interpreter built from the sources of the build (the patched CImg.h
# and gmic.cpp, and the build's standard library: fft_smoke.sh builds one).
# Usage: gmic_fix_tests.sh <gmic> <gmic_stdlib_community.h>
# Each check runs a repro of an openfx-gmic issue (or pull request) and compares its output with
# the expected one; each group names the upstream issue and the local fix that covers it, and goes
# away with the fix once an upstream release has it. The checks load the hot fixes that the
# plug-in applies to that standard library (hotfix_blocks.py). Fails if any check fails.
set -uo pipefail
# (absolute: the checks run in the work directory)
abspath() { case $1 in /*) printf '%s\n' "$1";; *) printf '%s\n' "$PWD/$1";; esac; }
GMIC=$(abspath "$1")
STDLIB=$2
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
python3 "$HERE/hotfix_blocks.py" "$STDLIB" "$HERE/../../gmic_hotfixes.gmic" "$WORK/hotfixes.gmic" || exit 1
load=(m "$WORK/hotfixes.gmic")
mkdir "$WORK/home"
status=0

# check <issue> <description> <expected output> <gmic arguments>...: gmic must succeed, and the
# last line of its output be <expected>, or, for '!~<regex>', be non-empty and not match the
# extended regular expression, or, for '~<regex>', match it
# (CHECK_TIMEOUT=<seconds> check ...: a shorter timeout than 300 s, for a check whose bug is a hang)
check() {
  local issue=$1 what=$2 expected=$3 out rc=0 ok=0
  shift 3
  # (HOME is $WORK/home, which has no G'MIC folder ($WORK/home/.config/gmic, or $WORK/home/gmic
  # without .config) and no user file ($WORK/home/.gmic): the interpreter would also load the
  # user's update<version>.gmic and ~/.gmic, whose newer filter definitions may hide a bug that a
  # hot fix covers)
  out=$(cd "$WORK" && env -u GMIC_PATH -u XDG_CONFIG_HOME HOME="$WORK/home" \
    timeout -s TERM "${CHECK_TIMEOUT:-300}" "$GMIC" -v -1 "${load[@]}" "$@" 2>&1) || rc=$?
  out=$(printf '%s\n' "$out" | tail -n 1)
  if [ $rc = 0 ]; then
    case $expected in
      '!~'*) [ -n "$out" ] && ! printf '%s\n' "$out" | grep -Eq -- "${expected#!~}" && ok=1;;
      '~'*) printf '%s\n' "$out" | grep -Eq -- "${expected#\~}" && ok=1;;
      *) [ "$out" = "$expected" ] && ok=1;;
    esac
  else
    out="$out (exit status $rc)"
  fi
  if [ $ok = 1 ]; then
    echo "OK   #$issue $what"
  else
    echo "FAIL #$issue $what: got '$out', expected '$expected'"
    status=1
  fi
}

# the math parser (CImg patches)
# a fill whose run() re-allocates the image list: G'MIC's error (with the bug, 'fill' read the
# freed image after it, and dropped the error on macOS: its writes were lost).
# https://github.com/GreycLab/gmic/issues/231: patches/cimg-run-realloc.sh
check 243 "fill whose run() re-allocates the image list fails" "~re-allocated the image list" \
  100,100,1,1,7 local f[0] ">x==5&&y==5?(run('1x20');i(0,0)=3);i" e "no_error:{0,i(0,0)}" onfail e '${}' "done"
check 243 "fill of a value-sequence-like formula whose run() re-allocates the image list fails" \
  "~re-allocated the image list" \
  100,100,1,1,7 local f[0] "1;run('1x20');3" e "no_error:{0,i(0,0)}" onfail e '${}' "done"

# filters of the standard library and of gmic-community (hot fixes, gmic_hotfixes.gmic)
# Thin Edges' command, which G'MIC 4.1.0 removed and three community filters still call (CeKoaSa 001
# and 002, Photoillustration): the thin edge of a step, a 2-pixel dark line on white, as with G'MIC
# 4.0.8 (with the bug, "Unknown command or filename 'fx_thin_edges'").
# G'MIC 4.1.0 (not reported upstream yet): the hot fix fx_thin_edges
check 329 "Thin Edges' command, called by three community filters (fx_thin_edges)" "64,64,1,0,255,128" \
  64,64,1,1,'x<32?0:255' fx_thin_edges 0,15,0 e '{w},{h},{s},{im},{iM},{wh-is/255}'
exit $status
