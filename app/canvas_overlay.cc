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
    };

    canvas::Aabb overlay_rect(ImVec2 at, ImVec2 size)
    {
        return canvas::Aabb{ at, ImVec2{ at.x + size.x, at.y + size.y } };
    }

    // Right of the node, then left, below, above: the first spot inside the
    // view that covers no node and no other callout; else below, kept in view.
    ImVec2 overlay_place(canvas::Aabb const& node, ImVec2 size, canvas::Aabb const& view,
                         std::vector<canvas::Aabb> const& taken)
    {
        float const gap = ui::scaled(8.0f);
        std::array<ImVec2, 6> const candidates{
            ImVec2{ node.max.x + gap, node.min.y },
            ImVec2{ node.min.x - gap - size.x, node.min.y },
            ImVec2{ node.min.x, node.max.y + gap },
            ImVec2{ node.max.x - size.x, node.max.y + gap },
            ImVec2{ node.min.x, node.min.y - gap - size.y },
            ImVec2{ node.max.x - size.x, node.min.y - gap - size.y },
        };
        for (ImVec2 const at : candidates)
        {
            canvas::Aabb const r = overlay_rect(at, size);
            if (not view.contains(r.min) or not view.contains(r.max))
            {
                continue;
            }
            bool free = true;
            for (canvas::Aabb const& t : taken)
            {
                if (t.intersects(r))
                {
                    free = false;
                    break;
                }
            }
            if (free)
            {
                return at;
            }
        }
        float x = std::max(view.min.x, std::min(node.min.x, view.max.x - size.x));
        if (node.max.x < view.min.x or node.min.x > view.max.x)
        {
            x = node.min.x;
        }
        return ImVec2{ x, node.max.y + gap };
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
        canvas::Aabb const view = overlay_rect(vp.origin_screen, vp.size_screen);

        std::vector<OverlayNode>  nodes;
        std::vector<canvas::Aabb> taken;
        for (canvas::Node const& cn : doc.adapter.nodes())
        {
            if (cn.shape != canvas::Shape::Rect)
            {
                continue;
            }
            canvas::Aabb const a = canvas::node_aabb(cn, doc.editor.layout());
            canvas::Aabb const r{ doc.editor.canvas_to_screen(a.min), doc.editor.canvas_to_screen(a.max) };
            nodes.push_back(OverlayNode{ NodeId(cn.id.v), r });
            taken.push_back(r);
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
                canvas::Aabb const r = overlay_rect(ImVec2{ right - glyph, y - glyph * 0.5f }, ImVec2{ glyph, glyph });
                right -= glyph + gap;
                if (not r.contains(mouse))
                {
                    continue;
                }
                if (hover_ok)
                {
                    result.hovered = true;
                    if (options.callouts)
                    {
                        text += "\n\nClick to show it next to the node.";
                    }
                    overlay_tooltip(text);
                }
                if (not options.callouts or not click_ok)
                {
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

        if (not options.callouts)
        {
            return result;
        }

        ImGuiStyle const& style = ImGui::GetStyle();
        ImVec2 const button_pad{ ui::scaled(7.0f), ui::scaled(2.0f) };
        ImVec2 const pad{ ui::scaled(4.0f), ui::scaled(3.0f) };
        float const height = glyph + 2.0f * (button_pad.y + pad.y + style.ChildBorderSize);
        float const spacing = ui::scaled(5.0f);
        bool fixed = false;
        for (Diagnostic const* d : problems)
        {
            std::string const key = problem_key(*d);
            bool const error = d->severity() == Diagnostic::Severity::Error;
            auto const dismissed = doc.dismissed_problems.find(key);
            bool shown = doc.pinned_problems.count(key) > 0;
            if (error and (dismissed == doc.dismissed_problems.end() or dismissed->second != d->message))
            {
                shown = true;
            }
            auto const node = std::find_if(nodes.begin(), nodes.end(),
                                           [&](OverlayNode const& n) { return n.id == d->node_id; });
            if (not shown or node == nodes.end())
            {
                continue;
            }
            std::optional<ProblemFix> fix = fix_for(*d, doc.graph, registry);
            float buttons = ImGui::CalcTextSize("x").x + 2.0f * button_pad.x;
            if (fix.has_value())
            {
                buttons += ImGui::CalcTextSize("Fix").x + 2.0f * button_pad.x + spacing;
            }
            float const natural = 2.0f * (pad.x + style.ChildBorderSize) + glyph + spacing
                                + ImGui::CalcTextSize(d->message.c_str()).x + spacing + buttons;
            ImVec2 const size{ std::clamp(natural, ui::scaled(160.0f), ui::scaled(380.0f)), height };
            ImVec2 const at = overlay_place(node->rect, size, view, taken);
            taken.push_back(overlay_rect(at, size));

            ui::Tone const tone = ui::severity_tone(d->severity());
            ImGui::SetCursorScreenPos(at);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::palette().panel2);
            ImGui::PushStyleColor(ImGuiCol_Border, ui::tone_colour(tone));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::scaled(6.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, button_pad);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ spacing, style.ItemSpacing.y });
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
                              ImVec2{ p.x + glyph * 0.5f, p.y + button_pad.y + glyph * 0.5f },
                              glyph * 0.85f, d->severity());
                ImGui::Dummy(ImVec2{ glyph, glyph });
                ImGui::SameLine();

                float const right_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
                float const text_w  = ImGui::GetContentRegionAvail().x - buttons - spacing;
                ImGui::TextUnformatted(overlay_ellipsize(d->message, text_w).c_str());
                ImGui::SetItemTooltip("%s", d->message.c_str());
                ImGui::SameLine();
                ImGui::SetCursorScreenPos(ImVec2{ right_x - buttons, ImGui::GetCursorScreenPos().y });
                if (fix.has_value() and ui::small_button("Fix", ui::Look::primary, {}, fix->label)
                    and not fixed)
                {
                    doc.command_stack.push(std::move(fix->command), doc.graph);
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    doc.adapter.rebuild();
                    result.fixed = fix->label;
                    fixed        = true;
                }
                if (fix.has_value())
                {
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
                        doc.dismissed_problems[key] = d->message;
                    }
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(4);
            ImGui::PopStyleColor(2);
        }
        return result;
    }
}
