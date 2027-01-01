#!/bin/bash
# shellcheck disable=SC2016 # (the G'MIC expressions are in single quotes on purpose)
# Checks the local fixes of G'MIC, CImg and gmic-community bugs (patches/*.sh, gmic_hotfixes.gmic)
# with a G'MIC command-line interpreter built from the sources of the build (the patched CImg.h
# and gmic.cpp, and the build's standard library: the build's gmic_cli, see CMakeLists.txt).
# Usage: gmic_fix_tests.sh <gmic> <gmic_stdlib_community.h>
# GMIC_TIMEOUT=<command>: GNU timeout under another name (default timeout; e.g. gtimeout)
# GMIC_PYTHON=<command>: Python 3 (default python3)
# GMIC_EXPECT_OPENMP=1: <gmic> was built with OpenMP (CMakeLists.txt sets it from OFX_USE_OPENMP):
# a probe that finds no OpenMP fails (#441), instead of skipping the threads_check groups
# On Windows (bash of Git for Windows or MSYS2), <gmic> may be a Windows path (C:/...), and G'MIC's
# output has CRLF line ends, which the checks drop.
# Each check runs a repro of an openfx-gmic issue (or of the upstream issue, when there is no
# openfx-gmic one) and compares its output with the expected one; each group names the upstream
# issue and the local fix that covers it, and goes away with the fix once an upstream release has
# it. The checks load the hot fixes that the plug-in applies to that standard library
# (hotfix_blocks.py). Fails if any check fails.
set -uo pipefail
# (absolute: the checks run in the work directory)
abspath() { case $1 in /*|[A-Za-z]:[/\\]*) printf '%s\n' "$1";; *) printf '%s\n' "$PWD/$1";; esac; }
GMIC=$(abspath "$1")
STDLIB=$2
TOP=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
"${GMIC_PYTHON:-python3}" "$TOP/.github/workflows/hotfix_blocks.py" "$STDLIB" "$TOP/gmic_hotfixes.gmic" "$WORK/hotfixes.gmic" || exit 1
load=(m "$WORK/hotfixes.gmic")
mkdir "$WORK/home"
# (on Windows, G'MIC's folder is in APPDATA and its user file in USERPROFILE, not in HOME: both are
# that folder too, as a Windows path for G'MIC, a native program)
appdata=$WORK/home
if command -v cygpath > /dev/null 2>&1; then appdata=$(cygpath -m "$appdata"); fi
status=0

# check <issue> <description> <expected output> <gmic arguments>...: <issue> is '#<n>' (an
# openfx-gmic issue) or <repository>#<n> (an upstream one); gmic must succeed, and the
# last line of its output be <expected>, or, for '!~<regex>', be non-empty and not match the
# extended regular expression, or, for '~<regex>', match it
# (CHECK_TIMEOUT=<seconds> check ...: a shorter timeout than 300 s, for a check whose bug is a hang)
check() {
  local issue=$1 what=$2 expected=$3 out rc=0 ok=0
  shift 3
  # (HOME is $WORK/home, which has no G'MIC folder ($WORK/home/.config/gmic, or $WORK/home/gmic
  # without .config) and no user file ($WORK/home/.gmic): the interpreter would also load the
  # user's update<version>.gmic and ~/.gmic, whose newer filter definitions may hide a bug that a
  # hot fix covers; on Windows, the same in APPDATA and USERPROFILE)
  out=$(cd "$WORK" && env -u GMIC_PATH -u XDG_CONFIG_HOME HOME="$WORK/home" APPDATA="$appdata" USERPROFILE="$appdata" \
    "${GMIC_TIMEOUT:-timeout}" -s TERM "${CHECK_TIMEOUT:-300}" "$GMIC" -v -1 "${load[@]}" "$@" 2>&1) || rc=$?
  out=$(printf '%s\n' "$out" | tr -d '\r' | tail -n 1)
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
    echo "OK   $issue $what"
  else
    echo "FAIL $issue $what: got '$out', expected '$expected'"
    status=1
  fi
}
# The probe: a fill of 4 values at 4 threads, whose largest value is 0 if it ran on one thread.
# Its image has 4 channels and is 1x1x1 otherwise: CImg's fill puts its smallest dimension in the
# inner loop, and runs the other three in a parallel loop whose outer loop is over the channels
# here, the others being shared only with collapse(), which CImg leaves out with MSVC (OpenMP 2.0).
# In CImg.h of G'MIC 4.1.1 as released, before CIMG_PATCHES: cimg_openmp_collapse() (:2552-2557),
# _fill's choice of the inner loop (:35200-35210) and _cimg_fill_openmp_scalar (:35321-35336). So
# this fill runs on several threads with any OpenMP, MSVC's included; the repros below that need
# a parallel fill use images with several channels for the same reason.
# probe <G'MIC arguments>: the last line that they print, at 4 threads
probe() {
  (cd "$WORK" && env -u GMIC_PATH -u XDG_CONFIG_HOME HOME="$WORK/home" APPDATA="$appdata" \
    USERPROFILE="$appdata" OMP_NUM_THREADS=4 \
    "${GMIC_TIMEOUT:-timeout}" -s TERM 60 "$GMIC" -v -1 "$@" 2>&1 | tr -d '\r' | tail -n 1)
}
omp_probe=$(probe 1,1,1,4,"*t" e '{iM}')
# with GMIC_EXPECT_OPENMP=1, an omp_probe that finds one thread is a failure (#441): every
# threads_check group would skip, silently
if [ "$omp_probe" = 0 ] && [ "${GMIC_EXPECT_OPENMP:-}" = 1 ]; then
  echo "FAIL #441 the build has OpenMP (GMIC_EXPECT_OPENMP=1), but a parallel fill at 4 threads ran on one thread"
  status=1
fi
# needs_openmp <issue> <description>: false, with a SKIP line, if the interpreter was built
# without OpenMP (omp_probe), for the checks that need several threads
needs_openmp() {
  [ "$omp_probe" != 0 ] && return 0
  echo "SKIP $1 $2 (needs several threads: the interpreter has no OpenMP)"
  return 1
}

# CImg (CImg patches)
# equalize: each value is looked up in the histogram bin it was counted in (with the bug, one bin
# lower: {0.6,0.6} with 2 levels gave {0,0}), values at vmax in the last bin, and values outside
# [vmin,vmax] unchanged (with the bug, those in the first or last bin were mapped), and NaN values
# too (with the bug, mapped to a finite value on ARM: the NaN check fails there only).
# https://github.com/GreycLab/CImg/issues/516: patches/cimg-equalize-bins.sh
check CImg#516 "equalize looks a value up in its histogram bin" "1,1" \
  2,1,1,1,0.6 equalize 2,0,1 e '{i(0)},{i(1)}'
check CImg#516 "equalize: bins of 0.25 and 0.75, and vmax in the last bin" "0.25,0.5,1,1" \
  '(0,0.25,0.75,1)' equalize 4,0,1 e '{i(0)},{i(1)},{i(2)},{i(3)}'
check CImg#516 "equalize leaves the values outside [vmin,vmax] unchanged" "-0.5,1,1.5" \
  '(-0.5,0.5,1.5)' equalize 2,0,1 e '{i(0)},{i(1)},{i(2)}'
check CImg#516 "equalize leaves NaN values unchanged" "0.5,nan,1" \
  '(0,nan,1)' equalize 2,0,1 e '{i(0)},{i(1)},{i(2)}'
# threads_check <issue> <description> <gmic arguments>...: <issue> as in check; image [0], as
# the arguments leave it (after 'srand 1': G'MIC seeds its generator from the time at startup), is
# the same with 2, 4, 8 and 16 OpenMP threads as with 1. Without OpenMP, these checks cannot fail:
# one SKIP line instead (needs_openmp). Only these groups and the checks that can only pass with
# several threads are gated: some of the other checks run at several threads can't fail without
# OpenMP either, and print OK there.
threads_check() {
  local issue=$1 what=$2 n
  shift 2
  needs_openmp "$issue" "$what" || return 0
  rm -f "$WORK/threads1.cimg"
  OMP_NUM_THREADS=1 check "$issue" "$what, 1 thread" "ok" srand 1 "$@" o[0] threads1.cimg e ok
  for n in 2 4 8 16; do
    OMP_NUM_THREADS=$n check "$issue" "$what, $n threads as 1" "0" srand 1 "$@" i threads1.cimg -[0] [-1] \
      abs[0] e '{0,iM}'
  done
}
# matchpatch (2D): the map is the same with any number of threads, from a random initialization
# with a patch penalty, and from a guide (as syntexturize_matchpatch) (with the bug, the map
# depended on the number of threads, and varied at each run with more than one thread).
# https://github.com/NatronGitHub/openfx-gmic/issues/396: patches/cimg-patchmatch-grid.sh and
# patches/gmic-matchpatch-grid.sh
threads_check '#396' "matchpatch, random initialization and penalty" \
  128,128,1,3,'cos(x/3+2*c)*sin(y/4)+0.5*cos((x+y)/7)' +rotate 30,1,2 matchpatch[0] [1],5,5,1,6,4,1
threads_check '#396' "matchpatch from a guide" \
  128,128,1,3,'cos(x/3+2*c)*sin(y/4)+0.5*cos((x+y)/7)' +rotate 30,1,2 128,128,1,2,'c?y:x' \
  matchpatch[0] [1],5,5,1,6,4,0,0,[2]
# matchpatch reads G'MIC's variable _matchpatch_grid (the plug-in's Reproducible Results), at one
# thread, where CImg's code is deterministic too: 4 gives the map of the default (unset), 0 another
# one, CImg's (patches/gmic-matchpatch-grid.sh: the hook cimg_matchpatch_grid())
OMP_NUM_THREADS=1 check '#396' "matchpatch follows _matchpatch_grid (4 as unset, 0 CImg's code)" "0,1" \
  128,128,1,3,'cos(x/3+2*c)*sin(y/4)+0.5*cos((x+y)/7)' +rotate 30,1,2 \
  srand 1 +matchpatch[0] [1],5,5,1,6,4,1 _matchpatch_grid=4 srand 1 +matchpatch[0] [1],5,5,1,6,4,1 \
  _matchpatch_grid=0 srand 1 +matchpatch[0] [1],5,5,1,6,4,1 -[3] [2] -[4] [2] abs[3,4] e '{3,iM},{4,iM>0}'
# merge() of the math parser: the covariance matrix of an image (covariance_vectors, which Stylize
# uses, merges the sums of the threads) is the same at 20 runs with 4 threads (with the bug, the
# threads merged their sums in the order in which they finished: the last bits varied), here
# without the chunks of #409 (_matchpatch_grid=0: the threads merge in thread order).
# https://github.com/NatronGitHub/openfx-gmic/issues/405: patches/cimg-merge-ordered.sh
OMP_NUM_THREADS=4 check '#405' "merge(), in thread order (covariance_vectors)" "0" \
  _matchpatch_grid=0 512,512,1,3,'cos(x/3+2*c)*sin(y/4)+0.5*cos((x+y)/7)+u' covariance_vectors _avg \
  'c0=${}' n=0 repeat 19 { covariance_vectors _avg 'n+={[${}]!=[$c0]}' } e '$n'
# The same covariance matrix with 1, 2, 4, 8 and 16 threads (with the bug, each thread summed its
# share of the image, so the sums, which differ in their last bits, changed with the number of
# threads: Stylize gave another image for each number of threads).
# https://github.com/NatronGitHub/openfx-gmic/issues/409: patches/cimg-merge-ordered.sh and
# patches/gmic-matchpatch-grid.sh (the chunks, with _matchpatch_grid unset, as here, or not 0)
# (the matrix as text: the characters of its 17 digits, which float images would round)
threads_check '#409' "merge(), in fixed chunks (covariance_vectors)" \
  512,512,1,3,'cos(x/3+2*c)*sin(y/4)+0.5*cos((x+y)/7)' covariance_vectors _avg rm "({'\${}'})"
# The chunks are ranges of pixels, which may begin and end within a row: a merge() fill on an image
# of a few rows, scalar and vector, still writes each pixel its value and counts it once.
OMP_NUM_THREADS=8 check '#409' "merge() fills in ranges of pixels (scalar and vector)" "0,0,9009,3003" \
  1001,3,1,3,":begin(S=0);S+=1;end(merge(S,+);set('s',S));x+1001*(y+3*c)" \
  1001,3,1,3,":begin(S=0);S+=1;end(merge(S,+);set('v',S));[x,y,x+y]" \
  1001,3,1,3,'x+1001*(y+3*c)' 1001,3,1,3,'[x,y,x+y]' -[0] [2] -[1] [3] abs[0,1] e '{0,iM},{1,iM},${s},${v}'
# The chunks run with _matchpatch_grid unset or not 0 (the plug-in's Reproducible Results), and
# begin_t() once per chunk (64 here); with _matchpatch_grid=0, once per thread, as in CImg.
# (4 channels: a parallel fill on MSVC too, see the probe)
needs_openmp '#409' "merge() in chunks only with _matchpatch_grid unset or not 0" &&
OMP_NUM_THREADS=4 check '#409' "merge() in chunks only with _matchpatch_grid unset or not 0" "64,64,4" \
  1,1,1000,4,":begin(b=0);begin_t(++b);end(merge(b,+);set('b1',b));0" _matchpatch_grid=4 \
  1,1,1000,4,":begin(b=0);begin_t(++b);end(merge(b,+);set('b2',b));0" _matchpatch_grid=0 \
  1,1,1000,4,":begin(b=0);begin_t(++b);end(merge(b,+);set('b3',b));0" e '${b1},${b2},${b3}'
# The same switch for a merge() fill in a run() on worker threads (in critical(): no G'MIC run of
# their own), whose G'MIC run is found by its image list: 4 runs of one begin_t() each with
# _matchpatch_grid=0 (found by thread alone, the workers' fills ran in 64 chunks). ([95,98] is the variable name '_b'.)
# (4 channels: a parallel fill on MSVC too, see the probe)
OMP_NUM_THREADS=4 check '#409' "merge() in chunks only with _matchpatch_grid not 0, in run()" "4" \
  _matchpatch_grid=0 _b=0 \
  1,1,1,4,"*critical(run('1,1,1000,1,:begin(b=0);begin_t(++b);end(merge(b,+);set([95,98],get([95,98])+b));0 rm'))" \
  rm e '${_b}'
# A build without OpenMP runs the same chunks, one after the other (with the bug, it evaluated
# such fills as one thread: 1,1,1,1, and float sums merged otherwise): a start value counts once
# per chunk, min(64, number of pixels), in a scalar and a vector fill and in the 'eval' command (a
# fill that writes nothing), and a sum of 1/(n+1) over 4096 pixels has the digits of the chunks'
# sums added in chunk order (additions and divisions only: the same digits on every platform), at
# 1 and 4 threads and without OpenMP. (CImg's eval() on a set of points, which the patch chunks
# too, is not reachable from G'MIC.)
# https://github.com/NatronGitHub/openfx-gmic/issues/425: patches/cimg-merge-ordered.sh
for n in 1 4; do
  OMP_NUM_THREADS=$n check '#425' "merge() in the same chunks with or without OpenMP, $n thread(s)" \
    "64,7,64,64,8.8951038969663152" \
    1000,1,1,1,"*begin(S=1);end(merge(S,+);set('a',S));0" \
    7,1,1,1,"*begin(S=1);end(merge(S,+);set('b',S));0" \
    100,10,1,3,"*begin(S=1);end(merge(S,+);set('c',S));I" \
    1000,1,1,1 eval[-1] "*begin(S=1);end(merge(S,+);set('d',S));0" \
    4096,1,1,1,":begin(S=0);S+=1/(x+1);end(merge(S,+);set('f',S));0" \
    rm e '${a},${b},${c},${d},${f}'
done
# The chunks are merged in chunk order: with '=', the last chunk's value is kept, here the offset
# of the first value of chunk 63 of a 720x576x4 fill (63 * 1658880 / 64; a merge in the order in
# which the threads finish, or without the chunks, gives another value), at 1 and 4 threads and
# without OpenMP.
for n in 1 4; do
  OMP_NUM_THREADS=$n check '#425' "merge(), '=' keeps the last chunk's value, $n thread(s)" "1632960" \
    720,576,1,4,"*begin(F=-1);if(F<0,F=x+w*(y+h*c));end(merge(F,=);i(0,0,0,0)=F);i" e '{i(0)}'
done
# run() of a custom command in a parallel fill, from all the threads, thread 0 included: 200 fills
# without an error (with the bug, about 1 fill in 5 failed at 4 threads, "Cannot determine instance
# of the G'MIC interpreter": thread 0 ran the command on the interpreter itself, whose run then
# pointed to the command's images, and the other threads found no run for the fill's images).
# https://github.com/NatronGitHub/openfx-gmic/issues/413: patches/gmic-run-parallel.sh
printf '%s\n' '_r413_inner :' \
  "  1,1,1000,1,\":begin(b=0);begin_t(++b);end(merge(b,+);set('_r413b',b));0\" rm" > "$WORK/r413.gmic"
# (a fill of 4 channels, which runs on several threads with MSVC too: see the probe; the bug is a
# race, so the fill runs 200 times: without the fix, 30 runs crashed in 2 to 5 of 10 processes,
# 200 in all 10, on a loaded 4-core Linux machine)
OMP_NUM_THREADS=4 check '#413' "run() of a custom command from every thread of a parallel fill" "200" \
  m r413.gmic n=0 repeat 200 { 1,1,1,4,"*run('_r413_inner')" rm n+=1 } e '$n'
# Each thread's run() runs on a copy of the fill's interpreter, not on a copy of another thread's
# copy, whose run has the fill's image list too: '_s+=1' in each run() of a fill of 64 channels at
# 4 threads (a parallel fill with MSVC too: see the probe) gives 1, in 30 fills. With the bug, a
# thread copied another thread's copy while it ran, or after it was deleted, and the process
# aborted at random (std::bad_alloc, or "Specified size (3558781040,30911,1,1) exceeds maximum
# allowed buffer size"): 18 of 20 runs of 20 fills on a loaded 8-core Linux host.
# ('100,100,1,1,x rm' only makes each run() last long enough for the threads to overlap.)
# The same with get() written in the run() string itself, which reads the variables of the thread's
# copy on the fill's image list: 1 in 30 fills ('repeat 300 { }' only makes each run() last longer;
# with the first fix of #439, the search often found the fill's interpreter before the copy: the
# check gave 0 in 19 of 20 runs on an 8-core Linux host). And with set() of new variables of the
# fill's interpreter by every channel while the threads copy it, which is now done under the lock
# that set() holds ('_wBCA' is channel 53's value).
# https://github.com/NatronGitHub/openfx-gmic/issues/439: patches/gmic-run-parallel.sh
cat > "$WORK/r439.gmic" <<'EOF'
_r439_inc :
  _s+=1 100,100,1,1,x rm u $_s
_r439_get :
  m=1 repeat 30 { _v=0 1,1,1,64,"*run('_v=1 repeat 300 { } u {get([95,118])}')" m={min($m,im)} rm } u $m
_r439_set :
  M=0 repeat 30 { _s=0 1,1,1,64,"*set([95,119,65+c%26,65+int(c/26),65+$>%26],c);run('_r439_inc')" M={max($M,iM)} rm } u $M,${_wBCA}
EOF
if needs_openmp '#439' "run() from every thread of a parallel fill copies the fill's interpreter"; then
  OMP_NUM_THREADS=4 check '#439' "run() from every thread of a parallel fill copies the fill's interpreter" "1" \
    m r439.gmic M=0 repeat 30 { _s=0 1,1,1,64,"*run('_r439_inc')" 'M={max($M,iM)}' rm } e '$M'
  OMP_NUM_THREADS=4 check '#439' "get() in a thread's run() string reads its copy" "1" m r439.gmic _r439_get e '${}'
  OMP_NUM_THREADS=4 check '#439' "set() in a parallel fill while its threads copy the interpreter" "1,53" \
    m r439.gmic _r439_set e '${}'
fi
# An error in a run() of a parallel fill is a G'MIC error that 'onfail' catches, as in a sequential
# fill, at 1 and 4 threads (with a gmic_cli built without cimg_use_abort, unlike the plug-in, CImg's
# parallel fill had no catch: std::terminate, exit status 134).
for n in 1 4; do
  OMP_NUM_THREADS=$n check '#439' "an error in a run() of a parallel fill is reported, OMP_NUM_THREADS=$n" \
    "caught" l 1,1,1,4,"*run('error 439')" onfail e caught done
done
# A run() in a sequential fill nested in a thread's run() runs on that thread's copy, so it sets the
# variables of the run() it is nested in, on every thread, as with one thread: all 16 pixels see
# '_y=1' at 4 threads and at 1 (with the bug, none at 4 threads: it ran on a copy of the copy; in
# G'MIC 4.1.1, the 4 pixels of thread 0), in a fill of 16 channels, which runs on several threads
# with MSVC too (see the probe). And with nested parallel regions on, a parallel fill
# nested in a thread's run() is one OpenMP level deeper: its threads make copies again, and the
# runs nested in theirs see their variables (4 per pixel of the outer fill: 64). Each inner fill
# also checks that it really ran on more than one thread (a pixel with t>0), else it gives -1, so
# that the check fails where nested regions are not active (with the bug: 0, or the run aborts).
# https://github.com/NatronGitHub/openfx-gmic/issues/423: patches/gmic-run-parallel.sh
printf '%s\n' '_r423_nested :' "  _y=0 1,1,1,1,\">run('_y=1')\" rm u \$_y" '_r423_parallel :' \
  "  1,1,1,4,\"*run('_r423_nested')+1000*(t>0)\" s={sum(crop())} rm u {\$s>=1000?\$s%1000:-1}" \
  '_r423_team1 :' "  _y=0 1,1,1,64,\"*run('_y=1')\" rm u \$_y" > "$WORK/r423.gmic"
for n in 4 1; do
  OMP_NUM_THREADS=$n check '#423' \
    "run() in a sequential fill nested in a parallel one, OMP_NUM_THREADS=$n" "16" \
    m r423.gmic 1,1,1,16,"*run('_r423_nested')" e '{sum(crop())}'
done
# The nesting probe: the probe fill nested in a parallel fill, with nested regions on but at most
# one active level (OMP_MAX_ACTIVE_LEVELS=1). It prints the largest t of the inner fills: 0 when
# every inner fill ran on one thread, as with a runtime that has levels (OpenMP 3.0 and later;
# measured with GCC's libgomp). OpenMP 2.0 (MSVC's vcomp) has no levels and doesn't read
# OMP_MAX_ACTIVE_LEVELS, so the inner fill runs on several threads there. Built for OpenMP 2.0
# (_OPENMP<200805), gmic-run-parallel.sh reuses no copy while nested regions are on (as it
# documents), so a run() nested in a thread's run() loses its variables: that case is skipped.
# Only 1, 2 or 3 (the largest t of 4 threads) skips; an error or any other output runs the check,
# which then fails. The inner fill is in 'l[] ... done', a local list of its own. The pipeline of a
# run() works on the fill's image list, which its threads share, and their inserts and removals
# raced there. So the probe printed nothing, or garbage, in 3 to 8 of 10 runs (more often since
# gmic_cli has cimg_use_abort).
nest_probe=$(OMP_NESTED=true OMP_MAX_ACTIVE_LEVELS=1 probe 1,1,1,4,"*run('l[] 1,1,1,4,\"*t\" s={iM} rm done u \$s')" e '{iM}')
needs_openmp '#423' "the same in a parallel fill nested in a parallel one" &&
case $nest_probe in
  [1-3]) echo "SKIP #423 the same in a parallel fill nested in a parallel one (this OpenMP runtime has no nesting levels: gmic-run-parallel.sh, built for OpenMP 2.0, loses a nested run()'s variables while nested regions are on)" ;;
  *) OMP_NESTED=true OMP_MAX_ACTIVE_LEVELS=2 OMP_NUM_THREADS=4 check '#423' \
       "the same in a parallel fill nested in a parallel one" "64" \
       m r423.gmic 1,1,1,16,"*run('_r423_parallel')" e '{sum(crop())}' ;;
esac
# And where nested parallel regions are inactive (set here, as is the default; with OpenMP 2.0 and
# nesting off, all at level 0), a parallel fill nested in a thread's run() runs as a team of one
# thread, one level deeper: its run() runs on the thread's copy, whose variables it sets (64). (Its
# image list is the command's own, so this passed before the fix too: it pins the behaviour.)
OMP_NESTED=false OMP_MAX_ACTIVE_LEVELS=1 OMP_NUM_THREADS=4 check '#423' "the same in a parallel fill nested in a parallel one, nesting inactive" "64" \
  m r423.gmic 1,1,1,64,"*run('_r423_team1')" e '{sum(crop())}'

# filters of the standard library and of gmic-community (hot fixes, gmic_hotfixes.gmic)
# warp_patch in its parallel mode (fast_approximation=1) is the same with any number of threads
# (with the bug, the threads drew overlapping patches into the same image at once: the result
# depended on the number of threads, and varied at some runs).
# https://github.com/NatronGitHub/openfx-gmic/issues/405: the hot fix warp_patch
threads_check '#405' "warp_patch, parallel mode (warp_patch)" \
  128,128,1,3,'cos(x/3+2*c)*sin(y/4)+0.5*cos((x+y)/7)' 128,128,1,2,'c?(y*7)%128:(x*13)%128' \
  warp_patch[0] [1],7,7,1,0.3,3,1
# Inpaint [Multi-Scale]'s final blending (_inpaint_matchpatch), with a correspondence map that
# reads patches inside the hole, is the same with any number of threads (with the bug, the threads
# read the pixels of the hole that other threads were writing).
# https://github.com/NatronGitHub/openfx-gmic/issues/408: the hot fix _inpaint_matchpatch
threads_check '#408' "Inpaint [Multi-Scale]'s blending (_inpaint_matchpatch)" \
  256,256,1,3,'cos(x/5+c)*sin(y/7)*100+128' 256,256,1,1,'(x-128)^2+(y-128)^2<60^2' 256,256,1,2,'c?y+3:x+3' \
  _inpaint_matchpatch[0] [2],[1],5,0
# plasma is the same with any number of threads (with the bug, its init step drew the random values
# of the coarsest grid in parallel, each thread with its own random numbers: the image depended on
# the number of threads).
# https://github.com/NatronGitHub/openfx-gmic/issues/410: the hot fix plasma
threads_check '#410' "plasma (plasma)" 256,256,1,3 plasma 1,1,8
# Map from Reference with "From File" (a reference of the layer's size, which the filter needs):
# the map's preview and "Available for Export!" (with the bug, "Unknown command or filename 'l[]{'",
# which G'MIC 4.1.0 no longer reads as 'l[]').
# https://github.com/GreycLab/gmic-community/issues/322: the hot fix fx_rep_imgs2mapvals_preview
check '#333' "Map from Reference from a file (fx_rep_imgs2mapvals_preview)" "~^1,64,64,4,.*Available for Export!" \
  64,64,1,3,'[x,y,x+y]*2' o ref.cimg rm 64,64,1,3,x _preview_area_width=64 _preview_area_height=64 \
  fx_rep_imgs2mapvals_preview '1,0,"ref.cimg","",1,0,0,0,0,".","output",0,"","",50,0,0,"","","","","","","0,0","","",0,0' \
  e '{$!},{w},{h},{s},${}'
# Premade Palette's Export Palette, in each format: the file is '<File Name>.<extension>', and the
# preview image is still there (with the bugs, '.gpl', '.txt' or '.pal', and no image).
# https://github.com/GreycLab/gmic-community/issues/323: the hot fix
# fx_rep_premade_palette_preview
for ext in 0:gpl 1:txt 2:pal; do
  check '#334' "Premade Palette's Export Palette, .${ext#*:} (fx_rep_premade_palette_preview)" "1,0,1,32,32" \
    32,32,1,3,128 fx_rep_premade_palette_preview 1,1,1,16,12,0,2,0,0,1,.,mypal,${ext%%:*},1,,,,1 \
    e "{isfile('mypal.${ext#*:}')},{isfile('.${ext#*:}')},{\$!},{w},{h}"
done
# Marquetry with a single piece (Piece Size 64 on a 64x64 image): finite values, not uniform (with
# the bug, NaN everywhere).
# https://github.com/GreycLab/gmic/issues/238: the hot fix _fx_marquetry_render
check '#335' "Marquetry with a single piece (_fx_marquetry_render)" "64,64,3,1,1" \
  64,64,1,3,'[x,y,x+y]*2' \
  fx_marquetry 64,10,3,12,1,255,255,255,0,0,30,8,50,8,50,40,0,30,1.5,30,18,10,10,2,40,0,30,20,80,10,50,60 \
  e '{w},{h},{s},{!isnan(is)&&!isinf(is)},{im<iM}'
# Comicbook and Lineart's color curves, in a host that has no display (any $_host but the
# interpreter's own, 'cli'): negatives of R, G and B, given as curves, give 255 minus the image
# (with the bug, "This filter requires the X11 or GDI32 graphic library to work properly.").
# The curves are one argument for G'MIC, in double quotes.
# The hot fix fx_curves_interactive
check 'fx_curves_interactive' "given color curves need no display (fx_curves_interactive)" "2,1" \
  _host=ofx 64,64,1,3,'[x,y,x+y]*2' +fx_curves_interactive. \
  '0,0,1,0,"0,100,100,0,-1,0,100,100,0,-1,0,100,100,0,-1,0,0,100,100,-1,0,0,100,100"' \
  e '{$!},{max(abs(255-crop(#0)-crop(#1)))<=1}'
exit $status
