#!/bin/sh
# Patch gmic.cpp, extracted from the G'MIC sources, so that run() in a parallel math expression no
# longer fails at random with "Function 'run()': Cannot determine instance of the G'MIC
# interpreter" (or, where an exception escapes the OpenMP loop, aborts the process). Usage:
# gmic-run-parallel.sh <gmic.cpp>
# https://github.com/NatronGitHub/openfx-gmic/issues/413,
# https://github.com/NatronGitHub/openfx-gmic/issues/423
# Upstream: https://github.com/GreycLab/gmic/issues/245. Remove this patch once G'MIC has the fix.
#
# In a non-critical parallel evaluation, gmic::mp_run() runs the pipeline of the threads other than
# 0 on a copy of the interpreter, which registers a run of its own for the expression's image list,
# but thread 0's on the interpreter itself. While thread 0 is inside a custom command, that
# interpreter's run points to the command's own image list, so another thread that calls run() then
# finds no run for the expression's image list. After the patch, thread 0 also runs on a copy when
# the evaluation runs in an OpenMP team of more than one thread, so that no thread runs on the
# interpreter that the others copy.
#
# A run() nested in such a pipeline, in a sequential evaluation (e.g. a '>' fill in a command that
# the parallel expression runs), is on the same thread, and omp_get_num_threads() is still the
# outer team's (a sequential evaluation opens no team): in G'MIC 4.1.1 it ran on a fresh copy of
# the thread's copy, so the variables it set were lost (on the threads other than 0, and on thread
# 0 too with the change above; https://github.com/NatronGitHub/openfx-gmic/issues/423). After the
# patch, each thread registers the copy it runs on, with its thread id and the OpenMP level
# (omp_get_level()), in a list (under G'MIC's mutex 24), and a run() of the same thread on that copy
# at the same level runs on it directly, as a run() on the interpreter does with one thread. A
# parallel evaluation nested in it opens a deeper level, whose threads make copies again; another
# thread that finds the copy (by its image list) copies it too. A list, not a thread_local: the
# plug-in must have no thread-local variables (macOS would never unload it). OpenMP 2.0 (MSVC) has
# no levels: there a copy is reused only while nested parallel regions are off.
#
# What changes, at more than one thread: thread 0's run() in a parallel evaluation no longer
# changes the caller's variables, local and single-thread global ('_name'), as the other threads'
# never did; the inter-thread global ones ('__name') are shared as before. With 4 threads,
# '_c=0 16,1,1,1,"*run('\''_c+=1'\'')"' left _c at 4 (the pixels of thread 0), and now at 0; at one
# thread nothing changes (16). And a run() nested in a thread's run(), as above, sets the
# variables of that run(), on every thread, as with one thread.
#
# Running it again on a patched file does nothing. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh and awk are used, for Linux, macOS and
# MSYS2.
set -e
f="$1"
tag="// openfx-gmic patch (issues #413, #423)"
npatched=46

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the G'MIC sources changed: update or remove patches/gmic-run-parallel.sh (openfx-gmic issues #413, #423)" >&2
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
  echo "$f: run() in a parallel expression already runs each thread on its own copy of the interpreter (issues #413, #423)"
  exit 0
fi
[ "$n" = 0 ] || fail "partly patched ($n of $npatched patched lines)"

awk -v tag="$tag" '
function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
{ L[++n] = $0; T[n] = trim($0) }
END {
  np = nc = 0
  for (i = 1; i <= n; i++) {
    # in gmic::mp_run(), after the thread number: whether to run on a copy
    if (T[i] == "const bool is_parallel_run = n_thread && mp.is_noncritical_run;" &&
        T[i - 1] == "#endif" && T[i - 2] == "const unsigned int n_thread = omp_get_thread_num();") {
      np++; ip = i
      L[i] = "#if cimg_use_openmp==0 " tag "\n" \
             "  const bool is_parallel_run = n_thread && mp.is_noncritical_run; " tag "\n" \
             "#else " tag "\n" \
             "  // In a parallel evaluation, each thread runs the pipeline on its own copy of the interpreter, " tag "\n" \
             "  // thread 0 included. A run() nested in that pipeline (e.g. in a sequential evaluation in a " tag "\n" \
             "  // command that it calls) runs on the same copy, as it would on the interpreter with one thread: " tag "\n" \
             "  // the copy is that of the same thread, at the same OpenMP level. A parallel evaluation nested " tag "\n" \
             "  // in the pipeline is one level deeper: its threads make their own copies. " tag "\n" \
             "#if _OPENMP>=200805 " tag "\n" \
             "  const int omp_level = omp_get_level(); " tag "\n" \
             "#else // OpenMP 2.0 has no levels: a copy is reused only if nested parallel regions are off (-1) " tag "\n" \
             "  const int omp_level = omp_get_nested()?-1:0; " tag "\n" \
             "#endif " tag "\n" \
             "  static CImgList<void*> own_copies; // The running copies: copy, thread id, OpenMP level (mutex 24) " tag "\n" \
             "  void *const tid = get_tid(), *const level = (void*)(cimg_long)omp_level; " tag "\n" \
             "  bool is_parallel_run = (n_thread || omp_get_num_threads()>1) && mp.is_noncritical_run; " tag "\n" \
             "  if (is_parallel_run && omp_level>=0) { " tag "\n" \
             "    cimg::mutex(24); " tag "\n" \
             "    cimglist_for(own_copies,k) " tag "\n" \
             "      if (own_copies[k][0]==(void*)&gmic_instance && own_copies[k][1]==tid && " tag "\n" \
             "          own_copies[k][2]==level) { is_parallel_run = false; break; } " tag "\n" \
             "    cimg::mutex(24,0); " tag "\n" \
             "  } " tag "\n" \
             "#endif " tag
    }
    # the copy (or not), just after: the thread runs on it until the run() returns
    if (np == 1 && i > ip && i <= ip + 2 && \
        T[i] == "gmic *const p_gmic_instance = is_parallel_run?new gmic(gmic_instance):&gmic_instance;") {
      nc++
      L[i] = L[i] "\n" \
             "#if cimg_use_openmp!=0 " tag "\n" \
             "  struct _own_copy_guard { // Registers the copy of the thread while it runs. " tag "\n" \
             "    CImgList<void*> &list; void *const p, *const tid; " tag "\n" \
             "    _own_copy_guard(CImgList<void*> &_list, void *const _p, void *const _tid, void *const level): " tag "\n" \
             "      list(_list),p(_p),tid(_tid) { " tag "\n" \
             "      if (p) { " tag "\n" \
             "        cimg::mutex(24); " tag "\n" \
             "        try { CImg<void*>::vector(p,tid,level).move_to(list); } catch (...) { cimg::mutex(24,0); throw; } " tag "\n" \
             "        cimg::mutex(24,0); " tag "\n" \
             "      } " tag "\n" \
             "    } " tag "\n" \
             "    ~_own_copy_guard() { // Never throws. " tag "\n" \
             "      if (p) { " tag "\n" \
             "        cimg::mutex(24); " tag "\n" \
             "        try { " tag "\n" \
             "          cimglist_for(list,k) if (list[k][0]==p && list[k][1]==tid) { list.remove(k); break; } " tag "\n" \
             "        } catch (...) {} " tag "\n" \
             "        cimg::mutex(24,0); " tag "\n" \
             "      } " tag "\n" \
             "    } " tag "\n" \
             "  } own_copy_guard(own_copies,is_parallel_run?(void*)p_gmic_instance:0,tid,level); " tag "\n" \
             "#endif " tag
    }
  }
  if (np != 1 || nc != 1) {
    print "found " np " places to patch for is_parallel_run, " nc " for the copy" > "/dev/stderr"
    exit 1
  }
  for (i = 1; i <= n; i++) print L[i]
}' "$f" > "$f.patched" || fail "the code to patch is not as expected (is_parallel_run and the copy in gmic::mp_run())"

n=`tagged "$f.patched"`
[ "$n" = $npatched ] || fail "the patch did not apply ($n patched lines instead of $npatched)"
mv "$f.patched" "$f"
echo "$f: patched so that run() in a parallel expression runs each thread on its own copy of the interpreter (issues #413, #423)"
