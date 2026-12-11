#!/bin/bash
# Build static zlib, libpng and FFTW 3 (double precision, with its threads library) archives with
# -fPIC into <prefix>, for linking into GMIC.ofx on Linux and macOS (distributions' archives are
# often built without -fPIC, and cannot go into a shared object). The tarballs are sha256-checked.
# On macOS, MACOSX_DEPLOYMENT_TARGET (e.g. 14.0) is honoured by the compiler, and GNU sed is
# also installed, as <prefix>/bin/gsed: a build tool, for the install step's osxDeploy.sh.
# Usage: build_static_deps.sh <prefix>
# then build GMIC.ofx with PKG_CONFIG_PATH=<prefix>/lib/pkgconfig.
# build_static_deps.sh --fetch <dir> only downloads and checks the source tarballs of the
# libraries linked into GMIC.ofx into <dir> (for the release, which publishes them).
set -euo pipefail

FETCH_ONLY=
if [ $# = 2 ] && [ "$1" = --fetch ]; then
    FETCH_ONLY=1
    shift
fi
if [ $# != 1 ]; then
    echo "Usage: $0 [--fetch] <prefix>"
    exit 1
fi
mkdir -p "$1"
PREFIX=$(cd "$1" && pwd)
WORK=$(mktemp -d "${TMPDIR:-/tmp}/deps.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)
if [ "$JOBS" -gt 4 ]; then JOBS=4; fi

ZLIB=zlib-1.3.1
ZLIB_URL=https://github.com/madler/zlib/releases/download/v1.3.1/$ZLIB.tar.gz
ZLIB_SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
LIBPNG=libpng-1.6.59
LIBPNG_URL=https://download.sourceforge.net/libpng/$LIBPNG.tar.xz
LIBPNG_SHA256=d80dd2a38a37f803cb9b6ac7b14bd6e74ddc3b654780a8380bdf93523fdb4389
FFTW=fftw-3.3.11
FFTW_URL=https://www.fftw.org/$FFTW.tar.gz
FFTW_SHA256=5630c24cdeb33b131612f7eb4b1a9934234754f9f388ff8617458d0be6f239a1
GNUSED=sed-4.9
GNUSED_URL=https://ftpmirror.gnu.org/gnu/sed/$GNUSED.tar.xz
GNUSED_SHA256=6e226b732e1cd739464ad6862bd1a1aba42d7982922da7a53519631d24975181

sha256() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
DL=$WORK # where fetch puts the tarballs
fetch() { # fetch <url> <sha256> <file>
    curl -f --retry 5 --retry-all-errors -L -s -S -o "$DL/$3" "$1"
    sum=$(sha256 "$DL/$3")
    [ "$sum" = "$2" ] || { echo "$3: sha256 $sum, expected $2"; exit 1; }
}

if [ -n "$FETCH_ONLY" ]; then
    DL=$PREFIX
    fetch "$ZLIB_URL" "$ZLIB_SHA256" "$ZLIB.tar.gz"
    fetch "$LIBPNG_URL" "$LIBPNG_SHA256" "$LIBPNG.tar.xz"
    fetch "$FFTW_URL" "$FFTW_SHA256" "$FFTW.tar.gz"
    exit 0
fi

fetch "$ZLIB_URL" "$ZLIB_SHA256" "$ZLIB.tar.gz"
tar -C "$WORK" -xzf "$WORK/$ZLIB.tar.gz"
(cd "$WORK/$ZLIB" && CFLAGS="-O2 -fPIC" ./configure --static --prefix="$PREFIX" && make -j"$JOBS" && make install)

fetch "$LIBPNG_URL" "$LIBPNG_SHA256" "$LIBPNG.tar.xz"
tar -C "$WORK" -xJf "$WORK/$LIBPNG.tar.xz"
(cd "$WORK/$LIBPNG" && ./configure --prefix="$PREFIX" --disable-shared --enable-static --with-pic \
     CFLAGS="-O2" CPPFLAGS="-I$PREFIX/include" LDFLAGS="-L$PREFIX/lib" &&
 make -j"$JOBS" && make install)

# FFTW: the SIMD kernels of x86-64 (selected at run time from the CPU's features); none for
# aarch64 (NEON is single precision only, and G'MIC uses double precision). (${a[@]+...}: bash
# 3.2, macOS's, fails on an empty "${a[@]}" with set -u.)
simd=()
case "$(uname -m)" in
    x86_64|amd64) simd=(--enable-sse2 --enable-avx --enable-avx2) ;;
esac
fetch "$FFTW_URL" "$FFTW_SHA256" "$FFTW.tar.gz"
tar -C "$WORK" -xzf "$WORK/$FFTW.tar.gz"
(cd "$WORK/$FFTW" && ./configure --prefix="$PREFIX" --disable-shared --enable-static --with-pic \
     --enable-threads --disable-fortran --disable-doc ${simd[@]+"${simd[@]}"} CFLAGS="-O3" &&
 make -j"$JOBS" && make install)

if [ "$(uname -s)" = Darwin ]; then
    fetch "$GNUSED_URL" "$GNUSED_SHA256" "$GNUSED.tar.xz"
    tar -C "$WORK" -xJf "$WORK/$GNUSED.tar.xz"
    (cd "$WORK/$GNUSED" && ./configure --prefix="$PREFIX" --program-prefix=g --disable-nls &&
     make -j"$JOBS" && make install)
    "$PREFIX/bin/gsed" --version | sed -n 1p
fi

ls "$PREFIX/lib/libz.a" "$PREFIX/lib/libpng16.a" "$PREFIX/lib/libfftw3.a" "$PREFIX/lib/libfftw3_threads.a"
echo "PKG_CONFIG_PATH=$PREFIX/lib/pkgconfig"
