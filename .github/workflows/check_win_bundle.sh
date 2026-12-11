#!/bin/bash
# Check one architecture folder of a Windows MSVC GMIC.ofx.bundle, with dumpbin and mt (from an
# MSVC developer environment, under Git for Windows' bash): it has GMIC.ofx and vcomp140.dll only;
# GMIC.ofx is a <machine> image (AMD64, ARM64 or ARM64X) that imports VCOMP140 and Windows system
# DLLs only (no C++ runtime, zlib, libpng, FFTW or libcurl DLL) and lists vcomp140.dll in its embedded
# manifest; the bundle has vcomp140.dll's notice.
# Usage: check_win_bundle.sh <GMIC.ofx.bundle> <architecture folder> <machine>
set -euo pipefail
bundle=$1 dir=$1/Contents/$2 want=$3
d() { MSYS2_ARG_CONV_EXCL='*' dumpbin -nologo "$@" | tr -d '\r'; }
ls -l "$dir"
[ "$(ls "$dir" | tr '\n' ' ')" = "GMIC.ofx vcomp140.dll " ] || { echo "FAIL: $dir must have GMIC.ofx and vcomp140.dll only"; exit 1; }
ofx=$(cygpath -w "$dir/GMIC.ofx")
deps=$(d -dependents "$ofx" | sed -n '/has the following dependencies/,/Summary/p' | grep -iE '^ +[^ ]+\.dll$' |
       tr -d ' ' | tr '[:lower:]' '[:upper:]' | sort | tr '\n' ' ')
echo "$dir/GMIC.ofx imports: $deps"
for dll in $deps; do
    case $dll in
        KERNEL32.DLL|USER32.DLL|GDI32.DLL|ADVAPI32.DLL|SHELL32.DLL|VCOMP140.DLL) ;;
        *) echo "FAIL: GMIC.ofx must import only VCOMP140 and Windows system DLLs, not $dll"; exit 1 ;;
    esac
done
case " $deps" in *" VCOMP140.DLL "*) ;; *) echo "FAIL: GMIC.ofx doesn't import VCOMP140 (OpenMP)"; exit 1 ;; esac
machine=$(d -headers "$ofx" | grep -m1 ' machine ' | sed 's/^ *//; s/ *$//')
echo "$dir/GMIC.ofx: $machine"
case $want in
    AMD64) echo "$machine" | grep -q '8664 machine (x64)' ;;
    ARM64X) echo "$machine" | grep -q 'AA64 machine (ARM64) (ARM64X)' ;;
    ARM64) echo "$machine" | grep -q 'AA64 machine (ARM64)$' ;;
esac || { echo "FAIL: $dir/GMIC.ofx is not $want"; exit 1; }
MSYS2_ARG_CONV_EXCL='*' mt -nologo "-inputresource:$ofx;#2" -out:GMIC.ofx.manifest
grep -q 'file name="vcomp140.dll"' GMIC.ofx.manifest || { echo "FAIL: no vcomp140.dll in GMIC.ofx's manifest"; exit 1; }
rm -f GMIC.ofx.manifest
[ -f "$bundle/Contents/Resources/vcomp140-NOTICE.txt" ] || { echo "FAIL: no vcomp140-NOTICE.txt in Contents/Resources"; exit 1; }
