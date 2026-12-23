#include <algorithm>

#include "piper/commands.h"

#include "piper/graph.h"

namespace piper
{
    AddNodeCommand::AddNodeCommand(NodeType const& type,
                                   std::string const& name,
                                   std::string const& stage,
                                   Point pos)
        : type_(type)
    {
        snapshot_.name  = name;
        snapshot_.stage = stage;
        snapshot_.pos   = pos;
    }

    void AddNodeCommand::apply(Graph& g)
    {
        if (first_apply_)
        {
            first_apply_ = false;
            snapshot_.id = g.add_node(type_, snapshot_.name, snapshot_.stage, snapshot_.pos);
            if (snapshot_.id == invalid_node_id)
            {
                return;
            }
            // Capture synthesized attrs so redo can re-insert exactly.
            Node const* live = g.find_node(snapshot_.id);
            if (live != nullptr)
            {
                snapshot_ = *live;
            }
            modes_ = g.node_modes(snapshot_.id);
        }
        else if (snapshot_.id != invalid_node_id)
        {
            g.insert_node(snapshot_);
        }
        for (auto const& [profile, mode] : modes_)
        {
            g.set_node_mode(profile, snapshot_.id, mode);
        }
    }

    void AddNodeCommand::revert(Graph& g)
    {
        if (snapshot_.id == invalid_node_id)
        {
            return;
        }
        // Refresh in case other commands edited attrs since apply, so
        // redo restores the latest state.
        Node const* live = g.find_node(snapshot_.id);
        if (live != nullptr)
        {
            snapshot_ = *live;
        }
        modes_ = g.node_modes(snapshot_.id);
        g.remove_node(snapshot_.id);
    }

    void DeleteNodeCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            Node const* live = g.find_node(id_);
            if (live != nullptr)
            {
                snapshot_ = *live;
            }
            // Snapshot incident links -- Graph::remove_node cascades.
            for (auto const& l : g.links())
            {
                if (l.from.node == id_ or l.to.node == id_)
                {
                    incident_links_.push_back(l);
                }
            }
            modes_ = g.node_modes(id_);
        }
        g.remove_node(id_);
    }

    void DeleteNodeCommand::revert(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            return;
        }
        g.insert_node(*snapshot_);
        for (auto const& l : incident_links_)
        {
            g.insert_link(l);
        }
        for (auto const& [profile, mode] : modes_)
        {
            g.set_node_mode(profile, id_, mode);
        }
        snapshot_.reset();
        incident_links_.clear();
        modes_.clear();
    }

    CreateLinkCommand::CreateLinkCommand(PinRef const& from,
                                         PinRef const& to,
                                         std::string const& data_type)
        : from_(from), to_(to), data_type_(data_type)
    {
    }

    void CreateLinkCommand::apply(Graph& g)
    {
        if (first_apply_)
        {
            first_apply_ = false;
            if (result<LinkId> const id = g.add_link(from_, to_, data_type_))
            {
                snapshot_ = *g.find_link(*id);
            }
            return;
        }
        if (snapshot_.id != invalid_link_id)
        {
            g.insert_link(snapshot_);
        }
    }

    void CreateLinkCommand::revert(Graph& g)
    {
        if (snapshot_.id != invalid_link_id)
        {
            g.remove_link(snapshot_.id);
        }
    }

    void DeleteLinkCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            Link const* live = g.find_link(id_);
            if (live != nullptr)
            {
                snapshot_ = *live;
            }
        }
        g.remove_link(id_);
    }

    void DeleteLinkCommand::revert(Graph& g)
    {
        if (snapshot_.has_value())
        {
            g.insert_link(*snapshot_);
            snapshot_.reset();
        }
    }

    void CompositeCommand::apply(Graph& g)
    {
        for (auto& child : children_)
        {
            child->apply(g);
        }
    }

    void CompositeCommand::revert(Graph& g)
    {
        for (auto it = children_.rbegin(); it != children_.rend(); ++it)
        {
            (*it)->revert(g);
        }
    }

    // ---- Stage CRUD ----

    bool CompositeCommand::affects_execution() const
    {
        return std::any_of(children_.begin(), children_.end(),
                           [](auto const& child) { return child->affects_execution(); });
    }

    void AddStageCommand::apply(Graph& g)
    {
        g.add_stage(stage_);
    }

    void AddStageCommand::revert(Graph& g)
    {
        g.remove_stage(stage_.name);
    }

    void RemoveStageCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            for (std::size_t i = 0; i < g.stages().size(); ++i)
            {
                if (g.stages()[i].name == name_)
                {
                    snapshot_       = g.stages()[i];
                    original_index_ = i;
                    break;
                }
            }
        }
        if (snapshot_.has_value())
        {
            g.remove_stage(name_);
        }
    }

    void RemoveStageCommand::revert(Graph& g)
    {
        if (snapshot_.has_value())
        {
            g.insert_stage_at(*snapshot_, original_index_);
        }
    }

    void MoveStageCommand::apply(Graph& g)
    {
        if (not captured_)
        {
            captured_ = true;
            before_order_.clear();
            before_order_.reserve(g.stages().size());
            for (auto const& s : g.stages())
            {
                before_order_.push_back(s.name);
            }
        }
        g.move_stage_to(name_, target_);
    }

    void MoveStageCommand::revert(Graph& g)
    {
        if (captured_)
        {
            g.set_stages_order(before_order_);
        }
    }

    // ---- Annotation CRUD ----

    void AddAnnotationCommand::apply(Graph& g)
    {
        if (first_apply_)
        {
            first_apply_ = false;
            snapshot_.id = g.add_annotation(snapshot_);
            return;
        }
        g.insert_annotation(snapshot_);
    }

    void AddAnnotationCommand::revert(Graph& g)
    {
        if (snapshot_.id == invalid_annotation_id)
        {
            return;
        }
        Annotation const* live = g.find_annotation(snapshot_.id);
        if (live != nullptr)
        {
            snapshot_ = *live;
        }
        g.remove_annotation(snapshot_.id);
    }

    void DeleteAnnotationCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            for (std::size_t i = 0; i < g.annotations().size(); ++i)
            {
                if (g.annotations()[i].id == id_)
                {
                    snapshot_       = g.annotations()[i];
                    original_index_ = i;
                    break;
                }
            }
        }
        if (snapshot_.has_value())
        {
            g.remove_annotation(id_);
        }
    }

    void DeleteAnnotationCommand::revert(Graph& g)
    {
        if (snapshot_.has_value())
        {
            g.insert_annotation_at(*snapshot_, original_index_);
        }
    }

    // ---- Label CRUD ----

    void AddLabelCommand::apply(Graph& g)
    {
        if (first_apply_)
        {
            first_apply_   = false;
            snapshot_.id   = g.add_label(kind_, name_, pos_);
            snapshot_.kind = kind_;
            snapshot_.name = name_;
            snapshot_.pos  = pos_;
            // Inherit cluster color from any existing same-name peer
            // so a Source picks up its Sinks' color (and vice versa).
            // Empty names are treated as singletons.
            if (not name_.empty())
            {
                for (auto const& other : g.labels())
                {
                    if (other.id != snapshot_.id and other.name == name_)
                    {
                        g.set_label_color(snapshot_.id, other.color);
                        snapshot_.color = other.color;
                        break;
                    }
                }
            }
            return;
        }
        if (snapshot_.id != invalid_label_id)
        {
            g.insert_label(snapshot_);
        }
    }

    void AddLabelCommand::revert(Graph& g)
    {
        if (snapshot_.id == invalid_label_id) { return; }
        Label const* live = g.find_label(snapshot_.id);
        if (live != nullptr)
        {
            snapshot_ = *live;
        }
        g.remove_label(snapshot_.id);
    }

    void DeleteLabelCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            for (std::size_t i = 0; i < g.labels().size(); ++i)
            {
                if (g.labels()[i].id == id_)
                {
                    snapshot_       = g.labels()[i];
                    original_index_ = i;
                    break;
                }
            }
            for (auto const& l : g.links())
            {
                if (l.from.node == id_ or l.to.node == id_)
                {
                    incident_links_.push_back(l);
                }
            }
        }
        g.remove_label(id_);
    }

    void DeleteLabelCommand::revert(Graph& g)
    {
        if (not snapshot_.has_value()) { return; }
        g.insert_label_at(*snapshot_, original_index_);
        for (auto const& l : incident_links_)
        {
            g.insert_link(l);
        }
        snapshot_.reset();
        incident_links_.clear();
    }

    void SetLabelNameCommand::apply(Graph& g)
    {
        Label const* l = g.find_label(id_);
        if (l == nullptr) { return; }
        if (not old_name_.has_value())  { old_name_  = l->name;  }
        if (not old_color_.has_value()) { old_color_ = l->color; }
        g.set_label_name(id_, new_name_);
        // Cluster color inheritance: a non-empty rename adopts the
        // existing color of any other label sharing the new name so
        // visually-grouped labels stay in sync.
        if (not new_name_.empty())
        {
            for (auto const& other : g.labels())
            {
                if (other.id != id_ and other.name == new_name_)
                {
                    g.set_label_color(id_, other.color);
                    break;
                }
            }
        }
    }

    void SetLabelNameCommand::revert(Graph& g)
    {
        // Revert in reverse order of apply: first put the name back,
        // then restore the pre-rename color (which apply may have
        // overwritten via cluster-color inheritance).
        if (old_name_.has_value())
        {
            g.set_label_name(id_, *old_name_);
            old_name_.reset();
        }
        if (old_color_.has_value())
        {
            g.set_label_color(id_, *old_color_);
            old_color_.reset();
        }
    }

    void SetLabelColorCommand::apply(Graph& g)
    {
        if (not old_colors_.has_value())
        {
            old_colors_ = std::vector<std::pair<LabelId, rgba>>{};
            Label const* base = g.find_label(id_);
            if (base != nullptr)
            {
                if (base->name.empty())
                {
                    old_colors_->emplace_back(base->id, base->color);
                }
                else
                {
                    for (auto const& l : g.labels())
                    {
                        if (l.name == base->name)
                        {
                            old_colors_->emplace_back(l.id, l.color);
                        }
                    }
                }
            }
        }
        for (auto const& [lid, _] : *old_colors_)
        {
            g.set_label_color(lid, new_color_);
        }
    }

    void SetLabelColorCommand::revert(Graph& g)
    {
        if (old_colors_.has_value())
        {
            for (auto const& [lid, c] : *old_colors_)
            {
                g.set_label_color(lid, c);
            }
            old_colors_.reset();
        }
    }

    void const* SetLabelColorCommand::merge_tag() const
    {
        static int const t{};
        return &t;
    }

    bool SetLabelColorCommand::try_merge(Command const& next)
    {
        if (next.merge_tag() != merge_tag()) { return false; }
        auto const& other = static_cast<SetLabelColorCommand const&>(next);
        // Same-id merges trivially. Different ids in the same cluster
        // merge too: both already fan out to the entire same-name
        // cluster so the second command's net effect is the same as
        // updating new_color_ on the first.
        if (other.id_ != id_) { return false; }
        new_color_ = other.new_color_;
        return true;
    }

    // ---- Profile CRUD ----

    void AddProfileCommand::apply(Graph& g)
    {
        g.add_profile(profile_);
    }

    void AddProfileCommand::revert(Graph& g)
    {
        g.remove_profile(profile_.name);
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

    // ---- Node modes and member overloads ----

    void AddNodeModeCommand::apply(Graph& g)
    {
        added_ = not g.add_node_mode(node_id_, mode_, std::size_t(-1));
    }

    void AddNodeModeCommand::revert(Graph& g)
    {
        if (added_)
        {
            g.remove_node_mode(node_id_, mode_);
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
        index_ = std::size_t(it - node->modes.begin());
        overloads_.clear();
        for (auto const& attr : node->attrs)
        {
            auto const ov = attr.mode_overloads.find(mode_);
            if (ov != attr.mode_overloads.end())
            {
                overloads_.emplace_back(attr.name, ov->second);
            }
        }
        removed_ = not g.remove_node_mode(node_id_, mode_);
    }

    void RemoveNodeModeCommand::revert(Graph& g)
    {
        if (not removed_)
        {
            return;
        }
        g.add_node_mode(node_id_, mode_, index_);
        for (auto const& [attr, value] : overloads_)
        {
            g.set_mode_overload(node_id_, attr, mode_, value);
        }
    }

    void RenameNodeModeCommand::apply(Graph& g)
    {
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
