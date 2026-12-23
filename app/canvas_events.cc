#include <memory>
#include <string>

#include <imgui.h>

#include "piper/app/main_window.h"
#include "piper/canvas/event.h"
#include "piper/commands.h"
#include "piper/connect.h"

namespace piper::studio
{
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
        for (auto const& ev : events)
        {
            switch (ev.kind)
            {
                case canvas::Event::SelectionChanged:
                {
                    doc.selection.clear();
                    doc.selection.reserve(ev.selection.size());
                    for (auto const& cid : ev.selection)
                    {
                        doc.selection.push_back(NodeId(cid.v));
                    }
                    break;
                }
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
                    NodeId const id = NodeId(ev.node.v);
                    if (doc.graph.find_label(id) != nullptr)
                    {
                        doc.command_stack.push(std::make_unique<DeleteLabelCommand>(id), doc.graph);
                    }
                    else
                    {
                        doc.command_stack.push(std::make_unique<DeleteNodeCommand>(id), doc.graph);
                    }
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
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
                    if (Node const* fn = doc.graph.find_node(from->node); fn != nullptr)
                    {
                        if (Attribute const* a = fn->find_attr(from->attr); a != nullptr)
                        {
                            data_type = a->data_type;
                        }
                    }
                    if (data_type.empty())
                    {
                        if (Node const* tn = doc.graph.find_node(to->node); tn != nullptr)
                        {
                            if (Attribute const* a = tn->find_attr(to->attr); a != nullptr)
                            {
                                data_type = a->data_type;
                            }
                        }
                    }
                    doc.command_stack.push(std::make_unique<CreateLinkCommand>(*from, *to, data_type), doc.graph);
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
                    break;
                }
                case canvas::Event::LinkDeleted:
                {
                    doc.command_stack.push(std::make_unique<DeleteLinkCommand>(LinkId(ev.link.v)), doc.graph);
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
                    break;
                }
                case canvas::Event::PinSideToggled:
                {
                    result<PinRef> const ref = doc.adapter.pin_id_to_ref(ev.pin_from);
                    if (not ref)
                    {
                        break;
                    }
                    bool cur = false;
                    if (Node const* n = doc.graph.find_node(ref->node); n != nullptr)
                    {
                        if (Attribute const* a = n->find_attr(ref->attr); a != nullptr)
                        {
                            cur = a->flip_side;
                        }
                    }
                    doc.command_stack.push(
                        std::make_unique<SetPinFlipSideCommand>(ref->node, ref->attr, not cur),
                        doc.graph);
                    doc.dirty     = true;
                    dirty_rebuild = true;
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
                        doc.dirty      = true;
                        doc.lint_dirty = true;
                        dirty_rebuild  = true;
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
                        NodeId const id = NodeId(cn.v);
                        // Labels share the NodeId space; route them to
                        // DeleteLabelCommand or DeleteNodeCommand
                        // silently no-ops on label ids.
                        if (doc.graph.find_label(id) != nullptr)
                        {
                            doc.command_stack.push(std::make_unique<DeleteLabelCommand>(id), doc.graph);
                        }
                        else
                        {
                            doc.command_stack.push(std::make_unique<DeleteNodeCommand>(id), doc.graph);
                        }
                    }
                    doc.command_stack.close_group();
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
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
                        doc.dirty      = true;
                        doc.lint_dirty = true;
                        dirty_rebuild  = true;
                    }
                    doc.command_stack.close_group();
                    break;
                }
                case canvas::Event::DoubleClicked:
                {
                    NodeId const id = NodeId(ev.node.v);
                    if (id != invalid_node_id)
                    {
                        // Label takes priority over Node since labels
                        // share the NodeId space.
                        if (doc.graph.find_label(id) != nullptr)
                        {
                            doc.popup.editing_label     = id;
                            doc.popup.label_name_buf_id = invalid_label_id;
                        }
                        else if (doc.graph.find_node(id) != nullptr)
                        {
                            doc.popup.editing_node     = id;
                            doc.popup.node_name_buf_id = invalid_node_id;
                        }
                    }
                    else
                    {
                        // Hit-test annotations on empty canvas.
                        Point const p{ ev.pos.x, ev.pos.y };
                        for (auto const& a : doc.graph.annotations())
                        {
                            if (p.x >= a.pos.x and p.x < a.pos.x + a.size.x
                                and p.y >= a.pos.y and p.y < a.pos.y + a.size.y)
                            {
                                doc.popup.editing_annotation = a.id;
                                break;
                            }
                        }
                    }
                    break;
                }
                case canvas::Event::ExtraDragStarted:
                {
                    Point const p{ ev.pos.x, ev.pos.y };
                    for (auto const& a : doc.graph.annotations())
                    {
                        if (p.x >= a.pos.x and p.x < a.pos.x + a.size.x
                            and p.y >= a.pos.y and p.y < a.pos.y + a.size.y)
                        {
                            doc.popup.dragging_annotation          = a.id;
                            doc.popup.annotation_drag_start_pos    = a.pos;
                            doc.popup.annotation_drag_start_canvas = ev.pos;
                            break;
                        }
                    }
                    break;
                }
                case canvas::Event::ExtraDragMoved:
                {
                    if (doc.popup.dragging_annotation != invalid_annotation_id)
                    {
                        Annotation* a =
                            doc.graph.find_annotation_mut(doc.popup.dragging_annotation);
                        if (a != nullptr)
                        {
                            a->pos.x = doc.popup.annotation_drag_start_pos.x
                                     + (ev.pos.x - doc.popup.annotation_drag_start_canvas.x);
                            a->pos.y = doc.popup.annotation_drag_start_pos.y
                                     + (ev.pos.y - doc.popup.annotation_drag_start_canvas.y);
                        }
                    }
                    break;
                }
                case canvas::Event::ExtraDragEnded:
                {
                    if (doc.popup.dragging_annotation != invalid_annotation_id)
                    {
                        Annotation* a =
                            doc.graph.find_annotation_mut(doc.popup.dragging_annotation);
                        if (a != nullptr)
                        {
                            Point const final_pos{
                                doc.popup.annotation_drag_start_pos.x
                                    + (ev.pos.x - doc.popup.annotation_drag_start_canvas.x),
                                doc.popup.annotation_drag_start_pos.y
                                    + (ev.pos.y - doc.popup.annotation_drag_start_canvas.y),
                            };
                            // Restore the original position on the live
                            // graph, then apply the command so apply()
                            // moves it forward and revert() snaps back.
                            a->pos = doc.popup.annotation_drag_start_pos;
                            if (final_pos != doc.popup.annotation_drag_start_pos)
                            {
                                doc.command_stack.push(std::make_unique<SetAnnotationPosCommand>(
                            doc.popup.dragging_annotation, final_pos), doc.graph);
                                doc.dirty = true;
                            }
                        }
                        doc.popup.dragging_annotation = invalid_annotation_id;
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
