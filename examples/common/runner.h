#ifndef PIPER_EXAMPLES_COMMON_RUNNER_H
#define PIPER_EXAMPLES_COMMON_RUNNER_H

#include <functional>
#include <string>
#include <system_error>
#include <vector>

#include "piper/engine/engine.h"

namespace piper_demo
{
    constexpr double tick_period = 0.001;   // the default `dt` of the built-in steps
    constexpr int    tick_count  = 4000;

    struct Demo
    {
        std::string              name;     // of the folder, the .piper file and the .csv file
        std::vector<std::string> probes;   // external outputs to record

        // What the host does before each tick; nothing by default.
        std::function<std::error_code(piper::engine::Engine&, int tick)> before_tick{};
    };

    // Runs the pipeline and writes its probes to a CSV file, one row per tick.
    // Command line: [pipeline.piper [output.csv]]. Returns the exit status.
    int run(Demo const& demo, int argc, char** argv);
}

#endif
