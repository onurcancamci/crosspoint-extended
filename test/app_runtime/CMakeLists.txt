add_executable(AppRuntimeTest AppRuntimeTest.cpp ../../lib/AppRuntime/AppElf.cpp)

target_include_directories(AppRuntimeTest PRIVATE
  ../../lib/AppRuntime
)

target_compile_definitions(AppRuntimeTest PRIVATE
  CROSSPOINT_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)

target_link_libraries(AppRuntimeTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(AppRuntimeTest)

add_executable(AppHostSupportTest AppHostSupportTest.cpp ../../lib/AppRuntime/AppHostSupport.cpp)

target_include_directories(AppHostSupportTest PRIVATE
  ../../include
  ../../lib/AppRuntime
)

target_link_libraries(AppHostSupportTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(AppHostSupportTest)
