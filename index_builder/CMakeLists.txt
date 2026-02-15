add_subdirectory(crawler)
add_subdirectory(html-parser)
add_subdirectory(indexer)

add_executable(index main.cpp)

target_link_libraries(index
    PRIVATE
        crawler
        html_parser
        indexer_lib
)

set_target_properties(index PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)