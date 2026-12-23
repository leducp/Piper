#include <gtest/gtest.h>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/observed.h"
#include "piper/registry.h"

using namespace piper;

namespace piper_observed_test
{
    struct Fixture
    {
        NodeRegistry reg;
        Graph        g;

        Fixture()
        {
            register_builtin_nodes(reg);
            EXPECT_TRUE(g.add_stage(Stage{ "control", 0xFFFFFFFFu }));
        }

        NodeId add(std::string const& type, std::string const& name)
        {
            NodeType const* nt = reg.find(type);
            EXPECT_NE(nt, nullptr);
            return g.add_node(*nt, name, "control", Point{ 0.0f, 0.0f });
        }

        void link(NodeId from, NodeId to, std::string const& pin = "in")
        {
            EXPECT_NE(g.add_link(PinRef{ from, "out" }, PinRef{ to, pin }, "float"), invalid_link_id);
        }

        // source -> filter -> sink, plus a dangling branch source -> spare.
        NodeId source;
        NodeId filter;
        NodeId sink;
        NodeId spare;

        void chain(std::string const& external_name)
        {
            source = add("constant<float>", "source");
            filter = add("low_pass<float>", "filter");
            sink   = add("external_output<float>", "sink");
            spare  = add("low_pass<float>", "spare");
            link(source, filter);
            link(filter, sink);
            link(source, spare);
            g.set_attr_value(sink, "value", external_name);
        }
    };
}

using piper_observed_test::Fixture;

TEST(Observed, NodesReadFromOutsideCountAsObserved)
{
    Fixture f;
    f.chain("");
    EXPECT_TRUE(observed_nodes(f.g, f.reg, nullptr).empty());
    std::unordered_set<NodeId> const seen = observed_nodes(f.g, f.reg, nullptr, { f.spare });
    EXPECT_EQ(seen, (std::unordered_set<NodeId>{ f.source, f.spare }));

    Profile off;
    off.per_node[f.spare] = "disable";
    EXPECT_TRUE(observed_nodes(f.g, f.reg, &off, { f.spare }).empty());
}

TEST(Observed, WalksUpstreamOfNamedExternalOutputs)
{
    Fixture f;
    f.chain("measured");
    auto const observed = observed_nodes(f.g, f.reg, find_profile(f.g, "default"));
    EXPECT_EQ(observed.count(f.source), 1u);
    EXPECT_EQ(observed.count(f.filter), 1u);
    EXPECT_EQ(observed.count(f.sink), 1u);
    EXPECT_EQ(observed.count(f.spare), 0u);
}

TEST(Observed, UnnamedExternalOutputObservesNothing)
{
    Fixture f;
    f.chain("");
    EXPECT_TRUE(observed_nodes(f.g, f.reg, nullptr).empty());
}

TEST(Observed, ProbeNodesAreObservers)
{
    Fixture f;
    NodeId const source = f.add("constant<float>", "source");
    NodeId const probe  = f.add("probe<float>", "probe");
    f.link(source, probe);
    auto const observed = observed_nodes(f.g, f.reg, nullptr);
    EXPECT_EQ(observed.count(source), 1u);
    EXPECT_EQ(observed.count(probe), 1u);
}

TEST(Observed, DisabledNodesStopTheWalk)
{
    Fixture f;
    f.chain("measured");
    ASSERT_TRUE(f.g.set_node_mode("default", f.filter, "disable"));
    Profile const* profile = find_profile(f.g, "default");
    EXPECT_TRUE(is_disabled(profile, f.filter));
    EXPECT_FALSE(is_disabled(profile, f.source));
    auto const observed = observed_nodes(f.g, f.reg, profile);
    EXPECT_EQ(observed.count(f.sink), 1u);
    EXPECT_EQ(observed.count(f.filter), 0u);
    EXPECT_EQ(observed.count(f.source), 0u);
}

TEST(Observed, DisabledObserverObservesNothing)
{
    Fixture f;
    f.chain("measured");
    ASSERT_TRUE(f.g.set_node_mode("default", f.sink, "disable"));
    EXPECT_TRUE(observed_nodes(f.g, f.reg, find_profile(f.g, "default")).empty());
}

TEST(Observed, OtherProfilesDoNotDisable)
{
    Fixture f;
    f.chain("measured");
    Profile off{ "off", {} };
    off.per_node[f.filter] = "disable";
    ASSERT_TRUE(f.g.add_profile(off));
    EXPECT_EQ(observed_nodes(f.g, f.reg, find_profile(f.g, "default")).count(f.source), 1u);
    EXPECT_EQ(observed_nodes(f.g, f.reg, find_profile(f.g, "off")).count(f.source), 0u);
    EXPECT_EQ(find_profile(f.g, "missing"), nullptr);
}

TEST(Observed, LabelsCarryTheWalkByName)
{
    Fixture f;
    NodeId const source = f.add("constant<float>", "source");
    NodeId const sink   = f.add("external_output<float>", "sink");
    f.g.set_attr_value(sink, "value", "out");
    LabelId const in    = f.g.add_label(LabelKind::In, "tap", Point{});
    LabelId const out   = f.g.add_label(LabelKind::Out, "tap", Point{});
    LabelId const other = f.g.add_label(LabelKind::In, "other", Point{});
    ASSERT_NE(f.g.add_link(PinRef{ source, "out" }, PinRef{ in, label_pin_name }, "float"), invalid_link_id);
    ASSERT_NE(f.g.add_link(PinRef{ out, label_pin_name }, PinRef{ sink, "in" }, "float"), invalid_link_id);

    auto const observed = observed_nodes(f.g, f.reg, nullptr);
    EXPECT_EQ(observed.count(out), 1u);
    EXPECT_EQ(observed.count(in), 1u);
    EXPECT_EQ(observed.count(source), 1u);
    EXPECT_EQ(observed.count(other), 0u);
}

TEST(Observed, UnscheduledSinkObservesNothing)
{
    Fixture f;
    f.chain("measured");
    ASSERT_TRUE(f.g.set_node_stage(f.sink, ""));
    EXPECT_TRUE(observed_nodes(f.g, f.reg, nullptr).empty());

    ASSERT_TRUE(f.g.set_node_stage(f.sink, "undeclared"));
    EXPECT_TRUE(observed_nodes(f.g, f.reg, nullptr).empty());
}

TEST(Observed, UnscheduledNodesStopTheWalk)
{
    Fixture f;
    f.chain("measured");
    ASSERT_TRUE(f.g.set_node_stage(f.filter, ""));
    auto const observed = observed_nodes(f.g, f.reg, nullptr);
    EXPECT_EQ(observed.count(f.sink), 1u);
    EXPECT_EQ(observed.count(f.filter), 0u);
    EXPECT_EQ(observed.count(f.source), 0u);
}

TEST(Observed, PinStagesScheduleANode)
{
    Fixture f;
    f.chain("measured");
    ASSERT_TRUE(f.g.set_node_stage(f.sink, ""));
    ASSERT_TRUE(f.g.set_attr_stages(f.sink, "in", { "control" }));
    auto const observed = observed_nodes(f.g, f.reg, nullptr);
    EXPECT_EQ(observed.count(f.sink), 1u);
    EXPECT_EQ(observed.count(f.source), 1u);
}
