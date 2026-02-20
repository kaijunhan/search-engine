file(GLOB FRONTIER_QUEUE_SRC_FILES *.cpp)

add_library(frontier_queue ${FRONTIER_QUEUE_SRC_FILES})

target_include_directories(frontier_queue
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(frontier_queue
    PUBLIC
        common
)

add_executable(frontier_queue_init main.cpp)
target_link_libraries(frontier_queue_init
    PRIVATE frontier_queue
)
set_target_properties(frontier_queue_init PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)

add_executable(frontier_queue_test test.cpp)
target_link_libraries(frontier_queue_test
    PRIVATE frontier_queue
)
set_target_properties(frontier_queue_test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)