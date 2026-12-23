#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>
#include <implot.h>
#include <nlohmann/json.hpp>

#include "app_folder.h"
#include "piper/app/autosave.h"
#include "piper/app/main_window.h"
#include "piper/app/settings.h"
#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/registry.h"

using namespace piper;
using namespace piper::studio;
namespace fs = std::filesystem;

namespace piper_main_window_files_test
{
    using Names = std::vector<std::string>;

    // The real window, without a display, driven by its keys and buttons.
    struct MainWindowFiles : ::testing::Test
    {
        AppFolder                   folder;
        NodeRegistry                registry;
        std::unique_ptr<MainWindow> window;
        bool                        running{true};
        std::string                 file{ folder.path("ab.piper") };

        void SetUp() override
        {
            register_builtin_nodes(registry);
            ASSERT_FALSE(write_file(file, R"({ "version": 3, "pipelines": [ { "name": "A" }, { "name": "B" } ] })"));
        }

        void TearDown() override
        {
            if (ImGui::GetCurrentContext() == nullptr)
            {
                return;
            }
            window.reset();
            for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            {
                texture->SetStatus(ImTextureStatus_Destroyed);
            }
            ImPlot::DestroyContext();
            ImGui::DestroyContext();
        }

        void start()
        {
            ImGui::CreateContext();
            ImPlot::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename   = nullptr;
            io.DisplaySize   = ImVec2{ 1280.0f, 800.0f };
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            io.ConfigMacOSXBehaviors = false;
            io.Fonts->AddFontDefault();
            window = std::make_unique<MainWindow>();
        }

        void frames(int count = 3)
        {
            for (int i = 0; i < count and running; ++i)
            {
                ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
                ImGui::NewFrame();
                running = window->draw();
                ImGui::Render();
            }
        }

        void ctrl(ImGuiKey key)
        {
            ImGuiIO& io = ImGui::GetIO();
            io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddKeyEvent(key, true);
            frames();
            io.AddKeyEvent(key, false);
            io.AddKeyEvent(ImGuiMod_Ctrl, false);
            frames();
        }

        // Picks a node type in the command palette.
        void add_node()
        {
            ImGuiIO& io = ImGui::GetIO();
            ctrl(ImGuiKey_K);
            io.AddInputCharactersUTF8("low_pass<float>");
            frames();
            io.AddKeyEvent(ImGuiKey_Enter, true);
            frames();
            io.AddKeyEvent(ImGuiKey_Enter, false);
            frames();
        }

        // `scope` is the id pushed around the button, if any.
        void press(char const* popup, char const* button, std::string const& scope = {})
        {
            ImGuiWindow* shown = ImGui::FindWindowByName(popup);
            ASSERT_TRUE(shown != nullptr and shown->Active) << popup;
            ImGuiID seed = shown->ID;
            if (not scope.empty())
            {
                seed = shown->GetID(scope.c_str());
            }
            ImGui::ActivateItemByID(ImHashStr(button, 0, seed));
            frames();
        }

        Names names() { return names_in(file, registry); }
    };

    TEST_F(MainWindowFiles, ClosingATabKeepsItsPipelineInTheFile)
    {
        start();
        ASSERT_FALSE(window->load_file(file));
        frames();
        ctrl(ImGuiKey_W);
        add_node();
        ctrl(ImGuiKey_S);
        EXPECT_EQ(names(), (Names{ "A: low_pass<float>", "B:" }));

        // Opening the file again brings the closed tab back.
        ASSERT_FALSE(window->load_file(file));
        frames();
        add_node();
        ctrl(ImGuiKey_S);
        EXPECT_EQ(names(), (Names{ "A: low_pass<float>", "B: low_pass<float>" }));
    }

    TEST_F(MainWindowFiles, DiscardedEditsAreNotSaved)
    {
        start();
        ASSERT_FALSE(window->load_file(file));
        frames();
        add_node();
        ctrl(ImGuiKey_W);
        press("##confirm_close", "Discard");
        add_node();
        ctrl(ImGuiKey_S);
        EXPECT_EQ(names(), (Names{ "A: low_pass<float>", "B:" }));
    }

    TEST_F(MainWindowFiles, UnreadablePipelineStaysInTheFile)
    {
        ASSERT_FALSE(write_file(file, R"({ "version": 3, "pipelines": [ 7, { "name": "A" } ] })"));
        start();
        ASSERT_FALSE(window->load_file(file));
        frames();
        add_node();
        ctrl(ImGuiKey_S);
        EXPECT_EQ(names(), Names{ "A: low_pass<float>" });
        EXPECT_EQ(nlohmann::json::parse(*read_file(file)).at("pipelines").at(0), 7);
    }

    TEST_F(MainWindowFiles, AnOpenFileIsNotOpenedTwice)
    {
        fs::path const link = folder.path("link.piper");
        std::vector<std::string> spellings{ file };
        // Empty when the folders are on two drives.
        fs::path const relative = fs::relative(file);
        if (not relative.empty())
        {
            spellings.push_back(relative.string());
        }
        std::error_code ec;
        fs::create_symlink(file, link, ec);
        if (not ec)
        {
            spellings.push_back(link.string());
        }
        start();
        ASSERT_FALSE(window->load_file(file));
        frames();
        add_node();
        for (std::string const& spelling : spellings)
        {
            ASSERT_FALSE(window->load_file(spelling));
            frames();
            ctrl(ImGuiKey_S);
            EXPECT_EQ(names(), (Names{ "A:", "B: low_pass<float>" })) << spelling;
        }
    }

    TEST_F(MainWindowFiles, RecoveredWorkIsUnsaved)
    {
        fs::create_directories(autosave_dir());
        std::string const autosave = autosave_dir() + "/session-1.piper";
        ASSERT_FALSE(write_file(autosave, R"({ "version": 3, "pipelines": [ { "name": "A" } ] })"));
        start();
        frames();
        ASSERT_EQ(scan_autosave_dir().size(), 1u);
        std::string const pending = scan_autosave_dir().front();
        press("##autosave_recovery", "Open", pending);
        EXPECT_TRUE(fs::exists(pending));
        EXPECT_FALSE(load_settings().recent_files.has_value());

        window->request_quit();
        frames();
        ASSERT_TRUE(running);
        press("##confirm_quit", "Discard and quit");
        EXPECT_FALSE(running);
        EXPECT_FALSE(fs::exists(pending));
    }

    TEST_F(MainWindowFiles, PathThatIsNotUtf8)
    {
#if defined(_WIN32)
        GTEST_SKIP() << "paths are UTF-16";
#endif
        std::string const odd = folder.path("caf\xE9.piper");
        std::error_code ec;
        fs::copy_file(file, odd, ec);
        if (ec)
        {
            GTEST_SKIP() << "the file system refuses the name";
        }
        start();
        EXPECT_NO_THROW(EXPECT_FALSE(window->load_file(odd)));
        frames();
        EXPECT_EQ(load_settings().recent_files.value().size(), 1u);
    }
}
