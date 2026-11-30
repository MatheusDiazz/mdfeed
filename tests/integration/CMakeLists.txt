add_executable(generator_book_test generator_book_test.cpp)
target_link_libraries(generator_book_test PRIVATE mdfeed_protocol mdfeed_book GTest::gtest_main)
add_test(NAME generator_book COMMAND generator_book_test)

add_test(NAME file_pipeline COMMAND ${CMAKE_COMMAND}
  -DGEN=$<TARGET_FILE:mdgen>
  -DHANDLER=$<TARGET_FILE:mdhandler>
  -P ${CMAKE_CURRENT_SOURCE_DIR}/file_pipeline.cmake)

add_test(NAME udp_pipeline COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/udp_pipeline.sh
  $<TARGET_FILE:mdgen>
  $<TARGET_FILE:mdreplay>
  $<TARGET_FILE:mdhandler>
  ${CMAKE_COMMAND}
  ${CMAKE_CURRENT_SOURCE_DIR}/udp_pipeline.cmake)
set_tests_properties(udp_pipeline PROPERTIES TIMEOUT 30)
