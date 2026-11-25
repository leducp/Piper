#include <array>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"

namespace
{
    constexpr double tick_period = 0.01;  // Matches dt in the demo graph.
    constexpr int ticks_per_profile = 600;
    constexpr std::array profiles{ "tight", "loose" };

    float setpoint_at(int tick)
    {
        // Apply the same angle command from 1 to 3.5 seconds in each profile.
        if (tick >= 100 and tick < 350) { return 0.15f; }
        return 0.0f;
    }
}

int main(int argc, char** argv)
{
    std::string const default_pipeline =
        std::string{ PIPER_SOURCE_DIR } + "/examples/pid_demo/pid_demo.piper";
    std::string pipeline_path = default_pipeline;
    if (argc >= 2)
    {
        pipeline_path = argv[1];
    }
    std::string csv_path = "pid_demo.csv";
    if (argc >= 3)
    {
        csv_path = argv[2];
    }

    std::ifstream in(pipeline_path);
    if (not in)
    {
        std::fprintf(stderr, "pid_demo: could not open %s\n", pipeline_path.c_str());
        return 1;
    }
    std::ostringstream buf;
    buf << in.rdbuf();

    piper::NodeRegistry node_reg;
    piper::register_builtin_nodes(node_reg);
    auto const lr = piper::v2::deserialize(buf.str(), node_reg);

    piper::engine::StepRegistry step_reg;
    piper::engine::register_builtin_steps(step_reg);

    piper::engine::Engine engine;
    auto const build = engine.build(lr.graph, step_reg);
    if (not build.ok)
    {
        std::fprintf(stderr, "pid_demo: build failed (%zu diagnostics)\n",
                     build.diagnostics.size());
        for (auto const& d : build.diagnostics)
        {
            std::fprintf(stderr, "  - %s\n", d.message.c_str());
        }
        return 1;
    }

    // Host-driven setpoint and probe handles, all looked up by name.
    auto*       command        = engine.input<float>("command");
    auto const* probe_command  = engine.output<float>("probe_command");
    auto const* probe_pid_out  = engine.output<float>("probe_pid_out");
    auto const* probe_measured = engine.output<float>("probe_measured");
    if (not (command and probe_command and probe_pid_out and probe_measured))
    {
        std::fprintf(stderr, "pid_demo: missing 'command' input or a probe "
                             "(check the 'value' external names on the externals)\n");
        return 1;
    }

    using Probe = std::pair<char const*, float const*>;
    Probe const probes[] = {
        { "probe_command",  probe_command  },
        { "probe_pid_out",  probe_pid_out  },
        { "probe_measured", probe_measured },
    };

    std::ofstream csv(csv_path);
    if (not csv)
    {
        std::fprintf(stderr, "pid_demo: could not open %s for writing\n", csv_path.c_str());
        return 1;
    }
    csv << "tick,t,profile";
    for (auto const& [name, _] : probes)
    {
        csv << ',' << name;
    }
    csv << '\n';

    std::printf("pid_demo: loaded %s\n", pipeline_path.c_str());
    std::printf("  probes: %zu\n", std::size(probes));
    std::printf("  profiles: tight(0) loose(1), 6 s each\n");

    int tick = 0;
    for (std::size_t profile = 0; profile < profiles.size(); ++profile)
    {
        if (not engine.set_profile(profiles[profile]))
        {
            std::fprintf(stderr, "pid_demo: missing profile '%s'\n", profiles[profile]);
            return 1;
        }
        for (int phase_tick = 0; phase_tick < ticks_per_profile; ++phase_tick, ++tick)
        {
            *command = setpoint_at(phase_tick);
            engine.play();
            csv << tick << ',' << tick * tick_period << ',' << profile;
            for (auto const& [_, p] : probes)
            {
                csv << ',' << *p;
            }
            csv << '\n';
        }
    }

    std::printf("pid_demo: wrote %d samples to %s\n", tick, csv_path.c_str());
    return 0;
}
