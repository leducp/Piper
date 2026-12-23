#include <algorithm>
#include <cmath>
#include <span>

#include <imgui.h>

#include "piper/canvas/aabb.h"
#include "piper/canvas/cull.h"
#include "piper/canvas/editor.h"
#include "piper/canvas/event.h"
#include "piper/canvas/hit_test.h"

namespace piper::canvas
{
    constexpr float zoom_min  = 0.1f;
    constexpr float zoom_max  = 10.0f;
    constexpr float zoom_step = 1.1f;

    Editor::Editor(Graph& source)
        : source_(source)
    {
    }

    float Editor::pin_hit_radius() const
    {
        // Use whichever is bigger in canvas units: 2 x the visible
        // pin radius, or 12 screen px translated back through the
        // current zoom. The screen-px floor keeps the hit area large
        // enough to click comfortably even at 0.3x zoom.
        float const r_canvas = style_.pin_radius * 2.0f;
        if (transform_.zoom <= 0.0f)
        {
            return r_canvas;
        }
        float const r_floor = 12.0f / transform_.zoom;
        if (r_floor > r_canvas)
        {
            return r_floor;
        }
        return r_canvas;
    }

    result<PinHit> Editor::pin_at(ImVec2 const& cursor_canvas) const
    {
        float radius = pin_hit_radius();
        if (hit_test_node(source_.nodes(), cursor_canvas, layout_).has_value())
        {
            radius = std::min(radius, style_.pin_radius * 2.0f);
        }
        return hit_test_pin(source_.nodes(), cursor_canvas, layout_, radius);
    }

    result<ImVec2> Editor::pin_screen_pos(PinId id) const
    {
        auto const it = pin_index_.find(id);
        if (it == pin_index_.end())
        {
            return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
        }
        return transform_.to_screen(it->second.center, last_origin_);
    }

    result<BezierPoints> Editor::link_curve(Link const& link) const
    {
        result<ImVec2> const a = pin_screen_pos(link.from);
        if (not a.has_value())
        {
            return std::unexpected(a.error());
        }
        result<ImVec2> const b = pin_screen_pos(link.to);
        if (not b.has_value())
        {
            return std::unexpected(b.error());
        }
        return link_bezier(*a, *b, style_.link_bezier_strength * transform_.zoom);
    }

    PinId Editor::dragged_output() const
    {
        if (not connecting_ or connect_from_kind_ != PinKind::Output)
        {
            return invalid_pin_id;
        }
        return connect_from_pin_id_;
    }

    void Editor::set_links_selectable(bool on)
    {
        links_selectable_ = on;
        if (not on)
        {
            selected_link_ = invalid_link_id;
        }
    }

    result<LinkId> Editor::hit_test_link_at(ImVec2 mouse_screen, float tolerance) const
    {
        result<LinkId> best = std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
        float best_d2 = tolerance * tolerance;
        for (auto const& link : source_.links())
        {
            result<BezierPoints> const bez = link_curve(link);
            if (not bez.has_value())
            {
                continue;
            }
            float const d2 = bezier_distance_sq(*bez, mouse_screen);
            if (d2 < best_d2)
            {
                best_d2 = d2;
                best    = link.id;
            }
        }
        return best;
    }

    void Editor::draw(ImVec2 const& size)
    {
        ImVec2 const origin{ImGui::GetCursorScreenPos()};
        last_origin_ = origin;
        last_size_   = size;
        drop_dead_selection();

        if (pending_fit_)
        {
            pending_fit_ = false;
            zoom_to_fit(pending_fit_ids_, pending_fit_max_zoom_);
            pending_fit_ids_.clear();
            pending_fit_max_zoom_.reset();
        }
        ImVec2 const br{ origin.x + size.x, origin.y + size.y };

        ImGuiIO const& io            = ImGui::GetIO();
        ImVec2 const   cursor_canvas = transform_.to_canvas(io.MousePos, origin);

        // ----- Render pass -----
        // Uses state set by the previous frame's input pass; widgets
        // submitted in body_renderer below are submitted *before* the
        // canvas InvisibleButton, so they win clicks. Drag/connect
        // visuals lag input by one frame (~17ms at 60fps).

        ImDrawList* draw_list = ImGui::GetWindowDrawList();
        draw_list->AddRectFilled(origin, br, style_.canvas_bg);
        draw_list->PushClipRect(origin, br, true);

        ImVec2 const canvas_min = transform_.to_canvas(origin, origin);
        ImVec2 const canvas_max = transform_.to_canvas(br, origin);
        draw_grid(draw_list, origin, canvas_min, canvas_max);

        if (background_renderer_)
        {
            background_renderer_(draw_list, origin, size,
                                 transform_.zoom, transform_.pan);
        }

        index_pins();
        draw_links(draw_list, origin, br);
        draw_nodes(draw_list, origin, Aabb{ canvas_min, canvas_max });
        draw_ghost_link(draw_list, origin, cursor_canvas);

        if (box_selecting_)
        {
            Aabb const   box  = make_aabb(box_start_canvas_, box_current_canvas_);
            ImVec2 const tl   = transform_.to_screen(box.min, origin);
            ImVec2 const br_s = transform_.to_screen(box.max, origin);
            draw_list->AddRectFilled(tl, br_s, style_.selection_box);
            draw_list->AddRect(tl, br_s, style_.node_outline_selected);
        }

        draw_list->PopClipRect();

        // ----- Input pass -----
        // InvisibleButton submitted last so widgets above win the
        // active id when they overlap. State updated here is consumed
        // by the next frame's render.

        ImGui::SetCursorScreenPos(origin);
        ImGui::InvisibleButton("##canvas", size,
            ImGuiButtonFlags_MouseButtonLeft   |
            ImGuiButtonFlags_MouseButtonRight  |
            ImGuiButtonFlags_MouseButtonMiddle);
        hovered_ = ImGui::IsItemHovered();

        pan_and_zoom(origin);
        update_hover(cursor_canvas);
        click_pin_or_menu(cursor_canvas);

        bool selection_changed = press_left(cursor_canvas);
        drag_extra(cursor_canvas);
        if (drag_nodes(cursor_canvas))
        {
            selection_changed = true;
        }
        if (drag_box(cursor_canvas))
        {
            selection_changed = true;
        }
        drop_link(cursor_canvas);

        if (context_menu_ and ImGui::BeginPopup("##canvas_ctx"))
        {
            context_menu_(context_menu_node_, context_menu_canvas_);
            ImGui::EndPopup();
        }

        if (selection_changed)
        {
            EventPayload ev{};
            ev.kind      = Event::SelectionChanged;
            {
                    auto const ids = selection_.ids();
                    ev.selection.assign(ids.begin(), ids.end());
                }
            pending_events_.push_back(ev);
        }
    }

    void Editor::drop_dead_selection()
    {
        std::vector<NodeId> alive{ selection_.ids().begin(), selection_.ids().end() };
        std::erase_if(alive, [&](NodeId id)
        {
            return std::ranges::find(source_.nodes(), id, &Node::id) == source_.nodes().end();
        });
        if (alive.size() != selection_.size())
        {
            set_selection(alive);
        }
        if (std::ranges::find(source_.links(), selected_link_, &Link::id) == source_.links().end())
        {
            selected_link_ = invalid_link_id;
        }
    }

    std::span<EventPayload const> Editor::consume_events()
    {
        drained_events_.clear();
        pending_events_.swap(drained_events_);
        return drained_events_;
    }

    void Editor::request(Event kind)
    {
        EventPayload ev{};
        ev.kind = kind;
        ev.selection.assign(selection_.ids().begin(), selection_.ids().end());
        ImVec2 at{ last_origin_.x + last_size_.x * 0.5f, last_origin_.y + last_size_.y * 0.5f };
        if (hovered_)
        {
            at = ImGui::GetIO().MousePos;
        }
        ev.pos = transform_.to_canvas(at, last_origin_);
        pending_events_.push_back(ev);
    }

    void Editor::delete_selection()
    {
        EventPayload ev{};
        if (selected_link_ != invalid_link_id)
        {
            ev.kind = Event::LinkDeleted;
            ev.link = selected_link_;
            pending_events_.push_back(ev);
            selected_link_ = invalid_link_id;
            return;
        }
        ev.kind = Event::NodeDeleted;
        for (NodeId const id : selection_.ids())
        {
            ev.node = id;
            pending_events_.push_back(ev);
        }
        set_selection({});
    }

    void Editor::pan_and_zoom(ImVec2 const& origin)
    {
        ImGuiIO const& io = ImGui::GetIO();
        if (hovered_ and ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f))
        {
            ImVec2 const delta = io.MouseDelta;
            transform_.pan.x -= delta.x / transform_.zoom;
            transform_.pan.y -= delta.y / transform_.zoom;
        }

        float const wheel = io.MouseWheel;
        if (hovered_ and wheel != 0.0f)
        {
            ImVec2 const canvas_before = transform_.to_canvas(io.MousePos, origin);
            float  const factor        = std::pow(zoom_step, wheel);
            transform_.zoom = std::clamp(transform_.zoom * factor, zoom_min, zoom_max);
            ImVec2 const canvas_after  = transform_.to_canvas(io.MousePos, origin);
            transform_.pan.x += canvas_before.x - canvas_after.x;
            transform_.pan.y += canvas_before.y - canvas_after.y;
        }
    }

    void Editor::request_fit(std::span<NodeId const> ids, std::optional<float> max_zoom)
    {
        pending_fit_ = true;
        pending_fit_ids_.assign(ids.begin(), ids.end());
        pending_fit_max_zoom_ = max_zoom;
    }

    void Editor::zoom_to_fit(std::span<NodeId const> ids, std::optional<float> max_zoom)
    {
        if (last_size_.x <= 0.0f or last_size_.y <= 0.0f)
        {
            return;
        }
        auto const& nodes = source_.nodes();
        if (nodes.empty())
        {
            return;
        }

        bool have_aabb = false;
        Aabb merged{};
        for (auto const& n : nodes)
        {
            bool fit_this = ids.empty();
            if (not fit_this)
            {
                for (NodeId const id : ids)
                {
                    if (id == n.id) { fit_this = true; break; }
                }
            }
            if (not fit_this) { continue; }
            Aabb const a = node_aabb(n, layout_);
            if (not have_aabb)
            {
                merged    = a;
                have_aabb = true;
            }
            else
            {
                merged.min.x = std::min(merged.min.x, a.min.x);
                merged.min.y = std::min(merged.min.y, a.min.y);
                merged.max.x = std::max(merged.max.x, a.max.x);
                merged.max.y = std::max(merged.max.y, a.max.y);
            }
        }
        if (not have_aabb)
        {
            return;
        }

        float const w = std::max(merged.max.x - merged.min.x, 1.0f);
        float const h = std::max(merged.max.y - merged.min.y, 1.0f);
        constexpr float margin = 0.10f;
        float const target_w = last_size_.x * (1.0f - 2.0f * margin);
        float const target_h = last_size_.y * (1.0f - 2.0f * margin);
        float zoom = std::min(target_w / w, target_h / h);
        float upper = zoom_max;
        if (max_zoom.has_value())
        {
            upper = std::clamp(*max_zoom, zoom_min, zoom_max);
        }
        zoom = std::clamp(zoom, zoom_min, upper);
        transform_.zoom = zoom;
        ImVec2 const center{
            (merged.min.x + merged.max.x) * 0.5f,
            (merged.min.y + merged.max.y) * 0.5f,
        };
        transform_.pan.x = center.x - (last_size_.x * 0.5f) / zoom;
        transform_.pan.y = center.y - (last_size_.y * 0.5f) / zoom;
    }

    void Editor::center_on(ImVec2 const& canvas_pos)
    {
        if (transform_.zoom <= 0.0f or last_size_.x <= 0.0f or last_size_.y <= 0.0f)
        {
            return;
        }
        transform_.pan.x = canvas_pos.x - (last_size_.x * 0.5f) / transform_.zoom;
        transform_.pan.y = canvas_pos.y - (last_size_.y * 0.5f) / transform_.zoom;
    }

    void Editor::zoom_around(ImVec2 const& canvas_pos, float steps)
    {
        if (transform_.zoom <= 0.0f or last_size_.x <= 0.0f or last_size_.y <= 0.0f)
        {
            return;
        }
        ImVec2 const screen = transform_.to_screen(canvas_pos, last_origin_);
        transform_.zoom = std::clamp(transform_.zoom * std::pow(zoom_step, steps), zoom_min, zoom_max);
        ImVec2 const after = transform_.to_canvas(screen, last_origin_);
        transform_.pan.x += canvas_pos.x - after.x;
        transform_.pan.y += canvas_pos.y - after.y;
    }

    void Editor::center_on(NodeId id)
    {
        if (transform_.zoom <= 0.0f or last_size_.x <= 0.0f or last_size_.y <= 0.0f)
        {
            return;
        }
        for (auto const& n : source_.nodes())
        {
            if (n.id != id)
            {
                continue;
            }
            Aabb const   aabb = node_aabb(n, layout_);
            ImVec2 const node_center{
                (aabb.min.x + aabb.max.x) * 0.5f,
                (aabb.min.y + aabb.max.y) * 0.5f,
            };
            // Pan is the canvas-space top-left of the viewport, so
            // putting `node_center` at the screen-space middle is:
            //   pan = node_center - viewport_size_canvas / 2.
            transform_.pan.x = node_center.x - (last_size_.x * 0.5f) / transform_.zoom;
            transform_.pan.y = node_center.y - (last_size_.y * 0.5f) / transform_.zoom;
            return;
        }
    }

    void Editor::set_selection(std::span<NodeId const> ids)
    {
        selected_link_ = invalid_link_id;
        if (selection_.set(ids))
        {
            EventPayload ev{};
            ev.kind      = Event::SelectionChanged;
            {
                    auto const ids = selection_.ids();
                    ev.selection.assign(ids.begin(), ids.end());
                }
            pending_events_.push_back(ev);
        }
    }

    void Editor::select_link(LinkId id)
    {
        set_selection({});
        selected_link_ = id;
    }

    ImVec2 Editor::screen_to_canvas(ImVec2 const& screen) const
    {
        return transform_.to_canvas(screen, last_origin_);
    }

    ImVec2 Editor::canvas_to_screen(ImVec2 const& canvas) const
    {
        return transform_.to_screen(canvas, last_origin_);
    }
}
