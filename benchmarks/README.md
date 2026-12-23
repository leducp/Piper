# Engine benchmark

`piper_engine_bench` measures what the engine costs per tick, per step and
per input read.

## Build and run

```
./setup_build.sh build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_BENCHMARKS=ON
cmake --build build --target piper_engine_bench
taskset -c 2 ./build/benchmarks/piper_engine_bench [batches]
```

`batches` (default 11) is the number of ~10 ms batches each row is timed
over.

## Cases

- N empty steps on one stage, `tick()` against virtual `compute()` calls on
  the same `Step` objects: per-step dispatch.
- The same `tick()` over 64 steps, 8 of them disabled by the profile.
- `tick()` with the default clock and with a constant clock: the clock read
  per tick.
- A step summing K inputs (K = 1, 4, 16) through `input<double>(name)` with
  short names, with 40-character names, through `InputRef` handles, and
  through pointers resolved once: the cost per input read.
- `input()` by name, wired and unwired, and a reference read, called directly
  on a built step.

Columns: `med`/`min` are ns per tick over batches; `p99`/`max` time each of
100 000 ticks on its own and include one `steady_clock` read (~20 ns);
`ns/step` is `med` divided by the number of steps; `allocs` is heap
allocations per tick, counted by replacing the global `operator new`.

## Results

AMD Ryzen AI 9 HX PRO 370, pinned with `taskset -c 2` (a Zen 5 core, up to
5.16 GHz; the Zen 5c cores, CPU 4 to 11, are about 1.5x slower),
`powersave` governor, Linux 7.3.6 PREEMPT_RT, no core isolation. GCC 15.3.0,
`CMAKE_BUILD_TYPE=Release` (`-O3 -DNDEBUG`). Medians of three
to four pinned runs.

| | ns |
|---|---:|
| Dispatch, per empty step | 1.9 |
| The same steps, bare virtual calls | 1.5 |
| Clock read, per `tick()` or `play()` | 17 |
| Input read by name, short / 40-char | 6.2 / 8.0 |
| Input read through a handle | 0.59 |
| Input read through a pointer resolved once | 0.6 |

- **No allocation on the tick path**, whatever the length of the pin names.
- **The clock read is the largest fixed cost.** `play()` pays it once and
  `tick(stage)` once per call.
- **A read through a handle costs what a pointer costs**, about a tenth of a
  read by name. The built-in steps read through handles.

### Against hand-written loops

Up to commit `3da8089`, the benchmark also ran two pipelines written by hand.
On the same machine:

| ns | Function calls | `switch` on a runtime list | Virtual calls | Piper |
|---|---:|---:|---:|---:|
| Chain of 64 steps, per tick | 51.5 | 119 | 116 | 241 |
| Chain, per step (fitted) | 0.80 | 1.9 | 1.8 | 3.3 |
| PID loop, per `play()` | 11.5 | 11.8 | 12.0 | 50 |
