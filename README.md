# Piper

Visual editor and runtime for control-system pipelines. Design and run a
pipeline in the editor, or save it as `.piper` JSON and run it in a host
application. Built on ImGui, GLFW, and Conan 2.

```
target_x ----+
              +-- jacobian -- motor_a -- pose_a    [control / feedback]
target_y ----+               motor_b -- pose_b
```

## Status

The editor is usable end-to-end: build, save, load, edit, undo,
paste, multi-stage, multi-mode, multi-document. Python bindings expose
the domain layer and the engine: script, validate and run pipelines.

The V1 sources live on the `v1_legacy` branch for anyone who needs
them.

## Install the editor

```
uv tool install "piper @ git+https://github.com/leducp/Piper"
piper-editor my_pipeline.piper
```

Or run it once without installing:

```
uvx --from "piper @ git+https://github.com/leducp/Piper" piper-editor my_pipeline.piper
```

`pip install` works the same way. Either builds the wheel locally, so it needs the
toolchain listed under [Building](#building). Pin a release with `@v<version>` to match the
libraries your host links ([use Piper from your own
project](docs/custom_step.md#use-piper-from-your-own-project)).

## Quick start

```
git clone <repo>
cd Piper
./setup_build.sh build           # generates Conan profile + installs deps
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

./build/app/piper-editor examples/filter_demo/filter_demo.piper
```

The editor opens to a low-pass filter demo
(`examples/filter_demo/README.md`). For a multi-stage motor-control
walkthrough see `docs/motor_control_walkthrough.md`.

`filter_demo`, `am_radio`, `pid_demo` and `multi_rate_demo` each build a program
that writes a CSV file to plot; the README of the example has the commands.
`examples/signals/` is an
editor-only tour of the built-in generators.

## User guide

The [user guide](docs/index.md) introduces Piper through the bundled PID demo,
then shows how to edit a pipeline and write a custom C++ step.

To preview the documentation site from the repository root, run
`uvx zensical@0.1.1 serve` and open <http://localhost:8000>.

## Repository layout

```
core/           domain layer: graph data, JSON (de)serializer, command stack
engine/         runs a graph: steps, build, tick
canvas/         reusable ImGui node-editor framework
app/            piper-editor binary (uses canvas + core + engine)
py_bindings/    nanobind module exposing core and engine to Python
examples/       bundled .piper graphs and their runners
benchmarks/     engine benchmarks (-DBUILD_BENCHMARKS=ON)
data/           default theme.json
docs/           user guide and reference
tests/          gtest suites for core, engine, canvas, app
conan/          dependencies, and the recipe of the core + engine package
vendor/         ImPlot and the ImGui backends
```

Per-subdir READMEs:

- [`canvas/README.md`](canvas/README.md) -- the framework's API
  surface, layering rule (no piper_core dep), pull/push contract,
  events, hooks.
- [`core/README.md`](core/README.md) -- the headers by concern, how to
  build, save and edit a graph from C++.
- [`app/README.md`](app/README.md) -- running the editor, live run,
  theme, architecture sketch.
- [`py_bindings/README.md`](py_bindings/README.md) -- Python module:
  install, exposed API, examples.

## Reference docs

- [`docs/architecture.md`](docs/architecture.md) -- the components,
  pull-then-push render model, which layer checks what.
- [`docs/engine.md`](docs/engine.md) -- how a graph is built and
  ticked, and the host's side of it.
- [`docs/v2_format.md`](docs/v2_format.md) -- on-disk JSON schema
  for graphs and registries.
- [`docs/type_system.md`](docs/type_system.md) -- type tags and the
  built-in node types.
- [`docs/motor_control_walkthrough.md`](docs/motor_control_walkthrough.md)
  -- a multi-stage graph, in the editor.

## Building

Requires CMake 3.28, Conan 2.10+, a C++23 toolchain, and either GLFW
system deps (Linux: `libxkbcommon-dev`, `libwayland-dev`, ...) or
the equivalent on macOS / Windows. `setup_build.sh` generates a
Conan profile and resolves dependencies.

## Tests

```
cmake --build build
ctest --test-dir build
```

One gtest binary per component, `build/tests/<name>/piper_<name>_test` for
`core`, `engine`, `canvas` and `app`. With `-DBUILD_PY_BINDINGS=ON`, ctest also
runs the Python tests.

The canvas demo (`build/examples/canvas_demo/canvas_demo`) drives
the framework over a tiny `DemoGraph` independent of `piper_core`
-- it's the framework's smoke test in human form.

## Licence

CeCILL-C.
