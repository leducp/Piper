#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

#include <imgui.h>
#include <implot.h>

#include "piper/app/scope.h"

using namespace piper;
using namespace piper::studio::scope;

namespace piper_scope_test
{
    // The scope in one window, without a display, fed with a 5 Hz sine.
    struct ScopeScreen : ::testing::Test
    {
        static constexpr double tick = 0.001;

        Scope                    scope;
        std::vector<std::string> stages{ "control" };
        long                     recorded{0};
        ImVec2                   middle{ 400.0f, 250.0f };
        bool                     popup{false};
        bool                     edit_field{false};
        std::array<char, 16>     field{};

        void SetUp() override
        {
            ImGui::CreateContext();
            ImPlot::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename   = nullptr;
            io.DisplaySize   = ImVec2{ 1000.0f, 500.0f };
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
            io.Fonts->AddFontDefault();

            sync_channels(scope, { { "a", "a" } });
            scope.capture.restart({ "a" }, stages);
            feed(2.0);
            io.AddMousePosEvent(middle.x, middle.y);
            frames(3);
        }

        void TearDown() override
        {
            for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            {
                texture->SetStatus(ImTextureStatus_Destroyed);
            }
            ImPlot::DestroyContext();
            ImGui::DestroyContext();
        }

        void feed(double seconds)
        {
            for (long const end = recorded + std::lround(seconds / tick); recorded < end;)
            {
                double const t   = double(++recorded) * tick;
                double const v[] = { std::sin(31.4159 * t) };
                scope.capture.record(t, 1, v);
            }
        }

        void frames(int count)
        {
            for (int i = 0; i < count; ++i)
            {
                ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
                ImGui::NewFrame();
                // As MainWindow::draw() does.
                if (scope.hovered and ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                {
                    scope.capture.reset_view();
                }
                scope.hovered = false;
                ImGui::SetNextWindowPos(ImVec2{ 0.0f, 0.0f });
                ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
                ImGui::Begin("scope", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
                if (popup and not ImGui::IsPopupOpen("popup"))
                {
                    ImGui::OpenPopup("popup");
                }
                if (ImGui::BeginPopup("popup"))
                {
                    if (not popup)
                    {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                if (edit_field)
                {
                    ImGui::SetKeyboardFocusHere();
                    edit_field = false;
                }
                ImGui::InputText("field", field.data(), field.size());
                draw(scope, stages, true, [](Diagnostic::Severity, std::string) {});
                ImGui::End();
                ImGui::Render();
            }
        }

        void wheel(float notches)
        {
            ImGui::GetIO().AddMouseWheelEvent(0.0f, notches);
            frames(2);
        }

        void escape()
        {
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
            frames(2);
            ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
            frames(2);
        }

        void press(bool down)
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
            frames(1);
        }

        void drag_to(ImVec2 at)
        {
            press(true);
            ImVec2 const from = ImGui::GetIO().MousePos;
            for (int i = 1; i <= 10; ++i)
            {
                float const f = float(i) / 10.0f;
                ImGui::GetIO().AddMousePosEvent(from.x + (at.x - from.x) * f, from.y + (at.y - from.y) * f);
                frames(1);
            }
            press(false);
        }
    };
}

using piper_scope_test::ScopeScreen;

TEST_F(ScopeScreen, WheelZoomsTheLiveTimebase)
{
    double const before = scope.capture.timebase();
    wheel(1.0f);
    EXPECT_LT(scope.capture.timebase(), before);
    EXPECT_TRUE(scope.capture.running());
    wheel(-1.0f);
    wheel(-1.0f);
    EXPECT_GT(scope.capture.timebase(), before);
}

TEST_F(ScopeScreen, DragFreezesALivePictureAndDoubleClickGoesBack)
{
    press(true);
    press(false);
    EXPECT_TRUE(scope.capture.running());

    drag_to(ImVec2{ middle.x + 150.0f, middle.y });
    ASSERT_FALSE(scope.capture.running());
    EXPECT_LT(scope.capture.window().segments[0].from, 1.0);
    EXPECT_EQ(scope.capture.window().data->size(), 2000u);

    frames(60);
    press(true);
    press(false);
    press(true);
    press(false);
    EXPECT_TRUE(scope.capture.running());
}

TEST_F(ScopeScreen, StoppedPictureKeepsItsScales)
{
    scope.capture.stop();
    frames(2);
    double const before = scope.channels[0].scale.per_division;
    scope.capture.zoom(0.01, 0.5);
    frames(200);
    EXPECT_EQ(scope.channels[0].scale.per_division, before);
}

TEST_F(ScopeScreen, AutoSetKeepsAStoppedPicture)
{
    scope.capture.stop();
    scope.capture.zoom(0.01, 0.5);
    Window const before = scope.capture.window();
    double const scale  = scope.channels[0].scale.per_division;
    auto_set(scope, before, [](Diagnostic::Severity, std::string) {});
    Window const after = scope.capture.window();
    EXPECT_FALSE(scope.capture.running());
    EXPECT_EQ(after.revision, before.revision);
    EXPECT_EQ(after.segments, before.segments);
    EXPECT_LT(scope.channels[0].scale.per_division, scale);
}

TEST_F(ScopeScreen, FrozenTraceIsNotRecomputed)
{
    scope.capture.stop();
    frames(2);
    TracePoint const* const drawn = scope.channels[0].lines[0].data();
    feed(1.0);
    frames(3);
    EXPECT_EQ(scope.channels[0].lines[0].data(), drawn);
    wheel(1.0f);
    EXPECT_NE(scope.channels[0].traced.span, 1.0);
}

TEST_F(ScopeScreen, EscapeUndoesALiveZoom)
{
    scope.capture.set_timebase(0.05);
    wheel(2.0f);
    ASSERT_LT(scope.capture.timebase(), 0.05);
    escape();
    EXPECT_DOUBLE_EQ(scope.capture.timebase(), 0.05);
    EXPECT_TRUE(scope.capture.running());
}

TEST_F(ScopeScreen, EscapeGoesBackToLiveAfterBrowsing)
{
    double const before = scope.capture.timebase();
    wheel(1.0f);
    drag_to(ImVec2{ middle.x + 150.0f, middle.y });
    wheel(1.0f);
    ASSERT_FALSE(scope.capture.running());
    escape();
    EXPECT_TRUE(scope.capture.running());
    EXPECT_DOUBLE_EQ(scope.capture.timebase(), before);
}

TEST_F(ScopeScreen, EscapeKeepsACaptureStoppedOnPurpose)
{
    scope.capture.stop();
    frames(1);
    Window const before = scope.capture.window();
    wheel(2.0f);
    drag_to(ImVec2{ middle.x + 100.0f, middle.y });
    ASSERT_NE(scope.capture.window().segments, before.segments);
    escape();
    EXPECT_FALSE(scope.capture.running());
    EXPECT_EQ(scope.capture.window().revision, before.revision);
    EXPECT_EQ(scope.capture.window().segments, before.segments);

    scope.capture.step_timebase(-1);
    double const chosen = scope.capture.window().span;
    wheel(1.0f);
    escape();
    EXPECT_DOUBLE_EQ(scope.capture.window().span, chosen);
}

TEST_F(ScopeScreen, EscapeKeepsACompletedSingle)
{
    Trigger trigger;
    trigger.name = "a";
    scope.capture.set_trigger(trigger);
    scope.capture.arm_single();
    wheel(1.0f);
    ASSERT_NE(scope.capture.single(), Single::idle);
    escape();
    EXPECT_NE(scope.capture.single(), Single::idle);
    feed(3.0);
    ASSERT_FALSE(scope.capture.running());
    Window const before = scope.capture.window();
    wheel(1.0f);
    escape();
    EXPECT_FALSE(scope.capture.running());
    EXPECT_EQ(scope.capture.window().trigger, before.trigger);
    EXPECT_DOUBLE_EQ(scope.capture.window().span, before.span);
}

TEST_F(ScopeScreen, EscapeLeavesAPopupAFieldAndAnotherWindowAlone)
{
    wheel(1.0f);
    double const zoomed = scope.capture.timebase();
    popup = true;
    frames(3);
    escape();
    EXPECT_EQ(scope.capture.timebase(), zoomed);
    popup = false;
    frames(3);

    edit_field = true;
    frames(3);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    escape();
    EXPECT_FALSE(ImGui::GetIO().WantTextInput);
    EXPECT_EQ(scope.capture.timebase(), zoomed);

    ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
    frames(2);
    escape();
    EXPECT_EQ(scope.capture.timebase(), zoomed);

    ImGui::GetIO().AddMousePosEvent(middle.x, middle.y);
    frames(2);
    escape();
    EXPECT_GT(scope.capture.timebase(), zoomed);
}
