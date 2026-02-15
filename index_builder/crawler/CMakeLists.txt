file(GLOB CRAWLER_SOURCES *.cpp)

add_library(crawler ${CRAWLER_SOURCES})

target_include_directories(crawler
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(crawler
    PUBLIC
        common
)