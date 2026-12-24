add_executable(piper_app_test
    actions-t.cc
    app_folder.cc
    autosave-t.cc
    canvas_edit-t.cc
    canvas_input-t.cc
    clipboard-t.cc
    document_files-t.cc
    edit_popups-t.cc
    inspector-t.cc
    live_engine-t.cc
    live_timeline-t.cc
    load_diagnostics-t.cc
    main_window_files-t.cc
    map_view-t.cc
    node_packs-t.cc
    probe_overlay-t.cc
    probes-t.cc
    profile_summary-t.cc
    rate_view-t.cc
    scope-t.cc
    scope_capture-t.cc
    scope_csv-t.cc
    session_log-t.cc
    settings-t.cc
    settings_backup-t.cc
    stages_panel-t.cc
    window_test.cc
)
target_link_libraries(piper_app_test PRIVATE
    piper_studio
    GTest::gtest
    GTest::gtest_main
)
target_compile_definitions(piper_app_test PRIVATE
    PIPER_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

gtest_discover_tests(piper_app_test
    PROPERTIES TIMEOUT 60
)
