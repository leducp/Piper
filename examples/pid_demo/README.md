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

| profile | kp  | ki  | kd   | Response                         |
| ------- | --- | --- | ---- | -------------------------------- |
| tight   | 5.0 | 2.0 | 0.05 | Faster tracking                  |
| loose   | 1.0 | 0.2 | 0    | Slower tracking                  |
| bypass  | 0.1 | 0.0 | 0    | Weak proportional correction     |

The `pid<T>` step computes error as `measured - setpoint` and estimates
velocity from successive measurements. This avoids derivative kick when the
setpoint changes. The `integral_antiwindup` member caps the magnitude of
the accumulated integral correction, including the integral gain. Setting
`ki` to zero pauses accumulation and keeps the correction built up so far.

## Run

```
cmake --build build -j
./build/examples/pid_demo/pid_demo                       # writes ./pid_demo.csv
python examples/pid_demo/plot.py pid_demo.csv            # writes ./pid_demo.png
```

The binary drives the host-side `external_input<float>` whose
external name is `command` (the setpoint) and switches profiles on a timer; the plot
script reads the `profile` column from the CSV and shades each region.

The binary takes optional positional args:

```
pid_demo [pipeline.piper [output.csv]]
```

It runs 4000 ticks (4 s of simulation at the engine's 1 kHz
`tick_period`), driving `command` with a ±1 square wave (period 2 s)
and switching profiles every 1 s of sim time:
`tight (0) → loose (1) → bypass (2) → tight (0)`. The CSV gets a
`profile` integer column; `plot.py` shades time regions by profile.

## What to look for

On `probe_measured` (the plant output):

- **tight (profile 0)** reaches about `0.76` in the first 50 ms, then
  continues toward the setpoint of `1`.
- **loose (profile 1)** responds more slowly and reaches about `-0.41`
  before the next setpoint change to `1`.
- **bypass (profile 2)** brings the plant back across zero, reaching about
  `0.25` before the next profile switch.

`probe_pid_out` shows the controller working hardest in `tight`. The
setpoint and profile change together at 1, 2, and 3 seconds.

## Regenerating the .piper

```
cmake --build build --target piper_py -j
PYTHONPATH=build/py_bindings python examples/pid_demo/build_pipeline.py
```

The generator is the source of truth; commit both the script and
the resulting `.piper`.
