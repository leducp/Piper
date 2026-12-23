find_package(nlohmann_json REQUIRED)

# The editor is an executable: build the units under test from source.
add_executable(piper_app_test
    actions-t.cc
    canvas_input-t.cc
    live_engine-t.cc
    live_timeline-t.cc
    load_diagnostics-t.cc
    map_view-t.cc
    probe_overlay-t.cc
    probes-t.cc
    profile_summary-t.cc
    rate_view-t.cc
    scope-t.cc
    scope_capture-t.cc
    scope_csv-t.cc
    session_log-t.cc
    settings-t.cc
    ${CMAKE_SOURCE_DIR}/app/actions.cc
    ${CMAKE_SOURCE_DIR}/app/canvas_adapter.cc
    ${CMAKE_SOURCE_DIR}/app/document.cc
    ${CMAKE_SOURCE_DIR}/app/live_engine.cc
    ${CMAKE_SOURCE_DIR}/app/live_timeline.cc
    ${CMAKE_SOURCE_DIR}/app/load_diagnostics.cc
    ${CMAKE_SOURCE_DIR}/app/map_view.cc
    ${CMAKE_SOURCE_DIR}/app/minimap.cc
    ${CMAKE_SOURCE_DIR}/app/probe_overlay.cc
    ${CMAKE_SOURCE_DIR}/app/probes.cc
    ${CMAKE_SOURCE_DIR}/app/problem_fix.cc
    ${CMAKE_SOURCE_DIR}/app/profile_summary.cc
    ${CMAKE_SOURCE_DIR}/app/rate_view.cc
    ${CMAKE_SOURCE_DIR}/app/scope.cc
    ${CMAKE_SOURCE_DIR}/app/scope_bars.cc
    ${CMAKE_SOURCE_DIR}/app/scope_capture.cc
    ${CMAKE_SOURCE_DIR}/app/scope_csv.cc
    ${CMAKE_SOURCE_DIR}/app/scope_screen.cc
    ${CMAKE_SOURCE_DIR}/app/session_log.cc
    ${CMAKE_SOURCE_DIR}/app/settings.cc
    ${CMAKE_SOURCE_DIR}/app/theme_loader.cc
    ${CMAKE_SOURCE_DIR}/app/ui.cc
)
target_include_directories(piper_app_test PRIVATE ${CMAKE_SOURCE_DIR}/app/include)
target_link_libraries(piper_app_test PRIVATE
    implot
    piper_canvas
    piper_core
    piper_engine
    GTest::gtest
    GTest::gtest_main
    nlohmann_json::nlohmann_json
)

gtest_discover_tests(piper_app_test
    PROPERTIES TIMEOUT 60
)
