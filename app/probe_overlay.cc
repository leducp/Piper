#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include "piper/app/probe_overlay.h"
#include "piper/app/ui.h"
#include "piper/canvas/cull.h"

namespace piper::studio
{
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
        // The canvas takes the active id on the click frame itself.
        bool const hover_ok = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
                          and not ImGui::IsMouseDragging(ImGuiMouseButton_Left);
        bool const click_ok = hover_ok and ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        auto const links = doc.adapter.links();
        scope::Scope const& sc = doc.scope;

        struct Clip
        {
            std::size_t          channel;
            Probes::Entry const* entry;
            canvas::PinId        pin;
        };
        std::vector<Clip> clips;
        // Middle of each wire leaving a probed pin.
        std::unordered_map<uint64_t, std::vector<ImVec2>> spots_by_pin;
        for (std::size_t i = 0; i < sc.channels.size(); ++i)
        {
            Probes::Entry const* entry = doc.probes.find_channel(sc.channels[i].signal.id);
            if (entry == nullptr)
            {
                continue;
            }
            canvas::PinId const pin = doc.adapter.ref_to_pin_id(PinRef{ entry->probe.node, entry->probe.pin });
            clips.push_back(Clip{ i, entry, pin });
            spots_by_pin[pin.v];
        }
        for (canvas::Link const& link : links)
        {
            auto const it = spots_by_pin.find(link.from.v);
            if (it == spots_by_pin.end())
            {
                continue;
            }
            if (std::optional<canvas::BezierPoints> const curve = doc.editor.link_curve(link))
            {
                it->second.push_back(canvas::bezier_at(*curve, 0.5f));
            }
        }
        for (Clip const& clip : clips)
        {
            scope::Channel const& channel = sc.channels[clip.channel];
            std::vector<ImVec2>& spots = spots_by_pin[clip.pin.v];
            if (spots.empty())
            {
                if (std::optional<ImVec2> const at = doc.editor.pin_screen_pos(clip.pin))
                {
                    spots.push_back(ImVec2{ at->x + ImGui::GetTextLineHeight(), at->y });
                }
            }
            for (ImVec2 const spot : spots)
            {
                if (not draw_clip(dl, spot, clip.channel + 1, scope::channel_colour(channel)) or not hover_ok)
                {
                    continue;
                }
                result.hovered = true;
                ImGui::SetTooltip("Channel %zu: %s\nClick to remove the probe.", clip.channel + 1,
                                  clip.entry->name.c_str());
                if (click_ok)
                {
                    result.remove = clip.entry->probe;
                }
            }
        }

        canvas::LinkId const hovered = doc.editor.hovered_link();
        if (not probing or result.hovered or not hover_ok or hovered == canvas::invalid_link_id)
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
        ProbeTarget const target = probe_at(doc.graph, doc.adapter.pin_id_to_ref(link->from));
        result.hovered = true;
        if (std::optional<canvas::BezierPoints> const curve = doc.editor.link_curve(*link))
        {
            dl->AddBezierCubic(curve->a, curve->c1, curve->c2, curve->b, ui::palette().ink,
                               ui::scaled(1.5f) * std::max(doc.editor.zoom(), 1.0f));
        }

        std::string const& blocker = target.blocker;
        std::string value_line = "?";
        Probes::Entry const* entry = nullptr;
        if (target.probe.has_value())
        {
            value_line = probe_name(doc.graph, *target.probe);
            entry      = doc.probes.find(*target.probe);
        }
        if (blocker.empty() and doc.engine_running and doc.engine != nullptr)
        {
            ProbeReader const reader = probe_reader(*doc.engine, doc.graph, *target.probe);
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
            if (entry != nullptr and c.signal.id == probe_channel_id(entry->probe))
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
        if (click_ok and entry == nullptr and blocker.empty())
        {
            result.add = target.probe;
        }
        return result;
    }
}
