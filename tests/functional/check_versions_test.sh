#!/bin/sh
# check_versions_test: .github/workflows/check_versions.sh, which describe_plugins.sh runs on the
# described plug-ins: every plug-in's version must be G'MIC's major.minor (gmic_plugin.cpp,
# getPluginInfo; the maintainer's decision, replacing the other openfx-* repositories' check
# against the previous release, https://github.com/NatronGitHub/openfx-misc/pull/582). A plug-in
# at another version fails with its message; a malformed version or line, or no plug-in, fails
# with exit status 2; CRLF line ends (Windows) are accepted.
# Usage: check_versions_test.sh <source directory>
set -u
CHECK="$1/.github/workflows/check_versions.sh"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
fails=0
# expect <name> <exit status> <G'MIC version> <versions> <expected line>...
expect() {
    name=$1 want=$2 version=$3
    printf '%b' "$4" > "$WORK/versions.txt"
    shift 4
    "$CHECK" "$version" "$WORK/versions.txt" > "$WORK/out.txt"
    got=$?
    ok=1
    [ "$got" = "$want" ] || ok=0
    for line in "$@"; do
        grep -qxF "$line" "$WORK/out.txt" || ok=0
    done
    if [ $ok = 1 ]; then
        echo "ok: $name"
    else
        echo "FAIL: $name (exit status $got, expected $want; expected the lines:"
        for line in "$@"; do echo "  $line"; done
        echo "got:"
        cat "$WORK/out.txt"
        echo ")"
        fails=$((fails + 1))
    fi
}
expect "G'MIC's version" 0 4.1.1 'eu.gmic.A 4.1\neu.gmic.B 4.1\n' "versions: ok, 2 plug-ins at G'MIC 4.1"
expect "another version" 3 4.1.1 'eu.gmic.A 4.1\neu.gmic.B 2.0\neu.gmic.C 4.0\n' \
    "FAIL  eu.gmic.B v2.0 (GMIC4.ofx.bundle): version 2.0, expected 4.1 (the G'MIC version, GMICVER)" \
    "FAIL  eu.gmic.C v4.0 (GMIC4.ofx.bundle): version 4.0, expected 4.1 (the G'MIC version, GMICVER)" \
    "versions: 2 plug-ins with another version, G'MIC 4.1"
expect "3.60 is not 3.6" 3 3.6.0 'eu.gmic.A 3.60\n' \
    "FAIL  eu.gmic.A v3.60 (GMIC3.ofx.bundle): version 3.60, expected 3.6 (the G'MIC version, GMICVER)"
expect "CRLF line ends" 0 4.1.1 'eu.gmic.A 4.1\r\n\r\n' "versions: ok, 1 plug-in at G'MIC 4.1"
expect "a malformed G'MIC version" 2 4.1 'eu.gmic.A 4.1\n' "FAIL  G'MIC version '4.1': expected X.Y.Z"
expect "a malformed line" 2 4.1.1 'eu.gmic.A 4\n' \
    "FAIL  $WORK/versions.txt:1: expected \"identifier major.minor\": 'eu.gmic.A 4'"
expect "no plug-in" 2 4.1.1 '' "FAIL  no plug-in version"
[ $fails = 0 ]
