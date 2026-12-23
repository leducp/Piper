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
#include "piper/observed.h"
#include "piper/profile.h"
#include "piper/node_type.h"
#include "piper/registry.h"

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

    bool InspectorPanel::draw(piper::Graph&              graph,
                              piper::NodeRegistry const& registry,
                              piper::CommandStack&       stack,
                              HeldEdit&                  held,
                              NodeId                     selected,
                              std::string const&         active_profile)
    {
        ImGui::TextUnformatted("Inspector");
        ImGui::Separator();

        if (selected == invalid_node_id)
        {
            ImGui::TextDisabled("No selection");
            return false;
        }

        // Net label: separate edit path. Labels share the NodeId space
        // with nodes; check for a label first since `find_node` returns
        // null for label IDs.
        if (Label* lbl = graph.find_label_mut(selected); lbl != nullptr)
        {
            bool dirty = false;
            ImGui::PushID(int(selected));
            char const* kind_str = "(sink / out)";
            if (lbl->kind == LabelKind::In) { kind_str = "(source / in)"; }
            ImGui::Text("label %s", kind_str);
            ImGui::Text("id: %llu", (unsigned long long)lbl->id);

            std::string name = lbl->name;
            if (ImGui::InputText("name", &name, ImGuiInputTextFlags_EnterReturnsTrue) and name != lbl->name)
            {
                stack.push(std::make_unique<SetLabelNameCommand>(selected, name), graph);
                dirty = true;
            }

            // Cluster color: SetLabelColorCommand fans out to all
            // labels sharing this name so a Source and its Sinks
            // stay visually grouped.
            float col[4] = {
                float(lbl->color.r()) / 255.0f,
                float(lbl->color.g()) / 255.0f,
                float(lbl->color.b()) / 255.0f,
                float(lbl->color.a()) / 255.0f,
            };
            bool const colour_changed = ImGui::ColorEdit4("color", col, ImGuiColorEditFlags_AlphaBar);
            held.follow_last_item();
            if (colour_changed)
            {
                auto to_byte = [](float x) -> uint8_t
                {
                    if (x <= 0.0f) { return 0; }
                    if (x >= 1.0f) { return 255; }
                    return uint8_t(x * 255.0f + 0.5f);
                };
                rgba const new_c = rgba::from_components(
                    to_byte(col[0]), to_byte(col[1]),
                    to_byte(col[2]), to_byte(col[3]));
                if (new_c != lbl->color)
                {
                    stack.push(std::make_unique<SetLabelColorCommand>(selected, new_c),
                               graph);
                    dirty = true;
                }
            }
            ImGui::PopID();
            return dirty;
        }

        Node* node = graph.find_node_mut(selected);
        if (node == nullptr)
        {
            ImGui::TextDisabled("Selected node not found");
            return false;
        }

        bool dirty = false;
        ImGui::PushID(int(selected));

        ImGui::Text("type: %s", node->type.c_str());
        NodeType const* nt = registry.find(node->type);
        if (nt != nullptr and not nt->help.empty())
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextDisabled("%s", nt->help.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Text("id:   %llu", (unsigned long long)node->id);

        std::string name = node->name;
        if (ImGui::InputText("name", &name, ImGuiInputTextFlags_EnterReturnsTrue) and name != node->name)
        {
            stack.push(std::make_unique<RenameNodeCommand>(selected, name), graph);
            dirty = true;
        }

        std::string note = node->note;
        ImGui::InputTextMultiline("##note", &note, ImVec2{ -FLT_MIN, ImGui::GetTextLineHeight() * 4.0f });
        held.follow_last_item();
        if (note != node->note)
        {
            stack.push(std::make_unique<SetNodeNoteCommand>(selected, note), graph);
            dirty = true;
        }
        ImGui::TextDisabled("note");

        ImGui::Separator();
        ImGui::TextUnformatted("Stage");

        {
            char const* preview = "(unset)";
            if (not node->stage.empty())
            {
                preview = node->stage.c_str();
            }
            if (ImGui::BeginCombo("primary", preview))
            {
                bool const unset_sel = node->stage.empty();
                if (ImGui::Selectable("(unset)", unset_sel) and not unset_sel)
                {
                    stack.push(std::make_unique<SetNodeStageCommand>(
                                   selected, std::string{}),
                               graph);
                    dirty = true;
                }
                for (auto const& s : graph.stages())
                {
                    bool const sel = (s.name == node->stage);
                    if (ImGui::Selectable(s.name.c_str(), sel) and not sel)
                    {
                        stack.push(std::make_unique<SetNodeStageCommand>(
                                       selected, s.name),
                                   graph);
                        dirty = true;
                    }
                }
                ImGui::EndCombo();
            }
        }

        bool first_pin = true;
        for (auto const& a : node->attrs)
        {
            if (not piper::is_pin(a.role))
            {
                continue;
            }
            if (first_pin)
            {
                ImGui::TextDisabled("Pin overrides");
                first_pin = false;
            }
            ImGui::PushID(a.name.c_str());
            // Multi-element stages: freeze the row to avoid silent truncation.
            if (a.stages.size() > 1)
            {
                std::string const reason = "On " + std::to_string(a.stages.size())
                                         + " stages: this panel sets one stage only";
                ui::begin_greyed(reason);
                ImGui::LabelText(a.name.c_str(), "(multi: %zu stages)", a.stages.size());
                ui::end_greyed(reason);
            }
            else
            {
                std::string current;
                if (not a.stages.empty())
                {
                    current = a.stages.front();
                }
                std::string preview = "(inherit)";
                if (not node->stage.empty())
                {
                    preview = "(inherit: " + node->stage + ")";
                }
                if (not current.empty())
                {
                    preview = current;
                }
                if (ImGui::BeginCombo(a.name.c_str(), preview.c_str()))
                {
                    bool const inherit_sel = current.empty();
                    if (ImGui::Selectable("(inherit)", inherit_sel) and not inherit_sel)
                    {
                        stack.push(std::make_unique<SetAttributeStagesCommand>(
                                       selected, a.name, std::vector<std::string>{}),
                                   graph);
                        dirty = true;
                    }
                    for (auto const& s : graph.stages())
                    {
                        bool const sel = (s.name == current);
                        if (ImGui::Selectable(s.name.c_str(), sel) and not sel)
                        {
                            stack.push(std::make_unique<SetAttributeStagesCommand>(
                                           selected, a.name,
                                           std::vector<std::string>{ s.name }),
                                       graph);
                            dirty = true;
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            ImGui::PopID();
        }


        piper::Profile const* active = find_profile(graph, active_profile);
        std::string active_mode;
        if (active != nullptr)
        {
            active_mode = mode_in(*active, selected);
            if (draw_profile_mode(graph, registry, stack, *node, *active))
            {
                dirty = true;
            }
        }

        // External I/O attributes store the names used by the host.
        // One table row per attribute: name | direction | attribute | type.
        bool any_external = false;
        for (auto const& attr_const : node->attrs)
        {
            if (piper::is_external(attr_const.role))
            {
                any_external = true;
                break;
            }
        }
        if (any_external)
        {
            ImGui::Separator();
            ImGui::TextUnformatted("External I/O");
            ImGuiTableFlags const table_flags = ImGuiTableFlags_BordersInnerV
                                              | ImGuiTableFlags_BordersInnerH
                                              | ImGuiTableFlags_SizingFixedFit;
            if (ImGui::BeginTable("##external_io", 4, table_flags))
            {
                ImGui::TableSetupColumn("External name", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Direction");
                ImGui::TableSetupColumn("Attribute");
                ImGui::TableSetupColumn("Type");
                ImGui::TableHeadersRow();

                for (auto const& attr_const : node->attrs)
                {
                    if (not piper::is_external(attr_const.role))
                    {
                        continue;
                    }
                    // Direction text and tooltip wording.
                    char const* direction = "Output";
                    char const* access    = "Host-read";
                    char const* accessor  = "output";
                    if (attr_const.role == AttributeSpec::Role::ExternalInput)
                    {
                        direction = "Input";
                        access    = "Host-written";
                        accessor  = "input";
                    }

                    ImGui::PushID("external");
                    ImGui::PushID(attr_const.name.c_str());
                    ImGui::TableNextRow();

                    ImGui::TableNextColumn();
                    std::string value = attr_const.value;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::InputTextWithHint("##external_name", "not exported", &value,
                                                 ImGuiInputTextFlags_EnterReturnsTrue)
                        and value != attr_const.value)
                    {
                        stack.push(std::make_unique<SetAttributeValueCommand>(selected, attr_const.name, value), graph);
                        dirty = true;
                    }
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip(
                            "%s %s, empty = not exported. Host access: Engine::%s<%s>(name)."
                            " Takes effect on the next engine build.",
                            access,
                            attr_const.data_type.c_str(),
                            accessor,
                            attr_const.data_type.c_str());
                    }

                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(direction);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(attr_const.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(attr_const.data_type.c_str());

                    ImGui::PopID();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }

        if (draw_modes(graph, stack, *node, nt))
        {
            dirty = true;
        }

        ImGui::Separator();
        ImGui::TextUnformatted("Members");

        // Member attributes -- only Member role is editable here.
        // Inputs/Outputs are graph topology, not attribute data.
        bool any_member = false;
        for (auto const& attr_const : node->attrs)
        {
            if (attr_const.role != AttributeSpec::Role::Member)
            {
                continue;
            }
            any_member = true;
            ImGui::PushID(attr_const.name.c_str());
            if (draw_member(graph, stack, *node, attr_const))
            {
                dirty = true;
            }
            auto const overload = attr_const.mode_overloads.find(active_mode);
            if (overload != attr_const.mode_overloads.end())
            {
                std::string const driver = "profile " + active_profile + " runs mode " + active_mode
                                         + ": " + attr_const.name + " = " + overload->second;
                ui::muted(driver.c_str());
            }
            ImGui::PopID();
        }
        if (not any_member)
        {
            ImGui::TextDisabled("(none)");
        }

        ImGui::PopID();
        return dirty;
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

    bool InspectorPanel::draw_member(piper::Graph&           graph,
                                     piper::CommandStack&    stack,
                                     piper::Node const&      node,
                                     piper::Attribute const& attr)
    {
        std::string value = attr.value;
        if (not ImGui::InputText(attr.name.c_str(), &value, ImGuiInputTextFlags_EnterReturnsTrue) or value == attr.value)
        {
            return false;
        }
        stack.push(std::make_unique<SetAttributeValueCommand>(node.id, attr.name, value), graph);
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
        bool any_member = false;
        for (auto const& a : node.attrs)
        {
            any_member = any_member or a.role == AttributeSpec::Role::Member;
        }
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
