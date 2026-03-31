file(GLOB RANKER_SOURCES *.cpp)

add_library(ranker_lib ${RANKER_SOURCES})

target_include_directories(ranker_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(ranker_lib
    PUBLIC
        common
        index_view_lib
        compiler_lib
)