set(TEST_TARGETS test_disk_queue test_vector test_string test_frontier_store test_generic_hashblob)

add_executable(test_disk_queue test_disk_queue.cpp)
add_executable(test_disk_queue_recovery test_disk_queue_recovery.cpp)
add_executable(test_vector test_vector.cpp)
add_executable(test_string test_string.cpp)
add_executable(test_frontier_store test_frontier_store.cpp)
add_executable(test_generic_hashblob test_generic_hashblob.cpp)
add_executable(test_circular_buffer test_circular_buffer.cpp)

target_link_libraries(test_disk_queue PRIVATE common disk_queue)
target_link_libraries(test_disk_queue_recovery PRIVATE common disk_queue)
target_link_libraries(test_vector PRIVATE common vector_lib)
target_link_libraries(test_string PRIVATE common string_lib)
target_link_libraries(test_frontier_store PRIVATE common frontier_queue)
target_link_libraries(test_generic_hashblob PRIVATE common hashing_structures indexer)
target_link_libraries(test_circular_buffer PRIVATE common circular_buffer)

foreach(target ${TEST_TARGETS})
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests
    )
endforeach()