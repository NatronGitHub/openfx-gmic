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
# https://github.com/GreycLab/CImg/issues/502 and its follow-up
# https://github.com/GreycLab/CImg/issues/508: patches/cimg-fusion-guards.sh
check 232 "fusion of '+' with an assignment on the right" "0,2,4,6" 4,1,1,1,"z=1+(y=x*2);y" e '{^}'
check 232 "fusion of '*' with an assignment on the right" "0,0.5,1,1.5" 4,1,1,1,"z=5*(y=x/2);y" e '{^}'
check 232 "fusion of '-' with an assignment on the right" "0,2,4,6" 4,1,1,1,"z=5-(y=x*2);y" e '{^}'
check 232 "fusion of '+' with an assignment on the left" "0,2,4,6" 4,1,1,1,"y=0;(y=x*2)+1;y" e '{^}'
check 232 "fusion of '/' with an assignment on the left" "0,0.5,1,1.5" 4,1,1,1,"z=(q=x/2)/3;q" e '{^}'
check 232 "fusions of temporaries still give the same values" "1,3,5,7" 4,1,1,1,"1+(x*2)" e '{^}'
# https://github.com/GreycLab/CImg/issues/511 ('(V) = expr') and
# https://github.com/GreycLab/CImg/issues/505 ('V = expr'): patches/cimg-vector-assign.sh
check 245 "'(V) = expr' keeps the source vector" "3" e '{A=[3,1,2];B=sort(A);(A)=B;size(B)}'
check 245 "'(V) = f(V)' with f() reading V" "2,1,4,3" e '{A=[1,2,3,4];B=[0,1,1,0];(A)=mul(A,B,2);A}'
check 245 "'V = expr' keeps the source vector" "3" e '{A=[3,1,2];B=sort(A);A=B;size(B)}'
check 245 "'V = f(V)' with f() reading V" "2,1,4,3" e '{A=[1,2,3,4];B=[0,1,1,0];A=mul(A,B,2);A}'
check 245 "'X = sort(X)' still sorts in place" "1,2,3" e '{A=[3,1,2];A=sort(A);A}'
# https://github.com/GreycLab/CImg/issues/512: patches/cimg-same-reuse.sh
check 246 "same() doesn't overwrite a live temporary" "1.8414709848078965" e '{a=1;sin(a)+same(vector36(a),vector36(a))}'
# a run() that re-allocates the image list of a fill/eval of an image: an error, not a write into
# the freed image (with the bug, the writes were lost: 7).
# https://github.com/GreycLab/gmic/issues/231: patches/cimg-run-realloc.sh
check 243 "eval[0] whose run() re-allocates the image list fails" "~re-allocated the image list" \
  100,100,1,1,7 local eval[0] "run('1x20');i(0,0)=3" e "no_error:{0,i(0,0)}" onfail e '${}' "done"
check 243 "fill whose run() re-allocates the image list fails" "~re-allocated the image list" \
  100,100,1,1,7 local f[0] ">x==5&&y==5?(run('1x20');i(0,0)=3);i" e "no_error:{0,i(0,0)}" onfail e '${}' "done"
check 243 "fill of a value-sequence-like formula whose run() re-allocates the image list fails" \
  "~re-allocated the image list" \
  100,100,1,1,7 local f[0] "1;run('1x20');3" e "no_error:{0,i(0,0)}" onfail e '${}' "done"
# the stdlib's arrange (Montage): its eval[...] runs run() for each tile, which re-allocates the
# list of 14 images (with the bug, the montage lost tiles)
check 243 "arrange of 14 images (the Montage filter) fails" "~re-allocated the image list" \
  repeat 14 "{" 8,8,1,3,'$>+1' "}" local arrange AH,0.5,0 e "no_error" onfail e '${}' "done"
check 243 "eval[0] whose run() doesn't change the image list still writes" "3" \
  100,100,1,1,7 eval[0] "run('a=1');i(0,0)=3" e '{0,i(0,0)}'
check 243 "eval without a selection may still re-allocate the image list" "41" \
  100,100 eval "for(k=0,k<40,++k,run('1x1'))" e '$!'

# filters of the standard library and of gmic-community (hot fixes, gmic_hotfixes.gmic)
# a constant hue of 90 degrees: more green than red (with the bug, a hue under 1 degree: red).
# https://github.com/GreycLab/gmic-community/issues/314: the hot fix _hcolor (the bug is only with
# CImg develop's precedence of '%'; the fix gives the same hues on 4.0.8)
check 234 "Hair Locks' hues (_hcolor)" "1" 64,64,1,3 _hcolor 90,0.9,0.5,0,1,1,1 s c e '{ia#1>ia#0}'
# https://github.com/GreycLab/gmic-community/issues/316: the hot fix fx_jpeg_preview (4.0.8;
# gmic-community master has the fix)
check 239 "JPEG Encoder's status" "{80}{21}{8}{8}{16}{16}{16}{16}{1}{1}_2{2}_2{3}_2{4}_2{5}_2{6}_2" \
  96,80,1,3,x fx_jpeg_preview 80,21,8,8,16,16,16,16,1,1,2,3,4,5,6 e '${}'
# https://github.com/GreycLab/gmic-community/issues/317: the hot fixes fx_tk_animateobject and
# iain_pixel_denoise_p
check 240 "Object Animation (fx_zoom)" "ok" \
  128,128,1,3,"[x*2,y*2,(x+y)]" 128,128,1,3 circle. 50%,50%,30,1,255 fx_tk_animateobject 0,0,0,0.5,0.5,400,2,0,0,0,0,0,1,0,1,1 e ok
check 240 "Pixel Denoise, Hybrid Median without parallel processing" "ok" \
  128,128,1,3,"[x*2,y*2,(x+y)]" noise 20 iain_pixel_denoise_p 1,1,11,0,0 e ok
# Mixer [PCA]'s status: one {...} group per value, no value without braces ('...{0}1{8,...').
# https://github.com/GreycLab/gmic/issues/230: the hot fix fx_mix_pca (4.0.8; develop has the fix)
check 242 "Mixer [PCA]'s status" '!~\}[-0-9.]+\{' \
  128,128,1,3,"[x*2,y*2,(x+y)]" fx_mix_pca 0,0,0,0,0,0,0,0,0,0,0,0,1,-1,0,0,50,50 e '${}'
# https://github.com/GreycLab/gmic-community/issues/318: the hot fixes gcd_boxfilter_local and
# gcd_boxfilter_local_hp
check 247 "gcd_boxfilter_local_hp with a 1-channel reference" "0" 64,64,1,3,x 64,64,1,1,5 gcd_boxfilter_local_hp.. . rm. e '{isnan(is)}'
check 247 "gcd_boxfilter_local with a 1-channel reference" "0" 64,64,1,3,x 64,64,1,1,5 gcd_boxfilter_local.. . rm. e '{isinf(is)||isnan(is)}'
# G'MIC 4.0.8 removed fx_warp_perspective, which the "Perspective - Param A" shape of three
# filters of sylvie_alexandre.gmic still calls, as here ("Unknown command" without the fix): the
# image must keep its size and be warped.
# https://github.com/GreycLab/gmic-community/issues/312: the hot fix fx_warp_perspective
check 98 "Perspective - Param A shape of three samj filters (fx_warp_perspective)" "64,64,3,1" \
  64,64,1,3,"x*4" +fx_warp_perspective 1.73,0,1,50,50,50,0,2 e '{w#1},{h#1},{s#1},{is#1!=is#0}'
# Heart Tone and Star Tone on an image smaller than one tile: a two-level halftone of the image's
# size, every pixel 0 or 255 ("Unknown command or filename '[-1]x0'" without the fixes).
# https://github.com/GreycLab/gmic-community/issues/305 (closed: upstream only disabled Halftone
# Shapes): the hot fixes iain_hearttone and star_tone
# (the last value: the number of pixels that are neither 0 nor 255)
two_levels='{w},{h},{s},{im},{iM},{n=0;for(k=0,k<wh,++k,n+=(i[k]!=0&&i[k]!=255));n}'
check 77 "Heart Tone on a 64x64 image (iain_hearttone)" "64,64,1,0,255,0" \
  64,64,1,3,"x*4" iain_hearttone 100,0 e "$two_levels"
check 77 "Star Tone on a 64x64 image (star_tone)" "64,64,1,0,255,0" \
  64,64,1,3,"x*4" star_tone 100 e "$two_levels"
# Colorize [Photographs] with two pairs of layers: Merge leaves one image per pair, Split two, and
# Split colorizes each pair on its own (with the bug, Merge fails with "Invalid selection '[2,3]'",
# and Split fails on pairs of different sizes, as it takes [1,2] for the second pair).
# https://github.com/GreycLab/gmic/issues/234: the hot fix fx_recolorize
check 290 "Colorize [Photographs], Merge with 4 layers (fx_recolorize)" "2" \
  repeat 4 64,64,1,3,'128+x' done fx_recolorize 2,0.2,0 e '$!'
check 290 "Colorize [Photographs], Split with pairs of different sizes (fx_recolorize)" "4,32,32" \
  64,64,1,3,x 64,64,1,3,[255,0,0] 32,32,1,3,y 32,32,1,3,[0,80,255] fx_recolorize 2,0.2,1 e '$!,{w#2},{w#3}'
# Upscale [Solver2x] on an image with a single vertical edge: twice its size, no NaN (with the
# bug: "Command 'gcd_solve_kernel': mask image is empty").
# https://github.com/GreycLab/gmic-community/issues/319: the hot fix gcd_upscale_solver2x
check 276 "Upscale [Solver2x] on a single vertical edge (gcd_upscale_solver2x)" "128,128,0" \
  64,64,1,3,'x<32?0:255' gcd_upscale_solver2x 4 e '{w},{h},{isnan(is)}'
# Samj Shapeprevalent Contours, Degradations and Test, and Illuminate 2D Shape, on an image smaller
# than their Surface/Area: quantize_area returns the image unchanged when no region reaches
# min_area (with the bug, it never returns: the timeout fails the check), merges a region along the
# bottom edge, which only touches a larger one above it (with the bug, it never returns too), and
# still merges a region that takes two passes (the top-left corner pixel only gets a merged
# neighbour in the second one).
# https://github.com/GreycLab/gmic/issues/235: the hot fix quantize_area
CHECK_TIMEOUT=60 check 325 \
  "Samj Shapeprevalent filters on an image smaller than their Surface/Area (quantize_area)" \
  "5,5,300" 5,5,1,1,'x+5*y' quantize_area 50 e '{w},{h},{is}'
CHECK_TIMEOUT=60 check 325 "quantize_area merges a region that only touches a larger one above it" \
  "0" 10,10,1,1,'y==9' quantize_area 20 e '{iM}'
CHECK_TIMEOUT=60 check 325 "quantize_area still merges a region that takes two passes" "0" \
  10,10,1,1,'x<2&&y<2' quantize_area 5 e '{iM}'
exit $status
