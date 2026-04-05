add_library(lru_cache INTERFACE)

target_include_directories(lru_cache INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(lru_cache INTERFACE hashing_structures)
target_link_libraries(lru_cache INTERFACE linked_list)