#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>

#include "piper/attribute.h"
#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/registry.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::AttributeSpec;
using piper::Graph;
using piper::NodeId;
using piper::NodeRegistry;
using piper::NodeType;
using piper::PinRef;
using piper::Point;
using piper::engine::Engine;
using piper::engine::EngineError;
using piper::engine::HashedString;
using piper::engine::InputRef;
using piper::engine::Step;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    class HandleProbeStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            return piper::first_error({ declare_input("a", a_),
                                        declare_input("b", b_),
                                        declare_input("opt", opt_, /*optional=*/true) });
        }

        std::error_code compute(HashedString) override
        {
            a_by_handle   = *input(a_);
            a_by_name     = *input<double>("a");
            b_by_handle   = *input(b_);
            b_by_name     = *input<int32_t>("b");
            same_address  = &input(a_)->get() == &input<double>("a")->get();
            opt_by_handle = input(opt_).error_or(std::error_code{});
            opt_by_name   = input<double>("opt").error_or(std::error_code{});
            wrong_type    = input<float>("a").error_or(std::error_code{});
            return {};
        }

        InputRef<double>  a_;
        InputRef<int32_t> b_;
        InputRef<double>  opt_;

        double  a_by_handle{0.0};
        double  a_by_name{0.0};
        int32_t b_by_handle{0};
        int32_t b_by_name{0};
        bool    same_address{false};
        std::error_code opt_by_handle;
        std::error_code opt_by_name;
        std::error_code wrong_type;
    };

    // A hardware step handed by the factory to two engines, each wiring its own producer.
    class HandleMotorStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            return declare_input("command", command_);
        }

        std::error_code compute(HashedString) override
        {
            last_command = *input(command_);
            return {};
        }

        double last_command{0.0};

    private:
        InputRef<double> command_;
    };

    class TwiceDeclaredStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            return piper::first_error({ declare_input("command", as_float_),
                                        declare_input("command", as_double_) });
        }

        std::error_code compute(HashedString) override { return {}; }

    private:
        InputRef<float>  as_float_;
        InputRef<double> as_double_;
    };

    NodeType handle_probe_meta()
    {
        NodeType nt;
        nt.type       = "handle_probe";
        nt.category   = "test";
        nt.attributes = {
            { "a",   "double",  AttributeSpec::Role::Input, "" },
            { "b",   "int32_t", AttributeSpec::Role::Input, "" },
            { "opt", "double",  AttributeSpec::Role::Input, "", true },
        };
        return nt;
    }

    NodeType handle_motor_meta()
    {
        NodeType nt;
        nt.type       = "handle_motor";
        nt.category   = "test";
        nt.attributes = { { "command", "double", AttributeSpec::Role::Input, "" } };
        return nt;
    }

    // external_input "cmd" -> motor.command, all on `stage`.
    Graph motor_graph(NodeRegistry const& nodes, std::string const& stage, std::string const& cmd)
    {
        Graph g;
        g.add_stage(piper::Stage{ stage, 0xFFFFFFFFu });
        auto const in    = g.add_node(*nodes.find("external_input<double>"), "cmd", stage, Point{ 0.0f, 0.0f });
        auto const motor = g.add_node(handle_motor_meta(), "motor", stage, Point{ 1.0f, 0.0f });
        g.set_attr_value(in, "value", cmd);
        EXPECT_TRUE(g.add_link(PinRef{ in, "out" }, PinRef{ motor, "command" }, "double"));
        return g;
    }
}

TEST(InputHandle, MatchesNameLookup)
{
    using namespace piper_engine_test;

    NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    StepRegistry steps;
    piper::engine::register_builtin_steps(steps);
    steps.add("handle_probe", [] { return std::make_shared<HandleProbeStep>(); });

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const ca    = g.add_node(*nodes.find("constant<double>"),  "ca", "control", Point{ 0.0f, 0.0f });
    auto const cb    = g.add_node(*nodes.find("constant<int32_t>"), "cb", "control", Point{ 0.0f, 1.0f });
    auto const probe = g.add_node(handle_probe_meta(), "probe", "control", Point{ 1.0f, 0.0f });
    g.set_attr_value(ca, "value", "2.75");
    g.set_attr_value(cb, "value", "-9");
    EXPECT_TRUE(g.add_link(PinRef{ ca, "out" }, PinRef{ probe, "a" }, "double"));
    EXPECT_TRUE(g.add_link(PinRef{ cb, "out" }, PinRef{ probe, "b" }, "int32_t"));

    Engine e;
    auto const res = e.build(g, steps);
    ASSERT_TRUE(res.ok);
    e.tick("control");

    auto const& step = dynamic_cast<HandleProbeStep const&>(*e.step_for(probe));
    EXPECT_DOUBLE_EQ(step.a_by_handle, 2.75);
    EXPECT_DOUBLE_EQ(step.a_by_name,   2.75);
    EXPECT_EQ(step.b_by_handle, -9);
    EXPECT_EQ(step.b_by_name,   -9);
    EXPECT_TRUE(step.same_address);
    EXPECT_EQ(step.opt_by_handle, EngineError::UnwiredInput);
    EXPECT_EQ(step.opt_by_name,   std::errc::no_such_file_or_directory);
    EXPECT_EQ(step.wrong_type,    EngineError::WrongType);

    static_assert(not std::is_constructible_v<InputRef<double>, uint32_t>);
    InputRef<double> const never_declared{};
    EXPECT_EQ(step.input(never_declared).error(), EngineError::UnwiredInput);
}

TEST(InputHandle, HardwareStepReadsTheTickingEnginesProducer)
{
    using namespace piper_engine_test;

    NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    auto motor = std::make_shared<HandleMotorStep>();
    StepRegistry steps;
    piper::engine::register_builtin_steps(steps);
    steps.add("handle_motor", [motor] { return motor; });

    Engine engine_a;
    Engine engine_b;
    ASSERT_TRUE(engine_a.build(motor_graph(nodes, "X", "cmd_a"), steps).ok);
    ASSERT_TRUE(engine_b.build(motor_graph(nodes, "Y", "cmd_b"), steps).ok);

    double* cmd_a = engine_a.input<double>("cmd_a").value_or(nullptr);
    double* cmd_b = engine_b.input<double>("cmd_b").value_or(nullptr);
    ASSERT_NE(cmd_a, nullptr);
    ASSERT_NE(cmd_b, nullptr);

    for (int i = 0; i < 3; ++i)
    {
        *cmd_a = 1.0 + i;
        *cmd_b = -10.0 - i;
        engine_a.tick("X");
        EXPECT_DOUBLE_EQ(motor->last_command, 1.0 + i);
        engine_b.tick("Y");
        EXPECT_DOUBLE_EQ(motor->last_command, -10.0 - i);
    }
}

TEST(InputHandle, DeclaringAnInputTwiceFailsTheBuild)
{
    using namespace piper_engine_test;

    NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    StepRegistry steps;
    piper::engine::register_builtin_steps(steps);
    steps.add("handle_motor", [] { return std::make_shared<TwiceDeclaredStep>(); });

    Engine e;
    auto const res = e.build(motor_graph(nodes, "X", "cmd"), steps);
    EXPECT_FALSE(res.ok);
    ASSERT_FALSE(res.diagnostics.empty());
    EXPECT_EQ(res.diagnostics.front().kind, piper::engine::BuildDiagnostic::Kind::StepDeclareIoFailed);
    EXPECT_EQ(res.diagnostics.front().message, "declare_io failed: the input is already declared");
}

TEST(InputHandle, MovedEngineReadsItsInputs)
{
    NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    StepRegistry steps;
    piper::engine::register_builtin_steps(steps);

    // y = (x + 0.5) * x
    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto const x   = g.add_node(*nodes.find("external_input<double>"),  "x",   "control", Point{ 0.0f, 0.0f });
    auto const c   = g.add_node(*nodes.find("constant<double>"),        "c",   "control", Point{ 0.0f, 1.0f });
    auto const add = g.add_node(*nodes.find("add<double>"),             "add", "control", Point{ 1.0f, 0.0f });
    auto const mul = g.add_node(*nodes.find("multiply<double>"),        "mul", "control", Point{ 2.0f, 0.0f });
    auto const y   = g.add_node(*nodes.find("external_output<double>"), "y",   "control", Point{ 3.0f, 0.0f });
    g.set_attr_value(x, "value", "x");
    g.set_attr_value(c, "value", "0.5");
    g.set_attr_value(y, "value", "y");
    EXPECT_TRUE(g.add_link(PinRef{ x,   "out" }, PinRef{ add, "a" },  "double"));
    EXPECT_TRUE(g.add_link(PinRef{ c,   "out" }, PinRef{ add, "b" },  "double"));
    EXPECT_TRUE(g.add_link(PinRef{ add, "out" }, PinRef{ mul, "a" },  "double"));
    EXPECT_TRUE(g.add_link(PinRef{ x,   "out" }, PinRef{ mul, "b" },  "double"));
    EXPECT_TRUE(g.add_link(PinRef{ mul, "out" }, PinRef{ y,   "in" }, "double"));

    std::optional<Engine> source{ std::in_place };
    ASSERT_TRUE(source->build(g, steps).ok);
    **source->input<double>("x") = 1.0;
    source->tick("control");

    Engine moved{ std::move(*source) };
    source.reset();

    double*       in  = moved.input<double>("x").value_or(nullptr);
    double const* out = moved.output<double>("y").value_or(nullptr);
    ASSERT_NE(in,  nullptr);
    ASSERT_NE(out, nullptr);
    EXPECT_DOUBLE_EQ(*out, 1.5);

    *in = 3.0;
    moved.tick("control");
    EXPECT_DOUBLE_EQ(*out, 10.5);
}
