add_executable(protocol_test protocol_test.cpp feed_file_test.cpp generator_test.cpp)
target_link_libraries(protocol_test PRIVATE mdfeed_protocol GTest::gtest_main)
add_test(NAME protocol COMMAND protocol_test)
