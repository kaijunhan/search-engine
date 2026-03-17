add_library(pq_lib INTERFACE)

target_include_directories(pq_lib INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(pq_lib INTERFACE vector_lib)