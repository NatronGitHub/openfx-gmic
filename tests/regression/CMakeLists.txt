# Regression tests (ctest), built with GMIC_BUILD_TESTS. Each reproduces one past bug and names
# its issue, or the upstream issue and the local patch that works around it.

# plugin_unload (https://github.com/NatronGitHub/openfx/issues/385, the pocketfft part:
# https://github.com/NatronGitHub/openfx-gmic/issues/265): openfx's plugin-unload-test
# (Support/tests/regression/PluginUnloadTest.cpp, not on Windows) loads GMICn.ofx, lists its
# plug-ins without a host, checks that it has no thread-local variables (macOS: the
# MH_HAS_TLV_DESCRIPTORS flag, with which dyld never unloads it; Linux: a PT_TLS segment, which
# glibc unloads, but which reveals the same variables) and that dlclose() unloads it, twice (it
# must load again). The dependency makes the build build it (a test doesn't); "unload not
# checked:" (an image with Objective-C metadata, which dyld never unloads) is a failure here.
if(TARGET plugin-unload-test)
  add_dependencies(GMIC plugin-unload-test)
  add_test(NAME plugin_unload COMMAND plugin-unload-test "$<TARGET_FILE:GMIC>" "$<TARGET_FILE:GMIC>")
  set_tests_properties(plugin_unload PROPERTIES FAIL_REGULAR_EXPRESSION "unload not checked:" TIMEOUT 120)
endif()

# gmic_fix_tests (not on Windows: bash): the repros of the local fixes of G'MIC, CImg and
# gmic-community bugs (patches/, gmic_hotfixes.gmic), each naming its issue and the upstream one,
# with the build's G'MIC interpreter (gmic_cli, tests/functional/CMakeLists.txt: FFT=pocketfft
# only) and its standard library. It runs python3 (hotfix_blocks.py) from the PATH, and GNU
# coreutils' timeout (gtimeout on macOS with MacPorts' or Homebrew's coreutils). Not in COMMERCIAL
# builds: some repros run community filters, which their standard library leaves out.
if(TARGET gmic_cli AND NOT OFX_LICENSE STREQUAL "COMMERCIAL")
  find_program(GMIC_PYTHON3 python3)
  find_program(GMIC_TIMEOUT NAMES timeout gtimeout)
  if(GMIC_PYTHON3 AND GMIC_TIMEOUT)
    add_test(NAME gmic_fix_tests COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/gmic_fix_tests.sh"
      "$<TARGET_FILE:gmic_cli>" "${GMIC_SRC_DIR}/gmic_stdlib_community.h")
    set_tests_properties(gmic_fix_tests PROPERTIES TIMEOUT 1800 ENVIRONMENT "GMIC_TIMEOUT=${GMIC_TIMEOUT}")
  else()
    message(WARNING "gmic_fix_tests not registered: it needs python3 and timeout (or gtimeout)")
  endif()
endif()
