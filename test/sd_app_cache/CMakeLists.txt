add_executable(SdAppCacheTest
  SdAppCacheTest.cpp
  ${REPO_ROOT}/src/activities/apps/SdAppCache.cpp
)

target_include_directories(SdAppCacheTest PRIVATE
  ${REPO_ROOT}/src/activities/apps
)

target_link_libraries(SdAppCacheTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(SdAppCacheTest)
