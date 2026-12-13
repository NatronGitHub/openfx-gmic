#!/bin/sh
# Usage: check_versions.sh <G'MIC version> <versions>
# Checks that every plug-in's version is the major.minor of the G'MIC that it is built with (4.1
# for G'MIC 4.1.1): the plug-ins share G'MIC's version (gmic_plugin.cpp, getPluginInfo), so that a
# host saves with a node the G'MIC that made it, and a new G'MIC major is a new plug-in major.
# openfx-gmic has this check instead of the other openfx-* repositories' check against the
# previous release (the Maintainer Guide's Releases section,
# https://natron.readthedocs.io/en/rb-2.6/maintainers/guidelines.html#releases).
# <G'MIC version> is gmic_sources.txt's GMICVER (e.g. 4.1.1, gmic_version.sh): the bundle must be
# built with it (a build with -DGMICVER=<another version> fails this check). <versions> has an
# "identifier major.minor" line per built plug-in (CRLF line ends are accepted).
# Prints a FAIL line per plug-in with another version, then a summary line. Exit status: 3 if a
# plug-in has another version, 2 for a malformed <G'MIC version> or <versions>.
expected=$(printf '%s\n' "$1" | sed -n -e 's/^\([0-9][0-9]*\)\.\([0-9]\)\.[0-9][0-9]*$/\1.\2/p')
if [ -z "$expected" ]; then
    echo "FAIL  G'MIC version '$1': expected X.Y.Z"
    exit 2
fi
# the bundle, GMIC<G'MIC's major>.ofx.bundle (CMakeLists.txt)
awk -v expected="$expected" -v bundle="GMIC${expected%%.*}.ofx.bundle" '
    { sub(/\r$/, "") }
    NF == 0 { next }
    NF != 2 || $2 !~ /^[0-9]+\.[0-9]+$/ {
        printf "FAIL  %s:%d: expected \"identifier major.minor\": '\''%s'\''\n", FILENAME, FNR, $0
        failed = 2; exit
    }
    {
        n++
        if ($2 "" != expected "") {  # as strings: 3.60 is not 3.6
            printf "FAIL  %s v%s (%s): version %s, expected %s (the G'\''MIC version, GMICVER)\n", $1, $2, bundle, $2, expected
            bad++
        }
    }
    END {
        if (failed) exit failed
        if (!n) { print "FAIL  no plug-in version"; exit 2 }
        if (bad) printf "versions: %d plug-in%s with another version, G'\''MIC %s\n", bad, (bad == 1 ? "" : "s"), expected
        else printf "versions: ok, %d plug-in%s at G'\''MIC %s\n", n, (n == 1 ? "" : "s"), expected
        exit bad ? 3 : 0
    }' "$2"
