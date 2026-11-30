add_executable(net_test smoke_test.cpp)
target_link_libraries(net_test PRIVATE mdfeed_interfaces GTest::gtest_main)
add_test(NAME net COMMAND net_test)
