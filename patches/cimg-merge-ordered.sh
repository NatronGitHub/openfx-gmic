#!/bin/sh
# Patch CImg.h, extracted from the G'MIC sources, so that the math parser's merge() of
# inter-thread variables (e.g. 'eval' with "end(merge(C,+))", as in covariance_vectors, which
# transfer_pca and Stylize use) gives the same result at each run for a given number of OpenMP
# threads. Usage: cimg-merge-ordered.sh <CImg.h>
# https://github.com/NatronGitHub/openfx-gmic/issues/405
#
# A parallel evaluation gives each thread its own copy of the variables, and merges them into the
# first thread's at the end, in a critical section: in the order in which the threads arrive. Each
# thread's part of the image is fixed (the loops have the default, static, schedule), but floating
# point additions are not associative, so that a sum merged with '+' differed in its last bits at
# each run: Stylize gave a slightly different image at each render.
#
# After the patch, the threads merge one after the other, in the order of their thread numbers
# (one barrier per thread, after the evaluation, when the expression has variables to merge). The
# result still depends on the number of threads (the parts of the image summed by each thread),
# not on their timing.
#
# Running it again on a patched file does nothing. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh and awk are used, for Linux, macOS and
# MSYS2.
set -e
f="$1"

old="cimg_pragma_openmp(barrier) cimg_pragma_openmp(critical) { lmp.merge(mp); }"
new="cimg_pragma_openmp(barrier) if (mp.memmerge) for (int _k = 1; _k<omp_get_num_threads(); ++_k) { if (omp_get_thread_num()==_k) lmp.merge(mp); cimg_pragma_openmp(barrier) } // openfx-gmic patch (issue #405): merge in thread order"

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the CImg sources changed: update or remove patches/cimg-merge-ordered.sh (openfx-gmic issue #405)" >&2
  rm -f "$f.patched"
  exit 1
}

# counts <file>: "<merges to patch> <patched merges> <other critical merges>"
counts() {
  awk -v old="$old" -v new="$new" '
    { t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t) }
    t == old { o++; next }
    t == new { n++; next }
    t ~ /critical.*merge\(/ { x++ }
    END { print o + 0, n + 0, x + 0 }' "$1"
}

case "$f" in
  *CImg.h) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract CImg.h with LF line endings)"
fi

set -- `counts "$f"`
if [ "$*" = "0 3 0" ]; then
  echo "$f: inter-thread merges already ordered (issue #405)"
  exit 0
fi
[ "$*" = "3 0 0" ] ||
  fail "expected 3 inter-thread merges in critical sections, unpatched; found $1 to patch, $2 patched, $3 others"

awk -v old="$old" -v new="$new" '
{ t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t) }
t == old { ind = $0; sub(/[^ \t].*$/, "", ind); print ind new; next }
{ print }' "$f" > "$f.patched" || fail "the code to patch is not as expected"

set -- `counts "$f.patched"`
[ "$*" = "0 3 0" ] || fail "the patch did not apply ($*)"
mv "$f.patched" "$f"
echo "$f: patched so that the inter-thread merges are done in thread order (issue #405)"
