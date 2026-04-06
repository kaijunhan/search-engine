file(GLOB PARSER_SOURCES *.cpp *.h)

add_library(parsers ${PARSER_SOURCES})

target_include_directories(parsers
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(parsers
    PUBLIC
        common
)