add_executable(piper_engine_bench
    breakdown.cc
    graphs.cc
    measure.cc
    ${PROJECT_SOURCE_DIR}/tests/fixtures/alloc_counter.cc
)
target_include_directories(piper_engine_bench PRIVATE ${PROJECT_SOURCE_DIR}/tests/fixtures)
target_link_libraries(piper_engine_bench PRIVATE
    piper_core
    piper_engine
)
