#ifndef PIPER_BENCHMARKS_GRAPHS_H
#define PIPER_BENCHMARKS_GRAPHS_H

#include <string>

#include "piper/graph.h"
#include "piper/registry.h"

#include "piper/engine/engine.h"
#include "piper/engine/registry.h"

#include "measure.h"

namespace piper_bench
{
    using piper::Graph;
    using piper::NodeId;
    using piper::engine::Engine;
    using piper::engine::StepRegistry;

    struct Registries
    {
        piper::NodeRegistry nodes;
        StepRegistry        steps;
    };

    NodeId add_node(Graph& g, Registries const& reg, std::string const& type,
                    std::string const& name, std::string const& stage);
    void set_value(Graph& g, NodeId id, std::string const& attr, std::string const& value);
    NodeId add_valued_node(Graph& g, Registries const& reg, std::string const& type,
                           std::string const& name, std::string const& stage, std::string const& value);
    void link(Graph& g, NodeId from, std::string const& out, NodeId to, std::string const& in);
    void build(Engine& e, Graph const& g, StepRegistry const& steps);
    void add_stage(Graph& g, char const* name);

    template<typename T>
    T* require(piper::result<T*> external, char const* name)
    {
        if (not external)
        {
            fail(std::string{ name } + ": " + external.error().message());
        }
        return *external;
    }
}

#endif
