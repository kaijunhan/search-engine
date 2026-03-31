add_subdirectory(crawler)
add_subdirectory(html-parser)
add_subdirectory(indexer)
add_subdirectory(frontier)

file(GLOB MAIN_SOURCES *.cpp)

add_executable(index ${MAIN_SOURCES})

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