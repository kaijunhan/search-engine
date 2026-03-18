file(GLOB COMPILER_SOURCES *.cpp)

add_library(compiler_lib ${COMPILER_SOURCES})

target_include_directories(compiler_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../ISR
)

target_link_libraries(compiler_lib
    PUBLIC
        common
        isr_lib
)