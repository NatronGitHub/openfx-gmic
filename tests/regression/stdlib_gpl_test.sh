#!/bin/sh
# stdlib_gpl: the standard library that a GPL build compiles in (<build>/gmic/gmic_stdlib_community.h)
# defines none of the commands of gmic_stdlib_gpl.txt and has none of the filters that run them or
# that it lists (parts of G'MIC's library whose licence GPL-3.0 does not allow, see there), and its
# text has the SHA-256 that gmic_stdlib_gpl.txt gives for this G'MIC version (not checked if the
# version is empty). Offline; that the "command" lines are all the commands of the community files
# they come from is checked on a G'MIC bump, by .github/workflows/stdlib_gpl_files.sh.
# Usage: stdlib_gpl_test.sh <gmic_stdlib_community.h> <gmic_stdlib_gpl.txt> <G'MIC version or "">
#          [<emulator>...] <gmic_stdlib_zlib>
# (the tool is built for the target: a cross-compiling build runs it under its emulator)
set -eu
header=$1 conf=$2 ver=$3
shift 3
dir=$(mktemp -d "${TMPDIR:-/tmp}/stdlib_gpl.XXXXXX")
trap 'rm -rf "$dir"' EXIT
sha256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi; }
"$@" inflate "$header" "$dir/stdlib.gmic"
LC_ALL=C awk -v conf="$conf" '
  BEGIN {
    while ((getline l < conf) > 0) {
      split(l, w, " ")
      if (w[1] == "command") { cmd[w[2]] = 1; filt[w[2]] = 1; ncmd++ }
      else if (w[1] == "filter") { filt[w[2]] = 1; nfilt++ }
    }
    if (!ncmd || !nfilt) { print "FAIL: no command or filter lines in " conf; bad = 1; exit 1 }
  }
  /^#@gui(_[a-z]+)?[ \t]+[^:]*:/ && !/^#@gui(_[a-z]+)?[ \t]*:/ {
    r = $0; sub(/^#@gui(_[a-z]+)?[ \t]+[^:]*:/, "", r); gsub(/[ \t]/, "", r); split(r, c, ",")
    for (i = 1; i <= 2; i++) { sub(/[^A-Za-z0-9_].*$/, "", c[i]); if (c[i] in filt) { print "FAIL: filter " $0; bad = 1 } }
    nfilters++
    next
  }
  match($0, /^\+?[A-Za-z_][A-Za-z0-9_]*[ \t]*:/) && substr($0, RLENGTH + 1, 1) != "=" {
    n = $0; sub(/[ \t]*:.*$/, "", n); sub(/^\+/, "", n)
    if (n in cmd) { print "FAIL: defines " n; bad = 1 }
  }
  END {
    if (bad) exit 1
    print "none of the " ncmd " commands and " nfilt " filters of gmic_stdlib_gpl.txt, and their filters, in " nfilters " filters"
  }' "$dir/stdlib.gmic"
if [ -n "$ver" ]; then
  want=$(awk -v v="$ver" '$1 == "stdlib" && $2 == v { print $3 }' "$conf")
  got=$(sha256 "$dir/stdlib.gmic")
  if [ "$got" != "$want" ]; then
    echo "FAIL: the text's SHA-256 is $got, gmic_stdlib_gpl.txt has '$want' for G'MIC $ver"
    exit 1
  fi
  echo "SHA-256 $got, as gmic_stdlib_gpl.txt says"
else
  echo "SHA-256 not checked (no G'MIC version given)"
fi
