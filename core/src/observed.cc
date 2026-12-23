#include <unordered_map>
#include <vector>

#include "piper/observed.h"

namespace piper
{
    Profile const* find_profile(Graph const& graph, std::string_view name)
    {
        for (auto const& profile : graph.profiles())
        {
            if (profile.name == name)
            {
                return &profile;
            }
        }
        return nullptr;
    }

    bool is_disabled(Profile const* profile, NodeId node)
    {
        if (profile == nullptr)
        {
            return false;
        }
        auto const it = profile->per_node.find(node);
        return it != profile->per_node.end() and it->second == "disable";
    }

    bool is_observer(Node const& node, NodeRegistry const& reg)
    {
        for (auto const& a : node.attrs)
        {
            if (a.role == AttributeSpec::Role::ExternalOutput and not a.value.empty())
            {
                return true;
            }
        }
        NodeType const* type = reg.find(node.type);
        return type != nullptr and type->category == "probe";
    }

    std::unordered_set<NodeId> observed_nodes(Graph const& graph, NodeRegistry const& reg,
                                              Profile const* profile,
                                              std::vector<NodeId> const& read)
    {
        std::unordered_map<NodeId, std::vector<NodeId>> sources;
        for (auto const& link : graph.links())
        {
            sources[link.to.node].push_back(link.from.node);
        }
        // A label_out carries what every label_in of the same name receives.
        for (auto const& out : graph.labels())
        {
            if (out.kind != LabelKind::Out or out.name.empty())
            {
                continue;
            }
            for (auto const& in : graph.labels())
            {
                if (in.kind == LabelKind::In and in.name == out.name)
                {
                    sources[out.id].push_back(in.id);
                }
            }
        }

        std::unordered_set<NodeId> unscheduled;
        for (auto const& node : graph.nodes())
        {
            if (not is_scheduled(graph, node))
            {
                unscheduled.insert(node.id);
            }
        }

        std::unordered_set<NodeId> observed;
        std::vector<NodeId>        pending;
        auto visit = [&](NodeId id)
        {
            if (observed.count(id) > 0 or unscheduled.count(id) > 0 or is_disabled(profile, id))
            {
                return;
            }
            observed.insert(id);
            pending.push_back(id);
        };

        for (auto const& node : graph.nodes())
        {
            if (is_observer(node, reg))
            {
                visit(node.id);
            }
        }
        for (NodeId id : read)
        {
            visit(id);
        }
        while (not pending.empty())
        {
            NodeId const id = pending.back();
            pending.pop_back();
            auto const it = sources.find(id);
            if (it == sources.end())
            {
                continue;
            }
            for (NodeId source : it->second)
            {
                visit(source);
            }
        }
        return observed;
    }
}
