#include <algorithm>

#include "piper/graph.h"
#include "piper/modes.h"

namespace piper
{
    std::vector<std::pair<std::string, std::string>> Graph::node_modes(NodeId node_id) const
    {
        std::vector<std::pair<std::string, std::string>> modes;
        for (auto const& profile : profiles_)
        {
            auto const it = profile.per_node.find(node_id);
            if (it != profile.per_node.end())
            {
                modes.emplace_back(profile.name, it->second);
            }
        }
        return modes;
    }

    std::error_code Graph::add_node_mode(NodeId id, std::string const& mode, std::size_t index)
    {
        Node* node = find_node_mut(id);
        if (node == nullptr)
        {
            return GraphError::UnknownNode;
        }
        if (mode.empty() or mode == "disable")
        {
            return GraphError::InvalidModeName;
        }
        if (std::find(node->modes.begin(), node->modes.end(), mode) != node->modes.end())
        {
            return GraphError::DuplicateMode;
        }
        if (index > node->modes.size())
        {
            index = node->modes.size();
        }
        node->modes.insert(node->modes.begin() + std::ptrdiff_t(index), mode);
        return {};
    }

    std::error_code Graph::set_node_modes(NodeId id, std::vector<std::string> const& modes)
    {
        Node* node = find_node_mut(id);
        if (node == nullptr)
        {
            return GraphError::UnknownNode;
        }
        if (modes.empty() or not is_clean_mode_list(modes))
        {
            return GraphError::InvalidModeList;
        }
        node->modes = modes;
        return {};
    }

    std::error_code Graph::remove_node_mode(NodeId id, std::string_view mode_view)
    {
        std::string const mode{ mode_view };
        Node* node = find_node_mut(id);
        if (node == nullptr)
        {
            return GraphError::UnknownNode;
        }
        auto const it = std::find(node->modes.begin(), node->modes.end(), mode);
        if (it == node->modes.end())
        {
            return GraphError::UnknownMode;
        }
        if (node->modes.size() == 1)
        {
            return GraphError::LastMode;
        }
        node->modes.erase(it);
        for (auto& attr : node->attrs)
        {
            attr.mode_overloads.erase(mode);
        }
        return {};
    }

    std::error_code Graph::rename_node_mode(NodeId id, std::string_view from_view, std::string const& to_ref)
    {
        std::string const from{ from_view };
        std::string const to{ to_ref };
        Node* node = find_node_mut(id);
        if (node == nullptr)
        {
            return GraphError::UnknownNode;
        }
        if (to.empty() or to == "disable")
        {
            return GraphError::InvalidModeName;
        }
        auto const it = std::find(node->modes.begin(), node->modes.end(), from);
        if (it == node->modes.end())
        {
            return GraphError::UnknownMode;
        }
        if (std::find(node->modes.begin(), node->modes.end(), to) != node->modes.end())
        {
            return GraphError::DuplicateMode;
        }
        *it = to;
        for (auto& attr : node->attrs)
        {
            auto const ov = attr.mode_overloads.find(from);
            if (ov != attr.mode_overloads.end())
            {
                std::string value = std::move(ov->second);
                attr.mode_overloads.erase(ov);
                attr.mode_overloads[to] = std::move(value);
            }
        }
        for (auto& profile : profiles_)
        {
            auto const entry = profile.per_node.find(id);
            if (entry != profile.per_node.end() and entry->second == from)
            {
                entry->second = to;
            }
        }
        return {};
    }

    std::error_code Graph::set_mode_overload(NodeId id, std::string_view attr, std::string const& mode,
                                             std::string const& value)
    {
        result<Attribute*> const a = attribute(id, attr);
        if (not a)
        {
            return a.error();
        }
        (*a)->mode_overloads[mode] = value;
        return {};
    }

    std::error_code Graph::clear_mode_overload(NodeId id, std::string_view attr, std::string_view mode)
    {
        result<Attribute*> const a = attribute(id, attr);
        if (not a)
        {
            return a.error();
        }
        if ((*a)->mode_overloads.erase(std::string{ mode }) == 0)
        {
            return GraphError::UnknownMode;
        }
        return {};
    }

    std::error_code Graph::insert_profile_at(Profile const& profile, std::size_t index)
    {
        if (std::ranges::contains(profiles_, profile.name, &Profile::name))
        {
            return GraphError::DuplicateProfile;
        }
        profiles_.insert(profiles_.begin() + std::ptrdiff_t(std::min(index, profiles_.size())), profile);
        return {};
    }

    std::error_code Graph::add_profile(Profile const& profile)
    {
        return insert_profile_at(profile, profiles_.size());
    }

    std::error_code Graph::remove_profile(std::string_view name_view)
    {
        std::string const name{ name_view };
        auto const it = std::find_if(profiles_.begin(), profiles_.end(),
                                     [&name](Profile const& p) { return p.name == name; });
        if (it == profiles_.end())
        {
            return GraphError::UnknownProfile;
        }
        if (name == default_profile_name_)
        {
            return GraphError::DefaultProfile;
        }
        profiles_.erase(it);
        return {};
    }

    void Graph::replace_profiles(std::vector<Profile> profiles, std::string_view default_view)
    {
        std::string const default_name{ default_view };
        if (profiles.empty())
        {
            profiles.push_back(Profile{ "default", {} });
        }
        profiles_ = std::move(profiles);
        if (set_default_profile_name(default_name))
        {
            default_profile_name_ = profiles_.front().name;
        }
    }

    std::error_code Graph::set_default_profile_name(std::string_view name)
    {
        for (auto const& profile : profiles_)
        {
            if (profile.name == name)
            {
                default_profile_name_ = profile.name;
                return {};
            }
        }
        return GraphError::UnknownProfile;
    }

    std::error_code Graph::set_node_mode(std::string_view   profile,
                                         NodeId             node_id,
                                         std::string const& mode)
    {
        auto const it = std::ranges::find(profiles_, profile, &Profile::name);
        if (it == profiles_.end())
        {
            return GraphError::UnknownProfile;
        }
        if (mode.empty())
        {
            it->per_node.erase(node_id);
        }
        else
        {
            it->per_node[node_id] = mode;
        }
        return {};
    }
}
