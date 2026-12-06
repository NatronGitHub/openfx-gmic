# Regression tests (ctest), built with GMIC_BUILD_TESTS. Each reproduces one past bug and names
# its issue, or the upstream issue and the local patch that works around it. (gmic_fix_tests.sh,
# next to this file, is a CI step of its own, not a ctest test.)

# plugin_unload (https://github.com/NatronGitHub/openfx/issues/385, the pocketfft part:
# https://github.com/NatronGitHub/openfx-gmic/issues/265): openfx's plugin-unload-test
# (Support/tests/regression/PluginUnloadTest.cpp, not on Windows) loads GMIC.ofx, lists its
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
