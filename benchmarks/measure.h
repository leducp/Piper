#ifndef PIPER_BENCHMARKS_MEASURE_H
#define PIPER_BENCHMARKS_MEASURE_H

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "alloc_counter.h"

#if defined(_MSC_VER)
#define PIPER_BENCH_NOINLINE __declspec(noinline)
#else
#define PIPER_BENCH_NOINLINE __attribute__((noinline))
#endif

namespace piper_bench
{
    using SteadyClock = std::chrono::steady_clock;

    // Forces `value` to be materialized: the optimizer cannot drop the work producing it.
    template<typename T>
    void escape(T const& value)
    {
#if defined(__GNUC__) || defined(__clang__)
        asm volatile("" : : "r"(&value) : "memory");
#else
        T volatile sink = value;
        (void)sink;
#endif
    }

    // A value the compiler cannot constant-fold.
    double runtime(double value);

    [[noreturn]] void fail(std::string const& message);
    void check_close(double expected, double actual, std::string const& what);

    struct Options
    {
        int         reps{11};
        double      rep_ms{10.0};
        std::size_t latency_ticks{100000};
    };

    struct Result
    {
        double median{0.0};
        double min{0.0};
        double p99{0.0};
        double max{0.0};
        double allocs{0.0};
    };

    double elapsed_ns(SteadyClock::time_point t0, SteadyClock::time_point t1);
    double quantile(std::vector<double>& samples, double share);

    // median/min: batches of ticks timed together. p99/max: each tick timed
    // alone, so they include the cost of one steady_clock read.
    template<typename Tick>
    Result measure(Tick&& tick, Options const& opt)
    {
        std::size_t counter = 0;
        auto run = [&](std::size_t iters)
        {
            for (std::size_t i = 0; i < iters; ++i)
            {
                tick(counter);
                ++counter;
            }
        };

        double const target_ns = opt.rep_ms * 1e6;
        std::size_t iters = 64;
        while (true)
        {
            auto const t0 = SteadyClock::now();
            run(iters);
            double const ns = elapsed_ns(t0, SteadyClock::now());
            if (ns >= target_ns * 0.25)
            {
                iters = static_cast<std::size_t>(static_cast<double>(iters) * target_ns / ns) + 1;
                break;
            }
            iters *= 2;
        }

        std::vector<double> per_tick;
        per_tick.reserve(static_cast<std::size_t>(opt.reps));
        std::size_t allocs = 0;
        for (int r = 0; r < opt.reps; ++r)
        {
            std::size_t const a0 = piper::fixtures::allocation_count();
            auto const t0 = SteadyClock::now();
            run(iters);
            auto const t1 = SteadyClock::now();
            allocs += piper::fixtures::allocation_count() - a0;
            per_tick.push_back(elapsed_ns(t0, t1) / static_cast<double>(iters));
        }
        std::sort(per_tick.begin(), per_tick.end());

        Result result;
        result.median = per_tick[per_tick.size() / 2];
        result.min    = per_tick.front();
        result.allocs = static_cast<double>(allocs)
                      / (static_cast<double>(opt.reps) * static_cast<double>(iters));

        std::vector<double> latency(opt.latency_ticks);
        for (auto& sample : latency)
        {
            auto const t0 = SteadyClock::now();
            tick(counter);
            auto const t1 = SteadyClock::now();
            ++counter;
            sample = elapsed_ns(t0, t1);
        }
        result.p99 = quantile(latency, 0.99);
        result.max = quantile(latency, 1.0);
        return result;
    }

    void print_columns();
    void print_row(std::string const& label, std::size_t steps, Result const& r);

    template<typename Tick>
    Result measure_row(std::string const& label, std::size_t steps, Tick&& tick, Options const& opt)
    {
        Result const r = measure(tick, opt);
        print_row(label, steps, r);
        return r;
    }

    struct Fit
    {
        double intercept{0.0};
        double slope{0.0};
    };

    Fit fit_line(std::vector<double> const& x, std::vector<double> const& y);

    // Median cost of one steady_clock read.
    double timer_floor();
}

#endif
