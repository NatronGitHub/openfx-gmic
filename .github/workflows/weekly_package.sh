#!/bin/bash
# The weekly package of one platform (#296; see "Weekly packages" in ci.yml), in ./weekly:
#   openfx-gmic-<branch>-<OS>-<arch>-<YYYYMMDD>-<short sha>.zip: GMICn.ofx.bundle, SOURCES.txt and
#       sources/ (where the bundle's corresponding source is, and its manifest: Natron's
#       tools/license/source-archive.sh collect -i, which the job ran into the directory)
#   openfx-gmic-<branch>-<OS>-<arch>-<YYYYMMDD>-<short sha>.SOURCES.txt: the same SOURCES.txt, next
#       to the zip on the release (Natron's sdk-source-mirror.rst, "The plug-in repositories' bundles")
#   openfx-gmic-<branch>-<OS>-<arch>-<YYYYMMDD>-<short sha>-tests.txt: the logs of its tests
# Natron's weekly_release.yml (weekly-publish) adds the .sha256, -build-key.txt and -build-inputs.txt.
# YYYYMMDD is the UTC date of the build.
# Usage: weekly_package.sh <OS>-<arch> <directory with GMICn.ofx.bundle, SOURCES.txt and sources/> [<test log>...]
# The test logs default to $RUNNER_TEMP/tests.txt. Reads GITHUB_SHA, GITHUB_REF_NAME (the branch,
# "/" becomes "-"), and GITHUB_SERVER_URL, GITHUB_REPOSITORY and GITHUB_RUN_ID for the run's URL.
set -euo pipefail

[ $# -ge 2 ] || { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
platform=$1 dir=$2
shift 2
[ $# -gt 0 ] || set -- "$RUNNER_TEMP/tests.txt"
bundle=$(cd "$dir" && echo GMIC*.ofx.bundle)
[ -d "$dir/$bundle" ] || { echo "FAIL: not one GMICn.ofx.bundle in $dir: $bundle"; exit 1; }
for log in "$@"; do [ -s "$log" ] || { echo "FAIL: no test log $log"; exit 1; }; done
case ${GITHUB_SHA:-} in *[!0-9a-f]* | '') echo "FAIL: GITHUB_SHA is not a commit: '${GITHUB_SHA:-}'"; exit 1 ;; esac
# (no package without the directions to its source, of this commit)
if ! [ -s "$dir/sources/SOURCES-MANIFEST.txt" ] || ! cmp -s "$dir/SOURCES.txt" "$dir/sources/SOURCES.txt"; then
    echo "FAIL: no SOURCES.txt and sources/ (source-archive.sh collect) in $dir"; exit 1
fi
grep -q -x -F "$(printf 'id\topenfx-gmic-%s' "$GITHUB_SHA")" "$dir/sources/SOURCES-MANIFEST.txt" ||
    { echo "FAIL: $dir/sources is not the source of openfx-gmic-$GITHUB_SHA"; exit 1; }

ref=${GITHUB_REF_NAME:?the branch}
id=openfx-gmic-${ref//\//-}-$platform-$(date -u +%Y%m%d)-${GITHUB_SHA:0:7}
mkdir -p weekly
out=$PWD/weekly
# (zip, as the natron_testing bundles of openfx-io and openfx-misc; -y: the symbolic links stay links)
(cd "$dir" && rm -f "$out/$id.zip" && zip -qryX9 "$out/$id.zip" "$bundle" SOURCES.txt sources)
cp "$dir/SOURCES.txt" "$out/$id.SOURCES.txt"
{
    echo "openfx-gmic $GITHUB_SHA, $platform"
    echo "run: ${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-NatronGitHub/openfx-gmic}/actions/runs/${GITHUB_RUN_ID:-}"
    echo
    cat "$@"
} > "$out/$id-tests.txt"
ls -l weekly
