#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "piper/attribute.h"
#include "piper/builtin_nodes.h"
#include "piper/node_type.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/hashed_string.h"
#include "piper/engine/step.h"

#include "graphs.h"
#include "measure.h"

namespace piper_bench
{
    using piper::AttributeSpec;
    using piper::NodeType;
    using piper::Point;
    using piper::engine::HashedString;
    using piper::engine::InputRef;
    using piper::engine::Step;

    class NoopStep final : public Step
    {
    public:
        std::error_code compute(HashedString) override { return {}; }
    };

    enum class ReadBy
    {
        Name,
        Handle,
        Pointer,   // resolved on the first compute()
    };

    template<ReadBy By>
    class SumStep final : public Step
    {
    public:
        SumStep(std::vector<std::string> names) : names_{std::move(names)} {}

        std::error_code declare_io() override
        {
            handles_.clear();
            pointers_.clear();
            for (auto const& n : names_)
            {
                if (std::error_code const error = declare_input(n, handles_.emplace_back()))
                {
                    return error;
                }
            }
            return declare_output("out", out_);
        }

        std::error_code compute(HashedString) override
        {
            if constexpr (By == ReadBy::Pointer)
            {
                if (pointers_.empty())
                {
                    for (auto const& n : names_)
                    {
                        pointers_.push_back(&input<double>(n)->get());
                    }
                }
            }
            double acc = 0.0;
            if constexpr (By == ReadBy::Name)
            {
                for (auto const& n : names_)
                {
                    acc += *input<double>(n);
                }
            }
            else if constexpr (By == ReadBy::Handle)
            {
                for (auto h : handles_)
                {
                    acc += *input(h);
                }
            }
            else
            {
                for (double const* p : pointers_)
                {
                    acc += *p;
                }
            }
            out_ = acc;
            return {};
        }

    private:
        std::vector<std::string>      names_;
        std::vector<InputRef<double>> handles_;
        std::vector<double const*>    pointers_;
        double                        out_{0.0};
    };

    std::string long_pin_name(std::size_t k)
    {
        return "a_long_input_pin_name_past_the_sso_buf_" + std::to_string(k);
    }

    std::vector<std::string> pin_names(std::size_t k, bool long_names)
    {
        std::vector<std::string> names;
        for (std::size_t i = 0; i < k; ++i)
        {
            if (long_names)
            {
                names.push_back(long_pin_name(i));
            }
            else
            {
                names.push_back("in" + std::to_string(i));
            }
        }
        return names;
    }

    // One constant fanned out to every input of a sum step, on one stage.
    template<ReadBy By>
    struct SumPipeline
    {
        Engine engine;
        NodeId sum{piper::invalid_node_id};

        SumPipeline(Registries const& reg, std::vector<std::string> const& names)
        {
            NodeType nt;
            nt.type     = "bench_sum";
            nt.category = "bench";
            for (auto const& n : names)
            {
                nt.attributes.push_back({ n, "double", AttributeSpec::Role::Input, "" });
            }
            nt.attributes.push_back({ "out", "double", AttributeSpec::Role::Output, "" });

            StepRegistry sr;
            piper::engine::register_builtin_steps(sr);
            sr.add("bench_sum", [names] { return std::make_shared<SumStep<By>>(names); });

            Graph g;
            add_stage(g, "s");
            NodeId const c = add_valued_node(g, reg, "constant<double>", "c", "s", "1.5");
            sum = g.add_node(nt, "sum", "s", Point{ 0.0f, 0.0f });
            for (auto const& n : names)
            {
                link(g, c, "out", sum, n);
            }
            build(engine, g, sr);

            engine.tick("s");
            check_close(1.5 * static_cast<double>(names.size()),
                        *engine.step_for(sum)->output<double>("out"), "bench_sum");
        }
    };

    // n empty steps on one stage. With `disabled_every` > 0, one step in that many is disabled.
    Graph make_noop_graph(std::size_t n, std::size_t disabled_every)
    {
        NodeType nt;
        nt.type     = "bench_noop";
        nt.category = "bench";
        Graph g;
        add_stage(g, "s");
        for (std::size_t i = 0; i < n; ++i)
        {
            NodeId const id = g.add_node(nt, "n" + std::to_string(i), "s", Point{ 0.0f, 0.0f });
            if (disabled_every > 0 and i % disabled_every == 0)
            {
                g.set_node_mode(g.default_profile_name(), id, "disable");
            }
        }
        return g;
    }

    void bench_dispatch(Options const& opt)
    {
        std::printf("  Per-step dispatch: N empty steps on one stage, tick(stage) vs virtual calls\n");
        std::printf("  on the same Step objects.\n");
        print_columns();
        HashedString const stage{ "s" };
        StepRegistry sr;
        sr.add("bench_noop", [] { return std::make_shared<NoopStep>(); });
        std::vector<double> xs;
        std::vector<double> engine_med;
        std::vector<double> virtual_med;
        for (std::size_t n : { std::size_t{1}, std::size_t{16}, std::size_t{64} })
        {
            Graph const g = make_noop_graph(n, 0);
            Engine e;
            build(e, g, sr);
            std::vector<Step*> steps;
            for (auto const& node : g.nodes())
            {
                steps.push_back(e.step_for(node.id));
            }

            std::string const count = ", N=" + std::to_string(n);
            Result const r_engine = measure_row("Piper tick()" + count, n,
                                                [&](std::size_t) { e.tick(stage); }, opt);
            Result const r_virtual = measure_row("virtual compute()" + count, n, [&](std::size_t)
            {
                for (Step* s : steps)
                {
                    s->compute(stage);
                }
            }, opt);
            xs.push_back(static_cast<double>(n));
            engine_med.push_back(r_engine.median);
            virtual_med.push_back(r_virtual.median);
        }

        Engine partly_disabled;
        build(partly_disabled, make_noop_graph(64, 8), sr);
        measure_row("Piper tick(), N=64, 8 disabled", 56,
                    [&](std::size_t) { partly_disabled.tick(stage); }, opt);

        Engine fixed_clock;
        build(fixed_clock, make_noop_graph(1, 0), sr);
        fixed_clock.set_clock([] { return std::chrono::nanoseconds{ 0 }; });
        Result const r_fixed = measure_row("Piper tick(), N=1, const clock", 1,
                                           [&](std::size_t) { fixed_clock.tick(stage); }, opt);

        Fit const f_engine  = fit_line(xs, engine_med);
        Fit const f_virtual = fit_line(xs, virtual_med);
        std::printf("  per step: Piper %.2f ns, virtual call %.2f ns -> engine bookkeeping %.2f ns\n",
                    f_engine.slope, f_virtual.slope, f_engine.slope - f_virtual.slope);
        std::printf("  per tick: 1-step tick() %.2f ns, %.2f ns with a constant clock -> clock read %.2f ns\n",
                    engine_med[0], r_fixed.median, engine_med[0] - r_fixed.median);
    }

    template<ReadBy By>
    void bench_reads(Registries const& reg, Options const& opt, std::string const& label, bool long_names)
    {
        HashedString const stage{ "s" };
        std::vector<double> ks;
        std::vector<double> meds;
        for (std::size_t k : { std::size_t{1}, std::size_t{4}, std::size_t{16} })
        {
            SumPipeline<By> p{ reg, pin_names(k, long_names) };
            Result const r = measure_row(label + ", K=" + std::to_string(k), 2,
                                         [&](std::size_t) { p.engine.tick(stage); }, opt);
            ks.push_back(static_cast<double>(k));
            meds.push_back(r.median);
        }
        std::printf("  -> %.2f ns per input read\n", fit_line(ks, meds).slope);
    }

    void bench_direct_calls(Registries const& reg, Options const& opt)
    {
        std::printf("\n  Direct calls on a built step, outside tick() (one call per 'tick').\n");
        print_columns();
        std::string const long_name = long_pin_name(0);
        SumPipeline<ReadBy::Name> p{ reg, { "in0", long_name } };
        Step* s = p.engine.step_for(p.sum);
        double const& direct = *s->input<double>("in0");

        measure_row("input<double>(\"in0\")", 1, [&](std::size_t)
        {
            double const& v = *s->input<double>("in0");
            escape(v);
        }, opt);
        measure_row("input<double>(40-char name)", 1, [&](std::size_t)
        {
            double const& v = *s->input<double>(long_name);
            escape(v);
        }, opt);
        measure_row("input<double>(\"dt_in\"), not wired", 1, [&](std::size_t)
        {
            bool const b = s->input<double>("dt_in").has_value();
            escape(b);
        }, opt);
        measure_row("read through a reference", 1, [&](std::size_t)
        {
            double const v = direct;
            escape(v);
        }, opt);
    }

    void run(Options const& opt)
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
        std::printf("ns/step: med / steps. allocs: heap allocations per tick.\n\n");

        bench_dispatch(opt);

        std::printf("\n  Input reads: a step summing K inputs, all fed by one constant, tick(stage).\n");
        print_columns();
        bench_reads<ReadBy::Name>   (reg, opt, "input(name), short names",   false);
        bench_reads<ReadBy::Name>   (reg, opt, "input(name), 40-char names", true);
        bench_reads<ReadBy::Handle> (reg, opt, "input(handle)",             false);
        bench_reads<ReadBy::Pointer>(reg, opt, "pointers resolved once",     false);

        bench_direct_calls(reg, opt);
    }
}

int main(int argc, char** argv)
{
    piper_bench::Options opt;
    if (argc >= 2)
    {
        opt.reps = std::max(1, std::atoi(argv[1]));
    }
    piper_bench::run(opt);
    return 0;
}
