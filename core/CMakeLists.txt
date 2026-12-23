find_package(nlohmann_json REQUIRED)

set(PIPER_CORE_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/builtin_nodes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/color.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/command_stack.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/commands_composite.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/commands_labels.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/commands_modes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/commands_nodes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/commands_stages.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/connect.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostic.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/diagnostic_helpers.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/errors.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/file.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/graph.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/graph_labels.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/graph_modes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/graph_stages.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/modes.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/observed.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/registry.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rgba_io.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/serialize_checks.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/serialize_document.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/serialize_loader.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/serialize_registry.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/serialize_writer.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/theme.cc
)

add_library(piper_core ${PIPER_CORE_SRCS})
target_compile_features(piper_core PUBLIC cxx_std_23)
target_include_directories(piper_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(piper_core PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(piper_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
