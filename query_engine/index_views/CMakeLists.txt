file(GLOB INDEX_VIEW_SOURCES *.cpp)

add_subdirectory(ISR)

add_library(index_view_lib ${INDEX_VIEW_SOURCES})

target_include_directories(index_view_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(index_view_lib
    PUBLIC
        common
        indexer
        isr_lib
)