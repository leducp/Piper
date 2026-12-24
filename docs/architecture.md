# Architecture

## Components

Piper is a flat layout of peer subdirectories with a strict layering
rule. Each component owns one concern and the dependency graph is
acyclic.

```
core/        (piper)         domain layer: graph data, registry, V2 (de)serializer,
                             command stack, diagnostics, theme parsing.
                             Depends on: stdlib + nlohmann_json. No GUI deps.

engine/      (piper::engine) runs a graph: steps, build, tick.
                             Depends on: piper_core only.

canvas/      (piper::canvas) reusable ImGui node-editor framework.
                             Depends on: imgui only. Domain-agnostic.
                             MUST NOT link piper_core.

app/         (piper::studio) the piper-editor application. Depends on:
                             piper_core + piper_engine + piper_canvas + ImGui
                             + ImPlot + GLFW + portable-file-dialogs.

py_bindings/ (piper python)  nanobind module. Depends on: piper_core
                             + piper_engine. No GUI, no ImGui.
```

With `-DBUILD_APP=OFF`, CMake looks for no GUI dependency.

## Pull-then-push rendering

The canvas framework reads graph state and emits intent events; the
host application owns mutation. This decouples the framework from any
specific domain model.

```
   ┌────────┐ user input ┌─────────┐ events  ┌─────────────────┐
   │ window │───────────>│ canvas  │────────>│ host (app)      │
   │ GLFW   │            │ Editor  │         │ MainWindow      │
   └────────┘<───────────│         │<────────│ + CommandStack  │
              draw cmds  └─────────┘  spans  │ + piper::Graph  │
                                             └─────────────────┘
```

Each frame:

1. **Pull**: the host's adapter (`PiperCanvasGraph`) translates its
   `piper::Graph` mirror into `canvas::Node` / `canvas::Link` spans
   the framework draws.
2. **Render**: `canvas::Editor::draw()` produces ImGui draw commands
   for the current viewport, then reads the mouse: widgets drawn in a
   node body win clicks over the canvas.
3. **Events**: the host calls `Editor::consume_events()` and turns
   each event into a `piper::Command` pushed onto the document's
   `CommandStack`. The next frame's `pull` reflects the change.

The framework holds zero domain state. The adapter is the only piece
that knows about both worlds.

## CommandStack and undo

All graph mutations -- whether triggered by the canvas, the
inspector, the stages panel, the profiles panel, the right-click menu,
or paste -- flow through `CommandStack::push(cmd, graph)`. Each
command captures enough state to apply and revert deterministically.

Drag interactions and paste fan out into multiple primitive commands;
they coalesce into one undo entry by wrapping the dispatch in
`open_group() / close_group()`.

## Multi-document host

`MainWindow` owns `vector<unique_ptr<Document>>`. Each `Document`
carries its own `Graph`, `CommandStack`, `canvas::Editor`,
`PiperCanvasGraph` adapter, live engine, current stage, active profile,
and problems. A tab bar across the top selects
the active document; only the active document's editor draws each
frame.

Shared state lives on `MainWindow`: the `Theme` (including the mode
colors, `Theme::mode_colors`), the `NodeRegistry`, and the cross-tab
clipboard. Document addresses are stable (held via `unique_ptr`) so the editor's
references into per-doc fields stay valid across tab insert/erase.

The tabs of one file share a `PipelineFile`: its path and every pipeline as
last saved. A save writes the open tabs as they are now and the other
pipelines as last saved.

## Validation boundary

Each layer checks what it needs and trusts none of the others:

- **`validate_connection()`**, called by the editor for each new wire: an
  output to an input of another node, equal type tags, and a free input.
- **The loader**: the schema of the file, its references and its drift from
  the registry. It keeps what it can and reports the rest
  ([diagnostic kinds](v2_format.md#diagnostic-kinds)).
- **The editor's lints**: what is legal but probably not meant, such as a
  disconnected node or a `dt` that is not the period the node runs at.
- **`Engine::build()`**: everything a run needs, including C++ types, required
  inputs, external names, stages, cycles and profiles
  ([build diagnostics](engine.md#build-diagnostics)).

Nothing converts a value on a link or knows its unit: types that differ need a
`cast` node.

## Engine execution model

`Engine::play()` runs each stage once per tick, in the order of
`graph.stages()`. Inside a stage, a producer runs before the steps it feeds,
so they read the current tick's value, and a cycle is a build error
(`CycleDetected`).

Across stages, a consumer that runs before its producer reads the value of the
previous tick. This is how the engine resolves feedback loops: a cycle that
would be illegal inside one stage becomes a legal recurrence once it crosses a
stage boundary. In the PID demo, `control` reads what `plant` computed one
tick earlier.

Open-loop DAGs do not need multiple stages. The bundled
`filter_demo.piper` would produce identical samples if its
`generate / control / feedback` stages were collapsed into one.
Add a stage when:

- A loop closes back on itself and you need a 1-tick break to
  cut the cycle.
- A subgraph should run at a different cadence than the rest
  (a host can call `tick(stage)` selectively instead of `play()`;
  see `examples/multi_rate_demo/`).
- You want the editor to visually separate phases of the
  pipeline.

[How the engine works](engine.md) describes the build, the data flow, external
I/O, profiles, time and errors.

## Extending Piper

- **Adding a node type**: declare it in `core/src/builtin_nodes.cc` and
  its step in `engine/src/builtin_steps.cc`, or both in your own program:
  [Write a custom step](custom_step.md).
- **Adding a command**: subclass `piper::Command`, implement `apply`
  and `revert`, expose a constructor. A command that sets one field is an
  alias of `SetFieldCommand`; see `core/include/piper/commands/`.
- **Adding a diagnostic**: extend `Diagnostic::Kind` in
  `core/include/piper/diagnostic.h` and give it a severity in
  `Diagnostic::severity()`; the editor's Problems panel then shows it.
- **Replacing the canvas framework**: `canvas/` is reusable -- swap
  the adapter and the host can keep its `Graph` model unchanged.
