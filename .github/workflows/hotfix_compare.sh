#!/bin/bash
# Checks that the plug-in (gmicGetHotfixes() in gmic_plugin.cpp) and hotfix_blocks.py, whose
# selection gmic_fix_tests.sh tests, apply the same hot fixes of gmic_hotfixes.gmic to a standard
# library: the two selections mirror each other, and this is what keeps them in sync.
# Usage: hotfix_compare.sh <describe log> <gmic_stdlib_community.h>
# <describe log>: the log of a describe run (describe_plugins.sh's DESCRIBE_LOG: the built-in
# library, no user file) with OFX_GMIC_TEST_LOG_HOTFIXES=1, where the plug-in logs each hot fix
# that it applies. The host loads the plug-in more than once (HostSupport's scan, then the
# describe), and each load applies the fixes again: each command must appear the same number of
# times, and the commands must be the same. The equal counts catch a fix applied an uneven number
# of times (e.g. twice in only one load); they miss every fix doubled in every load, and a log with
# a single fix.
# Fails if they differ, or if the log is missing or empty.
set -euo pipefail
LOG=$1
STDLIB=$2
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
[ -s "$LOG" ] || { echo "FAIL: no describe log at $LOG"; exit 1; }
tr -d '\r' < "$LOG" |
    sed -n -e "s/^openfx-gmic: hot fix for the G'MIC command '\([A-Za-z0-9_]*\)' applied$/\1/p" |
    sort | uniq -c > "$WORK/counts.txt"
awk '{ print $2 }' "$WORK/counts.txt" > "$WORK/plugin.txt"
loads=$(awk '{ print $1 }' "$WORK/counts.txt" | sort -u)
if [ "$(printf '%s\n' "$loads" | grep -c .)" -gt 1 ]; then
    sed -e 's/^ */FAIL: applied (times, command): /' "$WORK/counts.txt"
    echo "FAIL: the plug-in applies some hot fixes more often than others"
    exit 1
fi
python3 "$HERE/hotfix_blocks.py" "$STDLIB" "$HERE/../../gmic_hotfixes.gmic" "$WORK/hotfixes.gmic"
sed -n -e 's/^#@hotfix \([^ ]*\) .*/\1/p' "$WORK/hotfixes.gmic" | sort > "$WORK/script.txt"
echo "Hot fixes applied by the plug-in: $(tr '\n' ' ' < "$WORK/plugin.txt")"
if ! cmp -s "$WORK/plugin.txt" "$WORK/script.txt"; then
    # (one line per difference, for gmic_develop_report.py)
    diff "$WORK/plugin.txt" "$WORK/script.txt" |
        sed -n -e 's/^< \(.*\)/FAIL: only the plug-in applies the hot fix \1/p' \
            -e 's/^> \(.*\)/FAIL: only hotfix_blocks.py applies the hot fix \1/p'
    echo "FAIL: the plug-in and hotfix_blocks.py apply different hot fixes:" \
        "keep gmicGetHotfixes() and hotfix_blocks.py in sync"
    exit 1
fi
echo "OK: hotfix_blocks.py applies the same $(grep -c . "$WORK/plugin.txt") hot fixes" \
    "(${loads:-0} plug-in loads)"
