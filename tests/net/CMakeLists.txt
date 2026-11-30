add_executable(net_test sequence_tracker_test.cpp udp_test.cpp)
target_link_libraries(net_test PRIVATE mdfeed_net GTest::gtest_main)
add_test(NAME net COMMAND net_test)
