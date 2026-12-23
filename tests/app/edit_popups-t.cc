#include "window_test.h"

#include <memory>
#include <string>

#include <imgui_internal.h>

#include "piper/commands.h"

using namespace piper;
using namespace piper::studio;

namespace piper::studio
{
    struct EditPopup : MainWindowTest
    {
        AnnotationId annotation{invalid_annotation_id};

        Annotation const& note() { return *doc().graph.find_annotation(annotation); }

        void add_annotation()
        {
            Annotation added;
            added.pos  = Point{ 40.0f, 40.0f };
            added.size = Point{ 200.0f, 100.0f };
            added.text = "old";
            doc().edit(std::make_unique<AddAnnotationCommand>(added));
            annotation = doc().graph.annotations().back().id;
            frames(2);
        }

        void open_annotation()
        {
            double_click(doc().editor.canvas_to_screen(ImVec2{ 100.0f, 100.0f }));
            ASSERT_NE(find_pane("Popup"), nullptr);
        }

        // Drags the first field of a row of the popup, counted from the last one.
        void drag_row(int row, float distance)
        {
            ImGuiWindow const* popup = find_pane("Popup");
            float const bottom = popup->Pos.y + popup->Size.y - ImGui::GetStyle().WindowPadding.y;
            ImVec2 const from{ popup->Pos.x + 100.0f,
                               bottom - 0.5f * ImGui::GetFrameHeight() - float(row) * ImGui::GetFrameHeightWithSpacing() };
            move(from);
            press(true);
            for (int i = 1; i <= 10; ++i)
            {
                move(ImVec2{ from.x + 0.1f * float(i) * distance, from.y });
            }
            press(false);
        }
    };
}

TEST_F(EditPopup, EveryEditOfAnAnnotationIsOneUndoStep)
{
    add_annotation();
    Annotation const  before = note();
    std::size_t const steps  = undo_size();
    open_annotation();
    type("new");
    drag_row(0, 60.0f);
    drag_row(1, 30.0f);
    drag_row(2, 40.0f);
    EXPECT_EQ(note().text, "newold");
    EXPECT_FLOAT_EQ(note().size.y, before.size.y);
    EXPECT_GT(note().size.x, before.size.x + 20.0f);
    EXPECT_FLOAT_EQ(note().pos.y, before.pos.y);
    EXPECT_GT(note().pos.x, before.pos.x + 10.0f);
    EXPECT_NE(note().color, before.color);
    EXPECT_EQ(note().color.a(), before.color.a());
    ASSERT_NE(find_pane("Popup"), nullptr);
    key(ImGuiKey_Escape);
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_FALSE(doc().command_stack.group_open());
    EXPECT_EQ(note().text, "newold");
    EXPECT_EQ(undo_size(), steps + 1);

    doc().command_stack.undo(doc().graph);
    EXPECT_EQ(note().text, before.text);
    EXPECT_EQ(note().size, before.size);
    EXPECT_EQ(note().pos, before.pos);
    EXPECT_EQ(note().color, before.color);
}

TEST_F(EditPopup, ClosingAnUnchangedPopupAddsNoUndoStep)
{
    add_annotation();
    NodeId const  node  = add_node("sin_wave<float>", "one", Point{ 300.0f, 0.0f });
    LabelId const label = add_label(LabelKind::In, "net", Point{ 300.0f, 200.0f });
    frames(2);
    std::size_t const steps = undo_size();
    open_annotation();
    key(ImGuiKey_Escape);
    for (NodeId const id : { node, NodeId(label) })
    {
        for (ImGuiKey const close : { ImGuiKey_Enter, ImGuiKey_Escape })
        {
            double_click(on_node(id));
            ASSERT_NE(find_pane("Popup"), nullptr);
            key(close);
            EXPECT_EQ(find_pane("Popup"), nullptr);
        }
    }
    EXPECT_EQ(undo_size(), steps);
    EXPECT_FALSE(doc().command_stack.group_open());
}

TEST_F(EditPopup, EnterCommitsANodeName)
{
    NodeId const id = add_node("sin_wave<float>", "one", Point{ 0.0f, 0.0f });
    frames(2);
    std::size_t const steps = undo_size();
    double_click(on_node(id));
    type("two");
    EXPECT_EQ(doc().graph.find_node(id)->name, "one");
    key(ImGuiKey_Enter);
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_EQ(doc().graph.find_node(id)->name, "two");
    EXPECT_EQ(undo_size(), steps + 1);
}

TEST_F(EditPopup, EscapeDropsALabelNameAndKeepsItsColour)
{
    LabelId const id = add_label(LabelKind::In, "net", Point{ 0.0f, 0.0f });
    frames(2);
    rgba const        before = doc().graph.find_label(id)->color;
    std::size_t const steps  = undo_size();
    double_click(on_node(id));
    type("dropped");
    drag_row(0, 60.0f);
    ASSERT_NE(find_pane("Popup"), nullptr);
    rgba const picked = doc().graph.find_label(id)->color;
    EXPECT_NE(picked, before);
    key(ImGuiKey_Escape);
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_EQ(doc().graph.find_label(id)->name, "net");
    EXPECT_EQ(doc().graph.find_label(id)->color, picked);
    EXPECT_EQ(undo_size(), steps + 1);
}

TEST_F(EditPopup, SwitchingTabsKeepsTheTypedText)
{
    add_annotation();
    NodeId const  node  = add_node("sin_wave<float>", "one", Point{ 300.0f, 0.0f });
    LabelId const label = add_label(LabelKind::In, "net", Point{ 300.0f, 200.0f });
    Document& first = doc();
    key(ImGuiMod_Ctrl | ImGuiKey_T);
    NodeId const other = add_node("sin_wave<float>", "other", Point{ 0.0f, 0.0f });
    key(ImGuiMod_Ctrl | ImGuiKey_Tab);
    ASSERT_EQ(&doc(), &first);
    std::size_t const steps = undo_size();
    ImVec2 const at[] = { doc().editor.canvas_to_screen(ImVec2{ 100.0f, 100.0f }), on_node(node), on_node(label) };
    for (ImVec2 const& item : at)
    {
        double_click(item);
        type("new");
        ASSERT_NE(find_pane("Popup"), nullptr);
        key(ImGuiMod_Ctrl | ImGuiKey_Tab);
        ASSERT_NE(&doc(), &first);
        EXPECT_EQ(find_pane("Popup"), nullptr);
        EXPECT_FALSE(first.command_stack.group_open());
        click(on_node(other));
        EXPECT_EQ(doc().editor.selection_ids().size(), 1u);
        key(ImGuiMod_Ctrl | ImGuiKey_Tab);
        ASSERT_EQ(&doc(), &first);
        EXPECT_EQ(find_pane("Popup"), nullptr);
    }
    EXPECT_EQ(note().text, "newold");
    EXPECT_EQ(first.graph.find_node(node)->name, "new");
    EXPECT_EQ(first.graph.find_label(label)->name, "new");
    EXPECT_EQ(undo_size(), steps + 3);
}

TEST_F(EditPopup, DraggingAnAnnotationIsOneUndoStep)
{
    add_annotation();
    std::size_t const steps = undo_size();
    ImVec2 const      from  = doc().editor.canvas_to_screen(ImVec2{ 100.0f, 100.0f });
    move(from);
    press(true);
    move(ImVec2{ from.x + 20.0f, from.y });
    move(ImVec2{ from.x + 50.0f, from.y + 30.0f });
    EXPECT_EQ(note().pos, (Point{ 90.0f, 70.0f }));
    press(false);
    EXPECT_EQ(note().pos, (Point{ 90.0f, 70.0f }));
    EXPECT_EQ(undo_size(), steps + 1);
    doc().command_stack.undo(doc().graph);
    EXPECT_EQ(note().pos, (Point{ 40.0f, 40.0f }));
}
