# Motor-control walkthrough

This walkthrough reads a graph whose nodes span several stages:
`examples/motor_control_dual_jacobian/motor_control_dual_jacobian.piper`.

```
constant<float>(target_x) ----+
                              +-> jacobian_2x2(jacobian) -> motor(motor_a) -> probe<float>(pose_a)
constant<float>(target_y) ----+                          -> motor(motor_b) -> probe<float>(pose_b)
```

Two cartesian-space targets feed a 2x2 jacobian whose two outputs drive two
motors. Each motor's measured pose comes back as feedback.

It is a graph to look at. `jacobian_2x2`, `motor` and `probe` stand for the
nodes of a real project and have no step, so **Run** is greyed. To run a
pipeline, open the [PID demo](index.md#open-the-pid-demo).

```
./build/app/piper-editor examples/motor_control_dual_jacobian/motor_control_dual_jacobian.piper
```

## What to look at

Pick a stage in the toolbar's **stage:** dropdown, or press `Alt+Right`, to
highlight it. **Cycle stages every 2 s**, in the same dropdown, steps through
them.

- **Three stages.** A tick runs `transmission`, then `control`, then
  `feedback`. The jacobian is on `transmission`, the targets and the motors on
  `control`, the probes on `feedback`.
- **The Bus pattern.** A `motor` sits on the `control` stage, but its
  `measured` pin is staged on `feedback`. Show `feedback`: `command` dims while
  `measured` stays bright -- and vice versa for `control`. One node represents
  one device, even though its pins live in different stages.
- **Dashed wires.** The targets run after the jacobian that reads them, so
  the jacobian gets their value from the previous tick: these two wires are
  dashed. All the others carry the value of the current tick. See the
  [engine execution model](architecture.md#engine-execution-model).

## Tweak it

Choose **File → Save As...** first to keep the example as it is.

- Click `target_x` and change `value` from `1.0` to `0.5` in the
  **Inspector**.
- Rename `motor_a`: edit the Inspector's `name` field and press **Enter**.
- Add a node: right-click empty canvas, **Add node**, any type. Drag from one of
  its pins to wire it in. An input takes one wire: dropping a second one
  on it does nothing.
- Disable a node: right-click it, **Set mode (default) → disable (not run)**. Its
  body fades, and the engine would skip it.

## Check it

Press `F3` to open the **Check** workspace. The example shows five
infos, one per node without a step. Show the `feedback` stage, add an
`abs<float>` node from **arithmetic** and leave it disconnected. The status bar
count turns red, and Check adds:

```
1 error
  input 'abs<float>.in' has no source
1 warning
  node 'abs<float>' is disconnected
```

Click a problem to select and centre its node.
