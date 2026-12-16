#!/bin/sh
# Patch gmic.cpp, extracted from the G'MIC sources, so that run() in a parallel math expression no
# longer fails at random with "Function 'run()': Cannot determine instance of the G'MIC
# interpreter" (or, where an exception escapes the OpenMP loop, aborts the process). Usage:
# gmic-run-parallel.sh <gmic.cpp>
# https://github.com/NatronGitHub/openfx-gmic/issues/413
#
# In a non-critical parallel evaluation, gmic::mp_run() runs the pipeline of the threads other than
# 0 on a copy of the interpreter, which registers a run of its own for the expression's image list,
# but thread 0's on the interpreter itself. While thread 0 is inside a custom command, that
# interpreter's run points to the command's own image list, so another thread that calls run() then
# finds no run for the expression's image list. After the patch, thread 0 also runs on a copy when
# the evaluation runs in an OpenMP team of more than one thread. So inside a parallel evaluation
# every run() runs on a copy, also that of a sequential evaluation nested in it (which opens no
# team of its own: omp_get_num_threads() is the outer team's), and a critical() run() in an
# expression that also has a non-critical one. An evaluation outside any parallel region still
# runs on the interpreter itself.
#
# Side effect: in a parallel evaluation, thread 0's run() no longer changes the caller's variables,
# local and single-thread global ('_name'), as the other threads' never did, nor does a run() in a
# sequential evaluation nested in it; the inter-thread global ones ('__name') are shared as before.
# With 4 threads, '_c=0 16,1,1,1,"*run('\''_c+=1'\'')"' left _c at 4 (the pixels of thread 0),
# and now at 0; at one thread nothing changes (16).
#
# Running it again on a patched file does nothing. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh and awk are used, for Linux, macOS and
# MSYS2.
set -e
f="$1"
tag="// openfx-gmic patch (issue #413)"
npatched=5

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the G'MIC sources changed: update or remove patches/gmic-run-parallel.sh (openfx-gmic issue #413)" >&2
  rm -f "$f.patched"
  exit 1
}

# tagged <file>: the number of patched lines
tagged() { awk -v tag="$tag" 'index($0, tag) { n++ } END { print n + 0 }' "$1"; }

case "$f" in
  *gmic.cpp) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract gmic.cpp with LF line endings)"
fi

n=`tagged "$f"`
if [ "$n" = $npatched ]; then
  echo "$f: run() in a parallel expression already runs thread 0 on a copy of the interpreter (issue #413)"
  exit 0
fi
[ "$n" = 0 ] || fail "partly patched ($n of $npatched patched lines)"

awk -v tag="$tag" '
function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
{ L[++n] = $0; T[n] = trim($0) }
END {
  np = 0
  for (i = 1; i <= n; i++) {
    # in gmic::mp_run(), after the thread number
    if (T[i] == "const bool is_parallel_run = n_thread && mp.is_noncritical_run;" &&
        T[i - 1] == "#endif" && T[i - 2] == "const unsigned int n_thread = omp_get_thread_num();") {
      np++
      L[i] = "#if cimg_use_openmp==0 " tag "\n" \
             "  const bool is_parallel_run = n_thread && mp.is_noncritical_run; " tag "\n" \
             "#else " tag ": thread 0 also runs on a copy of the interpreter in a parallel evaluation\n" \
             "  const bool is_parallel_run = (n_thread || omp_get_num_threads()>1) && mp.is_noncritical_run; " tag "\n" \
             "#endif " tag
    }
  }
  if (np != 1) {
    print "found " np " places to patch" > "/dev/stderr"
    exit 1
  }
  for (i = 1; i <= n; i++) print L[i]
}' "$f" > "$f.patched" || fail "the code to patch is not as expected (is_parallel_run in gmic::mp_run())"

n=`tagged "$f.patched"`
[ "$n" = $npatched ] || fail "the patch did not apply ($n patched lines instead of $npatched)"
mv "$f.patched" "$f"
echo "$f: patched so that run() in a parallel expression runs thread 0 on a copy of the interpreter (issue #413)"
