#include "window_test.h"

#include <algorithm>

#include <imgui_internal.h>
#include <implot.h>

#include "piper/canvas/cull.h"
#include "piper/commands.h"

namespace piper::studio
{
    std::string_view active_text()
    {
        ImGuiContext const& g = *ImGui::GetCurrentContext();
        if (g.ActiveId == 0 or g.InputTextState.ID != g.ActiveId)
        {
            return {};
        }
        return { g.InputTextState.TextA.Data, std::size_t(g.InputTextState.TextLen) };
    }

    void MainWindowTest::SetUp()
    {
        ImGui::CreateContext();
        ImPlot::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename   = nullptr;
        io.ConfigMacOSXBehaviors = false;
        io.DisplaySize   = ImVec2{ 1600.0f, 1000.0f };
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
        open_window();
    }

    void MainWindowTest::TearDown()
    {
        window.reset();
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        {
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
    }

    void MainWindowTest::open_window()
    {
        window = std::make_unique<MainWindow>();
        frames(3);
    }

    void MainWindowTest::frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ImGui::NewFrame();
            window->draw();
            ImGui::Render();
        }
    }

    void MainWindowTest::move(ImVec2 to)
    {
        ImGui::GetIO().AddMousePosEvent(to.x, to.y);
        frames(2);
    }

    void MainWindowTest::press(bool down, ImGuiMouseButton button)
    {
        ImGui::GetIO().AddMouseButtonEvent(button, down);
        frames(2);
    }

    void MainWindowTest::click(ImVec2 at)
    {
        // Past the double-click delay.
        frames(30);
        move(at);
        press(true);
        press(false);
    }

    void MainWindowTest::double_click(ImVec2 at)
    {
        click(at);
        press(true);
        press(false);
    }

    void MainWindowTest::key(ImGuiKeyChord chord)
    {
        ImGuiIO& io = ImGui::GetIO();
        ImGuiKey const plain = ImGuiKey(chord & ~ImGuiMod_Mask_);
        io.AddKeyEvent(ImGuiMod_Ctrl, (chord & ImGuiMod_Ctrl) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (chord & ImGuiMod_Alt) != 0);
        io.AddKeyEvent(plain, true);
        frames(2);
        io.AddKeyEvent(plain, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        io.AddKeyEvent(ImGuiMod_Alt, false);
        frames(2);
    }

    void MainWindowTest::type(char const* text)
    {
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frames(3);
    }

    NodeId MainWindowTest::add_node(char const* type, std::string const& name, Point pos)
    {
        auto command = std::make_unique<AddNodeCommand>(*window->registry_.find(type), name, "", pos);
        AddNodeCommand const& added = *command;
        doc().edit(std::move(command));
        return added.node_id();
    }

    LabelId MainWindowTest::add_label(LabelKind kind, std::string const& name, Point pos)
    {
        auto command = std::make_unique<AddLabelCommand>(kind, name, pos);
        AddLabelCommand const& added = *command;
        doc().edit(std::move(command));
        return added.label_id();
    }

    void MainWindowTest::link(PinRef from, PinRef to)
    {
        doc().edit(std::make_unique<CreateLinkCommand>(from, to, "float"));
    }

    void MainWindowTest::select(std::vector<NodeId> const& ids)
    {
        std::vector<canvas::NodeId> selected;
        for (NodeId const id : ids)
        {
            selected.push_back(canvas::NodeId{ id });
        }
        doc().editor.set_selection(selected);
        frames(2);
    }

    canvas::Aabb MainWindowTest::box(NodeId id)
    {
        for (canvas::Node const& node : doc().adapter.nodes())
        {
            if (node.id.v == id)
            {
                return canvas::node_aabb(node, doc().editor.layout());
            }
        }
        ADD_FAILURE() << "no node " << id;
        return {};
    }

    ImVec2 MainWindowTest::on_node(NodeId id)
    {
        canvas::Aabb const b = box(id);
        return doc().editor.canvas_to_screen(ImVec2{ 0.5f * (b.min.x + b.max.x), b.min.y + 8.0f });
    }

    ImVec2 MainWindowTest::on_empty_canvas()
    {
        canvas::Editor::Viewport const view = doc().editor.viewport();
        return ImVec2{ view.origin_screen.x + 0.5f * view.size_screen.x, view.origin_screen.y + 0.7f * view.size_screen.y };
    }

    ImGuiWindow* MainWindowTest::find_pane(char const* name) const
    {
        for (ImGuiWindow* pane : ImGui::GetCurrentContext()->Windows)
        {
            if (pane->Active and std::string_view{ pane->Name }.contains(name))
            {
                return pane;
            }
        }
        return nullptr;
    }

    bool MainWindowTest::focus_field(std::string_view text)
    {
        ImGuiWindow const* pane = find_pane("inspector_pane");
        for (float y = 30.0f; y < pane->Size.y - 10.0f; y += 9.0f)
        {
            click(ImVec2{ pane->Pos.x + 30.0f, pane->Pos.y + y });
            if (active_text().starts_with(text))
            {
                return true;
            }
        }
        return false;
    }

    bool MainWindowTest::focus_note()
    {
        ImGuiWindow const* pane = find_pane("inspector_pane");
        for (float y = 30.0f; y < pane->Size.y - 10.0f; y += 9.0f)
        {
            click(ImVec2{ pane->Pos.x + 30.0f, pane->Pos.y + y });
            ImGuiContext const& g = *ImGui::GetCurrentContext();
            if (g.ActiveId != 0 and g.InputTextState.ID == g.ActiveId
                and (g.InputTextState.Flags & ImGuiInputTextFlags_Multiline) != 0)
            {
                return true;
            }
        }
        return false;
    }

    bool MainWindowTest::logged(std::string_view text) const
    {
        return std::ranges::any_of(window->log_.entries(), [&](SessionLog::Entry const& e) { return e.text.contains(text); });
    }

    void MainWindowTest::reload_theme(std::string const& path)
    {
        window->theme_path_       = path;
        window->theme_last_check_ = {};
        frames(1);
    }
}
