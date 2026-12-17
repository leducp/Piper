#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "piper/attribute.h"
#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/link.h"
#include "piper/node_type.h"
#include "piper/registry.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/hashed_string.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

#include "alloc_counter.h"

#if defined(_MSC_VER)
#define PIPER_BENCH_NOINLINE __declspec(noinline)
#else
#define PIPER_BENCH_NOINLINE __attribute__((noinline))
#endif

namespace piper_bench
{
    using piper::AttributeSpec;
    using piper::Graph;
    using piper::NodeId;
    using piper::NodeType;
    using piper::PinRef;
    using piper::Point;
    using piper::engine::Engine;
    using piper::engine::HashedString;
    using piper::engine::InputRef;
    using piper::engine::Step;
    using piper::engine::StepRegistry;
    using SteadyClock = std::chrono::steady_clock;

    constexpr double tolerance = 1e-12;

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
        if (std::fabs(expected - actual) > tolerance)
        {
            fail("result mismatch in " + what + ": expected " + std::to_string(expected)
                 + ", got " + std::to_string(actual));
        }
    }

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

    double elapsed_ns(SteadyClock::time_point t0, SteadyClock::time_point t1)
    {
        return std::chrono::duration<double, std::nano>(t1 - t0).count();
    }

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
            std::size_t const a0 = allocation_count();
            auto const t0 = SteadyClock::now();
            run(iters);
            auto const t1 = SteadyClock::now();
            allocs += allocation_count() - a0;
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
        std::sort(latency.begin(), latency.end());
        auto const p99_index = static_cast<std::size_t>(0.99 * static_cast<double>(latency.size() - 1));
        result.p99 = latency[p99_index];
        result.max = latency.back();
        return result;
    }

    void print_columns()
    {
        std::printf("  %-34s %5s %8s %8s %8s %9s %8s %7s\n",
                    "level", "steps", "med", "min", "p99", "max", "ns/step", "allocs");
    }

    void print_row(char const* label, std::size_t steps, Result const& r)
    {
        std::printf("  %-34s %5zu %8.1f %8.1f %8.0f %9.0f %8.2f %7.2f\n",
                    label, steps, r.median, r.min, r.p99, r.max,
                    r.median / static_cast<double>(steps), r.allocs);
    }

    struct Fit
    {
        double intercept{0.0};
        double slope{0.0};
    };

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

    struct Registries
    {
        piper::NodeRegistry nodes;
        StepRegistry        steps;
    };

    NodeId add_node(Graph& g, Registries const& reg, std::string const& type,
                    std::string const& name, std::string const& stage)
    {
        NodeType const* nt = reg.nodes.find(type);
        if (nt == nullptr)
        {
            fail("unknown node type " + type);
        }
        return g.add_node(*nt, name, stage, Point{ 0.0f, 0.0f });
    }

    void set_value(Graph& g, NodeId id, std::string const& attr, std::string const& value)
    {
        if (not g.set_attr_value(id, attr, value))
        {
            fail("cannot set " + attr);
        }
    }

    void link(Graph& g, NodeId from, std::string const& out, NodeId to, std::string const& in)
    {
        if (g.add_link(PinRef{ from, out }, PinRef{ to, in }, "double") == piper::invalid_link_id)
        {
            fail("cannot link " + out + " -> " + in);
        }
    }

    void build(Engine& e, Graph const& g, StepRegistry const& steps)
    {
        auto const res = e.build(g, steps);
        if (not res.ok)
        {
            std::string message = "build failed";
            for (auto const& d : res.diagnostics)
            {
                message += "\n  " + d.message;
            }
            fail(message);
        }
    }

    double* external_input(Engine& e, char const* name)
    {
        double* p = e.input<double>(name);
        if (p == nullptr)
        {
            fail(std::string("missing external input ") + name);
        }
        return p;
    }

    double const* external_output(Engine& e, char const* name)
    {
        double const* p = e.output<double>(name);
        if (p == nullptr)
        {
            fail(std::string("missing external output ") + name);
        }
        return p;
    }

    void add_stage(Graph& g, char const* name)
    {
        g.add_stage(piper::Stage{ name, 0xFFFFFFFFu });
    }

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

    double mul(double a, double b)
    {
        return a * b;
    }

    double add(double a, double b)
    {
        return a + b;
    }

    PIPER_BENCH_NOINLINE double mul_call(double a, double b)
    {
        return a * b;
    }

    PIPER_BENCH_NOINLINE double add_call(double a, double b)
    {
        return a + b;
    }

    // Even steps multiply by kmul, odd steps add kadd.
    template<bool Inline, std::size_t I>
    double chain_op(double x, double kmul, double kadd)
    {
        if constexpr (Inline)
        {
            if constexpr (I % 2 == 0)
            {
                return mul(x, kmul);
            }
            else
            {
                return add(x, kadd);
            }
        }
        else
        {
            if constexpr (I % 2 == 0)
            {
                return mul_call(x, kmul);
            }
            else
            {
                return add_call(x, kadd);
            }
        }
    }

    template<bool Inline, std::size_t... I>
    double chain_calls(double x, double kmul, double kadd, std::index_sequence<I...>)
    {
        ((x = chain_op<Inline, I>(x, kmul, kadd)), ...);
        return x;
    }

    enum class OpKind
    {
        Mul,
        Add,
    };

    struct ChainOp
    {
        OpKind        kind{OpKind::Mul};
        double const* a{nullptr};
        double const* b{nullptr};
        double        out{0.0};
    };

    void run_switch_chain(std::vector<ChainOp>& ops)
    {
        for (auto& op : ops)
        {
            switch (op.kind)
            {
                case OpKind::Mul:
                {
                    op.out = mul_call(*op.a, *op.b);
                    break;
                }
                case OpKind::Add:
                {
                    op.out = add_call(*op.a, *op.b);
                    break;
                }
            }
        }
    }

    class VirtualStep
    {
    public:
        virtual ~VirtualStep() = default;
        virtual void compute() = 0;
    };

    class VirtualMul final : public VirtualStep
    {
    public:
        VirtualMul(double const& a, double const& b) : a_{&a}, b_{&b} {}
        void compute() override { out_ = *a_ * *b_; }
        double const& out() const { return out_; }

    private:
        double const* a_;
        double const* b_;
        double        out_{0.0};
    };

    class VirtualAdd final : public VirtualStep
    {
    public:
        VirtualAdd(double const& a, double const& b) : a_{&a}, b_{&b} {}
        void compute() override { out_ = *a_ + *b_; }
        double const& out() const { return out_; }

    private:
        double const* a_;
        double const* b_;
        double        out_{0.0};
    };

    struct ChainSeries
    {
        std::vector<double> n;
        std::array<std::vector<double>, LevelCount> median;
    };

    Graph make_chain_graph(Registries const& reg, std::size_t n,
                           std::string const& kmul, std::string const& kadd)
    {
        Graph g;
        add_stage(g, "s");
        NodeId const x = add_node(g, reg, "external_input<double>", "x", "s");
        set_value(g, x, "value", "x");
        NodeId const cmul = add_node(g, reg, "constant<double>", "kmul", "s");
        set_value(g, cmul, "value", kmul);
        NodeId const cadd = add_node(g, reg, "constant<double>", "kadd", "s");
        set_value(g, cadd, "value", kadd);

        NodeId prev = x;
        for (std::size_t i = 0; i < n; ++i)
        {
            std::string type = "add<double>";
            NodeId constant = cadd;
            if (i % 2 == 0)
            {
                type     = "multiply<double>";
                constant = cmul;
            }
            NodeId const op = add_node(g, reg, type, "op" + std::to_string(i), "s");
            link(g, prev,     "out", op, "a");
            link(g, constant, "out", op, "b");
            prev = op;
        }

        NodeId const y = add_node(g, reg, "external_output<double>", "y", "s");
        set_value(g, y, "value", "y");
        link(g, prev, "out", y, "in");
        return g;
    }

    template<std::size_t N>
    void run_chain(Registries const& reg, Options const& opt, std::vector<double> const& inputs,
                   ChainSeries& series)
    {
        std::string const kmul_text = "1.0001";
        std::string const kadd_text = "0.25";
        double const kmul = runtime(std::stod(kmul_text));
        double const kadd = runtime(std::stod(kadd_text));
        std::size_t const mask = inputs.size() - 1;
        using Seq = std::make_index_sequence<N>;

        // C
        double switch_in = 0.0;
        std::vector<ChainOp> ops(N);
        for (std::size_t i = 0; i < N; ++i)
        {
            ops[i].kind = OpKind::Add;
            ops[i].b    = &kadd;
            if (i % 2 == 0)
            {
                ops[i].kind = OpKind::Mul;
                ops[i].b    = &kmul;
            }
            ops[i].a = &switch_in;
            if (i > 0)
            {
                ops[i].a = &ops[i - 1].out;
            }
        }

        // D
        double virtual_in = 0.0;
        std::vector<std::unique_ptr<VirtualStep>> vsteps;
        double const* vprev = &virtual_in;
        for (std::size_t i = 0; i < N; ++i)
        {
            if (i % 2 == 0)
            {
                auto s = std::make_unique<VirtualMul>(*vprev, kmul);
                vprev = &s->out();
                vsteps.push_back(std::move(s));
            }
            else
            {
                auto s = std::make_unique<VirtualAdd>(*vprev, kadd);
                vprev = &s->out();
                vsteps.push_back(std::move(s));
            }
        }
        double const* virtual_out = vprev;

        // E
        Graph const g = make_chain_graph(reg, N, kmul_text, kadd_text);
        Engine engine;
        build(engine, g, reg.steps);
        double*       piper_in  = external_input(engine, "x");
        double const* piper_out = external_output(engine, "y");
        HashedString const stage{ "s" };

        auto tick_inlined = [&](std::size_t i)
        {
            double const y = chain_calls<true>(inputs[i & mask], kmul, kadd, Seq{});
            escape(y);
            return y;
        };
        auto tick_noinline = [&](std::size_t i)
        {
            double const y = chain_calls<false>(inputs[i & mask], kmul, kadd, Seq{});
            escape(y);
            return y;
        };
        auto tick_switch = [&](std::size_t i)
        {
            switch_in = inputs[i & mask];
            run_switch_chain(ops);
            escape(ops.back().out);
            return ops.back().out;
        };
        auto tick_virtual = [&](std::size_t i)
        {
            virtual_in = inputs[i & mask];
            for (auto& s : vsteps)
            {
                s->compute();
            }
            escape(*virtual_out);
            return *virtual_out;
        };
        auto tick_play = [&](std::size_t i)
        {
            *piper_in = inputs[i & mask];
            engine.play();
            escape(*piper_out);
            return *piper_out;
        };
        auto tick_stage = [&](std::size_t i)
        {
            *piper_in = inputs[i & mask];
            engine.tick(stage);
            escape(*piper_out);
            return *piper_out;
        };

        std::string const what = "chain N=" + std::to_string(N);
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            double const expected = tick_play(i);
            check_close(expected, tick_inlined(i),  what + " level A");
            check_close(expected, tick_noinline(i), what + " level B");
            check_close(expected, tick_switch(i),   what + " level C");
            check_close(expected, tick_virtual(i),  what + " level D");
            check_close(expected, tick_stage(i),    what + " tick()");
        }

        std::array<Result, LevelCount> r;
        r[Inlined]       = measure(tick_inlined,  opt);
        r[NoinlineCalls] = measure(tick_noinline, opt);
        r[RuntimeSwitch] = measure(tick_switch,   opt);
        r[Virtual]       = measure(tick_virtual,  opt);
        r[PiperPlay]     = measure(tick_play,     opt);
        r[PiperTick]     = measure(tick_stage,    opt);

        std::printf("  N = %zu\n", N);
        for (std::size_t l = 0; l < LevelCount; ++l)
        {
            std::size_t steps = N;
            if (l == PiperPlay or l == PiperTick)
            {
                steps = N + 4;
            }
            print_row(level_labels[l], steps, r[l]);
            series.median[l].push_back(r[l].median);
        }
        series.n.push_back(static_cast<double>(N));
    }

    void bench_chain(Registries const& reg, Options const& opt)
    {
        std::printf("\n[1] Chain of N multiply/add steps, one stage\n");
        std::printf("  Piper also runs 4 fixed steps: external input, 2 constants, external output.\n");
        print_columns();

        std::vector<double> inputs(1024);
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            inputs[i] = static_cast<double>(i) / 1024.0;
        }

        ChainSeries series;
        run_chain<1> (reg, opt, inputs, series);
        run_chain<4> (reg, opt, inputs, series);
        run_chain<16>(reg, opt, inputs, series);
        run_chain<64>(reg, opt, inputs, series);

        std::printf("  Linear fit of med ns/tick = fixed + per_step * N:\n");
        std::printf("  %-34s %10s %10s\n", "level", "fixed", "per step");
        std::array<Fit, LevelCount> fits;
        for (std::size_t l = 0; l < LevelCount; ++l)
        {
            fits[l] = fit_line(series.n, series.median[l]);
            std::printf("  %-34s %10.2f %10.2f\n", level_labels[l], fits[l].intercept, fits[l].slope);
        }
        std::printf("  per step: runtime configuration (D - B) %.2f ns, Piper over D (E play - D) %.2f ns\n",
                    fits[Virtual].slope - fits[NoinlineCalls].slope,
                    fits[PiperPlay].slope - fits[Virtual].slope);
    }

    struct PidConfig
    {
        std::string kp{"5.0"};
        std::string ki{"2.0"};
        std::string kd{"0.1"};
        std::string dt{"0.001"};
        std::string out_min{"-2.0"};
        std::string out_max{"2.0"};
        std::string cutoff{"2.0"};
    };

    struct PidState
    {
        double out{0.0};
        double integral{0.0};
        double prev_measured{0.0};
        double d_filtered{0.0};
        double dt{0.001};
        double out_min{-1e30};
        double out_max{1e30};
        bool   first_tick{true};
    };

    struct LowPassState
    {
        double out{0.0};
        double cutoff{10.0};
        double dt{0.001};
    };

    // Same operations, in the same order, as the pid<double> step.
    void pid_update(PidState& s, double sp, double m, double kp, double ki, double kd)
    {
        double const e = sp - m;
        if (s.first_tick)
        {
            s.prev_measured = m;
            s.d_filtered    = 0.0;
            s.first_tick    = false;
        }
        double const d_raw = (m - s.prev_measured) / s.dt;
        s.prev_measured = m;

        double const derivative_tau = 10.0 * s.dt;
        double const alpha = s.dt / (derivative_tau + s.dt);
        s.d_filtered = s.d_filtered + alpha * (d_raw - s.d_filtered);

        double const next_integral = s.integral + e * s.dt;
        double const u_unsat = kp * e + ki * next_integral - kd * s.d_filtered;

        double u = u_unsat;
        bool saturated = false;
        if (u_unsat > s.out_max)
        {
            u         = s.out_max;
            saturated = true;
        }
        else if (u_unsat < s.out_min)
        {
            u         = s.out_min;
            saturated = true;
        }
        if (not saturated)
        {
            s.integral = next_integral;
        }
        s.out = u;
    }

    // Same operations, in the same order, as the low_pass<double> step.
    void low_pass_update(LowPassState& s, double in)
    {
        double const tau   = 1.0 / (2.0 * std::numbers::pi_v<double> * s.cutoff);
        double const alpha = s.dt / (tau + s.dt);
        s.out = s.out + alpha * (in - s.out);
    }

    PIPER_BENCH_NOINLINE void pid_update_call(PidState& s, double sp, double m,
                                              double kp, double ki, double kd)
    {
        pid_update(s, sp, m, kp, ki, kd);
    }

    PIPER_BENCH_NOINLINE void low_pass_update_call(LowPassState& s, double in)
    {
        low_pass_update(s, in);
    }

    PidState make_pid_state(PidConfig const& c)
    {
        PidState s;
        s.dt      = runtime(std::stod(c.dt));
        s.out_min = runtime(std::stod(c.out_min));
        s.out_max = runtime(std::stod(c.out_max));
        return s;
    }

    LowPassState make_low_pass_state(PidConfig const& c)
    {
        LowPassState s;
        s.cutoff = runtime(std::stod(c.cutoff));
        s.dt     = runtime(std::stod(c.dt));
        return s;
    }

    enum class LoopKind
    {
        Pid,
        LowPass,
        Copy,
    };

    struct LoopOp
    {
        LoopKind                      kind{LoopKind::Copy};
        std::array<double const*, 5>  in{};
        double*                       copy_to{nullptr};
        PidState                      pid{};
        LowPassState                  low_pass{};
    };

    void run_switch_loop(std::vector<LoopOp>& ops)
    {
        for (auto& op : ops)
        {
            switch (op.kind)
            {
                case LoopKind::Pid:
                {
                    pid_update_call(op.pid, *op.in[0], *op.in[1], *op.in[2], *op.in[3], *op.in[4]);
                    break;
                }
                case LoopKind::LowPass:
                {
                    low_pass_update_call(op.low_pass, *op.in[0]);
                    break;
                }
                case LoopKind::Copy:
                {
                    *op.copy_to = *op.in[0];
                    break;
                }
            }
        }
    }

    class VirtualPid final : public VirtualStep
    {
    public:
        VirtualPid(PidState state, double const& sp, double const& m,
                   double const& kp, double const& ki, double const& kd)
            : state_{state}, sp_{&sp}, m_{&m}, kp_{&kp}, ki_{&ki}, kd_{&kd} {}
        void compute() override { pid_update(state_, *sp_, *m_, *kp_, *ki_, *kd_); }
        double const& out() const { return state_.out; }
        void wire_measured(double const& m) { m_ = &m; }

    private:
        PidState      state_;
        double const* sp_;
        double const* m_;
        double const* kp_;
        double const* ki_;
        double const* kd_;
    };

    class VirtualLowPass final : public VirtualStep
    {
    public:
        VirtualLowPass(LowPassState state, double const& in) : state_{state}, in_{&in} {}
        void compute() override { low_pass_update(state_, *in_); }
        double const& out() const { return state_.out; }

    private:
        LowPassState  state_;
        double const* in_;
    };

    class VirtualCopy final : public VirtualStep
    {
    public:
        explicit VirtualCopy(double const& in) : in_{&in} {}
        void compute() override { out_ = *in_; }
        double const& out() const { return out_; }

    private:
        double const* in_;
        double        out_{0.0};
    };

    Graph make_pid_graph(Registries const& reg, PidConfig const& c)
    {
        Graph g;
        add_stage(g, "control");
        add_stage(g, "plant");
        add_stage(g, "probe");

        NodeId const sp = add_node(g, reg, "external_input<double>", "setpoint", "control");
        set_value(g, sp, "value", "setpoint");
        NodeId const kp = add_node(g, reg, "constant<double>", "kp", "control");
        set_value(g, kp, "value", c.kp);
        NodeId const ki = add_node(g, reg, "constant<double>", "ki", "control");
        set_value(g, ki, "value", c.ki);
        NodeId const kd = add_node(g, reg, "constant<double>", "kd", "control");
        set_value(g, kd, "value", c.kd);

        NodeId const pid = add_node(g, reg, "pid<double>", "pid", "control");
        set_value(g, pid, "dt",      c.dt);
        set_value(g, pid, "out_min", c.out_min);
        set_value(g, pid, "out_max", c.out_max);

        NodeId const plant = add_node(g, reg, "low_pass<double>", "plant", "plant");
        set_value(g, plant, "cutoff", c.cutoff);
        set_value(g, plant, "dt",     c.dt);

        NodeId const probe_m = add_node(g, reg, "external_output<double>", "probe_m", "probe");
        set_value(g, probe_m, "value", "measured");
        NodeId const probe_u = add_node(g, reg, "external_output<double>", "probe_u", "probe");
        set_value(g, probe_u, "value", "command");

        link(g, sp,    "out", pid,     "setpoint");
        link(g, kp,    "out", pid,     "kp");
        link(g, ki,    "out", pid,     "ki");
        link(g, kd,    "out", pid,     "kd");
        link(g, plant, "out", pid,     "measured");
        link(g, pid,   "out", plant,   "in");
        link(g, plant, "out", probe_m, "in");
        link(g, pid,   "out", probe_u, "in");
        return g;
    }

    struct LoopOutputs
    {
        double measured{0.0};
        double command{0.0};
    };

    void bench_pid(Registries const& reg, Options const& opt)
    {
        std::printf("\n[2] PID loop: setpoint -> pid -> low_pass plant, fed back across stages\n");
        std::printf("  Stages control, plant, probe; Piper runs 8 steps (input, 3 constants, pid,\n");
        std::printf("  plant, 2 probes), C and D run 4 (pid, plant, 2 copies), A and B 2.\n");
        print_columns();

        PidConfig const c;
        double const kp = runtime(std::stod(c.kp));
        double const ki = runtime(std::stod(c.ki));
        double const kd = runtime(std::stod(c.kd));

        std::vector<double> setpoints(4096);
        for (std::size_t i = 0; i < setpoints.size(); ++i)
        {
            setpoints[i] = 1.0;
            if (i >= setpoints.size() / 2)
            {
                setpoints[i] = -1.0;
            }
        }
        std::size_t const mask = setpoints.size() - 1;

        // A and B
        PidState     inl_pid     = make_pid_state(c);
        LowPassState inl_plant   = make_low_pass_state(c);
        PidState     call_pid    = make_pid_state(c);
        LowPassState call_plant  = make_low_pass_state(c);

        // C
        double switch_sp = 0.0;
        double switch_measured = 0.0;
        double switch_command  = 0.0;
        std::vector<LoopOp> ops(4);
        ops[0].kind     = LoopKind::Pid;
        ops[0].pid      = make_pid_state(c);
        ops[0].in       = { &switch_sp, &ops[1].low_pass.out, &kp, &ki, &kd };
        ops[1].kind     = LoopKind::LowPass;
        ops[1].low_pass = make_low_pass_state(c);
        ops[1].in[0]    = &ops[0].pid.out;
        ops[2].in[0]    = &ops[1].low_pass.out;
        ops[2].copy_to  = &switch_measured;
        ops[3].in[0]    = &ops[0].pid.out;
        ops[3].copy_to  = &switch_command;

        // D
        double virtual_sp = 0.0;
        double const unwired = 0.0;
        auto vpid     = std::make_unique<VirtualPid>(make_pid_state(c), virtual_sp, unwired, kp, ki, kd);
        auto vplant   = std::make_unique<VirtualLowPass>(make_low_pass_state(c), vpid->out());
        vpid->wire_measured(vplant->out());
        auto vprobe_m = std::make_unique<VirtualCopy>(vplant->out());
        auto vprobe_u = std::make_unique<VirtualCopy>(vpid->out());
        double const& virtual_measured = vprobe_m->out();
        double const& virtual_command  = vprobe_u->out();
        std::vector<std::unique_ptr<VirtualStep>> vsteps;
        vsteps.push_back(std::move(vpid));
        vsteps.push_back(std::move(vplant));
        vsteps.push_back(std::move(vprobe_m));
        vsteps.push_back(std::move(vprobe_u));

        // E: separate engines so play() and tick() start from the same state.
        Graph const g = make_pid_graph(reg, c);
        Engine play_engine;
        build(play_engine, g, reg.steps);
        Engine tick_engine;
        build(tick_engine, g, reg.steps);
        double*       play_sp       = external_input(play_engine, "setpoint");
        double const* play_measured = external_output(play_engine, "measured");
        double const* play_command  = external_output(play_engine, "command");
        double*       tick_sp       = external_input(tick_engine, "setpoint");
        double const* tick_measured = external_output(tick_engine, "measured");
        double const* tick_command  = external_output(tick_engine, "command");
        HashedString const control{ "control" };
        HashedString const plant{ "plant" };
        HashedString const probe{ "probe" };

        auto tick_inlined = [&](std::size_t i)
        {
            pid_update(inl_pid, setpoints[i & mask], inl_plant.out, kp, ki, kd);
            low_pass_update(inl_plant, inl_pid.out);
            escape(inl_plant.out);
            escape(inl_pid.out);
            return LoopOutputs{ inl_plant.out, inl_pid.out };
        };
        auto tick_noinline = [&](std::size_t i)
        {
            pid_update_call(call_pid, setpoints[i & mask], call_plant.out, kp, ki, kd);
            low_pass_update_call(call_plant, call_pid.out);
            escape(call_plant.out);
            escape(call_pid.out);
            return LoopOutputs{ call_plant.out, call_pid.out };
        };
        auto tick_switch = [&](std::size_t i)
        {
            switch_sp = setpoints[i & mask];
            run_switch_loop(ops);
            escape(switch_measured);
            escape(switch_command);
            return LoopOutputs{ switch_measured, switch_command };
        };
        auto tick_virtual = [&](std::size_t i)
        {
            virtual_sp = setpoints[i & mask];
            for (auto& s : vsteps)
            {
                s->compute();
            }
            escape(virtual_measured);
            escape(virtual_command);
            return LoopOutputs{ virtual_measured, virtual_command };
        };
        auto tick_play = [&](std::size_t i)
        {
            *play_sp = setpoints[i & mask];
            play_engine.play();
            escape(*play_measured);
            escape(*play_command);
            return LoopOutputs{ *play_measured, *play_command };
        };
        auto tick_stage = [&](std::size_t i)
        {
            *tick_sp = setpoints[i & mask];
            tick_engine.tick(control);
            tick_engine.tick(plant);
            tick_engine.tick(probe);
            escape(*tick_measured);
            escape(*tick_command);
            return LoopOutputs{ *tick_measured, *tick_command };
        };

        for (std::size_t i = 0; i < 20000; ++i)
        {
            LoopOutputs const expected = tick_play(i);
            std::array<LoopOutputs, 5> const got = {
                tick_inlined(i), tick_noinline(i), tick_switch(i), tick_virtual(i), tick_stage(i),
            };
            std::array<std::size_t, 5> const got_level = {
                Inlined, NoinlineCalls, RuntimeSwitch, Virtual, PiperTick,
            };
            for (std::size_t l = 0; l < got.size(); ++l)
            {
                std::string const what = std::string("pid loop, ") + level_labels[got_level[l]]
                                       + ", tick " + std::to_string(i);
                check_close(expected.measured, got[l].measured, what);
                check_close(expected.command,  got[l].command,  what);
            }
        }

        std::array<Result, LevelCount> r;
        r[Inlined]       = measure(tick_inlined,  opt);
        r[NoinlineCalls] = measure(tick_noinline, opt);
        r[RuntimeSwitch] = measure(tick_switch,   opt);
        r[Virtual]       = measure(tick_virtual,  opt);
        r[PiperPlay]     = measure(tick_play,     opt);
        r[PiperTick]     = measure(tick_stage,    opt);

        std::array<std::size_t, LevelCount> const steps = { 2, 2, 4, 4, 8, 8 };
        for (std::size_t l = 0; l < LevelCount; ++l)
        {
            print_row(level_labels[l], steps[l], r[l]);
        }
        std::printf("  per tick: runtime configuration (D - B) %.2f ns, Piper over D (E play - D) %.2f ns\n",
                    r[Virtual].median - r[NoinlineCalls].median,
                    r[PiperPlay].median - r[Virtual].median);
    }

    class NoopStep final : public Step
    {
    public:
        void compute(HashedString) override {}
    };

    class NamedSumStep final : public Step
    {
    public:
        NamedSumStep(std::vector<std::string> names) : names_{std::move(names)} {}

        void declare_io() override
        {
            for (auto const& n : names_)
            {
                declare_input<double>(n);
            }
            declare_output<double>("out", out_);
        }

        void compute(HashedString) override
        {
            double acc = 0.0;
            for (auto const& n : names_)
            {
                acc += input<double>(n);
            }
            out_ = acc;
        }

    private:
        std::vector<std::string> names_;
        double                   out_{0.0};
    };

    class HandleSumStep final : public Step
    {
    public:
        HandleSumStep(std::vector<std::string> names) : names_{std::move(names)} {}

        void declare_io() override
        {
            handles_.clear();
            for (auto const& n : names_)
            {
                handles_.push_back(declare_input<double>(n));
            }
            declare_output<double>("out", out_);
        }

        void compute(HashedString) override
        {
            double acc = 0.0;
            for (auto h : handles_)
            {
                acc += input(h);
            }
            out_ = acc;
        }

    private:
        std::vector<std::string>      names_;
        std::vector<InputRef<double>> handles_;
        double                        out_{0.0};
    };

    // Resolves its inputs on the first compute(), then reads through pointers.
    class CachedSumStep final : public Step
    {
    public:
        CachedSumStep(std::vector<std::string> names) : names_{std::move(names)} {}

        void declare_io() override
        {
            for (auto const& n : names_)
            {
                declare_input<double>(n);
            }
            declare_output<double>("out", out_);
            refs_.clear();
        }

        void compute(HashedString) override
        {
            if (refs_.empty())
            {
                for (auto const& n : names_)
                {
                    refs_.push_back(&input<double>(n));
                }
            }
            double acc = 0.0;
            for (double const* r : refs_)
            {
                acc += *r;
            }
            out_ = acc;
        }

    private:
        std::vector<std::string>   names_;
        std::vector<double const*> refs_;
        double                     out_{0.0};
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
    template<typename SumT>
    struct SumPipeline
    {
        Engine       engine;
        NodeId       sum{piper::invalid_node_id};

        SumPipeline(Registries const& reg, std::vector<std::string> const& names, std::string const& type)
        {
            NodeType nt;
            nt.type     = type;
            nt.category = "bench";
            for (auto const& n : names)
            {
                nt.attributes.push_back({ n, "double", AttributeSpec::Role::Input, "" });
            }
            nt.attributes.push_back({ "out", "double", AttributeSpec::Role::Output, "" });

            StepRegistry sr;
            piper::engine::register_builtin_steps(sr);
            sr.add(type, [names] { return std::make_shared<SumT>(names); });

            Graph g;
            add_stage(g, "s");
            NodeId const c = add_node(g, reg, "constant<double>", "c", "s");
            set_value(g, c, "value", "1.5");
            sum = g.add_node(nt, "sum", "s", Point{ 0.0f, 0.0f });
            for (auto const& n : names)
            {
                link(g, c, "out", sum, n);
            }
            build(engine, g, sr);

            engine.tick("s");
            check_close(1.5 * static_cast<double>(names.size()),
                        engine.step_for(sum)->output<double>("out"), type);
        }
    };

    void bench_breakdown(Registries const& reg, Options const& opt)
    {
        std::printf("\n[3] Overhead breakdown\n");
        HashedString const stage{ "s" };

        std::printf("  Per-step dispatch: N empty steps on one stage, tick(stage) vs virtual calls\n");
        std::printf("  on the same Step objects.\n");
        print_columns();
        std::vector<double> xs;
        std::vector<double> engine_med;
        std::vector<double> virtual_med;
        Result engine_one;
        Result engine_one_fixed_clock;
        for (std::size_t n : { std::size_t{1}, std::size_t{16}, std::size_t{64} })
        {
            NodeType nt;
            nt.type     = "bench_noop";
            nt.category = "bench";
            StepRegistry sr;
            sr.add("bench_noop", [] { return std::make_shared<NoopStep>(); });

            Graph g;
            add_stage(g, "s");
            std::vector<NodeId> ids;
            for (std::size_t i = 0; i < n; ++i)
            {
                ids.push_back(g.add_node(nt, "n" + std::to_string(i), "s", Point{ 0.0f, 0.0f }));
            }
            Engine e;
            build(e, g, sr);
            std::vector<Step*> steps;
            for (auto id : ids)
            {
                steps.push_back(e.step_for(id));
            }

            Result const r_engine = measure([&](std::size_t) { e.tick(stage); }, opt);
            Result const r_virtual = measure([&](std::size_t)
            {
                for (Step* s : steps)
                {
                    s->compute(stage);
                }
            }, opt);
            char const* plural = "steps";
            if (n == 1)
            {
                plural = "step";
            }
            std::string const label_engine  = "Piper tick(), " + std::to_string(n) + " " + plural;
            std::string const label_virtual = "virtual compute(), " + std::to_string(n) + " " + plural;
            print_row(label_engine.c_str(),  n, r_engine);
            print_row(label_virtual.c_str(), n, r_virtual);
            xs.push_back(static_cast<double>(n));
            engine_med.push_back(r_engine.median);
            virtual_med.push_back(r_virtual.median);

            if (n == 1)
            {
                engine_one = r_engine;
                e.set_clock([] { return std::chrono::nanoseconds{ 0 }; });
                engine_one_fixed_clock = measure([&](std::size_t) { e.tick(stage); }, opt);
                print_row("Piper tick(), 1 step, const clock", 1, engine_one_fixed_clock);
            }
        }
        Fit const f_engine  = fit_line(xs, engine_med);
        Fit const f_virtual = fit_line(xs, virtual_med);
        std::printf("  per step: Piper %.2f ns, virtual call %.2f ns -> engine bookkeeping %.2f ns\n",
                    f_engine.slope, f_virtual.slope, f_engine.slope - f_virtual.slope);
        std::printf("  per tick: 1-step tick() %.2f ns, %.2f ns with a constant clock -> clock read %.2f ns\n",
                    engine_one.median, engine_one_fixed_clock.median,
                    engine_one.median - engine_one_fixed_clock.median);

        std::printf("\n  Input reads: a step summing K inputs, all fed by one constant, tick(stage).\n");
        print_columns();
        struct Variant
        {
            char const* label;
            int         kind;
        };
        std::array<Variant, 4> const variants = {{
            { "input(name), short names", 0 },
            { "input(name), 40-char names", 1 },
            { "input(handle)", 3 },
            { "pointers resolved once", 2 },
        }};
        for (auto const& v : variants)
        {
            std::vector<double> ks;
            std::vector<double> meds;
            for (std::size_t k : { std::size_t{1}, std::size_t{4}, std::size_t{16} })
            {
                std::string const type = "bench_sum_" + std::to_string(v.kind) + "_" + std::to_string(k);
                Result r;
                if (v.kind == 2)
                {
                    SumPipeline<CachedSumStep> p{ reg, pin_names(k, false), type };
                    r = measure([&](std::size_t) { p.engine.tick(stage); }, opt);
                }
                else if (v.kind == 3)
                {
                    SumPipeline<HandleSumStep> p{ reg, pin_names(k, false), type };
                    r = measure([&](std::size_t) { p.engine.tick(stage); }, opt);
                }
                else
                {
                    SumPipeline<NamedSumStep> p{ reg, pin_names(k, v.kind == 1), type };
                    r = measure([&](std::size_t) { p.engine.tick(stage); }, opt);
                }
                std::string const label = std::string(v.label) + ", K=" + std::to_string(k);
                print_row(label.c_str(), 2, r);
                ks.push_back(static_cast<double>(k));
                meds.push_back(r.median);
            }
            Fit const f = fit_line(ks, meds);
            std::printf("  -> %.2f ns per input read\n", f.slope);
        }

        std::printf("\n  Direct calls on a built step, outside tick() (one call per 'tick').\n");
        print_columns();
        std::vector<std::string> names = { "in0", long_pin_name(0) };
        SumPipeline<NamedSumStep> p{ reg, names, "bench_sum_direct" };
        Step* s = p.engine.step_for(p.sum);
        std::string const& long_name = names[1];
        double const& direct = s->input<double>("in0");

        Result const r_short = measure([&](std::size_t)
        {
            double const& v = s->input<double>("in0");
            escape(v);
        }, opt);
        Result const r_long = measure([&](std::size_t)
        {
            double const& v = s->input<double>(long_name);
            escape(v);
        }, opt);
        Result const r_has = measure([&](std::size_t)
        {
            bool const b = s->has_input("dt_in");
            escape(b);
        }, opt);
        Result const r_direct = measure([&](std::size_t)
        {
            double const v = direct;
            escape(v);
        }, opt);
        print_row("input<double>(\"in0\")", 1, r_short);
        print_row("input<double>(40-char name)", 1, r_long);
        print_row("has_input(\"dt_in\"), not wired", 1, r_has);
        print_row("read through a reference", 1, r_direct);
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
        std::sort(samples.begin(), samples.end());
        return samples[samples.size() / 2];
    }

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
