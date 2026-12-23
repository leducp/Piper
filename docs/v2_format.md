# Piper V2 file format

Piper V2 emits two kinds of JSON files: **graph files** describing
designed pipelines (the user's `.piper` documents) and **registry
catalog files** describing the catalog of available node types
(typically engine-supplied). Both share the V2 conventions and the
same `version` integer; their top-level shapes differ.

The format is designed to be consumed by external engines (the
runtime that interprets Piper-designed pipelines) -- not just
round-tripped by Piper itself. This document is the authoritative
schema reference.

The writer emits `"version": 3`; the loader throws on any other value.

## Conventions

- Encoding: UTF-8.
- Top-level value: a JSON object.
- Numeric IDs are unsigned 64-bit integers. Zero is reserved as
  "invalid" -- never appears as a real ID. Nodes and labels share one
  ID space; links and annotations each have their own.
- Floats are standard JSON numbers. `pos` arrays carry IEEE-754
  values; precision below ~6 significant digits is not guaranteed to
  round-trip identically.
- Color values are hex strings: `"#RRGGBBAA"` (red high byte, alpha
  low byte). Alpha is mandatory: the default color replaces a 6-digit
  `#RRGGBB`. Case-insensitive on read; emitted upper-case.
- Optional fields are omitted when empty/default -- readers must accept
  both absent and explicit-default values.

## Top-level structure

A V2 file is a *bundle* of one or more pipelines. The single-pipeline
case is just a bundle of one entry.

```json
{
    "version":   3,
    "pipelines": [
        {
            "name":         "main",
            "meta":         { ... },
            "default_profile": "...",
            "nodes":        [ ... ],
            "links":        [ ... ],
            "stages":       [ ... ],
            "profiles":     [ ... ],
            "labels":       [ ... ],
            "annotations":  [ ... ]
        }
    ]
}
```

| Field       | Type   | Required | Notes |
|---          |---     |---       |---    |
| `version`   | int    | yes      | `3`. Any other value causes the loader to throw. |
| `pipelines` | array  | yes      | Each entry is a Pipeline (see below). The loader throws when it is absent. |

### Pipeline

Each entry in `pipelines[]` carries a complete graph plus its own
metadata.

| Field          | Type    | Required | Notes |
|---             |---      |---       |---    |
| `name`         | string  | optional | Free-form identifier. Used by the editor to label tabs when one file holds many pipelines. Empty/missing is allowed. |
| `meta`         | object  | optional | Free-form `{string: string}` map. V2 does not interpret keys. Omitted when empty. |
| `default_profile` | string  | optional | Name of the profile applied at start. When it is absent or not in `profiles[]`, the first profile is used, with a `DefaultProfileRepaired` diagnostic. |
| `nodes`        | array   | optional | Defaults to `[]`. |
| `links`        | array   | optional | Defaults to `[]`. |
| `stages`       | array   | optional | Defaults to `[]`. |
| `profiles`     | array   | optional | A file without profiles loads with one. See **Profile**. |
| `labels`       | array   | optional | Named jumps between wires; links may end on them. See **Label**. Omitted when empty. |
| `annotations`  | array   | optional | Notes drawn behind the graph. See **Annotation**. Omitted when empty. |

The deserializer throws `std::runtime_error` on a text that is not a
JSON object, a `version` other than `3`, or a missing `pipelines` array.
All other problems are reported as diagnostics: a malformed entry is
skipped, a malformed field keeps its default, and the rest still loads.

## Node

```json
{
    "id":    42,
    "type":  "Bus",
    "name":  "main_bus",
    "stage": "control",
    "pos":   [320, 180],
    "attrs": [ ... ]
}
```

| Field   | Type           | Required | Notes |
|---      |---             |---       |---    |
| `id`    | uint64         | yes      | Stable handle; non-zero, unique within `nodes` and `labels`. A node with an ID already used is dropped. |
| `type`  | string         | yes      | Looked up in the registry. Unknown type -> `UnknownNodeType` diagnostic; node still loads. |
| `name`  | string         | optional | Defaults to `""`. User-editable; not a stable handle. |
| `stage` | string         | optional | Defaults to `""`. References a `stages[].name`; unknown reference -> `UnknownStageReference` diagnostic. |
| `note`  | string         | optional | Free text shown in the Inspector and on hover. Omitted when empty. |
| `pos`   | [float, float] | optional | Defaults to `[0, 0]`. Canvas coordinates. |
| `modes` | string[]       | optional | The node's modes, without `"disable"`. Absent means `["enable"]` and is how `["enable"]` is written. The loader puts the modes of the node's type first, then the others. |
| `attrs` | array          | optional | Defaults to `[]`. See **Attribute** below. |

## Attribute

Per-instance attribute on a node. The `name`/`data_type`/`role`
fields **deliberately duplicate** the registry's `AttributeSpec` -- the
duplication is the load-time drift signal.

```json
{
    "name":      "torque_cmd",
    "data_type": "vec3<float>",
    "role":      "output",
    "value":     "0.0",
    "stages":    ["control"]
}
```

A member with values per mode:

```json
{
    "name":           "cutoff",
    "data_type":      "float",
    "role":           "member",
    "value":          10,
    "mode_overloads": { "tight": 100, "loose": 2 }
}
```

| Field       | Type     | Required | Notes |
|---          |---       |---       |---    |
| `name`      | string   | yes      | Stable handle for `PinRef::attr`. |
| `data_type` | string   | yes      | Type-tag string. Drift versus current registry -> `AttributeDrift` diagnostic. |
| `role`      | string   | yes      | One of `"input"`, `"output"`, `"member"`, `"external_input"`, `"external_output"`. Other values -> `SchemaError`. |
| `value`     | typed    | optional | Member values (PID gains, default sample rate, etc.). Encoded as JSON number for numeric `data_type`s, JSON boolean for `"bool"`, JSON string otherwise. Unparseable numerics fall back to JSON string so user content is never lost. For external roles, the value is the external name and is always a JSON string. Omitted when empty. |
| `mode_overloads` | object | optional | Member only. Each entry maps a mode to the value that overrides the member default in that mode. Uses the same encoding as `value`. Omitted when empty. |
| `stages`    | string[] | optional | Per-pin stage override. Empty list means "inherit `node.stage`". Omitted when empty. |
| `flip_side` | bool     | optional | Renders the pin on the side opposite its role (input on the right, output on the left). Editor-only layout hint. Defaults to `false`; omitted when false. |

### External I/O

An attribute with role `"external_input"` or `"external_output"` is
host-facing I/O rather than a pin. Its `value` is the **external
name** the host process uses to reach it
(`Engine::input<T>(name)` / `Engine::output<T>(name)`); `data_type`
is the C++ type behind it. A node type may declare any number of
them.

```json
{ "name": "cmd",   "data_type": "float", "role": "external_input",  "value": "joint0.cmd" }
{ "name": "angle", "data_type": "float", "role": "external_output", "value": "joint0.angle" }
```

- External attributes are never link endpoints (`validate_connection`
  returns `KindMismatch`), have no canvas pin, and ignore `stages`.
- External names are optional. An unnamed external input or output
  is simply not exported (an unnamed input keeps its default value,
  like an unwired pin). The editor shows it as a lint warning.
- External names are unique per direction across the pipeline; an
  input and an output may share a name.
- External names are independent of node names and modes.

### Typed `value` encoding

| `data_type`                                                                       | JSON shape   |
|---                                                                                |---           |
| `"float"`, `"double"`, `"int8_t"` to `"int64_t"`, `"uint8_t"` to `"uint64_t"` | number       |
| `"bool"`                                                                          | boolean      |
| anything else (e.g. `"string"`, `"vec3<float>"`, custom)                          | string       |

A numeric or boolean value that fails to parse is emitted verbatim as a
JSON string so user content always survives the round-trip. The
in-memory representation is always a string -- typing only affects the
JSON shape, and the loader accepts either shape.

If a saved attribute is no longer present in the current registry's
spec for `node.type`, an `AttributeMissing` diagnostic is emitted; the
attribute is still loaded verbatim.

## Link

```json
{
    "id":        7,
    "from":      { "node": 42, "attr": "torque_cmd" },
    "to":        { "node": 11, "attr": "in" },
    "data_type": "vec3<float>"
}
```

| Field       | Type    | Required | Notes |
|---          |---      |---       |---    |
| `id`        | uint64  | yes      | Stable handle; non-zero, unique within `links`. A link with an ID already used is dropped. |
| `from`      | object  | yes      | Output endpoint. `{node: ID, attr: string}`. The ID is a node's or a [label](#label)'s; the `attr` of a label is always `"pin"`. |
| `to`        | object  | yes      | Input endpoint. Same shape. |
| `data_type` | string  | optional | Snapshot of the link's data type at creation. Empty allowed but discouraged. |

Diagnostics:

- `LinkOrphanedNode`: an endpoint is neither a node nor a label. The
  link is dropped.
- `LinkOrphanedAttribute`: endpoint's `attr` is not present on the
  resolved node or label. The link is dropped.
- `LinkTypeMismatch`: `data_type` differs from either endpoint's
  current `data_type`, or endpoints disagree. The link is **kept** so
  that the user can re-route it. A link that ends on a label is not
  checked.

An input takes one link. The editor refuses a second one, but the loader
does not report it: the last link listed in the file is the one the engine
reads.

## Stage

```json
{
    "name":  "control",
    "color": "#FF0000FF"
}
```

| Field   | Type   | Required | Notes |
|---      |---     |---       |---    |
| `name`  | string | yes      | Unique within `stages`. References from nodes/attrs use this name. |
| `color` | string | optional | `"#RRGGBBAA"`. Defaults to the next free palette colour. |

Stage references in `Node.stage` and `Attribute.stages` use this
`name` as the foreign key. If a referenced stage is not in `stages[]`,
an `UnknownStageReference` diagnostic fires; the verbatim string is
preserved on disk and in memory.

Stages are NOT cascaded on remove -- V2 is permissive: deleted stages
leave dangling references that surface as diagnostics on next load.

## Profile

A **profile** selects a **mode** for each node in the pipeline. Valid
selections are the node's modes and the reserved `"disable"` mode. A node
starts with the modes declared by its type or with `"enable"` if its type
declares none. Users can add modes to individual nodes in the Inspector.

```json
{
    "name":     "default",
    "per_node": [
        {"node": 42, "mode": "enable"},
        {"node": 11, "mode": "disable"}
    ]
}
```

| Field      | Type   | Required | Notes |
|---         |---     |---       |---    |
| `name`     | string | yes      | Unique within `profiles`. |
| `per_node` | array  | optional | Each entry is `{node: NodeId, mode: string}`. A node without an entry has an empty mode; `piper::check_profile_modes()` reports it as `MissingMode`. |

The default profile is named at the top level (`"default_profile": "..."`),
not inside the profile entry. A file without `profiles` loads with a
single `default` profile giving every node its first mode.

`per_node` is keyed by `NodeId`, NOT by `Node::name`. Renaming a node
does not break profile entries.

The loader preserves mode names as written. `piper::check_profile_modes()`
reports a selection outside the node's available modes as `UnknownMode`.
The editor dims nodes in `"disable"` and uses `Theme::mode_colors` or a pastel
hue derived from the mode name for other modes.

If a `per_node` entry references a `node` not in the graph, an
`OrphanProfileReference` diagnostic fires; the entry is preserved.

## Label

A label is a named jump between wires. The `"in"` label receives a link,
and every `"out"` label of the same `name` hands its value on.

```json
"labels": [
    {"id": 8, "kind": "in",  "name": "speed", "pos": [120, 40],  "color": "#C0C0C0FF"},
    {"id": 9, "kind": "out", "name": "speed", "pos": [600, 200], "color": "#C0C0C0FF"}
],
"links": [
    {"id": 1, "from": {"node": 4, "attr": "out"}, "to": {"node": 8, "attr": "pin"}, "data_type": "float"},
    {"id": 2, "from": {"node": 9, "attr": "pin"}, "to": {"node": 5, "attr": "in"},  "data_type": "float"}
]
```

| Field   | Type           | Required | Notes |
|---      |---             |---       |---    |
| `id`    | uint64         | yes      | Non-zero, unique within `nodes` and `labels`. |
| `kind`  | string         | optional | `"in"` or `"out"`. Defaults to `"in"`. |
| `name`  | string         | optional | Joins the labels of one cluster. |
| `pos`   | [float, float] | optional | Defaults to `[0, 0]`. |
| `color` | string         | optional | One color per `name`: the first label listed gives its color to the others, with a `LabelClusterRepaired` diagnostic. |

A program that runs the graph replaces each cluster with direct links, from
the source of its `"in"` label to every consumer of its `"out"` labels. The
Piper engine does so in `build()`, and refuses a cluster that does not have
one wired `"in"` and at least one `"out"`, or that is chained to another
label.

## Annotation

A rectangle with text, drawn behind the graph. It plays no part in the run.

```json
{"id": 1, "pos": [40, 20], "size": [200, 100], "color": "#FFC04040", "text": "Inner loop"}
```

| Field   | Type           | Required | Notes |
|---      |---             |---       |---    |
| `id`    | uint64         | yes      | Non-zero, unique within `annotations`. |
| `pos`   | [float, float] | optional | Top-left corner. Defaults to `[0, 0]`. |
| `size`  | [float, float] | optional | Defaults to `[200, 100]`. |
| `color` | string         | optional | Defaults to `"#FFC04040"`. |
| `text`  | string         | optional | Omitted when empty. |

## Diagnostic kinds

`v2::deserialize_bundle()` returns every pipeline with its own diagnostics;
`v2::deserialize()` returns the first one. Diagnostic kinds:

| Kind                       | Triggered by |
|---                         |---           |
| `SchemaError`              | Malformed entry (missing required field, bad role string, malformed `pos`, malformed color, etc.), or a label or annotation whose ID is already used. The offending entry or field is skipped; a default may apply. |
| `DuplicateNodeId`          | Same node ID appears twice in `nodes[]`. The first is kept. |
| `DuplicateLinkId`          | Same link ID appears twice in `links[]`. The first is kept. |
| `DuplicateStageName`       | Same stage name appears twice in `stages[]`. The first is kept. |
| `DuplicateProfileName`     | Same profile name appears twice in `profiles[]`. The first is kept. |
| `DuplicateTypeName`        | Same node-type name appears twice in `types[]` (registry format). |
| `UnknownNodeType`          | `node.type` not in the registry passed to `deserialize`. |
| `AttributeMissing`         | Saved attribute name not present in the current registry spec. |
| `AttributeAdded`           | Registry spec has an attribute not present in the saved node (engine should apply the default). |
| `AttributeDrift`           | Saved `attribute.data_type` or `attribute.role` differs from the current spec's. |
| `LinkOrphanedNode`         | Link endpoint is neither a node nor a label. Link is dropped. |
| `LinkOrphanedAttribute`    | Link endpoint references an attribute not on the node or label. Link is dropped. |
| `LinkTypeMismatch`         | Link's `data_type` differs from endpoint `data_type`s, or endpoints disagree. **Link is still inserted** -- engine consumers must check diagnostics before trusting any link. |
| `OrphanProfileReference`      | Profile `per_node` entry references a non-existent node. Entry is preserved verbatim. |
| `UnknownStageReference`    | `Node.stage` or `Attribute.stages` references a stage not in `stages[]`. Reference preserved verbatim. |
| `DefaultProfileRepaired`   | `default_profile` is absent or names a profile not in `profiles[]`; the first profile becomes the default. |
| `LabelClusterRepaired`     | Labels of one name had several colors; they take the color of the first. |

The loader does not check the modes a profile selects:
`piper::check_profile_modes()` does, with the kinds `UnknownMode` (a mode the
node does not have) and `MissingMode` (a node without an entry).

The editor adds its own lints with the kinds `NodeWithoutStage`,
`DisconnectedNode`, `UnnamedExternal`, `DuplicateExternalName`,
`UnwiredInput`, `TimestepMismatch`, `BuildFailed` and `MissingStep`; the
loader never emits them.

`Diagnostic::severity()` derives a severity from the kind: `Info` for
`AttributeAdded`, `LabelClusterRepaired`, `DefaultProfileRepaired` and `MissingStep`;
`Warning` for `AttributeMissing`, `AttributeDrift`,
`OrphanProfileReference`, `NodeWithoutStage`, `DisconnectedNode`,
`UnnamedExternal` and `TimestepMismatch`; `Error` for every other kind.

Each diagnostic carries a human-readable `message` plus optional
locator fields (`node_id`, `attr_name`, `link_id`) that the editor
uses to focus the offending element on click.

## Registry catalog format

A separate JSON shape -- produced by `v2::serialize_registry`,
consumed by `v2::deserialize_registry`. A project ships its node types to
the editor this way, as a **node pack**: the editor loads every `.json` file
of `~/.config/piper/nodes/` (`$XDG_CONFIG_HOME/piper/nodes/` when that
variable is set) at startup, and any other with **File → Load node
types...**. This is independent of any specific graph file.

```json
{
    "version": 3,
    "types": [
        {
            "type": "PID",
            "library": "control",
            "category": "control",
            "help": "Proportional-integral-derivative controller",
            "attributes": [
                {"name": "setpoint", "data_type": "float", "role": "input"},
                {"name": "measured", "data_type": "float", "role": "input"},
                {"name": "out",      "data_type": "float", "role": "output"},
                {"name": "kp",       "data_type": "float", "role": "member", "default_value": "1.0"}
            ],
            "modes": ["tight", "loose"]
        }
    ]
}
```

| Top-level field | Type    | Required | Notes |
|---              |---      |---       |---    |
| `version`       | int     | yes      | `3`. Any other value causes the loader to throw. |
| `types`         | array   | optional | Defaults to `[]`. Type entries are sorted by name on emit for deterministic diffs. |

Each type entry:

| Field        | Type    | Required | Notes |
|---           |---      |---       |---    |
| `type`       | string  | yes      | Unique within `types`. Duplicate names -> `DuplicateTypeName` diagnostic; first entry wins. |
| `library`    | string  | optional | Free-form tag (e.g. `"math"`, `"control"`). |
| `category`   | string  | optional | `/`-delimited path grouping the type in the "Add node" menu (e.g. `"filter"`, or `"hal/motor"` for a nested submenu). Empty -> the type sits at the menu root. |
| `help`       | string  | optional | One-line description. |
| `attributes` | array   | optional | Each entry is an `AttributeSpec`: `name`, `data_type`, `role` (required, as in a graph file) plus optional `default_value` (a JSON string, for numbers too) and `optional` (bool, default `false`: input-role only, the pin may stay unwired). |
| `modes`      | array   | optional | Modes the step handles itself, copied into each new node. `"disable"` is implicit; none means a new node starts with `"enable"`. |

Diagnostics emitted by `deserialize_registry`:

- `SchemaError` -- missing required field, malformed entry, or a `modes` list
  with `"disable"`, an empty name or a duplicate. The bad entry is skipped.
- `DuplicateTypeName` -- same `type` name appears twice. First wins.

## Example

A filter between a host input and a host output. The `fast` profile raises
the cutoff:

```json
{
    "version": 3,
    "pipelines": [
        {
            "name": "main",
            "meta": {"author": "phil"},
            "default_profile": "smooth",
            "nodes": [
                {
                    "id": 1, "type": "external_input<float>", "name": "command", "stage": "control",
                    "pos": [0, 0],
                    "attrs": [
                        {"name": "value", "data_type": "float", "role": "external_input", "value": "command"},
                        {"name": "min",   "data_type": "float", "role": "member", "value": -1.0},
                        {"name": "max",   "data_type": "float", "role": "member", "value": 1.0},
                        {"name": "out",   "data_type": "float", "role": "output"}
                    ]
                },
                {
                    "id": 2, "type": "low_pass<float>", "name": "filter", "stage": "control",
                    "pos": [200, 0],
                    "modes": ["smooth", "fast"],
                    "attrs": [
                        {"name": "in",     "data_type": "float", "role": "input"},
                        {"name": "cutoff", "data_type": "float", "role": "member", "value": 10.0,
                         "mode_overloads": {"fast": 100.0}},
                        {"name": "dt",     "data_type": "float", "role": "member", "value": 0.001},
                        {"name": "dt_in",  "data_type": "float", "role": "input"},
                        {"name": "out",    "data_type": "float", "role": "output"}
                    ]
                },
                {
                    "id": 3, "type": "external_output<float>", "name": "filtered", "stage": "control",
                    "pos": [400, 0],
                    "attrs": [
                        {"name": "in",    "data_type": "float", "role": "input"},
                        {"name": "value", "data_type": "float", "role": "external_output", "value": "filtered"}
                    ]
                }
            ],
            "links": [
                {"id": 1, "from": {"node": 1, "attr": "out"}, "to": {"node": 2, "attr": "in"}, "data_type": "float"},
                {"id": 2, "from": {"node": 2, "attr": "out"}, "to": {"node": 3, "attr": "in"}, "data_type": "float"}
            ],
            "stages": [
                {"name": "control", "color": "#FF0000FF"}
            ],
            "profiles": [
                {
                    "name": "smooth",
                    "per_node": [
                        {"node": 1, "mode": "enable"},
                        {"node": 2, "mode": "smooth"},
                        {"node": 3, "mode": "enable"}
                    ]
                },
                {
                    "name": "fast",
                    "per_node": [
                        {"node": 1, "mode": "enable"},
                        {"node": 2, "mode": "fast"},
                        {"node": 3, "mode": "enable"}
                    ]
                }
            ]
        }
    ]
}
```
