#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "piper/app/problem_fix.h"
#include "piper/app/profile_summary.h"
#include "piper/builtin_nodes.h"
#include "piper/command_stack.h"
#include "piper/graph.h"
#include "piper/modes.h"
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
        LiveTimeline timeline{ 1 };

        Fixture()
        {
            register_builtin_nodes(reg);
            gain   = g.add_node(*reg.find("constant<float>"), "gain", "", Point{});
            source = g.add_node(*reg.find("constant<float>"), "source", "", Point{});
            sink   = g.add_node(*reg.find("external_output<float>"), "sink", "", Point{});
            EXPECT_FALSE(g.set_node_modes(gain, { "tight", "loose" }));
            EXPECT_FALSE(g.set_mode_overload(gain, "value", "tight", "2"));
            EXPECT_FALSE(g.set_node_mode("default", gain, "tight"));

            Profile loose = g.profiles().front();
            loose.name = "loose";
            loose.per_node[gain] = "loose";
            EXPECT_FALSE(g.add_profile(loose));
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
    ASSERT_FALSE(f.g.set_node_mode("loose", f.gain, "tight"));
    ASSERT_FALSE(f.g.set_node_mode("loose", f.source, "disable"));
    Profile const& base  = f.profile("default");
    Profile const& loose = f.profile("loose");
    EXPECT_EQ(profile_summary(f.g, f.reg, loose, base), "loose — disables source");
    EXPECT_EQ(profile_changes(f.g, f.reg, loose, base), std::vector<NodeId>{ f.source });
}

TEST(ProfileSummary, ModesThenDisables)
{
    Fixture f;
    ASSERT_FALSE(f.g.set_node_mode("loose", f.source, "disable"));
    ASSERT_FALSE(f.g.set_node_mode("loose", f.sink, "disable"));
    ASSERT_FALSE(f.g.set_node_mode("default", f.sink, "disable"));
    Profile const& base  = f.profile("default");
    Profile const& loose = f.profile("loose");
    EXPECT_EQ(profile_summary(f.g, f.reg, loose, base), "loose — gain: loose (value = 0.0); disables source, sink");
    EXPECT_EQ(profile_summary(f.g, f.reg, base, base), "default — gain: tight (value = 2); disables sink");
}

TEST(ProfileSummary, SameModesAsTheDefault)
{
    Fixture f;
    ASSERT_FALSE(f.g.set_node_mode("loose", f.gain, "tight"));
    EXPECT_EQ(profile_summary(f.g, f.reg, f.profile("loose"), f.profile("default")),
              "loose — same modes as ★ default");
}

TEST(ProfileSummary, DuplicateNameIsUnused)
{
    Fixture f;
    EXPECT_EQ(duplicate_name(f.g, "loose"), "loose copy");
    Profile copy{ "loose copy", {} };
    ASSERT_FALSE(f.g.add_profile(copy));
    EXPECT_EQ(duplicate_name(f.g, "loose"), "loose copy 2");
}

TEST(ProblemFix, NamesAnUnnamedExternalAfterItsNodeAndUndoes)
{
    Fixture f;
    Diagnostic d;
    d.kind      = Diagnostic::Kind::UnnamedExternal;
    d.node_id   = f.sink;
    d.attr_name = "value";
    auto fix = fix_for(d, f.g, f.reg, f.timeline);
    ASSERT_TRUE(fix.available());
    EXPECT_EQ(fix.label, "Use name 'sink'");

    CommandStack stack;
    stack.push(fix.make(), f.g);
    EXPECT_EQ(f.sink_name(), "sink");
    stack.undo(f.g);
    EXPECT_EQ(f.sink_name(), "");
}

TEST(ProblemFix, ExternalNameFallsBackWhenTaken)
{
    Fixture f;
    NodeId const other = f.g.add_node(*f.reg.find("external_output<float>"), "other", "", Point{});
    ASSERT_FALSE(f.g.set_attr_value(other, "value", "sink"));
    Diagnostic d;
    d.kind      = Diagnostic::Kind::UnnamedExternal;
    d.node_id   = f.sink;
    d.attr_name = "value";
    auto fix = fix_for(d, f.g, f.reg, f.timeline);
    ASSERT_TRUE(fix.available());
    EXPECT_EQ(fix.label, "Use name 'sink_value'");

    NodeId const third = f.g.add_node(*f.reg.find("external_output<float>"), "third", "", Point{});
    ASSERT_FALSE(f.g.set_attr_value(third, "value", "sink_value"));
    fix = fix_for(d, f.g, f.reg, f.timeline);
    EXPECT_FALSE(fix.available());
    EXPECT_EQ(fix.blocker, "Name sink.value in the Inspector: 'sink' and 'sink_value' are taken");
}

TEST(ProblemFix, StageOnlyWhenThereIsOne)
{
    Fixture f;
    Diagnostic d;
    d.kind    = Diagnostic::Kind::NodeWithoutStage;
    d.node_id = f.gain;
    ASSERT_FALSE(f.g.add_stage(Stage{ "control", 0xFFFFFFFFu }));
    auto fix = fix_for(d, f.g, f.reg, f.timeline);
    ASSERT_TRUE(fix.available());
    EXPECT_EQ(fix.label, "Put on stage 'control'");
    ASSERT_FALSE(f.g.add_stage(Stage{ "sample", 0xFFFFFFFFu }));
    fix = fix_for(d, f.g, f.reg, f.timeline);
    EXPECT_FALSE(fix.available());
    EXPECT_EQ(fix.blocker, "Choose a stage for 'gain' in the Inspector");
}

TEST(ProblemFix, MissingModeGetsTheFirstMode)
{
    Fixture f;
    ASSERT_FALSE(f.g.set_node_mode("loose", f.gain, ""));
    Diagnostic d;
    d.kind    = Diagnostic::Kind::MissingMode;
    d.node_id = f.gain;
    auto fix = fix_for(d, f.g, f.reg, f.timeline);
    ASSERT_TRUE(fix.available());
    EXPECT_EQ(fix.label, "Use mode 'tight' in profile 'loose'");
    CommandStack stack;
    stack.push(fix.make(), f.g);
    EXPECT_EQ(mode_in(f.profile("loose"), f.gain), "tight");
}

TEST(ProblemFix, MissingModesInTwoProfilesKeepTheirOwnKeys)
{
    Fixture f;
    ASSERT_FALSE(f.g.set_node_mode("default", f.gain, ""));
    ASSERT_FALSE(f.g.set_node_mode("loose", f.gain, ""));
    std::vector<Diagnostic> missing;
    for (Diagnostic const& d : check_profile_modes(f.g, f.reg))
    {
        if (d.node_id == f.gain)
        {
            missing.push_back(d);
        }
    }
    ASSERT_EQ(missing.size(), 2u);
    EXPECT_NE(problem_key(missing[0]), problem_key(missing[1]));

    auto fix = fix_for(missing[0], f.g, f.reg, f.timeline);
    ASSERT_TRUE(fix.available());
    EXPECT_EQ(fix.label, "Use mode 'tight' in 2 profiles");
    CommandStack stack;
    stack.push(fix.make(), f.g);
    EXPECT_EQ(mode_in(f.profile("default"), f.gain), "tight");
    EXPECT_EQ(mode_in(f.profile("loose"), f.gain), "tight");
    stack.undo(f.g);
    EXPECT_EQ(mode_in(f.profile("default"), f.gain), "");
    EXPECT_EQ(mode_in(f.profile("loose"), f.gain), "");
}

TEST(ProblemFix, UnwiredInputSaysWhatToDo)
{
    Fixture f;
    Diagnostic d;
    d.kind      = Diagnostic::Kind::UnwiredInput;
    d.node_id   = f.sink;
    d.attr_name = "in";
    ProblemFix const fix = fix_for(d, f.g, f.reg, f.timeline);
    EXPECT_FALSE(fix.available());
    EXPECT_EQ(fix.make, nullptr);
    EXPECT_EQ(fix.blocker, "Choose a source for sink.in: connect a wire");
}

TEST(ProblemList, SortsBySeverityThenNode)
{
    Fixture f;
    Diagnostic unwired;
    unwired.kind    = Diagnostic::Kind::UnwiredInput;
    unwired.node_id = f.sink;
    Diagnostic no_stage;
    no_stage.kind    = Diagnostic::Kind::NodeWithoutStage;
    no_stage.node_id = f.sink;
    Diagnostic repaired;
    repaired.kind    = Diagnostic::Kind::LabelClusterRepaired;
    repaired.node_id = f.gain;
    Diagnostic unknown_stage;
    unknown_stage.kind    = Diagnostic::Kind::UnknownStageReference;
    unknown_stage.node_id = f.sink;
    Diagnostic schema;
    schema.kind = Diagnostic::Kind::SchemaError;

    ProblemList problems;
    problems.assign({ no_stage, unwired, schema, repaired, unknown_stage });
    ASSERT_EQ(problems.all().size(), 5u);
    EXPECT_EQ(problems.all().front().kind, Diagnostic::Kind::SchemaError);
    EXPECT_EQ(problems.of(Diagnostic::Severity::Error).size(), 3u);
    EXPECT_EQ(problems.of(Diagnostic::Severity::Info).size(), 1u);

    auto const errors = problems.of(Diagnostic::Severity::Error, f.sink);
    ASSERT_EQ(errors.size(), 2u);
    EXPECT_EQ(errors[0].kind, Diagnostic::Kind::UnwiredInput);
    EXPECT_EQ(errors[1].kind, Diagnostic::Kind::UnknownStageReference);
    auto const warnings = problems.of(Diagnostic::Severity::Warning, f.sink);
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_EQ(warnings[0].kind, Diagnostic::Kind::NodeWithoutStage);
    EXPECT_TRUE(problems.of(Diagnostic::Severity::Error, f.gain).empty());
}

TEST(Timestep, WarnsWhenDtIsNotThePeriodAndFixesIt)
{
    Fixture f;
    ASSERT_FALSE(f.g.add_stage(Stage{ "control", 0xFFFFFFFFu }));
    ASSERT_FALSE(f.g.add_stage(Stage{ "slow", 0xFFFFFFFFu }));
    NodeId const sine = f.g.add_node(*f.reg.find("sin_wave<double>"), "sine", "slow", Point{});
    ASSERT_FALSE(f.g.set_node_mode("default", sine, "enable"));
    auto const check = [&]
    {
        std::vector<Diagnostic> found;
        check_timestep(*f.g.find_node(sine), f.g, "default", f.timeline, found);
        return found;
    };
    EXPECT_TRUE(check().empty());

    f.timeline.set_timing("slow", StageTiming{ 20, 3 });
    std::vector<Diagnostic> const problems = check();
    ASSERT_EQ(problems.size(), 1u);
    Diagnostic const& problem = problems.front();
    EXPECT_EQ(problem.message, "'sine' runs every 20 ms but its dt is 1 ms");
    EXPECT_EQ(problem.severity(), Diagnostic::Severity::Warning);
    EXPECT_EQ(problem.attr_name, "dt");

    CommandStack stack;
    ProblemFix const fix = fix_for(problem, f.g, f.reg, f.timeline);
    EXPECT_EQ(fix.label, "Set dt to 0.02");
    stack.push(fix.make(), f.g);
    EXPECT_TRUE(check().empty());

    // Runs on both stages: 1 + 1/20 runs per base tick.
    ASSERT_FALSE(f.g.set_attr_stages(sine, "out", { "control", "slow" }));
    ASSERT_EQ(check().size(), 1u);
    EXPECT_EQ(check().front().message, "'sine' runs every 0.9524 ms but its dt is 20 ms");
    stack.push(fix_for(check().front(), f.g, f.reg, f.timeline).make(), f.g);
    EXPECT_TRUE(check().empty());
}

TEST(Timestep, FollowsTheModeAndIgnoresAnUnusedDt)
{
    Fixture f;
    ASSERT_FALSE(f.g.add_stage(Stage{ "control", 0xFFFFFFFFu }));
    NodeId const sine = f.g.add_node(*f.reg.find("sin_wave<float>"), "sine", "control", Point{});
    ASSERT_FALSE(f.g.set_node_modes(sine, { "fast" }));
    ASSERT_FALSE(f.g.set_mode_overload(sine, "dt", "fast", "0.5"));
    ASSERT_FALSE(f.g.set_node_mode("default", sine, "fast"));
    auto const check = [&]
    {
        std::vector<Diagnostic> found;
        check_timestep(*f.g.find_node(sine), f.g, "default", f.timeline, found);
        return found;
    };
    ASSERT_EQ(check().size(), 1u);
    ProblemFix const fix = fix_for(check().front(), f.g, f.reg, f.timeline);
    EXPECT_EQ(fix.label, "Set dt to 0.001 in mode 'fast'");

    ASSERT_FALSE(f.g.set_node_mode("default", sine, "disable"));
    EXPECT_TRUE(check().empty());
    ASSERT_FALSE(f.g.set_node_mode("default", sine, "fast"));
    ASSERT_FALSE(f.g.set_node_stage(sine, ""));
    EXPECT_TRUE(check().empty());
    ASSERT_FALSE(f.g.set_node_stage(sine, "control"));
    ASSERT_TRUE(f.g.add_link(PinRef{ f.source, "value" }, PinRef{ sine, "dt_in" }, "float"));
    EXPECT_TRUE(check().empty());

    CommandStack stack;
    f.g.remove_link(f.g.links().back().id);
    stack.push(fix.make(), f.g);
    EXPECT_TRUE(check().empty());
    EXPECT_EQ(f.g.find_node(sine)->find_attr("dt")->value, "0.001");
}
