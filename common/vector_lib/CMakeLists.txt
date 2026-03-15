add_library(vector_lib INTERFACE)

target_include_directories(vector_lib INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

add_executable(test_vector test.cpp)
target_link_libraries(test_vector
    PRIVATE vector_lib
)
set_target_properties(test_vector PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)