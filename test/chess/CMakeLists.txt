add_executable(ChessTest
  ChessTest.cpp
  ${REPO_ROOT}/src/activities/chess/ChessCore.cpp
  ${REPO_ROOT}/src/activities/chess/ChessEngine.cpp
)

target_include_directories(ChessTest PRIVATE
  ${REPO_ROOT}/src/activities/chess
)

target_link_libraries(ChessTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ChessTest)
