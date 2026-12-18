add_executable(ChessTest
  ChessTest.cpp
  ${REPO_ROOT}/apps/chess/ChessCore.cpp
  ${REPO_ROOT}/apps/chess/ChessEngine.cpp
)

target_include_directories(ChessTest PRIVATE
  ${REPO_ROOT}/apps/chess
)

target_link_libraries(ChessTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ChessTest)
