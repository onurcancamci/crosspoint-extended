add_executable(PokerTest
  PokerTest.cpp
  ${REPO_ROOT}/apps/poker/PokerCore.cpp
  ${REPO_ROOT}/apps/poker/PokerTournament.cpp
)
target_include_directories(PokerTest PRIVATE
  ${REPO_ROOT}/apps/poker
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(PokerTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(PokerTest)

add_executable(PokerAiTest
  PokerAiTest.cpp
  ${REPO_ROOT}/apps/poker/PokerCore.cpp
  ${REPO_ROOT}/apps/poker/PokerTournament.cpp
  ${REPO_ROOT}/apps/poker/PokerAi.cpp
)
target_include_directories(PokerAiTest PRIVATE
  ${REPO_ROOT}/apps/poker
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(PokerAiTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(PokerAiTest)

add_executable(PokerPersistenceTest
  PokerPersistenceTest.cpp
  ${REPO_ROOT}/apps/poker/PokerCore.cpp
  ${REPO_ROOT}/apps/poker/PokerTournament.cpp
)
target_include_directories(PokerPersistenceTest PRIVATE
  ${REPO_ROOT}/apps/poker
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(PokerPersistenceTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(PokerPersistenceTest)

add_executable(PokerUiTest
  PokerUiTest.cpp
  ${REPO_ROOT}/apps/poker/PokerCore.cpp
  ${REPO_ROOT}/apps/poker/PokerTournament.cpp
  ${REPO_ROOT}/apps/poker/PokerScreens.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/toybox_20.cpp
  ${REPO_ROOT}/sdk/framework/toybox/fonts/toybox_30.cpp
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp
)
target_include_directories(PokerUiTest PRIVATE
  ${REPO_ROOT}/include
  ${REPO_ROOT}/sdk/framework/toybox
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include
  ${REPO_ROOT}/freeink-sdk/libs/assets/Icons/include
  ${REPO_ROOT}/apps/poker
  ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(PokerUiTest PRIVATE GTest::gtest_main)
gtest_discover_tests(PokerUiTest)
