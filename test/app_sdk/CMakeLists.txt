set(CP_APP_RUNTIME_SOURCES
  ${REPO_ROOT}/sdk/runtime/cp_app_minlibc.c
  ${REPO_ROOT}/sdk/runtime/cp_app_stdio.c
  ${REPO_ROOT}/sdk/runtime/cp_app_math.c
  ${REPO_ROOT}/sdk/runtime/cp_app_support.cpp
)

add_library(cp_app_runtime_host STATIC ${CP_APP_RUNTIME_SOURCES})

target_include_directories(cp_app_runtime_host PRIVATE
  ${REPO_ROOT}/sdk/runtime/include
  ${REPO_ROOT}/include
)

target_compile_options(cp_app_runtime_host PRIVATE
  -ffreestanding
  -fno-builtin
  -Wall
  -Wextra
)

# Keep the allocation/operator-new implementation separate so the gtest C
# runtime binary keeps the host libc's malloc/new for GoogleTest while the
# standalone C++ header test exercises the app allocator.
add_library(cp_app_alloc_runtime_host STATIC
  ${REPO_ROOT}/sdk/runtime/cp_app_runtime.cpp
)
target_include_directories(cp_app_alloc_runtime_host PRIVATE
  ${REPO_ROOT}/sdk/runtime/include
  ${REPO_ROOT}/include
)
target_compile_options(cp_app_alloc_runtime_host PRIVATE
  -ffreestanding
  -fno-builtin
  -Wall
  -Wextra
)

add_executable(AppSdkRuntimeTest
  RuntimeFormatMathTest.cpp
)

target_include_directories(AppSdkRuntimeTest PRIVATE
  ${REPO_ROOT}/include
)

target_link_libraries(AppSdkRuntimeTest PRIVATE
  cp_app_runtime_host
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(AppSdkRuntimeTest)

add_executable(AppSdkCxxHeadersTest
  CxxRuntimeTest.cpp
)

target_include_directories(AppSdkCxxHeadersTest PRIVATE
  ${REPO_ROOT}/sdk/runtime/include
  ${REPO_ROOT}/include
)

target_compile_options(AppSdkCxxHeadersTest PRIVATE
  -ffreestanding
  -fno-exceptions
  -fno-rtti
  -fno-threadsafe-statics
  -Wall
  -Wextra
)

target_link_libraries(AppSdkCxxHeadersTest PRIVATE
  cp_app_runtime_host
  cp_app_alloc_runtime_host
)

add_test(NAME AppSdkCxxHeadersTest COMMAND AppSdkCxxHeadersTest)

add_executable(AppSdkBuildTest
  SdkBuildTest.cpp
  ${REPO_ROOT}/lib/AppRuntime/AppElf.cpp
)

target_include_directories(AppSdkBuildTest PRIVATE
  ${REPO_ROOT}/lib/AppRuntime
)

target_compile_definitions(AppSdkBuildTest PRIVATE
  CROSSPOINT_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)

target_link_libraries(AppSdkBuildTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(AppSdkBuildTest)

# Toybox framework host test. Deliberately no firmware lib/ or src/ include
# path: only FreeInkUI, the Icons header and sdk/framework/toybox are visible.
add_executable(AppSdkToyboxFrameworkTest
  ToyboxFrameworkTest.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/toybox_20.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/toybox_30.cpp
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp
)
target_include_directories(AppSdkToyboxFrameworkTest PRIVATE
  ${REPO_ROOT}/include
  ${REPO_ROOT}/sdk/framework/toybox
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include
  ${REPO_ROOT}/freeink-sdk/libs/assets/Icons/include
)
target_link_libraries(AppSdkToyboxFrameworkTest PRIVATE
  GTest::gtest_main
)
gtest_discover_tests(AppSdkToyboxFrameworkTest)
