# Regression tests (ctest), built with GMIC_BUILD_TESTS. Each reproduces one past bug and names
# its issue, or the upstream issue and the local patch that works around it.

# plugin_unload (https://github.com/NatronGitHub/openfx/issues/385, the pocketfft part:
# https://github.com/NatronGitHub/openfx-gmic/issues/265): openfx's plugin-unload-test
# (Support/tests/regression/PluginUnloadTest.cpp, not on Windows) loads GMICn.ofx, lists its
# plug-ins without a host, checks that it has no thread-local variables (macOS: the
# MH_HAS_TLV_DESCRIPTORS flag, with which dyld never unloads it; Linux: a PT_TLS segment, which
# glibc unloads, but which reveals the same variables) and that dlclose() unloads it, twice (it
# must load again). The dependency makes the build build it (a test doesn't); "unload not
# checked:" (an image that dyld never unloads: Swift metadata, or Objective-C metadata outside an
# MH_BUNDLE; GMICn.ofx has neither) is a failure here.
if(TARGET plugin-unload-test)
  add_dependencies(GMIC plugin-unload-test)
  add_test(NAME plugin_unload COMMAND plugin-unload-test "$<TARGET_FILE:GMIC>" "$<TARGET_FILE:GMIC>")
  set_tests_properties(plugin_unload PROPERTIES FAIL_REGULAR_EXPRESSION "unload not checked:" TIMEOUT 120)
endif()

# gmic_fix_tests: the repros of the local fixes of G'MIC, CImg and gmic-community bugs (patches/,
# gmic_hotfixes.gmic), each naming its issue and the upstream one, with the build's G'MIC
# interpreter (gmic_cli, tests/functional/CMakeLists.txt: FFT=pocketfft only; on Windows, only with
# a bash, which runs the script) and its standard library. It runs Python 3 (hotfix_blocks.py, the
# interpreter that FindPython finds), and GNU coreutils' timeout (gtimeout on macOS with MacPorts'
# or Homebrew's coreutils; on Windows, the one next to bash, not System32's timeout.exe). Not in
# COMMERCIAL builds: some repros run community filters, which their standard library leaves out.
# GMIC_EXPECT_OPENMP (1 with OFX_USE_OPENMP, which makes gmic_cli's OpenMP REQUIRED): the script
# fails if its OpenMP probe finds one thread, instead of skipping the multi-thread checks (#441).
if(TARGET gmic_cli AND NOT OFX_LICENSE STREQUAL "COMMERCIAL")
  find_package(Python 3 COMPONENTS Interpreter)
  set(_sh "")
  set(_hints "")
  if(WIN32)
    set(_sh "${GMIC_BASH}")
    # (Git for Windows' bin/bash.exe is a launcher: its tools are in ../usr/bin)
    get_filename_component(_dir "${GMIC_BASH}" DIRECTORY)
    set(_hints "${_dir}" "${_dir}/../usr/bin")
  endif()
  find_program(GMIC_TIMEOUT NAMES timeout gtimeout HINTS ${_hints})
  if(Python_Interpreter_FOUND AND GMIC_TIMEOUT)
    add_test(NAME gmic_fix_tests COMMAND ${_sh} "${CMAKE_CURRENT_SOURCE_DIR}/gmic_fix_tests.sh"
      "$<TARGET_FILE:gmic_cli>" "${GMIC_SRC_DIR}/gmic_stdlib_community.h")
    set_tests_properties(gmic_fix_tests PROPERTIES TIMEOUT 1800
      ENVIRONMENT "GMIC_TIMEOUT=${GMIC_TIMEOUT};GMIC_PYTHON=${Python_EXECUTABLE};GMIC_EXPECT_OPENMP=$<BOOL:${OFX_USE_OPENMP}>")
  else()
    message(WARNING "gmic_fix_tests not registered: it needs Python 3 and timeout (or gtimeout)")
  endif()
endif()

# stdlib_gpl (GPL builds): the standard library that the build compiles in has none of the commands
# and filters of gmic_stdlib_gpl.txt (parts of G'MIC's library whose licence GPL-3.0 does not
# allow), and its text has the SHA-256 that gmic_stdlib_gpl.txt gives, the same on every platform.
# It runs with the patches' sh (GMIC_PATCH_SH) and the configure-time tool that decompresses the
# library (GMIC_STDLIB_TOOL, under the cross-compiling emulator if any: GMIC_STDLIB_TOOL_RUN).
# GMIC_STDLIB_GPL_CHECK=OFF (G'MIC's develop branch): no SHA-256 check. The community files that the
# list comes from are checked on a G'MIC bump, by .github/workflows/stdlib_gpl_files.sh (network).
if(OFX_LICENSE STREQUAL "GPL")
  set(_ver "")
  if(GMIC_STDLIB_GPL_CHECK)
    set(_ver "${GMICVER}")
  endif()
  add_test(NAME stdlib_gpl COMMAND "${GMIC_PATCH_SH}" "${CMAKE_CURRENT_SOURCE_DIR}/stdlib_gpl_test.sh"
    "${GMIC_SRC_DIR}/gmic_stdlib_community.h" "${PROJECT_SOURCE_DIR}/gmic_stdlib_gpl.txt" "${_ver}"
    ${GMIC_STDLIB_TOOL_RUN} "${GMIC_STDLIB_TOOL}")
  set_tests_properties(stdlib_gpl PROPERTIES TIMEOUT 120)
endif()
