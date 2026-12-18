set(CALC_CORE_SOURCES
  ${REPO_ROOT}/apps/calculator/CalcValue.cpp
  ${REPO_ROOT}/apps/calculator/CalcRational.cpp
  ${REPO_ROOT}/apps/calculator/CalcCas.cpp
  ${REPO_ROOT}/apps/calculator/CalcComplex.cpp
  ${REPO_ROOT}/apps/calculator/CalcUnit.cpp
  ${REPO_ROOT}/apps/calculator/CalcAlloc.cpp
  ${REPO_ROOT}/apps/calculator/CalcArena.cpp
  ${REPO_ROOT}/apps/calculator/CalcFormat.cpp
  ${REPO_ROOT}/apps/calculator/CalcLexer.cpp
  ${REPO_ROOT}/apps/calculator/CalcBuiltins.cpp
  ${REPO_ROOT}/apps/calculator/CalcParser.cpp
  ${REPO_ROOT}/apps/calculator/CalcEval.cpp
  ${REPO_ROOT}/apps/calculator/CalcMatrix.cpp
  ${REPO_ROOT}/apps/calculator/CalcStats.cpp
  ${REPO_ROOT}/apps/calculator/CalcCalculus.cpp
  ${REPO_ROOT}/apps/calculator/CalcEngine.cpp
  ${REPO_ROOT}/apps/calculator/CalcSolver.cpp
  ${REPO_ROOT}/apps/calculator/CalcGraph.cpp
  ${REPO_ROOT}/apps/calculator/CalcStorageFormat.cpp
)

add_executable(CalcEngineTest
  CalcEngineTest.cpp
  ${CALC_CORE_SOURCES}
)

target_include_directories(CalcEngineTest PRIVATE
  ${REPO_ROOT}/apps/calculator
)

target_link_libraries(CalcEngineTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcEngineTest)

add_executable(CalcUiTest
  CalcUiTest.cpp
  ${REPO_ROOT}/apps/calculator/CalcEditor.cpp
  ${REPO_ROOT}/apps/calculator/CalcLayout.cpp
)

target_include_directories(CalcUiTest PRIVATE
  ${REPO_ROOT}/apps/calculator
)

target_link_libraries(CalcUiTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcUiTest)

add_executable(CalcFontTest
  CalcFontTest.cpp
  ${REPO_ROOT}/apps/calculator/CalcFonts.cpp
  ${REPO_ROOT}/apps/calculator/CalcLayout.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/calc_6_regular.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/calc_8_regular.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/calc_8_bold.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/calc_10_regular.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/calc_10_bold.cpp
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp
)

target_include_directories(CalcFontTest PRIVATE
  ${REPO_ROOT}/apps/calculator
  ${REPO_ROOT}/sdk/framework/toybox
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include
  ${REPO_ROOT}/freeink-sdk/libs/assets/Icons/include
)

target_compile_options(CalcFontTest PRIVATE -Wno-missing-field-initializers)

target_link_libraries(CalcFontTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcFontTest)

add_executable(CalcFoundationTest
  CalcFoundationTest.cpp
  ${REPO_ROOT}/apps/calculator/CalcValue.cpp
  ${REPO_ROOT}/apps/calculator/CalcRational.cpp
  ${REPO_ROOT}/apps/calculator/CalcCas.cpp
  ${REPO_ROOT}/apps/calculator/CalcComplex.cpp
  ${REPO_ROOT}/apps/calculator/CalcUnit.cpp
  ${REPO_ROOT}/apps/calculator/CalcAlloc.cpp
  ${REPO_ROOT}/apps/calculator/CalcArena.cpp
  ${REPO_ROOT}/apps/calculator/CalcFormat.cpp
  ${REPO_ROOT}/apps/calculator/CalcLexer.cpp
  ${REPO_ROOT}/apps/calculator/CalcBuiltins.cpp
  ${REPO_ROOT}/apps/calculator/CalcParser.cpp
)

target_include_directories(CalcFoundationTest PRIVATE
  ${REPO_ROOT}/apps/calculator
)

target_link_libraries(CalcFoundationTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(CalcFoundationTest)
