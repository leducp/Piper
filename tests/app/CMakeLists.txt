# The editor is an executable: build its ImGui-free units from source.
add_executable(piper_app_test
    live_engine-t.cc
    live_timeline-t.cc
    ${CMAKE_SOURCE_DIR}/app/live_engine.cc
    ${CMAKE_SOURCE_DIR}/app/live_timeline.cc
)
target_include_directories(piper_app_test PRIVATE ${CMAKE_SOURCE_DIR}/app/include)
target_link_libraries(piper_app_test PRIVATE
    piper_engine
    GTest::gtest
    GTest::gtest_main
)

gtest_discover_tests(piper_app_test
    PROPERTIES TIMEOUT 60
)
