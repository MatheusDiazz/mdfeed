add_library(mdfeed_protocol protocol.cpp feed_file.cpp generator.cpp)
target_link_libraries(mdfeed_protocol PUBLIC mdfeed_interfaces)
