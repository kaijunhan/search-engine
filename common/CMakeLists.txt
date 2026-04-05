add_subdirectory(hashing_structures)
add_subdirectory(string_lib)
add_subdirectory(vector_lib)
add_subdirectory(bloom_filter)
add_subdirectory(disk_queue)
add_subdirectory(smart_ptr)
add_subdirectory(multithreading)
add_subdirectory(utf_encoding)
add_subdirectory(pq_lib)
add_subdirectory(circular_buffer)
add_subdirectory(linked_list)
add_subdirectory(lru_cache)

add_library(common INTERFACE)

target_include_directories(common INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(common INTERFACE
    cxxopts::cxxopts
    spdlog::spdlog_header_only
    hashing_structures
    string_lib
    vector_lib
    bloom_filter
    disk_queue
    smart_ptr_lib
    lock_lib
    utf_encoding_lib
    pq_lib
    circular_buffer
    linked_list
    lru_cache
)