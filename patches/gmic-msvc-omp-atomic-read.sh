#!/bin/sh
# Patch gmic.h, extracted from the G'MIC sources, so that cimg_abort_test compiles with MSVC's
# default OpenMP (/openmp, OpenMP 2.0). Usage: gmic-msvc-omp-atomic-read.sh <gmic.h>
#
# G'MIC 4.1.0's cimg_abort_test (GreycLab/gmic 905290d, the fix of
# https://github.com/GreycLab/gmic/issues/232) reads the abort flag with
# 'cimg_pragma_openmp(atomic read)'. 'atomic read' is OpenMP 3.1: MSVC's /openmp rejects it
# (error C7660, "requires '-openmp:llvm'") wherever the macro is used, in gmic.cpp and in CImg.h's
# loops. G'MIC's own gmic_atomic_read and gmic_atomic_write, just above it, are already empty
# under _MSC_VER. Under MSVC without OpenMP 3.1 (_OPENMP below 201107, or undefined), the patch
# makes the read an OpenMP 2.0 'flush' followed by a plain read of the bool: each test reads the
# flag from memory again (its writes are plain there too, gmic_atomic_write being empty). Elsewhere
# (other compilers, clang-cl, MSVC with OpenMP 3.1 or later) the macro keeps 'atomic read'.
#
# Running it again on a patched file does nothing, and so does running it on a gmic.h whose
# cimg_abort_test has no 'atomic read' at all (an upstream fix: then remove this patch). The
# script fails in any other case: the code not found as expected, e.g. another clause on the
# 'atomic read' line (after a GMICVER bump: check what upstream changed, and update or remove this
# patch), or CRLF line endings. Only POSIX sh, awk and wc are used, for Linux, macOS and MSYS2.
set -e
f="$1"

# the lines to find, without their trailing ' \' (a trailing backslash in an 'awk -v' value is
# dropped by gawk before 5.3: the lines are compared without it)
head="#define cimg_abort_test do {"
old="cimg_pragma_openmp(atomic read)"
new="_gmic_abort_read"
marker="// openfx-gmic patch: an OpenMP 2.0 read under MSVC's /openmp (error C7660)"
lines=6

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the G'MIC sources changed: update or remove patches/gmic-msvc-omp-atomic-read.sh" >&2
  rm -f "$f.patched"
  exit 1
}

# counts <file>: "<cimg_abort_test definitions> <lines '$old \' in them> <patched reads in them>
# <patch markers> <lines with 'atomic read' in them, in any form>" (the definition: from its
# #define line to the next line without a trailing backslash; u: the line without its blanks and
# its trailing ' \', c: whether it had one)
counts() {
  awk -v head="$head" -v old="$old" -v new="$new" -v marker="$marker" '
    { u = $0; gsub(/^[ \t]+|[ \t]+$/, "", u); c = sub(/[ \t]*\\$/, "", u) }
    u == marker { m++ }
    u == head && c { d++; inside = 1; next }
    inside && c && u == old { o++ }
    inside && c && u == new { n++ }
    inside && index(u, "atomic read") { a++ }
    inside && !c { inside = 0 }
    END { print d + 0, o + 0, n + 0, m + 0, a + 0 }' "$1"
}

case "$f" in
  *gmic.h) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract gmic.h with LF line endings)"
fi

set -- `counts "$f"`
[ "$1" = 1 ] || fail "expected one '$head \\', found $1"
if [ "$2" = 0 ] && [ "$3" = 1 ] && [ "$4" = 1 ] && [ "$5" = 0 ]; then
  echo "$f: already patched (MSVC OpenMP 2.0 read in cimg_abort_test)"
  exit 0
fi
if [ "$5" = 0 ] && [ "$4" = 0 ]; then
  echo "$f: cimg_abort_test has no 'atomic read': not patched (fixed upstream?):" \
    "check and remove patches/gmic-msvc-omp-atomic-read.sh"
  exit 0
fi
found="$2 ($5 lines with 'atomic read', $3 patched reads, $4 patch markers)"
[ "$2" = 1 ] && [ "$3" = 0 ] && [ "$4" = 0 ] && [ "$5" = 1 ] ||
  fail "expected one '$old \\' in cimg_abort_test; found $found"

awk -v head="$head" -v old="$old" -v new="$new" -v marker="$marker" '
{ u = $0; gsub(/^[ \t]+|[ \t]+$/, "", u); c = sub(/[ \t]*\\$/, "", u); ind = $0; sub(/[^ \t].*$/, "", ind) }
u == head && c {
  print marker
  print "#if defined(_MSC_VER) && !defined(__clang__) && (!defined(_OPENMP) || _OPENMP<201107)"
  print "#define _gmic_abort_read cimg_pragma_openmp(flush)"
  print "#else"
  print "#define _gmic_abort_read cimg_pragma_openmp(atomic read)"
  print "#endif"
  print; inside = 1; next
}
inside && c && u == old { print ind new " \\"; next }
inside && !c { inside = 0 }
{ print }' "$f" > "$f.patched" || fail "the code to patch is not as expected"

set -- `counts "$f.patched"`
[ "$2" = 0 ] && [ "$3" = 1 ] && [ "$4" = 1 ] && [ "$5" = 0 ] || fail "the patch did not apply ($*)"
[ "`wc -l < "$f.patched"`" -eq $((`wc -l < "$f"` + lines)) ] || fail "the patch did not add $lines lines"
mv "$f.patched" "$f"
echo "$f: patched so that cimg_abort_test compiles with MSVC's OpenMP 2.0"
