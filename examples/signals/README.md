# signals

A tour of the built-in generators, for the editor. There is no runner: open
the graph and click **Run**.

```
./build/app/piper-editor examples/signals/signals.piper
```

| Scope channel    | Source |
|---               |---     |
| `probe_sine`     | `sin_wave`, 0.5 Hz |
| `probe_square`   | `square_wave`, 0.5 Hz, 30 % duty |
| `probe_triangle` | `triangle_wave`, 0.5 Hz, in phase with the sine |
| `probe_error`    | strain wave gear transmission error seen through a 12-bit encoder |

## Strain wave gear

`cyclic_error` gives the position of a shaft through a reduction, with
errors locked to the input angle θ = 2π·speed·t:

```
out = θ / ratio + Σ amplitude_k · sin(order_k · θ + phase_k)
```

`drive` turns the wave generator at 2 rev/s through a 1:50 reduction, with
a 2 mrad error at order 2 (two lobes per turn) and a 0.5 mrad error at
order 1 (eccentricity). `encoder` quantizes it to 4096 counts per turn.
`ideal` is the same ramp without errors, and `error = encoder - ideal`
shows the transmission error with the quantization on top.

Other cyclic errors use the same node: motor cogging is the pole count as
order; set `wrap` to fold the output into one turn.

Regenerate `signals.piper` with:

```
cmake --build build --target piper_py -j
PYTHONPATH=build/py_bindings python examples/signals/build_pipeline.py
```
