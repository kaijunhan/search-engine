add_subdirectory(indexer)

# Use GLOB to ensure all .cpp files are included
file(GLOB ALL_SOURCES *.cpp)

# Separate main.cpp from the rest of the library logic
set(LIB_SOURCES ${ALL_SOURCES})
list(REMOVE_ITEM LIB_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")

# Define the index_builder library
add_library(index_builder ${LIB_SOURCES})

# Expose this directory as a public include path for headers like config.h
target_include_directories(index_builder
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

# Core dependencies
target_link_libraries(index_builder
    PUBLIC
        common
        indexer
        crawler_lib
)

# The main executable links against the library
add_executable(index main.cpp)

target_link_libraries(index
    PRIVATE
        index_builder
)

set_target_properties(index PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)