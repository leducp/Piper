add_executable(piper_engine_bench
    alloc_counter.cc
    engine_bench.cc
)
target_link_libraries(piper_engine_bench PRIVATE
    piper_core
    piper_engine
)
