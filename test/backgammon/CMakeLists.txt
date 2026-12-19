add_executable(BackgammonTest
  BackgammonTest.cpp
  ${REPO_ROOT}/apps/backgammon/BackgammonCore.cpp
  ${REPO_ROOT}/apps/backgammon/BackgammonAI.cpp
)

target_include_directories(BackgammonTest PRIVATE
  ${REPO_ROOT}/apps/backgammon
)

target_link_libraries(BackgammonTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BackgammonTest)
