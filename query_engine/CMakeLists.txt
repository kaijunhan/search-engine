add_subdirectory(index_views)
add_subdirectory(compiler)
add_subdirectory(constraint_solver)
add_subdirectory(ranker)

file(GLOB MAIN_SOURCES *.cpp)

add_executable(query ${MAIN_SOURCES})

target_link_libraries(query
    PUBLIC
        common
    cxxopts::cxxopts
        compiler_lib
        isr_lib
        ranker_lib
        constraint_solver_lib
        index_view_lib
)

set_target_properties(query PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)