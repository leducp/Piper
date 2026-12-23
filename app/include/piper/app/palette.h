#ifndef PIPER_APP_PALETTE_H
#define PIPER_APP_PALETTE_H

#include <functional>
#include <span>
#include <string>

#include "piper/app/actions.h"
#include "piper/diagnostic.h"

namespace piper::studio
{
    // The action as a menu item: shortcut on the right, check mark for a
    // toggle, greyed with its reason as tooltip. Runs it when clicked.
    void action_menu_item(Action const& action);
    // Looks the action up by id; a missing id is a programming error, shown greyed.
    void action_menu_item(std::span<Action const> actions, std::string_view id);

    struct PaletteState
    {
        bool        open{false};
        bool        opening{false};
        bool        focus{false};
        bool        closing{false};
        // Only this group is listed; empty for every action.
        std::string group;
        std::string query;
        int         selected{0};
    };

    using PaletteLog = std::function<void(Diagnostic::Severity, std::string)>;

    // Command palette over the main viewport while state.open. Arrows move the
    // highlight; Enter in the search field runs it; Esc or a click outside closes.
    // Returns the action to run, after the palette closed.
    std::function<void()> draw_palette(PaletteState& state, std::span<Action const> actions, PaletteLog const& log);
}

#endif
