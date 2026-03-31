add_library(string_lib INTERFACE)

target_include_directories(string_lib INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(string_lib
    INTERFACE
        vector_lib
)