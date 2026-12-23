# Work in the editor

Use the [PID demo](index.md#open-the-pid-demo) for these exercises. Choose
**File → Save As...** and work in a copy so you can return to the bundled
example later. Press **F** with the canvas focused to fit the graph. Use the
toolbar's **stage:** dropdown, or `Alt+Left` / `Alt+Right`, to highlight one
stage at a time, and select **(all)** to see the whole pipeline. **Cycle every
2 s** steps through the stages; it only changes the display.

## Pick a workspace

The toolbar tabs switch the panels around the canvas. The canvas, its
selection and its view stay the same.

| Workspace | Key  | Panels |
|---        |---   |---     |
| **Edit**  | `F1` | **Profiles** on the left, **Inspector** on the right. |
| **Run**   | `F2` | **Stages** and their timing on the left, **Live** under the canvas, the **Inspector** collapsed on the right (`Ctrl+B` opens it). |
| **Check** | `F3` | **Problems** and the session **Log** on the left. |

## Edit a member value

1. In **Edit**, select `kp_bank` in the canvas. Under **Members**, the `value`
   field is the default (`1.0`). The row labeled `tight` overrides it with
   `5.0`.
2. Change the `tight` override to `3.0` and press **Enter**. Run the pipeline
   in the `tight` profile and change `command` in **Live** to see the effect.
   The `loose` mode still uses the default.

Changing a member, a wire, a stage or a mode while the pipeline runs restarts
the run from t = 0. Moving nodes does not.

To add an override, use **+ value for mode** under the member. Piper starts
the override with the current default. To add another mode to this node,
enter its name under **Modes** and click **Add mode**.

## Choose a mode in a profile

In **Edit**, expand `loose` under **Profiles**. In the `kp_bank` row, select the `tight`
mode. Activating `loose` now gives `kp_bank` the `tight` value while `ki_bank`
and `kd_bank` still use `loose`. You can also edit a selected node's mode for
the active profile in the **Inspector**.

- **Set active** switches the current profile. The toolbar dropdown does the
  same thing.
- **Set default** chooses the startup profile saved in the pipeline file.
- **Add profile** creates a profile with each node's first mode selected.

## Add an output probe

1. Stop the pipeline. Right-click an empty part of the canvas and choose
   **Add node → external**, then select `external_output<float>`. Select the
   new node and set its **primary** stage to `probe` in the **Inspector**.
2. Drag from `plant.out` to the new node's `in` pin. The existing link to
   `probe_measured` can stay wired to the same output.
3. Under **External I/O** in the **Inspector**, enter `plant_copy` in the
   **External name** field and press **Enter**.
4. Click **Run**: the studio switches to the Run workspace, and `plant_copy`
   appears in the scope as a channel tracing over `probe_measured`. Save with
   **Ctrl+S**.
   Run is greyed while the pipeline has errors, or holds a node type the studio
   has no step for; hover it to see why.

## Check the problems

The status bar shows the number of problems, in the colour of the worst
one: red for an error, orange for a warning, blue for info. Click it, or
press `F3`, to open **Check**. Problems are grouped by severity; the count
buttons at the top show or hide each group. Click a problem to select and
centre its node. Problems follow the current graph: a problem found on load,
such as a link between pins of different types, disappears once you fix it.

**Log**, next to **Problems**, lists the messages of the session: saves,
loads with every message of the loader, engine build failures. What the
loader dropped or repaired, such as a duplicate id, is listed there only. The end of the status bar repeats the latest
warning or error; click it to open the log.

A control that cannot act is greyed rather than hidden. Hover it to read
why, for example **Delete** on the default profile or **Align** with a
single node selected.

## Read the scope

In **Run**, the scope under the canvas shows every named external output as
a channel. It samples every base tick, keeps 20 s of history, and draws each
pixel column as the min/max of its samples, so a one-tick spike shows.

1. Start the PID demo and move `command` in **Live**. In **Scan** the trace is
   written left to right over the previous sweep; **Roll** scrolls instead.
   The wheel, or `-` / `+` next to the timebase, changes the seconds per
   division while it runs. Drag the picture to look back: it freezes, and
   **Back to live** or a double-click resumes.
2. Choose **Trig**, then `probe_measured` as the source, **rise** and a level
   between the old and new command; you can also drag the level line marked
   **T** on the screen. Each step of `command` now lands at the
   same place on the screen; **pre** sets how much comes before it. A stage can
   be the source too: the screen then aligns on the ticks where it ran.
   **Normal** keeps the last capture when no trigger comes; **Auto** free-runs.
3. With the engine running, click **Single**, then move `command`: the scope
   captures that step once and stops.
4. Stopped, the wheel zooms time around the pointer, `-` / `+` zoom around
   the centre, and a drag pans the captured history. The scales stay as they
   are: **Auto-set** fits them to what is on the screen. The s/div readout
   follows the zoom; going back to live restores the live timebase.
   With the mouse over the screen, **Escape** undoes the wheel zoom, and goes
   back to live if a drag froze the picture. After **Stop** or a completed
   **Single** it only resets the zoom: the capture stays.
5. Choose **cursors → time** and drag the two cursors: the readout gives Δt,
   1/Δt and the selected channel's values, or "—" where there is no data.
   In **Scan**, Δt is between the times under the cursors, across the sweep.
   The channel list gives min, max, pk-pk, mean, RMS and frequency over the
   screen.

Each channel has a scale in units per division and an offset in divisions.
**auto range** follows the signal calmly: it grows at once and shrinks only
after the signal stayed 2 s inside a smaller scale. Shift+wheel steps the
scales of every shown channel. **Auto-set** fits the timebase and every scale
once. Stopping the scope does not stop the engine. Samples are stored as
`double`: 64-bit integers beyond 2^53 lose their last digits.

## Time the stages

In **Run**, the **base tick** sets the period of the live run, paced on the
wall clock. Each stage runs every N base ticks; with `+/- M`, each run is
drawn at random within M ticks of its nominal time, to try a pipeline against
a jittery producer. `Step::now()` returns the live time, which advances one
base tick per tick. Changing a stage's timing moves its next run to one new
period after the last one. When the studio cannot keep up with the base tick,
the status bar shows the rate it reaches. Stage timing belongs to the studio
and is not saved in the pipeline file.

## Mouse and keyboard

| Action                       | Effect                                |
|---                           |---                                    |
| middle-drag                  | pan the canvas                        |
| wheel                        | zoom around the cursor                |
| left-click on node           | select (replace), shift-click extends |
| left-click + drag on empty   | box-select                            |
| left-drag on selected node   | move selection (multi-node group)     |
| left-drag on a pin           | drag-to-connect; the wire's colour    |
|                              | says whether the target accepts it    |
| right-click on node          | per-node menu (Set stage, Set mode)   |
| right-click on empty canvas  | Add node menu                         |
| `Escape` over the scope      | reset its view                        |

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

When you need an operation beyond the available node types,
[write a custom step](custom_step.md).
