# multi_rate_demo

A 50 Hz sensor with timing jitter, resampled to a 1 kHz output. The host
ticks each stage when it decides to:

- `sample` runs each time a measurement arrives (about every 20 ms, jittered).
- `control` runs every 1 ms.

The built-in `alpha_beta<double>` step is in both stages: its home
stage is `control`, and its `in` / `stamp` pins are staged on `sample`.
It reacts per pin, with no stage names hard-coded
(`Step::pin_active(pin, stage)`):

- on a stage where `in` is active (`sample`): predict the state to the
  measurement time, then correct it with the new value. This is the
  reset that happens on each input.
- on a stage where `out` is active (`control`): output the prediction
  at the current time (`Step::now()`).

With `alpha = beta = 1` the tracker is a first-order hold that
extrapolates from the last two samples. Lower gains smooth noise at the
cost of lag.

## Timestamps

The measurement time comes from one of two sources:

- **Producer timestamp**: the sensor stamps each value at acquisition,
  outside the engine. The host writes it to the `sensor_stamp` external
  input, which is wired to the `stamp` pin.
- **Reception time**: `stamp` is left unwired, so the step uses
  `Step::now()`, the time at which the `sample` tick started.

`Step::now()` is the engine's clock, read once per tick: `monotonic_now()`
by default, or whatever `Engine::set_clock()` installs (`since_unix_epoch()`
when producers stamp with a synchronized wall clock). Producer stamps are
integer nanoseconds on the same clock. The demo installs a simulated clock
so runs are reproducible.

## Pipeline

```
[sample]                            [control]
sensor_value ─► foh_stamp.in          foh_stamp      ─► probe_foh_stamp
sensor_stamp ─► foh_stamp.stamp
sensor_value ─► foh_reception.in      foh_reception  ─► probe_foh_reception
sensor_value ─► tracker.in            tracker        ─► probe_tracker
sensor_stamp ─► tracker.stamp
sensor_value ────────────────────────────────────────► probe_zoh
```

| Node            | alpha | beta | Measurement time |
|---              |---    |---   |---               |
| `foh_stamp`     | 1.0   | 1.0  | producer         |
| `foh_reception` | 1.0   | 1.0  | reception        |
| `tracker`       | 0.7   | 0.3  | producer         |

`probe_zoh` reads the last sample directly (zero-order hold).

The simulated sensor samples a 0.5 Hz sine every 20 ms ± 3 ms, adds
Gaussian noise (σ = 0.01), and delivers each value 1–15 ms after
acquisition. The host loop at 1 kHz is:

```cpp
while (pending.received <= sim_time)
{
    *sensor_value = pending.value;
    *sensor_stamp = pending.stamp.count();
    engine.tick(sample_stage);
    pending = sensor.next();
}
engine.tick(control_stage);
```

Both stages are ticked from the same thread, so a step never sees a
`sample` tick while a `control` tick is running.

## Run

```
cmake --build build -j
./build/examples/multi_rate_demo/multi_rate_demo                  # writes ./multi_rate_demo.csv
python examples/multi_rate_demo/plot.py multi_rate_demo.csv       # writes ./multi_rate_demo.png
```

The runner prints the RMS error of each output against the true signal:

```
probe_zoh            0.0448
probe_foh_stamp      0.0220
probe_foh_reception  0.0338
probe_tracker        0.0135
```

The exact values depend on the standard library's random distributions.

## What to look for

- `probe_zoh`: a staircase that lags by half a period on average, plus the delivery latency.
- `probe_foh_stamp`: follows the slope and makes up for the latency,
  because it extrapolates from the acquisition time. Noise in the last
  two samples goes straight into the slope.
- `probe_foh_reception`: the same hold, timed by arrival. Latency
  jitter distorts the slope and adds spikes.
- `probe_tracker`: smoother than either hold. With these gains it lags
  little at 0.5 Hz; on a faster signal the lag would dominate.

## In the studio

`multi_rate_studio.piper` is a self-contained variant. The sensor is a
generator computed every control tick, and three `alpha_beta` nodes read it
only when `sample` runs:

| Node      | alpha | beta | Behaves as |
|---        |---    |---   |---         |
| `zoh`     | 1.0   | 0.0  | zero-order hold |
| `foh`     | 1.0   | 1.0  | first-order hold |
| `tracker` | 0.7   | 0.3  | smoothing tracker |

The profile picks the sensor (a `constant<int32_t>` named `source` drives
two `mux3`, one for the sensor and one for the true signal):

| Profile       | Sensor |
|---            |---     |
| `sine`        | 0.5 Hz `sin_wave` + uniform noise (±0.02) |
| `square`      | 0.5 Hz `square_wave` + the same noise |
| `strain_wave` | `cyclic_error`: harmonic drive at 2 rev/s input, 1:50, 2 mrad order-2 and 0.5 mrad order-1 error, read by a 16-bit encoder (`quantize`) |

Each output has an error probe (`probe_<name>_error`, output minus the true
signal), a scope channel with its own scale.

```
./build/app/piper-editor examples/multi_rate_demo/multi_rate_studio.piper
```

Click **Run**, then under **Stages** set `sample` to every `20` ticks with
a jitter of `3` (50 Hz at the default 1 ms base tick, each sample drawn
within ±3 ticks of the nominal grid). Leave `control` at every tick. Stage timing is a studio setting; it is not
saved in the pipeline.

No resampler wins everywhere. With that timing (RMS error over 4 s; it varies
with the jitter drawn):

| Profile       | zoh    | foh     | tracker |
|---            |---     |---      |---      |
| `sine`        | 0.030  | 0.019   | 0.012   |
| `square`      | 0.19   | 0.25    | 0.22    |
| `strain_wave` | 0.0031 | 0.00032 | 0.00070 |

The tracker smooths the noise on the sine; the first-order hold overshoots
every edge of the square; on the gear the first-order hold follows the ramp
and the 4 Hz error, where the tracker lags.

The generators advance by their `dt` member (1 ms) per control tick, so
keep the tick at 1 ms for the signals to run at their nominal frequency.

## Editing the pipeline

Every node is built in, so the editor opens both graphs as is.

To regenerate both `.piper` files from the script:

```
cmake --build build --target piper_py -j
PYTHONPATH=build/py_bindings python examples/multi_rate_demo/build_pipeline.py
```
