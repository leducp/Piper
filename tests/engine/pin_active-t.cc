#include <gtest/gtest.h>

#include <string>
#include <tuple>
#include <vector>

#include "engine_rig.h"

using piper::AttributeSpec;
using piper::NodeId;
using piper::engine::HashedString;
using piper::engine::Step;

namespace piper_engine_test
{
    using Seen = std::tuple<std::string, bool, bool>;

    class PinRecorder final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_input<double>("in");
            declare_output<double>("out", out_);
            return {};
        }

        std::error_code on_mode_change(HashedString) override
        {
            in_on_sample_at_build = *pin_active("in", HashedString{ "sample" });
            return {};
        }

        std::error_code compute(HashedString stage) override
        {
            seen.emplace_back(std::string{ stage.name }, *pin_active("in", stage), *pin_active("out", stage));
            return {};
        }

        std::vector<Seen> seen;
        bool              in_on_sample_at_build{false};

    private:
        double out_{0.0};
    };

    // [sample] constant -> recorder.in (staged on sample); recorder lives on control.
    struct PinRig : EngineRig
    {
        NodeId recorder{piper::invalid_node_id};
        NodeId external{piper::invalid_node_id};

        PinRig(std::vector<std::string> const& in_stages) : EngineRig({ "sample", "control" })
        {
            add_step<PinRecorder>("pin_recorder");
            auto const source = add("constant<double>", "source");
            recorder = add(make_type("pin_recorder", {
                { "in",  "double", AttributeSpec::Role::Input,  "" },
                { "out", "double", AttributeSpec::Role::Output, "" },
            }), "recorder", {}, "control");
            graph.set_attr_stages(recorder, "in", in_stages);
            link({ source, "out" }, { recorder, "in" });
            external = add("external_input<double>", "external");
        }

        PinRecorder& step()
        {
            return dynamic_cast<PinRecorder&>(*engine.step_for(recorder));
        }
    };
}

TEST(PinActive, InputStagedOnEventStage)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.build());

    rig.engine.tick("sample");
    rig.engine.tick("control");
    rig.engine.play();

    std::vector<piper_engine_test::Seen> const expected{
        { "sample",  true,  false },
        { "control", false, true  },
        { "sample",  true,  false },
        { "control", false, true  },
    };
    EXPECT_EQ(rig.step().seen, expected);
}

TEST(PinActive, PinWithoutStagesFollowsTheNode)
{
    piper_engine_test::PinRig rig({});
    ASSERT_TRUE(rig.build());

    rig.engine.tick("control");
    rig.engine.tick("sample");

    std::vector<piper_engine_test::Seen> const expected{ { "control", true, true } };
    EXPECT_EQ(rig.step().seen, expected);
}

TEST(PinActive, PinOnSeveralStages)
{
    piper_engine_test::PinRig rig({ "sample", "control" });
    ASSERT_TRUE(rig.build());

    rig.engine.play();

    std::vector<piper_engine_test::Seen> const expected{
        { "sample",  true, false },
        { "control", true, true  },
    };
    EXPECT_EQ(rig.step().seen, expected);
}

TEST(PinActive, KnownDuringBuildCallbacks)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.build());
    EXPECT_TRUE(rig.step().in_on_sample_at_build);
}

TEST(PinActive, UnknownStageIsInactive)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.build());
    rig.engine.tick("sample");
    EXPECT_EQ(rig.step().pin_active("in", HashedString{ "no_such_stage" }), false);
}

TEST(PinActive, UnknownPinIsAnError)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.build());
    rig.engine.tick("sample");
    EXPECT_EQ(rig.step().pin_active("no_such_pin", HashedString{ "sample" }).error(), std::errc::no_such_file_or_directory);
}

TEST(PinActive, ExternalAttributeIsNotAPin)
{
    piper_engine_test::PinRig rig({ "sample" });
    ASSERT_TRUE(rig.build());
    rig.engine.tick("sample");
    Step& external = *rig.engine.step_for(rig.external);
    EXPECT_EQ(external.pin_active("out", HashedString{ "sample" }), true);
    EXPECT_FALSE(external.pin_active("value", HashedString{ "sample" }));
}
