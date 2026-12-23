#include <algorithm>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "piper/app/palette.h"
#include "piper/app/ui.h"

namespace piper::studio
{
    void action_menu_item(Action const& action)
    {
        bool const clicked = ImGui::MenuItem(action.label.c_str(), chord_text(action.chords[0]).c_str(),
                                             action.checked.value_or(false), action.reason.empty());
        ui::reason_tooltip(action.reason);
        if (clicked and action.reason.empty() and action.run)
        {
            action.run();
        }
    }

    void action_menu_item(std::span<Action const> actions, std::string_view id)
    {
        Action const* action = find_action(actions, id);
        if (action == nullptr)
        {
            Action missing;
            missing.label  = std::string{ id };
            missing.reason = "Unknown action";
            action_menu_item(missing);
            return;
        }
        action_menu_item(*action);
    }

    // One palette row: group, label (with its reason when greyed), shortcut on the right.
    bool palette_row(Action const& action, bool highlighted)
    {
        ui::Palette const& p = ui::palette();
        float const group_w = ui::scaled(80.0f);
        ImVec2 const at = ImGui::GetCursorScreenPos();
        bool const clicked = ImGui::Selectable("##row", highlighted, ImGuiSelectableFlags_None,
                                               ImVec2{ 0.0f, ImGui::GetTextLineHeight() });
        ui::reason_tooltip(action.reason);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float const right = at.x + ImGui::GetContentRegionAvail().x;
        dl->AddText(at, p.dim, action.group.c_str());
        ImU32 ink = p.ink;
        if (not action.reason.empty())
        {
            ink = p.dim;
        }
        std::string label = action.label;
        if (action.checked.value_or(false))
        {
            label += "  (on)";
        }
        dl->AddText(ImVec2{ at.x + group_w, at.y }, ink, label.c_str());
        std::string const shortcut = chord_text(action.chords[0]);
        float const shortcut_w = ImGui::CalcTextSize(shortcut.c_str()).x;
        dl->AddText(ImVec2{ right - shortcut_w, at.y }, p.muted, shortcut.c_str());
        if (not action.reason.empty())
        {
            float const x = at.x + group_w + ImGui::CalcTextSize(label.c_str()).x + ui::scaled(12.0f);
            ImGui::PushClipRect(ImVec2{ x, at.y }, ImVec2{ right - shortcut_w - ui::scaled(12.0f),
                                                           at.y + ImGui::GetTextLineHeight() }, true);
            dl->AddText(ImVec2{ x, at.y }, p.dim, action.reason.c_str());
            ImGui::PopClipRect();
        }
        return clicked;
    }

    std::function<void()> draw_palette(PaletteState& state, std::span<Action const> actions, PaletteLog const& log)
    {
        if (not state.open)
        {
            return {};
        }
        if (state.opening)
        {
            ImGui::OpenPopup("##palette");
            state.opening = false;
        }
        ImGuiViewport const* vp = ImGui::GetMainViewport();
        float const width = std::min(ui::scaled(640.0f), vp->WorkSize.x - ui::scaled(40.0f));
        ImGui::SetNextWindowPos(ImVec2{ vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + ui::scaled(72.0f) },
                                ImGuiCond_Always, ImVec2{ 0.5f, 0.0f });
        ImGui::SetNextWindowSize(ImVec2{ width, 0.0f });
        if (not ImGui::BeginPopup("##palette", ImGuiWindowFlags_NoMove))
        {
            state.open = false;
            return {};
        }

        std::function<void()> chosen;
        if (state.closing)
        {
            state.closing = false;
            state.open    = false;
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return chosen;
        }
        if (state.focus)
        {
            ImGui::SetKeyboardFocusHere();
            state.focus = false;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        std::string hint = "Type a command, a node, or a pin to probe...";
        if (not state.group.empty())
        {
            hint = state.group + "...";
        }
        // One field per group: a field being edited keeps its own text.
        bool const enter = ImGui::InputTextWithHint(("##palette_query" + state.group).c_str(), hint.c_str(),
                                                    &state.query, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::IsItemEdited())
        {
            state.selected = 0;
        }

        std::vector<std::size_t> matches = filter_actions(actions, state.query);
        std::erase_if(matches, [&](std::size_t i)
        {
            return not state.group.empty() and actions[i].group != state.group;
        });
        int const count = int(matches.size());
        bool moved = false;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) and count > 0)
        {
            state.selected = std::min(state.selected + 1, count - 1);
            moved = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) and count > 0)
        {
            state.selected = std::max(state.selected - 1, 0);
            moved = true;
        }
        state.selected = std::clamp(state.selected, 0, std::max(count - 1, 0));

        float const row_h = ImGui::GetTextLineHeightWithSpacing();
        float const list_h = row_h * float(std::clamp(count, 1, 12)) + ImGui::GetStyle().WindowPadding.y;
        Action const* picked = nullptr;
        if (ImGui::BeginChild("##palette_list", ImVec2{ 0.0f, list_h }, ImGuiChildFlags_None))
        {
            if (count == 0)
            {
                ui::muted("No command matches.");
            }
            for (int i = 0; i < count; ++i)
            {
                Action const& action = actions[matches[std::size_t(i)]];
                ImGui::PushID(i);
                if (palette_row(action, i == state.selected))
                {
                    picked = &action;
                }
                if (i == state.selected and moved)
                {
                    ImGui::SetScrollHereY();
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ui::note("Enter in the search field runs the highlighted command. Arrows move. Esc closes.");

        // EnterReturnsTrue only fires while the search field has the focus.
        if (enter and count > 0)
        {
            picked = &actions[matches[std::size_t(state.selected)]];
        }
        if (picked != nullptr and not picked->reason.empty())
        {
            log(Diagnostic::Severity::Warning, picked->label + ": " + picked->reason);
            picked = nullptr;
            state.focus = true;
        }
        if (picked != nullptr or ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            if (picked != nullptr)
            {
                chosen = picked->run;
            }
            state.open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return chosen;
    }
}
