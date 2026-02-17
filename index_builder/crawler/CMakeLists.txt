file(GLOB CRAWLER_SOURCES *.cpp)

add_library(crawler ${CRAWLER_SOURCES})
find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)

target_include_directories(crawler
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(crawler
    PUBLIC
        common
        OpenSSL::SSL
        ZLIB::ZLIB
)