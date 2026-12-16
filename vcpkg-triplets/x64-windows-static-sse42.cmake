# x64 with static libraries and the static C runtime (/MT), as vcpkg's x64-windows-static, for an
# x86-64 processor with SSE4.2 (x86-64-v2), the baseline of Natron's x86-64 packages: the libraries
# linked into the plug-in are compiled as it is (OFX_X86_64_V2, on by default, see README), since
# vcpkg builds its ports outside the project's CMake. vcpkg appends these flags to its default ones.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_C_FLAGS "/arch:SSE4.2")
set(VCPKG_CXX_FLAGS "/arch:SSE4.2")
