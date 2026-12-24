# pid_demo

Closed-loop PID controller driving a low-pass plant, with mode-keyed
gain banks. The host (the `pid_demo` binary) drives a square-wave
setpoint and switches profiles every second so the plot shows three
distinct closed-loop responses side by side.

## Pipeline

```
[control stage]                                        [plant stage]
external_input<float> "command" ──► pid.setpoint
constant<float> "kp_bank"       ──► pid.kp
constant<float> "ki_bank"       ──► pid.ki                  ┌────────┐
constant<float> "kd_bank"       ──► pid.kd       pid.out ──►│ plant  │
                                    pid.measured ◄──────────│low_pass│
                                                            │fc=2 Hz │
[probe stage]                                               └────────┘
probe_command, probe_pid_out, probe_measured
```

Stage order is `control -> plant -> probe`. `pid.measured` is wired
to `plant.out`, but `plant` runs *after* `control`, so each tick the
PID reads the plant's *previous* output -- the n-1 break that closes
the feedback loop without forming a same-stage cycle. See
`docs/architecture.md` "Engine execution model".

## Profiles

The three `constant<float>` banks each have the modes
`tight / loose / bypass`, with a value per mode. Each profile sets all three banks to the
mode of the same name, so switching profiles swaps all three gains
atomically.

| profile | kp  | ki  | kd  | comment                                       |
|---------|-----|-----|-----|-----------------------------------------------|
| tight   | 5.0 | 2.0 | 0.1 | fast tracking, smallest error                 |
| loose   | 1.0 | 0.2 | 0   | slower tracking, about half the setpoint      |
| bypass  | 0.1 | 0.0 | 0   | very weak P, plant dominates                  |

The bundled `pid<T>` step takes the derivative on the *measurement*
(not the error), so a step setpoint does not kick the controller --
nonzero `kd` is safe and just adds damping against the plant's
velocity.

## Run

```
cmake --build build -j
./build/examples/pid_demo/pid_demo                       # writes ./pid_demo.csv
python examples/common/plot.py pid_demo.csv              # writes ./pid_demo.png
```

The binary drives the host-side `external_input<float>` whose
external name is `command` (the setpoint) and switches profiles on a timer; the plot
script reads the `profile` column from the CSV and shades each region.

The binary takes optional positional args:

```
pid_demo [pipeline.piper [output.csv]]
```

It runs 4000 ticks: 4 s of simulation with 1 ms per tick, the default
`dt` member of the `pid` and `low_pass` nodes. It drives `command` with
a ±1 square wave (period 2 s) and switches profiles every 1 s of sim time:
`tight (0) → loose (1) → bypass (2) → tight (0)`. The CSV gets a
`profile` integer column; `plot.py` shades time regions by profile.

## What to look for

On `probe_measured` (the plant output):

- **tight (profile 0)**: from rest, the plant reaches 0.68 of the setpoint
  in 50 ms and 0.85 in about 0.2 s; the integral then closes the gap
  slowly (0.89 after 1 s).
- **loose (profile 1)**: settles at about half the setpoint (0.54 after
  1 s).
- **bypass (profile 2)**: the plant ends at 0.09 of the setpoint; the
  very low gain barely drives the loop.

No profile overshoots.

`probe_pid_out` shows the controller working hardest in `tight` and
almost idle in `bypass`. It jumps at each second, when the setpoint flips
and the gains change together.

## Regenerating the .piper

```
cmake --build build --target piper_py -j
PYTHONPATH=build/py_bindings python examples/pid_demo/build_pipeline.py
```

The generator is the source of truth; commit both the script and
the resulting `.piper`.
