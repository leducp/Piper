#include <algorithm>
#include <vector>

#include <imgui.h>

#include "piper/app/panels/mode_picker.h"
#include "piper/app/ui.h"

#include "piper/modes.h"

namespace piper::studio
{
    std::string mode_label(std::string const& mode)
    {
        if (mode == "disable")
        {
            return "disable (not run)";
        }
        if (mode.empty())
        {
            return "(unset)";
        }
        return mode;
    }

    bool draw_mode_items(piper::Node const&         node,
                         piper::NodeRegistry const& registry,
                         std::string&               mode)
    {
        std::string const current = mode;
        for (auto const& candidate : piper::modes_of(node, registry))
        {
            if (ImGui::Selectable(mode_label(candidate).c_str(), candidate == current))
            {
                mode = candidate;
            }
        }
        return mode != current;
    }

    bool mode_combo(char const*                label,
                    piper::Node const&         node,
                    piper::NodeRegistry const& registry,
                    std::string&               mode)
    {
        std::vector<std::string> const modes = piper::modes_of(node, registry);
        bool const known = std::find(modes.begin(), modes.end(), mode) != modes.end();
        ImU32 colour = ui::palette().ink;
        if (mode == "disable")
        {
            colour = ui::palette().tone_bad.text;
        }
        else if (not known)
        {
            colour = ui::palette().warn;
        }
        std::string const preview = mode_label(mode);
        // The popup begins inside the pushed colour, so it must end inside it too.
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        if (ImGui::BeginCombo(label, preview.c_str()))
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::palette().ink);
            bool const picked = draw_mode_items(node, registry, mode);
            ImGui::PopStyleColor();
            ImGui::EndCombo();
            ImGui::PopStyleColor();
            return picked;
        }
        ImGui::PopStyleColor();
        if (mode.empty())
        {
            ImGui::SetItemTooltip("No mode in this profile yet");
        }
        else if (not known)
        {
            ImGui::SetItemTooltip("This node does not declare mode '%s'", mode.c_str());
        }
        return false;
    }
}
