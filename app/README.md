# piper-editor

The Piper V2 GUI editor. Built on top of `piper_canvas` (rendering
and interaction), `piper_core` (graph data model, V2 serializer,
command stack) and `piper_engine` (the live run).

## Running

```
./build/app/piper-editor                                 # blank document
./build/app/piper-editor path/to/file.piper              # open a file at startup
./build/app/piper-editor --workspace=run file.piper      # start in Run (or check)
```

The editor reads `data/theme.json` when launched from the project root,
from `build/` or from `build/app/`; elsewhere it uses the copy built into it.

[Work in the editor](../docs/editor.md) describes the workspaces, the live
run, the mouse and the keyboard.

## Live run

- **Run** builds an engine from the graph on the UI thread and ticks it on the
  base tick, paced on the wall clock. After a stall it catches up at most
  100 ms, then lags; the status bar then shows the measured rate. Every
  running document keeps ticking while another tab is shown.
- An edit that changes what runs (wires, nodes, stages, modes, member values,
  external names) rebuilds the engine: its state, its clock and the capture
  start over. Layout edits (moving nodes, colours, notes, annotations, node
  names) leave the run alone; `Command::affects_execution()` tells them apart.
- The scope keeps one `double` per channel and base tick for 20 to 25 s: about
  50 MB for 25 channels at 10 kHz, as much again while a capture is frozen.
  `scope_capture` holds the acquisition and has no ImGui dependency;
  `scope_screen.cc` draws it with ImPlot, from per-column min/max traces that
  are recomputed only when the picture changes.
- `MainWindow::menu_actions()` is the one table of what the studio can do:
  label, key chords, why it is greyed. It drives the keyboard, the menus, the
  shortcut list and the palette. Chords use `ImGui::Shortcut` with
  `RouteAlways` so ImGui's own keyboard navigation never claims them first.

## Theme

`data/theme.json` is loaded at startup and watched for changes
once a second. Edit the file (e.g. tweak `types.float` or add a
`modes.passthrough` entry) and save: the canvas restyles. The file holds
every key the editor reads but `font` (`path` and `size`, which
**View → Font...** overrides).

The `ui` section styles the studio chrome: `colors`
(surfaces, text, accent and status colours), `tones` (text, border
and fill of the ok / warn / bad / info / idle pills and boxes),
`channels` (up to eight scope channel colours, in channel order) and
`metrics` (rounding, padding, spacing, borders). Unknown keys under `ui` are
reported in the log, as are metrics out of range (e.g.
`disabled_alpha` outside 0 to 1, a negative padding), which keep
their default.

## Examples

- `examples/filter_demo/` -- low-pass filter pipeline.
- `examples/am_radio/` -- AM modulator + receiver chain.
- `examples/pid_demo/` -- PID loop with three gain profiles.
- `examples/multi_rate_demo/` -- jittery 50 Hz sensor resampled at 1 kHz.
- `examples/signals/` -- tour of the built-in generators, editor only.
- `examples/motor_control_dual_jacobian/` -- two-channel motor
  control with cross-stage feedback, to look at only
  ([walkthrough](../docs/motor_control_walkthrough.md)).

The first four have a runner binary and a plot script; see their READMEs.

## Architecture

```
        canvas events                edit commands
piper-editor (app/) ----------> CommandStack ----> piper::Graph
       ^                                                |
       |                                                |
       +-- PiperCanvasGraph adapter (mirror) <----------+
                  ^
                  |
           piper::canvas::Editor (rendering, selection, drag)
```

- The canvas framework is **type-agnostic**: it knows about pins,
  nodes, links, and `type_tag` equality. Every domain rule
  (Connect verdicts, mode/stage dimming, type colors) is host
  policy injected through `PiperCanvasGraph`.
- The host (this binary) bridges canvas events into `core`
  commands so the canvas and the panels share one undo stack.
