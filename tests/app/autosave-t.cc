#include "window_test.h"

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include <imgui_internal.h>

#if not defined(_WIN32)
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "piper/app/autosave.h"
#include "piper/app/file_lock.h"
#include "piper/file.h"
#include "piper/theme.h"

using namespace piper;
using namespace piper::studio;
namespace fs = std::filesystem;

namespace piper::studio
{
    struct AutosaveTest : MainWindowTest
    {
        // The document of another studio.
        Theme                     theme;
        NodeRegistry              registry;
        std::unique_ptr<Document> other{ std::make_unique<Document>(theme, registry) };

        void press_recovery(char const* button, std::string const& scope = {})
        {
            ImGuiWindow* dialog = ImGui::FindWindowByName("##autosave_recovery");
            ASSERT_TRUE(dialog != nullptr and dialog->Active);
            ImGuiID seed = dialog->ID;
            if (not scope.empty())
            {
                seed = dialog->GetID(scope.c_str());
            }
            ImGui::ActivateItemByID(ImHashStr(button, 0, seed));
            frames(3);
        }
    };
}

TEST_F(AutosaveTest, OnlyTheAutosavesOfAStudioThatIsGoneAreOffered)
{
    ASSERT_FALSE(autosave_write(*other));
    std::string const path = other->autosave_path;
    EXPECT_TRUE(scan_autosave_dir().empty());
    open_window();
    EXPECT_EQ(find_pane("##autosave_recovery"), nullptr);

    // Its process ended without removing the file.
    other.reset();
    ASSERT_EQ(scan_autosave_dir().size(), 1u);
    EXPECT_TRUE(fs::equivalent(scan_autosave_dir().front(), path));
    open_window();
    EXPECT_NE(find_pane("##autosave_recovery"), nullptr);
}

TEST_F(AutosaveTest, ARecoveredAutosaveBelongsToTheStudioThatOpenedIt)
{
    ASSERT_FALSE(autosave_write(*other));
    other.reset();
    std::string const path = scan_autosave_dir().front();
    open_window();
    press_recovery("Open", path);
    ASSERT_EQ(doc().autosave_path, path);
    EXPECT_TRUE(scan_autosave_dir().empty());
    ASSERT_FALSE(autosave_remove(doc()));
    EXPECT_TRUE(fs::is_empty(autosave_dir()));
}

TEST_F(AutosaveTest, AnAutosaveTakenByAnotherStudioIsNotDiscarded)
{
    ASSERT_FALSE(autosave_write(*other));
    other.reset();
    std::string const path = scan_autosave_dir().front();
    for (auto const& [button, scope] : { std::pair{ "Discard all", std::string{} }, std::pair{ "Discard", path } })
    {
        open_window();
        auto const held = lock_autosave(path);
        ASSERT_TRUE(held);
        press_recovery(button, scope);
        EXPECT_TRUE(fs::exists(path)) << button;
        EXPECT_TRUE(logged("open in another studio")) << button;
        EXPECT_EQ(find_pane("##autosave_recovery"), nullptr);
    }
    ASSERT_FALSE(autosave_discard(path));
    EXPECT_TRUE(fs::is_empty(autosave_dir()));
}

TEST_F(AutosaveTest, WorksWhereAFileCannotBeLocked)
{
    ASSERT_FALSE(autosave_write(*other));
    std::string const path = other->autosave_path;
    other.reset();
    fs::remove(path + ".lock");
    fs::create_directory(path + ".lock");
    ASSERT_EQ(scan_autosave_dir().size(), 1u);
    open_window();
    press_recovery("Open", scan_autosave_dir().front());
    EXPECT_FALSE(doc().autosave_path.empty());
}

#if not defined(_WIN32)
TEST_F(AutosaveTest, TheLockOfAKilledProcessIsFree)
{
    std::string const path = folder.path("a.lock");
    int ready[2];
    ASSERT_EQ(pipe(ready), 0);
    pid_t const child = fork();
    if (child == 0)
    {
        auto const held = lock_file(path);
        char const done = 'x';
        if (not held or write(ready[1], &done, 1) != 1)
        {
            _exit(1);
        }
        pause();
    }
    close(ready[1]);
    char done = 0;
    EXPECT_EQ(read(ready[0], &done, 1), 1);
    EXPECT_EQ(lock_file(path).error(), std::errc::device_or_resource_busy);
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
    close(ready[0]);
    EXPECT_TRUE(lock_file(path));
}
#endif
