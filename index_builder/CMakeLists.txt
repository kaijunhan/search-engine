add_subdirectory(crawler)
add_subdirectory(html-parser)
add_subdirectory(indexer)
add_subdirectory(frontier)

add_executable(index main.cpp workers.cpp)

target_link_libraries(index
    PUBLIC
        common
        crawler
        html_parser
        indexer
        frontier_queue
)

set_target_properties(index PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)