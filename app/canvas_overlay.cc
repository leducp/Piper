#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <unordered_set>
#include <vector>

#include <imgui.h>

#include "piper/app/canvas_overlay.h"
#include "piper/app/problem_fix.h"
#include "piper/app/profile_summary.h"
#include "piper/app/ui.h"
#include "piper/canvas/cull.h"
#include "piper/observed.h"

namespace piper::studio
{
    // Info shows in Check only.
    constexpr std::array<Diagnostic::Severity, 2> node_severities{ Diagnostic::Severity::Error,
                                                                   Diagnostic::Severity::Warning };

    struct OverlayNode
    {
        NodeId       id;
        canvas::Aabb rect;
    };

    canvas::Aabb overlay_rect(ImVec2 at, ImVec2 size)
    {
        return canvas::Aabb{ at, ImVec2{ at.x + size.x, at.y + size.y } };
    }

    struct OverlayRoom
    {
        canvas::Aabb                    view;
        std::vector<OverlayNode> const& nodes;
        std::vector<canvas::Aabb>       taken;
        // Kept free above each node for its badges and tags.
        float                           badges;
    };

    bool overlay_free(canvas::Aabb const& r, OverlayRoom const& room)
    {
        if (not room.view.contains(r.min) or not room.view.contains(r.max))
        {
            return false;
        }
        for (OverlayNode const& n : room.nodes)
        {
            canvas::Aabb block = n.rect;
            block.min.y -= room.badges;
            if (block.intersects(r))
            {
                return false;
            }
        }
        for (canvas::Aabb const& t : room.taken)
        {
            if (t.intersects(r))
            {
                return false;
            }
        }
        return true;
    }

    // Right of the node, then left, above, below: where the whole text fits, else as wide as the view allows,
    // else at the narrow width.
    std::optional<canvas::Aabb> overlay_place(OverlayNode const& node, ImVec2 natural, float narrow,
                                              OverlayRoom const& room)
    {
        struct Side
        {
            float x;
            float y;
            float room;
            bool  grows_right;
        };
        float const gap    = ui::scaled(8.0f);
        float const h      = natural.y;
        float const above  = node.rect.min.y - room.badges - gap - h;
        float const below  = node.rect.max.y + gap;
        canvas::Aabb const& view = room.view;
        std::array<Side, 6> const sides{
            Side{ node.rect.max.x + gap, node.rect.min.y, view.max.x - node.rect.max.x - gap, true },
            Side{ node.rect.min.x - gap, node.rect.min.y, node.rect.min.x - gap - view.min.x, false },
            Side{ node.rect.min.x, above, view.max.x - node.rect.min.x, true },
            Side{ node.rect.max.x, above, node.rect.max.x - view.min.x, false },
            Side{ node.rect.min.x, below, view.max.x - node.rect.min.x, true },
            Side{ node.rect.max.x, below, node.rect.max.x - view.min.x, false },
        };
        enum class Fit { whole, clipped, least };
        for (Fit const fit : { Fit::whole, Fit::clipped, Fit::least })
        {
            for (Side const& side : sides)
            {
                float w = natural.x;
                if (fit == Fit::clipped)
                {
                    w = std::clamp(side.room, narrow, natural.x);
                }
                else if (fit == Fit::least)
                {
                    w = narrow;
                }
                float x = side.x;
                if (not side.grows_right)
                {
                    x -= w;
                }
                canvas::Aabb const r = overlay_rect(ImVec2{ x, side.y }, ImVec2{ w, h });
                if (overlay_free(r, room))
                {
                    return r;
                }
            }
        }
        return std::nullopt;
    }

    std::string overlay_ellipsize(std::string const& text, float width)
    {
        if (ImGui::CalcTextSize(text.c_str()).x <= width)
        {
            return text;
        }
        std::string cut = text;
        while (not cut.empty() and ImGui::CalcTextSize((cut + "...").c_str()).x > width)
        {
            // Drop a whole UTF-8 sequence.
            while (not cut.empty())
            {
                unsigned char const c = static_cast<unsigned char>(cut.back());
                cut.pop_back();
                if ((c & 0xC0) != 0x80)
                {
                    break;
                }
            }
        }
        return cut + "...";
    }

    // Tag whose right edge is at `right`, centred on `y`.
    canvas::Aabb overlay_tag(ImDrawList* dl, float right, float y, char const* text, ui::Tone tone)
    {
        ImVec2 const label = ImGui::CalcTextSize(text);
        canvas::Aabb const r{ ImVec2{ right - label.x - ui::scaled(10.0f), y - label.y * 0.5f - 1.0f },
                              ImVec2{ right, y + label.y * 0.5f + 1.0f } };
        ui::tone_box(dl, r.min, r.max, text, tone);
        return r;
    }

    void overlay_highlight(Document const& doc, NodeRegistry const& registry, std::string const& name,
                           std::vector<OverlayNode> const& nodes)
    {
        Profile const* profile = find_profile(doc.graph, name);
        Profile const* base    = find_profile(doc.graph, doc.graph.default_profile_name());
        if (profile == nullptr or base == nullptr)
        {
            return;
        }
        std::vector<NodeId> const changed = profile_changes(doc.graph, registry, *profile, *base);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float const pad = ui::scaled(3.0f);
        for (OverlayNode const& n : nodes)
        {
            if (std::find(changed.begin(), changed.end(), n.id) == changed.end())
            {
                continue;
            }
            dl->AddRect(ImVec2{ n.rect.min.x - pad, n.rect.min.y - pad },
                        ImVec2{ n.rect.max.x + pad, n.rect.max.y + pad },
                        ui::palette().accent, ui::scaled(7.0f), 0, ui::scaled(2.5f));
        }
    }

    std::string problem_fix_button(Document& doc, Diagnostic const& problem, NodeRegistry const& registry)
    {
        ProblemFix const fix = fix_for(problem, doc.graph, registry, doc.live_timeline);
        if (not ui::small_button("Fix", ui::Look::primary, fix.blocker, fix.label) or not fix.available())
        {
            return {};
        }
        doc.edit(fix.make());
        return fix.label;
    }

    float problem_fix_width()
    {
        return ui::small_button_width("Fix");
    }

    struct Callout
    {
        Diagnostic const* problem;
        canvas::Aabb      rect;
    };

    struct CalloutMetrics
    {
        ImVec2 button_pad{ ui::scaled(7.0f), ui::scaled(2.0f) };
        ImVec2 pad{ ui::scaled(4.0f), ui::scaled(3.0f) };
        float  spacing{ ui::scaled(5.0f) };
        float  glyph{ ImGui::GetTextLineHeight() };
        float  height{ glyph + 2.0f * (button_pad.y + pad.y + ImGui::GetStyle().ChildBorderSize) };
        float  narrow{ ui::scaled(160.0f) };

        float buttons() const
        {
            return ui::small_button_width("x") + spacing + problem_fix_width();
        }

        ImVec2 natural(Diagnostic const& d) const
        {
            float const w = 2.0f * (pad.x + ImGui::GetStyle().ChildBorderSize) + glyph + spacing
                          + ImGui::CalcTextSize(d.message.c_str()).x + spacing + buttons();
            return ImVec2{ std::clamp(w, narrow, ui::scaled(380.0f)), height };
        }
    };

    bool callout_shown(Document const& doc, Diagnostic const& d)
    {
        std::string const key = problem_key(d);
        if (doc.pinned_problems.count(key) > 0)
        {
            return true;
        }
        if (d.severity() != Diagnostic::Severity::Error)
        {
            return false;
        }
        auto const dismissed = doc.dismissed_problems.find(key);
        return dismissed == doc.dismissed_problems.end() or dismissed->second != d.message;
    }

    // One line, full text on hover, then Fix and close.
    void draw_callout(Document& doc, NodeRegistry const& registry, Callout const& callout,
                      CalloutMetrics const& m, OverlayResult& result)
    {
        Diagnostic const& d = *callout.problem;
        std::string const key = problem_key(d);
        bool const error = d.severity() == Diagnostic::Severity::Error;
        float const buttons = m.buttons();
        ImVec2 const size{ callout.rect.max.x - callout.rect.min.x, callout.rect.max.y - callout.rect.min.y };

        ui::Tone const tone = ui::severity_tone(d.severity());
        ImGui::SetCursorScreenPos(callout.rect.min);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::palette().panel2);
        ImGui::PushStyleColor(ImGuiCol_Border, ui::tone_colour(tone));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, m.pad);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::scaled(6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, m.button_pad);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ m.spacing, ImGui::GetStyle().ItemSpacing.y });
        std::string const id = "##callout" + key;
        if (ImGui::BeginChild(id.c_str(), size, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        {
            if (ImGui::IsWindowHovered())
            {
                result.hovered = true;
            }
            ImGui::AlignTextToFramePadding();
            ImVec2 const p = ImGui::GetCursorScreenPos();
            ui::severity_glyph(ImGui::GetWindowDrawList(),
                          ImVec2{ p.x + m.glyph * 0.5f, p.y + m.button_pad.y + m.glyph * 0.5f },
                          m.glyph * 0.85f, d.severity());
            ImGui::Dummy(ImVec2{ m.glyph, m.glyph });
            ImGui::SameLine();

            float const right_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            float const text_w  = ImGui::GetContentRegionAvail().x - buttons - m.spacing;
            ImGui::TextUnformatted(overlay_ellipsize(d.message, text_w).c_str());
            ImGui::SetItemTooltip("%s", d.message.c_str());
            ImGui::SameLine();
            ImGui::SetCursorScreenPos(ImVec2{ right_x - buttons, ImGui::GetCursorScreenPos().y });
            std::string const fixed = problem_fix_button(doc, d, registry);
            if (not fixed.empty())
            {
                result.fixed = fixed;
            }
            ImGui::SameLine();
            std::string close_tip = "Hide; the badge on the node shows it again";
            if (error)
            {
                close_tip = "Dismiss until this problem changes";
            }
            if (ui::small_button("x", ui::Look::ghost, {}, close_tip))
            {
                doc.pinned_problems.erase(key);
                if (error)
                {
                    doc.dismissed_problems[key] = d.message;
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(4);
        ImGui::PopStyleColor(2);
    }

    // Full text and fixes of a node's problems, for a node with no room for its callouts.
    void draw_problem_popup(Document& doc, NodeRegistry const& registry, OverlayResult& result)
    {
        if (not ImGui::BeginPopup("##problem_popup"))
        {
            return;
        }
        result.hovered = true;
        float const glyph = ImGui::GetTextLineHeight();
        int row = 0;
        for (Diagnostic::Severity severity : node_severities)
        {
            for (Diagnostic const& d : doc.problems.of(severity, doc.problem_popup))
            {
                ImGui::PushID(row++);
                ImVec2 const p = ImGui::GetCursorScreenPos();
                ui::severity_glyph(ImGui::GetWindowDrawList(), ImVec2{ p.x + glyph * 0.5f, p.y + glyph * 0.5f },
                              glyph * 0.85f, d.severity());
                ImGui::Dummy(ImVec2{ glyph, glyph });
                ImGui::SameLine();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui::scaled(360.0f));
                ImGui::TextUnformatted(d.message.c_str());
                ImGui::PopTextWrapPos();
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + glyph + ImGui::GetStyle().ItemSpacing.x);
                std::string const fixed = problem_fix_button(doc, d, registry);
                if (not fixed.empty())
                {
                    result.fixed = fixed;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopID();
            }
        }
        ImGui::Spacing();
        ui::muted("No room next to the node: zoom in or pan to see its callouts.");
        ImGui::EndPopup();
    }

    OverlayResult draw_canvas_overlay(Document& doc, NodeRegistry const& registry,
                                      OverlayOptions const& options)
    {
        OverlayResult result;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        bool const   hover_ok = ImGui::IsWindowHovered();
        // The canvas takes the active id on the click frame itself.
        bool const   click_ok = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
                            and ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        ImVec2 const mouse    = ImGui::GetMousePos();
        bool const   dragging = ImGui::IsMouseDragging(ImGuiMouseButton_Left);
        auto const   vp       = doc.editor.viewport();

        std::vector<OverlayNode> nodes;
        for (canvas::Node const& cn : doc.adapter.nodes())
        {
            // A label shows only its errors.
            if (cn.shape != canvas::Shape::Rect
                and doc.problems.of(Diagnostic::Severity::Error, NodeId(cn.id.v)).empty())
            {
                continue;
            }
            canvas::Aabb const a = canvas::node_aabb(cn, doc.editor.layout());
            canvas::Aabb const r{ doc.editor.canvas_to_screen(a.min), doc.editor.canvas_to_screen(a.max) };
            nodes.push_back(OverlayNode{ NodeId(cn.id.v), r });
        }

        if (not options.highlight_profile.empty())
        {
            overlay_highlight(doc, registry, options.highlight_profile, nodes);
        }

        float const glyph = ImGui::GetTextLineHeight();
        float const gap   = ui::scaled(3.0f);
        OverlayRoom room{ overlay_rect(vp.origin_screen, vp.size_screen), nodes, options.reserved, glyph + gap };
        CalloutMetrics const metrics;

        // Placed before the badges so a badge knows its callout found no room.
        std::vector<Callout>        callouts;
        std::unordered_set<NodeId>  collapsed;
        for (OverlayNode const& n : nodes)
        {
            for (Diagnostic::Severity severity : node_severities)
            {
                for (Diagnostic const& d : doc.problems.of(severity, n.id))
                {
                    if (not options.callouts or not callout_shown(doc, d))
                    {
                        continue;
                    }
                    auto const spot = overlay_place(n, metrics.natural(d), metrics.narrow, room);
                    if (not spot.has_value())
                    {
                        collapsed.insert(n.id);
                        continue;
                    }
                    room.taken.push_back(*spot);
                    callouts.push_back(Callout{ &d, *spot });
                }
            }
        }

        for (OverlayNode const& n : nodes)
        {
            // The canvas moves dragged nodes by an offset it keeps to itself.
            if (dragging and std::find(doc.selection.begin(), doc.selection.end(), n.id) != doc.selection.end())
            {
                continue;
            }
            float right = n.rect.max.x + glyph * 0.3f;
            float const y = n.rect.min.y;
            bool const no_room = collapsed.count(n.id) > 0;
            for (Diagnostic::Severity severity : node_severities)
            {
                std::span<Diagnostic const> const list = doc.problems.of(severity, n.id);
                if (not options.problems or list.empty())
                {
                    continue;
                }
                std::string text;
                for (Diagnostic const& d : list)
                {
                    if (not text.empty())
                    {
                        text += "\n";
                    }
                    text += d.message;
                }
                ImVec2 const centre{ right - glyph * 0.5f, y };
                ui::severity_glyph(dl, centre, glyph, severity);
                if (no_room)
                {
                    dl->AddCircle(centre, glyph * 0.5f + ui::scaled(2.0f),
                                  ui::tone_colour(ui::severity_tone(severity)), 0, ui::scaled(1.5f));
                }
                canvas::Aabb const r = overlay_rect(ImVec2{ right - glyph, y - glyph * 0.5f }, ImVec2{ glyph, glyph });
                right -= glyph + gap;
                if (not r.contains(mouse))
                {
                    continue;
                }
                if (hover_ok)
                {
                    result.hovered = true;
                    if (no_room and options.callouts)
                    {
                        text += "\n\nNo room next to the node: click for the full text and fixes.";
                    }
                    else if (options.callouts)
                    {
                        text += "\n\nClick to show it next to the node.";
                    }
                    ui::tooltip(text);
                }
                if (not options.callouts or not click_ok)
                {
                    continue;
                }
                bool fits = not no_room;
                for (Diagnostic const& d : list)
                {
                    if (not fits or callout_shown(doc, d))
                    {
                        continue;
                    }
                    fits = overlay_place(n, metrics.natural(d), metrics.narrow, room).has_value();
                }
                if (not fits)
                {
                    doc.problem_popup = n.id;
                    ImGui::OpenPopup("##problem_popup");
                    continue;
                }
                for (Diagnostic const& d : list)
                {
                    doc.dismissed_problems.erase(problem_key(d));
                    doc.pinned_problems.insert(problem_key(d));
                }
            }

            // Below this zoom a tag would sit on the node above.
            if (doc.editor.zoom() < 0.6f)
            {
                continue;
            }
            char const* tag = nullptr;
            ui::Tone    tone = ui::Tone::idle;
            std::string tip;
            if (doc.adapter.disabled(n.id))
            {
                tag  = "off";
                tone = ui::Tone::bad;
                tip  = "Disabled in profile " + doc.active_profile
                     + " — not run, outputs hold their last value";
            }
            else if (not doc.adapter.observed(n.id) and doc.graph.find_label(n.id) == nullptr)
            {
                tag = "idle";
                tip = "Running — nothing observed depends on it in profile " + doc.active_profile;
                if (doc.adapter.unscheduled(n.id))
                {
                    tip = "Never runs — no declared stage; what it feeds sees no new value";
                }
            }
            if (tag == nullptr)
            {
                continue;
            }
            canvas::Aabb const r = overlay_tag(dl, right - gap, y - glyph * 0.5f - gap, tag, tone);
            if (hover_ok and r.contains(mouse))
            {
                result.hovered = true;
                ui::tooltip(tip);
            }
        }

        draw_problem_popup(doc, registry, result);
        for (Callout const& callout : callouts)
        {
            draw_callout(doc, registry, callout, metrics, result);
        }
        return result;
    }
}
