add_executable(book_test reference_book_test.cpp book_manager_test.cpp)
target_link_libraries(book_test PRIVATE mdfeed_book GTest::gtest_main)
add_test(NAME book COMMAND book_test)
