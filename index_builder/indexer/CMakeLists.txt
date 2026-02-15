file(GLOB INDEXER_SOURCES *.cpp)

add_library(indexer_lib ${INDEXER_SOURCES})

target_include_directories(indexer_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(indexer_lib
    PUBLIC
        common
)