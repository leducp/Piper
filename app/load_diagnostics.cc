#include <algorithm>

#include "piper/app/load_diagnostics.h"

#include "piper/app/rate_view.h"

namespace piper::studio
{
    bool describes_graph(Diagnostic::Kind kind)
    {
        switch (kind)
        {
            case Diagnostic::Kind::UnknownNodeType:
            case Diagnostic::Kind::AttributeMissing:
            case Diagnostic::Kind::AttributeAdded:
            case Diagnostic::Kind::AttributeDrift:
            case Diagnostic::Kind::LinkTypeMismatch:
            case Diagnostic::Kind::InputLinkedTwice:
            case Diagnostic::Kind::OrphanProfileReference:
            case Diagnostic::Kind::UnknownStageReference:
            {
                return true;
            }
            case Diagnostic::Kind::SchemaError:
            case Diagnostic::Kind::DuplicateNodeId:
            case Diagnostic::Kind::DuplicateLinkId:
            case Diagnostic::Kind::DuplicateStageName:
            case Diagnostic::Kind::DuplicateProfileName:
            case Diagnostic::Kind::DuplicateTypeName:
            case Diagnostic::Kind::LinkOrphanedNode:
            case Diagnostic::Kind::LinkOrphanedAttribute:
            case Diagnostic::Kind::LabelClusterRepaired:
            case Diagnostic::Kind::DefaultProfileRepaired:
            case Diagnostic::Kind::UnknownMode:
            case Diagnostic::Kind::MissingMode:
            case Diagnostic::Kind::NodeWithoutStage:
            case Diagnostic::Kind::DisconnectedNode:
            case Diagnostic::Kind::UnnamedExternal:
            case Diagnostic::Kind::DuplicateExternalName:
            case Diagnostic::Kind::UnwiredInput:
            case Diagnostic::Kind::TimestepMismatch:
            case Diagnostic::Kind::BuildFailed:
            case Diagnostic::Kind::MissingStep:
            {
                return false;
            }
        }
        return false;
    }

    AttributeSpec const* find_attribute_spec(NodeType const& type, std::string const& name)
    {
        for (auto const& spec : type.attributes)
        {
            if (spec.name == name)
            {
                return &spec;
            }
        }
        return nullptr;
    }

    bool is_optional_input(NodeType const* type, Attribute const& attr)
    {
        if (type == nullptr or attr.role != AttributeSpec::Role::Input)
        {
            return false;
        }
        AttributeSpec const* spec = find_attribute_spec(*type, attr.name);
        return spec != nullptr and spec->is_optional;
    }

    // Mirrors the loader's check of the same kind.
    bool still_holds(Diagnostic const& d, Graph const& graph, NodeRegistry const& registry)
    {
        Node const*      node = graph.find_node(d.node_id);
        Attribute const* attr = nullptr;
        NodeType const*  type = nullptr;
        if (node != nullptr)
        {
            attr = node->find_attr(d.attr_name);
            type = registry.find(node->type);
        }
        switch (d.kind)
        {
            case Diagnostic::Kind::UnknownNodeType:
            {
                return node != nullptr and type == nullptr;
            }
            case Diagnostic::Kind::AttributeMissing:
            {
                return attr != nullptr and type != nullptr
                   and find_attribute_spec(*type, d.attr_name) == nullptr;
            }
            case Diagnostic::Kind::AttributeAdded:
            {
                return node != nullptr and attr == nullptr and type != nullptr
                   and find_attribute_spec(*type, d.attr_name) != nullptr;
            }
            case Diagnostic::Kind::AttributeDrift:
            {
                if (attr == nullptr or type == nullptr)
                {
                    return false;
                }
                AttributeSpec const* spec = find_attribute_spec(*type, d.attr_name);
                return spec != nullptr and (spec->data_type != attr->data_type or spec->role != attr->role);
            }
            case Diagnostic::Kind::LinkTypeMismatch:
            {
                Link const* link = graph.find_link(d.link_id);
                if (link == nullptr)
                {
                    return false;
                }
                Attribute const* out = find_pin(graph, link->from).attr;
                Attribute const* in  = find_pin(graph, link->to).attr;
                if (out == nullptr or in == nullptr)
                {
                    return false;
                }
                if (not link->data_type.empty()
                    and (link->data_type != out->data_type or link->data_type != in->data_type))
                {
                    return true;
                }
                return out->data_type != in->data_type;
            }
            case Diagnostic::Kind::InputLinkedTwice:
            {
                return std::ranges::count(graph.links(), PinRef{ d.node_id, d.attr_name }, &Link::to) > 1;
            }
            case Diagnostic::Kind::OrphanProfileReference:
            {
                if (node != nullptr)
                {
                    return false;
                }
                for (auto const& profile : graph.profiles())
                {
                    if (profile.per_node.count(d.node_id) > 0)
                    {
                        return true;
                    }
                }
                return false;
            }
            case Diagnostic::Kind::UnknownStageReference:
            {
                if (node == nullptr)
                {
                    return false;
                }
                if (d.attr_name.empty())
                {
                    return not node->stage.empty() and find_stage(graph, node->stage) == nullptr;
                }
                if (attr == nullptr)
                {
                    return false;
                }
                for (auto const& stage : attr->stages)
                {
                    if (find_stage(graph, stage) == nullptr)
                    {
                        return true;
                    }
                }
                return false;
            }
            default:
            {
                return false;
            }
        }
    }

    std::vector<Diagnostic> still_applying(std::vector<Diagnostic> const& loaded,
                                           Graph const&                   graph,
                                           NodeRegistry const&            registry)
    {
        std::vector<Diagnostic> current;
        for (auto const& d : loaded)
        {
            if (describes_graph(d.kind) and still_holds(d, graph, registry))
            {
                current.push_back(d);
            }
        }
        return current;
    }
}
