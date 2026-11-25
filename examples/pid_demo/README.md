# PID demo

A PID controller balances an inverted pendulum and follows a small angle
command. Open `pid_demo.piper` in Piper to try the `tight` and `loose`
profiles using the **Live** panel.

## Plant and feedback

The `pendulum<float>` node simulates the inverted pendulum. Its `torque`
input is in N·m and its `theta` output is in radians, with zero upright.
The step integrates the following equation using semi-implicit Euler.

```text
m l² θ̈ = m g sin(θ) + torque − nu_f θ̇
```

The plant uses the node defaults of `m = 1 kg`, `l = 1 m`, and
`nu_f = 0.1 N·m·s/rad`, with `g = 9.81 m/s²`. The demo starts at `0.05 rad`
with zero angular velocity. The controller and plant both use `dt = 0.01 s`.

Within each tick, `control` reads the previous pendulum angle and sends new
torque to `plant`. The `plant` stage advances the simulation, and `probe`
publishes the command, applied torque, and updated angle.

## Compare profiles

| Profile | kp | ki | kd |
| --- | ---: | ---: | ---: |
| `tight` | 100 | 100 | 10 |
| `loose` | 25 | 0 | 10 |

Each profile selects the matching mode on all three gain banks. The PID’s
`integral_antiwindup` member caps the integral correction at ±10 N·m. In
the editor, start with a zero command and watch the pendulum recover from
the initial tilt. Try a command of `0.15 rad`, then return to zero and
repeat under the other profile. `loose` pauses integral accumulation and
can settle with an angle error.

The standalone runner applies the same `0.15 rad` pulse under both profiles.
Each profile runs for six simulated seconds, with the pulse between 1 and
3.5 seconds of its interval. The plot shades the two intervals by profile.

```bash
cmake --build build --target pid_demo --parallel
./build/examples/pid_demo/pid_demo
python examples/pid_demo/plot.py pid_demo.csv
```

The runner accepts `pid_demo [pipeline.piper [output.csv]]`.

## Regenerate the pipeline

With Python bindings enabled in the build, regenerate the checked-in graph
from its source script.

```bash
cmake --build build --target piper_py --parallel
PYTHONPATH=build/py_bindings python examples/pid_demo/build_pipeline.py
```
