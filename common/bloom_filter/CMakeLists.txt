add_library(bloom_filter INTERFACE)

target_include_directories(bloom_filter INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(bloom_filter INTERFACE string_lib hashing_structures)