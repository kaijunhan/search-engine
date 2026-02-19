add_subdirectory(hashing_structures)
add_subdirectory(string_lib)
add_subdirectory(vector_lib)
add_subdirectory(bloom_filter)
add_subdirectory(ra_disk_queue)

add_library(common INTERFACE)

target_link_libraries(common INTERFACE
    cxxopts::cxxopts
    hashing_structures
    string_lib
    vector_lib
    bloom_filter
    ra_disk_queue
)