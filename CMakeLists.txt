cmake_minimum_required(VERSION 3.28)
project(search-engine)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_compile_options(-Wno-interference-size)
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address -g")
    set(CMAKE_LINKER_FLAGS "${CMAKE_LINKER_FLAGS} -fsanitize=address")
endif()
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

add_compile_definitions(FMT_CONSTEVAL=constexpr)

set(SPDLOG_HEADER_ONLY ON CACHE BOOL "" FORCE)
find_package(spdlog QUIET)
if (NOT spdlog_FOUND)
        message(STATUS "Fetching spdlog")
        FetchContent_Declare(
                spdlog
                GIT_REPOSITORY https://github.com/gabime/spdlog.git
                GIT_TAG v1.14.1
        )
        FetchContent_MakeAvailable(spdlog)
endif()

# In Release builds, compile out all spdlog calls entirely
if (CMAKE_BUILD_TYPE STREQUAL "Release")
        add_compile_definitions(SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_INFO) #to disable: SPDLOG_LEVEL_OFF
else()
        add_compile_definitions(SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)
endif()

add_subdirectory(common)

find_library(TCMALLOC_LIB tcmalloc)
if (TCMALLOC_LIB)
    message(STATUS "Found tcmalloc: ${TCMALLOC_LIB}")
    link_libraries(${TCMALLOC_LIB})
else()
    message(STATUS "tcmalloc not found, using standard allocator (malloc/new)")
endif()

add_subdirectory(crawler)
add_subdirectory(index_builder)
add_subdirectory(nlp_processor)
add_subdirectory(query_engine)
add_subdirectory(tests)