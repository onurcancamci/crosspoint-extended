add_executable(AppStoreTest
  AppStoreTest.cpp
  ${REPO_ROOT}/src/activities/apps/AppStoreLogic.cpp
  ${REPO_ROOT}/src/activities/apps/SdAppCache.cpp
  ${REPO_ROOT}/freeink-sdk/libs/network/JsonSax/src/StreamingJsonParser.cpp
)

target_include_directories(AppStoreTest PRIVATE
  ${REPO_ROOT}/src/activities/apps
  ${REPO_ROOT}/lib/AppRuntime
  ${REPO_ROOT}/test/chapter_html_slim_parser/stubs
  ${REPO_ROOT}/freeink-sdk/libs/network/JsonSax/include
)

target_link_libraries(AppStoreTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(AppStoreTest)
