#!/bin/bash
# Render FFT-based filters on a 720x576 image (not a power of two, which CImg's own FFT rejects)
# with a G'MIC command-line interpreter built from the sources of a CMake build with the default
# FFT (pocketfft, cimg_use_pocketfft): FFT round trip, Fourier Transform, Bandpass (each filter must
# give a 720x576 first image, and G'MIC print nothing else).
# Usage: fft_smoke.sh <gmic>
# <gmic>: the interpreter, the build's gmic_cli (tests/functional/CMakeLists.txt, which runs this
# test through ctest; on Windows, through bash).
# (tr -d '\r': on Windows, G'MIC's output has CRLF line ends)
set -euo pipefail
G=$1
in="srand 1 720,576,1,3 rand 0,255 b 2"
err=$("$G" -v -1 $in +fft ifft[-2,-1] k[0,-2] sub[0] [1] abs[0] echo '{0,iM}' 2>&1 | tr -d '\r')
echo "FFT round trip on 720x576: max error $err"
awk -v e="$err" 'BEGIN { exit !(e + 0 == e && e < 1e-3) }' || { echo "Error: FFT round trip failed"; exit 1; }
for f in "fx_fourier_transform 0" "fx_bandpass 0,20,0,0"; do
    out=$("$G" -v -1 $in $f echo '{0,w}x{0,h}' 2>&1 | tr -d '\r') || { echo "$out"; echo "Error: $f failed"; exit 1; }
    [ "$out" = 720x576 ] || { echo "$out"; echo "Error: $f did not give a 720x576 image"; exit 1; }
    echo "$f on 720x576: $out"
done
