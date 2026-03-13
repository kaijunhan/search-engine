file(GLOB UTF_ENCODING_SRC *.cpp)

add_library(utf_encoding_lib ${UTF_ENCODING_SRC})

target_include_directories(utf_encoding_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)