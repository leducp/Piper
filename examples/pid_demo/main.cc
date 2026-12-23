#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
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
    constexpr double tick_period = 0.001;   // matches the engine's hardcoded rate
    constexpr int    tick_count  = 4000;    // 4 s of simulation
    constexpr int    profile_period = 1000;    // switch profiles every 1 s

    char const* profile_at(int tick)
    {
        int const phase = (tick / profile_period) % 4;
        if (phase == 0) { return "tight"; }
        if (phase == 1) { return "loose"; }
        if (phase == 2) { return "bypass"; }
        return "tight";
    }

    int profile_index(char const* name)
    {
        std::string const s{ name };
        if (s == "tight")  { return 0; }
        if (s == "loose")  { return 1; }
        if (s == "bypass") { return 2; }
        return -1;
    }

    // Square setpoint, period 2 s, amplitude 1.
    float square_setpoint(double t)
    {
        double const phase = std::fmod(t, 2.0);
        if (phase < 1.0) { return 1.0f; }
        return -1.0f;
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
    auto const       command        = engine.input<float>("command");
    auto const probe_command  = engine.output<float>("probe_command");
    auto const probe_pid_out  = engine.output<float>("probe_pid_out");
    auto const probe_measured = engine.output<float>("probe_measured");
    if (not (command and probe_command and probe_pid_out and probe_measured))
    {
        std::fprintf(stderr, "pid_demo: missing 'command' input or a probe "
                             "(check the 'value' external names on the externals)\n");
        return 1;
    }

    using Probe = std::pair<char const*, float const*>;
    Probe const probes[] = {
        { "probe_command",  *probe_command  },
        { "probe_pid_out",  *probe_pid_out  },
        { "probe_measured", *probe_measured },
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
    std::printf("  profiles: tight(0) loose(1) bypass(2), 1 s each\n");

    char const* current_profile = nullptr;
    for (int i = 0; i < tick_count; ++i)
    {
        char const* desired = profile_at(i);
        if (desired != current_profile)
        {
            engine.set_profile(desired);
            current_profile = desired;
        }

        double const t = static_cast<double>(i) * tick_period;
        **command = square_setpoint(t);

        if (std::error_code const error = engine.play())
        {
            std::fprintf(stderr, "pid_demo: tick %d failed: %s\n", i, error.message().c_str());
            return 1;
        }

        csv << i << ',' << t << ',' << profile_index(current_profile);
        for (auto const& [_, p] : probes)
        {
            csv << ',' << *p;
        }
        csv << '\n';
    }

    std::printf("pid_demo: wrote %d samples to %s\n", tick_count, csv_path.c_str());
    return 0;
}
