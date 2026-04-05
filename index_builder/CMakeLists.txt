add_subdirectory(indexer)

file(GLOB MAIN_SOURCES *.cpp)

add_library(index_lib ${MAIN_SOURCES})

add_executable(index ${MAIN_SOURCES})

target_include_directories(index_lib
    PUBLIC 
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(index
    PUBLIC
        common
        crawler_lib
        indexer
)

target_link_libraries(index_lib
    PUBLIC
        common
        crawler_lib
        indexer
)

set_target_properties(index PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)