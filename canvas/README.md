# piper_canvas

Reusable ImGui-backed node-editor framework. Renders a host-supplied
node graph onto an `ImDrawList`, handles pan/zoom, selection, drag-to-
move, drag-to-connect, copy/paste/delete shortcuts, and a context-menu
hook. The framework owns interaction; the host owns the data.

## Public API surface

Headers in `include/piper/canvas/`. Group by concern:

| Concern              | Headers                                       |
|---                   |---                                            |
| IDs + opaque wrappers| `ids.h`                                       |
| Render descriptors   | `graph.h` (`Pin`, `Node`, `Link`, `Graph`)    |
| Editor entry point   | `editor.h` (`Editor`, `BodyRenderer`, `ContextMenuFn`) |
| Events               | `event.h` (`Event`, `EventPayload`)           |
| Errors               | `result.h`                                    |
| Style                | `style.h`                                     |
| Math                 | `aabb.h`, `transform.h`, `cull.h`             |
| Hit-testing          | `hit_test.h`                                  |
| Selection            | `selection.h`                                 |

## Layering

`piper_canvas` links only `imgui::imgui`. It does NOT link
`piper_core`, GLFW, or any host dependency. Use it from any project
that drives an ImGui frame. The host writes a thin adapter that
implements `canvas::Graph` over its own node/link storage and
translates events back into mutations.

## Pull for state, push for changes

The framework re-reads `Graph::nodes()` and `Graph::links()` each
frame. Spans returned must remain valid for the duration of the
current `Editor::draw()` call -- hosts typically own a stable mirror
vector and update it only in response to consumed events.

Mutations are emitted as `EventPayload`s and drained via
`consume_events()`. The framework holds zero durable state beyond
ephemeral interaction (selection, drag-in-progress, current popup).
The span returned by `consume_events()` is valid until the next
`consume_events()` or `draw()` -- copy the events you need beyond the
current frame.

## Quick reference

```cpp
#include <piper/canvas/editor.h>
#include <piper/canvas/event.h>
#include <piper/canvas/graph.h>

using namespace piper;

class HostGraph : public canvas::Graph
{
public:
    std::span<canvas::Node const> nodes() const override { return nodes_; }
    std::span<canvas::Link const> links() const override { return links_; }

    // Optionally override can_connect to plug in your domain rules.
    canvas::Connect can_connect(canvas::Pin const& a, canvas::Pin const& b) const override
    {
        if (a.type_tag != b.type_tag) { return canvas::Connect::TypeMismatch; }
        // SameNode and KindMismatch are short-circuited by the editor
        // before reaching here.
        return canvas::Connect::Allow;
    }

    void apply(canvas::EventPayload const& ev) { /* switch (ev.kind) ... */ }

private:
    std::vector<canvas::Node> nodes_;
    std::vector<canvas::Link> links_;
};

HostGraph       graph;
canvas::Editor  editor{graph};

// Each ImGui frame, inside your own Begin/End:
editor.draw(ImGui::GetContentRegionAvail());
for (auto const& ev : editor.consume_events())
{
    graph.apply(ev);
}
```

## Interaction reference

| Input                          | Effect                                    |
|---                             |---                                        |
| Middle-drag                    | Pan                                       |
| Mouse wheel                    | Zoom around cursor                        |
| Left-click on node             | Select (replace)                          |
| Shift + left-click on node     | Toggle selection                          |
| Left-drag on selected node     | Move selection (emits `NodeMoved`)        |
| Left-click + drag on empty     | Box-select (shift extends)                |
| Left-drag on pin               | Drag-to-connect; ghost colored by `Connect`|
| Left-click on link             | Select it (`set_links_selectable()`)      |
| Double-click                   | Emits `DoubleClicked`                     |
| Middle-click on pin            | Emits `PinSideToggled`                    |
| Right-click                    | Popup callback                            |

The canvas reads no key: the host binds its own to `Editor::request()`,
`delete_selection()` and `zoom_to_fit()`.

## Events

`EventPayload::kind`:

| Kind                   | Populated fields                               |
|---                     |---                                             |
| `NodeMoved`            | `node`, `pos`                                  |
| `NodeDeleted`          | `node`                                         |
| `LinkCreated`          | `pin_from` (output), `pin_to` (input)          |
| `LinkDeleted`          | `link`                                         |
| `PinSideToggled`       | `node`, `pin_from` (the pin to flip)           |
| `DoubleClicked`        | `node` (invalid on empty canvas), `pos`        |
| `SelectionChanged`     | `selection`                                    |
| `CopyRequested`, `CutRequested`, `DuplicateRequested` | `selection`     |
| `PasteRequested`       | `pos` (canvas-space: the cursor, else mid-view) |
| `ExtraDragStarted`, `ExtraDragMoved`, `ExtraDragEnded` | `pos`; a drag claimed by `set_extra_hit_test` |

## Hooks

- `Editor::set_body_renderer` -- per-visible-node callback for in-body
  text or widgets, invoked after the body bg/header/outline are
  drawn but before pins.
- `Editor::set_context_menu` -- invoked inside an active ImGui popup
  on right-click. Host adds `MenuItem`/`Selectable` calls.
- `Editor::set_background_renderer` -- decoration drawn between the grid
  and the nodes.
- `Editor::set_extra_hit_test` -- lets the host claim a drag that starts on
  empty canvas, e.g. to move something it drew in the background.

## Demo

`examples/canvas_demo` is a standalone GLFW + ImGui app that drives
the framework over a small `DemoGraph`: drag-to-move, drag-to-connect (with `TypeMismatch`, `SameNode`
and `KindMismatch` feedback), copy/paste of multi-selection with id
regeneration, delete with incident-link cleanup, and a body-renderer
+ context-menu hookup. Its `can_connect` allows both fanout (one output
-> many inputs) and fanin (many outputs -> one input): what a graph
allows is the host's choice.

```
build/examples/canvas_demo/canvas_demo
```

## Tests

Headless coverage in `tests/canvas/`:

- `aabb-t`, `transform-t`, `cull-t`, `pin_layout-t`, `link_routing-t`
- `hit_test-t` (node + pin + bezier)
- `selection-t`

```
cmake --build build
./build/tests/canvas/piper_canvas_test
```
