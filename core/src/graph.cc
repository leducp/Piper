#include <algorithm>

#include "piper/graph.h"
#include "piper/modes.h"

namespace piper
{
    NodeId Graph::add_node(NodeType const& type,
                           std::string const& name,
                           std::string const& stage,
                           Point pos)
    {
        Node node;
        node.id    = next_node_id_++;
        node.type  = type.type;
        node.name  = name;
        node.stage = stage;
        node.pos   = pos;

        node.attrs.reserve(type.attributes.size());
        for (auto const& spec : type.attributes)
        {
            Attribute attr;
            attr.name      = spec.name;
            attr.data_type = spec.data_type;
            attr.role      = spec.role;
            attr.value     = spec.default_value;
            node.attrs.push_back(attr);
        }

        node.modes = clean_modes(type.modes);
        if (node.modes.empty())
        {
            node.modes.push_back("enable");
        }

        std::string const first = modes_of(node, &type).front();
        for (auto& profile : profiles_)
        {
            profile.per_node[node.id] = first;
        }

        NodeId const assigned = node.id;
        nodes_.push_back(node);
        return assigned;
    }

    std::error_code Graph::insert_node(Node const& node)
    {
        // Nodes and Labels share the NodeId space; reject collisions
        // with either kind so loaders can't produce ambiguous lookups.
        if (find_node(node.id) != nullptr or find_label(node.id) != nullptr)
        {
            return GraphError::DuplicateId;
        }
        nodes_.push_back(node);
        if (node.id >= next_node_id_)
        {
            next_node_id_ = node.id + 1;
        }
        return {};
    }

    std::error_code Graph::remove_node(NodeId id)
    {
        if (std::erase_if(nodes_, [id](Node const& n) { return n.id == id; }) == 0)
        {
            return GraphError::UnknownNode;
        }
        std::erase_if(links_, [id](Link const& l) { return l.from.node == id or l.to.node == id; });
        for (auto& profile : profiles_)
        {
            profile.per_node.erase(id);
        }
        return {};
    }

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

    result<Attribute*> Graph::attribute(NodeId id, std::string_view name)
    {
        Node* node = find_node_mut(id);
        if (node == nullptr)
        {
            return std::unexpected(GraphError::UnknownNode);
        }
        for (auto& attr : node->attrs)
        {
            if (attr.name == name)
            {
                return &attr;
            }
        }
        return std::unexpected(GraphError::UnknownAttribute);
    }

    std::error_code Graph::check_pin(PinRef const& ref) const
    {
        Node const* node = find_node(ref.node);
        if (node == nullptr and find_label(ref.node) == nullptr)
        {
            return GraphError::UnknownNode;
        }
        if ((node == nullptr and ref.attr != label_pin_name)
            or (node != nullptr and node->find_attr(ref.attr) == nullptr))
        {
            return GraphError::UnknownAttribute;
        }
        return {};
    }

    result<LinkId> Graph::add_link(PinRef const& from, PinRef const& to, std::string const& data_type)
    {
        for (PinRef const* pin : { &from, &to })
        {
            if (std::error_code const error = check_pin(*pin))
            {
                return std::unexpected(error);
            }
        }

        Link link;
        link.id        = next_link_id_++;
        link.from      = from;
        link.to        = to;
        link.data_type = data_type;

        LinkId const assigned = link.id;
        links_.push_back(link);
        return assigned;
    }

    std::error_code Graph::insert_link(Link const& link)
    {
        if (find_link(link.id) != nullptr)
        {
            return GraphError::DuplicateId;
        }
        for (PinRef const* pin : { &link.from, &link.to })
        {
            if (std::error_code const error = check_pin(*pin))
            {
                return error;
            }
        }
        links_.push_back(link);
        if (link.id >= next_link_id_)
        {
            next_link_id_ = link.id + 1;
        }
        return {};
    }

    std::error_code Graph::remove_link(LinkId id)
    {
        if (std::erase_if(links_, [id](Link const& l) { return l.id == id; }) == 0)
        {
            return GraphError::UnknownLink;
        }
        return {};
    }

    std::error_code Graph::set_attr_value(NodeId id, std::string_view attr_name, std::string const& value)
    {
        result<Attribute*> const attr = attribute(id, attr_name);
        if (not attr)
        {
            return attr.error();
        }
        (*attr)->value = value;
        return {};
    }

    std::error_code Graph::set_attr_stages(NodeId id, std::string_view attr_name, std::vector<std::string> const& stages)
    {
        result<Attribute*> const attr = attribute(id, attr_name);
        if (not attr)
        {
            return attr.error();
        }
        (*attr)->stages = stages;
        return {};
    }

    std::error_code Graph::set_attr_flip_side(NodeId id, std::string_view attr_name, bool flip)
    {
        result<Attribute*> const attr = attribute(id, attr_name);
        if (not attr)
        {
            return attr.error();
        }
        (*attr)->flip_side = flip;
        return {};
    }

    std::error_code Graph::move_node(NodeId id, Point pos)
    {
        Node* n = find_node_mut(id);
        if (n == nullptr)
        {
            return GraphError::UnknownNode;
        }
        n->pos = pos;
        return {};
    }

    std::error_code Graph::set_node_stage(NodeId id, std::string const& stage)
    {
        Node* n = find_node_mut(id);
        if (n == nullptr)
        {
            return GraphError::UnknownNode;
        }
        n->stage = stage;
        return {};
    }

    std::error_code Graph::rename_node(NodeId id, std::string const& new_name)
    {
        Node* n = find_node_mut(id);
        if (n == nullptr)
        {
            return GraphError::UnknownNode;
        }
        n->name = new_name;
        return {};
    }

    std::error_code Graph::set_node_note(NodeId id, std::string const& note)
    {
        Node* n = find_node_mut(id);
        if (n == nullptr)
        {
            return GraphError::UnknownNode;
        }
        n->note = note;
        return {};
    }

    std::error_code Graph::add_stage(Stage const& stage)
    {
        if (find_stage(*this, stage.name) != nullptr)
        {
            return GraphError::DuplicateStage;
        }
        Stage added = stage;
        for (int i = 0; added.color == rgba{}; ++i)
        {
            rgba const candidate = pastel_from_hue_index(i);
            if (std::ranges::find(stages_, candidate, &Stage::color) == stages_.end())
            {
                added.color = candidate;
            }
        }
        stages_.push_back(added);
        return {};
    }

    std::error_code Graph::remove_stage(std::string_view name)
    {
        if (std::erase_if(stages_, [name](Stage const& s) { return s.name == name; }) == 0)
        {
            return GraphError::UnknownStage;
        }
        return {};
    }

    std::error_code Graph::set_stage_color(std::string_view name, rgba color)
    {
        auto const it = std::ranges::find(stages_, name, &Stage::name);
        if (it == stages_.end())
        {
            return GraphError::UnknownStage;
        }
        it->color = color;
        return {};
    }

    std::error_code Graph::insert_stage_at(Stage const& stage, std::size_t index)
    {
        if (find_stage(*this, stage.name) != nullptr)
        {
            return GraphError::DuplicateStage;
        }
        stages_.insert(stages_.begin() + std::ptrdiff_t(std::min(index, stages_.size())), stage);
        return {};
    }

    void Graph::set_stages_order(std::vector<std::string> const& order)
    {
        std::vector<Stage> reordered;
        reordered.reserve(stages_.size());
        for (auto const& name : order)
        {
            auto it = std::find_if(stages_.begin(), stages_.end(),
                                   [name](Stage const& s) { return s.name == name; });
            if (it == stages_.end())
            {
                continue;
            }
            reordered.push_back(std::move(*it));
            stages_.erase(it);
        }
        for (auto& leftover : stages_)
        {
            reordered.push_back(std::move(leftover));
        }
        stages_ = std::move(reordered);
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

    std::error_code Graph::move_stage_to(std::string_view name, std::string_view target)
    {
        // Capture indices BEFORE the erase so the insertion point is
        // computed in original-coordinate space. Inserting at
        // tgt_idx in the post-erase vector lands the moved stage:
        //   - after target  when src was above target (src < tgt)
        //   - before target when src was below target (src > tgt)
        // matching typical drag-drop semantics.
        int src_idx = -1;
        int tgt_idx = -1;
        for (std::size_t i = 0; i < stages_.size(); ++i)
        {
            if (stages_[i].name == name)
            {
                src_idx = int(i);
            }
            if (not target.empty() and stages_[i].name == target)
            {
                tgt_idx = int(i);
            }
        }
        if (src_idx < 0)
        {
            return GraphError::UnknownStage;
        }
        if (src_idx == tgt_idx)
        {
            return {};
        }

        Stage moved = std::move(stages_[src_idx]);
        stages_.erase(stages_.begin() + src_idx);

        if (tgt_idx < 0)
        {
            stages_.push_back(std::move(moved));
            return {};
        }
        stages_.insert(stages_.begin() + tgt_idx, std::move(moved));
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

    Node const* Graph::find_node(NodeId id) const
    {
        if (id == invalid_node_id) { return nullptr; }
        for (auto const& n : nodes_)
        {
            if (n.id == id)
            {
                return &n;
            }
        }
        return nullptr;
    }

    Link const* Graph::find_link(LinkId id) const
    {
        if (id == invalid_link_id) { return nullptr; }
        for (auto const& l : links_)
        {
            if (l.id == id)
            {
                return &l;
            }
        }
        return nullptr;
    }

    Node* Graph::find_node_mut(NodeId id)
    {
        if (id == invalid_node_id) { return nullptr; }
        for (auto& n : nodes_)
        {
            if (n.id == id)
            {
                return &n;
            }
        }
        return nullptr;
    }

    void Graph::reserve_ids_above(NodeId max_node_id, LinkId max_link_id)
    {
        if (max_node_id >= next_node_id_)
        {
            next_node_id_ = max_node_id + 1;
        }
        if (max_link_id >= next_link_id_)
        {
            next_link_id_ = max_link_id + 1;
        }
    }

    void Graph::reserve_annotation_id_above(AnnotationId id)
    {
        if (id >= next_annotation_id_)
        {
            next_annotation_id_ = id + 1;
        }
    }

    AnnotationId Graph::add_annotation(Annotation const& a)
    {
        Annotation copy = a;
        copy.id = next_annotation_id_++;
        annotations_.push_back(copy);
        return copy.id;
    }

    std::error_code Graph::insert_annotation(Annotation const& a)
    {
        return insert_annotation_at(a, annotations_.size());
    }

    std::error_code Graph::insert_annotation_at(Annotation const& a, std::size_t index)
    {
        if (a.id == invalid_annotation_id)
        {
            return GraphError::InvalidId;
        }
        if (find_annotation(a.id) != nullptr)
        {
            return GraphError::DuplicateId;
        }
        annotations_.insert(annotations_.begin() + std::ptrdiff_t(std::min(index, annotations_.size())), a);
        reserve_annotation_id_above(a.id);
        return {};
    }

    std::error_code Graph::remove_annotation(AnnotationId id)
    {
        if (std::erase_if(annotations_, [id](Annotation const& a) { return a.id == id; }) == 0)
        {
            return GraphError::UnknownAnnotation;
        }
        return {};
    }

    std::error_code Graph::set_annotation_pos(AnnotationId id, Point pos)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->pos = pos;
        return {};
    }

    std::error_code Graph::set_annotation_size(AnnotationId id, Point size)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->size = size;
        return {};
    }

    std::error_code Graph::set_annotation_text(AnnotationId id, std::string const& text)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->text = text;
        return {};
    }

    std::error_code Graph::set_annotation_color(AnnotationId id, rgba color)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->color = color;
        return {};
    }

    Annotation const* Graph::find_annotation(AnnotationId id) const
    {
        if (id == invalid_annotation_id) { return nullptr; }
        for (auto const& a : annotations_)
        {
            if (a.id == id) { return &a; }
        }
        return nullptr;
    }

    Annotation* Graph::find_annotation_mut(AnnotationId id)
    {
        if (id == invalid_annotation_id) { return nullptr; }
        for (auto& a : annotations_)
        {
            if (a.id == id) { return &a; }
        }
        return nullptr;
    }

    LabelId Graph::add_label(LabelKind kind, std::string const& name, Point pos)
    {
        Label l;
        l.id   = next_node_id_++;
        l.kind = kind;
        l.name = name;
        l.pos  = pos;
        labels_.push_back(l);
        return l.id;
    }

    std::error_code Graph::insert_label(Label const& l)
    {
        return insert_label_at(l, labels_.size());
    }

    std::error_code Graph::insert_label_at(Label const& l, std::size_t index)
    {
        if (l.id == invalid_label_id)
        {
            return GraphError::InvalidId;
        }
        if (find_label(l.id) != nullptr or find_node(l.id) != nullptr)
        {
            return GraphError::DuplicateId;
        }
        labels_.insert(labels_.begin() + std::ptrdiff_t(std::min(index, labels_.size())), l);
        if (l.id >= next_node_id_)
        {
            next_node_id_ = l.id + 1;
        }
        return {};
    }

    std::error_code Graph::remove_label(LabelId id)
    {
        if (std::erase_if(labels_, [id](Label const& l) { return l.id == id; }) == 0)
        {
            return GraphError::UnknownLabel;
        }
        // Cascade incident links so the graph stays consistent.
        std::erase_if(links_, [id](Link const& l) { return l.from.node == id or l.to.node == id; });
        return {};
    }

    std::error_code Graph::set_label_name(LabelId id, std::string const& name)
    {
        Label* l = find_label_mut(id);
        if (l == nullptr)
        {
            return GraphError::UnknownLabel;
        }
        l->name = name;
        return {};
    }

    std::error_code Graph::set_label_pos(LabelId id, Point pos)
    {
        Label* l = find_label_mut(id);
        if (l == nullptr)
        {
            return GraphError::UnknownLabel;
        }
        l->pos = pos;
        return {};
    }

    std::error_code Graph::set_label_color(LabelId id, rgba color)
    {
        Label* l = find_label_mut(id);
        if (l == nullptr)
        {
            return GraphError::UnknownLabel;
        }
        l->color = color;
        return {};
    }

    std::size_t Graph::repair_label_clusters()
    {
        std::size_t changed = 0;
        for (std::size_t i = 0; i < labels_.size(); ++i)
        {
            Label const& canonical = labels_[i];
            if (canonical.name.empty()) { continue; }
            for (std::size_t j = i + 1; j < labels_.size(); ++j)
            {
                Label& other = labels_[j];
                if (other.name != canonical.name) { continue; }
                if (other.color == canonical.color) { continue; }
                other.color = canonical.color;
                ++changed;
            }
        }
        return changed;
    }

    Label const* Graph::find_label(LabelId id) const
    {
        if (id == invalid_label_id) { return nullptr; }
        for (auto const& l : labels_)
        {
            if (l.id == id) { return &l; }
        }
        return nullptr;
    }

    Label* Graph::find_label_mut(LabelId id)
    {
        if (id == invalid_label_id) { return nullptr; }
        for (auto& l : labels_)
        {
            if (l.id == id) { return &l; }
        }
        return nullptr;
    }

    Stage const* find_stage(Graph const& graph, std::string_view name)
    {
        for (Stage const& stage : graph.stages())
        {
            if (stage.name == name)
            {
                return &stage;
            }
        }
        return nullptr;
    }

    bool is_scheduled(Graph const& graph, Node const& node)
    {
        auto const declared = [&](std::string const& name) { return find_stage(graph, name) != nullptr; };
        return declared(node.stage)
            or std::any_of(node.attrs.begin(), node.attrs.end(), [&](Attribute const& a)
               {
                   return is_pin(a.role) and std::any_of(a.stages.begin(), a.stages.end(), declared);
               });
    }
}
