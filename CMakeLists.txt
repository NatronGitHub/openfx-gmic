# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-gmic <https://github.com/NatronGitHub/openfx-gmic>,
# Copyright (C) 2013-2018 INRIA
#
# openfx-gmic is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# openfx-gmic is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with openfx-gmic.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

# CMake build of the legacy GMIC.ofx.bundle (branch legacy-2.5): the plug-in that Natron 2.5.0
# shipped, built from the same sources (G'MIC 2.8.4, the same filters and plug-in identifiers) with
# today's compilers. See README, "Legacy build".
#
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build                    # build/Plugins/GMIC.ofx.bundle
#   cmake --install build --prefix <dir>   # <dir>/OFX/Plugins/GMIC.ofx.bundle
#
# Dependencies: zlib (the compressed G'MIC standard library), libpng and FFTW 3 (Fourier
# transforms of any image size: CImg's own FFT only does powers of two), as in Natron 2.5.0's
# build, through pkg-config (MSVC: vcpkg's CMake packages). No libcurl: G'MIC downloads filter data
# with the system's curl command. OpenMP: openfx's ofx_target_openmp (MSVC: /openmp, with the
# redistributable vcomp140.dll in the bundle).
#
# Options: -DGMIC_TARBALL=<path> (a downloaded gmic_2.8.4.tar.gz), -DGMIC_STDLIB_GMIC=<path> (a
# downloaded gmic_stdlib_gmic.h), -DOFX_USE_OPENMP=OFF, -DOFX_LIBOMP_ROOT=<dir> (Apple clang),
# -DOFX_DEPLOY_BUNDLES=ON (macOS: copy the non-system libraries into the installed bundle),
# -DGMIC_STATIC_DEPS=OFF (Linux: link the shared zlib, libpng and FFTW), -DGMIC_ARM64X=... (MSVC
# Arm64X, see below).

cmake_minimum_required(VERSION 3.21...3.31)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Prevented in-tree build: use a build directory (cmake -B build).")
endif()

# macOS: the bundle runs on macOS 14.0 and later (set before project()); an explicit
# CMAKE_OSX_DEPLOYMENT_TARGET or MACOSX_DEPLOYMENT_TARGET wins.
if(CMAKE_HOST_APPLE AND NOT CMAKE_TOOLCHAIN_FILE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET
   AND "$ENV{MACOSX_DEPLOYMENT_TARGET}" STREQUAL "")
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.0 CACHE STRING "Minimum macOS version")
endif()

project(OpenFXGMIC CXX)

if(NOT EXISTS "${PROJECT_SOURCE_DIR}/openfx/cmake/OpenFX.cmake")
  message(FATAL_ERROR
    "\n submodule(s) are missing, please update your repository:\n"
    "  > git submodule update -i\n")
endif()

get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release or RelWithDebInfo" FORCE)
endif()

# openfx: the OFX headers (openfx::Api) and cmake/OpenFX.cmake (add_ofx_plugin,
# ofx_target_openmp, ofx_deploy_bundle). The plug-in uses the OFX C API only.
# GMIC_BUILD_TESTS (default OFF): also build openfx's hostDemo (HostSupport/examples, needs expat),
# the host of the render test (.github/workflows/render_plugins.sh); its path is written to
# ${CMAKE_BINARY_DIR}/hostDemo-path.txt.
option(GMIC_BUILD_TESTS "Build openfx's hostDemo, for the render test" OFF)
if(GMIC_BUILD_TESTS)
  set(OFX_BUILD_HOSTSUPPORT ON)
  set(BUILD_EXAMPLE_HOSTS ON)
endif()
add_subdirectory(openfx EXCLUDE_FROM_ALL)
if(GMIC_BUILD_TESTS)
  add_custom_target(gmic_test_host ALL DEPENDS hostDemo)
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/hostDemo-path.txt" CONTENT "$<TARGET_FILE:hostDemo>\n")
endif()

# ========================== G'MIC sources ==========================
#
# G'MIC 2.8.4's release tarball (only the MacPorts mirror still has it; gmic.eu is tried too), and
# gmic_stdlib_gmic.h from gmic-community's libcgmic at the commit of G'MIC 2.8.4 (the plug-in's
# fallback filter definitions), both checked against their SHA-256, downloaded into the build tree.
set(GMICVER 2.8.4)
set(GMICSRC_SHA256 b2a279bdf981595b30d8d7828fabf9a620cde06eae8db345a8cddf2160c25379)
set(GMICSRC "gmic_${GMICVER}.tar.gz")
# the release of this branch has a copy of both (last: once it is published)
set(GMIC_LEGACY_RELEASE_URL "https://github.com/NatronGitHub/openfx-gmic/releases/download/Natron-2.5.0-gmic-legacy")
set(GMICSRC_URLS
  "https://distfiles.macports.org/gmic/${GMICSRC}"
  "https://gmic.eu/files/source/${GMICSRC}"
  "${GMIC_LEGACY_RELEASE_URL}/${GMICSRC}")
set(GMICCOMMUNITYVERSION 6a9d0e344162af3376aee7b652721d972a070e6b)
set(GMIC_STDLIB_GMIC_SHA256 f2020c347e3135ff3907c78d4eade4632175b92fb4e859601d26c62788d31969)
set(GMIC_STDLIB_GMIC_URLS
  "https://raw.githubusercontent.com/GreycLab/gmic-community/${GMICCOMMUNITYVERSION}/libcgmic/gmic_stdlib_gmic.h"
  "${GMIC_LEGACY_RELEASE_URL}/gmic_stdlib_gmic.h")

set(GMIC_TARBALL "" CACHE FILEPATH "${GMICSRC}, downloaded there if missing")
set(GMIC_STDLIB_GMIC "" CACHE FILEPATH "gmic_stdlib_gmic.h, downloaded there if missing")

# gmic_fetch(<file> <sha256> <url>...): <file> if it has <sha256>, else downloaded from the first
# URL that gives it
function(gmic_fetch _file _sha256)
  if(EXISTS "${_file}")
    file(SHA256 "${_file}" _sum)
    if(_sum STREQUAL _sha256)
      return()
    endif()
    message(FATAL_ERROR "${_file}: checksum mismatch (got ${_sum}, expected ${_sha256}): remove it")
  endif()
  foreach(_url IN LISTS ARGN)
    message(STATUS "Fetching ${_url}")
    file(DOWNLOAD "${_url}" "${_file}.tmp" STATUS _status TLS_VERIFY ON INACTIVITY_TIMEOUT 60)
    list(GET _status 0 _code)
    if(_code EQUAL 0)
      file(SHA256 "${_file}.tmp" _sum)
      if(_sum STREQUAL _sha256)
        file(RENAME "${_file}.tmp" "${_file}")
        return()
      endif()
      message(WARNING "Checksum mismatch for ${_url} (got ${_sum})")
    else()
      message(WARNING "Could not download ${_url}: ${_status}")
    endif()
  endforeach()
  file(REMOVE "${_file}.tmp")
  message(FATAL_ERROR "Could not download a valid ${_file}")
endfunction()

if(GMIC_TARBALL)
  set(_tarball "${GMIC_TARBALL}")
else()
  set(_tarball "${CMAKE_BINARY_DIR}/${GMICSRC}")
endif()
gmic_fetch("${_tarball}" ${GMICSRC_SHA256} ${GMICSRC_URLS})
if(GMIC_STDLIB_GMIC)
  set(_stdlib_gmic "${GMIC_STDLIB_GMIC}")
else()
  set(_stdlib_gmic "${CMAKE_BINARY_DIR}/gmic_stdlib_gmic.h")
endif()
gmic_fetch("${_stdlib_gmic}" ${GMIC_STDLIB_GMIC_SHA256} ${GMIC_STDLIB_GMIC_URLS})

# The sources of the tarball (its gmic_libc.* are those of gmic-community's libcgmic at
# GMICCOMMUNITYVERSION, which the former Makefile downloaded), extracted into GMIC_SRC_DIR, never
# into the source directory.
set(GMICSOURCES CImg.h gmic.cpp gmic.h gmic_stdlib.h gmic_libc.cpp gmic_libc.h)
set(GMIC_SRC_DIR "${CMAKE_BINARY_DIR}/gmic")
set(_stamp "${GMIC_SRC_DIR}/sources.stamp")
set(_key "${GMICSRC_SHA256} ${GMIC_STDLIB_GMIC_SHA256} assign-defaults")
set(_old_key "")
if(EXISTS "${_stamp}")
  file(READ "${_stamp}" _old_key)
endif()
if(NOT _old_key STREQUAL _key)
  set(_extract "${CMAKE_BINARY_DIR}/gmic-extract")
  file(REMOVE_RECURSE "${_extract}")
  file(MAKE_DIRECTORY "${_extract}")
  set(_patterns "")
  foreach(_f IN LISTS GMICSOURCES)
    list(APPEND _patterns "gmic-${GMICVER}/src/${_f}")
  endforeach()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xzf "${_tarball}" ${_patterns}
    WORKING_DIRECTORY "${_extract}" RESULT_VARIABLE _r)
  if(NOT _r EQUAL 0)
    message(FATAL_ERROR "Could not extract the G'MIC sources from ${_tarball}")
  endif()
  # gmic.cpp's explicit instantiation of CImg<T>::assign() repeats the default arguments, which
  # MSVC rejects (C2572; GCC and clang accept it): removed, for every compiler (later G'MIC
  # versions don't have them)
  set(_gmic_cpp "${_extract}/gmic-${GMICVER}/src/gmic.cpp")
  file(READ "${_gmic_cpp}" _text)
  set(_old "const unsigned int size_y=1, \\\n                                    const unsigned int size_z=1, const unsigned int size_c=1);")
  set(_new "const unsigned int size_y, \\\n                                    const unsigned int size_z, const unsigned int size_c);")
  string(FIND "${_text}" "${_old}" _pos)
  if(_pos EQUAL -1)
    message(FATAL_ERROR "${_gmic_cpp}: the explicit instantiation of CImg<T>::assign() was not found")
  endif()
  string(REPLACE "${_old}" "${_new}" _text "${_text}")
  file(WRITE "${_gmic_cpp}" "${_text}")
  foreach(_f IN LISTS GMICSOURCES)
    configure_file("${_extract}/gmic-${GMICVER}/src/${_f}" "${GMIC_SRC_DIR}/${_f}" COPYONLY)
  endforeach()
  configure_file("${_stdlib_gmic}" "${GMIC_SRC_DIR}/gmic_stdlib_gmic.h" COPYONLY)
  file(REMOVE_RECURSE "${_extract}")
  file(WRITE "${_stamp}" "${_key}")
endif()
# A G'MIC header left in the source directory (e.g. by the former Makefile) would be included
# instead of GMIC_SRC_DIR's (#include "..." looks there first).
foreach(_f IN LISTS GMICSOURCES ITEMS gmic_stdlib_gmic.h)
  if(_f MATCHES "\\.h$" AND EXISTS "${PROJECT_SOURCE_DIR}/${_f}")
    message(FATAL_ERROR "${PROJECT_SOURCE_DIR}/${_f} would be used instead of ${GMIC_SRC_DIR}/${_f}: remove "
      "the G'MIC sources (CImg.h, gmic*.h, gmic*.cpp) from the source directory")
  endif()
endforeach()

# ========================== the plug-in ==========================

# the sources of the former GMIC_OFX/Makefile, and its Info.plist
add_ofx_plugin(GMIC
  INFO_PLIST GMIC_OFX/Info.plist
  SOURCES
    "${GMIC_SRC_DIR}/gmic.cpp"
    "${GMIC_SRC_DIR}/gmic_libc.cpp"
    gmic_plugin.cpp
    Helpers/gmic_parser.cpp
    Helpers/RFX_FileUtils.cpp
    Helpers/RFX_StringUtils.cpp)
target_include_directories(GMIC PRIVATE "${GMIC_SRC_DIR}" Helpers openfx/Examples/include)
# the definitions of the former GMIC_OFX/Makefile (CImg in its own namespace, so that it cannot
# clash with the CImg of other plug-ins loaded in the same host), without libcurl.
# (OFX_EXTENSIONS_NATRON and OFX_EXTENSIONS_NUKE come from openfx::Api, through add_ofx_plugin.)
target_compile_definitions(GMIC PRIVATE
  OFX_PLUGIN
  gmic_build
  gmic_is_parallel
  cimg_use_abort
  cimg_display=0
  "cimg_appname=\"gmic\""
  cimg_namespace_suffix=openfx_gmic
  cimg_verbosity=0
  cimg_library=cimg_library_openfx_gmic
  cimg_use_zlib
  cimg_use_png
  cimg_use_fftw3)
if(MSVC)
  target_compile_definitions(GMIC PRIVATE NOMINMAX)
endif()
# G'MIC needs NaN and infinities: no -ffinite-math-only (in -ffast-math and -Ofast), no /fp:fast
if(MSVC)
  target_compile_options(GMIC PRIVATE /fp:precise)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(GMIC PRIVATE -fno-finite-math-only)
endif()

# zlib, libpng and FFTW (with its threads)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  option(GMIC_STATIC_DEPS "Linux: link zlib, libpng and FFTW statically (GMIC.ofx needs only system libraries)" ON)
else()
  set(GMIC_STATIC_DEPS OFF)
endif()
if(MSVC)
  # vcpkg (vcpkg.json): static libraries with the x64-windows-static, arm64-windows-static and
  # arm64ec-windows-static triplets; fftw3's "threads" feature puts the threads into fftw3.lib
  find_package(ZLIB REQUIRED)
  find_package(PNG REQUIRED)
  find_package(FFTW3 CONFIG REQUIRED)
  target_link_libraries(GMIC PRIVATE PNG::PNG ZLIB::ZLIB FFTW3::fftw3)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GMIC_DEPS REQUIRED IMPORTED_TARGET libpng zlib fftw3)
  pkg_get_variable(_fftw3_libdir fftw3 libdir)
  if(GMIC_STATIC_DEPS)
    # the static archives (built with -fPIC, see .github/workflows/build_static_deps.sh), from the
    # pkg-config libdirs
    find_package(Threads REQUIRED)
    target_include_directories(GMIC PRIVATE ${GMIC_DEPS_STATIC_INCLUDE_DIRS})
    set(_dirs "")
    foreach(_module libpng zlib fftw3)
      pkg_get_variable(_libdir ${_module} libdir)
      list(APPEND _dirs ${_libdir})
    endforeach()
    list(APPEND _dirs ${GMIC_DEPS_STATIC_LIBRARY_DIRS})
    foreach(_lib fftw3_threads ${GMIC_DEPS_STATIC_LIBRARIES})
      if(_lib MATCHES "^(m|dl|pthread|rt|c)$")
        target_link_libraries(GMIC PRIVATE ${_lib})
        continue()
      endif()
      find_library(GMIC_STATIC_${_lib} NAMES lib${_lib}.a HINTS ${_dirs} NO_DEFAULT_PATH)
      if(NOT GMIC_STATIC_${_lib})
        message(FATAL_ERROR "GMIC_STATIC_DEPS: lib${_lib}.a not found in ${_dirs}: build it with "
          ".github/workflows/build_static_deps.sh <prefix> (then PKG_CONFIG_PATH=<prefix>/lib/pkgconfig), "
          "or configure with -DGMIC_STATIC_DEPS=OFF")
      endif()
      target_link_libraries(GMIC PRIVATE ${GMIC_STATIC_${_lib}})
    endforeach()
    target_link_libraries(GMIC PRIVATE Threads::Threads)
  else()
    # fftw3_threads has no pkg-config module: it is next to fftw3
    find_library(GMIC_FFTW3_THREADS fftw3_threads HINTS ${_fftw3_libdir} NO_DEFAULT_PATH)
    if(NOT GMIC_FFTW3_THREADS)
      message(FATAL_ERROR "fftw3_threads not found in ${_fftw3_libdir}")
    endif()
    target_link_libraries(GMIC PRIVATE ${GMIC_FFTW3_THREADS} PkgConfig::GMIC_DEPS)
  endif()
endif()

# OpenMP. MSVC: /openmp (OpenMP 2.0, which CImg supports), whose runtime, vcomp140.dll, is copied
# next to GMIC.ofx (CMake's FindOpenMP is not used with MSVC: it may pick /openmp:llvm, whose
# runtime isn't redistributable).
if(OFX_USE_OPENMP AND MSVC)
  target_compile_options(GMIC PRIVATE /openmp)
  target_compile_definitions(GMIC PRIVATE cimg_use_openmp)
  target_link_options(GMIC PRIVATE /NODEFAULTLIB:vcompd.lib)
  target_link_libraries(GMIC PRIVATE vcomp.lib)
elseif(OFX_USE_OPENMP)
  ofx_target_openmp(GMIC REQUIRED)
  target_compile_definitions(GMIC PRIVATE cimg_use_openmp)
endif()
# MSVC or Linux with OpenMP: GMIC_OFX/gmic_ofx_pin_openmp.cpp keeps vcomp140.dll or libgomp
# loaded until the process exits, else a host that unloads GMIC.ofx after a render crashes in the
# runtime's threads. (Not on macOS: libomp joins its threads when it is unloaded.)
if(OFX_USE_OPENMP AND (MSVC OR (UNIX AND NOT APPLE)))
  target_sources(GMIC PRIVATE GMIC_OFX/gmic_ofx_pin_openmp.cpp)
endif()
# MSVC with OpenMP: the redistributable vcomp140.dll of this compiler
# (VC/Redist/MSVC/<version>/<arch>/Microsoft.VC<nnn>.OpenMP/vcomp140.dll) is copied into
# Contents/<ARCHDIR> next to GMIC.ofx, and a manifest embedded into GMIC.ofx lists it as a file of
# the plug-in's private assembly, so that the loader takes that copy (hosts load plug-ins with
# LoadLibrary(<path>), which doesn't look for dependencies in the plug-in's directory).
# -DGMIC_VCOMP_DLL=<path> chooses another copy.
if(OFX_USE_OPENMP AND MSVC)
  # Arm64EC (and Arm64X) code uses the arm64 folder's vcomp140.dll, an Arm64X image, unless an
  # arm64ec folder exists. (An Arm64X GMIC.ofx gets the Arm64EC build's amd64 manifest, which ARM64
  # processes also accept.)
  string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" _vcomp_arch)
  string(TOLOWER "${CMAKE_CXX_FLAGS}" _flags)
  if(_flags MATCHES "(^| )[-/]arm64ec( |$)")
    set(_vcomp_arch arm64ec)
  endif()
  set(_vcomp_arches "${_vcomp_arch}")
  if(_vcomp_arch STREQUAL "x64")
    set(_manifest_arch amd64)
  elseif(_vcomp_arch STREQUAL "arm64")
    set(_manifest_arch arm64)
  elseif(_vcomp_arch STREQUAL "arm64ec")
    set(_vcomp_arches arm64ec arm64)
    set(_manifest_arch amd64)
  elseif(_vcomp_arch STREQUAL "x86")
    set(_manifest_arch x86)
  else()
    message(FATAL_ERROR "OpenMP with MSVC: no vcomp140.dll for '${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}' "
      "(configure with -DOFX_USE_OPENMP=OFF)")
  endif()
  if(NOT GMIC_VCOMP_DLL)
    set(_redist_dirs "")
    if(DEFINED ENV{VCToolsRedistDir})
      file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" _dir)
      list(APPEND _redist_dirs "${_dir}")
    endif()
    get_filename_component(_vc "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(_vc "${_vc}/../../../../../.." ABSOLUTE)
    file(GLOB _dirs LIST_DIRECTORIES true "${_vc}/Redist/MSVC/*")
    list(SORT _dirs COMPARE NATURAL ORDER DESCENDING)
    list(APPEND _redist_dirs ${_dirs})
    foreach(_dir IN LISTS _redist_dirs)
      foreach(_a IN LISTS _vcomp_arches)
        file(GLOB _dll "${_dir}/${_a}/Microsoft.VC*.OpenMP/vcomp140.dll")
        if(_dll)
          break()
        endif()
      endforeach()
      if(_dll)
        list(GET _dll 0 _dll)
        set(GMIC_VCOMP_DLL "${_dll}" CACHE FILEPATH "MSVC's OpenMP runtime, copied next to GMIC.ofx")
        break()
      endif()
    endforeach()
  endif()
  if(NOT GMIC_VCOMP_DLL OR NOT EXISTS "${GMIC_VCOMP_DLL}")
    message(FATAL_ERROR "OpenMP with MSVC: vcomp140.dll not found in the redistributable files of the compiler: "
      "configure with -DGMIC_VCOMP_DLL=<path>, or -DOFX_USE_OPENMP=OFF")
  endif()
  string(TOLOWER "${GMIC_VCOMP_DLL}" _dll)
  if(_dll MATCHES "debug_nonredist|/onecore/|openmp\\.llvm|debugopenmp|vcomp140d")
    message(FATAL_ERROR "GMIC_VCOMP_DLL=${GMIC_VCOMP_DLL} is not the redistributable vcomp140.dll")
  endif()
  message(STATUS "OpenMP (MSVC /openmp): ${GMIC_VCOMP_DLL} is copied next to GMIC.ofx (manifest: ${_manifest_arch})")
  configure_file(GMIC_OFX/GMIC.ofx.manifest.in "${CMAKE_BINARY_DIR}/GMIC.ofx.manifest" @ONLY)
  target_sources(GMIC PRIVATE "${CMAKE_BINARY_DIR}/GMIC.ofx.manifest")
  add_custom_command(TARGET GMIC POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${GMIC_VCOMP_DLL}" "$<TARGET_FILE_DIR:GMIC>/vcomp140.dll"
    VERBATIM)
  install(FILES "${GMIC_VCOMP_DLL}" RENAME vcomp140.dll
    DESTINATION "${PLUGIN_INSTALLDIR}/GMIC.ofx.bundle/Contents/${ARCHDIR}" COMPONENT GMIC)
endif()

# Arm64X (MSVC, two builds, https://learn.microsoft.com/windows/arm/arm64x-build): one GMIC.ofx with
# ARM64 and Arm64EC code, which loads in native ARM64 hosts and in Arm64EC hosts (and x64 hosts
# under emulation).
# - GMIC_ARM64X=ARM64: an ARM64 build, which also writes its linker inputs with their full paths
#   into GMIC_ARM64X_RSP (MSVC 17.11 or later: /LINKREPROFULLPATHRSP); it installs into Win-arm64;
# - GMIC_ARM64X=ARM64EC: an Arm64EC build (/arm64EC), configured after the ARM64 build, which links
#   GMIC.ofx with those inputs as an Arm64X image (/machine:arm64x); it installs into Win-arm64ec.
set(GMIC_ARM64X "" CACHE STRING "MSVC Arm64X: ARM64 (first build) or ARM64EC (second build); empty: no Arm64X")
set(GMIC_ARM64X_RSP "" CACHE FILEPATH "Arm64X: the linker inputs of the ARM64 build (written by it, read by the Arm64EC build)")
if(GMIC_ARM64X)
  if(NOT MSVC OR NOT GMIC_ARM64X MATCHES "^(ARM64|ARM64EC)$" OR NOT GMIC_ARM64X_RSP)
    message(FATAL_ERROR "GMIC_ARM64X=ARM64 or ARM64EC needs MSVC and GMIC_ARM64X_RSP=<file>")
  endif()
  string(TOUPPER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" _arch)
  if(NOT _arch STREQUAL GMIC_ARM64X)
    message(FATAL_ERROR "GMIC_ARM64X=${GMIC_ARM64X}, but the compiler targets ${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
  endif()
  if(GMIC_ARM64X STREQUAL "ARM64")
    target_link_options(GMIC PRIVATE "/LINKREPROFULLPATHRSP:${GMIC_ARM64X_RSP}")
  else()
    if(NOT EXISTS "${GMIC_ARM64X_RSP}")
      message(FATAL_ERROR "${GMIC_ARM64X_RSP} not found: build the GMIC_ARM64X=ARM64 configuration first")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${GMIC_ARM64X_RSP}")
    # UTF-16LE, one quoted input per line (also /manifestinput:..., left out: the Arm64EC build
    # embeds the same manifest)
    file(STRINGS "${GMIC_ARM64X_RSP}" _lines ENCODING UTF-16LE)
    set(_objs "")
    set(_libs "")
    foreach(_l IN LISTS _lines)
      string(STRIP "${_l}" _l)
      if(_l MATCHES "^\"(.*\\.[oO][bB][jJ])\"$")
        string(REPLACE "\\" "/" _f "${CMAKE_MATCH_1}")
        list(APPEND _objs "${_f}")
      elseif(_l MATCHES "^\"(.*\\.[lL][iI][bB])\"$")
        string(REPLACE "\\" "/" _f "${CMAKE_MATCH_1}")
        list(APPEND _libs "${_f}")
      endif()
    endforeach()
    if(NOT _objs)
      message(FATAL_ERROR "${GMIC_ARM64X_RSP}: no object files found")
    endif()
    list(LENGTH _objs _n_objs)
    list(LENGTH _libs _n_libs)
    message(STATUS "Arm64X: GMIC.ofx links the ${_n_objs} objects and ${_n_libs} libraries of the ARM64 build too")
    target_sources(GMIC PRIVATE ${_objs})
    target_link_options(GMIC PRIVATE /machine:arm64x ${_libs})
  endif()
endif()

# The resources (last: on macOS, ofx_plugin_resources signs the installed bundle), then the
# deployment of the non-system libraries (macOS, OFX_DEPLOY_BUNDLES)
# the icon, and the licences: the plug-in's and G'MIC's (COPYING: CeCILL-C or CeCILL v2.0), and
# FFTW's (GPL v2 or later, linked statically: the bundle as a whole is under the GPL)
set(GMIC_RESOURCES GMIC_OFX/GMIC.png COPYING Licence_CeCILL-C_V1-en.txt Licence_CeCILL_V2-en.txt GMIC_OFX/Licence_FFTW.txt)
if(OFX_USE_OPENMP AND MSVC)
  list(APPEND GMIC_RESOURCES GMIC_OFX/vcomp140-NOTICE.txt)
elseif(OFX_USE_OPENMP AND APPLE)
  # LLVM's libomp (Apache 2.0 with LLVM exceptions), copied into the bundle by OFX_DEPLOY_BUNDLES
  list(APPEND GMIC_RESOURCES GMIC_OFX/Licence_libomp.txt)
endif()
ofx_plugin_resources(GMIC ${GMIC_RESOURCES})
ofx_deploy_bundle(GMIC)
