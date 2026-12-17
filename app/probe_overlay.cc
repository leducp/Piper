#include <cmath>
#include <cstdio>
#include <string>

#include <imgui.h>

#include "piper/app/probe_overlay.h"
#include "piper/app/ui.h"
#include "piper/canvas/cull.h"

namespace piper::studio
{
    struct Wire
    {
        canvas::BezierPoints curve;
        bool                 valid{false};
    };

    Wire wire_of(Document const& doc, canvas::Link const& link)
    {
        std::optional<ImVec2> const a = doc.editor.pin_screen_pos(link.from);
        std::optional<ImVec2> const b = doc.editor.pin_screen_pos(link.to);
        if (not a.has_value() or not b.has_value())
        {
            return {};
        }
        float const strength = doc.editor.style().link_bezier_strength * doc.editor.zoom();
        return Wire{ canvas::link_bezier(*a, *b, strength), true };
    }

    ImVec2 curve_point(canvas::BezierPoints const& c, float t)
    {
        float const u = 1.0f - t;
        float const w0 = u * u * u;
        float const w1 = 3.0f * u * u * t;
        float const w2 = 3.0f * u * t * t;
        float const w3 = t * t * t;
        return ImVec2{ w0 * c.a.x + w1 * c.c1.x + w2 * c.c2.x + w3 * c.b.x,
                       w0 * c.a.y + w1 * c.c1.y + w2 * c.c2.y + w3 * c.b.y };
    }

    std::string probe_value_text(double value)
    {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.6g", value);
        return buf;
    }

    // Numbered disc in the channel's colour; true when the mouse is over it.
    bool draw_clip(ImDrawList* dl, ImVec2 centre, std::size_t number, ImU32 colour)
    {
        float const r = ImGui::GetTextLineHeight() * 0.55f;
        dl->AddCircleFilled(centre, r + ui::scaled(2.0f), ui::palette().view);
        dl->AddCircleFilled(centre, r, colour);
        std::string const text = std::to_string(number);
        ImVec2 const size = ImGui::CalcTextSize(text.c_str());
        dl->AddText(ImVec2{ centre.x - size.x * 0.5f, centre.y - size.y * 0.5f }, ui::palette().view, text.c_str());
        ImVec2 const mouse = ImGui::GetMousePos();
        float const dx = mouse.x - centre.x;
        float const dy = mouse.y - centre.y;
        return dx * dx + dy * dy <= (r + ui::scaled(2.0f)) * (r + ui::scaled(2.0f));
    }

    // A probe pen whose tip is at `tip`.
    void draw_probe_tip(ImVec2 tip, ImU32 colour)
    {
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        ImVec2 const d{ 0.7071f, -0.7071f };
        auto const at = [&](float k) { return ImVec2{ tip.x + d.x * ui::scaled(k), tip.y + d.y * ui::scaled(k) }; };
        ImU32 const dark = ui::palette().view;
        dl->AddLine(tip, at(10.0f), dark, ui::scaled(4.0f));
        dl->AddLine(tip, at(10.0f), ui::palette().ink, ui::scaled(2.0f));
        dl->AddLine(at(10.0f), at(28.0f), dark, ui::scaled(10.0f));
        dl->AddLine(at(10.5f), at(27.5f), colour, ui::scaled(7.0f));
        dl->AddCircleFilled(tip, ui::scaled(1.5f), ui::palette().ink);
    }

    ProbeOverlayResult draw_probe_overlay(Document& doc, bool probing)
    {
        ProbeOverlayResult result;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        bool const hover_ok = ImGui::IsWindowHovered();
        // The canvas takes the active id on the click frame itself.
        bool const click_ok = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
                          and ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        auto const links = doc.adapter.links();
        scope::Scope const& sc = doc.scope;

        for (std::size_t i = 0; i < sc.channels.size(); ++i)
        {
            scope::Channel const& channel = sc.channels[i];
            Probes::Entry const* entry = doc.probes.find(channel.name);
            if (not channel.probe or entry == nullptr)
            {
                continue;
            }
            canvas::PinId const pin = doc.adapter.ref_to_pin_id(PinRef{ entry->probe.node, entry->probe.pin });
            std::vector<ImVec2> spots;
            for (canvas::Link const& link : links)
            {
                Wire const wire = wire_of(doc, link);
                if (link.from == pin and wire.valid)
                {
                    spots.push_back(curve_point(wire.curve, 0.5f));
                }
            }
            if (spots.empty())
            {
                if (std::optional<ImVec2> const at = doc.editor.pin_screen_pos(pin))
                {
                    spots.push_back(ImVec2{ at->x + ImGui::GetTextLineHeight(), at->y });
                }
            }
            for (ImVec2 const spot : spots)
            {
                if (not draw_clip(dl, spot, i + 1, scope::channel_colour(channel)) or not hover_ok)
                {
                    continue;
                }
                result.hovered = true;
                ImGui::SetTooltip("Channel %zu: %s\nClick to remove the probe.", i + 1, entry->name.c_str());
                if (click_ok)
                {
                    result.remove = entry->probe;
                }
            }
        }

        canvas::LinkId const hovered = doc.editor.hovered_link();
        if (not probing or result.hovered or not hover_ok or hovered == canvas::invalid_link_id
            or ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        {
            return result;
        }
        canvas::Link const* link = nullptr;
        for (canvas::Link const& l : links)
        {
            if (l.id == hovered)
            {
                link = &l;
            }
        }
        if (link == nullptr)
        {
            return result;
        }
        std::optional<Probe> const probe = probe_at(doc.graph, doc.adapter.pin_id_to_ref(link->from));
        if (not probe.has_value())
        {
            return result;
        }
        result.hovered = true;
        Wire const wire = wire_of(doc, *link);
        if (wire.valid)
        {
            dl->AddBezierCubic(wire.curve.a, wire.curve.c1, wire.curve.c2, wire.curve.b,
                               ui::palette().ink, ui::scaled(1.5f) * std::max(doc.editor.zoom(), 1.0f));
        }

        std::string const name = probe_name(doc.graph, *probe);
        std::string const blocker = probe_blocker(doc.graph, *probe);
        std::string value_line = name;
        if (blocker.empty() and doc.engine_running and doc.engine != nullptr)
        {
            ProbeReader const reader = probe_reader(*doc.engine, doc.graph, *probe);
            if (reader.read)
            {
                value_line += " = " + probe_value_text(reader.read());
            }
            else
            {
                value_line += ": " + reader.error;
            }
        }
        else if (blocker.empty())
        {
            value_line += " = ? (Run the engine to read it)";
        }

        std::string action = "Click to probe it on the scope.";
        Probes::Entry const* entry = doc.probes.find(*probe);
        if (not blocker.empty())
        {
            action = "Cannot probe: " + blocker + ".";
        }
        else if (entry != nullptr)
        {
            action = "Already on the scope: click its clip to remove it.";
        }

        std::vector<scope::Channel> const& channels = sc.channels;
        ImU32 colour = ui::palette().channels[scope::free_colour(channels) % ui::palette().channels.size()];
        for (scope::Channel const& c : channels)
        {
            if (entry != nullptr and c.probe and c.name == entry->name)
            {
                colour = scope::channel_colour(c);
            }
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        draw_probe_tip(ImGui::GetMousePos(), colour);
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(value_line.c_str());
        ui::muted(action.c_str());
        ImGui::EndTooltip();
        if (click_ok and entry == nullptr)
        {
            result.add = *probe;
        }
        return result;
    }
}
