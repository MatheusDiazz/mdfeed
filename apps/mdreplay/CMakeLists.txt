add_executable(mdreplay main.cpp)
target_link_libraries(mdreplay PRIVATE mdfeed_net mdfeed_protocol)
