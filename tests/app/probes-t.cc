#include <gtest/gtest.h>

#include "piper/app/probes.h"
#include "piper/builtin_nodes.h"
#include "piper/engine/builtin_steps.h"
#include "piper/engine/registry.h"
#include "piper/registry.h"
#include "piper/stage.h"

using piper::Graph;
using piper::NodeId;
using piper::PinRef;
using piper::Point;
using piper::studio::Probe;
using piper::studio::Probes;

namespace piper_app_test
{
    struct ProbeGraph
    {
        piper::NodeRegistry nodes;
        Graph               graph;
        NodeId              source{piper::invalid_node_id};
        NodeId              gain{piper::invalid_node_id};

        ProbeGraph()
        {
            piper::register_builtin_nodes(nodes);
            graph.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
            source = graph.add_node(*nodes.find("constant<float>"), "src", "control", Point{ 0.0f, 0.0f });
            gain   = graph.add_node(*nodes.find("low_pass<float>"), "filter", "control", Point{ 1.0f, 0.0f });
            graph.set_attr_value(source, "value", "2.5");
            graph.add_link(PinRef{ source, "out" }, PinRef{ gain, "in" }, "float");
        }
    };

    TEST(Probes, NameAndBlockers)
    {
        ProbeGraph g;
        EXPECT_EQ(piper::studio::probe_name(g.graph, Probe{ g.source, "out" }), "src.out");
        EXPECT_TRUE(piper::studio::probe_blocker(g.graph, Probe{ g.source, "out" }).empty());
        EXPECT_FALSE(piper::studio::probe_blocker(g.graph, Probe{ g.gain, "in" }).empty());
        EXPECT_FALSE(piper::studio::probe_blocker(g.graph, Probe{ g.source, "nope" }).empty());
        EXPECT_FALSE(piper::studio::probe_blocker(g.graph, Probe{ NodeId{ 999 }, "out" }).empty());
    }

    TEST(Probes, AddOnceRemoveFind)
    {
        ProbeGraph g;
        Probes probes;
        EXPECT_TRUE(probes.add(g.graph, Probe{ g.source, "out" }));
        EXPECT_FALSE(probes.add(g.graph, Probe{ g.source, "out" }));
        EXPECT_FALSE(probes.add(g.graph, Probe{ g.gain, "in" }));
        ASSERT_EQ(probes.entries().size(), 1u);
        ASSERT_NE(probes.find("src.out"), nullptr);
        EXPECT_EQ(probes.find("src.out")->probe, (Probe{ g.source, "out" }));
        EXPECT_TRUE(probes.remove(Probe{ g.source, "out" }));
        EXPECT_FALSE(probes.remove(Probe{ g.source, "out" }));
        EXPECT_TRUE(probes.entries().empty());
    }

    TEST(Probes, RefreshFollowsRenamesAndDropsGonePins)
    {
        ProbeGraph g;
        Probes probes;
        probes.add(g.graph, Probe{ g.source, "out" });
        probes.add(g.graph, Probe{ g.gain, "out" });

        g.graph.find_node_mut(g.source)->name = "setpoint";
        g.graph.remove_node(g.gain);
        std::vector<Probes::Change> const changes = probes.refresh(g.graph);
        ASSERT_EQ(changes.size(), 2u);
        EXPECT_EQ(changes[0].from, "src.out");
        EXPECT_EQ(changes[0].to, "setpoint.out");
        EXPECT_EQ(changes[1].from, "filter.out");
        EXPECT_TRUE(changes[1].to.empty());
        ASSERT_EQ(probes.entries().size(), 1u);
        EXPECT_EQ(probes.entries().front().name, "setpoint.out");
        EXPECT_TRUE(probes.refresh(g.graph).empty());
    }

    TEST(Probes, TextRoundTrip)
    {
        Probe const probe{ NodeId{ 42 }, "out" };
        EXPECT_EQ(piper::studio::probe_text(probe), "42:out");
        EXPECT_EQ(piper::studio::probe_from_text("42:out"), probe);
        EXPECT_FALSE(piper::studio::probe_from_text("42").has_value());
        EXPECT_FALSE(piper::studio::probe_from_text(":out").has_value());
        EXPECT_FALSE(piper::studio::probe_from_text("x2:out").has_value());
        EXPECT_FALSE(piper::studio::probe_from_text("42:").has_value());
    }

    TEST(Probes, FollowsLabelsToTheirSource)
    {
        ProbeGraph g;
        auto const in  = g.graph.add_label(piper::LabelKind::In,  "tap", Point{ 1.0f, 1.0f });
        auto const out = g.graph.add_label(piper::LabelKind::Out, "tap", Point{ 2.0f, 1.0f });
        g.graph.add_link(PinRef{ g.source, "out" }, PinRef{ in, piper::label_pin_name }, "float");
        std::optional<Probe> const probe = piper::studio::probe_at(g.graph, PinRef{ out, piper::label_pin_name });
        ASSERT_TRUE(probe.has_value());
        EXPECT_EQ(*probe, (Probe{ g.source, "out" }));

        auto const lone = g.graph.add_label(piper::LabelKind::Out, "nowhere", Point{ 3.0f, 1.0f });
        EXPECT_FALSE(piper::studio::probe_at(g.graph, PinRef{ lone, piper::label_pin_name }).has_value());
    }

    TEST(Probes, ReaderFollowsTheEngine)
    {
        ProbeGraph g;
        piper::engine::StepRegistry steps;
        piper::engine::register_builtin_steps(steps);
        piper::engine::Engine engine;
        ASSERT_TRUE(engine.build(g.graph, steps).ok);

        piper::studio::ProbeReader const reader =
            piper::studio::probe_reader(engine, g.graph, Probe{ g.source, "out" });
        ASSERT_TRUE(reader.read) << reader.error;
        engine.tick("control");
        EXPECT_DOUBLE_EQ(reader.read(), 2.5);

        piper::studio::ProbeReader const missing =
            piper::studio::probe_reader(engine, g.graph, Probe{ g.gain, "in" });
        EXPECT_FALSE(missing.read);
        EXPECT_FALSE(missing.error.empty());
    }
}
