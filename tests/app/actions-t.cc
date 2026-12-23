#include <gtest/gtest.h>

#include <vector>

#include "piper/app/actions.h"

using piper::studio::Action;

namespace piper_app_test
{
    std::vector<Action> sample_actions()
    {
        std::vector<Action> actions(4);
        actions[0].id = "workspace.run";
        actions[0].group = "workspace";
        actions[0].label = "Run workspace";
        actions[1].id = "probe.pid.out";
        actions[1].group = "probe";
        actions[1].label = "Probe pid.out";
        actions[2].id = "probe.plant.out";
        actions[2].group = "probe";
        actions[2].label = "Probe plant.out";
        actions[3].id = "goto.pid";
        actions[3].group = "go to";
        actions[3].label = "pid  (pid<float>)";
        return actions;
    }

    TEST(Actions, EmptyQueryKeepsEverythingInOrder)
    {
        std::vector<Action> const actions = sample_actions();
        EXPECT_EQ(piper::studio::filter_actions(actions, ""), (std::vector<std::size_t>{ 0, 1, 2, 3 }));
        EXPECT_EQ(piper::studio::filter_actions(actions, "   "), (std::vector<std::size_t>{ 0, 1, 2, 3 }));
    }

    TEST(Actions, EveryWordMustMatchGroupOrLabel)
    {
        std::vector<Action> const actions = sample_actions();
        EXPECT_EQ(piper::studio::filter_actions(actions, "PROBE"), (std::vector<std::size_t>{ 1, 2 }));
        EXPECT_EQ(piper::studio::filter_actions(actions, "probe pid"), (std::vector<std::size_t>{ 1 }));
        EXPECT_EQ(piper::studio::filter_actions(actions, "pid"), (std::vector<std::size_t>{ 1, 3 }));
        EXPECT_EQ(piper::studio::filter_actions(actions, "go pid"), (std::vector<std::size_t>{ 3 }));
        EXPECT_TRUE(piper::studio::filter_actions(actions, "nothing").empty());
    }

    TEST(Actions, ChordsReadAsTheyAreTyped)
    {
        EXPECT_EQ(piper::studio::chord_text(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z), "Ctrl+Shift+Z");
        EXPECT_EQ(piper::studio::chord_text(ImGuiMod_Alt | ImGuiKey_LeftArrow), "Alt+Left");
        EXPECT_EQ(piper::studio::chord_text(ImGuiKey_F1), "F1");
        EXPECT_EQ(piper::studio::chord_text(0), "");
    }

    TEST(Actions, FindById)
    {
        std::vector<Action> const actions = sample_actions();
        ASSERT_NE(piper::studio::find_action(actions, "goto.pid"), nullptr);
        EXPECT_EQ(piper::studio::find_action(actions, "goto.pid")->group, "go to");
        EXPECT_EQ(piper::studio::find_action(actions, "missing"), nullptr);
    }
}
