#ifndef PIPER_APP_PROBLEM_FIX_H
#define PIPER_APP_PROBLEM_FIX_H

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "piper/command.h"
#include "piper/diagnostic.h"
#include "piper/graph.h"
#include "piper/registry.h"

namespace piper::studio
{
    // A fix is offered only when it has one obviously right answer.
    struct ProblemFix
    {
        std::string label;      // what the fix does
        std::string blocker;    // why there is no fix; empty when available
        // Builds the command against the graph as it was when fix_for() ran.
        std::function<std::unique_ptr<Command>()> make;

        bool available() const { return blocker.empty() and make != nullptr; }
    };

    ProblemFix fix_for(Diagnostic const& problem, Graph const& graph, NodeRegistry const& reg);

    // Problems sorted by severity, worst first, then by node.
    class ProblemList
    {
    public:
        void assign(std::vector<Diagnostic> problems);

        std::span<Diagnostic const> all() const { return problems_; }
        std::span<Diagnostic const> of(Diagnostic::Severity severity) const;
        std::span<Diagnostic const> of(Diagnostic::Severity severity, NodeId node) const;

    private:
        std::vector<Diagnostic> problems_;
    };

    // Identifies a problem across lint passes: kind, node, attribute and profile.
    std::string problem_key(Diagnostic const& problem);
}

#endif
