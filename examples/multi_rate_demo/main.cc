#include <chrono>
#include <cmath>
#include <stdint.h>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"

namespace multi_rate_demo
{
    using piper::engine::HashedString;
    using piper::engine::nanoseconds;
    using piper::engine::seconds_f;
    using namespace std::chrono_literals;

    constexpr nanoseconds control_period = 1ms;
    constexpr int         tick_count     = 4000;
    constexpr nanoseconds sample_period  = 20ms;
    constexpr nanoseconds stamp_jitter   = 3ms;
    constexpr nanoseconds latency_min    = 1ms;
    constexpr nanoseconds latency_max    = 15ms;
    constexpr double      noise_sigma    = 0.01;
    constexpr double      signal_hz      = 0.5;
    constexpr nanoseconds warmup         = 100ms;

    double truth(nanoseconds t)
    {
        return std::sin(2.0 * std::numbers::pi * signal_hz * seconds_f(t).count());
    }

    struct Sample
    {
        double      value;
        nanoseconds stamp;
        nanoseconds received;
    };

    // Simulated 50 Hz sensor: jittered acquisition, noisy value, variable delivery latency.
    class Sensor
    {
    public:
        Sample next()
        {
            nanoseconds const stamp = sample_period * count_ + nanoseconds{ jitter_(rng_) };
            ++count_;
            double const value = truth(stamp) + noise_(rng_);
            return Sample{ value, stamp, stamp + nanoseconds{ latency_(rng_) } };
        }

    private:
        std::mt19937                           rng_{42};
        std::uniform_int_distribution<int64_t> jitter_{ -stamp_jitter.count(), stamp_jitter.count() };
        std::uniform_int_distribution<int64_t> latency_{ latency_min.count(), latency_max.count() };
        std::normal_distribution<double>       noise_{ 0.0, noise_sigma };
        int                                    count_{0};
    };

    std::string read_file(std::string const& path)
    {
        std::ifstream in(path);
        if (not in)
        {
            throw std::runtime_error("could not open " + path);
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        return buf.str();
    }

    void tick(piper::engine::Engine& engine, HashedString stage)
    {
        if (std::error_code const error = engine.tick(stage))
        {
            throw std::system_error(error, "stage " + std::string{ stage.name });
        }
    }

    int run(int argc, char** argv)
    {
        std::string pipeline_path = std::string{ PIPER_SOURCE_DIR } + "/examples/multi_rate_demo/multi_rate_demo.piper";
        if (argc >= 2)
        {
            pipeline_path = argv[1];
        }
        std::string csv_path = "multi_rate_demo.csv";
        if (argc >= 3)
        {
            csv_path = argv[2];
        }

        piper::NodeRegistry node_reg;
        piper::register_builtin_nodes(node_reg);

        auto const loaded = piper::v2::deserialize(read_file(pipeline_path), node_reg);
        if (not loaded.diagnostics.empty())
        {
            for (auto const& d : loaded.diagnostics)
            {
                std::fprintf(stderr, "  - %s\n", d.message.c_str());
            }
            throw std::runtime_error("load failed: " + pipeline_path);
        }

        piper::engine::StepRegistry step_reg;
        piper::engine::register_builtin_steps(step_reg);

        // Simulated time keeps runs reproducible; a real host keeps the
        // default monotonic clock and stamps samples with monotonic_now().
        nanoseconds sim_time{ 0 };
        piper::engine::Engine engine;
        engine.set_clock([&sim_time] { return sim_time; });
        auto const build = engine.build(loaded.graph, step_reg);
        if (not build.ok)
        {
            for (auto const& d : build.diagnostics)
            {
                std::fprintf(stderr, "  - %s\n", d.message.c_str());
            }
            throw std::runtime_error("build failed");
        }

        auto const sensor_value = engine.input<double>("sensor_value");
        auto const sensor_stamp = engine.input<int64_t>("sensor_stamp");
        if (not (sensor_value and sensor_stamp))
        {
            throw std::runtime_error("missing external input sensor_value or sensor_stamp");
        }

        struct Probe
        {
            char const*   name;
            double const* value;
            double        sq_error;
        };
        std::vector<Probe> probes;
        for (char const* name : { "probe_zoh", "probe_foh_stamp", "probe_foh_reception", "probe_tracker" })
        {
            auto const value = engine.output<double>(name);
            if (not value)
            {
                throw std::runtime_error(std::string{ name } + ": " + value.error().message());
            }
            probes.push_back(Probe{ name, *value, 0.0 });
        }

        std::ofstream csv(csv_path);
        if (not csv)
        {
            throw std::runtime_error("could not open " + csv_path + " for writing");
        }
        csv << "tick,t,truth";
        for (auto const& p : probes)
        {
            csv << ',' << p.name;
        }
        csv << '\n';

        HashedString const sample_stage{ "sample" };
        HashedString const control_stage{ "control" };

        Sensor sensor;
        Sample pending = sensor.next();
        int    received = 0;
        int    scored   = 0;
        for (int i = 0; i < tick_count; ++i)
        {
            sim_time = control_period * i;

            // Producer-driven: the "sample" stage runs only when a measurement arrived.
            while (pending.received <= sim_time)
            {
                **sensor_value = pending.value;
                **sensor_stamp = pending.stamp.count();
                tick(engine, sample_stage);
                ++received;
                pending = sensor.next();
            }
            tick(engine, control_stage);

            double const expected = truth(sim_time);
            csv << i << ',' << seconds_f(sim_time).count() << ',' << expected;
            for (auto& p : probes)
            {
                csv << ',' << *p.value;
                if (sim_time >= warmup)
                {
                    double const e = *p.value - expected;
                    p.sq_error += e * e;
                }
            }
            csv << '\n';
            if (sim_time >= warmup)
            {
                ++scored;
            }
        }

        std::printf("multi_rate_demo: %d samples in, %d ticks out -> %s\n",
                    received, tick_count, csv_path.c_str());
        std::printf("  rms error vs truth (t >= %.1f s):\n", seconds_f(warmup).count());
        for (auto const& p : probes)
        {
            std::printf("    %-20s %.4f\n", p.name, std::sqrt(p.sq_error / static_cast<double>(scored)));
        }
        return 0;
    }
}

int main(int argc, char** argv)
{
    try
    {
        return multi_rate_demo::run(argc, argv);
    }
    catch (std::exception const& e)
    {
        std::fprintf(stderr, "multi_rate_demo: %s\n", e.what());
        return 1;
    }
}
