#include <algorithm>
#include <chrono>
#include <exception>
#include <system_error>

#include "piper/app/live_engine.h"

namespace piper::studio
{
    std::string activate_profile(piper::engine::Engine& engine, std::string_view profile)
    {
        try
        {
            std::error_code const err = engine.set_profile(profile);
            if (err)
            {
                return err.message();
            }
        }
        catch (std::exception const& e)
        {
            return std::string{ "on_mode_change threw: " } + e.what();
        }
        catch (...)
        {
            return "on_mode_change threw an unknown exception";
        }
        return {};
    }

    void run_base_tick(piper::engine::Engine& engine, LiveTimeline& timeline, scope::Scope& scope)
    {
        timeline.advance();
        uint64_t    fired = 0;
        std::size_t bit   = 0;
        for (auto const& stage : engine.stages())
        {
            if (timeline.fires(stage.name))
            {
                engine.tick(stage);
                if (bit < scope::max_trigger_stages)
                {
                    fired |= uint64_t{ 1 } << bit;
                }
            }
            ++bit;
        }
        scope::record(scope, std::chrono::duration<double>(timeline.time()).count(), fired);
    }

    std::vector<Diagnostic> build_problems(piper::engine::Engine::BuildResult const& result, Graph const& graph)
    {
        std::vector<Diagnostic> problems;
        for (auto const& cause : result.diagnostics)
        {
            // Never stops a build; NodeWithoutStage says it.
            if (cause.kind == piper::engine::BuildDiagnostic::Kind::NodeNeverScheduled)
            {
                continue;
            }
            Diagnostic d;
            d.kind      = Diagnostic::Kind::BuildFailed;
            d.message   = cause.message;
            d.node_id   = cause.node_id;
            d.attr_name = cause.attr_name;
            if (Link const* link = graph.find_link(cause.link_id); link != nullptr and d.node_id == invalid_node_id)
            {
                d.link_id   = link->id;
                d.node_id   = link->to.node;
                d.attr_name = link->to.attr;
            }
            problems.push_back(std::move(d));
        }
        return problems;
    }

    void add_build_problems(std::vector<Diagnostic>& problems, std::vector<Diagnostic> const& failures)
    {
        for (Diagnostic const& failure : failures)
        {
            bool const known = failure.node_id != invalid_node_id
                and std::ranges::any_of(problems, [&](Diagnostic const& p)
                {
                    return p.severity() == Diagnostic::Severity::Error and p.node_id == failure.node_id
                       and p.attr_name == failure.attr_name;
                });
            if (not known)
            {
                problems.push_back(failure);
            }
        }
    }
}
