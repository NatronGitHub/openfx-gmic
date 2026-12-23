#!/bin/sh
# Generate the gmic_stdlib_community.h of Natron's COMMERCIAL builds (-DOFX_LICENSE=COMMERCIAL):
# G'MIC's standard library and only the community filters whose licence allows it, without the
# filters and commands listed in gmic_stdlib_commercial.txt (see the explanations there), removed
# by gmic_stdlib_remove.awk.
# Usage: gmic_stdlib_commercial.sh <gmic_<ver>.tar.gz> <G'MIC version> <output .h>
# Uses $CXX (default c++), $ZLIB_CFLAGS and $ZLIB_LIBS (zlib) to build a G'MIC command-line
# interpreter from the tarball (a build tool only, not shipped), which generates the library as
# G'MIC's own src/Makefile does (parse_gui update, serialize). Works in gmic_stdlib_commercial/,
# in a directory named after the version and checksum of the tarball, so that a new G'MIC
# version or tarball gets a new extraction and interpreter. Fails if a kept filter can reach a
# command that only the left-out files define (gmic_stdlib_reach.awk).
# Also writes <output .h>.commands, the names of the commands it defines (for gmic_hotfixes.h).
# The header starts with a ' #  openfx-gmic : COMMERCIAL standard library' line, which
# CMakeLists.txt checks. It is only written (renamed) once complete.
# Only POSIX sh, tar, curl, awk, sed and sha256sum or shasum are used.
set -e
tarball=$1
ver=$2
out=$3
dir=$(dirname "$0")
conf=$dir/gmic_stdlib_commercial.txt
top=gmic_stdlib_commercial
CXX=${CXX:-c++}

fail() { echo "Error: $0: $1" >&2; rm -f "$out.tmp" "$out.commands.tmp"; exit 1; }
sha256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
[ -f "$tarball" ] || fail "$tarball not found"
rm -f "$out.tmp" "$out.commands.tmp"
key=$ver-$(sha256 "$tarball" | cut -c1-16)
work=$top/$key
mkdir -p "$top/community"
# remove the work directories of other versions or tarballs
for d in "$top"/*; do
  [ -d "$d" ] && [ "$d" != "$work" ] && [ "$d" != "$top/community" ] && rm -rf "$d"
done
mkdir -p "$work"

# The G'MIC sources, as in the tarball (the interpreter is built with its standard library)
if [ ! -f "$work/src/.complete" ]; then
  rm -rf "$work/src" && mkdir -p "$work/src"
  for f in gmic.cpp gmic.h CImg.h gmic_stdlib_community.h gmic_cli.cpp gmic_stdlib.gmic; do
    tar -m --strip-components 2 -C "$work/src" -zxf "$tarball" "gmic-$ver/src/$f" || fail "could not extract $f from $tarball"
  done
  touch "$work/src/.complete"
fi
# The interpreter, and a program that writes the standard library built into it (the tarball's)
if [ ! -x "$work/gmic" ] || [ ! -x "$work/gmic_stdlib_dump" ]; then
  echo "Building a G'MIC interpreter to generate the standard library (takes a few minutes)"
  cat > "$work/gmic_stdlib_dump.cpp" <<'EOF2'
#include <cstdio>
#include <cstring>
#include "gmic.h"
int main() {
  const gmic_image<char>& stdlib = gmic::decompress_stdlib();
  if (!stdlib._data) return 1;
  std::fwrite(stdlib._data, 1, std::strlen(stdlib._data), stdout);
  return 0;
}
EOF2
  # shellcheck disable=SC2086
  $CXX -O1 -w -Dgmic_core -Dcimg_display=0 -Dcimg_use_zlib $ZLIB_CFLAGS -c "$work/src/gmic.cpp" -o "$work/gmic.o" &&
  $CXX -O1 -w -Dcimg_display=0 -Dcimg_use_zlib $ZLIB_CFLAGS -c "$work/src/gmic_cli.cpp" -o "$work/gmic_cli.o" &&
  $CXX -O1 -w -Dcimg_display=0 -Dcimg_use_zlib $ZLIB_CFLAGS -I"$work/src" -c "$work/gmic_stdlib_dump.cpp" -o "$work/gmic_stdlib_dump.o" &&
  $CXX "$work/gmic.o" "$work/gmic_cli.o" -o "$work/gmic.tmp" $ZLIB_LIBS &&
  $CXX "$work/gmic.o" "$work/gmic_stdlib_dump.o" -o "$work/gmic_stdlib_dump.tmp" $ZLIB_LIBS ||
    fail "could not build the G'MIC interpreter"
  mv "$work/gmic_stdlib_dump.tmp" "$work/gmic_stdlib_dump"
  mv "$work/gmic.tmp" "$work/gmic"
fi
gmic="$work/gmic"

# The community files, from the pinned gmic-community commit, checked against their sha256
commit=$(awk '$1 == "commit" { print $2 }' "$conf")
[ -n "$commit" ] || fail "no commit in $conf"
files=
for entry in $(awk '$1 == "community" { print $2 "=" $3 }' "$conf"); do
  name=${entry%%=*}; sum=${entry#*=}; f="$top/community/$name.gmic"
  if [ ! -f "$f" ] || [ "$(sha256 "$f")" != "$sum" ]; then
    url="https://raw.githubusercontent.com/GreycLab/gmic-community/$commit/include/$name.gmic"
    echo "Fetching $url"
    curl -f --retry 5 --retry-all-errors -L -s -S -o "$f.tmp" "$url" || fail "could not download $url"
    [ "$(sha256 "$f.tmp")" = "$sum" ] || { rm -f "$f.tmp"; fail "checksum mismatch for $url"; }
    mv "$f.tmp" "$f"
  fi
  files="$files it $f"
done

# Generate the update file as G'MIC does ('parse_gui update'). straprilfool is redefined, so that
# a build on April 1st does not get G'MIC's April fool filter names.
printf 'straprilfool :\n  u "$*"\n' > "$work/no_april_fool.gmic"
# shellcheck disable=SC2086
"$gmic" -v -1 m "$work/no_april_fool.gmic" it "$work/src/gmic_stdlib.gmic" $files parse_gui update ot "$work/update.gmic" \
  > "$work/parse_gui.log" 2>&1 || { cat "$work/parse_gui.log"; fail "parse_gui failed"; }
[ -s "$work/update.gmic" ] || fail "parse_gui gave no output"

# Remove the listed filters and commands (see gmic_stdlib_remove.awk); the header gets the licence
# of this selection, and no generation date (so that the output only depends on the inputs).
awk -v conf="$conf" -v ver="$ver" -v relicense=1 -f "$dir/gmic_stdlib_remove.awk" "$work/update.gmic" \
  > "$work/update_commercial.gmic" || fail "could not remove the listed filters and commands (see above)"

# Check that no kept filter can reach a command that only the left-out files define, i.e. that is
# in the tarball's standard library but not in update_commercial.gmic (see gmic_stdlib_reach.awk).
"$work/gmic_stdlib_dump" > "$work/stdlib_tarball.gmic" && [ -s "$work/stdlib_tarball.gmic" ] ||
  fail "could not read the tarball's standard library"
awk -f "$dir/gmic_stdlib_reach.awk" "$work/stdlib_tarball.gmic" "$work/update_commercial.gmic" ||
  fail "kept filters call commands of left-out files (see above): add these filters to gmic_stdlib_commercial.txt"

# G'MIC uses a command's last definition. A command that the standard library and a kept community
# file both define (e.g. std_noise) is defined twice here, and parse_gui orders the copies by filter,
# so the last one need not be the tarball's. At each such command's last definition, put the copy
# that the tarball's library ends with (compared without their comment lines, which G'MIC ignores).
# If no copy here is that one (a newer community file), only warn: copying the tarball's could bring
# in code from a left-out file. ("name" and "+name" are two commands.)
awk '
  function defname(s,   n) {
    if (!match(s, /^\+?[A-Za-z_][A-Za-z0-9_]*[ \t]*:/) || substr(s, RLENGTH + 1, 1) == "=") return ""
    n = s; sub(/[ \t]*:.*$/, "", n); return n
  }
  # the definitions: from their "name :" line to the next definition or "#@" line; code: without
  # the comment lines
  function line(s,   n) {
    n = defname(s)
    if (n != "") { cur = n; ++count[file, n] } else if (s ~ /^#@/) cur = ""
  }
  FNR == 1 { file++; cur = "" }
  file == 1 {
    line($0)
    if (cur != "") { if (defname($0) != "") last[cur] = ""; if ($0 !~ /^[ \t]*#/) last[cur] = last[cur] $0 "\n" }
    next
  }
  file == 2 {
    line($0)
    if (cur != "") {
      copy[cur, count[2, cur]] = copy[cur, count[2, cur]] $0 "\n"
      if ($0 !~ /^[ \t]*#/) code[cur, count[2, cur]] = code[cur, count[2, cur]] $0 "\n"
    }
    next
  }
  FNR == 1 {
    for (k in count) {
      split(k, p, SUBSEP); n = p[2]
      if (p[1] != 2 || count[k] < 2 || !(n in last) || code[n, count[k]] == last[n]) continue
      for (j = 1; j < count[k]; j++) if (code[n, j] == last[n]) break
      if (j == count[k]) { print "  Warning: " n ": no copy here is the one that the tarball'"'"'s library uses" > "/dev/stderr"; continue }
      use[n] = copy[n, j]; print "  " n ": the copy that the tarball'"'"'s library uses" > "/dev/stderr"
    }
  }
  {
    n = defname($0)
    if (n != "") { seen[n]++; skip = (n in use) && seen[n] == count[2, n]; if (skip) printf "%s", use[n] }
    else if ($0 ~ /^#@/) skip = 0
    if (!skip) print
  }' "$work/stdlib_tarball.gmic" "$work/update_commercial.gmic" "$work/update_commercial.gmic" > "$work/update_commercial.tmp" ||
  fail "could not order the commands defined twice"
mv "$work/update_commercial.tmp" "$work/update_commercial.gmic"

# The names of the defined commands (for the hot fixes)
awk 'match($0, /^\+?[A-Za-z_][A-Za-z0-9_]*[ \t]*:/) && substr($0, RLENGTH + 1, 1) != "=" { sub(/[ \t]*:.*$/, ""); sub(/^\+/, ""); print }' \
  "$work/update_commercial.gmic" | sort -u > "$out.commands.tmp"

# Serialize it into a C++ header, as G'MIC's src/Makefile does (target do_gmic_stdlib_community.h)
{
  echo "/*"
  echo " #  File        : gmic_stdlib_community.h (v.$ver), for Natron's COMMERCIAL builds"
  echo " #  Description : G'MIC's standard library with the community filters that are not under the"
  echo " #                GPL or a CeCILL-only licence, compressed. Generated by openfx-gmic's"
  echo " #                gmic_stdlib_commercial.sh (see gmic_stdlib_commercial.txt): do not edit."
  echo " #  Licence     : CeCILL-C (see Licence_CeCILL-C_V1-en.txt)"
  echo " #  openfx-gmic : COMMERCIAL standard library, sha256 $(sha256 "$work/update_commercial.gmic")"
  echo "*/"
  "$gmic" -v -1 it "$work/update_commercial.gmic" "(0)" a y serialize uint8,1,0 o -.h | sed 's/uint8/const unsigned char/' | sed 's/unnamed/gmic/'
  printf "\nconst unsigned long size_data_gmic = (unsigned long)sizeof(data_gmic);\n"
} > "$out.tmp"
grep -q 'const unsigned char data_gmic\[\]' "$out.tmp" || { rm -f "$out.tmp"; fail "could not serialize the standard library"; }
mv "$out.commands.tmp" "$out.commands"
mv "$out.tmp" "$out"
echo "$out: $(grep -c '^#@gui [^: ][^:]*:' "$work/update_commercial.gmic") filters (COMMERCIAL)"
