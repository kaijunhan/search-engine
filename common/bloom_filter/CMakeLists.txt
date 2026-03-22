add_library(bloom_filter BloomFilter.cpp)

target_include_directories(bloom_filter PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(bloom_filter PUBLIC string_lib hashing_structures)