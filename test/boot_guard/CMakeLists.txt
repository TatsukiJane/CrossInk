add_executable(BootGuardTest BootGuardTest.cpp)
target_include_directories(BootGuardTest PRIVATE ${REPO_ROOT}/test/ota_boot_switch/stubs ${REPO_ROOT}/src)
target_link_libraries(BootGuardTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(BootGuardTest)
