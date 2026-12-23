#include "window_test.h"

#include <memory>
#include <string>

#include <imgui_internal.h>

#include "piper/commands.h"

using namespace piper;
using namespace piper::studio;

TEST_F(MainWindowTest, NoteIsKeptWhenAnotherNodeIsClicked)
{
    NodeId const one = add_node("sin_wave<float>", "one", Point{ 0.0f, 0.0f });
    NodeId const two = add_node("sin_wave<float>", "two", Point{ 300.0f, 0.0f });
    frames(2);
    click(on_node(one));
    ASSERT_TRUE(focus_note());
    std::size_t const before = undo_size();
    type("first");
    type(" note");
    click(on_node(two));

    EXPECT_EQ(doc().graph.find_node(one)->note, "first note");
    EXPECT_EQ(doc().graph.find_node(two)->note, "");
    EXPECT_EQ(undo_size(), before + 1);
    doc().command_stack.undo(doc().graph);
    EXPECT_EQ(doc().graph.find_node(one)->note, "");
}

TEST_F(MainWindowTest, NoteIsKeptWhenEmptyCanvasIsClicked)
{
    NodeId const one = add_node("sin_wave<float>", "one", Point{ 0.0f, 0.0f });
    frames(2);
    click(on_node(one));
    ASSERT_TRUE(focus_note());
    type("kept");
    click(on_empty_canvas());
    EXPECT_TRUE(doc().editor.selection_ids().empty());
    EXPECT_EQ(doc().graph.find_node(one)->note, "kept");
}

TEST_F(MainWindowTest, NoteStaysInItsTab)
{
    NodeId const a = add_node("sin_wave<float>", "a", Point{ 0.0f, 0.0f });
    doc().edit(std::make_unique<SetNodeNoteCommand>(a, "A"));
    select({ a });
    Document& first = doc();

    key(ImGuiMod_Ctrl | ImGuiKey_T);
    Document& second = doc();
    ASSERT_NE(&first, &second);
    NodeId const b = add_node("sin_wave<float>", "b", Point{ 0.0f, 0.0f });
    ASSERT_EQ(a, b);
    doc().edit(std::make_unique<SetNodeNoteCommand>(b, "B"));
    select({ b });

    key(ImGuiMod_Ctrl | ImGuiKey_Tab);
    ASSERT_EQ(&doc(), &first);
    ASSERT_TRUE(focus_note());
    key(ImGuiKey_End);
    type("1");
    key(ImGuiMod_Ctrl | ImGuiKey_Tab);
    ASSERT_EQ(&doc(), &second);
    EXPECT_EQ(first.graph.find_node(a)->note, "A1");
    EXPECT_EQ(second.graph.find_node(b)->note, "B");

    ASSERT_TRUE(focus_note());
    key(ImGuiKey_End);
    type("2");
    click(on_empty_canvas());
    EXPECT_EQ(first.graph.find_node(a)->note, "A1");
    EXPECT_EQ(second.graph.find_node(b)->note, "B2");
}

TEST_F(MainWindowTest, EnterInAnUnchangedFieldKeepsLongText)
{
    NodeId const id = add_node("external_output<float>", std::string(200, 'n'), Point{ 0.0f, 0.0f });
    doc().edit(std::make_unique<SetAttributeValueCommand>(id, "value", std::string(300, 'v')));
    doc().edit(std::make_unique<SetNodeNoteCommand>(id, std::string(2000, 'o')));
    select({ id });
    std::size_t const before = undo_size();

    for (char const* start : { "nn", "vv" })
    {
        ASSERT_TRUE(focus_field(start));
        key(ImGuiKey_Enter);
    }
    EXPECT_EQ(doc().graph.find_node(id)->name.size(), 200u);
    EXPECT_EQ(doc().graph.find_node(id)->find_attr("value")->value.size(), 300u);
    EXPECT_EQ(undo_size(), before);

    ASSERT_TRUE(focus_note());
    type("+");
    click(on_empty_canvas());
    EXPECT_EQ(doc().graph.find_node(id)->note.size(), 2001u);
}

TEST_F(MainWindowTest, EnterInAnUnchangedMemberKeepsLongText)
{
    NodeId const id = add_node("constant<float>", "c", Point{ 0.0f, 0.0f });
    doc().edit(std::make_unique<SetAttributeValueCommand>(id, "value", std::string(300, 'v')));
    select({ id });
    ASSERT_TRUE(focus_field("vv"));
    key(ImGuiKey_Enter);
    EXPECT_EQ(doc().graph.find_node(id)->find_attr("value")->value.size(), 300u);
}

TEST_F(MainWindowTest, LabelColourDragIsOneUndoStep)
{
    LabelId const id = add_label(LabelKind::In, "net", Point{ 0.0f, 0.0f });
    select({ id });
    rgba const original = doc().graph.find_label(id)->color;
    std::size_t const before = undo_size();
    ImGuiWindow const* pane = find_pane("inspector_pane");
    for (float y = 70.0f; y < 200.0f and undo_size() == before; y += 7.0f)
    {
        ImVec2 const from{ pane->Pos.x + 40.0f, pane->Pos.y + y };
        move(from);
        press(true);
        for (int i = 1; i <= 20; ++i)
        {
            move(ImVec2{ from.x + 3.0f * float(i), from.y });
        }
        press(false);
    }
    EXPECT_EQ(undo_size(), before + 1);
    EXPECT_NE(doc().graph.find_label(id)->color, original);
    doc().command_stack.undo(doc().graph);
    EXPECT_EQ(doc().graph.find_label(id)->color, original);
}

TEST_F(MainWindowTest, LeavingRunDuringAStageColourDragEndsItsUndoStep)
{
    Stage stage;
    stage.name = "fast";
    doc().edit(std::make_unique<AddStageCommand>(stage));
    key(ImGuiKey_F2);
    ImGuiWindow* side = find_pane("side_pane");
    side->StateStorage.SetInt(side->GetID("Edit stages"), 1);
    frames(2);
    ImGui::ActivateItemByID(ImHashStr("##ColorButton", 0, ImHashStr("##color", 0, side->GetID("fast"))));
    frames(4);
    ImGuiWindow const* picker = find_pane("Popup");
    ASSERT_NE(picker, nullptr);

    std::size_t const before = undo_size();
    move(ImVec2{ picker->Pos.x + 60.0f, picker->Pos.y + 60.0f });
    press(true);
    move(ImVec2{ picker->Pos.x + 90.0f, picker->Pos.y + 80.0f });
    ASSERT_TRUE(doc().command_stack.group_open());
    key(ImGuiKey_F1);
    press(false);
    EXPECT_FALSE(doc().command_stack.group_open());
    EXPECT_EQ(undo_size(), before + 1);
    add_node("sin_wave<float>", "later", Point{ 0.0f, 0.0f });
    EXPECT_EQ(undo_size(), before + 2);
}
