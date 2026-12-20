#!/bin/sh
# Patch gmic.h, extracted from the G'MIC sources, so that G'MIC's 'matchpatch' command runs
# CImg's 2D patch matching in a grid of tiles (patches/cimg-patchmatch-grid.sh, applied before),
# and gives the same result at each run, whatever the number of OpenMP threads. Usage:
# gmic-matchpatch-grid.sh <gmic.h>
# https://github.com/NatronGitHub/openfx-gmic/issues/396
# Upstream: the hooks go with the CImg patches (https://github.com/GreycLab/CImg/issues/520,
# https://github.com/GreycLab/CImg/issues/518): remove this patch with them.
#
# This patch defines CImg's hook cimg_matchpatch_grid() as the value of G'MIC's variable
# _matchpatch_grid, 4 if unset (the plug-in's kReproducibleGrid); 0 gives CImg's code (e.g.
# 'gmic _matchpatch_grid=0 ...'), whose result varies at each run with more than one thread. The
# variable is read in the G'MIC run of the calling thread; a 'matchpatch' in a run() that the math
# parser runs on a worker thread (in critical()), which has no run of its own, gets 4.
#
# It also defines the hook cimg_mp_chunks_on(mp) of patches/cimg-merge-ordered.sh as "the grid is
# not 0", so that the math parser's merge() runs in fixed chunks with the grid (the plug-in's
# Reproducible Results; https://github.com/NatronGitHub/openfx-gmic/issues/409): the chunks cost a
# few percent in some filters (e.g. Denoise (CNN)), which 'gmic _matchpatch_grid=0 ...' and the
# plug-in with Reproducible Results off avoid. For the math parser, the variable is read in the run
# of the calling thread, else (a run() on a worker thread, in critical()) in the run of its image
# list, as get() does. The thread comes first, since the image list may also be another thread's:
# reading a variable reorders the variable table of that run.
#
# Running it again on a patched file does nothing. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh and awk are used, for Linux, macOS and
# MSYS2.
set -e
f="$1"
tag="// openfx-gmic patch (issue #396)"
tag2="// openfx-gmic patch (issue #409)"
npatched="3 1"

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the G'MIC sources changed: update or remove patches/gmic-matchpatch-grid.sh (openfx-gmic issues #396, #409)" >&2
  rm -f "$f.patched"
  exit 1
}

# tagged <file>: the number of patched lines
tagged() { awk -v tag="$tag" -v tag2="$tag2" 'index($0, tag) { n++ } index($0, tag2) { n2++ } END { print n + 0, n2 + 0 }' "$1"; }

case "$f" in
  *gmic.h) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract gmic.h with LF line endings)"
fi

n=`tagged "$f"`
if [ "$n" = "$npatched" ]; then
  echo "$f: matchpatch grid and merge() chunks already follow _matchpatch_grid (issues #396, #409)"
  exit 0
fi
[ "$n" = "0 0" ] || fail "partly patched ($n of $npatched patched lines, for #396 and #409)"

awk -v tag="$tag" -v tag2="$tag2" '
function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
{ L[++n] = $0; T[n] = trim($0) }
END {
  nd = nf = 0
  for (i = 1; i <= n; i++) {
    # the hook, with the hooks of the math parser (before CImg.h is included)
    if (T[i] == "#define cimg_mp_func_abort() \\" && T[i + 1] == "return ::gmic_mp_abort()") {
      nd++
      A[i + 1] = "inline unsigned int gmic_matchpatch_grid(void *const p_list); " tag "\n" \
                 "#define cimg_matchpatch_grid() ::gmic_matchpatch_grid(0) " tag "\n" \
                 "#define cimg_mp_chunks_on(mp) (::gmic_matchpatch_grid(&mp.imglist)>0) " tag2
    }
    # its definition, after the class gmic
    if (T[i] == "inline double gmic_mp_abort() {" && T[i + 1] == "return gmic::mp_abort();" && T[i + 2] == "}") {
      nf++
      A[i + 2] = "\n" \
        "#ifdef gmic_core " tag ": G'\''MIC'\''s variable _matchpatch_grid (4 if unset), in the run of\n" \
        "// the calling thread, else (p_list not 0) in the run of the image list p_list\n" \
        "inline unsigned int gmic_matchpatch_grid(void *const p_list) {\n" \
        "  unsigned int res = 4;\n" \
        "  cimg::mutex(24);\n" \
        "  try {\n" \
        "    gmic_image<void*> gr = gmic::current_run(\"_matchpatch_grid\",0);\n" \
        "    if (!gr && p_list) try { gr = gmic::current_run(\"_matchpatch_grid\",p_list); } catch (...) { }\n" \
        "    if (gr) {\n" \
        "      const gmic_image<char> s = ((gmic*)gr[0])->get_variable(\"_matchpatch_grid\",(const unsigned int*)gr[5]);\n" \
        "      unsigned int grid; char end;\n" \
        "      if (s && cimg_sscanf(s,\"%u%c\",&grid,&end)==1) res = grid;\n" \
        "    }\n" \
        "  } catch (...) { }\n" \
        "  cimg::mutex(24,0);\n" \
        "  return res;\n" \
        "}\n" \
        "#endif"
    }
  }
  if (nd != 1 || nf != 1) {
    print "found " nd " hook places, " nf " definition places" > "/dev/stderr"
    exit 1
  }
  for (i = 1; i <= n; i++) {
    print L[i]
    if (i in A) print A[i]
  }
}' "$f" > "$f.patched" || fail "the code to patch is not as expected (the hook cimg_mp_func_abort and gmic_mp_abort())"

n=`tagged "$f.patched"`
[ "$n" = "$npatched" ] || fail "the patch did not apply ($n patched lines instead of $npatched)"
mv "$f.patched" "$f"
echo "$f: patched so that matchpatch runs in a grid of tiles, and merge() in chunks, with G'MIC's variable _matchpatch_grid (issues #396, #409)"
