#include <algorithm>
#include <cfloat>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "piper/app/panels/inspector_panel.h"
#include "piper/app/panels/mode_picker.h"
#include "piper/app/profile_summary.h"
#include "piper/app/ui.h"

#include "piper/attribute.h"
#include "piper/commands.h"
#include "piper/modes.h"
#include "piper/node_type.h"

namespace piper::studio
{
    std::string mode_name_blocker(std::vector<std::string> const& modes, std::string const& name)
    {
        if (name.empty())
        {
            return "Type a mode name";
        }
        if (name == "disable")
        {
            return "'disable' is reserved: every node has it";
        }
        if (std::find(modes.begin(), modes.end(), name) != modes.end())
        {
            return "Mode '" + name + "' already exists";
        }
        return {};
    }

    bool InspectorPanel::draw_modes(piper::Graph&          graph,
                                    piper::CommandStack&   stack,
                                    piper::Node const&     node,
                                    piper::NodeType const* type)
    {
        std::vector<std::string> const modes = node.modes;

        ImGui::Separator();
        if (not ImGui::CollapsingHeader("Modes", ImGuiTreeNodeFlags_DefaultOpen))
        {
            return false;
        }

        std::unique_ptr<Command> cmd;
        for (std::size_t i = 0; i < modes.size(); ++i)
        {
            ImGui::PushID(int(i));
            bool locked = false;
            if (type != nullptr)
            {
                locked = std::find(type->modes.begin(), type->modes.end(), modes[i]) != type->modes.end();
            }
            if (locked)
            {
                ImGui::TextUnformatted(modes[i].c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("(type)");
            }
            else
            {
                std::string renamed = modes[i];
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::InputText("##mode", &renamed, ImGuiInputTextFlags_EnterReturnsTrue)
                    and mode_name_blocker(modes, renamed).empty())
                {
                    cmd = std::make_unique<RenameNodeModeCommand>(node.id, modes[i], renamed);
                }
                ImGui::SameLine();
                std::string remove_reason;
                if (modes.size() == 1)
                {
                    remove_reason = "A node keeps at least one mode besides 'disable'";
                }
                if (ui::small_button("x", ui::Look::plain, remove_reason, "Remove this mode"))
                {
                    cmd = std::make_unique<RemoveNodeModeCommand>(node.id, modes[i]);
                }
            }
            ImGui::PopID();
        }
        ImGui::TextDisabled("disable");

        ImGui::SetNextItemWidth(160.0f);
        ImGui::InputTextWithHint("##new_mode", "new mode", &new_mode_);
        ImGui::SameLine();
        if (ui::button("Add mode", ui::Look::plain, mode_name_blocker(modes, new_mode_)))
        {
            cmd = std::make_unique<AddNodeModeCommand>(node.id, new_mode_);
            new_mode_.clear();
        }

        if (cmd == nullptr)
        {
            return false;
        }
        stack.push(std::move(cmd), graph);
        return true;
    }

    bool InspectorPanel::draw_profile_mode(piper::Graph&              graph,
                                           piper::NodeRegistry const& registry,
                                           piper::CommandStack&       stack,
                                           piper::Node const&         node,
                                           piper::Profile const&      profile)
    {
        std::unique_ptr<Command> cmd;
        std::string const current = mode_in(profile, node.id);

        ImGui::Separator();
        ui::section(("Mode in profile " + profile.name).c_str());
        ui::row("mode");
        if (std::string mode = current; mode_combo("##profile_mode", node, registry, mode))
        {
            cmd = std::make_unique<SetNodeModeCommand>(profile.name, node.id, mode);
        }
        if (current == "disable")
        {
            ui::note("Disabled: not run, its outputs hold their last value.");
        }

        std::vector<std::string> modes = modes_of(node, registry);
        modes.pop_back();
        bool const any_member = std::ranges::find(node.attrs, AttributeSpec::Role::Member, &Attribute::role)
                             != node.attrs.end();
        if (any_member and modes.size() > 1)
        {
            ImGuiTableFlags const flags = ImGuiTableFlags_BordersInner | ImGuiTableFlags_SizingStretchSame;
            if (ImGui::BeginTable("##mode_values", int(modes.size()) + 1, flags))
            {
                ImU32 const highlight = ui::palette().tone_info.fill;
                ImGui::TableSetupColumn("member");
                for (auto const& mode : modes)
                {
                    ImGui::TableSetupColumn(mode.c_str());
                }
                ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
                for (int column = 0; column <= int(modes.size()); ++column)
                {
                    ImGui::TableSetColumnIndex(column);
                    if (column > 0 and modes[std::size_t(column - 1)] == current)
                    {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, highlight);
                    }
                    ImGui::TableHeader(ImGui::TableGetColumnName(column));
                }
                for (auto const& a : node.attrs)
                {
                    if (a.role != AttributeSpec::Role::Member)
                    {
                        continue;
                    }
                    ImGui::PushID(a.name.c_str());
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(a.name.c_str());
                    for (std::size_t m = 0; m < modes.size(); ++m)
                    {
                        ImGui::TableSetColumnIndex(int(m) + 1);
                        if (modes[m] == current)
                        {
                            ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, highlight);
                        }
                        auto const it = a.mode_overloads.find(modes[m]);
                        std::string current_value;
                        if (it != a.mode_overloads.end())
                        {
                            current_value = it->second;
                        }
                        std::string text = current_value;
                        ImGui::PushID(int(m));
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (ImGui::InputTextWithHint("##value", a.value.c_str(), &text,
                                                     ImGuiInputTextFlags_EnterReturnsTrue)
                            and text != current_value)
                        {
                            std::optional<std::string> value;
                            if (not text.empty())
                            {
                                value = text;
                            }
                            cmd = std::make_unique<SetModeOverloadCommand>(node.id, a.name, modes[m], value);
                        }
                        ImGui::SetItemTooltip("%s in mode %s; empty uses the default (%s)",
                                              a.name.c_str(), modes[m].c_str(), a.value.c_str());
                        ImGui::PopID();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            std::string const legend = "Value per mode; the highlighted column is the mode " + profile.name
                                     + " uses. Empty cells use the member default.";
            ui::note(legend.c_str());
        }

        if (cmd == nullptr)
        {
            return false;
        }
        stack.push(std::move(cmd), graph);
        return true;
    }
}
