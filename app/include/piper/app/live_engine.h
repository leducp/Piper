#ifndef PIPER_APP_LIVE_ENGINE_H
#define PIPER_APP_LIVE_ENGINE_H

#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "piper/app/live_timeline.h"
#include "piper/app/scope.h"
#include "piper/diagnostic.h"
#include "piper/engine/engine.h"
#include "piper/graph.h"

namespace piper::studio
{
    // Applies `profile` to a built engine. Returns an empty string on
    // success; otherwise why it failed, and the engine must be rebuilt
    // before it runs that profile.
    std::string activate_profile(piper::engine::Engine& engine, std::string_view profile);

    // Next base tick: runs the stages due on it, then samples the scope. Stops
    // at the first step that fails, with its error and no sample.
    std::error_code run_base_tick(piper::engine::Engine& engine, LiveTimeline& timeline, scope::Scope& scope);

    // What stopped the build, as problems of the graph. A cycle names its wire
    // and the pin that wire feeds; the others name no wire.
    std::vector<Diagnostic> build_problems(piper::engine::Engine::BuildResult const& result, Graph const& graph);

    // The step that stopped the run, as a problem of the graph.
    Diagnostic step_problem(piper::engine::Engine const& engine, Graph const& graph, std::error_code error);

    // Skips those on a pin that has an error already: a lint, or the same cause in another mode.
    void add_build_problems(std::vector<Diagnostic>& problems, std::vector<Diagnostic> const& failures);
}

#endif
