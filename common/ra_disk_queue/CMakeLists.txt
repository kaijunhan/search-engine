file(GLOB RANDOM_ACCESS_DISK_QUEUE_SRC *.cpp)

add_library(ra_disk_queue ${RANDOM_ACCESS_DISK_QUEUE_SRC})

target_include_directories(ra_disk_queue
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)