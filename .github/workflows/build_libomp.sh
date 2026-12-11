#!/bin/bash
# macOS: build LLVM's OpenMP runtime (libomp.dylib and omp.h, for Apple clang's -fopenmp) into
# <prefix>, for MACOSX_DEPLOYMENT_TARGET (default 14.0). Its install name is
# <prefix>/lib/libomp.dylib: with <prefix> /opt/local, the install step of an OFX_DEPLOY_BUNDLES
# build (openfx's osxDeploy.sh) copies it into the bundle. The tarballs are sha256-checked.
# Usage: build_libomp.sh <prefix>, then configure GMIC.ofx with -DOFX_LIBOMP_ROOT=<prefix>.
set -euo pipefail

if [ $# != 1 ]; then
    echo "Usage: $0 <prefix>"
    exit 1
fi
mkdir -p "$1"
PREFIX=$(cd "$1" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

LLVM_VERSION=21.1.7
URL=https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VERSION
OPENMP_SHA256=0f892ed2e85e1a9bc9f55699aec0a5a020c9f0a77ce8d29fb4cdf3aee1b72033
CMAKE_SHA256=f25ca011e4453ac035e940aa729d482d08eb83a91b4aaf1f230dc9ea28cadfa4

fetch() { # fetch <url> <sha256> <file>
    curl -f --retry 5 --retry-all-errors -L -s -S -o "$WORK/$3" "$1"
    sum=$(shasum -a 256 "$WORK/$3" | cut -d' ' -f1)
    [ "$sum" = "$2" ] || { echo "$3: sha256 $sum, expected $2"; exit 1; }
}
fetch "$URL/openmp-$LLVM_VERSION.src.tar.xz" $OPENMP_SHA256 openmp.tar.xz
fetch "$URL/cmake-$LLVM_VERSION.src.tar.xz" $CMAKE_SHA256 cmake.tar.xz
tar -C "$WORK" -xJf "$WORK/openmp.tar.xz"
tar -C "$WORK" -xJf "$WORK/cmake.tar.xz"
# the standalone build of openmp looks for LLVM's CMake modules in ../cmake
mv "$WORK/cmake-$LLVM_VERSION.src" "$WORK/cmake"

cmake -S "$WORK/openmp-$LLVM_VERSION.src" -B "$WORK/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}" \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_NAME_DIR="$PREFIX/lib" \
    -DLIBOMP_INSTALL_ALIASES=OFF -DOPENMP_ENABLE_LIBOMPTARGET=OFF -DLIBOMP_OMPD_SUPPORT=OFF \
    -DOPENMP_ENABLE_OMPT_TOOLS=OFF
cmake --build "$WORK/build" -j4
cmake --install "$WORK/build"

otool -D "$PREFIX/lib/libomp.dylib"
otool -l "$PREFIX/lib/libomp.dylib" | grep -A3 LC_BUILD_VERSION
ls "$PREFIX/include/omp.h"
