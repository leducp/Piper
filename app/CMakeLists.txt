find_package(portable-file-dialogs REQUIRED)
find_package(nlohmann_json REQUIRED)

file(GLOB PIPER_BUNDLED_FONTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/*.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/*.otf"
)
set(PIPER_BUNDLED_FONTS_CC "${CMAKE_CURRENT_BINARY_DIR}/bundled_fonts.cc")
add_custom_command(
    OUTPUT  "${PIPER_BUNDLED_FONTS_CC}"
    COMMAND ${CMAKE_COMMAND}
            -DOUTPUT=${PIPER_BUNDLED_FONTS_CC}
            "-DFONTS=${PIPER_BUNDLED_FONTS}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.cmake"
    DEPENDS ${PIPER_BUNDLED_FONTS}
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_fonts.cmake"
    VERBATIM
)

file(GLOB PIPER_BUNDLED_LICENSES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/licenses/*.txt"
)
set(PIPER_BUNDLED_LICENSES_CC "${CMAKE_CURRENT_BINARY_DIR}/bundled_licenses.cc")
add_custom_command(
    OUTPUT  "${PIPER_BUNDLED_LICENSES_CC}"
    COMMAND ${CMAKE_COMMAND}
            -DOUTPUT=${PIPER_BUNDLED_LICENSES_CC}
            "-DLICENSES=${PIPER_BUNDLED_LICENSES}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_licenses.cmake"
    DEPENDS ${PIPER_BUNDLED_LICENSES}
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_licenses.cmake"
    VERBATIM
)

set(PIPER_PROJECT_LICENSE      "${PROJECT_SOURCE_DIR}/LICENCE")
set(PIPER_PROJECT_LICENSE_CC   "${CMAKE_CURRENT_BINARY_DIR}/project_license.cc")
add_custom_command(
    OUTPUT  "${PIPER_PROJECT_LICENSE_CC}"
    COMMAND ${CMAKE_COMMAND}
            -DOUTPUT=${PIPER_PROJECT_LICENSE_CC}
            -DSOURCE=${PIPER_PROJECT_LICENSE}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_project_license.cmake"
    DEPENDS ${PIPER_PROJECT_LICENSE}
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_project_license.cmake"
    VERBATIM
)

set(PIPER_BUNDLED_THEME    "${PROJECT_SOURCE_DIR}/data/theme.json")
set(PIPER_BUNDLED_THEME_CC "${CMAKE_CURRENT_BINARY_DIR}/bundled_theme.cc")
add_custom_command(
    OUTPUT  "${PIPER_BUNDLED_THEME_CC}"
    COMMAND ${CMAKE_COMMAND}
            -DOUTPUT=${PIPER_BUNDLED_THEME_CC}
            -DSOURCE=${PIPER_BUNDLED_THEME}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_theme.cmake"
    DEPENDS ${PIPER_BUNDLED_THEME}
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_theme.cmake"
    VERBATIM
)

# Everything but main(), for the editor and its tests.
add_library(piper_studio STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/actions.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/autosave.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/canvas_adapter.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/canvas_events.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/canvas_overlay.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/canvas_view.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/context_menu.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/document.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/document_files.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/document_tabs.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/edit_operations.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/edit_popups.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/held_edit.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/file_settings.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/live_engine.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/live_panels.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/live_run.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/live_timeline.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/load_diagnostics.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/main_window.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/map_view.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/minimap.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/node_packs.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/palette.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/panels/inspector_panel.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/panels/mode_picker.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/panels/profiles_panel.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/panels/stages_panel.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/probe_overlay.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/probes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/problem_fix.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/problems.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/profile_summary.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/rate_overlay.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/rate_view.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/scope.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/scope_bars.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/scope_capture.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/scope_csv.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/scope_screen.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/session_log.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/settings.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/studio_actions.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/theme_loader.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/toolbar.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/ui.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/workspace.cc
    ${PIPER_BUNDLED_FONTS_CC}
    ${PIPER_BUNDLED_LICENSES_CC}
    ${PIPER_PROJECT_LICENSE_CC}
    ${PIPER_BUNDLED_THEME_CC}
)
target_include_directories(piper_studio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(piper_studio PUBLIC
    piper_canvas
    piper_core
    piper_engine
    imgui_backend
    implot
    nlohmann_json::nlohmann_json
    portable-file-dialogs::portable-file-dialogs
)

add_executable(piper_editor ${CMAKE_CURRENT_SOURCE_DIR}/main.cc)
target_link_libraries(piper_editor PRIVATE piper_studio)
set_target_properties(piper_editor PROPERTIES OUTPUT_NAME piper-editor)

# Wheel scripts land on PATH, so installing the wheel provides the piper-editor command.
if (SKBUILD)
    install(TARGETS piper_editor RUNTIME DESTINATION ${SKBUILD_SCRIPTS_DIR})
endif()
