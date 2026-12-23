#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "piper/app/probes.h"
#include "piper/builtin_nodes.h"
#include "piper/command_stack.h"
#include "piper/commands.h"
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
            EXPECT_TRUE(graph.add_link(PinRef{ source, "out" }, PinRef{ gain, "in" }, "float"));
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
        EXPECT_FALSE(probes.add(g.graph, Probe{ g.source, "out" }));
        EXPECT_EQ(probes.add(g.graph, Probe{ g.source, "out" }), std::errc::file_exists);
        EXPECT_EQ(probes.add(g.graph, Probe{ g.gain, "in" }), std::errc::invalid_argument);
        ASSERT_EQ(probes.entries().size(), 1u);
        std::string const id = piper::studio::probe_channel_id(Probe{ g.source, "out" });
        ASSERT_NE(probes.find_channel(id), nullptr);
        EXPECT_EQ(probes.find_channel(id)->name, "src.out");
        EXPECT_EQ(probes.find_channel("external:src.out"), nullptr);
        EXPECT_FALSE(probes.remove(Probe{ g.source, "out" }));
        EXPECT_EQ(probes.remove(Probe{ g.source, "out" }), std::errc::no_such_file_or_directory);
        EXPECT_TRUE(probes.entries().empty());
    }

    TEST(Probes, RefreshFollowsRenamesAndPausesGonePins)
    {
        ProbeGraph g;
        Probes probes;
        probes.add(g.graph, Probe{ g.source, "out" });
        probes.add(g.graph, Probe{ g.gain, "out" });

        g.graph.find_node_mut(g.source)->name = "setpoint";
        g.graph.remove_node(g.gain);
        std::vector<Probes::Entry> const paused = probes.refresh(g.graph);
        ASSERT_EQ(paused.size(), 1u);
        EXPECT_EQ(paused[0].name, "filter.out");
        EXPECT_TRUE(paused[0].dormant);
        ASSERT_EQ(probes.entries().size(), 2u);
        EXPECT_EQ(probes.entries().front().name, "setpoint.out");
        EXPECT_TRUE(probes.refresh(g.graph).empty());

        probes.prune_dormant();
        ASSERT_EQ(probes.entries().size(), 1u);
        EXPECT_EQ(probes.entries().front().name, "setpoint.out");
    }

    TEST(Probes, UndoneDeleteBringsTheProbeBack)
    {
        ProbeGraph g;
        piper::CommandStack stack;
        Probes probes;
        probes.add(g.graph, Probe{ g.gain, "out" });

        stack.push(std::make_unique<piper::DeleteNodeCommand>(g.gain), g.graph);
        ASSERT_EQ(probes.refresh(g.graph).size(), 1u);
        EXPECT_TRUE(probes.entries().front().dormant);

        stack.undo(g.graph);
        std::vector<Probes::Entry> const back = probes.refresh(g.graph);
        ASSERT_EQ(back.size(), 1u);
        EXPECT_FALSE(back[0].dormant);
        EXPECT_FALSE(probes.entries().front().dormant);
    }

    TEST(Probes, TextRoundTrip)
    {
        Probe const probe{ NodeId{ 42 }, "out" };
        EXPECT_EQ(piper::studio::probe_text(probe), "42:out");
        EXPECT_EQ(piper::studio::probe_from_text("42:out"), probe);
        EXPECT_EQ(piper::studio::probe_from_text("42").error(), std::errc::invalid_argument);
        EXPECT_EQ(piper::studio::probe_from_text(":out").error(), std::errc::invalid_argument);
        EXPECT_EQ(piper::studio::probe_from_text("x2:out").error(), std::errc::invalid_argument);
        EXPECT_EQ(piper::studio::probe_from_text("42:").error(), std::errc::invalid_argument);
    }

    TEST(Probes, FollowsLabelsToTheirSource)
    {
        ProbeGraph g;
        auto const in  = g.graph.add_label(piper::LabelKind::In,  "tap", Point{ 1.0f, 1.0f });
        auto const out = g.graph.add_label(piper::LabelKind::Out, "tap", Point{ 2.0f, 1.0f });
        EXPECT_TRUE(g.graph.add_link(PinRef{ g.source, "out" }, PinRef{ in, piper::label_pin_name }, "float"));
        piper::studio::ProbeTarget const target =
            piper::studio::probe_at(g.graph, PinRef{ out, piper::label_pin_name });
        EXPECT_TRUE(target.blocker.empty()) << target.blocker;
        EXPECT_EQ(target.probe, (Probe{ g.source, "out" }));

        auto const lone = g.graph.add_label(piper::LabelKind::Out, "nowhere", Point{ 3.0f, 1.0f });
        EXPECT_FALSE(piper::studio::probe_at(g.graph, PinRef{ lone, piper::label_pin_name }).blocker.empty());
    }

    TEST(Probes, RefusesTheLabelsTheEngineRefuses)
    {
        ProbeGraph g;
        auto const in  = g.graph.add_label(piper::LabelKind::In,  "tap", Point{});
        auto const out = g.graph.add_label(piper::LabelKind::Out, "tap", Point{});
        EXPECT_TRUE(g.graph.add_link(PinRef{ g.source, "out" }, PinRef{ in, piper::label_pin_name }, "float"));
        auto const second = g.graph.add_label(piper::LabelKind::In, "tap", Point{});
        EXPECT_TRUE(g.graph.add_link(PinRef{ g.gain, "out" }, PinRef{ second, piper::label_pin_name }, "float"));
        piper::studio::ProbeTarget const twice =
            piper::studio::probe_at(g.graph, PinRef{ out, piper::label_pin_name });
        EXPECT_FALSE(twice.probe.has_value());
        EXPECT_EQ(twice.blocker, "label cluster 'tap' has multiple label_in nodes");

        auto const chained_in  = g.graph.add_label(piper::LabelKind::In,  "chain", Point{});
        auto const chained_out = g.graph.add_label(piper::LabelKind::Out, "chain", Point{});
        EXPECT_TRUE(g.graph.add_link(PinRef{ out, piper::label_pin_name }, PinRef{ chained_in, piper::label_pin_name }, "float"));
        EXPECT_FALSE(piper::studio::probe_at(g.graph, PinRef{ chained_out, piper::label_pin_name }).probe.has_value());
    }

    TEST(Probes, ReaderFollowsTheEngine)
    {
        ProbeGraph g;
        piper::engine::StepRegistry steps;
        piper::engine::register_builtin_steps(steps);
        piper::engine::Engine engine;
        ASSERT_TRUE(engine.build(g.graph, steps).ok);

        auto const read = piper::studio::probe_reader(engine, g.graph, Probe{ g.source, "out" });
        ASSERT_TRUE(read) << read.error();
        engine.tick("control");
        EXPECT_DOUBLE_EQ((*read)(), 2.5);

        auto const missing = piper::studio::probe_reader(engine, g.graph, Probe{ g.gain, "in" });
        ASSERT_FALSE(missing);
        EXPECT_EQ(missing.error(), "'filter.in' is not an output");
    }

    TEST(Probes, ReadersFollowRebuildsAndLeaveWithTheirPin)
    {
        namespace scope = piper::studio::scope;
        ProbeGraph g;
        piper::engine::StepRegistry steps;
        piper::engine::register_builtin_steps(steps);
        Probes probes;
        probes.add(g.graph, Probe{ g.source, "out" });
        probes.add(g.graph, Probe{ g.gain, "out" });
        std::string const source_id = piper::studio::probe_channel_id(Probe{ g.source, "out" });

        scope::Capture capture;
        scope::Readers readers;
        std::unique_ptr<piper::engine::Engine> engine;
        // What the studio does for each build: new engine, new readers.
        auto const build = [&]
        {
            readers.clear();
            engine = std::make_unique<piper::engine::Engine>();
            EXPECT_TRUE(engine->build(g.graph, steps).ok);
            capture.restart({}, {});
            for (Probes::Entry const& entry : probes.entries())
            {
                EXPECT_EQ(piper::studio::attach_probe(capture, readers, *engine, g.graph, entry), "");
            }
        };
        auto const sample = [&]
        {
            engine->play();
            std::vector<double> values;
            for (auto const& read : readers)
            {
                values.push_back(read());
            }
            capture.record(0.0, 0, values);
        };

        build();
        sample();
        EXPECT_EQ(capture.latest(source_id), 2.5);

        g.graph.set_attr_value(g.source, "value", "4");
        build();
        ASSERT_EQ(readers.size(), 2u);
        sample();
        EXPECT_EQ(capture.latest(source_id), 4.0);

        g.graph.remove_node(g.source);
        for (Probes::Entry const& paused : probes.refresh(g.graph))
        {
            scope::detach(capture, readers, piper::studio::probe_channel_id(paused.probe));
        }
        EXPECT_EQ(readers.size(), 1u);
        EXPECT_FALSE(capture.history().channel(source_id));
        EXPECT_EQ(capture.history().ids, std::vector<std::string>{
            piper::studio::probe_channel_id(Probe{ g.gain, "out" }) });
    }
}
