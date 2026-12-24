#include <algorithm>

#include "piper/commands/modes.h"

#include "piper/graph.h"

namespace piper
{
    void AddProfileCommand::apply(Graph& g)
    {
        added_ = not g.add_profile(profile_);
    }

    void AddProfileCommand::revert(Graph& g)
    {
        if (added_)
        {
            g.remove_profile(profile_.name);
        }
    }

    void RemoveProfileCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            for (std::size_t i = 0; i < g.profiles().size(); ++i)
            {
                if (g.profiles()[i].name == name_)
                {
                    snapshot_       = g.profiles()[i];
                    original_index_ = i;
                    break;
                }
            }
        }
        if (snapshot_.has_value() and g.remove_profile(name_))
        {
            snapshot_.reset();
        }
    }

    void RemoveProfileCommand::revert(Graph& g)
    {
        if (snapshot_.has_value())
        {
            g.insert_profile_at(*snapshot_, original_index_);
        }
    }

    void SetDefaultProfileCommand::apply(Graph& g)
    {
        if (not captured_)
        {
            old_name_ = g.default_profile_name();
            captured_ = true;
        }
        g.set_default_profile_name(new_name_);
    }

    void SetDefaultProfileCommand::revert(Graph& g)
    {
        g.set_default_profile_name(old_name_);
    }

    void SetNodeModeCommand::apply(Graph& g)
    {
        if (not captured_)
        {
            captured_ = true;
            for (auto const& mp : g.profiles())
            {
                if (mp.name != profile_)
                {
                    continue;
                }
                auto it = mp.per_node.find(node_id_);
                if (it != mp.per_node.end())
                {
                    old_mode_ = it->second;
                }
                break;
            }
        }
        g.set_node_mode(profile_, node_id_, new_mode_);
    }

    void SetNodeModeCommand::revert(Graph& g)
    {
        std::string const restore = old_mode_.value_or(std::string{});
        g.set_node_mode(profile_, node_id_, restore);
    }

    ModeOverloads mode_overloads_of(Graph const& g, NodeId id)
    {
        ModeOverloads overloads;
        if (Node const* node = g.find_node(id))
        {
            for (Attribute const& attr : node->attrs)
            {
                overloads.emplace_back(attr.name, attr.mode_overloads);
            }
        }
        return overloads;
    }

    void restore_mode_overloads(Graph& g, NodeId id, ModeOverloads const& saved)
    {
        Node* node = g.find_node_mut(id);
        if (node == nullptr)
        {
            return;
        }
        for (auto const& [name, overloads] : saved)
        {
            auto const attr = std::ranges::find(node->attrs, name, &Attribute::name);
            if (attr != node->attrs.end())
            {
                attr->mode_overloads = overloads;
            }
        }
    }

    void AddNodeModeCommand::apply(Graph& g)
    {
        overloads_ = mode_overloads_of(g, node_id_);
        added_ = not g.add_node_mode(node_id_, mode_, std::size_t(-1));
    }

    void AddNodeModeCommand::revert(Graph& g)
    {
        if (added_)
        {
            g.remove_node_mode(node_id_, mode_);
            restore_mode_overloads(g, node_id_, overloads_);
        }
    }

    void SetNodeModesCommand::apply(Graph& g)
    {
        Node const* node = g.find_node(node_id_);
        if (node == nullptr)
        {
            return;
        }
        old_modes_ = node->modes;
        g.set_node_modes(node_id_, new_modes_);
    }

    void SetNodeModesCommand::revert(Graph& g)
    {
        if (not old_modes_.empty())
        {
            g.set_node_modes(node_id_, old_modes_);
        }
    }

    void RemoveNodeModeCommand::apply(Graph& g)
    {
        Node const* node = g.find_node(node_id_);
        if (node == nullptr)
        {
            removed_ = false;
            return;
        }
        auto const it = std::find(node->modes.begin(), node->modes.end(), mode_);
        if (it == node->modes.end())
        {
            removed_ = false;
            return;
        }
        index_     = std::size_t(it - node->modes.begin());
        overloads_ = mode_overloads_of(g, node_id_);
        removed_ = not g.remove_node_mode(node_id_, mode_);
    }

    void RemoveNodeModeCommand::revert(Graph& g)
    {
        if (not removed_)
        {
            return;
        }
        g.add_node_mode(node_id_, mode_, index_);
        restore_mode_overloads(g, node_id_, overloads_);
    }

    void RenameNodeModeCommand::apply(Graph& g)
    {
        overloads_ = mode_overloads_of(g, node_id_);
        profiles_already_to_.clear();
        for (auto const& [profile, mode] : g.node_modes(node_id_))
        {
            if (mode == to_)
            {
                profiles_already_to_.push_back(profile);
            }
        }
        renamed_ = not g.rename_node_mode(node_id_, from_, to_);
    }

    void RenameNodeModeCommand::revert(Graph& g)
    {
        if (not renamed_)
        {
            return;
        }
        g.rename_node_mode(node_id_, to_, from_);
        restore_mode_overloads(g, node_id_, overloads_);
        for (auto const& profile : profiles_already_to_)
        {
            g.set_node_mode(profile, node_id_, to_);
        }
    }

    void SetModeOverloadCommand::apply(Graph& g)
    {
        if (not captured_)
        {
            captured_ = true;
            Attribute const* attr = find_attribute(g, node_id_, attr_);
            if (attr != nullptr)
            {
                auto const it = attr->mode_overloads.find(mode_);
                if (it != attr->mode_overloads.end())
                {
                    old_value_ = it->second;
                }
            }
        }
        if (new_value_.has_value())
        {
            g.set_mode_overload(node_id_, attr_, mode_, *new_value_);
        }
        else
        {
            g.clear_mode_overload(node_id_, attr_, mode_);
        }
    }

    void SetModeOverloadCommand::revert(Graph& g)
    {
        if (old_value_.has_value())
        {
            g.set_mode_overload(node_id_, attr_, mode_, *old_value_);
        }
        else
        {
            g.clear_mode_overload(node_id_, attr_, mode_);
        }
    }
}
