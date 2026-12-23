add_executable(multi_rate_demo main.cc)
target_link_libraries(multi_rate_demo PRIVATE
    piper_core
    piper_engine
)
target_compile_definitions(multi_rate_demo PRIVATE
    PIPER_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
