#!/bin/bash
# shellcheck disable=SC2016 # (the G'MIC expressions are in single quotes on purpose)
# Checks the local fixes of G'MIC, CImg and gmic-community bugs (patches/*.sh, gmic_hotfixes.gmic)
# with a G'MIC command-line interpreter built from the sources of the build (the patched CImg.h
# and gmic.cpp, and the build's standard library: the build's gmic_cli, see CMakeLists.txt).
# Usage: gmic_fix_tests.sh <gmic> <gmic_stdlib_community.h>
# GMIC_TIMEOUT=<command>: GNU timeout under another name (default timeout; e.g. gtimeout)
# Each check runs a repro of an openfx-gmic issue (or pull request) and compares its output with
# the expected one; each group names the upstream issue and the local fix that covers it, and goes
# away with the fix once an upstream release has it. The checks load the hot fixes that the
# plug-in applies to that standard library (hotfix_blocks.py). Fails if any check fails.
set -uo pipefail
# (absolute: the checks run in the work directory)
abspath() { case $1 in /*) printf '%s\n' "$1";; *) printf '%s\n' "$PWD/$1";; esac; }
GMIC=$(abspath "$1")
STDLIB=$2
TOP=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
python3 "$TOP/.github/workflows/hotfix_blocks.py" "$STDLIB" "$TOP/gmic_hotfixes.gmic" "$WORK/hotfixes.gmic" || exit 1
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
    "${GMIC_TIMEOUT:-timeout}" -s TERM "${CHECK_TIMEOUT:-300}" "$GMIC" -v -1 "${load[@]}" "$@" 2>&1) || rc=$?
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
# Map from Reference with "From File" (a reference of the layer's size, which the filter needs):
# the map's preview and "Available for Export!" (with the bug, "Unknown command or filename 'l[]{'",
# which G'MIC 4.1.0 no longer reads as 'l[]').
# GreycLab/gmic-community (upstream draft #333, not filed yet): the hot fix fx_rep_imgs2mapvals_preview
check 333 "Map from Reference from a file (fx_rep_imgs2mapvals_preview)" "~^1,64,64,4,.*Available for Export!" \
  64,64,1,3,'[x,y,x+y]*2' o ref.cimg rm 64,64,1,3,x _preview_area_width=64 _preview_area_height=64 \
  fx_rep_imgs2mapvals_preview '1,0,"ref.cimg","",1,0,0,0,0,".","output",0,"","",50,0,0,"","","","","","","0,0","","",0,0' \
  e '{$!},{w},{h},{s},${}'
# Premade Palette's Export Palette, in each format: the file is '<File Name>.<extension>', and the
# preview image is still there (with the bugs, '.gpl', '.txt' or '.pal', and no image).
# GreycLab/gmic-community (upstream draft #334, not filed yet): the hot fix
# fx_rep_premade_palette_preview
for ext in 0:gpl 1:txt 2:pal; do
  check 334 "Premade Palette's Export Palette, .${ext#*:} (fx_rep_premade_palette_preview)" "1,0,1,32,32" \
    32,32,1,3,128 fx_rep_premade_palette_preview 1,1,1,16,12,0,2,0,0,1,.,mypal,${ext%%:*},1,,,,1 \
    e "{isfile('mypal.${ext#*:}')},{isfile('.${ext#*:}')},{\$!},{w},{h}"
done
# Marquetry with a single piece (Piece Size 64 on a 64x64 image): finite values, not uniform (with
# the bug, NaN everywhere).
# GreycLab/gmic (upstream draft #335, not filed yet): the hot fix _fx_marquetry_render
check 335 "Marquetry with a single piece (_fx_marquetry_render)" "64,64,3,1,1" \
  64,64,1,3,'[x,y,x+y]*2' \
  fx_marquetry 64,10,3,12,1,255,255,255,0,0,30,8,50,8,50,40,0,30,1.5,30,18,10,10,2,40,0,30,20,80,10,50,60 \
  e '{w},{h},{s},{!isnan(is)&&!isinf(is)},{im<iM}'
exit $status
