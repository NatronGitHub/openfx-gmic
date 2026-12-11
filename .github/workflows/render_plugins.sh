#!/bin/bash
# Render test: one frame of each given plug-in, in openfx's hostDemo (GMIC_BUILD_TESTS=ON), on a
# checkerboard (PAL SD, float), and check that each output is finite and not uniform
# (check_pfm.py), and that G'MIC reported no error. hostDemo itself fails if an output pixel is
# left unwritten (NaN).
# Usage: render_plugins.sh <build dir> <dir containing GMIC.ofx.bundle> <plug-in id>...
# As in describe_plugins.sh, the host runs with an empty HOME and APPDATA (the built-in G'MIC
# standard library). $HOST_WRAPPER (e.g. a debugger's batch-mode script) runs hostDemo; with
# PYTHON (default python3).
set -euo pipefail

BUILD=$(cd "$1" && pwd)
BUNDLE_DIR=$(cd "$2" && pwd)
shift 2
SRC=$(cd "$(dirname "$0")" && pwd)
HOST=$(tr -d '\r' < "$BUILD/hostDemo-path.txt")
PYTHON=${PYTHON:-python3}
WORK=$(mktemp -d "${TMPDIR:-/tmp}/render.XXXXXX")
trap 'cd / && rm -rf "$WORK"' EXIT
native_path() { if command -v cygpath > /dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
mkdir -p "$WORK/home"

failed=0
for id in "$@"; do
    start=$(date +%s)
    status=0
    # shellcheck disable=SC2086
    (cd "$WORK" && env -u XDG_CONFIG_HOME -u GMIC_PATH HOME="$WORK/home" APPDATA="$(native_path "$WORK/home")" \
        USERPROFILE="$(native_path "$WORK/home")" OFX_PLUGIN_PATH="$(native_path "$BUNDLE_DIR")" \
        ${HOST_WRAPPER:-} "$HOST" --no-std-paths --no-cache -p "$id" -c filter -d float -i Source=checker:8 \
        --frames 0 --format pfm -o "$id" > "$id.log" 2>&1) || status=$?
    out=$(find "$WORK" -maxdepth 1 -name "$id.0*.pfm" ! -name "*.alpha.pfm" | head -n 1)
    if [ "$status" != 0 ] || [ -z "$out" ]; then
        echo "FAIL: $id: hostDemo exited with status $status, output: ${out:-none}; its log:"
        tail -n 30 "$WORK/$id.log"
        # what it wrote before failing: whether the frame was rendered
        ls -l "$WORK/$id".* || true
        if [ -n "$out" ]; then
            "$PYTHON" -I "$SRC/check_pfm.py" "$(native_path "$out")" || true
        fi
        failed=1
        continue
    fi
    # G'MIC's errors are posted as messages, and the render still succeeds
    if grep -q "Error encountered when calling G'MIC" "$WORK/$id.log"; then
        echo "FAIL: $id: $(grep -m 1 "Error encountered when calling G'MIC" "$WORK/$id.log")"
        failed=1
        continue
    fi
    if ! result=$("$PYTHON" -I "$SRC/check_pfm.py" "$(native_path "$out")"); then
        echo "FAIL: $id: $result"
        failed=1
        continue
    fi
    echo "$id: $result ($(($(date +%s) - start)) s)"
done
exit $failed
