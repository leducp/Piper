#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "piper/engine/hashed_string.h"

#include "cases.h"

namespace piper_bench
{
    using piper::engine::HashedString;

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

    template<double (*Op)(double, double)>
    class VirtualBinary final : public VirtualStep
    {
    public:
        VirtualBinary(double const& a, double const& b) : a_{&a}, b_{&b} {}
        void compute() override { out_ = Op(*a_, *b_); }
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
        NodeId const x    = add_valued_node(g, reg, "external_input<double>", "x", "s", "x");
        NodeId const cmul = add_valued_node(g, reg, "constant<double>", "kmul", "s", kmul);
        NodeId const cadd = add_valued_node(g, reg, "constant<double>", "kadd", "s", kadd);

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

        NodeId const y = add_valued_node(g, reg, "external_output<double>", "y", "s", "y");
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
                auto s = std::make_unique<VirtualBinary<mul>>(*vprev, kmul);
                vprev = &s->out();
                vsteps.push_back(std::move(s));
            }
            else
            {
                auto s = std::make_unique<VirtualBinary<add>>(*vprev, kadd);
                vprev = &s->out();
                vsteps.push_back(std::move(s));
            }
        }
        double const* virtual_out = vprev;

        // E
        Graph const g = make_chain_graph(reg, N, kmul_text, kadd_text);
        Engine engine;
        build(engine, g, reg.steps);
        double*       piper_in  = require(engine.input<double>("x"), "x");
        double const* piper_out = require(engine.output<double>("y"), "y");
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

        std::printf("  N = %zu\n", N);
        auto const r = run_levels("chain N=" + std::to_string(N), inputs.size(),
                                  { N, N, N, N, N + 4, N + 4 }, opt,
                                  tick_inlined, tick_noinline, tick_switch,
                                  tick_virtual, tick_play, tick_stage);
        for (std::size_t l = 0; l < LevelCount; ++l)
        {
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
}
