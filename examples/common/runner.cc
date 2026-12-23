#include <cstdio>
#include <fstream>

#include "runner.h"

#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/graph.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/registry.h"

namespace piper_demo
{
    std::size_t profile_index(piper::Graph const& graph, piper::engine::HashedString current)
    {
        std::size_t index = 0;
        while (index < graph.profiles().size() and graph.profiles()[index].name != current.name)
        {
            ++index;
        }
        return index;
    }

    int run(Demo const& demo, int argc, char** argv)
    {
        char const* const name = demo.name.c_str();
        std::string pipeline_path = std::string{ PIPER_SOURCE_DIR } + "/examples/" + demo.name + "/" + demo.name + ".piper";
        if (argc >= 2)
        {
            pipeline_path = argv[1];
        }
        std::string csv_path = demo.name + ".csv";
        if (argc >= 3)
        {
            csv_path = argv[2];
        }

        // Load the graph. The node registry knows the pins and members of each type.
        auto const text = piper::read_file(pipeline_path);
        if (not text)
        {
            std::fprintf(stderr, "%s: could not open %s: %s\n", name, pipeline_path.c_str(), text.error().message().c_str());
            return 1;
        }
        piper::NodeRegistry node_reg;
        piper::register_builtin_nodes(node_reg);
        auto const loaded = piper::v2::deserialize(*text, node_reg);
        if (not loaded.diagnostics.empty())
        {
            std::fprintf(stderr, "%s: %s does not load cleanly\n", name, pipeline_path.c_str());
            for (auto const& d : loaded.diagnostics)
            {
                std::fprintf(stderr, "  - %s\n", d.message.c_str());
            }
            return 1;
        }

        // Build the engine. The step registry makes the code that runs each type.
        piper::engine::StepRegistry step_reg;
        piper::engine::register_builtin_steps(step_reg);
        piper::engine::Engine engine;
        auto const build = engine.build(loaded.graph, step_reg);
        if (not build.ok)
        {
            std::fprintf(stderr, "%s: build failed (%zu diagnostics)\n", name, build.diagnostics.size());
            for (auto const& d : build.diagnostics)
            {
                std::fprintf(stderr, "  - %s\n", d.message.c_str());
            }
            return 1;
        }

        std::ofstream csv(csv_path);
        if (not csv)
        {
            std::fprintf(stderr, "%s: could not open %s for writing\n", name, csv_path.c_str());
            return 1;
        }

        // Find the probes by the external name of each external_output node.
        // The pointers stay valid until the next build.
        std::vector<float const*> probes;
        bool const with_profile = loaded.graph.profiles().size() > 1;
        csv << "tick,t";
        if (with_profile)
        {
            csv << ",profile";
        }
        for (auto const& probe : demo.probes)
        {
            auto const value = engine.output<float>(probe);
            if (not value)
            {
                std::fprintf(stderr, "%s: output %s: %s\n", name, probe.c_str(), value.error().message().c_str());
                return 1;
            }
            probes.push_back(*value);
            csv << ',' << probe;
        }
        csv << '\n';

        std::printf("%s: loaded %s\n", name, pipeline_path.c_str());
        std::printf("  probes: %zu\n", probes.size());
        if (with_profile)
        {
            std::printf("  profiles:");
            for (std::size_t i = 0; i < loaded.graph.profiles().size(); ++i)
            {
                std::printf(" %s(%zu)", loaded.graph.profiles()[i].name.c_str(), i);
            }
            std::printf("\n");
        }

        // Each tick runs every stage once, in order.
        for (int tick = 0; tick < tick_count; ++tick)
        {
            std::error_code error;
            if (demo.before_tick)
            {
                error = demo.before_tick(engine, tick);
            }
            if (not error)
            {
                error = engine.play();
            }
            if (error)
            {
                std::fprintf(stderr, "%s: tick %d failed: %s\n", name, tick, error.message().c_str());
                return 1;
            }

            csv << tick << ',' << tick * tick_period;
            if (with_profile)
            {
                csv << ',' << profile_index(loaded.graph, engine.current_profile());
            }
            for (float const* probe : probes)
            {
                csv << ',' << *probe;
            }
            csv << '\n';
        }

        std::printf("%s: wrote %d samples to %s\n", name, tick_count, csv_path.c_str());
        return 0;
    }
}
