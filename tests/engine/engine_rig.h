#ifndef PIPER_TESTS_ENGINE_ENGINE_RIG_H
#define PIPER_TESTS_ENGINE_ENGINE_RIG_H

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/registry.h"

#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

namespace piper_engine_test
{
    using Members = std::vector<std::pair<std::string, std::string>>;

    piper::NodeType make_type(std::string const& type, std::vector<piper::AttributeSpec> const& attributes);

    // A graph to fill, the built-in nodes and steps, and an engine.
    struct EngineRig
    {
        EngineRig(std::vector<std::string> const& stages = { "control" });

        // On the first stage unless told otherwise.
        piper::NodeId add(piper::NodeType const& type, std::string const& name,
                          Members const& members = {}, std::string const& stage = {});
        piper::NodeId add(std::string const& builtin, std::string const& name,
                          Members const& members = {}, std::string const& stage = {});
        piper::LinkId link(piper::PinRef const& from, piper::PinRef const& to);

        template<typename S>
        void add_step(std::string const& type)
        {
            steps.add(type, [] { return std::make_shared<S>(); });
        }

        // `path` is relative to examples/.
        testing::AssertionResult load(std::string const& path);

        // The first diagnostic is the message of a failure.
        testing::AssertionResult build();

        piper::NodeRegistry                         nodes;
        piper::engine::StepRegistry                 steps;
        piper::Graph                                graph;
        piper::engine::Engine                       engine;
        std::vector<piper::engine::BuildDiagnostic> diagnostics;
    };
}

#endif
