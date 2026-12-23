# Piper V2 type system

## Type tags

Pin types are identified by a string tag stored in
`AttributeSpec::data_type` (in the registry) and `Attribute::data_type`
(in graph instances, as a snapshot at save time). The default
type-check policy is exact string equality on the tag -- implemented in
`piper::TypeCheck::compatible`. Subclass `TypeCheck` to relax this; the
policy is plugged into `piper::validate_connection` at the call site. The
engine converts nothing: it refuses a link between different C++
types.

## Stock type palette

The canonical tag for a C++ type is `piper::data_type_string<T>()`
(`core/include/piper/builtin_types.h`). The same string is used in
`AttributeSpec::data_type`, in the saved JSON, and inside the `<...>`
of a Step type name, so a node type and its step factory cannot
disagree on spelling. `bool` and `string` have no such C++ tag: they are for
members.

| Tag           | Use                                  |
|---            |---                                   |
| `float`       | 32-bit real                          |
| `double`      | 64-bit real                          |
| `int8_t` … `int64_t`   | signed integers, 8/16/32/64 bit |
| `uint8_t` … `uint64_t` | unsigned integers, 8/16/32/64 bit |
| `bool`        | true/false member                    |
| `string`      | text member                          |
| `vec2<float>` | 2-component float vector             |
| `vec3<float>` | 3-component float vector (positions, torques, joint targets) |

`data/theme.json` ships colors for every tag above, grouped by family
-- blues for the reals, ambers for signed integers, greens for
unsigned -- with the ramp inside each family tracking width. It also
names a few tags that no built-in node uses, such as `vec4`, `mat4x4` and
`quat`.

Anything else is a custom tag: the engine gets it verbatim and the
editor picks a deterministic pastel by hashing the tag name. Naming
it in `data/theme.json` gives it a stable, chosen color instead --
a data edit, not a code change.

## Pin roles

Five roles, declared in `AttributeSpec::Role`:

- `Input`  -- receives a value from another node's `Output`.
- `Output` -- produces a value consumable by another node's `Input`.
- `Member` -- per-instance scalar/string the user edits in the
  inspector (PID gains, default sample rate, etc.). Members are not
  link endpoints.
- `ExternalInput` -- a value written by the host process. The
  attribute's value is its external name, used with
  `Engine::input<T>(name)`.
- `ExternalOutput` -- a value read by the host process through
  `Engine::output<T>(name)`, the name again being the attribute's
  value.

`is_pin(role)` (Input/Output) and `is_external(role)` (the two
external roles) in `piper/attribute.h` classify them. Only pins are
link endpoints: connecting an `Input` to an `Input`, an `Output` to an
`Output`, or anything to a `Member` or external attribute returns
`Connect::KindMismatch` from `validate_connection`.

## Stages

Stages let a single node participate in multiple execution phases. The
`Bus` pattern is the canonical example: one node for a device, with an
input pin live only in stage `"control"` (the command it receives) and an
output pin live only in stage `"feedback"` (the value it measures).

Two ways to attach a stage:

- **Node-level** -- `Node::stage` applies to every pin by default.
- **Per-pin override** -- `Attribute::stages` lists the stages this
  pin is live in. Empty list = inherit `Node::stage`.

V2 is permissive: `Node::stage` and `Attribute::stages` may reference
a stage name not present in `graph.stages`. Such references surface as
`UnknownStageReference` diagnostics on load; the data is preserved.

## Profiles and modes

A node's mode is an arbitrary string; a profile (`Profile::per_node`,
keyed by `NodeId`) gives each node its mode. Only `"disable"` is reserved: the
engine skips the node. `"enable"` is the mode of a node whose type declares
none. The step decides what each other mode means. In the editor,
`Theme::mode_colors` (the `modes` block of `data/theme.json`) gives modes their
colors.

## Stock node types

Registered by `piper::register_builtin_nodes` (in
`core/src/builtin_nodes.cc`). Most families are instantiated for every
scalar in `piper::BuiltinScalars` -- `float`, `double`, and the signed
and unsigned 8/16/32/64-bit integers -- so the type name is
`family<tag>`, e.g. `add<uint32_t>` or `clamp<double>`.

| Family            | Library | Category   | Instantiated for | Description |
|---                |---      |---         |---               | ---         |
| `constant`        | math    | constant   | all scalars + vectors | Member-valued source |
| `add` / `subtract`| math    | arithmetic | all scalars + vectors | Sum / difference; integers wrap around |
| `multiply`        | math    | arithmetic | all scalars      | Product; integers wrap around |
| `abs`             | math    | arithmetic | signed scalars   | Absolute value |
| `sin_wave`        | math    | generator  | `float`, `double`| Sine wave (frequency/amplitude/phase) |
| `square_wave`     | math    | generator  | `float`, `double`| Square wave (frequency/amplitude/phase/duty) |
| `triangle_wave`   | math    | generator  | `float`, `double`| Triangle wave, in phase with `sin_wave` |
| `cyclic_error`    | math    | generator  | `float`, `double`| Shaft position through a reduction plus 3 harmonics locked to the input angle (strain wave gear, eccentricity, cogging) |
| `quantize`        | math    | filter     | `float`, `double`| Round to the nearest multiple of `step` (encoder counts) |
| `random`          | math    | generator  | --               | Uniform random float (seed/min/max) |
| `low_pass`        | math    | filter     | `float`, `double`| First-order low-pass (cutoff member) |
| `alpha_beta`      | math    | filter     | `float`, `double`| Alpha-beta tracker: corrects on the stages of `in`, extrapolates on the stages of `out` |
| `cast`            | math    | convert    | every ordered scalar pair | `cast<From,To>`: float to integer truncates and saturates, NaN gives 0; integer to integer keeps the low bits |
| `mux3`            | control | control    | all scalars      | 3-input mux, `int32_t` selector |
| `clamp`           | control | control    | all scalars      | Saturate to [min, max] |
| `pid`             | control | control    | `float`, `double`| Discrete PID with output limits |
| `external_input`  | io      | external   | all scalars      | Exposes a host-written `value` (ExternalInput) as the `out` pin |
| `external_output` | io      | external   | all scalars      | Exposes the `in` pin to the host as `value` (ExternalOutput) |
| `probe`           | example | probe      | all scalars      | Inspection sink (no step) |
| `jacobian_2x2`, `motor` | example | example | --            | Illustrations for the [walkthrough](motor_control_walkthrough.md) (no step) |

`abs` is skipped for unsigned types (it would be the identity), and
the time-stepped families are float-domain only. `cast` is named by
both ends because the destination alone stops identifying the
conversion once there is more than one source type.

A member's text must be one value that fits its type, with a dot as the
decimal separator whatever the system's language: `0,5`, `1.5oops`, `300` in
a `uint8_t`, `-1` in an unsigned type and `True` in a `bool` fail the build.
So do `min` above `max` on `clamp` and `random`, `out_min` above `out_max` on
`pid`, and a negative `cutoff`.

At `out_min` or `out_max`, `pid` holds its output on the limit and its integral
only moves away from it; while `dt` is zero or negative, `pid` and `low_pass`
keep their output and their state.

Engines (motor control, signal processing, etc.) ship their own
additional types either in code or via `v2::deserialize_registry`
against an engine-supplied catalog file.

## Adding a scalar type

Add the tag declaration and the list entry in
`core/include/piper/builtin_types.h`:

```cpp
PIPER_DECLARE_DATA_TYPE_TAG(long double, "long_double");

using BuiltinScalars = TypeList<float, double, long double, /* ... */>;
```

`register_builtin_nodes` and `register_builtin_steps` are folds over
that list, so both registries pick the type up together. A type that is
not an integer also needs its default text in `default_value_string()`
(`core/src/builtin_nodes.cc`); the build stops there until it has one. The
`RegistryParity` suite (`tests/engine/registry_parity-t.cc`) fails if
a family is ever added to one side and not the other.

A step of your own may use a T that is not in the list: declare a tag for it,
and `type_suffix<T>()` builds the step's name from the same tag.

## Adding a node type

[Write a custom step](custom_step.md) adds a type and its step from your own
program. To add a built-in one, append to `register_builtin_nodes`, and its
step to `register_builtin_steps` (`engine/src/builtin_steps.cc`):

```cpp
NodeType nt;
nt.type     = "servo_trim";
nt.category = "control";
nt.help     = "Per-axis trim offset applied to a servo command";
nt.attributes = {
    { "command", "float", AttributeSpec::Role::Input,  ""    },
    { "out",     "float", AttributeSpec::Role::Output, ""    },
    { "trim",    "float", AttributeSpec::Role::Member, "0.0" },
};
reg.add("control", nt);   // first arg is the library tag
```

The library is a free-form tag, not a `NodeType` field:
`NodeRegistry::library_of()` returns it, and the engine ignores it.

For external catalogs, write the same `NodeType` shape in JSON and
load via `v2::deserialize_registry` -- see the
[registry catalog format](v2_format.md#registry-catalog-format).

`category` is a `/`-delimited path that lays out the "Add node"
context menu. A single segment (`"control"`) is one submenu; nesting
segments (`"hal/motor"`) builds the submenu tree, letting a project
group its own node pack however it likes:

```cpp
nt.category = "my_project/hal/motor";   // Add node > my_project > hal > motor
```

An empty `category` puts the type at the menu root.

## Drift detection

When a graph saved against an older registry is loaded against a newer
one (or vice versa), `v2::deserialize` walks every saved attribute
against the current spec and emits diagnostics:

- `AttributeMissing` -- saved attribute is no longer in the spec.
- `AttributeAdded`   -- spec has an attribute the saved graph doesn't.
- `AttributeDrift`   -- same name, different `data_type` or `role`.

The graph still loads with verbatim saved data; the editor surfaces
the diagnostics in a problems panel for the user to address.
