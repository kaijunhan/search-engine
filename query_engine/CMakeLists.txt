add_subdirectory(index_views)
add_subdirectory(compiler)

add_executable(query main.cpp)

target_link_libraries(query
    PUBLIC
        common
        compiler_lib
        isr_lib
)

set_target_properties(query PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)