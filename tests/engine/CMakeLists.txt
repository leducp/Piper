add_executable(piper_engine_test
    alpha_beta-t.cc
    build_smoke-t.cc
    builtin_steps-t.cc
    clock-t.cc
    cross_stage_link-t.cc
    cycle-t.cc
    declare_io_failure-t.cc
    engine_rig.cc
    external_io-t.cc
    filter_demo-t.cc
    input_handle-t.cc
    label_resolver-t.cc
    missing_factory-t.cc
    name_lookup-t.cc
    profile_gating-t.cc
    multi_stage_tick-t.cc
    optional_input-t.cc
    pin_active-t.cc
    pin_stage_typo_cycle-t.cc
    registry_parity-t.cc
    shared_step-t.cc
    signal_nodes-t.cc
    single_stage_tick-t.cc
    step_errors-t.cc
    step_lifetime-t.cc
    unbuilt_step-t.cc
    ${PROJECT_SOURCE_DIR}/tests/fixtures/alloc_counter.cc
)
target_link_libraries(piper_engine_test PRIVATE
    piper_core
    piper_engine
    piper_test_fixtures
    GTest::gtest
    GTest::gtest_main
)
target_compile_definitions(piper_engine_test PRIVATE
    PIPER_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

gtest_discover_tests(piper_engine_test
    PROPERTIES TIMEOUT 60
)
