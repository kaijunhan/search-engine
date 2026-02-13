file(GLOB_RECURSE CRAWLER_SOURCES crawler/*.cpp)
file(GLOB_RECURSE HTML_PARSER_SOURCES html-parser/*.cpp)
file(GLOB_RECURSE INDEXER_SOURCES indexer/*.cpp)

add_executable(index main.cpp ${CRAWLER_SOURCES} ${HTML_PARSER_SOURCES} ${INDEXER_SOURCES})

target_include_directories(index PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/crawler
    ${CMAKE_CURRENT_SOURCE_DIR}/html-parser
    ${CMAKE_CURRENT_SOURCE_DIR}/indexer
)

set_target_properties(index PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)