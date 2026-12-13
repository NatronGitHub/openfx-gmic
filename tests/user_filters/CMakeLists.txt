# The user-filter suite (ctest), built with GMIC_BUILD_TESTS: user_filters_test.py renders the
# filters of functional/ and regression/'s case files with hostDemo and the build-tree bundle, and
# runs their checks, with the filters installed as the user filter file (user_filters, also with
# a copy of the standard library before them, and the clip changes on the ofxh module when openfx
# builds it, OFX_PYTHON_BINDINGS), as G'MIC's filter update file (user_filters_update_file) and as
# the user source (user_filters_user_source).
find_package(Python 3 COMPONENTS Interpreter)
if(NOT Python_Interpreter_FOUND)
  message(WARNING "the user-filter suite (tests/user_filters) not registered: it needs Python 3")
  return()
endif()
set(_suite "${Python_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/user_filters_test.py"
  --host "$<TARGET_FILE:hostDemo>" --plugins "${OFX_PLUGIN_BUILD_DIR}")
# (the ofxh module is built for the interpreter that FindPython found in openfx, the same one)
set(_ofxh)
if(TARGET ofxh)
  set(_ofxh --ofxh "$<TARGET_FILE_DIR:ofxh>")
endif()
# (user_filters: 3 renders of each filter on Linux, for the shortest render times that it prints;
# 1 elsewhere, which keeps the slower macOS and Windows jobs short)
set(_runs 1)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_runs 3)
endif()
add_test(NAME user_filters COMMAND ${_suite} --stdlib "${GMIC_SRC_DIR}/gmic_stdlib_community.h" --runs ${_runs} ${_ofxh})
add_test(NAME user_filters_update_file COMMAND ${_suite} --update-file --runs 1)
add_test(NAME user_filters_user_source COMMAND ${_suite} --user-source --runs 1)
set_tests_properties(user_filters user_filters_update_file user_filters_user_source PROPERTIES TIMEOUT 1800)
