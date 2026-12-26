#include "window_test.h"

#include <memory>
#include <string>

#include <imgui_internal.h>

#include "piper/commands.h"

using namespace piper;
using namespace piper::studio;

namespace piper::studio
{
    // The stage editor of the Run workspace, on three stages.
    struct StageEditor : MainWindowTest
    {
        ImGuiWindow* side{nullptr};

        void SetUp() override
        {
            MainWindowTest::SetUp();
            for (char const* name : { "a", "b", "c" })
            {
                Stage stage;
                stage.name  = name;
                stage.color = rgba::from_components(0x20, 0x40, 0x60, 0x80);
                doc().edit(std::make_unique<AddStageCommand>(stage));
            }
            key(ImGuiKey_F2);
            side = find_pane("side_pane");
            side->StateStorage.SetInt(side->GetID("Edit stages"), 1);
            frames(2);
        }

        std::string order()
        {
            std::string names;
            for (Stage const& stage : doc().graph.stages())
            {
                names += stage.name;
            }
            return names;
        }

        ImGuiID item(char const* stage, char const* widget) { return ImHashStr(widget, 0, side->GetID(stage)); }

        void press_button(char const* stage, char const* button)
        {
            ImGui::ActivateItemByID(item(stage, button));
            frames(3);
        }

        // On the name of the stage, at the end of its row.
        ImVec2 on_name(char const* stage)
        {
            float const x = side->Pos.x + side->Size.x - 60.0f;
            for (float y = side->Pos.y; y < side->Pos.y + side->Size.y; y += 2.0f)
            {
                move(ImVec2{ x, y });
                if (ImGui::GetCurrentContext()->HoveredIdPreviousFrame == item(stage, stage))
                {
                    return ImVec2{ x, y + 4.0f };
                }
            }
            ADD_FAILURE() << "no stage " << stage;
            return {};
        }

        void drag(ImVec2 from, ImVec2 to)
        {
            move(from);
            press(true);
            move(ImVec2{ from.x + 20.0f, from.y });
            move(to);
            press(false);
        }
    };
}

TEST_F(StageEditor, ThePickedColourKeepsItsAlpha)
{
    ImGui::ActivateItemByID(ImHashStr("##ColorButton", 0, item("a", "##color")));
    frames(4);
    ImGuiWindow const* picker = find_pane("Popup");
    ASSERT_NE(picker, nullptr);
    std::size_t const before = undo_size();
    rgba const        was    = doc().graph.stages()[0].color;
    click(ImVec2{ picker->Pos.x + 60.0f, picker->Pos.y + 60.0f });
    rgba const picked = doc().graph.stages()[0].color;
    EXPECT_NE(picked.with_alpha(0), was.with_alpha(0));
    EXPECT_EQ(picked.a(), was.a());
    EXPECT_EQ(undo_size(), before + 1);
}

TEST_F(StageEditor, TheButtonsReorderAndRemoveStages)
{
    std::size_t const before = undo_size();
    press_button("a", "##up");
    press_button("c", "##down");
    EXPECT_EQ(order(), "abc");
    EXPECT_EQ(undo_size(), before);
    press_button("c", "##up");
    EXPECT_EQ(order(), "acb");
    press_button("a", "##down");
    EXPECT_EQ(order(), "cab");
    press_button("a", "x");
    EXPECT_EQ(order(), "cb");
    EXPECT_EQ(undo_size(), before + 3);
}

TEST_F(StageEditor, DraggingANameMovesItsStage)
{
    drag(on_name("a"), on_name("c"));
    EXPECT_EQ(order(), "bca");
    drag(on_name("c"), on_name("b"));
    EXPECT_EQ(order(), "cba");
}

TEST_F(StageEditor, DroppingBelowTheLastRowMovesToTheEnd)
{
    // Down to the first row of pixels out of the last name.
    ImVec2 below = on_name("c");
    while (ImGui::GetCurrentContext()->HoveredIdPreviousFrame == item("c", "c"))
    {
        below.y += 1.0f;
        move(below);
    }
    ImVec2 const a = on_name("a");
    for (float y = 0.0f; y < 12.0f and order() == "abc"; y += 2.0f)
    {
        drag(a, ImVec2{ below.x, below.y + y });
    }
    EXPECT_EQ(order(), "bca");
}
