add_executable(CalcEngineTest
  CalcEngineTest.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcValue.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcLexer.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcBuiltins.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcParser.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcEngine.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcSolver.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcGraph.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcStorageFormat.cpp
)

target_include_directories(CalcEngineTest PRIVATE
  ${REPO_ROOT}/src/activities/calculator
)

target_link_libraries(CalcEngineTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcEngineTest)

add_executable(CalcUiTest
  CalcUiTest.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcEditor.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcLayout.cpp
)

target_include_directories(CalcUiTest PRIVATE
  ${REPO_ROOT}/src/activities/calculator
)

target_link_libraries(CalcUiTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcUiTest)

add_executable(CalcFontTest
  CalcFontTest.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcLayout.cpp
)

target_include_directories(CalcFontTest PRIVATE
  ${REPO_ROOT}/src/activities/calculator
  ${REPO_ROOT}/lib/EpdFont
)

target_compile_options(CalcFontTest PRIVATE -Wno-missing-field-initializers)

target_link_libraries(CalcFontTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcFontTest)

add_executable(CalcFoundationTest
  CalcFoundationTest.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcValue.cpp
  ${REPO_ROOT}/src/activities/calculator/CalcArena.cpp
)

target_include_directories(CalcFoundationTest PRIVATE
  ${REPO_ROOT}/src/activities/calculator
)

target_link_libraries(CalcFoundationTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcFoundationTest)
