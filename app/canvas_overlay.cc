#include <algorithm>
#include <array>
#include <optional>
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
    struct OverlayNode
    {
        NodeId       id;
        canvas::Aabb rect;
        canvas::Aabb header;
    };

    canvas::Aabb overlay_rect(ImVec2 at, ImVec2 size)
    {
        return canvas::Aabb{ at, ImVec2{ at.x + size.x, at.y + size.y } };
    }

    struct OverlayRoom
    {
        canvas::Aabb                    view;
        std::vector<OverlayNode> const& nodes;
        std::vector<canvas::Aabb>       callouts;
        // Kept free above each node for its badges and tags.
        float                           badges;
    };

    // Strict: covers no node; relaxed: covers no header of another node.
    bool overlay_free(canvas::Aabb const& r, NodeId owner, bool relaxed, OverlayRoom const& room)
    {
        if (not room.view.contains(r.min) or not room.view.contains(r.max))
        {
            return false;
        }
        for (OverlayNode const& n : room.nodes)
        {
            canvas::Aabb block = n.rect;
            if (relaxed and n.id != owner)
            {
                block = n.header;
            }
            block.min.y -= room.badges;
            if (block.intersects(r))
            {
                return false;
            }
        }
        for (canvas::Aabb const& c : room.callouts)
        {
            if (c.intersects(r))
            {
                return false;
            }
        }
        return true;
    }

    // Right of the node, then left, above, below; each as wide as the view allows, then at the narrow width.
    std::optional<canvas::Aabb> overlay_place(OverlayNode const& node, ImVec2 natural, float narrow, bool relaxed,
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
        for (bool const shrink : { false, true })
        {
            for (Side const& side : sides)
            {
                float w = std::min(natural.x, side.room);
                if (shrink)
                {
                    w = narrow;
                }
                if (w < narrow)
                {
                    continue;
                }
                float x = side.x;
                if (not side.grows_right)
                {
                    x -= w;
                }
                canvas::Aabb const r = overlay_rect(ImVec2{ x, side.y }, ImVec2{ w, h });
                if (overlay_free(r, node.id, relaxed, room))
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

    // Error: a circle; warning: a rounded square; both carry "!".
    void overlay_glyph(ImDrawList* dl, ImVec2 centre, float size, Diagnostic::Severity severity)
    {
        ImU32 const colour = ui::tone_colour(ui::severity_tone(severity));
        float const r = size * 0.5f;
        if (severity == Diagnostic::Severity::Warning)
        {
            dl->AddRectFilled(ImVec2{ centre.x - r, centre.y - r }, ImVec2{ centre.x + r, centre.y + r },
                              colour, ui::scaled(2.0f));
        }
        else
        {
            dl->AddCircleFilled(centre, r, colour);
        }
        ImVec2 const mark = ImGui::CalcTextSize("!");
        dl->AddText(ImVec2{ centre.x - mark.x * 0.5f, centre.y - mark.y * 0.5f }, ui::palette().view, "!");
    }

    // Tag whose right edge is at `right`, centred on `y`.
    canvas::Aabb overlay_tag(ImDrawList* dl, float right, float y, char const* text, ui::Tone tone)
    {
        ui::ToneColours const& colours = tone_colours(tone);
        ImVec2 const label = ImGui::CalcTextSize(text);
        float const pad = ui::scaled(5.0f);
        canvas::Aabb const r{ ImVec2{ right - label.x - 2.0f * pad, y - label.y * 0.5f - 1.0f },
                              ImVec2{ right, y + label.y * 0.5f + 1.0f } };
        float const rounding = (r.max.y - r.min.y) * 0.5f;
        dl->AddRectFilled(r.min, r.max, ui::palette().panel2, rounding);
        dl->AddRectFilled(r.min, r.max, colours.fill, rounding);
        dl->AddRect(r.min, r.max, colours.border, rounding);
        dl->AddText(ImVec2{ r.min.x + pad, r.min.y + 1.0f }, colours.text, text);
        return r;
    }

    void overlay_tooltip(std::string const& text)
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ui::scaled(360.0f));
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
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
        std::optional<ProblemFix> fix = fix_for(problem, doc.graph, registry);
        if (not fix.has_value() or not ui::small_button("Fix", ui::Look::primary, {}, fix->label))
        {
            return {};
        }
        doc.command_stack.push(std::move(fix->command), doc.graph);
        doc.dirty      = true;
        doc.lint_dirty = true;
        doc.adapter.rebuild();
        return fix->label;
    }

    float problem_fix_width()
    {
        return ImGui::CalcTextSize("Fix").x + 2.0f * ui::scaled(7.0f);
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

        float buttons(bool fixable) const
        {
            float w = ImGui::CalcTextSize("x").x + 2.0f * button_pad.x;
            if (fixable)
            {
                w += problem_fix_width() + spacing;
            }
            return w;
        }

        ImVec2 natural(Diagnostic const& d, bool fixable) const
        {
            float const w = 2.0f * (pad.x + ImGui::GetStyle().ChildBorderSize) + glyph + spacing
                          + ImGui::CalcTextSize(d.message.c_str()).x + spacing + buttons(fixable);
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
        bool const fixable = fix_for(d, doc.graph, registry).has_value();
        float const buttons = m.buttons(fixable);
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
            overlay_glyph(ImGui::GetWindowDrawList(),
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
            if (fixable)
            {
                std::string const fixed = problem_fix_button(doc, d, registry);
                if (not fixed.empty())
                {
                    result.fixed = fixed;
                }
                ImGui::SameLine();
            }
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
    void draw_problem_popup(Document& doc, NodeRegistry const& registry,
                            std::vector<Diagnostic const*> const& problems, OverlayResult& result)
    {
        if (not ImGui::BeginPopup("##problem_popup"))
        {
            return;
        }
        result.hovered = true;
        float const glyph = ImGui::GetTextLineHeight();
        int row = 0;
        for (Diagnostic const* d : problems)
        {
            if (d->node_id != doc.problem_popup)
            {
                continue;
            }
            ImGui::PushID(row++);
            ImVec2 const p = ImGui::GetCursorScreenPos();
            overlay_glyph(ImGui::GetWindowDrawList(), ImVec2{ p.x + glyph * 0.5f, p.y + glyph * 0.5f }, glyph * 0.85f,
                          d->severity());
            ImGui::Dummy(ImVec2{ glyph, glyph });
            ImGui::SameLine();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui::scaled(360.0f));
            ImGui::TextUnformatted(d->message.c_str());
            ImGui::PopTextWrapPos();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + glyph + ImGui::GetStyle().ItemSpacing.x);
            std::string const fixed = problem_fix_button(doc, *d, registry);
            if (not fixed.empty())
            {
                result.fixed = fixed;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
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
        float const  header_h = doc.editor.layout().header_height * doc.editor.zoom();

        std::vector<OverlayNode> nodes;
        for (canvas::Node const& cn : doc.adapter.nodes())
        {
            if (cn.shape != canvas::Shape::Rect)
            {
                continue;
            }
            canvas::Aabb const a = canvas::node_aabb(cn, doc.editor.layout());
            canvas::Aabb const r{ doc.editor.canvas_to_screen(a.min), doc.editor.canvas_to_screen(a.max) };
            canvas::Aabb const h{ r.min, ImVec2{ r.max.x, std::min(r.max.y, r.min.y + header_h) } };
            nodes.push_back(OverlayNode{ NodeId(cn.id.v), r, h });
        }

        if (not options.highlight_profile.empty())
        {
            overlay_highlight(doc, registry, options.highlight_profile, nodes);
        }

        std::vector<Diagnostic const*> problems;
        for (auto const* list : { &doc.lint_diagnostics, &doc.diagnostics })
        {
            for (Diagnostic const& d : *list)
            {
                if (d.severity() != Diagnostic::Severity::Info and doc.graph.find_node(d.node_id) != nullptr)
                {
                    problems.push_back(&d);
                }
            }
        }
        std::unordered_set<std::string> keys;
        for (Diagnostic const* d : problems)
        {
            keys.insert(problem_key(*d));
        }
        std::erase_if(doc.pinned_problems, [&](std::string const& key) { return keys.count(key) == 0; });

        float const glyph = ImGui::GetTextLineHeight();
        float const gap   = ui::scaled(3.0f);
        OverlayRoom room{ overlay_rect(vp.origin_screen, vp.size_screen), nodes, {}, glyph + gap };
        CalloutMetrics const metrics;

        // Placed before the badges so a badge knows its callout found no room.
        std::vector<Callout>        callouts;
        std::unordered_set<NodeId>  collapsed;
        for (Diagnostic const* d : problems)
        {
            if (not options.callouts or not callout_shown(doc, *d))
            {
                continue;
            }
            auto const node = std::find_if(nodes.begin(), nodes.end(),
                                           [&](OverlayNode const& n) { return n.id == d->node_id; });
            if (node == nodes.end())
            {
                continue;
            }
            ImVec2 const natural = metrics.natural(*d, fix_for(*d, doc.graph, registry).has_value());
            bool const pinned = doc.pinned_problems.count(problem_key(*d)) > 0;
            std::optional<canvas::Aabb> spot = overlay_place(*node, natural, metrics.narrow, false, room);
            if (not spot.has_value() and pinned)
            {
                spot = overlay_place(*node, natural, metrics.narrow, true, room);
            }
            if (not spot.has_value())
            {
                collapsed.insert(d->node_id);
                continue;
            }
            room.callouts.push_back(*spot);
            callouts.push_back(Callout{ d, *spot });
        }

        std::array<Diagnostic::Severity, 2> const severities{ Diagnostic::Severity::Error,
                                                               Diagnostic::Severity::Warning };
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
            for (Diagnostic::Severity severity : severities)
            {
                if (not options.problems)
                {
                    break;
                }
                std::string text;
                for (Diagnostic const* d : problems)
                {
                    if (d->node_id != n.id or d->severity() != severity)
                    {
                        continue;
                    }
                    if (not text.empty())
                    {
                        text += "\n";
                    }
                    text += d->message;
                }
                if (text.empty())
                {
                    continue;
                }
                ImVec2 const centre{ right - glyph * 0.5f, y };
                overlay_glyph(dl, centre, glyph, severity);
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
                    overlay_tooltip(text);
                }
                if (not options.callouts or not click_ok)
                {
                    continue;
                }
                bool fits = not no_room;
                for (Diagnostic const* d : problems)
                {
                    if (not fits or d->node_id != n.id or d->severity() != severity or callout_shown(doc, *d))
                    {
                        continue;
                    }
                    ImVec2 const natural = metrics.natural(*d, fix_for(*d, doc.graph, registry).has_value());
                    fits = overlay_place(n, natural, metrics.narrow, true, room).has_value();
                }
                if (not fits)
                {
                    doc.problem_popup = n.id;
                    ImGui::OpenPopup("##problem_popup");
                    continue;
                }
                for (Diagnostic const* d : problems)
                {
                    if (d->node_id == n.id and d->severity() == severity)
                    {
                        doc.dismissed_problems.erase(problem_key(*d));
                        doc.pinned_problems.insert(problem_key(*d));
                    }
                }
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
            else if (not doc.adapter.observed(n.id))
            {
                tag = "idle";
                tip = "Running — nothing observed depends on it in profile " + doc.active_profile;
            }
            if (tag == nullptr)
            {
                continue;
            }
            canvas::Aabb const r = overlay_tag(dl, right - gap, y - glyph * 0.5f - gap, tag, tone);
            if (hover_ok and r.contains(mouse))
            {
                result.hovered = true;
                overlay_tooltip(tip);
            }
        }

        draw_problem_popup(doc, registry, problems, result);
        for (Callout const& callout : callouts)
        {
            draw_callout(doc, registry, callout, metrics, result);
        }
        return result;
    }
}
