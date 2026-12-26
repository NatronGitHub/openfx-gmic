# Functional tests (ctest), built with GMIC_BUILD_TESTS: each checks a contract (the filter
# definitions as G'MIC-Qt reads them, the point() arguments, the FFT, the plug-in versions).
# render_plugins.py, next to this file, is a CI step of its own (it needs the installed bundle and
# a plug-in list), not a ctest test. The other tests are scripts: on Windows, they run through bash
# (see below).

# parser_test: the rules of Helpers/gmic_parser.cpp that read the command definitions, the reader
# of G'MIC-Qt's faves file (#185), the labels and the randomized parameters; also value() in a
# locale with a decimal comma (fr_FR or de_DE, "skipped" if the system has none: CI generates
# fr_FR.UTF-8). Built from the Helpers only, without G'MIC.
add_executable(parser_test parser_test.cpp
  ../../Helpers/gmic_parser.cpp ../../Helpers/gmic_faves.cpp ../../Helpers/gmic_string.cpp ../../Helpers/gmic_log.cpp)
target_include_directories(parser_test PRIVATE ../../Helpers)
add_test(NAME parser COMMAND parser_test)

# point_args_test: the point() arguments that give the point handles (#176), and the style they give
# them, which no other test sees (hostDemo has no overlays). ofxCore.h from openfx/include.
add_executable(point_args_test point_args_test.cpp
  ../../Helpers/gmic_parser.cpp ../../Helpers/gmic_point_style.cpp ../../Helpers/gmic_string.cpp ../../Helpers/gmic_log.cpp)
target_include_directories(point_args_test PRIVATE ../../Helpers ../../openfx/include)
add_test(NAME point_args COMMAND point_args_test)

# filter_ids: the lister of a filter file's identifiers, commands and parameters that
# .github/workflows/renamed_ids.py compiles and runs on each G'MIC bump (gmic_renamed_ids.txt);
# built here so that a change of the parser that breaks it shows. Not a test of its own.
add_executable(filter_ids ../../.github/workflows/filter_ids.cpp
  ../../Helpers/gmic_parser.cpp ../../Helpers/gmic_string.cpp ../../Helpers/gmic_log.cpp)
target_include_directories(filter_ids PRIVATE ../../Helpers)

foreach(_t parser_test point_args_test filter_ids)
  set_target_properties(${_t} PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${_t} PRIVATE -Wall -Wextra)
  elseif(MSVC)
    # (parser_test's texts have UTF-8 characters)
    target_compile_options(${_t} PRIVATE /utf-8)
  endif()
endforeach()
# The script tests (here and gmic_fix_tests in tests/regression) run through the bash of the PATH
# on Windows (#385): Git for Windows' in CI's MSVC jobs, MSYS2's in the UCRT64 job; not System32's
# bash.exe or the WindowsApps alias, WSL's launchers, which run Linux programs. Without one, they
# and gmic_cli are left out.
set(_sh "")
if(WIN32)
  find_program(GMIC_BASH bash)
  string(TOLOWER "${GMIC_BASH}" _bash)
  if(NOT GMIC_BASH OR _bash MATCHES "/(system32|windowsapps)/")
    message(WARNING "no bash (Git for Windows' or MSYS2's) in the PATH: check_versions, fft_smoke and gmic_fix_tests not registered")
    return()
  endif()
  set(_sh "${GMIC_BASH}")
endif()

# check_versions: the check that describe_plugins.sh runs on the plug-in versions (G'MIC's
# major.minor)
add_test(NAME check_versions COMMAND ${_sh} "${CMAKE_CURRENT_SOURCE_DIR}/check_versions_test.sh" "${PROJECT_SOURCE_DIR}")

# publish_sources: the commands that ci.yml's sources and sources-prune jobs run with Natron's
# source-archive.sh (.github/workflows/publish_sources.sh), on a fake. The script runs on an Ubuntu
# runner only, so the test needs zip and unzip, and isn't registered on Windows.
find_program(GMIC_ZIP zip)
find_program(GMIC_UNZIP unzip)
if(NOT WIN32 AND GMIC_ZIP AND GMIC_UNZIP)
  add_test(NAME publish_sources COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/publish_sources_test.sh" "${PROJECT_SOURCE_DIR}")
else()
  message(STATUS "no zip and unzip, or Windows: publish_sources not registered")
endif()

# gmic_cli: G'MIC's command-line interpreter, built from the build's sources (the patched CImg.h
# and gmic.cpp, and the build's standard library), for fft_smoke.sh and tests/regression's
# gmic_fix_tests.sh. Only with FFT=pocketfft, the default (fft_smoke.sh checks it), and
# GMIC_BUILD_CLI (CMakeLists.txt). -O1 -w (GCC and Clang; MSVC: /w, at the build type's
# optimization, as /O1 conflicts with the /RTC1 of Debug builds): a test tool, built quickly, as
# G'MIC's own warnings are not ours.
if(NOT GMIC_FFT STREQUAL "pocketfft")
  message(STATUS "FFT=${GMIC_FFT}: no gmic_cli, fft_smoke and gmic_fix_tests (they need FFT=pocketfft)")
  return()
endif()
if(NOT GMIC_BUILD_CLI)
  message(STATUS "GMIC_BUILD_CLI=OFF: no gmic_cli, fft_smoke and gmic_fix_tests")
  return()
endif()
# (extracted at every configure, as the other sources: the tarball may change, not GMICVER)
set(_cli_dir "${CMAKE_CURRENT_BINARY_DIR}/gmic_cli_src")
file(ARCHIVE_EXTRACT INPUT "${_gmic_tarball}" DESTINATION "${_cli_dir}"
  PATTERNS "gmic-${GMICVER}/src/gmic_cli.cpp")
find_package(Threads REQUIRED)
add_executable(gmic_cli "${GMIC_SRC_DIR}/gmic.cpp" "${_cli_dir}/gmic-${GMICVER}/src/gmic_cli.cpp")
set_source_files_properties("${GMIC_SRC_DIR}/gmic.cpp" PROPERTIES
  COMPILE_DEFINITIONS "gmic_core;cimg_use_zlib;cimg_use_pocketfft")
# (cimg_use_abort, as for the plug-in and G'MIC's own builds: without it, CImg has no catch in its
# parallel loops, so an error in a run() of a parallel fill ended the process with std::terminate)
target_compile_definitions(gmic_cli PRIVATE cimg_display=0 cimg_use_abort)
set_target_properties(gmic_cli PROPERTIES CXX_STANDARD ${OFX_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
target_include_directories(gmic_cli PRIVATE "${GMIC_SRC_DIR}")
# pocketfft_hdronly.h as for the plug-in (CMakeLists.txt)
supportext_pocketfft(gmic_cli ${GMIC_POCKETFFT_THREADS})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(gmic_cli PRIVATE -O1 -w)
endif()
# (gmic.cpp has more sections than COFF allows without /bigobj or -mbig-obj, as for the plug-in)
if(MSVC)
  target_compile_definitions(gmic_cli PRIVATE NOMINMAX)
  target_compile_options(gmic_cli PRIVATE /bigobj /w)
elseif((MINGW OR CYGWIN) AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(gmic_cli PRIVATE -Wa,-mbig-obj)
endif()
# zlib (and libpng, unused) as the plug-in finds them (CMakeLists.txt: FindZLIB with MSVC,
# pkg-config elsewhere)
if(TARGET PkgConfig::GMIC_DEPS)
  target_link_libraries(gmic_cli PRIVATE PkgConfig::GMIC_DEPS Threads::Threads)
else()
  target_link_libraries(gmic_cli PRIVATE ZLIB::ZLIB Threads::Threads)
endif()
# OpenMP as in the plug-in, so that gmic_fix_tests' checks of the results with several threads
# (cimg-patchmatch-grid.sh) can fail (gmic_target_openmp, CMakeLists.txt). MSVC: its runtime,
# vcomp140.dll, is copied next to gmic_cli.exe
gmic_target_openmp(gmic_cli)
if(OFX_USE_OPENMP AND MSVC)
  add_custom_command(TARGET gmic_cli POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${GMIC_VCOMP_DLL}" "$<TARGET_FILE_DIR:gmic_cli>" VERBATIM)
endif()

# fft_smoke: the default FFT (pocketfft) on a 720x576 image, not a power of two (which CImg's own
# FFT rejects): FFT round trip, Fourier Transform, Bandpass
add_test(NAME fft_smoke COMMAND ${_sh} "${CMAKE_CURRENT_SOURCE_DIR}/fft_smoke.sh" "$<TARGET_FILE:gmic_cli>")
set_tests_properties(fft_smoke PROPERTIES TIMEOUT 600)
