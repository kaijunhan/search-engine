file(GLOB HTML_PARSER_SOURCES *.cpp *.h)

add_library(html_parser ${HTML_PARSER_SOURCES})

target_include_directories(html_parser
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(html_parser
    PUBLIC
        common
)