#include <algorithm>
#include <cfloat>
#include <memory>
#include <string>

#include <imgui.h>

#include "piper/app/panels/profiles_panel.h"
#include "piper/app/panels/mode_picker.h"
#include "piper/app/profile_summary.h"
#include "piper/app/ui.h"

#include "piper/commands.h"
#include "piper/modes.h"
#include "piper/observed.h"
#include "piper/profile.h"

namespace piper::studio
{
    std::string profile_add_blocker(piper::Graph const& graph, std::string const& name)
    {
        if (name.empty())
        {
            return "Type a profile name";
        }
        if (find_profile(graph, name) != nullptr)
        {
            return "Profile '" + name + "' already exists";
        }
        return {};
    }

    // SameLine when a small button with this label still fits, else a new line.
    void same_line_or_wrap(char const* label)
    {
        float const width = ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * ui::scaled(7.0f);
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < width)
        {
            ImGui::NewLine();
        }
    }

    std::vector<NodeId> ProfilesPanel::listed_nodes(piper::Graph const& graph) const
    {
        std::vector<NodeId> const differing = nodes_differing(graph);
        std::vector<NodeId> added;
        auto const it = added_.find(&graph);
        if (it != added_.end())
        {
            added = it->second;
        }
        std::vector<NodeId> listed;
        for (auto const& node : graph.nodes())
        {
            bool const shown = show_all_
                or std::find(differing.begin(), differing.end(), node.id) != differing.end()
                or std::find(added.begin(), added.end(), node.id) != added.end();
            if (shown)
            {
                listed.push_back(node.id);
            }
        }
        return listed;
    }

    bool ProfilesPanel::draw(piper::Graph&              graph,
                             piper::NodeRegistry const& registry,
                             piper::CommandStack&       stack,
                             std::string&               active_profile)
    {
        ImGui::TextUnformatted("Profiles");
        ImGui::Separator();
        ui::note("Switch the active profile in the top bar.");

        ImGui::Checkbox("Show all nodes", &show_all_);
        ImGui::SetItemTooltip("List every node on the cards, not only those whose mode differs");
        same_line_or_wrap("Add node to profiles...");
        std::vector<NodeId> const listed = listed_nodes(graph);
        std::string add_node_reason;
        if (listed.size() == graph.nodes().size())
        {
            add_node_reason = "Every node is already listed";
        }
        if (ui::small_button("Add node to profiles...", ui::Look::plain, add_node_reason,
                             "List a node on every card to pick its mode"))
        {
            ImGui::OpenPopup("##add_node");
        }
        if (ImGui::BeginPopup("##add_node"))
        {
            for (auto const& node : graph.nodes())
            {
                if (std::find(listed.begin(), listed.end(), node.id) != listed.end())
                {
                    continue;
                }
                ImGui::PushID(int(node.id));
                if (ImGui::Selectable(node.name.c_str()))
                {
                    added_[&graph].push_back(node.id);
                }
                ImGui::PopID();
            }
            ImGui::EndPopup();
        }

        ImGui::SetNextItemWidth(ui::scaled(140.0f));
        ImGui::InputTextWithHint("##new_profile", "new profile", add_buf_.data(), add_buf_.size());
        ImGui::SameLine();
        std::unique_ptr<Command> cmd;
        std::string const add_reason = profile_add_blocker(graph, add_buf_.data());
        if (ui::button("Add profile", ui::Look::plain, add_reason, "Add a profile with every node in its first mode"))
        {
            piper::Profile profile;
            profile.name = add_buf_.data();
            fill_missing_modes(profile, graph, registry);
            cmd = std::make_unique<AddProfileCommand>(profile);
            add_buf_.fill('\0');
        }
        ImGui::Spacing();

        Profile const* base = find_profile(graph, graph.default_profile_name());
        std::string hovered;
        if (base != nullptr)
        {
            for (auto const& profile : graph.profiles())
            {
                if (auto card = draw_card(graph, registry, profile, *base, active_profile, listed, hovered))
                {
                    cmd = std::move(card);
                }
                ImGui::Spacing();
            }
        }
        hovered_ = hovered;
        ui::note("Each card says what its profile changes relative to the ★ default. "
                 "Hover a card to outline those nodes on the canvas; a marked row differs from the default.");

        if (cmd == nullptr)
        {
            return false;
        }
        stack.push(std::move(cmd), graph);
        if (find_profile(graph, active_profile) == nullptr)
        {
            active_profile = graph.default_profile_name();
        }
        return true;
    }

    std::unique_ptr<Command> ProfilesPanel::draw_card(piper::Graph const&        graph,
                                                      piper::NodeRegistry const& registry,
                                                      piper::Profile const&      profile,
                                                      piper::Profile const&      base,
                                                      std::string const&         active_profile,
                                                      std::vector<NodeId> const& listed,
                                                      std::string&               hovered)
    {
        ui::Palette const& palette = ui::palette();
        bool const is_default = profile.name == base.name;
        bool const is_active  = profile.name == active_profile;
        ImU32 border = palette.line;
        if (is_active)
        {
            border = palette.dim;
        }
        if (hovered_ == profile.name)
        {
            border = palette.accent;
        }

        std::unique_ptr<Command> cmd;
        ImGui::PushID(profile.name.c_str());
        ImGui::PushStyleColor(ImGuiCol_Border, border);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.panel2);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ ui::scaled(8.0f), ui::scaled(8.0f) });
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::scaled(6.0f));
        if (ImGui::BeginChild("##card", ImVec2{ 0.0f, 0.0f },
                              ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY))
        {
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
            {
                hovered = profile.name;
            }
            ImGui::TextUnformatted(profile.name.c_str());
            if (is_default)
            {
                ImGui::SameLine();
                ui::pill("★ default", ui::Tone::info);
                ImGui::SetItemTooltip("The other cards are described relative to this profile");
            }
            if (is_active)
            {
                ImGui::SameLine();
                ui::pill("active", ui::Tone::ok);
                ImGui::SetItemTooltip("The profile the canvas shows and Run uses; switch it in the top bar");
            }

            std::string default_reason;
            std::string delete_reason;
            if (is_default)
            {
                default_reason = "Already the ★ default";
                delete_reason  = "The ★ default cannot be deleted: make another profile the default first";
            }
            if (ui::small_button("★ Make default", ui::Look::plain, default_reason,
                                 "Make " + profile.name + " the ★ default: the other cards are then described relative to it"))
            {
                cmd = std::make_unique<SetDefaultProfileCommand>(profile.name);
            }
            same_line_or_wrap("Duplicate");
            if (ui::small_button("Duplicate", ui::Look::plain, {},
                                 "Add a profile that starts as a copy of " + profile.name))
            {
                Profile copy = profile;
                copy.name = duplicate_name(graph, profile.name);
                cmd = std::make_unique<AddProfileCommand>(copy);
            }
            same_line_or_wrap("Delete");
            if (ui::small_button("Delete", ui::Look::plain, delete_reason, "Delete " + profile.name))
            {
                cmd = std::make_unique<RemoveProfileCommand>(profile.name);
            }

            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(profile_summary(graph, registry, profile, base).c_str());
            std::vector<std::string> const off = disabled_names(graph, profile);
            ui::muted("disables:");
            ImGui::SameLine();
            if (off.empty())
            {
                ui::muted("none");
            }
            else
            {
                std::string names;
                for (std::string const& name : off)
                {
                    if (not names.empty())
                    {
                        names += ", ";
                    }
                    names += name;
                }
                ImGui::PushStyleColor(ImGuiCol_Text, palette.tone_bad.text);
                ImGui::TextUnformatted(names.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PopTextWrapPos();

            if (listed.empty())
            {
                ui::note("No node listed. Use Show all nodes or Add node to profiles...");
            }
            else if (ImGui::BeginTable("##modes", 2, ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("node", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn("mode", ImGuiTableColumnFlags_WidthStretch, 1.2f);
                for (NodeId id : listed)
                {
                    Node const* node = graph.find_node(id);
                    if (node == nullptr)
                    {
                        continue;
                    }
                    std::string const mode    = mode_in(profile, id);
                    bool const        differs = not is_default and mode != mode_in(base, id);
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImVec2 const at = ImGui::GetCursorScreenPos();
                    if (differs)
                    {
                        ImGui::GetWindowDrawList()->AddRectFilled(
                            at, ImVec2{ at.x + ui::scaled(2.0f), at.y + ImGui::GetFrameHeight() }, palette.accent);
                    }
                    ImGui::SetCursorScreenPos(ImVec2{ at.x + ui::scaled(6.0f), at.y });
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(node->name.c_str());
                    if (differs)
                    {
                        ImGui::SetItemTooltip("Differs from ★ %s, which uses %s", base.name.c_str(),
                                              mode_label(mode_in(base, id)).c_str());
                    }
                    ImGui::TableSetColumnIndex(1);
                    ImGui::PushID(int(id));
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (auto picked = mode_combo("##mode", *node, registry, mode))
                    {
                        cmd = std::make_unique<SetNodeModeCommand>(profile.name, id, *picked);
                        added_[&graph].push_back(id);
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
        ImGui::PopID();
        return cmd;
    }
}
