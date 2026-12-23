#include "measure.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace piper_bench
{
    constexpr double tolerance = 1e-12;

    double runtime(double value)
    {
        double volatile source = value;
        return source;
    }

    [[noreturn]] void fail(std::string const& message)
    {
        std::fprintf(stderr, "piper_engine_bench: %s\n", message.c_str());
        std::exit(1);
    }

    void check_close(double expected, double actual, std::string const& what)
    {
        // False for a NaN or an infinity too.
        bool const close = std::fabs(expected - actual) <= tolerance;
        if (not close)
        {
            fail("result mismatch in " + what + ": expected " + std::to_string(expected)
                 + ", got " + std::to_string(actual));
        }
    }

    double elapsed_ns(SteadyClock::time_point t0, SteadyClock::time_point t1)
    {
        return std::chrono::duration<double, std::nano>(t1 - t0).count();
    }

    double quantile(std::vector<double>& samples, double share)
    {
        std::sort(samples.begin(), samples.end());
        return samples[static_cast<std::size_t>(share * static_cast<double>(samples.size() - 1))];
    }

    void print_columns()
    {
        std::printf("  %-34s %5s %8s %8s %8s %9s %8s %7s\n",
                    "level", "steps", "med", "min", "p99", "max", "ns/step", "allocs");
    }

    void print_row(std::string const& label, std::size_t steps, Result const& r)
    {
        std::printf("  %-34s %5zu %8.1f %8.1f %8.0f %9.0f %8.2f %7.2f\n",
                    label.c_str(), steps, r.median, r.min, r.p99, r.max,
                    r.median / static_cast<double>(steps), r.allocs);
    }

    Fit fit_line(std::vector<double> const& x, std::vector<double> const& y)
    {
        double const n = static_cast<double>(x.size());
        double sx  = 0.0;
        double sy  = 0.0;
        double sxx = 0.0;
        double sxy = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            sx  += x[i];
            sy  += y[i];
            sxx += x[i] * x[i];
            sxy += x[i] * y[i];
        }
        Fit f;
        f.slope     = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        f.intercept = (sy - f.slope * sx) / n;
        return f;
    }

    double timer_floor()
    {
        std::vector<double> samples(100000);
        for (auto& sample : samples)
        {
            auto const t0 = SteadyClock::now();
            auto const t1 = SteadyClock::now();
            sample = elapsed_ns(t0, t1);
        }
        return quantile(samples, 0.5);
    }
}
