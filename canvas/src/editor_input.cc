#include <algorithm>
#include <cmath>
#include <vector>

#include <imgui.h>

#include "piper/canvas/aabb.h"
#include "piper/canvas/editor.h"
#include "piper/canvas/event.h"
#include "piper/canvas/hit_test.h"

namespace piper::canvas
{
    void Editor::update_hover(ImVec2 const& cursor_canvas)
    {
        auto const& nodes = source_.nodes();
        last_hovered_node_ = NodeId{};
        last_hovered_link_ = invalid_link_id;
        if (hovered_)
        {
            auto const hit = hit_test_node(nodes, cursor_canvas, layout_);
            if (hit.has_value())
            {
                last_hovered_node_ = *hit;
            }
            else if (not hit_test_pin(nodes, cursor_canvas, layout_, pin_hit_radius()).has_value())
            {
                last_hovered_link_ = hit_test_link_at(ImGui::GetIO().MousePos, 8.0f).value_or(invalid_link_id);
            }
        }
    }

    void Editor::click_pin_or_menu(ImVec2 const& cursor_canvas)
    {
        auto const& nodes = source_.nodes();
        ImGuiIO const& io = ImGui::GetIO();
        // Middle-click (press+release without a pan drag) on a pin
        // flips which side it renders on -- handy for routing feedback
        // links. Middle-drag stays panning.
        if (hovered_ and ImGui::IsMouseReleased(ImGuiMouseButton_Middle)
            and io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Middle] < 25.0f)
        {
            auto const pin_hit = hit_test_pin(nodes, cursor_canvas, layout_,
                                              pin_hit_radius());
            if (pin_hit.has_value())
            {
                EventPayload ev{};
                ev.kind     = Event::PinSideToggled;
                ev.node     = pin_hit->node_id;
                ev.pin_from = pin_hit->pin->id;
                pending_events_.push_back(ev);
            }
        }

        if (hovered_ and ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        {
            auto const hit       = hit_test_node(nodes, cursor_canvas, layout_);
            auto const pin_hit   = hit_test_pin(nodes, cursor_canvas, layout_,
                                                pin_hit_radius());
            context_menu_node_   = hit.value_or(invalid_node_id);
            context_menu_pin_    = invalid_pin_id;
            if (pin_hit.has_value())
            {
                context_menu_pin_ = pin_hit->pin->id;
            }
            context_menu_canvas_ = cursor_canvas;

            EventPayload ev{};
            ev.kind = Event::ContextMenuRequested;
            ev.node = context_menu_node_;
            ev.pos  = cursor_canvas;
            pending_events_.push_back(ev);

            ImGui::OpenPopup("##canvas_ctx");
        }
    }

    bool Editor::press_left(ImVec2 const& cursor_canvas)
    {
        auto const& nodes = source_.nodes();
        ImGuiIO const& io = ImGui::GetIO();
        bool selection_changed = false;

        // Double-click: surface to host (covers nodes, labels, and
        // empty-canvas hits — host inspects the id and may hit-test
        // its own extras like annotations). ImGui fires both
        // IsMouseClicked and IsMouseDoubleClicked on the second click
        // of a pair, so we shortcut the regular click path below.
        bool const left_double_clicked =
            hovered_ and ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        if (left_double_clicked)
        {
            auto const hit = hit_test_node(nodes, cursor_canvas, layout_);
            EventPayload ev{};
            ev.kind = Event::DoubleClicked;
            ev.node = hit.value_or(invalid_node_id);
            ev.pos  = cursor_canvas;
            pending_events_.push_back(ev);
        }

        // Mouse-down dispatch: pin > node > empty.
        if (hovered_ and not left_double_clicked
            and ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            bool const shift   = ImGui::GetIO().KeyShift;
            float const r_hit  = pin_hit_radius();
            auto const  pin_at = hit_test_pin(nodes, cursor_canvas, layout_, r_hit);

            if (pin_at.has_value())
            {
                connecting_               = true;
                connect_from_pin_id_      = pin_at->pin->id;
                connect_from_kind_        = pin_at->kind;
                connect_from_node_id_     = pin_at->node_id;
                pending_reduce_to_single_ = false;
                selected_link_            = invalid_link_id;
            }
            else
            {
                auto const node_hit = hit_test_node(nodes, cursor_canvas, layout_);
                if (node_hit.has_value())
                {
                    selected_link_ = invalid_link_id;
                    if (shift)
                    {
                        if (selection_.toggle(*node_hit))
                        {
                            selection_changed = true;
                        }
                    }
                    else if (not selection_.contains(*node_hit))
                    {
                        NodeId const single[1] = { *node_hit };
                        if (selection_.set(single))
                        {
                            selection_changed = true;
                        }
                    }
                    else
                    {
                        pending_reduce_to_single_ = true;
                        pending_reduce_node_      = *node_hit;
                    }

                    drag_lead_start_pos_ = ImVec2{ 0.0f, 0.0f };
                    bool lead_found      = false;
                    for (auto const& n : nodes)
                    {
                        if (n.id == *node_hit)
                        {
                            drag_lead_start_pos_ = n.pos;
                            lead_found           = true;
                            break;
                        }
                    }
                    // hit_test_node just returned this id, so missing
                    // it from `nodes` means the host's mirror is out
                    // of sync. Skip the drag setup rather than anchor
                    // the snap at the canvas origin.
                    if (lead_found)
                    {
                    dragging_nodes_     = true;
                    drag_start_canvas_  = cursor_canvas;
                    drag_delta_         = ImVec2{ 0.0f, 0.0f };
                    drag_start_positions_.clear();
                    drag_start_positions_.reserve(selection_.size());
                    for (NodeId const id : selection_.ids())
                    {
                        for (auto const& n : nodes)
                        {
                            if (n.id == id)
                            {
                                drag_start_positions_.emplace_back(id, n.pos);
                                break;
                            }
                        }
                    }
                    }
                }
                else
                {
                    result<LinkId> const link_hit = hit_test_link_at(io.MousePos, 8.0f);
                    if (link_hit)
                    {
                        if (links_selectable_)
                        {
                            selected_link_ = *link_hit;
                            if (selection_.clear())
                            {
                                selection_changed = true;
                            }
                        }
                    }
                    else if (extra_hit_test_ and extra_hit_test_(cursor_canvas))
                    {
                        // Host owns this drag (e.g. annotation). Suppress
                        // box-select for the duration; emit lifecycle
                        // events the host translates into entity moves.
                        selected_link_            = invalid_link_id;
                        extra_dragging_           = true;
                        extra_drag_last_canvas_   = cursor_canvas;
                        pending_reduce_to_single_ = false;
                        if (not shift and selection_.clear())
                        {
                            selection_changed = true;
                        }
                        EventPayload ev{};
                        ev.kind = Event::ExtraDragStarted;
                        ev.pos  = cursor_canvas;
                        pending_events_.push_back(ev);
                    }
                    else
                    {
                        selected_link_            = invalid_link_id;
                        box_selecting_            = true;
                        box_select_additive_      = shift;
                        box_start_canvas_         = cursor_canvas;
                        box_current_canvas_       = cursor_canvas;
                        pending_reduce_to_single_ = false;
                        box_select_base_.assign(selection_.ids().begin(), selection_.ids().end());
                        if (not shift and selection_.clear())
                        {
                            selection_changed = true;
                        }
                    }
                }
            }
        }
        return selection_changed;
    }

    void Editor::drag_extra(ImVec2 const& cursor_canvas)
    {
        if (extra_dragging_)
        {
            // Defensive: if the button has been released but we never
            // saw the IsMouseReleased frame (canvas wasn't drawn,
            // drag escaped the window), synthesize a single Ended
            // event so we don't re-emit Moved forever next visit.
            // Skip when IsMouseReleased is firing this frame -- that
            // is the normal release and the regular branch handles
            // it.
            if (not ImGui::IsMouseDown(ImGuiMouseButton_Left)
                and not ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                extra_dragging_ = false;
                EventPayload ev{};
                ev.kind = Event::ExtraDragEnded;
                ev.pos  = cursor_canvas;
                pending_events_.push_back(ev);
            }
            else
            {
                if (cursor_canvas.x != extra_drag_last_canvas_.x
                    or cursor_canvas.y != extra_drag_last_canvas_.y)
                {
                    extra_drag_last_canvas_ = cursor_canvas;
                    EventPayload ev{};
                    ev.kind = Event::ExtraDragMoved;
                    ev.pos  = cursor_canvas;
                    pending_events_.push_back(ev);
                }
                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                {
                    extra_dragging_ = false;
                    EventPayload ev{};
                    ev.kind = Event::ExtraDragEnded;
                    ev.pos  = cursor_canvas;
                    pending_events_.push_back(ev);
                }
            }
        }
    }

    bool Editor::drag_nodes(ImVec2 const& cursor_canvas)
    {
        bool selection_changed = false;
        if (dragging_nodes_
            and not ImGui::IsMouseDown(ImGuiMouseButton_Left)
            and not ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            // Defensive: button is up AND this isn't the release frame
            // -- the release event must have been missed (canvas not
            // drawn, drag escaped the window). Abort silently so the
            // drag doesn't stay live across frames. The release-frame
            // path handles the normal case below.
            dragging_nodes_           = false;
            pending_reduce_to_single_ = false;
            drag_start_positions_.clear();
            drag_delta_               = ImVec2{ 0.0f, 0.0f };
        }

        if (dragging_nodes_)
        {
            ImVec2 const raw_delta{
                cursor_canvas.x - drag_start_canvas_.x,
                cursor_canvas.y - drag_start_canvas_.y,
            };
            drag_delta_ = raw_delta;
            float const screen_dx    = raw_delta.x * transform_.zoom;
            float const screen_dy    = raw_delta.y * transform_.zoom;
            bool const  moved_enough = screen_dx * screen_dx + screen_dy * screen_dy > 16.0f;

            // Snap the lead node's final position to the absolute
            // grid (round((lead_start + raw_delta) / g)). The other
            // selected nodes inherit the same delta so the cluster
            // shifts as one and the lead lands on grid regardless of
            // its starting offset.
            if (moved_enough and style_.snap_to_grid and style_.grid_spacing > 0.0f)
            {
                float const g = style_.grid_spacing;
                ImVec2 const naive_final{
                    drag_lead_start_pos_.x + raw_delta.x,
                    drag_lead_start_pos_.y + raw_delta.y,
                };
                ImVec2 const snapped_final{
                    std::round(naive_final.x / g) * g,
                    std::round(naive_final.y / g) * g,
                };
                drag_delta_ = ImVec2{
                    snapped_final.x - drag_lead_start_pos_.x,
                    snapped_final.y - drag_lead_start_pos_.y,
                };
            }

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                if (moved_enough and (drag_delta_.x != 0.0f or drag_delta_.y != 0.0f))
                {
                    for (auto const& entry : drag_start_positions_)
                    {
                        EventPayload ev{};
                        ev.kind = Event::NodeMoved;
                        ev.node = entry.first;
                        ev.pos  = ImVec2{ entry.second.x + drag_delta_.x,
                                          entry.second.y + drag_delta_.y };
                        pending_events_.push_back(ev);
                    }
                }
                else if (pending_reduce_to_single_)
                {
                    NodeId const single[1] = { pending_reduce_node_ };
                    if (selection_.set(single))
                    {
                        selection_changed = true;
                    }
                }

                dragging_nodes_           = false;
                pending_reduce_to_single_ = false;
                drag_start_positions_.clear();
                drag_delta_               = ImVec2{ 0.0f, 0.0f };
            }
        }
        return selection_changed;
    }

    bool Editor::drag_box(ImVec2 const& cursor_canvas)
    {
        auto const& nodes = source_.nodes();
        bool selection_changed = false;
        // The release happened while the canvas was not drawn.
        if (box_selecting_
            and not ImGui::IsMouseDown(ImGuiMouseButton_Left)
            and not ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            box_selecting_ = false;
            box_select_base_.clear();
        }
        if (box_selecting_)
        {
            box_current_canvas_ = cursor_canvas;
            Aabb const  box     = make_aabb(box_start_canvas_, box_current_canvas_);
            auto const  hits    = nodes_in_box(nodes, box, layout_);

            std::vector<NodeId> next;
            next.reserve(box_select_base_.size() + hits.size());
            if (box_select_additive_)
            {
                next = box_select_base_;
            }
            for (auto idx : hits)
            {
                NodeId const id = nodes[idx].id;
                if (std::find(next.begin(), next.end(), id) == next.end())
                {
                    next.push_back(id);
                }
            }
            if (selection_.set(next))
            {
                selection_changed = true;
            }

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                box_selecting_ = false;
                box_select_base_.clear();
            }
        }
        return selection_changed;
    }

    void Editor::drop_link(ImVec2 const& cursor_canvas)
    {
        auto const& nodes = source_.nodes();
        // Defensive: button is up AND this isn't the release frame --
        // the release event must have been missed; drop the ghost
        // link silently. The normal connect-release block below
        // handles the standard case.
        if (connecting_
            and not ImGui::IsMouseDown(ImGuiMouseButton_Left)
            and not ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            connecting_ = false;
        }

        // Connect-release: emits LinkCreated when the user drops the
        // ghost link on a compatible pin. Re-evaluates can_connect at
        // release time to match the user-visible ghost color.
        if (connecting_ and ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            auto const src_it = pin_index_.find(connect_from_pin_id_);
            if (src_it != pin_index_.end())
            {
                Pin const& src_pin = *src_it->second.pin;
                float const r_hit  = pin_hit_radius();
                auto const  target = hit_test_pin(nodes, cursor_canvas, layout_, r_hit);

                if (target.has_value()
                    and target->pin->id  != connect_from_pin_id_
                    and target->node_id  != connect_from_node_id_
                    and target->kind     != connect_from_kind_)
                {
                    Pin const& tgt_pin = *target->pin;
                    Connect status = Connect::Allow;
                    if (connect_from_kind_ == PinKind::Output)
                    {
                        status = source_.can_connect(src_pin, tgt_pin);
                    }
                    else
                    {
                        status = source_.can_connect(tgt_pin, src_pin);
                    }
                    if (status == Connect::Allow)
                    {
                        EventPayload ev{};
                        ev.kind = Event::LinkCreated;
                        if (connect_from_kind_ == PinKind::Output)
                        {
                            ev.pin_from = connect_from_pin_id_;
                            ev.pin_to   = target->pin->id;
                        }
                        else
                        {
                            ev.pin_from = target->pin->id;
                            ev.pin_to   = connect_from_pin_id_;
                        }
                        pending_events_.push_back(ev);
                    }
                }
            }
            connecting_ = false;
        }
    }
}
