add_library(string_lib INTERFACE)

target_include_directories(string_lib INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

add_executable(test_string test.cpp)
target_link_libraries(test_string
    PRIVATE string_lib
)
set_target_properties(test_string PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)