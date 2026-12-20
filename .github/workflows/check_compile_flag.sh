#!/bin/bash
# Check that every compile command of a Ninja target has a flag (e.g. OFX_X86_64_V2's
# -march=x86-64-v2, or /arch:SSE4.2 with MSVC): fails if one lacks it, or if there is none.
# Usage: check_compile_flag.sh <build dir> <target> <flag>
set -euo pipefail
[ $# -eq 3 ] || { echo "Usage: $0 <build dir> <target> <flag>" >&2; exit 2; }
ninja -C "$1" -t commands "$2" | grep -e ' -c ' |
    awk -v t="$2" -v f="$3" '{ n++; m += index($0, " " f " ") > 0 }
    END { print m + 0 " of the " n + 0 " compile commands of " t " have " f; exit !(n && m == n) }'
