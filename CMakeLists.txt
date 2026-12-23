cmake_minimum_required(VERSION 3.28)

project(piper)

if (SKBUILD AND NOT CMAKE_CI_BUILD)
    execute_process(
        COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/setup_build.sh" "${CMAKE_BINARY_DIR}"
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMAND_ERROR_IS_FATAL ANY)
endif()

if (SKBUILD)
    set(PIPER_VERSION "${SKBUILD_PROJECT_VERSION_FULL}")
elseif (EXISTS "${PROJECT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND git describe --tags --match "v[0-9]*"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE PIPER_VERSION
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    string(REGEX REPLACE "^v" "" PIPER_VERSION "${PIPER_VERSION}")
endif()
if (NOT PIPER_VERSION)
    set(PIPER_VERSION "0.0.0")
endif()

list(APPEND CMAKE_FIND_ROOT_PATH ${CMAKE_BINARY_DIR})
# CMAKE_FIND_ROOT_PATH re-rooting doesn't reach the binary dir on native
# Windows; a plain prefix does, on every platform.
list(APPEND CMAKE_PREFIX_PATH ${CMAKE_BINARY_DIR})

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(flags)

enable_testing()

# Wheel builds include bindings and the editor, but omit tests and examples.
if (SKBUILD)
    set(BUILD_TESTS_DEFAULT       OFF)
    set(BUILD_PY_BINDINGS_DEFAULT ON)
    set(BUILD_EXAMPLES_DEFAULT    OFF)
else()
    set(BUILD_TESTS_DEFAULT       ON)
    set(BUILD_PY_BINDINGS_DEFAULT OFF)
    set(BUILD_EXAMPLES_DEFAULT    ON)
endif()

option(BUILD_TESTS        "Build tests"             ${BUILD_TESTS_DEFAULT})
option(BUILD_PY_BINDINGS  "Build Python bindings"   ${BUILD_PY_BINDINGS_DEFAULT})
option(BUILD_APP          "Build the editor app"    ON)
option(BUILD_EXAMPLES     "Build example binaries"  ${BUILD_EXAMPLES_DEFAULT})
option(BUILD_BENCHMARKS   "Build benchmarks"        OFF)

add_subdirectory(core)
add_subdirectory(engine)

if (BUILD_EXAMPLES)
    add_subdirectory(examples/common)
    add_subdirectory(examples/filter_demo)
    add_subdirectory(examples/am_radio)
    add_subdirectory(examples/multi_rate_demo)
    add_subdirectory(examples/pid_demo)
endif()

if (BUILD_APP)
    add_subdirectory(canvas)
    add_subdirectory(vendor/imgui_backends)
    add_subdirectory(vendor/implot)
    add_subdirectory(app)
    if (BUILD_EXAMPLES)
        add_subdirectory(examples/canvas_demo)
    endif()
endif()

if (BUILD_PY_BINDINGS)
    add_subdirectory(py_bindings)
endif()

if (BUILD_TESTS)
    add_subdirectory(tests)
endif()

if (BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
