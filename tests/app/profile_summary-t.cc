#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "piper/app/problem_fix.h"
#include "piper/app/profile_summary.h"
#include "piper/builtin_nodes.h"
#include "piper/command_stack.h"
#include "piper/graph.h"
#include "piper/registry.h"

using namespace piper;
using namespace piper::studio;

namespace piper_profile_summary_test
{
    // gain (modes tight/loose) -> sink "y"; source feeds it.
    struct Fixture
    {
        NodeRegistry reg;
        Graph        g;
        NodeId       gain;
        NodeId       source;
        NodeId       sink;

        Fixture()
        {
            register_builtin_nodes(reg);
            gain   = g.add_node(*reg.find("constant<float>"), "gain", "", Point{});
            source = g.add_node(*reg.find("constant<float>"), "source", "", Point{});
            sink   = g.add_node(*reg.find("external_output<float>"), "sink", "", Point{});
            EXPECT_FALSE(g.set_node_modes(gain, { "tight", "loose" }));
            EXPECT_FALSE(g.set_mode_overload(gain, "value", "tight", "2"));
            EXPECT_TRUE(g.set_node_mode("default", gain, "tight"));

            Profile loose = g.profiles().front();
            loose.name = "loose";
            loose.per_node[gain] = "loose";
            EXPECT_TRUE(g.add_profile(loose));
        }

        std::string sink_name() const
        {
            Node const* node = g.find_node(sink);
            Attribute const* attr = nullptr;
            if (node != nullptr)
            {
                attr = node->find_attr("value");
            }
            if (attr == nullptr)
            {
                return "<missing>";
            }
            return attr->value;
        }

        Profile const& profile(std::string const& name) const
        {
            for (auto const& p : g.profiles())
            {
                if (p.name == name)
                {
                    return p;
                }
            }
            return g.profiles().front();
        }
    };
}

using piper_profile_summary_test::Fixture;

TEST(ProfileSummary, DescribesModesWithTheirMemberValues)
{
    Fixture f;
    Node const& gain = *f.g.find_node(f.gain);
    EXPECT_EQ(describe_mode(gain, "tight"), "tight (value = 2)");
    EXPECT_EQ(describe_mode(gain, "loose"), "loose (value = 0.0)");
    EXPECT_EQ(describe_mode(gain, "disable"), "disable");
    EXPECT_EQ(describe_mode(*f.g.find_node(f.source), "enable"), "enable");
}

TEST(ProfileSummary, StatesChangesRelativeToTheDefault)
{
    Fixture f;
    Profile const& base  = f.profile("default");
    Profile const& loose = f.profile("loose");
    EXPECT_EQ(profile_summary(f.g, f.reg, base, base), "default — gain: tight (value = 2)");
    EXPECT_EQ(profile_summary(f.g, f.reg, loose, base), "loose — gain: loose (value = 0.0)");
    EXPECT_EQ(profile_changes(f.g, f.reg, loose, base), std::vector<NodeId>{ f.gain });
    EXPECT_EQ(nodes_differing(f.g), std::vector<NodeId>{ f.gain });
}

TEST(ProfileSummary, SameModesAndDisabledNodes)
{
    Fixture f;
    ASSERT_TRUE(f.g.set_node_mode("loose", f.gain, "tight"));
    ASSERT_TRUE(f.g.set_node_mode("loose", f.source, "disable"));
    Profile const& base  = f.profile("default");
    Profile const& loose = f.profile("loose");
    EXPECT_EQ(profile_summary(f.g, f.reg, loose, base), "loose — same modes as ★ default");
    EXPECT_EQ(disabled_names(f.g, loose), std::vector<std::string>{ "source" });
    EXPECT_TRUE(disabled_names(f.g, base).empty());
    EXPECT_EQ(profile_changes(f.g, f.reg, loose, base), std::vector<NodeId>{ f.source });
}

TEST(ProfileSummary, DuplicateNameIsUnused)
{
    Fixture f;
    EXPECT_EQ(duplicate_name(f.g, "loose"), "loose copy");
    Profile copy{ "loose copy", {} };
    ASSERT_TRUE(f.g.add_profile(copy));
    EXPECT_EQ(duplicate_name(f.g, "loose"), "loose copy 2");
}

TEST(ProblemFix, NamesAnUnnamedExternalAfterItsNodeAndUndoes)
{
    Fixture f;
    Diagnostic d;
    d.kind      = Diagnostic::Kind::UnnamedExternal;
    d.node_id   = f.sink;
    d.attr_name = "value";
    auto fix = fix_for(d, f.g, f.reg);
    ASSERT_TRUE(fix.has_value());
    EXPECT_EQ(fix->label, "Use name 'sink'");

    CommandStack stack;
    stack.push(std::move(fix->command), f.g);
    EXPECT_EQ(f.sink_name(), "sink");
    EXPECT_FALSE(fix_for(d, f.g, f.reg).has_value());
    stack.undo(f.g);
    EXPECT_EQ(f.sink_name(), "");
}

TEST(ProblemFix, ExternalNameFallsBackWhenTaken)
{
    Fixture f;
    NodeId const other = f.g.add_node(*f.reg.find("external_output<float>"), "other", "", Point{});
    ASSERT_TRUE(f.g.set_attr_value(other, "value", "sink"));
    Diagnostic d;
    d.kind      = Diagnostic::Kind::UnnamedExternal;
    d.node_id   = f.sink;
    d.attr_name = "value";
    auto fix = fix_for(d, f.g, f.reg);
    ASSERT_TRUE(fix.has_value());
    EXPECT_EQ(fix->label, "Use name 'sink_value'");
}

TEST(ProblemFix, StageOnlyWhenThereIsOne)
{
    Fixture f;
    Diagnostic d;
    d.kind    = Diagnostic::Kind::NodeWithoutStage;
    d.node_id = f.gain;
    ASSERT_TRUE(f.g.add_stage(Stage{ "control", 0xFFFFFFFFu }));
    auto fix = fix_for(d, f.g, f.reg);
    ASSERT_TRUE(fix.has_value());
    EXPECT_EQ(fix->label, "Put on stage 'control'");
    ASSERT_TRUE(f.g.add_stage(Stage{ "sample", 0xFFFFFFFFu }));
    EXPECT_FALSE(fix_for(d, f.g, f.reg).has_value());
}

TEST(ProblemFix, MissingModeGetsTheFirstMode)
{
    Fixture f;
    ASSERT_TRUE(f.g.set_node_mode("loose", f.gain, ""));
    Diagnostic d;
    d.kind    = Diagnostic::Kind::MissingMode;
    d.node_id = f.gain;
    auto fix = fix_for(d, f.g, f.reg);
    ASSERT_TRUE(fix.has_value());
    EXPECT_EQ(fix->label, "Use mode 'tight' in profile 'loose'");
    CommandStack stack;
    stack.push(std::move(fix->command), f.g);
    EXPECT_EQ(mode_in(f.profile("loose"), f.gain), "tight");
}

TEST(ProblemFix, NoGuessForAnUnwiredInput)
{
    Fixture f;
    Diagnostic d;
    d.kind      = Diagnostic::Kind::UnwiredInput;
    d.node_id   = f.sink;
    d.attr_name = "in";
    EXPECT_FALSE(fix_for(d, f.g, f.reg).has_value());
}
