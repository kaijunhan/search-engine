cmake_minimum_required(VERSION 3.28)
project(search-engine)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_TYPE Debug)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(crawler)
add_subdirectory(html-parser)
add_subdirectory(index)