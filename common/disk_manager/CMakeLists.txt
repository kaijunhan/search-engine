file(GLOB DISK_MANAGER_SRC *.cpp)

add_library(disk_manager ${DISK_MANAGER_SRC})

target_include_directories(disk_manager
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)