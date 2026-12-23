#!/bin/sh
# Bump-time check of gmic_stdlib_gpl.txt (see gmic_sources.txt): downloads each community file of
# its "file" lines from GreycLab/gmic-community, at the commit of gmic_stdlib_commercial.txt's
# "commit" line, checks its SHA-256, and checks that the commands it defines are exactly the
# "command <name> <file name>" lines. Together with the stdlib_gpl test, which checks that the
# build's library defines none of the listed commands, every command of those files is then gone.
# Not a ctest: it needs the network, and the list only changes with a G'MIC bump. Fails, with
# the reason, on a download error or a mismatch.
# Usage: .github/workflows/stdlib_gpl_files.sh (from anywhere; needs curl)
set -eu
top=$(cd "$(dirname "$0")/../.." && pwd)
conf=$top/gmic_stdlib_gpl.txt
commit=$(awk '$1 == "commit" { print $2 }' "$top/gmic_stdlib_commercial.txt")
[ -n "$commit" ] || { echo "FAIL: no commit line in gmic_stdlib_commercial.txt"; exit 1; }
dir=$(mktemp -d "${TMPDIR:-/tmp}/stdlib_gpl_files.XXXXXX")
trap 'rm -rf "$dir"' EXIT
sha256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
awk '$1 == "file" { print $2, $3 }' "$conf" > "$dir/files"
[ -s "$dir/files" ] || { echo "FAIL: no file lines in $conf"; exit 1; }
bad=0
while read -r name sum; do
  url="https://raw.githubusercontent.com/GreycLab/gmic-community/$commit/include/$name.gmic"
  curl -f --retry 3 -L -s -S -o "$dir/$name.gmic" "$url" || { echo "FAIL: could not download $url"; exit 1; }
  got=$(sha256 "$dir/$name.gmic")
  [ "$got" = "$sum" ] || { echo "FAIL: $url has SHA-256 $got, gmic_stdlib_gpl.txt has $sum"; bad=1; continue; }
  # the commands that the file defines ("name :" or "+name :", maybe indented), and those listed
  LC_ALL=C awk 'match($0, /^[ \t]*\+?[A-Za-z_][A-Za-z0-9_]*[ \t]*:/) && substr($0, RLENGTH + 1, 1) != "=" {
    sub(/^[ \t]+/, ""); sub(/[ \t]*:.*$/, ""); sub(/^\+/, ""); print }' "$dir/$name.gmic" | LC_ALL=C sort -u > "$dir/$name.defs"
  awk -v f="$name" '$1 == "command" && $3 == f && NF == 3 { print $2 }' "$conf" | LC_ALL=C sort -u > "$dir/$name.listed"
  unlisted=$(LC_ALL=C comm -23 "$dir/$name.defs" "$dir/$name.listed" | tr '\n' ' ')
  extra=$(LC_ALL=C comm -13 "$dir/$name.defs" "$dir/$name.listed" | tr '\n' ' ')
  if [ -n "$unlisted" ] || [ -n "$extra" ]; then
    [ -z "$unlisted" ] || echo "FAIL: $name.gmic defines commands that gmic_stdlib_gpl.txt does not list: $unlisted"
    [ -z "$extra" ] || echo "FAIL: gmic_stdlib_gpl.txt lists commands that $name.gmic does not define: $extra"
    bad=1
    continue
  fi
  echo "$name.gmic at $commit: SHA-256 as listed, its $(wc -l < "$dir/$name.defs" | tr -d ' ') commands are the listed ones"
done < "$dir/files"
exit "$bad"
