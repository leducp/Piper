#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "engine_rig.h"
#include "test_helpers.h"

using piper::AttributeSpec;
using piper::NodeType;
using piper::engine::BuildDiagnostic;
using piper::engine::EngineError;

namespace piper_engine_test
{
    // external_input "target" -> low_pass -> external_output "measured"
    struct PassthroughRig : EngineRig
    {
        PassthroughRig(std::string const& type)
        {
            auto const in     = add("external_input<" + type + ">",  "ipc_in",  { { "value", "target" } });
            auto const filter = add("low_pass<" + type + ">",        "filter",  { { "cutoff", "100.0" } });
            auto const out    = add("external_output<" + type + ">", "ipc_out", { { "value", "measured" } });
            link({ in, "out" }, { filter, "in" });
            link({ filter, "out" }, { out, "in" });
        }
    };

    class Device final : public piper::engine::Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_external_input<float>("cmd", cmd_);
            declare_external_input<int32_t>("gain", gain_);
            declare_external_output<float>("scaled", scaled_);
            declare_external_output<int32_t>("ticks", ticks_);
            return {};
        }

        std::error_code compute(piper::engine::HashedString) override
        {
            scaled_ = cmd_ * static_cast<float>(gain_);
            ++ticks_;
            return {};
        }

        float const* cmd_addr() const { return &cmd_; }

    private:
        float   cmd_{0.0f};
        int32_t gain_{0};
        float   scaled_{0.0f};
        int32_t ticks_{0};
    };

    NodeType device_type()
    {
        return make_type("device", {
            { "cmd",    "float",   AttributeSpec::Role::ExternalInput,  "" },
            { "gain",   "int32_t", AttributeSpec::Role::ExternalInput,  "" },
            { "scaled", "float",   AttributeSpec::Role::ExternalOutput, "" },
            { "ticks",  "int32_t", AttributeSpec::Role::ExternalOutput, "" },
        });
    }

    // The graph expects an external attribute, but the step declares a pin.
    class WrongKindStep final : public piper::engine::Step
    {
    public:
        std::error_code declare_io() override { declare_output<float>("value", v_); return {}; }
        std::error_code compute(piper::engine::HashedString) override { return {}; }

    private:
        float v_{0.0f};
    };

    class WrongRoleStep final : public piper::engine::Step
    {
    public:
        std::error_code declare_io() override { declare_external_input<float>("value", v_); return {}; }
        std::error_code compute(piper::engine::HashedString) override { return {}; }

    private:
        float v_{0.0f};
    };

    class SilentStep final : public piper::engine::Step
    {
    public:
        std::error_code compute(piper::engine::HashedString) override { return {}; }
    };

    // A node with one attribute "value", run by the step S.
    template<typename S>
    struct SingleAttrRig : EngineRig
    {
        SingleAttrRig(std::string const& data_type, AttributeSpec::Role role)
        {
            add_step<S>("custom");
            add(make_type("custom", { { "value", data_type, role, "" } }), "node", { { "value", "v" } });
        }
    };

    bool has_conflict(EngineRig const& rig, std::string const& needle)
    {
        for (auto const& d : piper::fixtures::of_kind(rig.diagnostics, BuildDiagnostic::Kind::ExternalIoConflict))
        {
            if (d.message.find(needle) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }
}

using namespace piper_engine_test;

TEST(EngineExternalIO, SetInputFlowsThroughPipelineToOutput)
{
    PassthroughRig rig("float");
    ASSERT_TRUE(rig.build());

    float*       target   = rig.engine.input<float>("target").value_or(nullptr);
    float const* measured = rig.engine.output<float>("measured").value_or(nullptr);
    ASSERT_NE(target, nullptr);
    ASSERT_NE(measured, nullptr);

    *target = 1.0f;
    for (int i = 0; i < 1000; ++i)
    {
        rig.engine.play();
    }
    EXPECT_NEAR(*measured, 1.0f, 1e-3f);

    *target = -2.5f;
    for (int i = 0; i < 1000; ++i)
    {
        rig.engine.play();
    }
    EXPECT_NEAR(*measured, -2.5f, 1e-3f);
}

TEST(EngineExternalIO, DoubleSetInputFlowsThroughPipelineToOutput)
{
    PassthroughRig rig("double");
    ASSERT_TRUE(rig.build());

    double*       target   = rig.engine.input<double>("target").value_or(nullptr);
    double const* measured = rig.engine.output<double>("measured").value_or(nullptr);
    ASSERT_NE(target, nullptr);
    ASSERT_NE(measured, nullptr);

    *target = 1.0;
    for (int i = 0; i < 1000; ++i)
    {
        rig.engine.play();
    }
    EXPECT_NEAR(*measured, 1.0, 1e-3);
}

TEST(EngineExternalIO, UnknownNameOrWrongTypeReturnsNullptr)
{
    PassthroughRig rig("float");
    ASSERT_TRUE(rig.build());

    EXPECT_EQ(rig.engine.input<float>("does_not_exist").error(),  EngineError::UnknownExternal);
    EXPECT_EQ(rig.engine.output<float>("does_not_exist").error(), EngineError::UnknownExternal);
    EXPECT_EQ(rig.engine.input<int32_t>("target").error(),        EngineError::WrongType);
    EXPECT_EQ(rig.engine.input<double>("target").error(),         EngineError::WrongType);   // wrong width
    EXPECT_EQ(rig.engine.output<double>("measured").error(),      EngineError::WrongType);
    // Directions are separate namespaces.
    EXPECT_EQ(rig.engine.output<float>("target").error(),         EngineError::UnknownExternal);
    EXPECT_EQ(rig.engine.input<float>("measured").error(),        EngineError::UnknownExternal);
}

TEST(EngineExternalIO, StepWithSeveralExternalInputsAndOutputs)
{
    EngineRig rig;
    rig.add_step<Device>("device");
    auto const id = rig.add(device_type(), "dev", { { "cmd", "dev.cmd" }, { "gain", "dev.gain" },
                                                    { "scaled", "dev.scaled" }, { "ticks", "dev.ticks" } });
    ASSERT_TRUE(rig.build());

    float*         cmd    = rig.engine.input<float>("dev.cmd").value_or(nullptr);
    int32_t*       gain   = rig.engine.input<int32_t>("dev.gain").value_or(nullptr);
    float const*   scaled = rig.engine.output<float>("dev.scaled").value_or(nullptr);
    int32_t const* ticks  = rig.engine.output<int32_t>("dev.ticks").value_or(nullptr);
    ASSERT_NE(cmd, nullptr);
    ASSERT_NE(gain, nullptr);
    ASSERT_NE(scaled, nullptr);
    ASSERT_NE(ticks, nullptr);

    // The host writes directly to the step's field.
    auto const* dev = dynamic_cast<Device const*>(rig.engine.step_for(id));
    ASSERT_NE(dev, nullptr);
    EXPECT_EQ(cmd, dev->cmd_addr());

    *cmd  = 1.5f;
    *gain = 4;
    rig.engine.play();
    EXPECT_FLOAT_EQ(*scaled, 6.0f);
    EXPECT_EQ(*ticks, 1);

    *gain = -2;
    rig.engine.play();
    EXPECT_FLOAT_EQ(*scaled, -3.0f);
    EXPECT_EQ(*ticks, 2);
}

TEST(EngineExternalIO, InputAndOutputMayShareAName)
{
    EngineRig rig;
    rig.add_step<Device>("device");
    rig.add(device_type(), "dev", { { "cmd", "x" }, { "gain", "gain" }, { "scaled", "x" } });
    ASSERT_TRUE(rig.build());
    EXPECT_TRUE(rig.engine.input<float>("x"));
    EXPECT_TRUE(rig.engine.output<float>("x"));
}

TEST(EngineExternalIO, EmptyOutputNameIsNotExportedButStillTicks)
{
    EngineRig rig;
    auto const src  = rig.add("constant<float>", "src", { { "value", "2.0" } });
    auto const sink = rig.add("external_output<float>", "sink");
    rig.link({ src, "out" }, { sink, "in" });
    ASSERT_TRUE(rig.build());

    rig.engine.tick("control");

    EXPECT_FALSE(rig.engine.output<float>(""));
    EXPECT_FLOAT_EQ(*rig.engine.step_for(sink)->input<float>("in"), 2.0f);
}

TEST(EngineExternalIO, EmptyInputNameIsNotExportedButStillTicks)
{
    EngineRig rig;
    auto const in   = rig.add("external_input<float>", "in");
    auto const sink = rig.add("external_output<float>", "sink", { { "value", "measured" } });
    rig.link({ in, "out" }, { sink, "in" });
    ASSERT_TRUE(rig.build());
    EXPECT_FALSE(rig.engine.input<float>(""));

    // The unnamed input keeps its default value, like an unwired pin.
    rig.engine.tick("control");
    auto const* measured = rig.engine.output<float>("measured").value_or(nullptr);
    ASSERT_NE(measured, nullptr);
    EXPECT_FLOAT_EQ(*measured, 0.0f);
}

TEST(EngineExternalIO, DuplicateInputNameFailsBuild)
{
    using Types = std::pair<char const*, char const*>;
    for (auto const& [first, second] : { Types{ "external_input<double>", "external_input<double>" },
                                         Types{ "external_input<float>",  "external_input<double>" } })
    {
        EngineRig rig;
        rig.add(first,  "a", { { "value", "target" } });
        rig.add(second, "b", { { "value", "target" } });
        EXPECT_FALSE(rig.build()) << first;
        EXPECT_TRUE(has_conflict(rig, "duplicate external input name 'target'")) << first;
    }
}

TEST(EngineExternalIO, DuplicateOutputNameFailsBuild)
{
    EngineRig rig;
    rig.add_step<Device>("device");
    rig.add(device_type(), "dev", { { "cmd", "cmd" }, { "gain", "gain" }, { "scaled", "out" }, { "ticks", "out" } });

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(has_conflict(rig, "duplicate external output name 'out'"));
}

TEST(EngineExternalIO, AttributeNotDeclaredByStepFailsBuild)
{
    SingleAttrRig<SilentStep> rig("float", AttributeSpec::Role::ExternalInput);
    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(has_conflict(rig, "is not declared by the step"));
}

TEST(EngineExternalIO, ExternalAttributeDeclaredAsPinFailsBuild)
{
    SingleAttrRig<WrongKindStep> rig("float", AttributeSpec::Role::ExternalOutput);
    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(has_conflict(rig, "declared by the step as a linkable pin"));
    EXPECT_FALSE(rig.engine.output<float>("v"));
}

TEST(EngineExternalIO, ExternalDeclarationOnNonExternalAttributeFailsBuild)
{
    SingleAttrRig<WrongRoleStep> rig("float", AttributeSpec::Role::Member);
    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(has_conflict(rig, "step declares external input 'value'"));
}

TEST(EngineExternalIO, DataTypeMismatchBetweenGraphAndStepFailsBuild)
{
    // The graph says double, the step exposes float: the build fails
    // instead of handing out a nullptr for input<double>.
    SingleAttrRig<WrongRoleStep> rig("double", AttributeSpec::Role::ExternalInput);
    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(has_conflict(rig, "is declared as 'double' in the graph, but the step exposes 'float'"));
    EXPECT_FALSE(rig.engine.input<float>("v"));
}

TEST(EngineExternalIO, HandBuiltLinkToExternalAttributeFailsBuild)
{
    EngineRig rig;
    auto const src = rig.add("constant<float>", "src");
    auto const in  = rig.add("external_input<float>", "in", { { "value", "target" } });
    rig.link({ src, "out" }, { in, "value" });

    EXPECT_FALSE(rig.build());
    EXPECT_TRUE(piper::fixtures::any_of_kind(rig.diagnostics, BuildDiagnostic::Kind::UnresolvedInput));
}
