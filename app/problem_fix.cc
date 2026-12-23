#include <algorithm>
#include <utility>
#include <vector>

#include "piper/app/problem_fix.h"

#include "piper/commands.h"
#include "piper/modes.h"

namespace piper::studio
{
    ProblemFix fix_blocked(std::string blocker)
    {
        ProblemFix fix;
        fix.blocker = std::move(blocker);
        return fix;
    }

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

    ProblemFix fix_unnamed_external(Node const& node, Attribute const& attr, Graph const& graph)
    {
        for (std::string const& name : { node.name, node.name + "_" + attr.name })
        {
            if (name.empty() or external_name_used(graph, attr.role, name))
            {
                continue;
            }
            ProblemFix fix;
            fix.label = "Use name '" + name + "'";
            fix.make  = [id = node.id, attr_name = attr.name, name]()
            {
                return std::make_unique<SetAttributeValueCommand>(id, attr_name, name);
            };
            return fix;
        }
        return fix_blocked("Name " + node.name + "." + attr.name + " in the Inspector: '" + node.name
                           + "' and '" + node.name + "_" + attr.name + "' are taken");
    }

    ProblemFix fix_missing_mode(Node const& node, Graph const& graph, NodeRegistry const& reg)
    {
        std::string const mode = modes_of(node, reg).front();
        std::vector<std::string> profiles;
        for (auto const& profile : graph.profiles())
        {
            auto const it = profile.per_node.find(node.id);
            if (it == profile.per_node.end() or it->second.empty())
            {
                profiles.push_back(profile.name);
            }
        }
        std::string where = std::to_string(profiles.size()) + " profiles";
        if (profiles.size() == 1)
        {
            where = "profile '" + profiles.front() + "'";
        }
        ProblemFix fix;
        fix.label = "Use mode '" + mode + "' in " + where;
        fix.make  = [id = node.id, mode, profiles]()
        {
            std::vector<std::unique_ptr<Command>> commands;
            for (std::string const& profile : profiles)
            {
                commands.push_back(std::make_unique<SetNodeModeCommand>(profile, id, mode));
            }
            return std::make_unique<CompositeCommand>(std::move(commands));
        };
        return fix;
    }

    ProblemFix fix_without_stage(Node const& node, Graph const& graph)
    {
        if (graph.stages().size() != 1)
        {
            return fix_blocked("Choose a stage for '" + node.name + "' in the Inspector");
        }
        std::string const& stage = graph.stages().front().name;
        ProblemFix fix;
        fix.label = "Put on stage '" + stage + "'";
        fix.make  = [id = node.id, stage]()
        {
            return std::make_unique<SetNodeStageCommand>(id, stage);
        };
        return fix;
    }

    ProblemFix fix_for(Diagnostic const& problem, Graph const& graph, NodeRegistry const& reg)
    {
        std::string const no_fix = "No automatic fix: edit the pipeline to resolve it";
        Node const* node = graph.find_node(problem.node_id);
        if (node == nullptr)
        {
            return fix_blocked(no_fix);
        }
        switch (problem.kind)
        {
            case Diagnostic::Kind::UnnamedExternal:
            {
                return fix_unnamed_external(*node, *node->find_attr(problem.attr_name), graph);
            }
            case Diagnostic::Kind::MissingMode:
            {
                return fix_missing_mode(*node, graph, reg);
            }
            case Diagnostic::Kind::NodeWithoutStage:
            {
                return fix_without_stage(*node, graph);
            }
            case Diagnostic::Kind::UnwiredInput:
            {
                return fix_blocked("Choose a source for " + node->name + "." + problem.attr_name + ": connect a wire");
            }
            case Diagnostic::Kind::DisconnectedNode:
            {
                return fix_blocked("Connect a wire to it, or delete it if it is not needed");
            }
            case Diagnostic::Kind::DuplicateExternalName:
            {
                return fix_blocked("Choose which one to rename in the Inspector");
            }
            case Diagnostic::Kind::UnknownMode:
            {
                return fix_blocked("Choose one of its modes in profile '" + problem.profile + "'");
            }
            default:
            {
                return fix_blocked(no_fix);
            }
        }
    }

    void ProblemList::assign(std::vector<Diagnostic> problems)
    {
        problems_ = std::move(problems);
        std::ranges::stable_sort(problems_, {}, [](Diagnostic const& d) { return std::pair{ d.severity(), d.node_id }; });
    }

    std::span<Diagnostic const> ProblemList::of(Diagnostic::Severity severity) const
    {
        return std::ranges::equal_range(problems_, severity, {}, &Diagnostic::severity);
    }

    std::span<Diagnostic const> ProblemList::of(Diagnostic::Severity severity, NodeId node) const
    {
        return std::ranges::equal_range(of(severity), node, {}, &Diagnostic::node_id);
    }

    std::string problem_key(Diagnostic const& problem)
    {
        return std::to_string(int(problem.kind)) + ":" + std::to_string(problem.node_id) + ":"
             + problem.attr_name + ":" + problem.profile;
    }
}
