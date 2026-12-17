# The editor is an executable: build its ImGui-free unit from source.
add_executable(piper_app_test
    live_timeline-t.cc
    ${CMAKE_SOURCE_DIR}/app/live_timeline.cc
)
target_include_directories(piper_app_test PRIVATE ${CMAKE_SOURCE_DIR}/app/include)
target_link_libraries(piper_app_test PRIVATE
    GTest::gtest
    GTest::gtest_main
)

gtest_discover_tests(piper_app_test
    PROPERTIES TIMEOUT 60
)
