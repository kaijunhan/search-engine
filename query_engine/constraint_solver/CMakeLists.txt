file(GLOB CONSTRAINT_SOURCES *.cpp)

add_library(constraint_solver_lib ${CONSTRAINT_SOURCES})

target_include_directories(constraint_solver_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(constraint_solver_lib
    PUBLIC
        common
        isr_lib
        compiler_lib
        ranker_lib
)