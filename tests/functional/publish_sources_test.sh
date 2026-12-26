#!/bin/bash
# publish_sources_test: .github/workflows/publish_sources.sh, the steps of ci.yml's sources and
# sources-prune jobs, with a fake source-archive.sh that records its arguments (Natron's
# tools/license/source-archive_test.sh tests source-archive.sh itself, with a fake gh). Checks the
# commands, their arguments and their order, and that a failure stops the step before the next
# command: no bundle published without its source, nothing pruned without a non-empty published
# list.
# Usage: publish_sources_test.sh <source directory>
set -u
SCRIPT="$1/.github/workflows/publish_sources.sh"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
REPO=NatronGitHub/openfx-gmic
SHA=0123456789abcdef0123456789abcdef01234567
export GITHUB_REPOSITORY=$REPO GITHUB_SHA=$SHA RUNNER_TEMP=$WORK/tmp
mkdir "$RUNNER_TEMP"
# The fake: one line per call in $WORK/calls; FAKE_FAIL=<command> fails that command; published
# prints $FAKE_PUBLISHED; publish and stage check that each directory has its manifest, and stage
# makes its -o directory.
cat > "$WORK/source-archive.sh" <<'EOF'
echo "$*" >> "$FAKE_LOG"
[ "$1" = "${FAKE_FAIL:-}" ] && exit 1
case $1 in
    published) printf '%b' "$FAKE_PUBLISHED" ;;
    publish | stage)
        prev=
        for a in "$@"; do
            case $a in */sources) [ -s "$a/SOURCES-MANIFEST.txt" ] || { echo "no manifest in $a"; exit 1; } ;; esac
            [ "$prev" = -o ] && mkdir -p "$a"
            prev=$a
        done ;;
esac
EOF
export FAKE_LOG=$WORK/calls

# two weekly packages, as download-artifact puts them, and a zip without sources/
for p in linux macos; do
    mkdir -p "$WORK/b/sources" "$WORK/pkg/pkg-$p" "$WORK/bad/pkg-x"
    echo "id	openfx-gmic-$SHA" > "$WORK/b/sources/SOURCES-MANIFEST.txt"
    (cd "$WORK/b" && zip -qr "$WORK/pkg/pkg-$p/openfx-gmic-master-$p-20261226-0123456.zip" sources)
done
(cd "$WORK/b" && rm -rf sources && echo x > SOURCES.txt && zip -qr "$WORK/bad/pkg-x/openfx-gmic-master-x.zip" SOURCES.txt)
mkdir "$WORK/empty"

fails=0
# expect <name> <exit status: 0 or 1 (any failure)> <calls, one per line, temporary directory as T> -- <args>...
expect() {
    name=$1 want=$2 calls=$3
    shift 4
    rm -f "$FAKE_LOG"; touch "$FAKE_LOG"
    "$SCRIPT" "$@" > "$WORK/out.txt" 2>&1
    got=$?
    [ "$got" = 0 ] || got=1
    sed -E "s|$RUNNER_TEMP/sources\.[A-Za-z0-9]+|T|g" "$FAKE_LOG" > "$WORK/got"
    if [ "$got" = "$want" ] && [ "$(cat "$WORK/got")" = "$calls" ]; then
        echo "ok: $name"
    else
        echo "FAIL: $name (exit status $got, expected $want; expected the calls:"
        echo "$calls"
        echo "got:"
        cat "$WORK/got"
        echo "output:"
        cat "$WORK/out.txt"
        echo ")"
        fails=$((fails + 1))
    fi
}
SA=$WORK/source-archive.sh
GIT=https://github.com/$REPO.git
DIRS="T/openfx-gmic-master-linux-20261226-0123456/sources T/openfx-gmic-master-macos-20261226-0123456/sources"

expect "publish: every package's sources/, in one call" 0 \
    "publish -R $REPO -n $GIT $DIRS" -- publish "$SA" "$WORK/pkg"
FAKE_FAIL=publish expect "publish fails: the step fails" 1 \
    "publish -R $REPO -n $GIT $DIRS" -- publish "$SA" "$WORK/pkg"
expect "a package without sources/: nothing published" 1 "" -- publish "$SA" "$WORK/bad"
expect "no package: nothing published" 1 "" -- publish "$SA" "$WORK/empty"
expect "stage (another branch): read-only" 0 \
    "stage -G -R $REPO -n $GIT -o T/stage $DIRS" -- stage "$SA" "$WORK/pkg"
FAKE_PUBLISHED='1111111111111111111111111111111111111111\n2222222\n' expect \
    "prune: the published commits and this run's, 30 days" 0 \
    "published -R $REPO
prune -G -R $REPO -d 30 $SHA 1111111111111111111111111111111111111111 2222222" -- prune "$SA"
FAKE_PUBLISHED='\n\n' expect "published lists no commit: nothing pruned" 1 "published -R $REPO" -- prune "$SA"
FAKE_FAIL=published expect "published fails: nothing pruned" 1 "published -R $REPO" -- prune "$SA"
FAKE_PUBLISHED='Warning: 1111111\n' expect "published prints a non-commit: nothing pruned" 1 \
    "published -R $REPO" -- prune "$SA"
FAKE_PUBLISHED='1111111\n' FAKE_FAIL=prune expect "prune fails: the step fails" 1 \
    "published -R $REPO
prune -G -R $REPO -d 30 $SHA 1111111" -- prune "$SA"

[ $fails = 0 ] || { echo "$fails failure(s)"; exit 1; }
echo "publish_sources: all passed"
