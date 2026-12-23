#include <algorithm>
#include <cctype>

#include "piper/app/actions.h"

namespace piper::studio
{
    std::string lowered(std::string_view text)
    {
        std::string out{ text };
        std::transform(out.begin(), out.end(), out.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    std::vector<std::size_t> filter_actions(std::span<Action const> actions, std::string_view query)
    {
        std::vector<std::string> words;
        std::string const q = lowered(query);
        std::size_t at = 0;
        while (at < q.size())
        {
            std::size_t const space = q.find(' ', at);
            std::size_t end = space;
            if (space == std::string::npos)
            {
                end = q.size();
            }
            if (end > at)
            {
                words.push_back(q.substr(at, end - at));
            }
            at = end + 1;
        }
        std::vector<std::size_t> matches;
        for (std::size_t i = 0; i < actions.size(); ++i)
        {
            std::string const text = lowered(actions[i].group + " " + actions[i].label);
            bool const all = std::all_of(words.begin(), words.end(),
                                         [&](std::string const& w) { return text.find(w) != std::string::npos; });
            if (all)
            {
                matches.push_back(i);
            }
        }
        return matches;
    }

    std::string chord_text(ImGuiKeyChord chord)
    {
        std::string text;
        if ((chord & ImGuiMod_Ctrl) != 0)
        {
            text += "Ctrl+";
        }
        if ((chord & ImGuiMod_Shift) != 0)
        {
            text += "Shift+";
        }
        if ((chord & ImGuiMod_Alt) != 0)
        {
            text += "Alt+";
        }
        if (chord != 0)
        {
            text += ImGui::GetKeyName(ImGuiKey(chord & ~ImGuiMod_Mask_));
        }
        if (text.ends_with("Arrow"))
        {
            text.resize(text.size() - 5);
        }
        return text;
    }

    Action const* find_action(std::span<Action const> actions, std::string_view id)
    {
        for (Action const& action : actions)
        {
            if (action.id == id)
            {
                return &action;
            }
        }
        return nullptr;
    }
}
