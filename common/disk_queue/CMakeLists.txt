add_library(disk_queue INTERFACE)

target_include_directories(disk_queue INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(disk_queue
    INTERFACE
        string_lib
)