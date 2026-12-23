#include <algorithm>
#include <cfloat>
#include <cstddef>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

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

            char buf[128];
            std::strncpy(buf, lbl->name.c_str(), sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            if (ImGui::InputText("name", buf, sizeof(buf),
                                 ImGuiInputTextFlags_EnterReturnsTrue))
            {
                std::string const new_name{ buf };
                if (new_name != lbl->name)
                {
                    stack.push(std::make_unique<SetLabelNameCommand>(selected, new_name),
                               graph);
                    dirty = true;
                }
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
            if (ImGui::ColorEdit4("color", col,
                                   ImGuiColorEditFlags_AlphaBar))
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

        // Name -- InputText with deferred commit on Enter / focus loss.
        {
            char buf[128];
            std::strncpy(buf, node->name.c_str(), sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = '\0';
            if (ImGui::InputText("name", buf, sizeof(buf),
                                 ImGuiInputTextFlags_EnterReturnsTrue))
            {
                std::string const new_name = buf;
                if (new_name != node->name)
                {
                    stack.push(std::make_unique<RenameNodeCommand>(selected, new_name), graph);
                    dirty = true;
                }
            }
        }

        // Per-instance note: panel-buffered so we can commit on focus loss
        // rather than spamming a command per keystroke. Refreshed when
        // the selection changes; undo/redo refreshes on re-select.
        {
            if (selected != note_buf_node_)
            {
                note_buf_node_ = selected;
                std::strncpy(note_buf_.data(), node->note.c_str(),
                             note_buf_.size() - 1);
                note_buf_.back() = '\0';
            }
            ImVec2 const note_size{ -FLT_MIN, ImGui::GetTextLineHeight() * 4.0f };
            ImGui::InputTextMultiline("##note", note_buf_.data(), note_buf_.size(),
                                       note_size);
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                std::string const new_note{ note_buf_.data() };
                if (new_note != node->note)
                {
                    stack.push(std::make_unique<SetNodeNoteCommand>(selected, new_note), graph);
                    dirty = true;
                }
            }
            ImGui::TextDisabled("note");
        }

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
                    char buf[256];
                    std::strncpy(buf, attr_const.value.c_str(), sizeof(buf) - 1);
                    buf[sizeof(buf) - 1] = '\0';
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::InputTextWithHint("##external_name", "not exported", buf,
                                                 sizeof(buf),
                                                 ImGuiInputTextFlags_EnterReturnsTrue))
                    {
                        std::string const new_val = buf;
                        if (new_val != attr_const.value)
                        {
                            stack.push(std::make_unique<SetAttributeValueCommand>(
                                           selected, attr_const.name, new_val),
                                       graph);
                            dirty = true;
                        }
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
                char buf[64];
                std::strncpy(buf, modes[i].c_str(), sizeof(buf) - 1);
                buf[sizeof(buf) - 1] = '\0';
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::InputText("##mode", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue)
                    and mode_name_blocker(modes, buf).empty())
                {
                    cmd = std::make_unique<RenameNodeModeCommand>(node.id, modes[i], std::string{ buf });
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
        ImGui::InputTextWithHint("##new_mode", "new mode", new_mode_buf_.data(), new_mode_buf_.size());
        ImGui::SameLine();
        std::string const new_mode = new_mode_buf_.data();
        if (ui::button("Add mode", ui::Look::plain, mode_name_blocker(modes, new_mode)))
        {
            cmd = std::make_unique<AddNodeModeCommand>(node.id, new_mode);
            new_mode_buf_.fill('\0');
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
        std::unique_ptr<Command> cmd;

        char buf[256];
        std::strncpy(buf, attr.value.c_str(), sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        if (ImGui::InputText(attr.name.c_str(), buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue)
            and attr.value != buf)
        {
            cmd = std::make_unique<SetAttributeValueCommand>(node.id, attr.name, std::string{ buf });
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
                        char buf[128] = {};
                        if (it != a.mode_overloads.end())
                        {
                            std::strncpy(buf, it->second.c_str(), sizeof(buf) - 1);
                        }
                        ImGui::PushID(int(m));
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (ImGui::InputTextWithHint("##value", a.value.c_str(), buf, sizeof(buf),
                                                     ImGuiInputTextFlags_EnterReturnsTrue))
                        {
                            std::optional<std::string> value;
                            if (buf[0] != '\0')
                            {
                                value = std::string{ buf };
                            }
                            bool const had = it != a.mode_overloads.end();
                            if (value.has_value() or had)
                            {
                                cmd = std::make_unique<SetModeOverloadCommand>(node.id, a.name, modes[m], value);
                            }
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
