add_library(mdreplay_main OBJECT main.cpp)
target_link_libraries(mdreplay_main PRIVATE mdfeed_net mdfeed_protocol)

# Track N can compile the replay entry point before the feed-file implementation lands.
get_target_property(protocol_type mdfeed_protocol TYPE)
if(NOT protocol_type STREQUAL "INTERFACE_LIBRARY")
  add_executable(mdreplay $<TARGET_OBJECTS:mdreplay_main>)
  target_link_libraries(mdreplay PRIVATE mdfeed_net mdfeed_protocol)
endif()
