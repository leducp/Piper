add_library(piper_demo_runner STATIC runner.cc)
target_link_libraries(piper_demo_runner PUBLIC
    piper_core
    piper_engine
)
target_include_directories(piper_demo_runner PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(piper_demo_runner PRIVATE
    PIPER_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
