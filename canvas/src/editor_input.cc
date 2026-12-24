#include <algorithm>
#include <cmath>
#include <utility>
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
            else if (not pin_at(cursor_canvas).has_value())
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
            auto const pin_hit = pin_at(cursor_canvas);
            if (pin_hit.has_value())
            {
                pending_events_.push_back({ .kind = Event::PinSideToggled, .node = pin_hit->node_id,
                                            .pin_from = pin_hit->pin->id });
            }
        }

        if (hovered_ and ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        {
            auto const hit       = hit_test_node(nodes, cursor_canvas, layout_);
            auto const pin_hit   = pin_at(cursor_canvas);
            context_menu_node_   = hit.value_or(invalid_node_id);
            context_menu_pin_    = invalid_pin_id;
            if (pin_hit.has_value())
            {
                context_menu_pin_ = pin_hit->pin->id;
            }
            context_menu_canvas_ = cursor_canvas;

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
            pending_events_.push_back({ .kind = Event::DoubleClicked, .node = hit.value_or(invalid_node_id),
                                        .pos = cursor_canvas });
        }

        // Mouse-down dispatch: pin > node > empty.
        if (hovered_ and not left_double_clicked
            and ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            bool const shift   = ImGui::GetIO().KeyShift;
            auto const pin_hit = pin_at(cursor_canvas);

            if (pin_hit.has_value())
            {
                connecting_               = true;
                connect_from_pin_id_      = pin_hit->pin->id;
                connect_from_kind_        = pin_hit->kind;
                connect_from_node_id_     = pin_hit->node_id;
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

                    dragging_nodes_      = true;
                    drag_start_canvas_   = cursor_canvas;
                    drag_delta_          = ImVec2{ 0.0f, 0.0f };
                    drag_lead_start_pos_ = std::ranges::find(nodes, *node_hit, &Node::id)->pos;
                    drag_start_positions_.clear();
                    for (NodeId const id : selection_.ids())
                    {
                        auto const n = std::ranges::find(nodes, id, &Node::id);
                        if (n != nodes.end())
                        {
                            drag_start_positions_.emplace_back(id, n->pos);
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
                        pending_events_.push_back({ .kind = Event::ExtraDragStarted, .pos = cursor_canvas });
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
        if (not extra_dragging_)
        {
            return;
        }
        if (cursor_canvas.x != extra_drag_last_canvas_.x or cursor_canvas.y != extra_drag_last_canvas_.y)
        {
            extra_drag_last_canvas_ = cursor_canvas;
            pending_events_.push_back({ .kind = Event::ExtraDragMoved, .pos = cursor_canvas });
        }
        // Not IsMouseReleased(): the release is missed when the canvas was not drawn on its frame.
        if (not ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            extra_dragging_ = false;
            pending_events_.push_back({ .kind = Event::ExtraDragEnded, .pos = cursor_canvas });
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
                        pending_events_.push_back({ .kind = Event::NodeMoved, .node = entry.first,
                                                    .pos = ImVec2{ entry.second.x + drag_delta_.x,
                                                                   entry.second.y + drag_delta_.y } });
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
            auto const  hits    = cull_visible(nodes, box, layout_);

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

    Connect Editor::check_drop(Pin const& source, PinHit const& target) const
    {
        if (target.node_id == connect_from_node_id_)
        {
            return Connect::SameNode;
        }
        if (target.kind == connect_from_kind_)
        {
            return Connect::KindMismatch;
        }
        if (connect_from_kind_ == PinKind::Output)
        {
            return source_.can_connect(source, *target.pin);
        }
        return source_.can_connect(*target.pin, source);
    }

    void Editor::drop_link(ImVec2 const& cursor_canvas)
    {
        if (not connecting_ or ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            return;
        }
        connecting_ = false;
        // The release was missed (canvas not drawn on its frame): drop the ghost link silently.
        if (not ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            return;
        }
        auto const source = pin_index_.find(connect_from_pin_id_);
        auto const target = hit_test_pin(source_.nodes(), cursor_canvas, layout_, pin_hit_radius());
        if (source == pin_index_.end() or not target.has_value()
            or check_drop(*source->second.pin, *target) != Connect::Allow)
        {
            return;
        }
        PinId from = connect_from_pin_id_;
        PinId to   = target->pin->id;
        if (connect_from_kind_ == PinKind::Input)
        {
            std::swap(from, to);
        }
        pending_events_.push_back({ .kind = Event::LinkCreated, .pin_from = from, .pin_to = to });
    }
}
