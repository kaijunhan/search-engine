file(GLOB DISK_QUEUE_SRC *.cpp)

add_library(disk_queue ${DISK_QUEUE_SRC})

target_include_directories(disk_queue
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(disk_queue INTERFACE string_lib)