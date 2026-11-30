add_executable(protocol_test smoke_test.cpp)
target_link_libraries(protocol_test PRIVATE mdfeed_interfaces GTest::gtest_main)
add_test(NAME protocol COMMAND protocol_test)
