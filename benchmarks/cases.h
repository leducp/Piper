#ifndef PIPER_BENCHMARKS_CASES_H
#define PIPER_BENCHMARKS_CASES_H

#include <array>
#include <cstddef>
#include <string>

#include "graphs.h"
#include "measure.h"

namespace piper_bench
{
    constexpr std::size_t Inlined       = 0;
    constexpr std::size_t NoinlineCalls = 1;
    constexpr std::size_t RuntimeSwitch = 2;
    constexpr std::size_t Virtual       = 3;
    constexpr std::size_t PiperPlay     = 4;
    constexpr std::size_t PiperTick     = 5;
    constexpr std::size_t LevelCount    = 6;

    std::array<char const*, LevelCount> const level_labels = {
        "A inlined calls (ceiling)",
        "B noinline calls",
        "C switch on runtime config",
        "D virtual calls via pointers",
        "E Piper play()",
        "E Piper tick(stage)",
    };

    // `ticks` are the levels in order. Checks them against Piper's play()
    // over `checked` ticks, then times and prints each one.
    template<typename... Ticks>
    std::array<Result, LevelCount> run_levels(std::string const& pipeline, std::size_t checked,
                                              std::array<std::size_t, LevelCount> const& steps,
                                              Options const& opt, Ticks&... ticks)
    {
        for (std::size_t i = 0; i < checked; ++i)
        {
            std::array const outputs = { ticks(i)... };
            for (std::size_t l = 0; l < LevelCount; ++l)
            {
                check_close(outputs[PiperPlay], outputs[l],
                            pipeline + ", " + level_labels[l] + ", tick " + std::to_string(i));
            }
        }

        std::array<Result, LevelCount> const results = { measure(ticks, opt)... };
        for (std::size_t l = 0; l < LevelCount; ++l)
        {
            print_row(level_labels[l], steps[l], results[l]);
        }
        return results;
    }

    class VirtualStep
    {
    public:
        virtual ~VirtualStep() = default;
        virtual void compute() = 0;
    };

    void bench_chain(Registries const& reg, Options const& opt);
    void bench_pid(Registries const& reg, Options const& opt);
    void bench_breakdown(Registries const& reg, Options const& opt);
}

#endif
