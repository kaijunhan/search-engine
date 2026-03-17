file(GLOB HashBlob_HashTable_SRC *.cpp)
list(REMOVE_ITEM HashBlob_HashTable_SRC ${CMAKE_CURRENT_SOURCE_DIR}/test_generic_hashblob.cpp)
add_library(hashing_structures ${HashBlob_HashTable_SRC})

target_include_directories(hashing_structures
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(hashing_structures PUBLIC vector_lib)

add_executable(test_generic_hashblob test_generic_hashblob.cpp)
target_link_libraries(test_generic_hashblob
    PRIVATE hashing_structures common
)
set_target_properties(test_generic_hashblob PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)