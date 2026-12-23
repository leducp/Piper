#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <string_view>
#include <vector>

#include "piper/app/rate_view.h"
#include "piper/graph.h"
#include "piper/node_type.h"

using namespace piper;
using namespace piper::studio;

namespace piper_rate_view_test
{
    // control: ctrl(u <- y); plant: plant(y <- u). control runs first, so only
    // the feedback plant.out -> ctrl.in reads the previous tick.
    struct Fixture
    {
        NodeType type;
        Graph    g;
        NodeId   ctrl;
        NodeId   plant;
        LinkId   forward;
        LinkId   feedback;

        Fixture()
        {
            type.type = "block";
            type.attributes = {
                AttributeSpec{ "in",  "float", AttributeSpec::Role::Input,  "" },
                AttributeSpec{ "out", "float", AttributeSpec::Role::Output, "" },
            };
            EXPECT_FALSE(g.add_stage(Stage{ "control", rgba::from_components(0x20, 0x80, 0xF0, 0xFF) }));
            EXPECT_FALSE(g.add_stage(Stage{ "plant",   rgba::from_components(0xF0, 0x80, 0x20, 0xFF) }));
            ctrl  = g.add_node(type, "ctrl",  "control", Point{});
            plant = g.add_node(type, "plant", "plant",   Point{ 200.0f, 0.0f });
            forward  = *g.add_link(PinRef{ ctrl, "out" },  PinRef{ plant, "in" }, "float");
            feedback = *g.add_link(PinRef{ plant, "out" }, PinRef{ ctrl, "in" },  "float");
        }

        Link const& link(LinkId id) const
        {
            return *std::find_if(g.links().begin(), g.links().end(), [&](Link const& l) { return l.id == id; });
        }
    };
}

using piper_rate_view_test::Fixture;

TEST(RateView, PinStagesInheritTheNodeStage)
{
    Fixture f;
    Node const& plant = *f.g.find_node(f.plant);
    Attribute const& in = *plant.find_attr("in");
    ASSERT_EQ(pin_stages(plant, in).size(), 1u);
    EXPECT_EQ(pin_stages(plant, in)[0], "plant");
    EXPECT_FALSE(staged_elsewhere(plant, in));

    EXPECT_FALSE(f.g.set_attr_stages(f.plant, "in", { "plant", "control" }));
    Node const& moved = *f.g.find_node(f.plant);
    EXPECT_TRUE(staged_elsewhere(moved, *moved.find_attr("in")));
    EXPECT_EQ(pin_stage(moved, *moved.find_attr("in"), ""), "plant");
    EXPECT_EQ(pin_stage(moved, *moved.find_attr("in"), "control"), "control");
    EXPECT_TRUE(attr_active_in_stage(moved, *moved.find_attr("in"), "control"));
    EXPECT_FALSE(attr_active_in_stage(moved, *moved.find_attr("out"), "control"));
    EXPECT_TRUE(node_active_in_stage(moved, "control"));
}

TEST(RateView, WireTakesTheConsumerStage)
{
    Fixture f;
    EXPECT_EQ(wire_stage(f.g, f.link(f.forward), ""), "plant");
    EXPECT_EQ(wire_stage(f.g, f.link(f.feedback), ""), "control");
    ASSERT_TRUE(stage_colour(f.g, "plant").has_value());
    EXPECT_EQ(*stage_colour(f.g, "plant"), rgba::from_components(0xF0, 0x80, 0x20, 0xFF));
    EXPECT_EQ(stage_colour(f.g, "nowhere").error(), std::errc::no_such_file_or_directory);
}

TEST(RateView, OnlyALaterProducerStageReadsThePreviousTick)
{
    Fixture f;
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(f.forward), "").empty());
    EXPECT_FALSE(previous_tick_stages(f.g, f.link(f.feedback), "").empty());

    // plant first: now the forward wire is the one read a tick late.
    EXPECT_FALSE(f.g.move_stage_to("plant", "control"));
    EXPECT_FALSE(previous_tick_stages(f.g, f.link(f.forward), "").empty());
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(f.feedback), "").empty());
}

TEST(RateView, EachConsumerStageIsJudgedOnItsOwn)
{
    using Stages = std::vector<std::string_view>;
    Fixture f;
    // ctrl.in is read on control, before plant.out is written, then on plant.
    EXPECT_FALSE(f.g.set_attr_stages(f.ctrl, "in", { "control", "plant" }));
    EXPECT_EQ(previous_tick_stages(f.g, f.link(f.feedback), ""), Stages{ "control" });
    EXPECT_EQ(previous_tick_stages(f.g, f.link(f.feedback), "control"), Stages{ "control" });
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(f.feedback), "plant").empty());

    EXPECT_FALSE(f.g.set_node_stage(f.plant, "control"));
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(f.forward), "").empty());
}

TEST(RateView, AnEarlierProducerStageMakesTheReadFresh)
{
    Fixture f;
    EXPECT_FALSE(f.g.add_stage(Stage{ "log", rgba::from_components(0x20, 0xF0, 0x80, 0xFF) }));
    EXPECT_FALSE(f.g.set_attr_stages(f.plant, "out", { "control", "log" }));
    EXPECT_FALSE(f.g.set_node_stage(f.ctrl, "plant"));
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(f.feedback), "").empty());
}

TEST(RateView, ALabelledFeedbackIsReadAtTheConsumer)
{
    Fixture f;
    f.g.remove_link(f.feedback);
    LabelId const in    = f.g.add_label(LabelKind::In,  "y", Point{});
    LabelId const out   = f.g.add_label(LabelKind::Out, "y", Point{});
    LinkId  const write = *f.g.add_link(PinRef{ f.plant, "out" }, PinRef{ in, label_pin_name }, "float");
    LinkId  const read  = *f.g.add_link(PinRef{ out, label_pin_name }, PinRef{ f.ctrl, "in" }, "float");
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(write), "").empty());
    EXPECT_EQ(previous_tick_stages(f.g, f.link(read), ""), std::vector<std::string_view>{ "control" });

    // Two label_in of one name: the engine rejects the cluster, so nothing is claimed about it.
    f.g.add_label(LabelKind::In, "y", Point{});
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(read), "").empty());
}

TEST(RateView, NoStageIsNeverAPreviousTickRead)
{
    Fixture f;
    EXPECT_FALSE(f.g.set_node_stage(f.plant, ""));
    EXPECT_TRUE(previous_tick_stages(f.g, f.link(f.forward), "").empty());
    EXPECT_EQ(wire_stage(f.g, f.link(f.forward), ""), "");
}

TEST(RateView, StageRateLabel)
{
    using std::chrono::milliseconds;
    EXPECT_EQ(stage_rate_label("control", StageTiming{ 1, 0 }, milliseconds{ 1 }), "control 1 kHz");
    EXPECT_EQ(stage_rate_label("sample", StageTiming{ 20, 3 }, milliseconds{ 1 }), "sample 50 Hz \u00b13 ticks");
    EXPECT_EQ(stage_rate_label("probe", StageTiming{ 4, 1 }, milliseconds{ 1 }), "probe 250 Hz \u00b11 tick");
    EXPECT_EQ(format_rate(1500.0), "1.5 kHz");
}
