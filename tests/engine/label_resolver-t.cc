#include <gtest/gtest.h>

#include "piper/label.h"

#include "piper/engine/label_resolver.h"

#include "engine_rig.h"

using piper::Graph;
using piper::LabelKind;
using piper::Link;
using piper::engine::BuildDiagnostic;
using piper::engine::find_label_source;
using piper::engine::resolve_label_clusters;

namespace piper_engine_test
{
    struct LabelResolver : ::testing::Test
    {
        std::vector<Link> resolve()
        {
            return resolve_label_clusters(rig.graph, diags, has_error);
        }

        piper::NodeId add_label(LabelKind kind, std::string const& name)
        {
            return rig.graph.add_label(kind, name, {});
        }

        EngineRig                    rig;
        piper::NodeId                src{ rig.add("constant<float>", "src") };
        std::vector<BuildDiagnostic> diags;
        bool                         has_error{false};
    };
}

using piper_engine_test::LabelResolver;
using piper::label_pin_name;

TEST_F(LabelResolver, EmptyGraphProducesEmptyEffectiveLinks)
{
    rig.graph = Graph{};
    EXPECT_TRUE(resolve().empty());
    EXPECT_TRUE(diags.empty());
    EXPECT_FALSE(has_error);
}

TEST_F(LabelResolver, RealLinksPassThrough)
{
    auto const probe = rig.add("external_output<float>", "probe");
    auto const link  = rig.link({ src, "out" }, { probe, "in" });

    auto const effective = resolve();
    ASSERT_EQ(effective.size(), 1u);
    EXPECT_EQ(effective.front().id, link);
    EXPECT_FALSE(has_error);
}

TEST_F(LabelResolver, SyntheticLinkBypassesLabels)
{
    auto const probe = rig.add("external_output<float>", "probe");
    auto const in    = add_label(LabelKind::In,  "tap");
    auto const out   = add_label(LabelKind::Out, "tap");
    rig.link({ src, "out" }, { in, label_pin_name });
    rig.link({ out, label_pin_name }, { probe, "in" });

    // One synthetic link replaces the two that touch a label.
    auto const effective = resolve();
    ASSERT_EQ(effective.size(), 1u);
    EXPECT_EQ(effective.front().from.node, src);
    EXPECT_EQ(effective.front().to.node,   probe);
    EXPECT_EQ(effective.front().id, piper::invalid_link_id);
    EXPECT_FALSE(has_error);
}

TEST_F(LabelResolver, NoLabelInForLabelOutFlagsError)
{
    auto const probe = rig.add("external_output<float>", "probe");
    auto const out   = add_label(LabelKind::Out, "orphan");
    rig.link({ out, label_pin_name }, { probe, "in" });

    EXPECT_TRUE(resolve().empty());
    EXPECT_TRUE(has_error);
}

TEST_F(LabelResolver, SynthesizesOneLinkPerSink)
{
    rig.link({ src, "out" }, { add_label(LabelKind::In, "fan"), label_pin_name });
    for (char const* name : { "p1", "p2" })
    {
        auto const probe = rig.add("external_output<float>", name);
        rig.link({ add_label(LabelKind::Out, "fan"), label_pin_name }, { probe, "in" });
    }

    auto const effective = resolve();
    EXPECT_FALSE(has_error);
    ASSERT_EQ(effective.size(), 2u);
    for (auto const& l : effective)
    {
        EXPECT_EQ(l.from.node, src);
    }
}

TEST_F(LabelResolver, SourceOfAClusterOrTheReasonThereIsNone)
{
    Graph const& g = rig.graph;
    auto const in = add_label(LabelKind::In, "a");
    EXPECT_EQ(find_label_source(g, "a").error().reason, "label cluster 'a' has label_in but no label_out");

    auto const out = add_label(LabelKind::Out, "a");
    EXPECT_EQ(find_label_source(g, "a").error().reason, "label_in 'a' has no wired source");

    rig.link({ src, "out" }, { in, label_pin_name });
    auto const source = find_label_source(g, "a");
    ASSERT_TRUE(source);
    EXPECT_EQ((*source)->from.node, src);

    auto const chained = add_label(LabelKind::In, "b");
    add_label(LabelKind::Out, "b");
    rig.link({ out, label_pin_name }, { chained, label_pin_name });
    EXPECT_EQ(find_label_source(g, "b").error().reason, "label cluster 'b' is fed by another label");

    auto const second = add_label(LabelKind::In, "a");
    auto const twice = find_label_source(g, "a");
    ASSERT_FALSE(twice);
    EXPECT_EQ(twice.error().labels, (std::vector<piper::NodeId>{ in, second }));

    EXPECT_FALSE(find_label_source(g, "").error().reason.empty());
}

TEST_F(LabelResolver, AWiredLabelWithoutANameFlagsError)
{
    auto const probe = rig.add("external_output<float>", "probe");
    auto const in    = add_label(LabelKind::In, "");
    auto const out   = add_label(LabelKind::Out, "");
    EXPECT_TRUE(resolve().empty());
    EXPECT_FALSE(has_error);

    rig.link({ src, "out" }, { in, label_pin_name });
    rig.link({ out, label_pin_name }, { probe, "in" });
    EXPECT_TRUE(resolve().empty());
    EXPECT_TRUE(has_error);
    ASSERT_EQ(diags.size(), 2u);
    EXPECT_EQ(diags[0].node_id, in);
    EXPECT_EQ(diags[1].node_id, out);
}

TEST_F(LabelResolver, TwoLinksIntoOneInputFailTheBuild)
{
    auto const other = rig.add("constant<float>", "other");
    auto const probe = rig.add("external_output<float>", "probe");
    rig.link({ src, "out" }, { probe, "in" });
    EXPECT_TRUE(rig.build());

    // Directly, then through a label.
    auto const second = rig.link({ other, "out" }, { probe, "in" });
    EXPECT_FALSE(rig.build());
    ASSERT_EQ(rig.diagnostics.size(), 1u);
    EXPECT_EQ(rig.diagnostics[0].kind, BuildDiagnostic::Kind::UnresolvedInput);
    EXPECT_EQ(rig.diagnostics[0].node_id, probe);
    EXPECT_EQ(rig.diagnostics[0].attr_name, "in");
    EXPECT_NE(rig.diagnostics[0].message.find("'in'"), std::string::npos);

    EXPECT_FALSE(rig.graph.remove_link(second));
    auto const in = add_label(LabelKind::In, "tap");
    rig.link({ other, "out" }, { in, label_pin_name });
    rig.link({ add_label(LabelKind::Out, "tap"), label_pin_name }, { probe, "in" });
    EXPECT_FALSE(rig.build());
    ASSERT_EQ(rig.diagnostics.size(), 1u);
    EXPECT_EQ(rig.diagnostics[0].node_id, probe);
}

TEST_F(LabelResolver, TwoLinksIntoOneLabelFlagError)
{
    auto const other = rig.add("constant<float>", "other");
    auto const probe = rig.add("external_output<float>", "probe");
    auto const in    = add_label(LabelKind::In, "tap");
    rig.link({ add_label(LabelKind::Out, "tap"), label_pin_name }, { probe, "in" });
    rig.link({ src, "out" }, { in, label_pin_name });
    rig.link({ other, "out" }, { in, label_pin_name });
    resolve();
    EXPECT_TRUE(has_error);
    ASSERT_EQ(diags.size(), 1u);
    EXPECT_EQ(diags[0].node_id, in);
}
