#include <cfloat>
#include <memory>
#include <string>

#include <imgui.h>

#include "piper/app/panels/profiles_panel.h"
#include "piper/app/panels/mode_picker.h"
#include "piper/app/ui.h"

#include "piper/commands.h"
#include "piper/modes.h"
#include "piper/profile.h"

namespace piper::studio
{
    std::string profile_add_blocker(piper::Graph const& graph, std::string const& name)
    {
        if (name.empty())
        {
            return "Type a profile name";
        }
        for (auto const& profile : graph.profiles())
        {
            if (profile.name == name)
            {
                return "Profile '" + name + "' already exists";
            }
        }
        return {};
    }

    bool ProfilesPanel::draw(piper::Graph&              graph,
                             piper::NodeRegistry const& registry,
                             piper::CommandStack&       stack,
                             std::string&               active_profile)
    {
        bool dirty = false;

        ImGui::TextUnformatted("Profiles");
        ImGui::Separator();
        ImGui::SetNextItemWidth(ui::scaled(140.0f));
        ImGui::InputTextWithHint("##new_profile", "new profile", add_buf_.data(), add_buf_.size());
        ImGui::SameLine();
        std::string const add_reason = profile_add_blocker(graph, add_buf_.data());
        if (ui::button("Add profile", ui::Look::plain, add_reason))
        {
            piper::Profile profile;
            profile.name = add_buf_.data();
            fill_missing_modes(profile, graph, registry);
            stack.push(std::make_unique<AddProfileCommand>(profile), graph);
            dirty = true;
            add_buf_.fill('\0');
        }
        ImGui::Separator();

        std::string to_remove;
        for (auto const& profile : graph.profiles())
        {
            ImGui::PushID(profile.name.c_str());

            bool const is_active = (profile.name == active_profile);
            std::string header = profile.name;
            if (is_active)
            {
                header += "  (active)";
            }
            if (profile.name == graph.default_profile_name())
            {
                header += "  (default)";
            }
            header += "###fold";

            ImGuiTreeNodeFlags header_flags = ImGuiTreeNodeFlags_None;
            if (is_active)
            {
                header_flags = ImGuiTreeNodeFlags_DefaultOpen;
            }
            if (ImGui::CollapsingHeader(header.c_str(), header_flags))
            {
                std::string active_reason;
                if (is_active)
                {
                    active_reason = "Already the active profile";
                }
                if (ui::small_button("Set active", ui::Look::plain, active_reason))
                {
                    active_profile = profile.name;
                    dirty = true;
                }
                bool const is_default = (profile.name == graph.default_profile_name());
                std::string default_reason;
                std::string delete_reason;
                if (is_default)
                {
                    default_reason = "Already the default profile";
                    delete_reason  = "The default profile cannot be deleted: make another profile the default first";
                }
                ImGui::SameLine();
                if (ui::small_button("Set default", ui::Look::plain, default_reason))
                {
                    stack.push(std::make_unique<SetDefaultProfileCommand>(profile.name), graph);
                    dirty = true;
                }
                ImGui::SameLine();
                if (ui::small_button("Delete", ui::Look::plain, delete_reason))
                {
                    to_remove = profile.name;
                }

                ImGuiTableFlags const flags = ImGuiTableFlags_RowBg
                                            | ImGuiTableFlags_BordersInnerV
                                            | ImGuiTableFlags_SizingStretchProp;
                if (ImGui::BeginTable("##modes", 2, flags))
                {
                    ImGui::TableSetupColumn("step", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                    ImGui::TableSetupColumn("mode", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                    for (auto const& node : graph.nodes())
                    {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextUnformatted(node.name.c_str());
                        ImGui::TableSetColumnIndex(1);

                        std::string current_mode;
                        auto const it = profile.per_node.find(node.id);
                        if (it != profile.per_node.end())
                        {
                            current_mode = it->second;
                        }

                        ImGui::PushID(int(node.id));
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (auto picked = mode_combo("##mode", node, registry, current_mode))
                        {
                            stack.push(std::make_unique<SetNodeModeCommand>(
                                           profile.name, node.id, *picked),
                                       graph);
                            dirty = true;
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::PopID();
        }

        if (not to_remove.empty())
        {
            stack.push(std::make_unique<RemoveProfileCommand>(to_remove), graph);
            if (active_profile == to_remove)
            {
                active_profile = graph.default_profile_name();
            }
            dirty = true;
        }
        return dirty;
    }
}
