file(GLOB DISK_QUEUE_SRC *.cpp)

add_library(disk_queue ${DISK_QUEUE_SRC})

target_include_directories(disk_queue
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(disk_queue
    PUBLIC
        cxxopts::cxxopts
)

add_executable(test_disk_queue test.cpp)
target_link_libraries(test_disk_queue
    PRIVATE disk_queue
)
set_target_properties(test_disk_queue PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)