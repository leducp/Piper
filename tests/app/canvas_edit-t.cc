#include "window_test.h"

#include <fstream>
#include <memory>
#include <string>

#include <imgui_internal.h>

#include "piper/app/bundled_theme.h"
#include "piper/app/settings.h"
#include "piper/commands.h"

using namespace piper;
using namespace piper::studio;

TEST_F(MainWindowTest, ClickOutsideCommitsANodeName)
{
    NodeId const id = add_node("sin_wave<float>", "one", Point{ 0.0f, 0.0f });
    frames(2);
    double_click(on_node(id));
    type("renamed");
    ASSERT_NE(find_pane("Popup"), nullptr);
    click(on_empty_canvas());
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_EQ(doc().popup.editing, PopupState::Item::none);
    EXPECT_EQ(doc().graph.find_node(id)->name, "renamed");

    double_click(on_node(id));
    type("dropped");
    key(ImGuiKey_Escape);
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_EQ(doc().graph.find_node(id)->name, "renamed");
}

TEST_F(MainWindowTest, ClickOutsideCommitsALabelName)
{
    LabelId const id = add_label(LabelKind::In, "net", Point{ 0.0f, 0.0f });
    frames(2);
    double_click(on_node(id));
    type("renamed");
    ASSERT_NE(find_pane("Popup"), nullptr);
    click(on_empty_canvas());
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_EQ(doc().graph.find_label(id)->name, "renamed");
    EXPECT_FALSE(doc().command_stack.group_open());
}

TEST_F(MainWindowTest, ClickOutsideCommitsAnAnnotation)
{
    Annotation note;
    note.pos  = Point{ 40.0f, 40.0f };
    note.size = Point{ 200.0f, 100.0f };
    doc().edit(std::make_unique<AddAnnotationCommand>(note));
    frames(2);
    std::size_t const before = undo_size();
    double_click(doc().editor.canvas_to_screen(ImVec2{ 100.0f, 100.0f }));
    type("text");
    ASSERT_NE(find_pane("Popup"), nullptr);
    click(on_empty_canvas());
    EXPECT_EQ(find_pane("Popup"), nullptr);
    EXPECT_EQ(doc().graph.annotations()[0].text, "text");
    EXPECT_EQ(undo_size(), before + 1);
}

TEST_F(MainWindowTest, TheTopAnnotationIsTheOneHit)
{
    Annotation below;
    below.pos  = Point{ 40.0f, 40.0f };
    below.size = Point{ 200.0f, 100.0f };
    Annotation above = below;
    above.pos = Point{ 60.0f, 60.0f };
    doc().edit(std::make_unique<AddAnnotationCommand>(below));
    doc().edit(std::make_unique<AddAnnotationCommand>(above));
    frames(2);
    double_click(doc().editor.canvas_to_screen(ImVec2{ 100.0f, 100.0f }));
    type("top");
    click(on_empty_canvas());
    EXPECT_EQ(doc().graph.annotations()[0].text, "");
    EXPECT_EQ(doc().graph.annotations()[1].text, "top");
}

TEST_F(MainWindowTest, TheAnnotationMenuOpensItsPopup)
{
    Annotation note;
    note.pos  = Point{ 40.0f, 40.0f };
    note.size = Point{ 200.0f, 100.0f };
    doc().edit(std::make_unique<AddAnnotationCommand>(note));
    frames(2);
    move(doc().editor.canvas_to_screen(ImVec2{ 100.0f, 100.0f }));
    press(true, ImGuiMouseButton_Right);
    press(false, ImGuiMouseButton_Right);
    ImGuiWindow const* menu = find_pane("Popup");
    ASSERT_NE(menu, nullptr);
    ImVec2 const at = menu->Pos;
    for (float y = 10.0f; y < 100.0f and doc().popup.editing == PopupState::Item::none; y += 6.0f)
    {
        click(ImVec2{ at.x + 20.0f, at.y + y });
    }
    type("text");
    key(ImGuiKey_Escape);
    EXPECT_EQ(find_pane("Popup"), nullptr);
    ASSERT_EQ(doc().graph.annotations().size(), 1u);
    EXPECT_EQ(doc().graph.annotations()[0].text, "text");
}

TEST_F(MainWindowTest, DeletingASelectionIsOneUndoStep)
{
    NodeId const  node  = add_node("sin_wave<float>", "one", Point{ 100.0f, 0.0f });
    NodeId const  kept  = add_node("sin_wave<float>", "two", Point{ 100.0f, 200.0f });
    LabelId const label = add_label(LabelKind::In, "net", Point{ 300.0f, 50.0f });
    link(PinRef{ node, "out" }, PinRef{ label, label_pin_name });
    select({ node, label });
    std::size_t const before = undo_size();
    move(on_empty_canvas());
    key(ImGuiKey_Delete);
    ASSERT_EQ(doc().graph.nodes().size(), 1u);
    EXPECT_EQ(doc().graph.nodes()[0].id, kept);
    EXPECT_TRUE(doc().graph.labels().empty());
    EXPECT_TRUE(doc().graph.links().empty());
    EXPECT_EQ(undo_size(), before + 1);
    key(ImGuiMod_Ctrl | ImGuiKey_Z);
    EXPECT_NE(doc().graph.find_node(node), nullptr);
    EXPECT_NE(doc().graph.find_label(label), nullptr);
    EXPECT_EQ(doc().graph.links().size(), 1u);
}

TEST_F(MainWindowTest, MiddleClickAndMenuFlipAPin)
{
    NodeId const id = add_node("low_pass<float>", "one", Point{ 0.0f, 0.0f });
    frames(2);
    auto const flipped = [&] { return doc().graph.find_node(id)->find_attr("out")->flip_side; };
    auto const on_pin  = [&]
    {
        return *doc().editor.pin_screen_pos(*doc().adapter.ref_to_pin_id(PinRef{ id, "out" }));
    };
    std::size_t const before = undo_size();
    ImVec2 const right = on_pin();
    move(right);
    press(true, ImGuiMouseButton_Middle);
    press(false, ImGuiMouseButton_Middle);
    EXPECT_TRUE(flipped());
    EXPECT_LT(on_pin().x, right.x);

    move(on_pin());
    press(true, ImGuiMouseButton_Right);
    press(false, ImGuiMouseButton_Right);
    ImGuiWindow const* menu = find_pane("Popup");
    ASSERT_NE(menu, nullptr);
    click(ImVec2{ menu->Pos.x + 20.0f, menu->Pos.y + 15.0f });
    EXPECT_FALSE(flipped());
    EXPECT_EQ(undo_size(), before + 2);
}

TEST_F(MainWindowTest, DeleteAfterUndoingAnAddKeepsRedo)
{
    NodeId const id = add_node("sin_wave<float>", "one", Point{ 0.0f, 0.0f });
    select({ id });
    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_Z);
    ASSERT_TRUE(doc().graph.nodes().empty());
    EXPECT_TRUE(doc().editor.selection_ids().empty());
    key(ImGuiKey_Delete);
    EXPECT_EQ(undo_size(), 0u);
    EXPECT_TRUE(doc().command_stack.can_redo());
}

TEST_F(MainWindowTest, DeleteAfterUndoingALinkKeepsRedo)
{
    NodeId const from = add_node("sin_wave<float>", "a", Point{ 0.0f, 0.0f });
    NodeId const to   = add_node("low_pass<float>", "b", Point{ 300.0f, 0.0f });
    link(PinRef{ from, "out" }, PinRef{ to, "in" });
    frames(2);
    doc().editor.select_link(canvas::LinkId{ doc().graph.links()[0].id });
    std::size_t const before = undo_size();
    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_Z);
    ASSERT_TRUE(doc().graph.links().empty());
    key(ImGuiKey_Delete);
    EXPECT_EQ(undo_size(), before - 1);
    EXPECT_TRUE(doc().command_stack.can_redo());
}

TEST_F(MainWindowTest, CopyOfADeletedNodeKeepsTheClipboard)
{
    NodeId const one = add_node("sin_wave<float>", "one", Point{ 0.0f, 0.0f });
    NodeId const two = add_node("sin_wave<float>", "two", Point{ 300.0f, 0.0f });
    select({ one });
    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_C);
    select({ two });
    key(ImGuiMod_Ctrl | ImGuiKey_Z);
    key(ImGuiMod_Ctrl | ImGuiKey_C);
    key(ImGuiMod_Ctrl | ImGuiKey_V);
    ASSERT_EQ(doc().graph.nodes().size(), 2u);
    EXPECT_EQ(doc().graph.nodes()[1].name, "one");
}

TEST_F(MainWindowTest, CutAndPasteCarryLabels)
{
    NodeId const  node  = add_node("sin_wave<float>", "one", Point{ 100.0f, 0.0f });
    LabelId const label = add_label(LabelKind::In, "net", Point{ 300.0f, 50.0f });
    rgba const    red   = rgba::from_components(0xFF, 0, 0, 0xFF);
    doc().edit(std::make_unique<SetLabelColorCommand>(label, red));
    link(PinRef{ node, "out" }, PinRef{ label, label_pin_name });
    select({ node, label });
    std::size_t const before = undo_size();

    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_X);
    ASSERT_TRUE(doc().graph.labels().empty());
    key(ImGuiMod_Ctrl | ImGuiKey_V);
    ASSERT_EQ(doc().graph.nodes().size(), 1u);
    ASSERT_EQ(doc().graph.labels().size(), 1u);
    Node const&  new_node  = doc().graph.nodes()[0];
    Label const& new_label = doc().graph.labels()[0];
    EXPECT_EQ(new_label.name, "net");
    EXPECT_EQ(new_label.color, red);
    EXPECT_FLOAT_EQ(new_label.pos.x - new_node.pos.x, 200.0f);
    EXPECT_FLOAT_EQ(new_label.pos.y - new_node.pos.y, 50.0f);
    ASSERT_EQ(doc().graph.links().size(), 1u);
    EXPECT_EQ(doc().graph.links()[0].to.node, new_label.id);
    EXPECT_EQ(undo_size(), before + 2);
}

TEST_F(MainWindowTest, PastedLabelTakesTheColourOfItsGroup)
{
    LabelId const label = add_label(LabelKind::Out, "net", Point{ 0.0f, 0.0f });
    select({ label });
    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_C);
    rgba const blue = rgba::from_components(0, 0, 0xFF, 0xFF);
    doc().edit(std::make_unique<SetLabelColorCommand>(label, blue));
    key(ImGuiMod_Ctrl | ImGuiKey_V);
    ASSERT_EQ(doc().graph.labels().size(), 2u);
    EXPECT_EQ(doc().graph.labels()[0].color, blue);
    EXPECT_EQ(doc().graph.labels()[1].color, blue);
}

TEST_F(MainWindowTest, AlignUsesTheSizeOfTheNodes)
{
    NodeId const small = add_node("constant<float>", "a", Point{ 0.0f, 0.0f });
    NodeId const large = add_node("mux3<float>", "a_node_with_a_name_much_longer_than_the_others", Point{ 300.0f, 100.0f });
    select({ small, large });
    ASSERT_NE(box(small).max.x - box(small).min.x, box(large).max.x - box(large).min.x);
    ASSERT_NE(box(small).max.y - box(small).min.y, box(large).max.y - box(large).min.y);

    align(AlignMode::Right);
    EXPECT_FLOAT_EQ(box(small).max.x, box(large).max.x);
    align(AlignMode::Bottom);
    EXPECT_FLOAT_EQ(box(small).max.y, box(large).max.y);
    align(AlignMode::CenterV);
    EXPECT_FLOAT_EQ(box(small).min.x + box(small).max.x, box(large).min.x + box(large).max.x);
    align(AlignMode::CenterH);
    EXPECT_FLOAT_EQ(box(small).min.y + box(small).max.y, box(large).min.y + box(large).max.y);
    align(AlignMode::Left);
    EXPECT_FLOAT_EQ(box(small).min.x, box(large).min.x);
    align(AlignMode::Top);
    EXPECT_FLOAT_EQ(box(small).min.y, box(large).min.y);
}

TEST_F(MainWindowTest, UndoingAStageStopsShowingIt)
{
    Stage stage;
    stage.name = "fast";
    doc().edit(std::make_unique<AddStageCommand>(stage));
    frames(2);
    key(ImGuiMod_Alt | ImGuiKey_RightArrow);
    ASSERT_EQ(doc().current_stage, "fast");
    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_Z);
    ASSERT_TRUE(doc().graph.stages().empty());
    EXPECT_EQ(doc().current_stage, "");
    EXPECT_EQ(doc().adapter.current_stage(), "");
}

TEST_F(MainWindowTest, ThemeReloadKeepsTheFontAndSnap)
{
    Settings settings;
    settings.font_size = 23.0f;
    ASSERT_FALSE(save_settings(settings));
    open_window();
    toggle_snap();
    ASSERT_TRUE(snap());

    std::filesystem::path const theme = folder.path("theme.json");
    std::ofstream{ theme } << bundled_theme();
    reload_theme(theme.string());
    EXPECT_FLOAT_EQ(window->theme().font_size, 23.0f);
    EXPECT_TRUE(snap());
    std::string path;
    float       size = 0.0f;
    EXPECT_FALSE(window->consume_font_reload(path, size));
}

TEST_F(MainWindowTest, AWireFromALabelCannotEndOnAWiredInput)
{
    NodeId const  source = add_node("sin_wave<float>", "a", Point{ 0.0f, 0.0f });
    NodeId const  filter = add_node("low_pass<float>", "b", Point{ 300.0f, 0.0f });
    LabelId const label  = add_label(LabelKind::Out, "net", Point{ 0.0f, 200.0f });
    frames(2);
    auto const at = [&](PinRef const& pin)
    {
        return *doc().editor.pin_screen_pos(*doc().adapter.ref_to_pin_id(pin));
    };
    auto const drag = [&](char const* input)
    {
        // Past the double-click delay.
        frames(30);
        move(at(PinRef{ label, label_pin_name }));
        press(true);
        move(at(PinRef{ filter, input }));
        press(false);
    };
    link(PinRef{ source, "out" }, PinRef{ filter, "in" });
    frames(2);
    drag("in");
    EXPECT_EQ(doc().graph.links().size(), 1u);
    drag("dt_in");
    EXPECT_EQ(doc().graph.links().size(), 2u);
}
