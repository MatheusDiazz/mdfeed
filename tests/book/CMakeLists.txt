add_executable(book_test smoke_test.cpp)
target_link_libraries(book_test PRIVATE mdfeed_interfaces GTest::gtest_main)
add_test(NAME book COMMAND book_test)
