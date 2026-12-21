#!/bin/sh
# Patch gmic.cpp, extracted from the G'MIC sources, so that run() in a parallel math expression no
# longer fails at random with "Function 'run()': Cannot determine instance of the G'MIC
# interpreter", nor aborts the process (std::bad_alloc, or a CImgArgumentException with a garbage
# size). Usage: gmic-run-parallel.sh <gmic.cpp>
# https://github.com/NatronGitHub/openfx-gmic/issues/413,
# https://github.com/NatronGitHub/openfx-gmic/issues/423,
# https://github.com/NatronGitHub/openfx-gmic/issues/439
# Upstream: https://github.com/GreycLab/gmic/issues/245. Remove this patch once G'MIC has the fix.
#
# In a non-critical parallel evaluation, gmic::mp_run() runs the pipeline of the threads other than
# 0 on a copy of the interpreter, which registers a run of its own for the expression's image list,
# but thread 0's on the interpreter itself. While thread 0 is inside a custom command, that
# interpreter's run points to the command's own image list, so another thread that calls run() then
# finds no run for the expression's image list (#413). After the patch, thread 0 also runs on a copy
# when the evaluation runs in an OpenMP team of more than one thread, so that no thread runs on the
# interpreter that the others copy (outside critical(), whose run() runs on it, as before).
#
# Each thread registers the copy it runs on, with its thread id and the OpenMP level
# (omp_get_level()), in a list (under G'MIC's mutex 24). A list, not a thread_local: the plug-in
# must have no thread-local variables (macOS would never unload it). The search for the run of an
# image list (gmic::current_run(), which run(), get(), set(), '$', name() and store() use):
# - first takes the innermost copy that the calling thread runs, if its run has that image list. In
#   G'MIC 4.1.1, a run() nested in a thread's run(), in a sequential evaluation (e.g. a '>' fill in
#   a command that the parallel expression runs), ran on a fresh copy of the thread's copy, so the
#   variables it set were lost (#423), and an expression written in the run() string itself (e.g.
#   '{get(...)}') could reach the interpreter instead of the copy. Now both use the copy, as with
#   one thread. A run() of the same thread at the same level runs on its copy directly; a parallel
#   evaluation nested in it (one level deeper) makes copies again.
# - else takes the latest run of the image list, but not the runs of the copies that other threads
#   registered at the caller's OpenMP level or deeper. Such a copy's run has the expression's image
#   list too, so G'MIC 4.1.1 often found it first, and copied that copy while it ran, or after it
#   was deleted (#439). The search now finds the evaluation's run, which no thread runs on. A copy
#   that another thread registered at a lower level is still found. It is the copy of the parallel
#   evaluation that the caller's is nested in, through the image list of the command that the copy
#   runs; but, with nested parallel regions active, an inner evaluation on the outer image list
#   itself can also find another outer thread's copy (telling them apart would need the threads'
#   ancestry).
# The copy is made under mutex 24, from the search on, so that set() and store(), which write the
# interpreter under mutex 24, don't change it while it is copied, and the copy found is not deleted
# meanwhile. A copy leaves the list before it is deleted, so that a new copy at the same address is
# never mistaken for it.
#
# OpenMP 2.0 (MSVC's /openmp) has no levels. With nested parallel regions off (the default), every
# thread is at level 0, and all of the above holds. With nested parallel regions on, the levels are
# unknown: a thread still finds its own copies first, but no other copy is skipped and no copy is
# reused, so #439's abort can still happen there.
#
# What changes, at more than one thread: thread 0's run() in a parallel evaluation no longer
# changes the caller's variables, local and single-thread global ('_name'), as the other threads'
# never did; the inter-thread global ones ('__name') are shared as before. With 4 threads,
# '_c=0 16,1,1,1,"*run('\''_c+=1'\'')"' left _c at 4 (the pixels of thread 0), and now at 0; at one
# thread nothing changes (16). A run() nested in a thread's run() sets the variables of that run(),
# on every thread, as with one thread.
#
# Running it again on a patched file does nothing. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh and awk are used, for Linux, macOS and
# MSYS2.
set -e
f="$1"
tag="// openfx-gmic patch (issues #413, #423, #439)"
npatched=97

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the G'MIC sources changed: update or remove patches/gmic-run-parallel.sh (openfx-gmic issues #413, #423, #439)" >&2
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
  echo "$f: run() in a parallel expression already runs each thread on its own copy of the interpreter (issues #413, #423, #439)"
  exit 0
fi
[ "$n" = 0 ] || fail "partly patched ($n of $npatched patched lines)"

awk -v tag="$tag" '
function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
# t(s): the line s, tagged
function t(s) { return s " " tag }
{ L[++n] = $0; T[n] = trim($0) }
END {
  nh = ns = nu = np = nc = nd = 0
  for (i = 1; i <= n; i++) {
    # before gmic::current_run(): the list of the copies, and the helpers that read it
    if (index(T[i], "// Search G") == 1 && index(T[i], "MIC by image list (if ") &&
        T[i + 1] == "const CImg<void*> gmic::current_run(const char *const func_name, void *const p_list) {") {
      nh++
      L[i] = t("#if cimg_use_openmp!=0") "\n" \
        t("// The copies of the interpreter that threads run the run() of parallel evaluations on:") "\n" \
        t("// copy, thread id, OpenMP level. The helpers below need mutex 24.") "\n" \
        t("inline CImgList<void*>& gmic_own_copies() {") "\n" \
        t("  static CImgList<void*> val;") "\n" \
        t("  return val;") "\n" \
        t("}") "\n" \
        t("// The OpenMP level of the calling thread. OpenMP 2.0 has no levels: 0 with nested parallel") "\n" \
        t("// regions off, else -1 (unknown).") "\n" \
        t("inline int gmic_omp_level() {") "\n" \
        t("#if _OPENMP>=200805") "\n" \
        t("  return omp_get_level();") "\n" \
        t("#else") "\n" \
        t("  return omp_get_nested()?-1:0;") "\n" \
        t("#endif") "\n" \
        t("}") "\n" \
        t("// The entry of p in gmic_own_copies(), or 0 if p is not a running copy.") "\n" \
        t("inline const CImg<void*> *gmic_own_copy(const void *const p) {") "\n" \
        t("  const CImgList<void*> &list = gmic_own_copies();") "\n" \
        t("  cimglist_for(list,k) if (list[k][0]==p) return &list[k];") "\n" \
        t("  return 0;") "\n" \
        t("}") "\n" \
        t("// Whether p is a copy that another thread runs at the OpenMP level of the calling thread or") "\n" \
        t("// deeper (false if the level is unknown): its run is not that of an evaluation of this thread.") "\n" \
        t("inline bool gmic_is_others_copy(const void *const p) {") "\n" \
        t("  const CImg<void*> *const copy = gmic_own_copy(p);") "\n" \
        t("  const int level = copy?gmic_omp_level():-1;") "\n" \
        t("  return level>=0 && (*copy)[1]!=get_tid() && (int)(cimg_long)(*copy)[2]>=level;") "\n" \
        t("}") "\n" \
        t("// The index in gmic_runs() of the run with image list p_list of the innermost copy that the") "\n" \
        t("// calling thread runs, or -1.") "\n" \
        t("inline int gmic_own_run(const void *const p_list) {") "\n" \
        t("  const CImgList<void*> &grl = gmic_runs(), &list = gmic_own_copies();") "\n" \
        t("  if (!p_list || list.is_empty()) return -1;") "\n" \
        t("  void *const tid = get_tid();") "\n" \
        t("  for (int k = list.width() - 1; k>=0; --k) if (list[k][1]==tid)") "\n" \
        t("    for (int p = grl.width() - 1; p>=0; --p)") "\n" \
        t("      if (grl[p] && grl[p][0]==list[k][0] && grl[p][1]==p_list) return p;") "\n" \
        t("  return -1;") "\n" \
        t("}") "\n" \
        t("#endif") "\n" \
        L[i]
    }
    # in gmic::current_run(): the own copy first, else the latest run that is not another thread copy
    if (nh == 1 && T[i] == "int p;" && T[i + 1] == "for (p = grl.width() - 1; p>=0; --p) {" &&
        T[i + 2] == "const CImg<void*> &gr = grl[p];" &&
        T[i + 3] == "if (gr && ((p_list && gr[1]==(void*)p_list) || (!p_list && gr[7]==tid))) break;") {
      ns++
      L[i] = L[i] "\n" \
        t("#if cimg_use_openmp!=0 // (the caller holds mutex 24)") "\n" \
        t("  // The innermost copy that the calling thread runs, else the latest run that is not that of a") "\n" \
        t("  // copy that another thread runs at the same OpenMP level or deeper.") "\n" \
        t("  if ((p = gmic_own_run(p_list))<0)") "\n" \
        t("#endif")
      L[i + 3] = t("#if cimg_use_openmp!=0") "\n" \
        t("    if (gr && p_list && gr[1]==(void*)p_list && gmic_is_others_copy(gr[0])) continue;") "\n" \
        t("#endif") "\n" \
        L[i + 3]
    }
    # in gmic::mp_run(): mutex 24 stays locked from the search to the copy
    if (index(T[i], "try { gr = current_run(\"Function ") == 1 &&
        index(T[i], "\",&mp.imglist); } catch (...) { cimg::mutex(24,0); throw; }") &&
        T[i + 1] == "cimg::mutex(24,0);") {
      nu++
      L[i + 1] = t("#if cimg_use_openmp==0") "\n" t(L[i + 1]) "\n" \
        t("#endif // (else unlocked once the copy is made)")
    }
    # in gmic::mp_run(), after the thread number: whether to run on a copy, and the copy
    if (nu == 1 && T[i] == "const bool is_parallel_run = n_thread && mp.is_noncritical_run;" &&
        T[i - 1] == "#endif" && T[i - 2] == "const unsigned int n_thread = omp_get_thread_num();") {
      np++; ip = i
      L[i] = t("#if cimg_use_openmp==0") "\n" \
        t(L[i]) "\n" \
        t("#else") "\n" \
        t("  // In a parallel evaluation, each thread runs the pipeline on its own copy of the interpreter,") "\n" \
        t("  // thread 0 included, unless the instance found is the copy that the thread runs at this OpenMP") "\n" \
        t("  // level (a run() nested in its pipeline runs on it, as on the interpreter with one thread).") "\n" \
        t("  // The copy is made and registered under mutex 24, which set() and store() hold to write.") "\n" \
        t("  const int omp_level = gmic_omp_level();") "\n" \
        t("  bool is_parallel_run = (n_thread || omp_get_num_threads()>1) && mp.is_noncritical_run;") "\n" \
        t("  gmic *p_copy = 0;") "\n" \
        t("  try {") "\n" \
        t("    const CImg<void*> *const own = omp_level>=0?gmic_own_copy(&gmic_instance):0;") "\n" \
        t("    if (own && (*own)[1]==get_tid() && (int)(cimg_long)(*own)[2]==omp_level) is_parallel_run = false;") "\n" \
        t("    if (is_parallel_run) {") "\n" \
        t("      p_copy = new gmic(gmic_instance);") "\n" \
        t("      CImg<void*>::vector(p_copy,get_tid(),(void*)(cimg_long)omp_level).move_to(gmic_own_copies());") "\n" \
        t("    }") "\n" \
        t("  } catch (...) { cimg::mutex(24,0); delete p_copy; throw; }") "\n" \
        t("  cimg::mutex(24,0);") "\n" \
        t("#endif")
    }
    # the copy, just after: the guard owns it
    if (np == 1 && i > ip && i <= ip + 2 && \
        T[i] == "gmic *const p_gmic_instance = is_parallel_run?new gmic(gmic_instance):&gmic_instance;") {
      nc++; ic = i
      L[i] = t("#if cimg_use_openmp==0") "\n" \
        t(L[i]) "\n" \
        t("#else") "\n" \
        t("  gmic *const p_gmic_instance = is_parallel_run?p_copy:&gmic_instance;") "\n" \
        t("  struct _own_copy_guard { // Owns the copy: takes it off the list, then deletes it. Never throws.") "\n" \
        t("    gmic *const p;") "\n" \
        t("    explicit _own_copy_guard(gmic *const _p):p(_p) {}") "\n" \
        t("    ~_own_copy_guard() {") "\n" \
        t("      if (!p) return;") "\n" \
        t("      cimg::mutex(24);") "\n" \
        t("      try {") "\n" \
        t("        CImgList<void*> &list = gmic_own_copies();") "\n" \
        t("        cimglist_for(list,k) if (list[k][0]==(void*)p) { list.remove(k); break; }") "\n" \
        t("      } catch (...) {}") "\n" \
        t("      cimg::mutex(24,0);") "\n" \
        t("      delete p;") "\n" \
        t("    }") "\n" \
        t("  } own_copy_guard(p_copy);") "\n" \
        t("#endif")
    }
    # the two deletes of the copy in gmic::mp_run(): the guard deletes it
    if (nc == 1 && i > ic && T[i] == "if (is_parallel_run) delete p_gmic_instance;") {
      nd++
      L[i] = t("#if cimg_use_openmp==0") "\n" t(L[i]) "\n" t("#endif")
    }
  }
  if (nh != 1 || ns != 1 || nu != 1 || np != 1 || nc != 1 || nd != 2) {
    print "found " nh " places to patch for the helpers, " ns " for the search in current_run(), " \
      nu " for the lock in mp_run(), " np " for is_parallel_run, " nc " for the copy, " \
      nd " for its deletes (2 expected)" > "/dev/stderr"
    exit 1
  }
  for (i = 1; i <= n; i++) print L[i]
}' "$f" > "$f.patched" || fail "the code to patch is not as expected (gmic::current_run(), and the lock, is_parallel_run, the copy and its deletes in gmic::mp_run())"

n=`tagged "$f.patched"`
[ "$n" = $npatched ] || fail "the patch did not apply ($n patched lines instead of $npatched)"
mv "$f.patched" "$f"
echo "$f: patched so that run() in a parallel expression runs each thread on its own copy of the interpreter (issues #413, #423, #439)"
