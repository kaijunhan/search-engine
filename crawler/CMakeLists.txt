file(GLOB CRAWLER_SOURCES *.cpp *.h)
list(REMOVE_ITEM CRAWLER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tester.cpp")

add_subdirectory(frontier)
add_subdirectory(parsers)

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
        parsers
        frontier_queue
)

add_executable(crawl ${CRAWLER_SOURCES})

target_link_libraries(crawl
    PUBLIC
        common
        OpenSSL::SSL
        ZLIB::ZLIB
        parsers
        frontier_queue
)

set_target_properties(crawl PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)


add_executable(crawl_tester tester.cpp parsed_html_data.cpp)
target_include_directories(crawl_tester PRIVATE
    ${CMAKE_SOURCE_DIR}/common
    ${CMAKE_SOURCE_DIR}/common/disk_queue
    ${CMAKE_SOURCE_DIR}/common/string_lib
    ${CMAKE_SOURCE_DIR}/crawler
)


target_link_libraries(crawl_tester
    PRIVATE
        common
        disk_queue
        spdlog::spdlog
        OpenSSL::SSL
        ZLIB::ZLIB
        parsers
        frontier_queue
)

set_target_properties(crawl_tester PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)