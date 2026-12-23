add_executable(piper_migrate_test
    cli-t.cc
    v1_reader-t.cc
)
target_link_libraries(piper_migrate_test PRIVATE
    piper_core
    piper_migrate
    GTest::gtest
    GTest::gtest_main
)

target_compile_definitions(piper_migrate_test PRIVATE
    PIPER_MIGRATE_CLI="$<TARGET_FILE:piper_migrate_cli>"
)
add_dependencies(piper_migrate_test piper_migrate_cli)

gtest_discover_tests(piper_migrate_test
    PROPERTIES TIMEOUT 60
)
