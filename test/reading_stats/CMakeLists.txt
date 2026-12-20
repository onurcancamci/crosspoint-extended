add_executable(ReadingStatsTest
  ReadingStatsTest.cpp
  ${REPO_ROOT}/apps/reading-stats/ReadingStatsCore.cpp
)
target_include_directories(ReadingStatsTest PRIVATE
  ${REPO_ROOT}/apps/reading-stats
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(ReadingStatsTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(ReadingStatsTest)
