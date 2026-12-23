#include <memory>
#include <string>
#include <utility>

#include <imgui.h>

#include "piper/app/main_window.h"
#include "piper/app/rate_view.h"
#include "piper/canvas/event.h"
#include "piper/commands.h"
#include "piper/connect.h"

namespace piper::studio
{
    // Labels share the id space of nodes.
    std::unique_ptr<Command> delete_command(Graph const& graph, NodeId id)
    {
        if (graph.find_label(id) != nullptr)
        {
            return std::make_unique<DeleteLabelCommand>(id);
        }
        return std::make_unique<DeleteNodeCommand>(id);
    }

    // Where the dragged annotation goes with the mouse at `mouse`, in canvas space.
    Point dragged_to(PopupState const& popup, ImVec2 mouse)
    {
        return Point{ popup.annotation_drag_start_pos.x + (mouse.x - popup.annotation_drag_start_canvas.x),
                      popup.annotation_drag_start_pos.y + (mouse.y - popup.annotation_drag_start_canvas.y) };
    }

    void MainWindow::flip_pin(Document& doc, PinRef const& pin)
    {
        Attribute const* attr = find_pin(doc.graph, pin).attr;
        doc.edit(std::make_unique<SetPinFlipSideCommand>(pin.node, pin.attr, attr == nullptr or not attr->flip_side));
    }

    void MainWindow::process_editor_events(Document& doc)
    {
        auto const events = doc.editor.consume_events();

        int mutating = 0;
        for (auto const& ev : events)
        {
            switch (ev.kind)
            {
                case canvas::Event::NodeMoved:
                case canvas::Event::NodeDeleted:
                case canvas::Event::LinkCreated:
                case canvas::Event::PasteRequested:
                {
                    ++mutating;
                    break;
                }
                default:
                {
                    break;
                }
            }
        }
        bool const group_dispatch = mutating > 1;
        if (group_dispatch)
        {
            doc.command_stack.open_group();
        }

        bool dirty_rebuild = false;
        auto const changed = [&]
        {
            doc.dirty      = true;
            doc.lint_dirty = true;
            dirty_rebuild  = true;
        };
        for (auto const& ev : events)
        {
            switch (ev.kind)
            {
                case canvas::Event::NodeMoved:
                {
                    NodeId const id = NodeId(ev.node.v);
                    Point  const new_pos{ ev.pos.x, ev.pos.y };
                    // Labels share the NodeId space; route them to
                    // MoveLabelCommand since MoveNodeCommand silently
                    // no-ops on label IDs.
                    if (doc.graph.find_label(id) != nullptr)
                    {
                        doc.command_stack.push(std::make_unique<MoveLabelCommand>(id, new_pos), doc.graph);
                    }
                    else
                    {
                        doc.command_stack.push(std::make_unique<MoveNodeCommand>(id, new_pos), doc.graph);
                    }
                    doc.dirty     = true;
                    // NodeMoved doesn't change topology so lints are
                    // unaffected; flag is intentionally NOT set here.
                    dirty_rebuild = true;
                    break;
                }
                case canvas::Event::NodeDeleted:
                {
                    doc.command_stack.push(delete_command(doc.graph, ev.node.v), doc.graph);
                    changed();
                    break;
                }
                case canvas::Event::LinkCreated:
                {
                    result<PinRef> const from = doc.adapter.pin_id_to_ref(ev.pin_from);
                    result<PinRef> const to   = doc.adapter.pin_id_to_ref(ev.pin_to);
                    if (not from or not to)
                    {
                        break;
                    }
                    // Authoritative domain check for node<->node links
                    // (same-node, kind/type mismatch, fan-in). Label
                    // endpoints resolve type/direction at build via the
                    // label cluster, so skip the node-only validator there.
                    bool const involves_label =
                        doc.graph.find_label(from->node) != nullptr
                        or doc.graph.find_label(to->node) != nullptr;
                    if (not involves_label)
                    {
                        piper::TypeCheck const tc;
                        if (piper::validate_connection(doc.graph, *from, *to, tc)
                            != piper::Connect::Allow)
                        {
                            break;
                        }
                    }
                    // Either endpoint may be a label (wildcard pin); the
                    // declared data_type comes from whichever side is a
                    // real Node attribute.
                    std::string data_type;
                    for (PinRef const& end : { *from, *to })
                    {
                        Attribute const* attr = find_pin(doc.graph, end).attr;
                        if (data_type.empty() and attr != nullptr)
                        {
                            data_type = attr->data_type;
                        }
                    }
                    doc.command_stack.push(std::make_unique<CreateLinkCommand>(*from, *to, data_type), doc.graph);
                    changed();
                    break;
                }
                case canvas::Event::LinkDeleted:
                {
                    doc.command_stack.push(std::make_unique<DeleteLinkCommand>(LinkId(ev.link.v)), doc.graph);
                    changed();
                    break;
                }
                case canvas::Event::PinSideToggled:
                {
                    if (result<PinRef> const pin = doc.adapter.pin_id_to_ref(ev.pin_from))
                    {
                        flip_pin(doc, *pin);
                    }
                    break;
                }
                case canvas::Event::CopyRequested:
                {
                    copy_to_clipboard(doc, ev.selection);
                    break;
                }
                case canvas::Event::PasteRequested:
                {
                    doc.command_stack.open_group();
                    if (paste_from_clipboard(doc, ev.pos))
                    {
                        changed();
                    }
                    doc.command_stack.close_group();
                    break;
                }
                case canvas::Event::CutRequested:
                {
                    if (ev.selection.empty())
                    {
                        break;
                    }
                    copy_to_clipboard(doc, ev.selection);
                    doc.command_stack.open_group();
                    for (canvas::NodeId const cn : ev.selection)
                    {
                        doc.command_stack.push(delete_command(doc.graph, cn.v), doc.graph);
                    }
                    doc.command_stack.close_group();
                    changed();
                    break;
                }
                case canvas::Event::DuplicateRequested:
                {
                    if (ev.selection.empty())
                    {
                        break;
                    }
                    copy_to_clipboard(doc, ev.selection);
                    // Anchor the duplicates at +offset from the originals
                    // (a tiny diagonal nudge), not at the cursor — Ctrl+D
                    // should not teleport a selection across the canvas.
                    ImVec2 const anchor{
                        clipboard_.origin.x + 20.0f,
                        clipboard_.origin.y + 20.0f,
                    };
                    doc.command_stack.open_group();
                    if (paste_from_clipboard(doc, anchor))
                    {
                        changed();
                    }
                    doc.command_stack.close_group();
                    break;
                }
                case canvas::Event::DoubleClicked:
                {
                    if (ev.node != canvas::invalid_node_id)
                    {
                        open_edit_popup(doc, PopupState::Item::name, ev.node.v);
                    }
                    else if (Annotation const* a = annotation_at(doc.graph, ev.pos))
                    {
                        open_edit_popup(doc, PopupState::Item::annotation, a->id);
                    }
                    break;
                }
                case canvas::Event::ExtraDragStarted:
                {
                    if (Annotation const* a = annotation_at(doc.graph, ev.pos))
                    {
                        doc.popup.dragging_annotation          = a->id;
                        doc.popup.annotation_drag_start_pos    = a->pos;
                        doc.popup.annotation_drag_start_canvas = ev.pos;
                    }
                    break;
                }
                case canvas::Event::ExtraDragMoved:
                {
                    if (Annotation* a = doc.graph.find_annotation_mut(doc.popup.dragging_annotation))
                    {
                        a->pos = dragged_to(doc.popup, ev.pos);
                    }
                    break;
                }
                case canvas::Event::ExtraDragEnded:
                {
                    AnnotationId const id = std::exchange(doc.popup.dragging_annotation, invalid_annotation_id);
                    if (Annotation* a = doc.graph.find_annotation_mut(id))
                    {
                        // The command goes from the original position to the final one.
                        a->pos = doc.popup.annotation_drag_start_pos;
                        Point const final_pos = dragged_to(doc.popup, ev.pos);
                        if (final_pos != a->pos)
                        {
                            doc.command_stack.push(std::make_unique<SetAnnotationPosCommand>(id, final_pos), doc.graph);
                            doc.dirty = true;
                        }
                    }
                    break;
                }
                default:
                {
                    break;
                }
            }
        }

        if (group_dispatch)
        {
            doc.command_stack.close_group();
        }
        if (dirty_rebuild)
        {
            doc.adapter.rebuild();
        }
    }
}
