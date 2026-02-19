file(GLOB RANDOM_ACCESS_DISK_QUEUE_SRC *.cpp)

add_library(ra_disk_queue ${RANDOM_ACCESS_DISK_QUEUE_SRC})

target_include_directories(ra_disk_queue
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

add_executable(test_ra_disk_queue test.cpp)
target_link_libraries(test_ra_disk_queue
    PRIVATE ra_disk_queue
)
set_target_properties(test_ra_disk_queue PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)