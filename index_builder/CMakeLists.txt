add_subdirectory(indexer)

file(GLOB MAIN_SOURCES *.cpp)

add_executable(index ${MAIN_SOURCES})

target_link_libraries(index
    PUBLIC
        common
        html_parser
        indexer
)

set_target_properties(index PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)