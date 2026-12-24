#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>

#include "engine_rig.h"

using piper::AttributeSpec;
using piper::engine::BuildDiagnostic;
using piper::engine::Engine;
using piper::engine::EngineError;
using piper::engine::HashedString;
using piper::engine::InputRef;
using piper::engine::Step;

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

    // external_input "cmd" -> motor.command, all on `stage`.
    struct MotorRig : EngineRig
    {
        MotorRig(std::string const& stage) : EngineRig({ stage })
        {
            auto const in    = add("external_input<double>", "cmd", { { "value", "cmd" } });
            auto const motor = add(make_type("handle_motor", { { "command", "double", AttributeSpec::Role::Input, "" } }), "motor");
            link({ in, "out" }, { motor, "command" });
        }
    };
}

TEST(InputHandle, MatchesNameLookup)
{
    using namespace piper_engine_test;

    EngineRig rig;
    rig.add_step<HandleProbeStep>("handle_probe");
    auto const ca    = rig.add("constant<double>",  "ca", { { "value", "2.75" } });
    auto const cb    = rig.add("constant<int32_t>", "cb", { { "value", "-9" } });
    auto const probe = rig.add(make_type("handle_probe", {
        { "a",   "double",  AttributeSpec::Role::Input, "" },
        { "b",   "int32_t", AttributeSpec::Role::Input, "" },
        { "opt", "double",  AttributeSpec::Role::Input, "", true },
    }), "probe");
    rig.link({ ca, "out" }, { probe, "a" });
    rig.link({ cb, "out" }, { probe, "b" });
    ASSERT_TRUE(rig.build());
    rig.engine.tick("control");

    auto const& step = dynamic_cast<HandleProbeStep const&>(*rig.engine.step_for(probe));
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

    auto motor = std::make_shared<HandleMotorStep>();
    MotorRig a("X");
    MotorRig b("Y");
    a.steps.add("handle_motor", [motor] { return motor; });
    b.steps.add("handle_motor", [motor] { return motor; });
    ASSERT_TRUE(a.build());
    ASSERT_TRUE(b.build());

    double* cmd_a = a.engine.input<double>("cmd").value_or(nullptr);
    double* cmd_b = b.engine.input<double>("cmd").value_or(nullptr);
    ASSERT_NE(cmd_a, nullptr);
    ASSERT_NE(cmd_b, nullptr);

    for (int i = 0; i < 3; ++i)
    {
        *cmd_a = 1.0 + i;
        *cmd_b = -10.0 - i;
        a.engine.tick("X");
        EXPECT_DOUBLE_EQ(motor->last_command, 1.0 + i);
        b.engine.tick("Y");
        EXPECT_DOUBLE_EQ(motor->last_command, -10.0 - i);
    }
}

TEST(InputHandle, DeclaringAnInputTwiceFailsTheBuild)
{
    piper_engine_test::MotorRig rig("X");
    rig.add_step<piper_engine_test::TwiceDeclaredStep>("handle_motor");

    EXPECT_FALSE(rig.build());
    ASSERT_FALSE(rig.diagnostics.empty());
    EXPECT_EQ(rig.diagnostics.front().kind, BuildDiagnostic::Kind::StepDeclareIoFailed);
    EXPECT_EQ(rig.diagnostics.front().message, "declare_io failed: the input is already declared");
}

TEST(InputHandle, MovedEngineReadsItsInputs)
{
    // y = (x + 0.5) * x
    piper_engine_test::EngineRig rig;
    auto const x   = rig.add("external_input<double>", "x", { { "value", "x" } });
    auto const c   = rig.add("constant<double>", "c", { { "value", "0.5" } });
    auto const add = rig.add("add<double>", "add");
    auto const mul = rig.add("multiply<double>", "mul");
    auto const y   = rig.add("external_output<double>", "y", { { "value", "y" } });
    rig.link({ x,   "out" }, { add, "a" });
    rig.link({ c,   "out" }, { add, "b" });
    rig.link({ add, "out" }, { mul, "a" });
    rig.link({ x,   "out" }, { mul, "b" });
    rig.link({ mul, "out" }, { y,   "in" });

    std::optional<Engine> source{ std::in_place };
    ASSERT_TRUE(source->build(rig.graph, rig.steps).ok);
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
