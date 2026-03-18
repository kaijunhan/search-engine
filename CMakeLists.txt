cmake_minimum_required(VERSION 3.28)
project(search-engine)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(FetchContent)

find_package(cxxopts QUIET)
if (NOT cxxopts_FOUND)
        message(STATUS "Fetching cxxopts")
        FetchContent_Declare(cxxopts
                GIT_REPOSITORY https://github.com/jarro2783/cxxopts.git
                GIT_TAG master
        )
        FetchContent_MakeAvailable(cxxopts)
endif()

add_subdirectory(common)
add_subdirectory(index_builder)
add_subdirectory(query_engine)
add_subdirectory(tests)