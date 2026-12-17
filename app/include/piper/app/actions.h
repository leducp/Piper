#ifndef PIPER_APP_ACTIONS_H
#define PIPER_APP_ACTIONS_H

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace piper::studio
{
    // One thing the studio can do, shared by the menus and the command palette.
    struct Action
    {
        std::string           id;
        std::string           group;
        std::string           label;
        // As shown, e.g. "Ctrl+B"; empty when there is none.
        std::string           shortcut;
        // Why it cannot run now; empty when it can.
        std::string           reason;
        // Set for toggles.
        std::optional<bool>   checked;
        std::function<void()> run;
    };

    // Indices of the actions whose group and label hold every word of the
    // query, case-insensitively; registry order is kept.
    std::vector<std::size_t> filter_actions(std::span<Action const> actions, std::string_view query);

    Action const* find_action(std::span<Action const> actions, std::string_view id);
}

#endif
