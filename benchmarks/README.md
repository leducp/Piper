# Engine benchmark

`piper_engine_bench` runs the same pipelines written by hand and run by the
Piper engine, and reports what the engine adds per tick, per step and per
input read.

## Build and run

```
./setup_build.sh build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_BENCHMARKS=ON
cmake --build build --target piper_engine_bench
taskset -c 2 ./build/benchmarks/piper_engine_bench [batches]
```

`batches` (default 11) is the number of ~10 ms batches each row is timed
over. A run takes about 7 s. Before timing anything, the program checks that
every hand-written level gives the same outputs as Piper (within 1e-12) and
exits with an error if not.

## Levels

Each pipeline is written at five levels, each adding one cost:

| Level | What it is |
|---|---|
| A | Inlined plain calls. The compiler fuses the steps, and successive ticks overlap in the CPU. An upper bound, not a baseline. |
| B | One non-inlined function per step. Gains read at run time, outputs escaped through a compiler barrier. |
| C | B, plus a `switch` on a runtime list of steps that picks the next function; inputs read through pointers. |
| D | `std::vector<std::unique_ptr<Base>>` with virtual `compute()`, inputs wired by pointers once. The minimum for a pipeline configured at run time. |
| E | Piper: `play()`, or one `tick(stage)` per stage. |

B to D is the cost of configuring the pipeline at run time; D to E is the
engine's own cost.

## Cases

1. **Chain**: N = 1, 4, 16, 64 steps alternating `multiply<double>` and
   `add<double>` by a constant, one stage. Piper also runs 4 fixed steps
   (external input, two constants, external output). A line fitted over N
   splits ns/tick into a fixed part and a per-step part.
2. **PID loop**: setpoint → `pid<double>` → `low_pass<double>` plant, the
   plant output fed back to the PID across a stage boundary, on stages
   `control`, `plant`, `probe`. The same math as `examples/pid_demo`, in
   `double`.
3. **Breakdown**:
   - N empty steps on one stage, `tick()` against virtual `compute()` calls
     on the same `Step` objects: per-step dispatch.
   - The same `tick()` over 64 steps, 8 of them disabled by the profile.
   - `tick()` with the default clock and with a constant clock: the clock
     read per tick.
   - A step summing K inputs (K = 1, 4, 16) through `input<double>(name)`
     with short names, with 40-character names, through `InputRef`
     handles, and through pointers resolved once: the cost per input read.
   - `input()`, `has_input()` and a reference read called directly on a
     built step.

Columns: `med`/`min` are ns per tick over batches; `p99`/`max` time each of
100 000 ticks on its own and include one `steady_clock` read (~20 ns);
`ns/step` is `med` divided by the steps that level runs; `allocs` is heap
allocations per tick, counted by replacing the global `operator new`.

## Results

AMD Ryzen AI 9 HX PRO 370, pinned with `taskset -c 2` (a Zen 5 core, up to
5.16 GHz; the Zen 5c cores, CPU 4 to 11, are about 1.5x slower),
`powersave` governor, Linux 7.3.6 PREEMPT_RT, no core isolation. GCC 15.3.0,
`CMAKE_BUILD_TYPE=Release` (`-O3 -DNDEBUG`). Medians of three
to four pinned runs.

| ns | A | B | C | D | Piper |
|---|---:|---:|---:|---:|---:|
| Chain, per step (fitted) | 0.20 | 0.80 | 1.9 | 1.8 | 3.3 |
| Chain, N = 64, per tick | 12.7 | 51.5 | 119 | 116 | 241 |
| PID loop, per `play()` | 10.1 | 11.5 | 11.8 | 12.0 | 50 |
| PID loop, one `tick()` per stage | – | – | – | – | 96 |
| Dispatch, per empty step | – | – | – | 1.5 | 1.9 |
| Clock read, per `tick()` or `play()` | – | – | – | – | 17 |
| Input read by name, short / 40-char, per read | – | – | – | – | 6.2 / 8.0 |
| Input read through a handle, per read | – | – | – | – | 0.59 |
| Input read through a pointer resolved once, per read | – | – | – | – | 0.6 |
| Heap allocations per tick | 0 | 0 | 0 | 0 | 0 |

- **No allocation on the tick path**, whatever the length of the pin names.
- **The clock read is the largest fixed cost.** `play()` pays it once and
  `tick(stage)` once per call, which is why ticking the three PID stages
  one by one costs more than one `play()`.
- **A read through a handle costs what a pointer costs**, about a tenth of a
  read by name. The built-in steps read through handles, so Piper stays
  within ~1.4 ns per step of plain virtual calls in the chain.
- **PID loop**: of the ~38 ns over D, one clock read (~17 ns), 8 dispatches
  (~15 ns) and 8 input reads (~5 ns) add up to ~37 ns.
