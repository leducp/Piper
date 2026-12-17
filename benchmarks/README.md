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
5.16 GHz), `powersave` governor, Linux 7.3.6 PREEMPT_RT, no core isolation.
GCC 15.3.0, `CMAKE_BUILD_TYPE=Release` (`-O3 -DNDEBUG`). Three runs; values
are run 1, ranges are across the three runs. These tables were measured
before lookups by name stopped allocating and before the built-in steps read
their inputs through handles; the rows that change are compared in
[Lookups without allocation](#lookups-without-allocation) and
[Input handles](#input-handles). The Zen 5c cores (CPU 4 to 11)
are about 1.5x slower on every row.

### Chain (ns, fitted over N = 1 to 64)

| Level | Fixed per tick | Per step | N = 16 | N = 64 |
|---|---:|---:|---:|---:|
| A inlined (ceiling) | ~0 | 0.20 | 1.4 | 12.7–12.8 |
| B noinline calls | ~0 | 0.80–0.81 | 12.9 | 51.5–51.9 |
| C switch on config | ~0 | 1.91–1.93 | 20.6–20.7 | 119–120 |
| D virtual calls | ~0 | 1.83–1.85 | 26.2–26.5 | 116–117 |
| E Piper `play()` | 34–35 | 17.6–17.8 | 315–321 | 1158–1171 |
| E Piper `tick()` | 33–34 | 17.7–18.4 | 317–329 | 1168–1212 |

The fitted fixed part of A to D is within 4.5 ns of zero. Run-time
configuration (D − B) costs ~1.0 ns per step; Piper over D costs ~15.8 ns
per step plus ~35 ns per tick.

### PID loop (ns per tick)

| Level | Steps run | med | p99 | allocs |
|---|---:|---:|---:|---:|
| A inlined (ceiling) | 2 | 10.1 | 31 | 0 |
| B noinline calls | 2 | 11.5–11.6 | 30 | 0 |
| C switch on config | 4 | 11.8 | 31 | 0 |
| D virtual calls | 4 | 12.0–12.1 | 31 | 0 |
| E Piper `play()` | 8 | 112.4–113.3 | 140–200 | 0 |
| E Piper 3 × `tick()` | 8 | 152.3–153.2 | 180 | 0 |

### Breakdown (ns)

| Cost | Measured |
|---|---:|
| Clock read per `tick()` / `play()` | 16.7–16.8 |
| `tick()` of 1 empty step, constant clock | 5.2–5.3 |
| Per step: Piper dispatch / bare virtual call | 1.85–1.89 / 1.52–1.53 |
| `input<double>("in0")`, called alone | 6.8–7.2 |
| `input<double>(40-char name)`, called alone | 8.8 (1 allocation) |
| `has_input("dt_in")`, not wired | 3.3–3.5 |
| Read through a reference | 0.2 |
| Per read in `compute()`: short name / 40-char name / pointer | 12.3–13.4 / 16.3–17.5 / 0.55–0.57 |

Row medians varied by under 4% between runs, fitted per-read costs by up to
9%. Most rows, level A included, have `max` values of several to tens of
µs: the core was not isolated, so these come from the system, not from the
code under test.

### Lookups without allocation

Before and after `input()`, `output()` and `member()` started searching with
the `string_view` instead of a temporary `std::string`. Medians of four runs
of each build, interleaved, ranges in parentheses, same machine and pinning.

| Measure | Before | After |
|---|---:|---:|
| Read in `compute()`, short name (ns) | 12.2 (12.1–12.6) | 6.1 (6.0–6.4) |
| Read in `compute()`, 40-char name (ns) | 16.9 (16.7–17.6) | 8.0 (8.0–8.3) |
| Allocations per tick, 16 inputs with 40-char names | 16 | 0 |
| Chain, Piper `play()` per step (ns, fitted) | 17.9 (17.5–19.1) | 15.5 (15.2–16.6) |
| Chain N = 64, Piper `play()` (ns per tick) | 1181 (1156–1258) | 1023 (1006–1103) |
| PID loop, Piper `play()` (ns per tick) | 114 (113–123) | 108 (103–118) |

Unchanged as expected: virtual calls, the clock read and reads through a
pointer.

### Input handles

Before and after the built-in steps kept the `InputRef` returned by
`declare_input()` and read through it instead of by name. Medians of four
runs of each build, interleaved, ranges in parentheses, same machine and
pinning.

| Measure | Before | After |
|---|---:|---:|
| Read in `compute()`, short name (ns) | 6.4 (6.1–6.5) | 6.2 (6.1–6.2) |
| Read in `compute()`, handle (ns) | – | 0.59 (0.52–0.62) |
| Read in `compute()`, pointer resolved once (ns) | 0.58 (0.53–0.63) | 0.62 (0.59–0.64) |
| Chain, Piper `play()` per step (ns, fitted) | 15.9 (15.6–16.2) | 3.3 (3.3–3.3) |
| Chain N = 64, Piper `play()` (ns per tick) | 1049 (1034–1069) | 241 (239–243) |
| PID loop, Piper `play()` (ns per tick) | 109 (107–115) | 50 (50–52) |
| PID loop, Piper 3 × `tick()` (ns per tick) | 155 (154–156) | 96 (95–98) |
| Allocations per tick, every Piper row | 0 | 0 |

Unchanged as expected: reads by name, virtual calls, dispatch and the
clock read.

## What the numbers say

- **No allocation on the tick path**: 0 per tick in every Piper row,
  including pin names longer than the standard library's small-string
  buffer.
- **Fixed cost per tick: ~17 ns of clock read** (`std::function` around
  `clock_gettime`). `tick(stage)` pays it once per call, so ticking the PID
  stages one by one costs ~45 ns more than one `play()`.
- **Dispatch is cheap**: ~0.35 ns per step above a bare virtual call for the
  disabled check, block lookup and rebind.
- **A read through a handle costs what a pointer costs**: ~0.6 ns inside
  `compute()`, against ~6 ns by name (12–13 ns while each lookup built a
  `std::string`). With handles in the built-in steps, Piper adds ~1.4 ns
  per step over D in the chain, from ~14 ns.
- **PID loop**: of the ~38 ns over D, one clock read (~17 ns), 8
  dispatches (~15 ns) and 8 input reads through handles (~5 ns) add up to
  ~37 ns. The clock read is now the largest part.
