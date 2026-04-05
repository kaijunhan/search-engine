file(GLOB CRAWLER_SOURCES *.cpp *.h)

add_subdirectory(frontier)
add_subdirectory(html-parser)

add_library(crawler_lib ${CRAWLER_SOURCES})
find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)

target_include_directories(crawler_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(crawler_lib
    PUBLIC
        common
        OpenSSL::SSL
        ZLIB::ZLIB
        html_parser
        frontier_queue
)

add_executable(crawl ${CRAWLER_SOURCES})

target_link_libraries(crawl
    PUBLIC
        common
        OpenSSL::SSL
        ZLIB::ZLIB
        html_parser
        frontier_queue
)

set_target_properties(crawl PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)