# How the engine works

`piper::engine::Engine` turns a `Graph` into steps wired directly to each
other's memory, then runs them when the host calls `tick()` or `play()`.
The graph is resolved once, in `build()`: names, types, stages and run
order. A tick compares 64-bit stage hashes, skips disabled steps and
walks precomputed lists to call `compute()`; the only string work left is
a step looking up a pin or a member by name.

## Build: from graph to wired steps

`Engine::build(graph, step_registry)` resolves the graph in eight passes.
It keeps going after an error, so one build reports every problem it can
find. If any error was found, `BuildResult::ok` is false, and `tick()` and
`play()` return `EngineError::NotBuilt` until the next successful build. The clock
is read once at the start, so `Step::now()` is valid in `declare_io()`
and `on_mode_change()`.

```mermaid
flowchart LR
    A[Snapshot stages] --> B[Create steps]
    B --> C[Resolve labels]
    C --> D[Wire links]
    D --> E[Index external I/O]
    E --> F[Active stages]
    F --> G[Order each stage]
    G --> H[Apply default profile]
```

1. **Snapshot stages.** The stage names are copied in graph order, each
   with its FNV-1a hash, so a stage is later identified by one 64-bit
   compare.
2. **Create steps.** For each node, the factory registered under the
   node's type creates its `Step` (`UnknownStepFactory` if there is
   none, or if it throws). The node's member values and per-mode overrides are copied
   into the step's I/O block, then `declare_io()` publishes the step's
   pins (`StepDeclareIoFailed` if it fails). `on_mode_change()` runs
   once per mode of the node, then once more with the default member
   values and an empty mode name, to validate every value
   (`ModeChangeFailed`).
3. **Resolve labels.** A `label_in` and the `label_out`s with the same
   name are a named jump in the drawing, not a step. Each cluster is
   replaced by direct links from the producer feeding the `label_in` to
   every consumer of its `label_out`s. Labels do not exist at run time.
   A cluster with several `label_in`s, with no `label_in`, with no link or
   several into it, with no `label_out`, or chained to another label is a
   build error, and so is a label that has a link but no name.
4. **Wire links.** Each link connects a consumer's declared input to a
   producer's published output: the consumer stores a reference to the
   producer's storage (see [below](#data-flow-without-copies)). An
   unknown pin or a second link into one input is `UnresolvedInput`, and an
   output whose C++ type differs from the type the input declared is
   `TypeMismatchAtLink`.
5. **Index external I/O.** Every named external attribute is indexed by
   its external name, pointing at the field the step declared for it.
   A declaration that does not match the node's attributes, or an
   external name used twice in the same direction, is
   `ExternalIoConflict`: inputs and outputs are separate namespaces, so
   an input and an output may share a name.
6. **Active stages.** A step runs on its node's stage and on every stage
   listed on one of its pins. A pin naming a stage the graph does not
   have is `UnknownStageOnPin`. A step with no stage is reported as
   `NodeNeverScheduled` and never runs. A scheduled step with a required
   input that no link feeds is `UnresolvedInput`.
7. **Order each stage.** For each stage, the steps active on it are
   sorted topologically (Kahn's algorithm) over the links whose two pins
   are both active on that stage. Ready steps are queued first in,
   first out, with the starting steps and each step's successors queued
   in node id order, so the order is the same on every run and
   platform. A cycle inside one stage
   is `CycleDetected`; a loop that crosses stages is legal (see
   [Engine execution model](architecture.md#engine-execution-model)).
8. **Apply the default profile.** Profiles are copied from the graph and
   the default one is applied, only if the previous passes succeeded:
   each step gets its mode's member values through `on_mode_change()`,
   except steps whose mode is `disable`, which get no call. A missing default profile, or a node
   without a mode in some profile, is `InvalidProfile`.

## Data flow without copies

A step owns the storage of its outputs. `declare_output` registers the
address of a field; the engine never allocates a buffer for it:

```cpp
class Gain final : public piper::engine::Step
{
public:
    std::error_code declare_io() override
    {
        return piper::first_error({ declare_input("in", in_),
                                    declare_output("out", out_) });   // the engine keeps &out_
    }

    std::error_code compute(piper::engine::HashedString) override
    {
        out_ = *input(in_) * 2.0f;                                    // reads the producer's field
        return {};
    }

private:
    piper::engine::InputRef<float> in_;
    float out_{};
};
```

Wiring a link stores the address of the producer's field in the
consumer's I/O block. `input(in_)` returns a reference to that field, as a
`result<std::reference_wrapper<T const>>`: no value is copied, queued or
double-buffered, whatever the size of `T`. Fan-out is free, since every
consumer reads the same field.

`declare_input(name, ref)` sets `ref`, an `InputRef<T>`, to the input's index
in declaration order. `input(ref)` reads the slot at that index in the I/O
block of the engine that is ticking; `input<T>("in")` reads the same field
after a lookup by name. Either way an unwired input is
`EngineError::UnwiredInput`. `compute()` can dereference a required input
unchecked, since the build fails when it is unwired, but it must check an
optional one:

```cpp
double gain = gain_member_;
if (auto const wired = input(gain_in_))
{
    gain = *wired;
}
```

Python steps only read by name (`read_input_float("in")`, ...)
and cannot declare an optional input.

Because a read always sees the producer's latest write, what a consumer
gets depends only on when the producer last ran:

| Producer | The consumer reads |
|---|---|
| Earlier in the same stage, or in an earlier stage of this tick | this tick's value |
| In a stage that runs later in the tick | the previous tick's value |
| On a stage the host did not tick | the value from its last run (a sample-and-hold) |
| Disabled by the active profile | its last value |

"Last value" is the field's latest write, or its initial value if the
producer never ran since the step was created.

The third row is what lets stages run at different rates without any
buffering: a step on a stage ticked at 1 kHz reads the latest value of a
producer on a stage ticked at 50 Hz. With
[`pin_active`](#time-and-multi-rate-steps), a step can
tell which of its inputs the current tick is about. A tick of an event
stage means new data only because the host ticks that stage when data
arrives; to detect fresh data from the data itself, the producer must
publish a timestamp or a sequence number.

Every pointer and reference the build hands out is valid until the next
`build()`, which recreates the steps.
A step may live longer, when the host keeps it with `shared_step_for()` or
shares it between engines: once the engine it is bound to is rebuilt or
destroyed, its accessors return `EngineError::NotBuilt`.

The engine takes no locks. One thread ticks an engine; the host writes
external inputs between ticks, or synchronizes with the ticking thread
itself.

## Tick: the hot path

`tick(stage)` finds the stage by its hash among the graph's stages, reads
the clock once (`Step::now()` returns that time to every step of the
tick), then walks that stage's precomputed order. For each step
it skips the ones disabled by the active profile, points the step at its
I/O block, and calls `compute(stage)`. `play()` does the same for every
stage in graph order, with a single clock read for the whole pass.

When a step returns an error, the tick stops there and returns it;
`failed_node()` says which node it was. The steps after it do not run, and
the next tick starts again from the first step. An exception from a step
propagates the same way, and `failed_node()` names that step too.

The engine's loop does not allocate, and neither do lookups by name:
`input()`, `output()` and `member()` search a hash map with
the name as given. Each call still hashes the name, and `input()` and
`output()` check the type. An `InputRef` skips both: it indexes a vector
and checks for null, and its type was checked when the link was wired.
The built-in steps read their inputs through handles.

## External I/O

A step exposes a value to the host with an attribute whose role is
`ExternalInput` or `ExternalOutput`. The attribute's value is the external name,
chosen in the pipeline, and the step backs it with a field of its own, as it
does for an output pin:

| Role             | Step declaration (in `declare_io`)       | Host access                                         |
|---               |---                                       |---                                                  |
| `ExternalInput`  | `declare_external_input(name, field)`    | `result<T*> Engine::input<T>(external_name)`        |
| `ExternalOutput` | `declare_external_output(name, field)`   | `result<T const*> Engine::output<T>(external_name)` |

The host's pointer is the step's field: resolve it once after `build()`, then
read or write through it between ticks. An unknown name is
`EngineError::UnknownExternal`, another `T` is `EngineError::WrongType`.
`Engine::output<T>(node_id, pin)` gives the same access to any output pin.

An external input or output without a name builds and runs; the host just cannot
reach it. External attributes are never linked and have no stage. The built-in
`external_input<T>` and `external_output<T>` nodes use this same contract, and a
step of your own can too.

## Profiles and modes

`Engine::set_profile("name")` switches the whole pipeline. Each step whose mode
changes gets that mode's member values (the default, or the mode's override),
then `on_mode_change()`, where it reads them with `member()`. An unknown name is
`EngineError::UnknownProfile` and changes nothing. When `on_mode_change()` fails,
the host gets its error (or its exception), and the engine stops until the next
`build()`: `tick()`, `play()` and `set_profile()` return `EngineError::NotBuilt`. Ticking never changes a mode or a member value.

The engine acts on one mode only, `"disable"`: it skips the step, without calling
`on_mode_change()`. The step decides what every other mode means, by reading
`current_mode()`. `current_profile()` tells the steps of a pipeline which
profile is active. Both return a `HashedString`, like the stage `compute()`
receives: comparing it with a literal compares two 64-bit hashes.

```cpp
std::error_code compute(HashedString) override
{
    if (current_mode() == "loose")
    {
        ...
    }
    return {};
}
```

## Time and multi-rate steps

`Step::now()` gives the engine's time as `std::chrono::nanoseconds`. The clock is
`monotonic_now()` unless the host installs another with
`Engine::set_clock()`: `since_unix_epoch()` when producers stamp their
data with a synchronized wall clock, or a simulated clock for replay and
tests. Timestamps a producer attaches to its data must come from the
same clock.

Keep absolute times in integer nanoseconds and convert only differences
to seconds (`seconds_f`, a `double` duration): a `double` second count
since a distant epoch cannot represent nanoseconds (about 0.2 us of
resolution since 1970).

A step active on several stages can ask which of its pins a tick is
about with `Step::pin_active(pin, stage)`. Staging an input pin on an
event stage (ticked when new data arrives) and the output on a periodic
stage lets one step reset on each sample and resample in between, with
no stage name written in the step: the built-in `alpha_beta` does so in
`examples/multi_rate_demo/`.

## Errors

An engine or graph call that can fail returns a `piper::result<T>` (a
`std::expected<T, std::error_code>`) when it has a value to give, a
`std::error_code` when it has none. It reports and nothing else; whether
the error matters is up to the caller. `GraphError` and `EngineError` codes
compare equal to the matching `std::errc` and keep a message of their own.

## Hardware steps in several engines

A step belongs to one engine. The one exception is an I/O step backed by
hardware, such as a motor on a bus, that runs in a stage of several
engines in turn: `engineA.tick("X")`, then `engineB.tick("Y")`, never at
the same time. For that case the factory returns the same `Step` instance
to each engine. Each engine keeps its own I/O block for the step and
rebinds the step to it before every `declare_io()`, `on_mode_change()` and
`compute()`, so the step reads the wiring of the engine that is ticking.

Such a step must declare its inputs in the same order on every
`declare_io()`, so the `InputRef`s it keeps index the same pins in each
engine's I/O block. It must back its outputs with its own fields
(`declare_output(name, field)`): the step-owned overload re-creates its
storage on every `declare_io()`, which would move it under the links of
the engine built earlier. It keeps the member values of the last engine
that changed its mode.

## Build diagnostics

| Kind | Cause |
|---|---|
| `UnknownStepFactory` | no factory for the node's type, or the factory returned null or threw |
| `StepDeclareIoFailed` | `declare_io()` returned an error or threw, e.g. the same input declared twice |
| `ModeChangeFailed` | `on_mode_change()` returned an error or threw for one of the node's modes; `attr_name` is the member, when `Step::invalid_member()` refused one |
| `UnresolvedInput` | a link names a pin the step did not declare, an input has several links, or a required input is unwired |
| `TypeMismatchAtLink` | producer and consumer declared different C++ types |
| `ExternalIoConflict` | external attribute not declared by the step, declared with another type or also as a linkable pin; external declared by the step but absent from the node; or an external name used twice in the same direction |
| `UnknownStageOnPin` | a pin lists a stage the graph does not have |
| `NodeNeverScheduled` | the node runs on no stage (reported, not an error) |
| `CycleDetected` | a cycle among the links active on one stage |
| `InvalidProfile` | the default profile is missing, or a node has no mode in a profile |

Label cluster errors are reported as `UnresolvedInput`.
