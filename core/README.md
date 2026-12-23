# piper_core

Domain layer for Piper V2: graph data model, type checking, V2
serializer, theme loader, command stack. No GUI dependencies. Nothing
is locked: use a graph from one thread at a time. Edits report errors as
`std::error_code` or `result<T>`; only the file and theme loaders throw.

## Public API surface

Headers in `include/piper/`. Group by concern:

| Concern              | Headers                                     |
|---                   |---                                          |
| Data model           | `node.h`, `link.h`, `attribute.h`, `node_type.h`, `stage.h`, `profile.h`, `label.h`, `annotation.h`, `color.h` |
| Graph operations     | `graph.h`, `registry.h`, `modes.h`, `observed.h` |
| Type checking        | `type_check.h`, `connect.h`, `builtin_types.h`, `vec.h` |
| V2 file format       | `serialize_v2.h`, `diagnostic.h`             |
| Theme + builtins     | `theme.h`, `builtin_nodes.h`                 |
| Undo/redo            | `command.h`, `command_stack.h`, `commands.h` |
| Errors               | `errors.h`                                   |
| File and color I/O   | `file.h`, `rgba_io.h`                        |

## Layering

`piper_core` links only `nlohmann_json::nlohmann_json` (private). It
does NOT link ImGui, GLFW, or any GUI dependency. The `canvas/`
framework is the inverse: it must NOT link `piper_core` either --
keeping it domain-agnostic and reusable. The application is the only
target that links both.

## Quick reference

```cpp
#include <piper/builtin_nodes.h>
#include <piper/command_stack.h>
#include <piper/commands.h>
#include <piper/connect.h>
#include <piper/graph.h>
#include <piper/registry.h>
#include <piper/serialize_v2.h>

// Construct
piper::NodeRegistry reg;
piper::register_builtin_nodes(reg);

piper::Graph g;
g.add_stage({ "control" });
auto sin_id = g.add_node(*reg.find("sin_wave<float>"), "src", "control", { 0, 0 });
auto abs_id = g.add_node(*reg.find("abs<float>"), "rectified", "control", { 200, 0 });

// Validate, then link
piper::PinRef const from{ sin_id, "out" };
piper::PinRef const to{ abs_id, "in" };
if (piper::validate_connection(g, from, to, piper::TypeCheck{}) == piper::Connect::Allow)
{
    if (auto const link = g.add_link(from, to, "float"); not link) { /* link.error() says why */ }
}

// Serialize
std::string text = piper::v2::serialize(g);

// Load: throws on text that is not a pipeline file, reports the rest
auto loaded = piper::v2::deserialize(text, reg);
for (auto const& d : loaded.diagnostics) { /* surface to user */ }

// Edit through commands for undo/redo
piper::CommandStack stack;
stack.push(std::make_unique<piper::MoveNodeCommand>(sin_id, piper::Point{ 100, 0 }), g);
stack.undo(g);
```

## V2 file format

See `docs/v2_format.md` for the authoritative schema reference (graph
files and registry catalog files).

## Adding a new builtin node type

Edit `core/src/builtin_nodes.cc`:

```cpp
NodeType nt;
nt.type     = "my_node";
nt.category = "filter";
nt.help     = "What my_node does";
nt.attributes = {
    { "in",     "float", AttributeSpec::Role::Input,  "" },
    { "param",  "float", AttributeSpec::Role::Member, "1.0" },
    { "out",    "float", AttributeSpec::Role::Output, "" },
};
reg.add("my_library", nt);
```

For external engines that ship their own catalog, see
`v2::serialize_registry` / `v2::deserialize_registry` --
`docs/v2_format.md` documents the registry JSON schema.

## Tests

Built and run as part of the standard test suite:
- `cmake --build build`
- `cd build && ctest`

Test executable is `build/tests/core/piper_core_test`.
