#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include "piper/app/rate_overlay.h"

#include "piper/app/theme_loader.h"
#include "piper/app/ui.h"
#include "piper/canvas/cull.h"

namespace piper::studio
{
    struct RatePin
    {
        ImVec2           centre;
        bool             on_left{true};
    };

    struct LegendEntry
    {
        std::string text;
        ImU32       colour{0};
        bool        dashed{false};
        std::string tip;
    };

    std::string rate_join(std::vector<std::string_view> const& stages, char const* separator)
    {
        std::string out;
        for (std::string_view s : stages)
        {
            if (not out.empty())
            {
                out += separator;
            }
            out += s;
        }
        return out;
    }

    void rate_swatch(ImDrawList* dl, ImVec2 at, float width, float height, ImU32 colour, bool dashed)
    {
        float const y     = at.y + height * 0.5f;
        float const thick = ui::scaled(2.5f);
        if (not dashed)
        {
            dl->AddLine(ImVec2{ at.x, y }, ImVec2{ at.x + width, y }, colour, thick);
            return;
        }
        float const dash = width / 4.0f;
        for (float x = at.x; x < at.x + width; x += 2.0f * dash * 0.8f)
        {
            dl->AddLine(ImVec2{ x, y }, ImVec2{ std::min(x + dash, at.x + width), y }, colour, thick);
        }
    }

    void rate_tooltip(std::string const& text)
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ui::scaled(360.0f));
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    std::vector<LegendEntry> rate_legend(Document const& doc, piper::Theme const& theme, ColourBy colour_by,
                                         bool any_cross)
    {
        std::vector<LegendEntry> entries;
        ui::Palette const& palette = ui::palette();
        if (colour_by == ColourBy::rate)
        {
            nanoseconds const tick = doc.live_timeline.tick_period();
            for (auto const& stage : doc.graph.stages())
            {
                StageTiming const timing = doc.live_timeline.timing(stage.name);
                LegendEntry e;
                e.text   = stage_rate_label(stage.name, timing, tick);
                e.colour = to_imu32(stage.color);
                e.tip    = "Wires into pins run on " + stage.name + ". It runs every "
                         + std::to_string(timing.period) + " base ticks";
                if (timing.jitter > 0)
                {
                    e.tip += ", each run within +/- " + std::to_string(timing.jitter) + " ticks";
                }
                e.tip += "; set it in Run, Stages.";
                entries.push_back(e);
            }
        }
        else
        {
            std::map<std::string, ImU32> types;
            for (auto const& l : doc.graph.links())
            {
                std::string type = l.data_type;
                if (Node const* from = doc.graph.find_node(l.from.node); from != nullptr)
                {
                    if (Attribute const* a = from->find_attr(l.from.attr); a != nullptr)
                    {
                        type = a->data_type;
                    }
                }
                if (not type.empty() and type != "any")
                {
                    types[type] = to_imu32(color_for_type(theme, type));
                }
            }
            for (auto const& [type, colour] : types)
            {
                entries.push_back(LegendEntry{ type, colour, false, "Wires carrying " + type });
            }
        }
        if (any_cross)
        {
            entries.push_back(LegendEntry{ "reads previous tick", palette.muted, true,
                                           "Dashed: the producer and consumer pins share no stage, "
                                           "so the consumer reads a value written on an earlier tick." });
        }
        entries.push_back(LegendEntry{ "idle", palette.dim, false,
                                       "Grey wires carry nothing observed in the active profile." });
        return entries;
    }

    void rate_chips(Document const& doc, std::unordered_map<uint64_t, RatePin> const& pins, bool hover_ok,
                    RateOverlayResult& result)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float const zoom   = doc.editor.zoom();
        float const radius = doc.editor.style().pin_radius * zoom;
        float const gap    = 4.0f * zoom;
        float const h      = std::max(doc.editor.layout().pin_row_height * zoom * 0.55f, ui::scaled(7.0f));
        float const seg_w  = h * 1.8f;
        ImVec2 const mouse = ImGui::GetMousePos();
        for (auto const& [id, pin] : pins)
        {
            PinRef const ref = doc.adapter.pin_id_to_ref(canvas::PinId{ id });
            Node const*  n   = doc.graph.find_node(ref.node);
            if (n == nullptr)
            {
                continue;
            }
            Attribute const* a = n->find_attr(ref.attr);
            if (a == nullptr or not staged_elsewhere(*n, *a))
            {
                continue;
            }
            std::vector<std::string_view> const stages = pin_stages(*n, *a);
            // Outside the node, just above the wire, clear of the pin labels.
            float const total = seg_w * float(stages.size());
            float x = pin.centre.x - radius - gap - total;
            if (not pin.on_left)
            {
                x = pin.centre.x + radius + gap;
            }
            float const y = pin.centre.y - h;
            ImVec2 const lo{ x, y - h * 0.5f };
            ImVec2 const hi{ x + total, y + h * 0.5f };
            float const rounding = h * 0.5f;
            for (std::size_t i = 0; i < stages.size(); ++i)
            {
                ImU32 colour = ui::palette().dim;
                std::optional<rgba> const c = stage_colour(doc.graph, stages[i]);
                if (c.has_value())
                {
                    colour = to_imu32(*c);
                }
                ImDrawFlags corners = ImDrawFlags_RoundCornersNone;
                if (stages.size() == 1)
                {
                    corners = ImDrawFlags_RoundCornersAll;
                }
                else if (i == 0)
                {
                    corners = ImDrawFlags_RoundCornersLeft;
                }
                else if (i + 1 == stages.size())
                {
                    corners = ImDrawFlags_RoundCornersRight;
                }
                float const sx = x + seg_w * float(i);
                dl->AddRectFilled(ImVec2{ sx, lo.y }, ImVec2{ sx + seg_w, hi.y }, colour, rounding, corners);
            }
            dl->AddRect(lo, hi, ui::palette().view, rounding);

            canvas::Aabb const r{ ImVec2{ lo.x - 2.0f, lo.y - 2.0f }, ImVec2{ hi.x + 2.0f, hi.y + 2.0f } };
            if (hover_ok and r.contains(mouse))
            {
                result.hovered = true;
                std::string tip = n->name + "." + a->name + " runs on " + rate_join(stages, ", ");
                if (not n->stage.empty())
                {
                    tip += "; " + n->name + " runs on " + n->stage;
                }
                rate_tooltip(tip);
            }
        }
    }

    void rate_tags(Document const& doc, std::unordered_map<uint64_t, RatePin> const& pins,
                   std::vector<canvas::Aabb> const& boxes, bool hover_ok, RateOverlayResult& result)
    {
        float const zoom = doc.editor.zoom();
        if (zoom < 0.5f)
        {
            return;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* const font   = ImGui::GetFont();
        float   const size   = ImGui::GetFontSize() * 0.8f;
        char    const* text  = "prev tick";
        ImVec2  const label  = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
        ImVec2  const pad{ ui::scaled(4.0f), ui::scaled(1.0f) };
        ImVec2  const tag{ label.x + 2.0f * pad.x, label.y + 2.0f * pad.y };
        ImVec2  const mouse = ImGui::GetMousePos();
        ui::ToneColours const& tone = ui::tone_colours(ui::Tone::warn);
        std::vector<canvas::Aabb> taken = boxes;
        for (canvas::Link const& link : doc.adapter.links())
        {
            if (not link.dashed)
            {
                continue;
            }
            auto const from = pins.find(link.from.v);
            auto const to   = pins.find(link.to.v);
            if (from == pins.end() or to == pins.end())
            {
                continue;
            }
            ImVec2 const a = from->second.centre;
            ImVec2 const b = to->second.centre;
            if (std::hypot(b.x - a.x, b.y - a.y) < 1.6f * tag.x)
            {
                continue;
            }
            canvas::BezierPoints const bez =
                canvas::link_bezier(a, b, doc.editor.style().link_bezier_strength * zoom);
            // The first spot along the wire that covers no node; none: no tag.
            std::optional<canvas::Aabb> spot;
            for (float t : { 0.5f, 0.35f, 0.65f, 0.2f, 0.8f, 0.1f, 0.9f })
            {
                ImVec2 const p = canvas::bezier_at(bez, t);
                canvas::Aabb const r{ ImVec2{ p.x - tag.x * 0.5f, p.y - tag.y - ui::scaled(3.0f) },
                                      ImVec2{ p.x + tag.x * 0.5f, p.y - ui::scaled(3.0f) } };
                bool const free = std::none_of(taken.begin(), taken.end(),
                                               [&](canvas::Aabb const& box) { return box.intersects(r); });
                if (free)
                {
                    spot = r;
                    break;
                }
            }
            if (not spot.has_value())
            {
                continue;
            }
            taken.push_back(*spot);
            ImVec2 const lo = spot->min;
            ImVec2 const hi = spot->max;
            float const rounding = ui::scaled(3.0f);
            dl->AddRectFilled(lo, hi, ui::palette().panel2, rounding);
            dl->AddRectFilled(lo, hi, tone.fill, rounding);
            dl->AddRect(lo, hi, tone.border, rounding);
            dl->AddText(font, size, ImVec2{ lo.x + pad.x, lo.y + pad.y }, tone.text, text);
            if (hover_ok and canvas::Aabb{ lo, hi }.contains(mouse))
            {
                result.hovered = true;
                rate_tooltip("The two pins share no stage: this input reads the value written "
                             "on an earlier tick of the producing stage.");
            }
        }
    }

    void rate_legend_draw(Document& doc, piper::Theme const& theme, ColourBy colour_by, bool any_cross,
                           float right_reserve, RateOverlayResult& result)
    {
        auto const vp = doc.editor.viewport();
        std::vector<LegendEntry> const entries = rate_legend(doc, theme, colour_by, any_cross);

        float const margin  = ui::scaled(12.0f);
        ImVec2 const pad{ ui::scaled(8.0f), ui::scaled(5.0f) };
        float const spacing = ui::scaled(12.0f);
        float const swatch  = ui::scaled(14.0f);
        float const inner   = ui::scaled(5.0f);
        float const button_pad = ui::scaled(7.0f);
        float const line_h  = ImGui::GetTextLineHeight() + 2.0f * ui::scaled(2.0f);
        float const max_w   = std::max(vp.size_screen.x - right_reserve - 2.0f * margin, ui::scaled(160.0f));

        char const* const caption = "colour by";
        std::array<char const*, 2> const modes{ "rate", "type" };
        std::vector<float> widths;
        widths.push_back(ImGui::CalcTextSize(caption).x + inner
                         + ImGui::CalcTextSize(modes[0]).x + ImGui::CalcTextSize(modes[1]).x
                         + 4.0f * button_pad + ui::scaled(2.0f));
        for (LegendEntry const& e : entries)
        {
            widths.push_back(swatch + inner + ImGui::CalcTextSize(e.text.c_str()).x);
        }

        std::vector<ImVec2> places;
        float x = pad.x;
        float y = pad.y;
        float widest = 0.0f;
        for (float w : widths)
        {
            if (x > pad.x and x + w + pad.x > max_w)
            {
                x = pad.x;
                y += line_h + ui::scaled(2.0f);
            }
            places.push_back(ImVec2{ x, y });
            x += w + spacing;
            widest = std::max(widest, x - spacing);
        }
        ImVec2 const size{ widest + pad.x, y + line_h + pad.y };
        ImVec2 const at{ vp.origin_screen.x + margin, vp.origin_screen.y + vp.size_screen.y - margin - size.y };

        ui::Palette const& palette = ui::palette();
        ImGui::SetCursorScreenPos(at);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(palette.bar));
        ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(palette.line));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0f, 0.0f });
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::scaled(6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ ui::scaled(2.0f), 0.0f });
        if (ImGui::BeginChild("##rate_legend", size, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        {
            if (ImGui::IsWindowHovered())
            {
                result.hovered = true;
            }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            float const text_dy = (line_h - ImGui::GetTextLineHeight()) * 0.5f;
            ImVec2 const p0{ at.x + places[0].x, at.y + places[0].y };
            dl->AddText(ImVec2{ p0.x, p0.y + text_dy }, palette.muted, caption);
            ImGui::SetCursorScreenPos(ImVec2{ p0.x + ImGui::CalcTextSize(caption).x + inner, p0.y });
            std::array<ColourBy, 2> const values{ ColourBy::rate, ColourBy::type };
            std::array<char const*, 2> const tips{ "Colour wires and pins by the stage they run on",
                                                   "Colour wires and pins by data type" };
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                ui::Look look = ui::Look::ghost;
                if (values[i] == colour_by)
                {
                    look = ui::Look::primary;
                }
                if (i > 0)
                {
                    ImGui::SameLine();
                }
                if (ui::small_button(modes[i], look, {}, tips[i]) and values[i] != colour_by)
                {
                    result.colour_by = values[i];
                }
            }

            ImVec2 const mouse = ImGui::GetMousePos();
            for (std::size_t i = 0; i < entries.size(); ++i)
            {
                LegendEntry const& e = entries[i];
                ImVec2 const p{ at.x + places[i + 1].x, at.y + places[i + 1].y };
                rate_swatch(dl, p, swatch, line_h, e.colour, e.dashed);
                dl->AddText(ImVec2{ p.x + swatch + inner, p.y + text_dy }, palette.ink, e.text.c_str());
                canvas::Aabb const r{ p, ImVec2{ p.x + widths[i + 1], p.y + line_h } };
                if (ImGui::IsWindowHovered() and r.contains(mouse))
                {
                    rate_tooltip(e.tip);
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
    }

    RateOverlayResult draw_rate_overlay(Document& doc, piper::Theme const& theme, ColourBy colour_by,
                                        float right_reserve)
    {
        RateOverlayResult result;
        bool const hover_ok = ImGui::IsWindowHovered();
        bool const dragging = ImGui::IsMouseDragging(ImGuiMouseButton_Left);

        // The canvas moves dragged nodes by an offset it keeps to itself.
        std::unordered_map<uint64_t, RatePin> pins;
        std::vector<canvas::Aabb>             boxes;
        for (canvas::Node const& cn : doc.adapter.nodes())
        {
            canvas::Aabb const a = canvas::node_aabb(cn, doc.editor.layout());
            boxes.push_back(canvas::Aabb{ doc.editor.canvas_to_screen(a.min), doc.editor.canvas_to_screen(a.max) });
            if (dragging and std::find(doc.selection.begin(), doc.selection.end(), NodeId(cn.id.v))
                                 != doc.selection.end())
            {
                continue;
            }
            for (int side = 0; side < 2; ++side)
            {
                canvas::PinKind kind = canvas::PinKind::Input;
                std::span<canvas::Pin const> list = cn.inputs;
                if (side == 1)
                {
                    kind = canvas::PinKind::Output;
                    list = cn.outputs;
                }
                for (std::size_t i = 0; i < list.size(); ++i)
                {
                    ImVec2 const c = canvas::pin_center_in_node(cn, kind, i, doc.editor.layout());
                    pins[list[i].id.v] = RatePin{ doc.editor.canvas_to_screen(c),
                                                  canvas::pin_on_left(kind, list[i].flip_side) };
                }
            }
        }

        bool any_cross = false;
        for (canvas::Link const& link : doc.adapter.links())
        {
            any_cross = any_cross or link.dashed;
        }

        rate_chips(doc, pins, hover_ok, result);
        rate_tags(doc, pins, boxes, hover_ok, result);
        rate_legend_draw(doc, theme, colour_by, any_cross, right_reserve, result);
        return result;
    }
}
