add_executable(mdhandler main.cpp)
target_link_libraries(mdhandler PRIVATE mdfeed_book mdfeed_protocol mdfeed_net)
