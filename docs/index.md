# Introduction

Piper is a visual editor and runtime for control-system pipelines. Wire typed
nodes on the canvas, configure them with profiles, and run a pipeline in the
editor or from your own program.

The bundled PID demo balances a simulated inverted pendulum. In this tutorial,
you’ll run it, change a profile, and see how the pendulum responds.

## Build the Piper editor

Building the editor requires a C++20 toolchain, CMake 3.28 or later, Conan 2.10
or later, and the GLFW development dependencies for your platform. Run the
following commands from the repository root.

```bash
./setup_build.sh build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target piper_editor --parallel
```

## Open the PID demo

From the repository root, open the demo in the editor you just built.

```bash
./build/app/piper-editor examples/pid_demo/pid_demo.piper
```

## Run the engine

1. Click **Run** in the toolbar to open the **Live** panel.
2. Watch `probe_measured` settle toward zero as the controller brings the
   pendulum upright. Drag the `command` slider to ask for a small tilt. You
   can also **Ctrl+click** the slider and enter `0.15` radians. Watch
   `probe_measured` follow `probe_command`.
3. Return `command` to zero and let the pendulum settle. Select `loose` from
   the **Profile** dropdown in **Live**, then try the same tilt again. The
   lower gains change how quickly the pendulum responds and settles.

<!-- Refresh the screenshot with bash tools/capture-docs-screenshots.sh. -->
![Piper’s Live panel after a setpoint change in the tight profile. Separate plots show the angle command, applied torque, and measured angle.](assets/pid-demo-live.png)

Continue to [Key concepts](key_concepts.md) to see how the graph
produces that response, then [work in the editor](editor.md) to change the
configuration yourself.
