# Work in the editor

Use the [PID demo](index.md#open-the-pid-demo) for these exercises. Choose
**File → Save As...** and work in a copy so you can return to the bundled
example later. Press **F** with the canvas focused to fit the graph. Use the
**show stage** dropdown to highlight one stage at a time, and select **(all)**
to see the whole pipeline. **cycle** steps through the stages every 2 s; it
only changes the display.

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
   shows the same value as `probe_measured` in **Live**. Save with **Ctrl+S**.
   Run is greyed while the pipeline has errors; hover it to see how many.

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

## Time the stages

In **Run**, the **base tick** sets the period of the live run, paced on the
wall clock. Each stage runs every N base ticks; with `+/- M`, each run is
drawn at random within M ticks of its nominal time, to try a pipeline against
a jittery producer. `Step::now()` returns the live time, which advances one
base tick per tick. Stage timing belongs to the studio and is not saved in
the pipeline file.

When you need an operation beyond the available node types,
[write a custom step](custom_step.md).
