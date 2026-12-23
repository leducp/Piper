#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "piper/builtin_nodes.h"
#include "piper/engine/builtin_steps.h"

#include "cases.h"

namespace piper_bench
{
    int run(Options const& opt)
    {
        Registries reg;
        piper::register_builtin_nodes(reg.nodes);
        piper::engine::register_builtin_steps(reg.steps);

        timer_floor();
        double const floor_ns = timer_floor();

        char const* build_type = "optimized, NDEBUG";
#ifndef NDEBUG
        build_type = "assertions on (not a Release build)";
#endif
#if defined(__VERSION__)
        std::printf("piper_engine_bench: compiler %s, %s\n", __VERSION__, build_type);
#else
        std::printf("piper_engine_bench: %s\n", build_type);
#endif
        std::printf("med/min: ns per tick over batches of ~%.0f ms, median/min of %d batches.\n",
                    opt.rep_ms, opt.reps);
        std::printf("p99/max: %zu ticks timed one by one; includes one clock read (~%.0f ns).\n",
                    opt.latency_ticks, floor_ns);
        std::printf("ns/step: med / steps. allocs: heap allocations per tick.\n");
        std::printf("All levels are checked to give the same outputs as Piper (1e-12).\n");

        bench_chain(reg, opt);
        bench_pid(reg, opt);
        bench_breakdown(reg, opt);
        return 0;
    }
}

int main(int argc, char** argv)
{
    piper_bench::Options opt;
    if (argc >= 2)
    {
        opt.reps = std::max(1, std::atoi(argv[1]));
    }
    return piper_bench::run(opt);
}
