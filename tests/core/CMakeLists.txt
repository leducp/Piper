find_package(nlohmann_json REQUIRED)

add_executable(piper_core_test
    basic-t.cc
    bundle-t.cc
    builtin_nodes-t.cc
    color-t.cc
    command_stack-t.cc
    commands_labels-t.cc
    commands_modes-t.cc
    commands_nodes-t.cc
    commands_stages-t.cc
    diagnostics-t.cc
    errors-t.cc
    example_load-t.cc
    file-t.cc
    format_pass-t.cc
    graph_limits-t.cc
    load_recovery-t.cc
    modes-t.cc
    observed-t.cc
    profile_roundtrip-t.cc
    registry_roundtrip-t.cc
    roundtrip-t.cc
    theme-t.cc
    typecheck-t.cc
)
target_link_libraries(piper_core_test PRIVATE
    piper_core
    piper_test_fixtures
    nlohmann_json::nlohmann_json
    GTest::gtest
    GTest::gtest_main
)
target_compile_definitions(piper_core_test PRIVATE
    PIPER_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

gtest_discover_tests(piper_core_test
    PROPERTIES TIMEOUT 60
)
