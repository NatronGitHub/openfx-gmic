#!/bin/bash
# The corresponding source of the weekly packages on this repository's own GitHub releases (see
# "Corresponding source" in ci.yml), with Natron's tools/license/source-archive.sh at NATRON_CI:
#   publish_sources.sh publish SOURCE_ARCHIVE PKG_DIR
#       Before weekly-publish: "source-archive.sh publish" (stage -G, upload, check -G) on the
#       sources/ of every weekly zip in PKG_DIR/*/ (the pkg-* artifacts): it uploads what the
#       natron-sources release lacks of the folder openfx-gmic-<commit> (no upstream file is
#       uploaded here: see "Corresponding source" in ci.yml), then checks the folder there and
#       each upstream file on Natron's mirrors. Fails if PKG_DIR has no zip, or a zip has no
#       sources/: no package is published without its source.
#   publish_sources.sh stage SOURCE_ARCHIVE PKG_DIR
#       The same, read-only ("source-archive.sh stage -G" into a temporary directory): a check, on
#       a dispatch on another branch.
#   publish_sources.sh prune SOURCE_ARCHIVE
#       After weekly-publish: "source-archive.sh prune -G" deletes the natron-sources folders
#       uploaded more than 30 days ago whose commit no bundle on the releases has any more
#       ("source-archive.sh published": the SOURCES.txt and the dated assets of natron_testing,
#       whose retention always keeps the two newest of each platform, so their folders stay too),
#       never this run's. A failed, empty or malformed published list fails before anything is
#       deleted.
# Reads GITHUB_REPOSITORY (OWNER/NAME), GITHUB_SHA and RUNNER_TEMP; source-archive.sh's gh needs
# GH_TOKEN, with contents: write for publish and prune.
set -euo pipefail

die() { echo "::error::$*"; exit 1; }
[ $# -ge 2 ] || { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
mode=$1 sa=$2
repo=${GITHUB_REPOSITORY:?OWNER/NAME}
sha=${GITHUB_SHA:?the commit}
[[ $sha =~ ^[0-9a-f]{40}$ ]] || die "GITHUB_SHA is not a commit: $sha"

case $mode in
publish | stage)
    [ $# -eq 3 ] || die "usage: $0 $mode SOURCE_ARCHIVE PKG_DIR"
    work=$(mktemp -d "${RUNNER_TEMP:-/tmp}/sources.XXXXXX")
    dirs=()
    shopt -s nullglob
    for z in "$3"/*/*.zip; do
        d=$work/$(basename "$z" .zip)
        mkdir "$d"
        unzip -q "$z" 'sources/*' -d "$d" || die "$z has no sources/"
        dirs+=("$d/sources")
    done
    [ ${#dirs[@]} -gt 0 ] || die "no weekly package in $3/*/"
    git=https://github.com/$repo.git
    if [ "$mode" = publish ]; then
        bash "$sa" publish -R "$repo" -n "$git" "${dirs[@]}"
    else
        bash "$sa" stage -G -R "$repo" -n "$git" -o "$work/stage" "${dirs[@]}"
        du -sh "$work/stage"
    fi
    ;;
prune)
    [ $# -eq 2 ] || die "usage: $0 prune SOURCE_ARCHIVE"
    published=$(bash "$sa" published -R "$repo")
    # (this run's commit first: its folder was just uploaded)
    commits=("$sha")
    while read -r c; do
        [ -n "$c" ] || continue
        [[ $c =~ ^[0-9a-f]{7,40}$ ]] || die "not a commit in source-archive.sh published's list: $c"
        commits+=("$c")
    done <<< "$published"
    # (an empty list would prune every folder older than 30 days: never)
    [ ${#commits[@]} -gt 1 ] || die "source-archive.sh published listed no commit: nothing pruned"
    bash "$sa" prune -G -R "$repo" -d 30 "${commits[@]}"
    ;;
*) die "unknown command $mode (publish, stage or prune)" ;;
esac
