#!/bin/bash
# Describe test: build a minimal host on openfx's HostSupport (describe_plugins.cpp) and run
# describe + describeInContext on every plug-in of GMIC.ofx.bundle.
# Usage: describe_plugins.sh <dir containing GMIC.ofx.bundle> <number of plug-ins> [<reference list>]
# The number of plug-ins must be exactly that one; with a reference list (legacy_plugins.txt: one
# "identifier<TAB>version<TAB>menu group<TAB>label" line per plug-in, sorted), the plug-ins must be
# exactly those. The sorted list is written to $PLUGIN_LIST if set.
# The plug-in reads the filters from the user's G'MIC folder first (~/.config/gmic, %APPDATA%/gmic):
# the host runs with an empty HOME and APPDATA, so that the built-in G'MIC standard library is used.
# Uses $CXX (default c++), $HOST_LDFLAGS (extra link flags, e.g. -L/opt/local/lib) and $HOST_LIBS;
# $HOST_WRAPPER (e.g. a debugger's batch-mode script) runs the host.
# MSVC (Git for Windows' bash with cl.exe in PATH, e.g. after vcvars): DESCRIBE_MSVC_EXPAT_LIB=<a
# static expat .lib built with /MT> builds the host with cl.exe instead, DESCRIBE_MSVC_CFLAGS adds
# compile flags (e.g. -I<expat's include directory>, -arm64EC) and DESCRIBE_MSVC_LDFLAGS link flags
# (e.g. -MACHINE:ARM64EC).
set -euo pipefail

BUNDLE_DIR=$(cd "$1" && pwd)
COUNT=$2
REFERENCE=${3:-}
if [ -n "$REFERENCE" ]; then
    REFERENCE="$(cd "$(dirname "$REFERENCE")" && pwd)/$(basename "$REFERENCE")"
fi
if [ -n "${PLUGIN_LIST:-}" ]; then # absolute: the script changes directory
    PLUGIN_LIST="$(cd "$(dirname "$PLUGIN_LIST")" && pwd)/$(basename "$PLUGIN_LIST")"
fi
SRC=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d "${TMPDIR:-/tmp}/describe.XXXXXX")
trap 'cd / && rm -rf "$WORK"' EXIT
CXX=${CXX:-c++}

cp -R "$SRC/openfx/HostSupport/include" "$SRC/openfx/HostSupport/src" "$WORK/"
cp -R "$SRC/openfx/include" "$WORK/ofxinclude"

if [ -n "${DESCRIBE_MSVC_EXPAT_LIB:-}" ]; then
    # "-" options, not "/": MSYS would convert those as paths; shell32: SHGetFolderPathW
    w() { cygpath -m "$1"; }
    DESCRIBE_MSVC_EXPAT_LIB="$(cd "$(dirname "$DESCRIBE_MSVC_EXPAT_LIB")" && pwd)/$(basename "$DESCRIBE_MSVC_EXPAT_LIB")"
    # shellcheck disable=SC2046,SC2086
    (cd "$WORK" && MSYS2_ARG_CONV_EXCL='*' cl -nologo -std:c++17 -O1 -EHsc -MT -w -DOFX_EXTENSIONS_NUKE -DOFX_EXTENSIONS_NATRON \
        -DXML_STATIC -I"$(w "$WORK/include")" -I"$(w "$WORK/ofxinclude")" ${DESCRIBE_MSVC_CFLAGS:-} \
        $(for f in "$WORK"/src/*.cpp; do w "$f"; done) "$(w "$SRC/.github/workflows/describe_plugins.cpp")" \
        -Fe:describe_plugins.exe -link ${DESCRIBE_MSVC_LDFLAGS:-} "$(w "$DESCRIBE_MSVC_EXPAT_LIB")" shell32.lib) > "$WORK/cl.log" 2>&1 ||
        { tail -n 50 "$WORK/cl.log"; exit 1; }
    HOST="$WORK/describe_plugins.exe"
else
    # shellcheck disable=SC2086
    $CXX -std=c++17 -O1 -w -pthread -DOFX_EXTENSIONS_NUKE -DOFX_EXTENSIONS_NATRON \
        -I"$WORK/include" -I"$WORK/ofxinclude" \
        "$WORK"/src/*.cpp "$SRC/.github/workflows/describe_plugins.cpp" \
        ${HOST_LDFLAGS:-} -lexpat ${HOST_LIBS:-} -o "$WORK/describe_plugins"
    HOST="$WORK/describe_plugins"
fi

native_path() { if command -v cygpath > /dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
mkdir -p "$WORK/home"
status=0
# shellcheck disable=SC2086
(cd "$WORK" && env -u XDG_CONFIG_HOME -u GMIC_PATH HOME="$WORK/home" APPDATA="$(native_path "$WORK/home")" \
    USERPROFILE="$(native_path "$WORK/home")" OFX_PLUGIN_PATH="$(native_path "$BUNDLE_DIR")" \
    ${HOST_WRAPPER:-} "$HOST" "$COUNT" > "$WORK/describe.out" 2> "$WORK/describe.log") || status=$?
tr -d '\r' < "$WORK/describe.out" > "$WORK/describe.txt"
grep -v '^PLUGIN' "$WORK/describe.txt" || true
grep '^PLUGIN' "$WORK/describe.txt" | cut -f2- | LC_ALL=C sort > "$WORK/plugins.txt"
if [ -n "${PLUGIN_LIST:-}" ]; then
    cp "$WORK/plugins.txt" "$PLUGIN_LIST"
fi
if [ "$status" != 0 ]; then
    echo "FAIL: the describe host exited with status $status; its log:"
    tail -n 50 "$WORK/describe.log"
    exit 1
fi
echo "$(wc -l < "$WORK/plugins.txt" | tr -d ' ') plug-ins, versions: $(cut -f2 "$WORK/plugins.txt" | sort | uniq -c | tr -s ' \n' ' ')"
if [ -n "$REFERENCE" ]; then
    # (without carriage returns: Windows checkouts may have CRLF line endings)
    tr -d '\r' < "$REFERENCE" > "$WORK/reference.txt"
    if ! diff "$WORK/reference.txt" "$WORK/plugins.txt" > "$WORK/diff.txt"; then
        echo "FAIL: the plug-ins differ from $REFERENCE (< reference, > this bundle):"
        head -n 50 "$WORK/diff.txt"
        exit 1
    fi
    echo "The plug-ins are those of $(basename "$REFERENCE")"
fi
