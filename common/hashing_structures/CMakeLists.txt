file(GLOB HashBlob_HashTable *.cpp)

add_library(hashing_structures ${HashBlob_HashTable})

target_include_directories(hashing_structures
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(hashing_structures PUBLIC vector_lib)