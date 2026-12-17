#include <vector>

#include "piper/app/problem_fix.h"

#include "piper/commands.h"
#include "piper/modes.h"

namespace piper::studio
{
    bool external_name_used(Graph const& graph, AttributeSpec::Role role, std::string const& name)
    {
        for (auto const& node : graph.nodes())
        {
            for (auto const& a : node.attrs)
            {
                if (a.role == role and a.value == name)
                {
                    return true;
                }
            }
        }
        return false;
    }

    std::optional<ProblemFix> fix_unnamed_external(Diagnostic const& problem, Graph const& graph)
    {
        Node const* node = graph.find_node(problem.node_id);
        if (node == nullptr)
        {
            return std::nullopt;
        }
        Attribute const* attr = node->find_attr(problem.attr_name);
        if (attr == nullptr or not attr->value.empty())
        {
            return std::nullopt;
        }
        for (std::string const& name : { node->name, node->name + "_" + attr->name })
        {
            if (name.empty() or external_name_used(graph, attr->role, name))
            {
                continue;
            }
            return ProblemFix{ "Use name '" + name + "'",
                               std::make_unique<SetAttributeValueCommand>(node->id, attr->name, name) };
        }
        return std::nullopt;
    }

    std::optional<ProblemFix> fix_missing_mode(Diagnostic const& problem, Graph const& graph,
                                               NodeRegistry const& reg)
    {
        Node const* node = graph.find_node(problem.node_id);
        if (node == nullptr)
        {
            return std::nullopt;
        }
        std::string const mode = modes_of(*node, reg).front();
        std::vector<std::unique_ptr<Command>> commands;
        std::string where;
        for (auto const& profile : graph.profiles())
        {
            auto const it = profile.per_node.find(node->id);
            if (it != profile.per_node.end() and not it->second.empty())
            {
                continue;
            }
            commands.push_back(std::make_unique<SetNodeModeCommand>(profile.name, node->id, mode));
            where = "profile '" + profile.name + "'";
        }
        if (commands.empty())
        {
            return std::nullopt;
        }
        if (commands.size() > 1)
        {
            where = std::to_string(commands.size()) + " profiles";
        }
        return ProblemFix{ "Use mode '" + mode + "' in " + where,
                           std::make_unique<CompositeCommand>(std::move(commands)) };
    }

    std::optional<ProblemFix> fix_without_stage(Diagnostic const& problem, Graph const& graph)
    {
        Node const* node = graph.find_node(problem.node_id);
        if (node == nullptr or not node->stage.empty() or graph.stages().size() != 1)
        {
            return std::nullopt;
        }
        std::string const& stage = graph.stages().front().name;
        return ProblemFix{ "Put on stage '" + stage + "'",
                           std::make_unique<SetNodeStageCommand>(node->id, stage) };
    }

    std::optional<ProblemFix> fix_for(Diagnostic const& problem, Graph const& graph,
                                      NodeRegistry const& reg)
    {
        switch (problem.kind)
        {
            case Diagnostic::Kind::UnnamedExternal:
            {
                return fix_unnamed_external(problem, graph);
            }
            case Diagnostic::Kind::MissingMode:
            {
                return fix_missing_mode(problem, graph, reg);
            }
            case Diagnostic::Kind::NodeWithoutStage:
            {
                return fix_without_stage(problem, graph);
            }
            default:
            {
                return std::nullopt;
            }
        }
    }

    std::string problem_key(Diagnostic const& problem)
    {
        return std::to_string(int(problem.kind)) + ":" + std::to_string(problem.node_id) + ":"
             + problem.attr_name;
    }
}
