#include <limits>

#include "piper/graph.h"
#include "piper/modes.h"

namespace piper
{
    bool is_valid_id(uint64_t id)
    {
        return id != 0 and id != std::numeric_limits<uint64_t>::max();
    }

    template<typename Items>
    auto find_by_id(Items& items, uint64_t id) -> decltype(items.data())
    {
        for (auto& item : items)
        {
            if (item.id == id and id != 0)
            {
                return &item;
            }
        }
        return nullptr;
    }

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
        if (not is_valid_id(node.id))
        {
            return GraphError::InvalidId;
        }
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
        if (not is_valid_id(link.id))
        {
            return GraphError::InvalidId;
        }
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

    Node const* Graph::find_node(NodeId id) const
    {
        return find_by_id(nodes_, id);
    }

    Link const* Graph::find_link(LinkId id) const
    {
        return find_by_id(links_, id);
    }

    Node* Graph::find_node_mut(NodeId id)
    {
        return find_by_id(nodes_, id);
    }

    Annotation const* Graph::find_annotation(AnnotationId id) const
    {
        return find_by_id(annotations_, id);
    }

    Annotation* Graph::find_annotation_mut(AnnotationId id)
    {
        return find_by_id(annotations_, id);
    }

    Label const* Graph::find_label(LabelId id) const
    {
        return find_by_id(labels_, id);
    }

    Label* Graph::find_label_mut(LabelId id)
    {
        return find_by_id(labels_, id);
    }

    Attribute const* find_attribute(Graph const& graph, NodeId node, std::string_view name)
    {
        Node const* owner = graph.find_node(node);
        if (owner == nullptr)
        {
            return nullptr;
        }
        return owner->find_attr(name);
    }
}
