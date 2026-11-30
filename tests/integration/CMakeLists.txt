add_executable(integration_test smoke_test.cpp)
target_link_libraries(integration_test PRIVATE mdfeed_interfaces GTest::gtest_main)
add_test(NAME integration COMMAND integration_test)
