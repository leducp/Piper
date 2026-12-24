#ifndef PIPER_TESTS_APP_WINDOW_TEST_H
#define PIPER_TESTS_APP_WINDOW_TEST_H

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <imgui.h>

#include "app_folder.h"
#include "piper/app/main_window.h"

struct ImGuiWindow;

namespace piper::studio
{
    // The real window without a display.
    struct MainWindowTest : ::testing::Test
    {
        AppFolder                   folder;
        std::unique_ptr<MainWindow> window;

        void SetUp() override;
        void TearDown() override;

        void open_window();
        Document& doc() { return *window->active(); }
        std::size_t undo_size() { return doc().command_stack.undo_size(); }

        void frames(int count);
        void move(ImVec2 to);
        void press(bool down, ImGuiMouseButton button = ImGuiMouseButton_Left);
        void click(ImVec2 at);
        void double_click(ImVec2 at);
        void key(ImGuiKeyChord chord);
        void type(char const* text);

        NodeId add_node(char const* type, std::string const& name, Point pos);
        LabelId add_label(LabelKind kind, std::string const& name, Point pos);
        void link(PinRef from, PinRef to);
        void select(std::vector<NodeId> const& ids);
        // Title bar of a node or label, in screen space.
        ImVec2 on_node(NodeId id);
        ImVec2 on_empty_canvas();
        canvas::Aabb box(NodeId id);

        // The drawn window whose name contains `name`; null when none.
        ImGuiWindow* find_pane(char const* name) const;
        // Clicks down the inspector until a field starting with this text takes the keyboard.
        bool focus_field(std::string_view text);
        bool focus_note();

        void align(AlignMode mode) { window->align_selection(doc(), mode); }
        void toggle_snap()         { window->toggle_snap(); }
        bool snap() const          { return window->canvas_style_.snap_to_grid; }
        // Whether the session log holds this text.
        bool logged(std::string_view text) const;
        void reload_theme(std::string const& path);
    };
}

#endif
