# piper Python bindings

A nanobind-built CPython module exposing Piper's domain layer (graph,
node registry, V2 serializer) and its engine as a normal Python import.
**No editor, no GUI** -- this is for scripted construction, inspection,
and batch-conversion of `.piper` files, and for running pipelines.

```python
import piper

reg = piper.NodeRegistry()
piper.register_builtin_nodes(reg)

stage = piper.Stage()
stage.name = "control"

g = piper.Graph()
g.add_stage(stage)
src  = g.add_node(reg.find("sin_wave<float>"),        "src",  "control", piper.Point(0, 0))
sink = g.add_node(reg.find("external_output<float>"), "sink", "control", piper.Point(120, 0))
g.add_link(piper.PinRef(src, "out"),
           piper.PinRef(sink, "in"),
           "float")

with open("demo.piper", "w") as f:
    f.write(piper.v2.serialize(g, "main"))
```

## Install

The wheel is built with [scikit-build-core](https://scikit-build-core.readthedocs.io)
on top of the C++ CMake build. From a fresh checkout:

```
# uv (recommended)
uv pip install .

# or pip from a regular venv
pip install .
```

The build pulls deps from Conan (matching the editor's setup) and
compiles `piper_core`, `piper_engine` and the nanobind module. Only Python >= 3.10.

## What's exposed

### Top-level

| Symbol                          | Notes |
|---                              |---    |
| `piper.NodeRegistry`            | `add(node_type)`, `find(name)`: a read-only copy of the type, or `None`. `all() -> list[NodeType]`. |
| `piper.register_builtin_nodes(registry)` | Adds Piper's bundled types (`sin_wave<float>`, `add<double>`, `low_pass<float>`, ...). |
| `piper.NodeType`                | Mutable; fields: `type`, `category`, `help`, `attributes`, `modes`. |
| `piper.AttributeSpec`           | Fields: `name`, `data_type`, `role` (= `AttributeSpec.Role.{Input,Output,Member,ExternalInput,ExternalOutput}`), `default_value`, `is_optional`. |
| `piper.Graph`                   | The graph mutators (`add_node`, `add_link`, `set_attr_value`, `add_node_mode`, `rename_node_mode`, `set_mode_overload`, ...) and accessors (`nodes()`, `links()`, ...). Mode edits raise `ValueError` with the reason when they fail. |
| `piper.Node`, `piper.Link`      | Always copies of what the graph holds: edit the graph with its mutators. `find_node()`, `find_link()` and `Node.find_attr()` return read-only copies, or `None`. `Node.modes` lists the node's modes. `Link.from_` (Python keyword `from` is reserved). |
| `piper.PinRef`                  | `(node, attr)` pair used in link endpoints. |
| `piper.Attribute`               | Per-instance attribute snapshot (`value` and `mode_overloads` as strings). |
| `piper.Stage`, `piper.Profile` | Graph-level metadata. |
| `piper.modes_of(node, registry)`, `piper.accepts_mode(node, registry, mode)`, `piper.check_profile_modes(graph, registry)` | Modes a node accepts (first = default), and `MissingMode` / `UnknownMode` diagnostics for profile entries. |
| `piper.Point(x, y)`             | 2D position used by `Node.pos`. |
| `piper.Diagnostic`, `piper.Diagnostic.Kind`, `piper.Diagnostic.Severity` | Loader diagnostics; `severity()` ranks each kind as error, warning or info. |
| `piper.invalid_node_id`, `piper.invalid_link_id` | Sentinel zeros. |

### `piper.v2` submodule

| Symbol                              | Notes |
|---                                  |---    |
| `v2.serialize(graph, name="")`      | Single-pipeline file. Returns JSON string. |
| `v2.serialize_bundle(pipelines)`    | Multi-pipeline file. Argument: a list of `v2.Pipeline` objects or of `(name, graph)` tuples. |
| `v2.deserialize(text, registry)`    | Returns `LoadResult { graph, diagnostics }` -- first pipeline only. |
| `v2.deserialize_bundle(text, registry)` | Returns `BundleLoadResult { pipelines: list[Pipeline], diagnostics }`. |
| `v2.Pipeline`                       | Fields: `name`, `graph`, `diagnostics`. |
| `v2.LoadResult`, `v2.BundleLoadResult` | Loader return types. |

### `piper.engine` submodule

Runs a graph. `Engine.build()` turns it into steps, `tick(stage)` runs one
stage, `play()` runs them all.

| Symbol                              | Notes |
|---                                  |---    |
| `engine.StepRegistry`, `engine.register_builtin_steps(registry)` | The code behind each node type. |
| `engine.register_step_type_py(registry, type_name, factory)` | `factory` is a `Step` subclass, or a callable returning an instance of one. A name already registered raises `RuntimeError`. |
| `engine.Engine`                     | `build(graph, registry)` returns a `BuildResult { ok, diagnostics }`. `tick()` and `play()` raise when a step fails. Also `set_profile(name)`, `stages()`, `set_clock()`. |
| `Engine.input_float(name)`, `Engine.output_float(name)`, ... | Handles (`set()`, `get()`) on an external input or output, one pair per type: `float`, `double`, `int8` to `int64`, `uint8` to `uint64`. `None` when there is none of that name and type. A handle follows its name across `build()`, and raises `IndexError` when the name is gone. |
| `Engine.step_for(node_id)`          | The node's step. After the next `build()`, or without its engine, its methods raise `RuntimeError`. |
| `engine.Step`                       | Base class of Python steps. Override `compute(stage)`, and if needed `declare_io()` and `on_mode_change(mode)`. |
| `engine.HashedString`               | The stage or mode a step receives. Compares with a `str`. |
| `engine.ManualClock`                | `engine.set_clock(clock)`, then set `clock.time` in nanoseconds: simulated time for `Step.now()`. |

`build()` and `set_clock()` raise `RuntimeError` while the engine is ticking,
in another thread or from a step.

## Examples

### Programmatic graph construction

```python
import piper

def make_stage(name):
    s = piper.Stage()
    s.name = name
    return s

reg = piper.NodeRegistry()
piper.register_builtin_nodes(reg)

g = piper.Graph()
g.add_stage(make_stage("control"))

const_t = reg.find("constant<float>")
add_t   = reg.find("add<float>")
probe_t = reg.find("external_output<float>")

a = g.add_node(const_t, "a", "control", piper.Point(0,   0))
b = g.add_node(const_t, "b", "control", piper.Point(0, 100))
sum_node = g.add_node(add_t,   "sum",  "control", piper.Point(180, 50))
out_node = g.add_node(probe_t, "out",  "control", piper.Point(360, 50))

g.set_attr_value(a, "value", "1.0")
g.set_attr_value(b, "value", "2.0")

g.add_link(piper.PinRef(a, "out"), piper.PinRef(sum_node, "a"), "float")
g.add_link(piper.PinRef(b, "out"), piper.PinRef(sum_node, "b"), "float")
g.add_link(piper.PinRef(sum_node, "out"), piper.PinRef(out_node, "in"), "float")

print(piper.v2.serialize(g, "summed"))
```

### Running a graph with a Python step

```python
import piper
import piper.engine as eng

class Doubler(eng.Step):
    def declare_io(self):
        self.declare_input_float("in")
        self.declare_output_float("out")

    def compute(self, stage):
        self.set_output_float("out", 2 * self.read_input_float("in"))

def pin(name, role):
    a = piper.AttributeSpec()
    a.name, a.data_type, a.role = name, "float", role
    return a

doubler = piper.NodeType()
doubler.type = "doubler"
doubler.attributes = [pin("in",  piper.AttributeSpec.Role.Input),
                      pin("out", piper.AttributeSpec.Role.Output)]

nodes = piper.NodeRegistry()
piper.register_builtin_nodes(nodes)
steps = eng.StepRegistry()
eng.register_builtin_steps(steps)
eng.register_step_type_py(steps, "doubler", Doubler)

stage = piper.Stage()
stage.name = "control"
g = piper.Graph()
g.add_stage(stage)
source = g.add_node(nodes.find("external_input<float>"),  "source", "control", piper.Point(0, 0))
double = g.add_node(doubler,                              "double", "control", piper.Point(120, 0))
sink   = g.add_node(nodes.find("external_output<float>"), "sink",   "control", piper.Point(240, 0))
g.set_attr_value(source, "value", "target")
g.set_attr_value(sink,   "value", "result")
g.add_link(piper.PinRef(source, "out"), piper.PinRef(double, "in"), "float")
g.add_link(piper.PinRef(double, "out"), piper.PinRef(sink, "in"),   "float")

engine = eng.Engine()
result = engine.build(g, steps)
if not result.ok:
    raise SystemExit([d.message for d in result.diagnostics])

engine.input_float("target").set(1.5)
engine.tick("control")
print(engine.output_float("result").get())   # 3.0
```

### Inspecting an existing `.piper` file

```python
import piper

reg = piper.NodeRegistry()
piper.register_builtin_nodes(reg)

with open("examples/filter_demo/filter_demo.piper") as f:
    bundle = piper.v2.deserialize_bundle(f.read(), reg)

for p in bundle.pipelines:
    print(f"== {p.name or '(unnamed)'}: "
          f"{len(p.graph.nodes())} nodes, {len(p.graph.links())} links")
    for n in p.graph.nodes():
        print(f"  - {n.name} ({n.type}) @ {n.pos.x},{n.pos.y}")
    for d in p.diagnostics:
        print(f"  ! {d.message}")
```

### Batch-validating a directory of files

```python
import piper, pathlib

reg = piper.NodeRegistry()
piper.register_builtin_nodes(reg)

for path in pathlib.Path("pipelines").glob("*.piper"):
    bundle = piper.v2.deserialize_bundle(path.read_text(), reg)
    bad = sum(len(p.diagnostics) for p in bundle.pipelines) + len(bundle.diagnostics)
    print(f"{path.name}: {bad} diagnostic(s)")
```

## Tests

The bundled tests live in `py_bindings/tests/`. Run them via the
project's CMake / ctest harness:

```
cmake -S . -B build -DBUILD_PY_BINDINGS=ON
cmake --build build
ctest --test-dir build -R piper_py
```

Or directly with `unittest` from a built wheel:

```
PYTHONPATH=build/py_bindings python -m unittest \
    discover -s py_bindings/tests -p "test_*.py"
```
