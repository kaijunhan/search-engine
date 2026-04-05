file(GLOB INDEXER_SOURCES *.cpp)

add_library(indexer ${INDEXER_SOURCES})

target_include_directories(indexer
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(indexer
    PUBLIC
        common
        html_parser
        crawler_lib
)