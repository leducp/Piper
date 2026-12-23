#include <algorithm>

#include "piper/app/profile_summary.h"

#include "piper/modes.h"
#include "piper/observed.h"

namespace piper::studio
{
    std::string mode_in(Profile const& profile, NodeId node)
    {
        auto const it = profile.per_node.find(node);
        if (it == profile.per_node.end())
        {
            return {};
        }
        return it->second;
    }

    std::string member_in(Attribute const& member, std::string const& mode)
    {
        auto const it = member.mode_overloads.find(mode);
        if (it == member.mode_overloads.end())
        {
            return member.value;
        }
        return it->second;
    }

    bool has_mode_choice(Node const& node, NodeRegistry const& reg)
    {
        std::vector<std::string> const modes = modes_of(node, reg);
        return modes.size() > 2 or modes.front() != "enable";
    }

    std::string describe_mode(Node const& node, std::string const& mode)
    {
        if (mode.empty())
        {
            return "(unset)";
        }
        if (mode == "disable")
        {
            return mode;
        }
        std::string values;
        for (auto const& a : node.attrs)
        {
            if (a.role != AttributeSpec::Role::Member or a.mode_overloads.empty())
            {
                continue;
            }
            if (not values.empty())
            {
                values += ", ";
            }
            values += a.name + " = " + member_in(a, mode);
        }
        if (values.empty())
        {
            return mode;
        }
        return mode + " (" + values + ")";
    }

    std::vector<NodeId> profile_changes(Graph const& graph, NodeRegistry const& reg,
                                        Profile const& profile, Profile const& base)
    {
        std::vector<NodeId> changed;
        bool const is_base = profile.name == base.name;
        for (auto const& node : graph.nodes())
        {
            std::string const mode = mode_in(profile, node.id);
            bool affected = mode != mode_in(base, node.id);
            if (is_base)
            {
                affected = mode == "disable" or has_mode_choice(node, reg);
            }
            if (affected)
            {
                changed.push_back(node.id);
            }
        }
        return changed;
    }

    std::string profile_summary(Graph const& graph, NodeRegistry const& reg,
                                Profile const& profile, Profile const& base)
    {
        std::vector<NodeId> const changed = profile_changes(graph, reg, profile, base);
        if (changed.empty() and profile.name == base.name)
        {
            return profile.name + " — no node has modes to pick";
        }
        if (changed.empty())
        {
            return profile.name + " — same modes as ★ " + base.name;
        }
        std::string parts;
        std::string disables;
        for (auto const& node : graph.nodes())
        {
            std::string const mode = mode_in(profile, node.id);
            if (mode == "disable")
            {
                if (not disables.empty())
                {
                    disables += ", ";
                }
                disables += node.name;
            }
            else if (std::find(changed.begin(), changed.end(), node.id) != changed.end())
            {
                if (not parts.empty())
                {
                    parts += "; ";
                }
                parts += node.name + ": " + describe_mode(node, mode);
            }
        }
        if (not disables.empty())
        {
            if (not parts.empty())
            {
                parts += "; ";
            }
            parts += "disables " + disables;
        }
        return profile.name + " — " + parts;
    }

    std::vector<NodeId> nodes_differing(Graph const& graph)
    {
        std::vector<NodeId> differing;
        auto const& profiles = graph.profiles();
        for (auto const& node : graph.nodes())
        {
            for (auto const& profile : profiles)
            {
                if (mode_in(profile, node.id) != mode_in(profiles.front(), node.id))
                {
                    differing.push_back(node.id);
                    break;
                }
            }
        }
        return differing;
    }

    std::string duplicate_name(Graph const& graph, std::string const& name)
    {
        std::string candidate = name + " copy";
        for (int n = 2; find_profile(graph, candidate) != nullptr; ++n)
        {
            candidate = name + " copy " + std::to_string(n);
        }
        return candidate;
    }
}
