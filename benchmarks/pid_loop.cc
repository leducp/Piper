#include <array>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "piper/engine/hashed_string.h"

#include "cases.h"

namespace piper_bench
{
    using piper::engine::HashedString;

    struct LoopOutputs
    {
        double measured{0.0};
        double command{0.0};
    };

    void check_close(LoopOutputs const& expected, LoopOutputs const& actual, std::string const& what)
    {
        check_close(expected.measured, actual.measured, what);
        check_close(expected.command,  actual.command,  what);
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
        VirtualCopy(double const& in) : in_{&in} {}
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

        NodeId const sp = add_valued_node(g, reg, "external_input<double>", "setpoint", "control", "setpoint");
        NodeId const kp = add_valued_node(g, reg, "constant<double>", "kp", "control", c.kp);
        NodeId const ki = add_valued_node(g, reg, "constant<double>", "ki", "control", c.ki);
        NodeId const kd = add_valued_node(g, reg, "constant<double>", "kd", "control", c.kd);

        NodeId const pid = add_node(g, reg, "pid<double>", "pid", "control");
        set_value(g, pid, "dt",      c.dt);
        set_value(g, pid, "out_min", c.out_min);
        set_value(g, pid, "out_max", c.out_max);

        NodeId const plant = add_node(g, reg, "low_pass<double>", "plant", "plant");
        set_value(g, plant, "cutoff", c.cutoff);
        set_value(g, plant, "dt",     c.dt);

        NodeId const probe_m = add_valued_node(g, reg, "external_output<double>", "probe_m", "probe", "measured");
        NodeId const probe_u = add_valued_node(g, reg, "external_output<double>", "probe_u", "probe", "command");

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

    struct PidEngine
    {
        Engine        engine;
        double*       setpoint{nullptr};
        double const* measured{nullptr};
        double const* command{nullptr};

        PidEngine(Graph const& g, StepRegistry const& steps)
        {
            build(engine, g, steps);
            setpoint = require(engine.input<double>("setpoint"),  "setpoint");
            measured = require(engine.output<double>("measured"), "measured");
            command  = require(engine.output<double>("command"),  "command");
        }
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
        PidEngine play{ g, reg.steps };
        PidEngine staged{ g, reg.steps };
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
            *play.setpoint = setpoints[i & mask];
            play.engine.play();
            escape(*play.measured);
            escape(*play.command);
            return LoopOutputs{ *play.measured, *play.command };
        };
        auto tick_stage = [&](std::size_t i)
        {
            *staged.setpoint = setpoints[i & mask];
            staged.engine.tick(control);
            staged.engine.tick(plant);
            staged.engine.tick(probe);
            escape(*staged.measured);
            escape(*staged.command);
            return LoopOutputs{ *staged.measured, *staged.command };
        };

        auto const r = run_levels("pid loop", 20000, { 2, 2, 4, 4, 8, 8 }, opt,
                                  tick_inlined, tick_noinline, tick_switch,
                                  tick_virtual, tick_play, tick_stage);
        std::printf("  per tick: runtime configuration (D - B) %.2f ns, Piper over D (E play - D) %.2f ns\n",
                    r[Virtual].median - r[NoinlineCalls].median,
                    r[PiperPlay].median - r[Virtual].median);
    }
}
