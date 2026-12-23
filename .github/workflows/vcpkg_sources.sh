#!/bin/bash
# The upstream sources of vcpkg ports, for the corresponding source of the MSVC bundles (see
# "Weekly packages" in ci.yml): for each port, the archive that its portfile fetches with
# vcpkg_from_github at the commit of a vcpkg git directory (vcpkg.json's builtin-baseline),
# downloaded and checked against the portfile's SHA-512, as a
# "vcpkg/<owner>-<repo>-<ref>.tar.gz<TAB><sha256><TAB><url>" line for Natron's
# tools/license/source-archive.sh collect -f; and the archive's top-level LICENSE (or COPYING)
# files, as <licence dir>/<port>/<file>. A port that fetches its sources otherwise (another
# vcpkg_from_*, or more than one) fails. Its other downloads (vcpkg_download_distfile) are not
# listed: those of zlib and libpng are only for features that vcpkg.json doesn't ask for (libpng's
# apng patch).
# Usage: vcpkg_sources.sh <vcpkg git dir> <licence dir> <port>... > <file of -f lines>
# The git directory needs only the commit (a --filter fetch): git show fetches the files it reads.
set -euo pipefail

[ $# -ge 3 ] || { sed -n '2,/^set -e/{/^#/p;}' "$0" >&2; exit 2; }
vcpkg=$1 licences=$2
shift 2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for port; do
    portfile=$(git -C "$vcpkg" show "HEAD:ports/$port/portfile.cmake")
    version=$(git -C "$vcpkg" show "HEAD:ports/$port/vcpkg.json" | python3 -c '
import json, sys
m = json.load(sys.stdin)
print(next(m[k] for k in ("version", "version-semver", "version-date", "version-string") if k in m))')
    if [ "$(grep -c -E '^[[:space:]]*vcpkg_from_[a-z]+\(' <<< "$portfile" || true)" != 1 ] ||
        ! grep -q -E '^[[:space:]]*vcpkg_from_github\(' <<< "$portfile"; then
        echo "FAIL: ports/$port/portfile.cmake does not fetch its sources with one vcpkg_from_github" >&2; exit 1
    fi
    # REPO, REF and SHA512 of the vcpkg_from_github call (REF may be quoted and use ${VERSION})
    field() {
        awk -v k="$1" '/vcpkg_from_github\(/ { on = 1 } on && $1 == k { print $2; exit } on && /\)/ { on = 0 }' <<< "$portfile" |
            tr -d '"'
    }
    repo=$(field REPO) ref=$(field REF) sha512=$(field SHA512)
    ref=${ref//\$\{VERSION\}/$version}
    [[ "$repo" =~ ^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$ ]] && [[ "$ref" =~ ^[A-Za-z0-9._/-]+$ ]] &&
        [[ "$sha512" =~ ^[0-9a-f]{128}$ ]] ||
        { echo "FAIL: ports/$port: REPO '$repo', REF '$ref', SHA512 '$sha512'" >&2; exit 1; }
    # (vcpkg_from_github's URL and file name)
    url=https://github.com/$repo/archive/$ref.tar.gz
    name=${repo//\//-}-${ref//\//-}.tar.gz
    curl -f --retry 5 --retry-all-errors -L -s -S -o "$work/$name" "$url"
    echo "$sha512  $work/$name" | sha512sum -c - >&2
    printf 'vcpkg/%s\t%s\t%s\n' "$name" "$(sha256sum "$work/$name" | cut -d' ' -f1)" "$url"
    # the licence: the top directory's LICENSE* or COPYING* files
    files=$(tar -tzf "$work/$name" | grep -E '^[^/]+/(LICENSE|COPYING)[^/]*$' || true)
    [ -n "$files" ] || { echo "FAIL: $name has no top-level LICENSE or COPYING" >&2; exit 1; }
    mkdir -p "$licences/$port"
    # shellcheck disable=SC2086
    tar -xzf "$work/$name" -C "$licences/$port" --strip-components=1 $files
    ls "$licences/$port" >&2
done
