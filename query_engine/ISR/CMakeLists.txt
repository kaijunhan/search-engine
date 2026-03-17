file(GLOB ISR_SOURCES *.cpp)

add_library(isr_lib ${ISR_SOURCES})

target_include_directories(isr_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(isr_lib
    PUBLIC
        common
        indexer
)