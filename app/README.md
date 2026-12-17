# piper-editor

The Piper V2 GUI editor. Built on top of `piper_canvas` (rendering
and interaction) and `piper_core` (graph data model, V2
serializer, command stack). No engine -- the editor produces V2
JSON that an external engine consumes.

## Running

```
./build/app/piper-editor                                 # blank document
./build/app/piper-editor path/to/file.piper              # open a file at startup
```

The editor finds `data/theme.json` automatically when launched from
the project root or from `build/`.

## Layout

```
| File | Edit | View | Help |
| [Edit F1|Run F2|Check F3]  [Run]  profile [combo]  show stage [combo] [<] [>] [ ] cycle |
+--------------+--------------------------------------+-----------+
| side panel   | canvas (shared by every workspace)   | Inspector |
|              +--------------------------------------+ (Edit,    |
|              | Live dock (Run only)                 |  Run)     |
+--------------+--------------------------------------+-----------+
| <path>  * running ...  (N problems)  x y zoom  * latest warning |
```

- **Workspaces**. `F1` / `F2` / `F3` (or the toolbar tabs, or the
  View menu) switch the panels around the canvas; the canvas, its
  selection and its view stay the same.
  - **Edit**: **Profiles** on the left, **Inspector** on the right.
  - **Run**: **Stages** with their live timing on the left, the
    **Live** dock under the canvas, and the **Inspector** collapsed
    on the right (`Ctrl+B` or its arrow opens it for live tuning).
  - **Check**: **Problems** and **Log** on the left, nothing else.
- **Toolbar**. The green **Run** starts the live engine on the base
  tick and switches to Run; **Stop** tears it down. Run is greyed
  while the pipeline has errors. **profile**
  selects the active profile. **show stage** only dims the canvas
  around one stage; **cycle** steps the shown stage every 2 s and
  never runs anything.
- **Profiles**. Add a profile, then one fold per profile with
  "Set active", "Set default" (the profile applied at start) and
  "Delete", then each step's mode in that profile. The default
  profile cannot be deleted; make another profile the default first.
  Mode pickers offer only the step's modes. New profiles and new
  nodes start with each step's first mode.
- **Inspector**. Edit selected node's name, stage, mode, external
  I/O names, the node's modes (add, rename, remove; the type's own
  modes are locked) and member values: each member shows its default
  value and optional per-mode values. Edits push through the host's
  command stack so they undo with everything else.
- **Stages (Run)**. The base tick in ms, then one row per stage in
  run order: it runs every N base ticks, each run drawn at random
  within +/- M ticks of the nominal grid. Timing is a studio setting,
  not saved in the file. **Edit stages** adds, removes, recolours and
  reorders stages.
- **Live (Run)**. Inputs on the left drive every named external
  input; plots on the right show every named external output, one
  sample per base tick, about 10 s of history. The engine's clock
  (`Step::now()`) is the live time, which advances one base tick per
  tick, paced on the wall clock; after a stall it catches up at most
  100 ms and then lags the wall clock. Every running document keeps
  ticking and sampling while another tab is shown.
- **Problems (Check)**. Lints and load diagnostics grouped as errors,
  warnings and info, each group shown or hidden with its count
  button. Each row names its node; click it to select and centre the
  node. Both are checked against the current graph: a load diagnostic
  disappears once an edit resolves it (e.g. rewiring a mismatched
  link) and returns on undo. What the loader dropped or repaired
  (duplicate ids, skipped entries, a replaced default profile) is in
  the log only, so it does not block Run.
- **Log (Check)**. Messages of the session with their time: saves,
  loads and every load diagnostic (with its file and pipeline), node
  packs, theme reloads, engine build failures. **Copy**
  puts them on the clipboard; **Clear** empties the list.
- **Status bar**. Current path (or `(unsaved)`), the run status,
  outside Check one problem count coloured by the worst severity
  (click it to open Check), the cursor position and zoom, then the
  latest warning or error of the log (click it to open the log).
- **Greyed controls**. A control that cannot act right now is greyed,
  never hidden; hover it to read why (e.g. Run with errors, Align
  with fewer than two nodes selected, Delete on the default profile,
  an Open Recent entry whose file no longer exists).

The side panel, the inspector and the Live dock are resizable (drag
their splitters); each workspace keeps its own sizes for the session.

## Mouse

| Action                       | Effect                                |
|---                           |---                                    |
| middle-drag                  | pan the canvas                        |
| wheel                        | zoom around the cursor                |
| left-click on node           | select (replace), shift-click extends |
| left-click + drag on empty   | box-select                            |
| left-drag on selected node   | move selection (multi-node group)     |
| left-drag on a pin           | drag-to-connect; ghost colored by    |
|                              | the host's `Connect` rules            |
| right-click on node          | per-node menu (Set stage, Set mode)   |
| right-click on empty canvas  | Add node + Display stage menus        |

## Keyboard

| Chord                       | Action                                    |
|---                          |---                                        |
| `Delete` / `Backspace`      | delete selected node(s)                   |
| `Ctrl+C` / `Ctrl+V`         | copy / paste selection (preserves cluster |
|                             | shape relative to the cursor)             |
| `Ctrl+Z` / `Ctrl+Shift+Z`   | undo / redo                               |
| `Ctrl+S`                    | save (asks for a path if none)            |
| `Ctrl+Q`                    | quit                                      |
| `F1` / `F2` / `F3`          | Edit / Run / Check workspace              |
| `Ctrl+B`                    | toggle the inspector (Edit, Run)          |
| `Ctrl+G`                    | toggle snap-to-grid                       |
| `Alt+Left` / `Alt+Right`    | previous / next stage                     |

All app shortcuts use `ImGui::Shortcut` with `RouteAlways` so
ImGui's default keyboard navigation never claims them first.

## Theme

`data/theme.json` is loaded at startup and watched for changes
once a second. Edit the file (e.g. tweak `types.float` or add a
`mode_colors.passthrough` entry), save, and the canvas restyles
within a frame. See `docs/v2_format.md` for the full schema.

Version 3 adds a `ui` section for the studio chrome: `colors`
(surfaces, text, accent and status colours), `tones` (text, border
and fill of the ok / warn / bad / info / idle pills and boxes) and
`metrics` (rounding, padding, spacing, borders). Version 2 files
still load with the default chrome. Unknown keys under `ui` are
reported in the log, as are metrics out of range (e.g.
`disabled_alpha` outside 0 to 1, a negative padding), which keep
their default.

## Examples

- `examples/filter_demo/` -- low-pass filter pipeline.
- `examples/am_radio/` -- AM modulator + receiver chain.
- `examples/motor_control_dual_jacobian/` -- two-channel motor
  control with cross-stage feedback
  (`docs/motor_control_walkthrough.md`).

Each demo ships its own runner binary + plot script under
`examples/<name>/`. See the per-demo READMEs for run commands.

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
  commands so the canvas, inspector, and any future scripted edit
  share one undo stack.
