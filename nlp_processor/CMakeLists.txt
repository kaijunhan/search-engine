add_library(nlp_processor INTERFACE)

target_include_directories(nlp_processor
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(nlp_processor
    INTERFACE
        common
)
