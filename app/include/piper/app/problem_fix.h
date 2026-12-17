#ifndef PIPER_APP_PROBLEM_FIX_H
#define PIPER_APP_PROBLEM_FIX_H

#include <memory>
#include <optional>
#include <string>

#include "piper/command.h"
#include "piper/diagnostic.h"
#include "piper/graph.h"
#include "piper/registry.h"

namespace piper::studio
{
    struct ProblemFix
    {
        std::string              label;
        std::unique_ptr<Command> command;
    };

    // Only fixes with one obviously right answer; nullopt otherwise.
    std::optional<ProblemFix> fix_for(Diagnostic const& problem, Graph const& graph,
                                      NodeRegistry const& reg);

    // Identifies a problem across lint passes: kind, node and attribute.
    std::string problem_key(Diagnostic const& problem);
}

#endif
