#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdint.h>

#include <imgui.h>

#include "piper/canvas/aabb.h"
#include "piper/canvas/cull.h"
#include "piper/canvas/editor.h"
#include "piper/canvas/hit_test.h"

namespace piper::canvas
{
    // Dark on light fills, white on dark ones.
    ImU32 ink_on(ImU32 fill)
    {
        uint32_t const r = (fill >> IM_COL32_R_SHIFT) & 0xFFu;
        uint32_t const g = (fill >> IM_COL32_G_SHIFT) & 0xFFu;
        uint32_t const b = (fill >> IM_COL32_B_SHIFT) & 0xFFu;
        if (299u * r + 587u * g + 114u * b > 150000u)
        {
            return IM_COL32(0x10, 0x12, 0x15, 0xFF);
        }
        return IM_COL32_WHITE;
    }

    void draw_label_pentagon(ImDrawList* draw_list,
                              Node const& node,
                              Style const& style,
                              ImVec2 const& top_left,
                              ImVec2 const& bot_right,
                              float zoom,
                              bool selected)
    {
        // Pentagon: rectangle on the pin side, triangular nub on the
        // abstraction side. Pin side faces the canvas (where the wire
        // attaches); abstraction side carries the chevron tip.
        float const tip_extent =
            (bot_right.y - top_left.y) * 0.5f;  // half-height-deep nub
        float const mid_y = (top_left.y + bot_right.y) * 0.5f;

        ImVec2 pts[5];
        if (node.shape == Shape::LabelIn)
        {
            // pin on left flat edge, tip protrudes to the right
            float const flat_right = bot_right.x - tip_extent;
            pts[0] = ImVec2{ top_left.x,  top_left.y  };
            pts[1] = ImVec2{ flat_right,  top_left.y  };
            pts[2] = ImVec2{ bot_right.x, mid_y       };
            pts[3] = ImVec2{ flat_right,  bot_right.y };
            pts[4] = ImVec2{ top_left.x,  bot_right.y };
        }
        else
        {
            // tip on left, pin on right flat edge
            float const flat_left = top_left.x + tip_extent;
            pts[0] = ImVec2{ flat_left,   top_left.y  };
            pts[1] = ImVec2{ bot_right.x, top_left.y  };
            pts[2] = ImVec2{ bot_right.x, bot_right.y };
            pts[3] = ImVec2{ flat_left,   bot_right.y };
            pts[4] = ImVec2{ top_left.x,  mid_y       };
        }

        ImU32 const fill = node.header_color;
        draw_list->AddConvexPolyFilled(pts, 5, fill);

        ImU32 outline_color     = style.node_outline;
        float outline_thickness = 1.0f;
        if (selected)
        {
            outline_color     = style.node_outline_selected;
            outline_thickness = 2.0f;
        }
        draw_list->AddPolyline(pts, 5, outline_color,
                               ImDrawFlags_Closed, outline_thickness);

        if (not node.title.empty())
        {
            ImFont* const font      = ImGui::GetFont();
            float   const font_size = ImGui::GetFontSize() * zoom;
            // Shift the title past the chevron tip on LabelOut so it
            // doesn't bleed into the triangular cut-out.
            float text_left = top_left.x + style.node_padding.x * zoom;
            if (node.shape == Shape::LabelOut)
            {
                text_left += tip_extent;
            }
            ImVec2 const title_pos{ text_left,
                                     top_left.y + style.node_padding.y * zoom };
            draw_list->AddText(font, font_size, title_pos, ink_on(fill),
                               node.title.data(),
                               node.title.data() + node.title.size());
        }
    }

    void draw_node_body(ImDrawList* draw_list,
                        Node const& node,
                        Style const& style,
                        LayoutMetrics const& metrics,
                        Transform const& transform,
                        ImVec2 const& origin,
                        ImVec2 const& canvas_offset,
                        bool selected)
    {
        Aabb local = node_aabb(node, metrics);
        local.min.x += canvas_offset.x;
        local.min.y += canvas_offset.y;
        local.max.x += canvas_offset.x;
        local.max.y += canvas_offset.y;
        ImVec2 const top_left  = transform.to_screen(local.min, origin);
        ImVec2 const bot_right = transform.to_screen(local.max, origin);

        if (node.shape != Shape::Rect)
        {
            draw_label_pentagon(draw_list, node, style,
                                top_left, bot_right, transform.zoom, selected);
            return;
        }

        float const header_h_screen = metrics.header_height * transform.zoom;
        ImVec2 const header_br{ bot_right.x, top_left.y + header_h_screen };

        ImU32 const body_color = ImGui::GetColorU32(node.body_color, node.body_alpha);

        draw_list->AddRectFilled(top_left, bot_right, body_color, style.node_rounding);
        if (node.header_bands.empty())
        {
            draw_list->AddRectFilled(top_left, header_br, node.header_color,
                                     style.node_rounding, ImDrawFlags_RoundCornersTop);
        }
        else
        {
            std::size_t const n_bands = node.header_bands.size();
            float const band_w = (header_br.x - top_left.x) / float(n_bands);
            for (std::size_t b = 0; b < n_bands; ++b)
            {
                float const x0 = top_left.x + band_w * float(b);
                float       x1 = x0 + band_w;
                if (b + 1 == n_bands)
                {
                    x1 = header_br.x;   // avoid sub-pixel gap at the edge
                }
                ImDrawFlags flags = ImDrawFlags_None;
                if (b == 0)
                {
                    flags |= ImDrawFlags_RoundCornersTopLeft;
                }
                if (b + 1 == n_bands)
                {
                    flags |= ImDrawFlags_RoundCornersTopRight;
                }
                draw_list->AddRectFilled(ImVec2{ x0, top_left.y },
                                         ImVec2{ x1, header_br.y },
                                         node.header_bands[b],
                                         style.node_rounding, flags);
            }
        }

        std::size_t const pin_rows  = std::max(node.inputs.size(), node.outputs.size());
        float const       row_h     = metrics.pin_row_height * transform.zoom;
        ImU32 const       row_alt   = ImGui::GetColorU32(style.node_row_alt, node.body_alpha);
        for (std::size_t r = 0; r < pin_rows; ++r)
        {
            if (r % 2 != 1)
            {
                continue;
            }
            float const  y_top = header_br.y + float(r) * row_h;
            float        y_bot = y_top + row_h;
            if (y_bot > bot_right.y)
            {
                y_bot = bot_right.y;
            }
            draw_list->AddRectFilled(ImVec2{ top_left.x, y_top },
                                     ImVec2{ bot_right.x, y_bot }, row_alt);
        }

        // Separator between pin rows and the host's body content area.
        // Only meaningful when both regions exist.
        if (pin_rows > 0 and node.body_min_size.y > 0.0f)
        {
            float const y_sep = header_br.y + float(pin_rows) * row_h;
            draw_list->AddLine(ImVec2{ top_left.x,  y_sep },
                               ImVec2{ bot_right.x, y_sep },
                               style.node_separator);
        }

        ImU32 outline_color     = style.node_outline;
        float outline_thickness = 1.0f;
        if (selected)
        {
            outline_color     = style.node_outline_selected;
            outline_thickness = 2.0f;
        }
        draw_list->AddRect(top_left, bot_right, outline_color,
                           style.node_rounding, 0, outline_thickness);

        if (not node.title.empty())
        {
            ImFont* const font      = ImGui::GetFont();
            float   const font_size = ImGui::GetFontSize() * transform.zoom;
            ImVec2  const title_pos{
                top_left.x + style.node_padding.x * transform.zoom,
                top_left.y + style.node_padding.y * transform.zoom,
            };
            ImU32 title_fill = node.header_color;
            if (not node.header_bands.empty())
            {
                title_fill = node.header_bands.front();
            }
            draw_list->AddText(font, font_size, title_pos, ink_on(title_fill),
                               node.title.data(),
                               node.title.data() + node.title.size());
        }
    }

    void draw_pin(ImDrawList* draw_list,
                  Pin const& pin,
                  PinKind kind,
                  bool on_left,
                  ImVec2 const& center_screen,
                  Style const& style,
                  float zoom)
    {
        float const radius = style.pin_radius * zoom;
        if (kind == PinKind::Input)
        {
            // Triangle (">") for inputs -- tip points into the node
            // body, i.e. right on a left-edge pin and left when flipped
            // to the right edge. Hollow when optional.
            float tip_x  = center_screen.x + radius;
            float base_x = center_screen.x - radius;
            if (not on_left)
            {
                tip_x  = center_screen.x - radius;
                base_x = center_screen.x + radius;
            }
            ImVec2 const p0{ base_x, center_screen.y - radius };
            ImVec2 const p1{ tip_x,  center_screen.y };
            ImVec2 const p2{ base_x, center_screen.y + radius };
            if (pin.optional)
            {
                draw_list->AddTriangle(p0, p1, p2, pin.color, 2.0f * zoom);
            }
            else
            {
                draw_list->AddTriangleFilled(p0, p1, p2, pin.color);
                draw_list->AddTriangle(p0, p1, p2, style.node_outline);
            }
        }
        else
        {
            // Circle ("O") for outputs.
            draw_list->AddCircleFilled(center_screen, radius, pin.color);
            draw_list->AddCircle(center_screen, radius, style.node_outline);
        }

        if (pin.label.empty())
        {
            return;
        }

        ImFont* const font      = ImGui::GetFont();
        float   const font_size = ImGui::GetFontSize() * zoom;
        ImVec2  const text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f,
                                                      pin.label.data(),
                                                      pin.label.data() + pin.label.size());

        float const gap = 4.0f * zoom;
        ImVec2 label_pos;
        if (on_left)
        {
            label_pos = ImVec2{ center_screen.x + radius + gap,
                                center_screen.y - text_size.y * 0.5f };
        }
        else
        {
            label_pos = ImVec2{ center_screen.x - radius - gap - text_size.x,
                                center_screen.y - text_size.y * 0.5f };
        }
        draw_list->AddText(font, font_size, label_pos, IM_COL32_WHITE,
                           pin.label.data(),
                           pin.label.data() + pin.label.size());
    }

    void Editor::draw_grid(ImDrawList* draw_list, ImVec2 const& origin, ImVec2 const& canvas_min, ImVec2 const& canvas_max)
    {
        // Counted: far from the origin, adding the spacing no longer changes a float.
        float const spacing = style_.grid_spacing;
        float const left    = std::floor(canvas_min.x / spacing) * spacing;
        float const top     = std::floor(canvas_min.y / spacing) * spacing;
        int const   columns = int(std::ceil((canvas_max.x - left) / spacing));
        int const   rows    = int(std::ceil((canvas_max.y - top) / spacing));
        for (int i = 0; i < columns; ++i)
        {
            float  const x = left + float(i) * spacing;
            ImVec2 const a = transform_.to_screen({ x, canvas_min.y }, origin);
            ImVec2 const b = transform_.to_screen({ x, canvas_max.y }, origin);
            draw_list->AddLine(a, b, style_.grid_line);
        }
        for (int i = 0; i < rows; ++i)
        {
            float  const y = top + float(i) * spacing;
            ImVec2 const a = transform_.to_screen({ canvas_min.x, y }, origin);
            ImVec2 const b = transform_.to_screen({ canvas_max.x, y }, origin);
            draw_list->AddLine(a, b, style_.grid_line);
        }
    }

    void Editor::index_pins()
    {
        auto const& nodes = source_.nodes();
        pin_index_.clear();
        pin_index_.reserve(nodes.size() * 2);
        for (auto const& n : nodes)
        {
            ImVec2 offset{ 0.0f, 0.0f };
            if (dragging_nodes_ and selection_.contains(n.id))
            {
                offset = drag_delta_;
            }
            for (std::size_t i = 0; i < n.inputs.size(); ++i)
            {
                ImVec2 c = pin_center_in_node(n, PinKind::Input, i, layout_);
                c.x += offset.x;
                c.y += offset.y;
                pin_index_[n.inputs[i].id] = PinLocation{
                    n.id, PinKind::Input, i, c, &n.inputs[i],
                };
            }
            for (std::size_t i = 0; i < n.outputs.size(); ++i)
            {
                ImVec2 c = pin_center_in_node(n, PinKind::Output, i, layout_);
                c.x += offset.x;
                c.y += offset.y;
                pin_index_[n.outputs[i].id] = PinLocation{
                    n.id, PinKind::Output, i, c, &n.outputs[i],
                };
            }
        }
    }

    void Editor::draw_links(ImDrawList* draw_list, ImVec2 const& origin, ImVec2 const& br)
    {
        float const link_thickness = style_.link_thickness * transform_.zoom;
        for (auto const& link : source_.links())
        {
            std::optional<BezierPoints> const curve = link_curve(link);
            if (not curve.has_value())
            {
                continue;
            }
            BezierPoints const& bez = *curve;
            ImU32 col       = link.color;
            float thickness = link_thickness;
            if (link.id == selected_link_)
            {
                col       = style_.node_outline_selected;
                thickness = link_thickness * 2.0f;
            }
            if (link.dashed)
            {
                Aabb const clip{ ImVec2{ origin.x - thickness, origin.y - thickness },
                                 ImVec2{ br.x + thickness, br.y + thickness } };
                for (Segment const& s : bezier_dashes(bez, 6.0f * transform_.zoom, 4.0f * transform_.zoom, clip))
                {
                    draw_list->AddLine(s.a, s.b, col, thickness);
                }
            }
            else
            {
                draw_list->AddBezierCubic(bez.a, bez.c1, bez.c2, bez.b, col, thickness);
            }
        }
    }

    void Editor::draw_nodes(ImDrawList* draw_list, ImVec2 const& origin, Aabb const& viewport)
    {
        auto const& nodes = source_.nodes();
        auto const visible = cull_visible(nodes, viewport, layout_);
        for (auto idx : visible)
        {
            auto const& node     = nodes[idx];
            bool const  selected = selection_.contains(node.id);
            ImVec2      offset{ 0.0f, 0.0f };
            if (dragging_nodes_ and selected)
            {
                offset = drag_delta_;
            }
            draw_node_body(draw_list, node, style_, layout_, transform_, origin, offset, selected);

            if (body_renderer_)
            {
                Aabb local = node_aabb(node, layout_);
                local.min.x += offset.x;
                local.min.y += offset.y;
                local.max.x += offset.x;
                local.max.y += offset.y;
                ImVec2 const      tl       = transform_.to_screen(local.min, origin);
                ImVec2 const      br_node  = transform_.to_screen(local.max, origin);
                std::size_t const pin_rows = std::max(pins_on_side(node, true),
                                                      pins_on_side(node, false));
                float  const      header_h = layout_.header_height * transform_.zoom;
                float  const      pins_h   = float(pin_rows) * layout_.pin_row_height * transform_.zoom;
                // Skip the pin-row band so host content never overlaps
                // pin labels.
                ImVec2 const      body_min{ tl.x, tl.y + header_h + pins_h };
                body_renderer_(node.id, draw_list, body_min, br_node, transform_.zoom);
            }

            for (std::size_t i = 0; i < node.inputs.size(); ++i)
            {
                ImVec2 c_canvas = pin_center_in_node(node, PinKind::Input, i, layout_);
                c_canvas.x += offset.x;
                c_canvas.y += offset.y;
                ImVec2 const c_screen = transform_.to_screen(c_canvas, origin);
                draw_pin(draw_list, node.inputs[i], PinKind::Input,
                         pin_on_left(PinKind::Input, node.inputs[i].flip_side),
                         c_screen, style_, transform_.zoom);
            }
            for (std::size_t i = 0; i < node.outputs.size(); ++i)
            {
                ImVec2 c_canvas = pin_center_in_node(node, PinKind::Output, i, layout_);
                c_canvas.x += offset.x;
                c_canvas.y += offset.y;
                ImVec2 const c_screen = transform_.to_screen(c_canvas, origin);
                draw_pin(draw_list, node.outputs[i], PinKind::Output,
                         pin_on_left(PinKind::Output, node.outputs[i].flip_side),
                         c_screen, style_, transform_.zoom);
            }
        }
    }

    void Editor::draw_ghost_link(ImDrawList* draw_list, ImVec2 const& origin, ImVec2 const& cursor_canvas)
    {
        auto const& nodes = source_.nodes();
        float const link_thickness = style_.link_thickness * transform_.zoom;
        if (connecting_)
        {
            auto const src_it = pin_index_.find(connect_from_pin_id_);
            if (src_it != pin_index_.end())
            {
                ImVec2 const src_canvas = src_it->second.center;
                Pin const&   src_pin    = *src_it->second.pin;

                float const r_hit       = pin_hit_radius();
                auto const  target      = hit_test_pin(nodes, cursor_canvas, layout_, r_hit);

                ImVec2  end_canvas = cursor_canvas;
                Connect status     = Connect::Allow;
                if (target.has_value() and target->pin->id != connect_from_pin_id_)
                {
                    end_canvas = target->center;
                    if (target->node_id == connect_from_node_id_)
                    {
                        status = Connect::SameNode;
                    }
                    else if (target->kind == connect_from_kind_)
                    {
                        status = Connect::KindMismatch;
                    }
                    else
                    {
                        Pin const& tgt_pin = *target->pin;
                        if (connect_from_kind_ == PinKind::Output)
                        {
                            status = source_.can_connect(src_pin, tgt_pin);
                        }
                        else
                        {
                            status = source_.can_connect(tgt_pin, src_pin);
                        }
                    }
                }

                ImVec2 a_canvas = src_canvas;
                ImVec2 b_canvas = end_canvas;
                if (connect_from_kind_ == PinKind::Input)
                {
                    a_canvas = end_canvas;
                    b_canvas = src_canvas;
                }
                ImVec2 const       a_screen = transform_.to_screen(a_canvas, origin);
                ImVec2 const       b_screen = transform_.to_screen(b_canvas, origin);
                BezierPoints const bez      = link_bezier(a_screen, b_screen,
                                                          style_.link_bezier_strength * transform_.zoom);
                ImU32 ghost_color = style_.link_invalid;
                if (status == Connect::Allow)
                {
                    ghost_color = style_.link_default;
                }
                draw_list->AddBezierCubic(bez.a, bez.c1, bez.c2, bez.b,
                                          ghost_color, link_thickness);
            }
        }
    }
}
