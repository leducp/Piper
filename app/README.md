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
- **Profiles (Edit)**. One card per profile says, in words, what it
  changes relative to the ★ default profile (the profile applied at
  start), with the member values that follow, and which nodes it
  disables. Hovering a card outlines those nodes on the canvas. Each
  card lists the nodes whose mode differs between profiles, with a
  dropdown of the node's modes plus `disable (not run)`; a marked row
  differs from the default. **Show all nodes** lists every node,
  **Add node to profiles...** adds one. **★ Make default**,
  **Duplicate** and **Delete** act on the card; the default cannot be
  deleted. The active profile is switched in the toolbar only. New
  profiles and new nodes start with each node's first mode.
- **Inspector**. Edit selected node's name, stage, external I/O
  names, the node's modes (add, rename, remove; the type's own modes
  are locked) and member defaults. **Mode in profile X** picks the
  node's mode in the active profile and shows a members x modes table
  of per-mode values, the active mode's column highlighted; an empty
  cell uses the member default. A member whose value comes from the
  active mode says so under its field. Edits push through the host's
  command stack so they undo with everything else.
- **Stages (Run)**. The base tick in ms, then one row per stage in
  run order: it runs every N base ticks, each run drawn at random
  within +/- M ticks of the nominal grid. Timing is a studio setting,
  not saved in the file. **Edit stages** adds, removes, recolours and
  reorders stages.
- **Live (Run)**. Inputs on the left drive every named external
  input; the scope on the right shows every named external output.
  The inputs column has its own splitter and collapses to its arrow;
  when the dock is too narrow for both, the inputs stack above the
  scope.
  The engine's clock (`Step::now()`) is the live time, which advances
  one base tick per tick, paced on the wall clock; after a stall it
  catches up at most 100 ms and then lags the wall clock. Every
  running document keeps ticking and sampling while another tab is
  shown.
- **Probes (Run)**. Hover a wire: the cursor becomes a probe tip and
  a tooltip reads `node.pin = value` live from the running engine
  (`Engine::step_for` + `Step::output<T>` by the pin's data type).
  Click to add the pin as a scope channel; wires through net labels
  probe their source. Dragging an output pin onto the scope does the
  same. A probe adds nothing to the graph: the wire gets a numbered
  clip in the channel's colour (click it to remove the probe), and
  a middle-click on the channel's tag on the screen or its row in
  the list removes it too (named external outputs stay channels).
  Probes are kept per pipeline file in the studio settings, follow
  node renames, and drop when their pin is gone; each change is
  logged.
- **Scope (Run)**. One sample per base tick for every channel, 20 s
  of history. A fixed 10 x 8 division screen: the timebase in s/div
  (1-2-5 steps) and, per channel, a scale in units/div and an offset
  in divisions. Each pixel column draws the min/max of its samples,
  so a one-tick spike stays visible.
  - **Run / Stop** freezes or resumes the scope only, not the engine.
  - **Scan** (default) sweeps left to right over the last sweep, a
    small gap ahead of the write line. **Roll** is a strip chart.
    **Trig** holds the screen on a trigger: a channel crossing a
    level (rising or falling) or a stage running on that tick, with
    a pre-trigger share and a holdoff. **Auto** free-runs when no
    trigger comes; **Normal** keeps the last capture. **Single**
    captures the first trigger after arming, then stops; it is greyed
    while the engine is stopped or the source cannot trigger (only the
    first 64 stages can; later ones are greyed in the source list).
    Stop, a mode change, an engine rebuild or stop, or losing the last
    trigger source cancels it, and the cancellation is logged.
  - Stopped, the screen browses the captured history: wheel zooms
    time around the pointer, `-` / `+` step it along the 1-2-5 ladder
    around the centre, drag pans, double-click or **Back to live**
    returns. The s/div readout is always the one on screen; the live
    timebase is kept for Run. Shift+wheel steps the vertical scales.
  - **cursors**: two time cursors (Δt between the times under them,
    1/Δt and the selected channel's values; "—" when a cursor is off
    the data or in the scan gap) or two level cursors on the
    selected channel. The channel list shows min, max, pk-pk, mean,
    RMS and frequency of the selected channel over the screen.
  - **auto range** (on for new channels, shown channels only) grows
    the scale at once and shrinks it after 2 s inside a smaller one;
    setting a scale turns it off. It reads only min/max, again only
    when the samples or the window on screen changed. **Auto-set** picks the timebase and every scale once.
  - A trigger source that is deleted or switched off falls back to
    the first shown channel, else a stage, and the change is logged.
- **Canvas badges**. In every workspace, for the active profile, a
  node whose output reaches no named external output or probe node
  carries an `idle` tag and fades; a disabled node carries `off`
  (not run, outputs hold their last value); wires that carry nothing
  observed turn grey. In Edit and Run, errors and warnings show as a
  `!` on the node, their text on hover.
- **Rate colours**. By default the canvas colours by rate: a wire
  takes the colour of the stage its consumer pin runs on, pins their
  stage colour and a node's header its home stage. A pin staged on
  other stages carries a chip with one segment per stage it runs on
  (hover it for the list). A wire whose consumer reads the value of
  the previous tick is dashed, with a `prev tick` tag where it fits:
  its pins share no stage and the producer's stages all run after the
  consumer's first stage. Grey idle wires stay grey. The
  legend at the canvas' bottom-left switches between **rate** and
  **type** (also in the View menu) and lists each stage with its
  live rate and jitter, e.g. `sample 50 Hz ±3 ticks`, or each data
  type when colouring by type.
- **Mini-map**. Bottom-right of the canvas: nodes tinted by their
  home stage (faint outside the shown stage), a ring on the
  selection and on nodes with an error or warning, a dot on nodes
  whose output is shown in the scope, and the view rectangle. Click
  to jump, drag to pan, wheel to zoom the canvas around that point.
  It fades while the whole graph is in view. `M` over the canvas or
  the View menu toggles it.
- **Callouts (Edit)**. Each error gets a one-line callout in free
  space next to its node (right, left, above, then below), full text
  on hover; `x` dismisses it until its text changes. A callout never
  covers a node: with no room it collapses to the node's `!`, ringed,
  and a click on it opens the full text with its fixes. Clicking a
  node's `!` shows its problems as callouts again, warnings included;
  such a pinned callout may cover node bodies but never a header.
  **Fix** appears when the fix is unambiguous: name an unnamed
  external after its node, give a node missing a mode its first
  mode, put a node without stage on the only stage. Fixes undo like
  any edit and are logged.
- **Problems (Check)**. Lints and load diagnostics grouped as errors,
  warnings and info, each group shown or hidden with its count
  button. Each row names its node; click it to select and centre the
  node. Rows carry the same **Fix** as the callouts. Both are checked
  against the current graph: a load diagnostic disappears once an
  edit resolves it (e.g. rewiring a mismatched link) and returns on
  undo. What the loader dropped or repaired (duplicate ids, skipped
  entries, a replaced default profile) is in the log only, so it does
  not block Run.
- **Log (Check)**. Messages of the session with their time: saves,
  loads and every load diagnostic (with its file and pipeline), node
  packs, theme reloads, engine build failures. **Copy**
  puts them on the clipboard; **Clear** empties the list.
- **Status bar**. Current path (or `(unsaved)`), the run status,
  outside Check one problem count coloured by the worst severity
  (click it to open Check), the cursor position and zoom, then the
  latest warning or error of the log, if any (click it to open the
  log).
- **Toolbar**. On a narrow window the stage controls fold into one
  `stage:` dropdown (stages, previous / next, cycle), then the
  shortcut hints and the `profile` label go; when even that does not
  fit, profile and stage move into the `...` menu. No control is
  clipped.
- **Command palette (Ctrl+K)**. Lists every action with its shortcut:
  workspaces, run / stop, file, undo, arrange, view toggles, stages,
  profiles, `Probe <node.pin>` for every output pin, `go to <node>`
  and `add node <type>`. Typing filters on every word; arrows move
  the highlight; Enter in the search field runs it; Esc closes. An
  action that cannot run shows greyed with its reason, and Enter on
  it logs that reason. The menus draw the same actions
  (`app/actions.h`), so labels, shortcuts and reasons match.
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
| hover / click a wire (Run)   | probe tip and live value / probe it   |
| drag an output pin to scope  | probe it                              |
| click a probe clip           | remove the probe                      |
| middle-click a scope channel | remove that probe (tag or list row)   |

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
| `M` (canvas hovered)        | toggle the mini-map                       |
| `Ctrl+K`                    | command palette                           |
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
and fill of the ok / warn / bad / info / idle pills and boxes),
`channels` (up to eight scope channel colours, in channel order) and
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
