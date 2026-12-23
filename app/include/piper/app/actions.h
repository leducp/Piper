#ifndef PIPER_APP_ACTIONS_H
#define PIPER_APP_ACTIONS_H

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

namespace piper::studio
{
    // Where the mouse must be for an action's keys to work.
    enum class KeyArea
    {
        anywhere,
        canvas,
        scope,
    };

    // One thing the studio can do, shared by the keyboard, the menus, the
    // shortcut list and the command palette.
    struct Action
    {
        std::string           id;
        std::string           group;
        std::string           label;
        // Key chords that run it, the first one shown in menus; 0 for none.
        std::array<ImGuiKeyChord, 2> chords{};
        KeyArea               area{KeyArea::anywhere};
        // Why it cannot run now; empty when it can.
        std::string           reason;
        // Set for toggles.
        std::optional<bool>   checked;
        std::function<void()> run;
    };

    // Indices of the actions whose group and label hold every word of the
    // query, case-insensitively; registry order is kept.
    std::vector<std::size_t> filter_actions(std::span<Action const> actions, std::string_view query);

    // "Ctrl+Shift+Z"; empty for 0.
    std::string chord_text(ImGuiKeyChord chord);

    Action const* find_action(std::span<Action const> actions, std::string_view id);
}

#endif
