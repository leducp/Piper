#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include <imgui.h>

#include "piper/app/document.h"
#include "piper/app/minimap.h"
#include "piper/builtin_nodes.h"
#include "piper/canvas/cull.h"
#include "piper/commands.h"
#include "piper/registry.h"
#include "piper/theme.h"

using namespace piper;
using namespace piper::studio;

namespace piper_canvas_input_test
{
    // The canvas and its mini-map in one window, without a display.
    struct CanvasInput : ::testing::Test
    {
        Theme                     theme;
        NodeRegistry              registry;
        std::unique_ptr<Document> doc;

        void SetUp() override
        {
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename   = nullptr;
            io.DisplaySize   = ImVec2{ 1000.0f, 600.0f };
            io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            io.Fonts->AddFontDefault();

            register_builtin_nodes(registry);
            doc = std::make_unique<Document>(theme, registry);
            doc->graph.add_node(*registry.find("low_pass<float>"), "a", "", Point{ 74.0f, 74.0f });
            doc->graph.add_node(*registry.find("low_pass<float>"), "b", "", Point{ 500.0f, 74.0f });
            doc->adapter.rebuild();
            frames(2);
        }

        void TearDown() override
        {
            doc.reset();
            for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
            {
                texture->SetStatus(ImTextureStatus_Destroyed);
            }
            ImGui::DestroyContext();
        }

        void frame(bool canvas_drawn = true)
        {
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2{ 0.0f, 0.0f });
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
            ImGui::Begin("canvas", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
            if (canvas_drawn)
            {
                doc->editor.draw(ImGui::GetContentRegionAvail());
                draw_minimap(*doc, canvas::LayoutMetrics{});
            }
            ImGui::End();
            ImGui::Render();
        }

        void frames(int count)
        {
            for (int i = 0; i < count; ++i)
            {
                frame();
            }
        }

        void move(ImVec2 to)
        {
            ImGui::GetIO().AddMousePosEvent(to.x, to.y);
            frames(2);
        }

        void button(bool down)
        {
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        }

        ImVec2 on_screen(Point canvas) const
        {
            return doc->editor.canvas_to_screen(ImVec2{ canvas.x, canvas.y });
        }

        std::vector<ImVec2> moves()
        {
            std::vector<ImVec2> to;
            for (canvas::EventPayload const& ev : doc->editor.consume_events())
            {
                if (ev.kind == canvas::Event::NodeMoved)
                {
                    to.push_back(ev.pos);
                }
            }
            return to;
        }

        void snap_to_grid()
        {
            canvas::Style style = doc->editor.style();
            style.snap_to_grid = true;
            style.grid_spacing = 30.0f;
            doc->editor.set_style(style);
        }
    };
}

using piper_canvas_input_test::CanvasInput;

TEST_F(CanvasInput, ClickWithSnapDoesNotMoveAnOffGridNode)
{
    snap_to_grid();
    ImVec2 const at = on_screen(Point{ 90.0f, 84.0f });
    move(at);
    button(true);
    frames(2);
    move(ImVec2{ at.x + 1.0f, at.y });
    button(false);
    frames(2);
    EXPECT_TRUE(moves().empty());
    ASSERT_EQ(doc->editor.selection_ids().size(), 1u);

    // Past the double-click delay.
    frames(30);
    button(true);
    frames(2);
    move(ImVec2{ at.x + 50.0f, at.y });
    button(false);
    frames(2);
    std::vector<ImVec2> const moved = moves();
    ASSERT_EQ(moved.size(), 1u);
    EXPECT_FLOAT_EQ(moved[0].x, 120.0f);
    EXPECT_FLOAT_EQ(moved[0].y, 60.0f);
}

TEST_F(CanvasInput, BoxSelectEndsWhenItsReleaseWasMissed)
{
    move(on_screen(Point{ 20.0f, 20.0f }));
    button(true);
    frames(2);
    move(on_screen(Point{ 200.0f, 200.0f }));
    ASSERT_EQ(doc->editor.selection_ids().size(), 1u);

    button(false);
    frame(false);
    frame(false);
    move(on_screen(Point{ 900.0f, 400.0f }));
    EXPECT_EQ(doc->editor.selection_ids().size(), 1u);
}

TEST_F(CanvasInput, DraggingInTheMiniMapKeepsTheViewOnTheGraph)
{
    canvas::Aabb const map = *minimap_rect(*doc);
    move(ImVec2{ (map.min.x + map.max.x) * 0.5f, (map.min.y + map.max.y) * 0.5f });
    button(true);
    frames(2);
    for (int i = 1; i <= 30; ++i)
    {
        move(ImVec2{ map.min.x - 20.0f * float(i), map.min.y - 10.0f * float(i) });
    }
    button(false);
    frames(2);
    auto const vp = doc->editor.viewport();
    EXPECT_GT(vp.pan.x, -1000.0f);
    EXPECT_GT(vp.pan.y, -1000.0f);
}

TEST_F(CanvasInput, GridDrawsFarFromTheOrigin)
{
    doc->editor.center_on(ImVec2{ 1.0e10f, -1.0e10f });
    frames(2);
    EXPECT_GT(doc->editor.viewport().pan.x, 1.0e9f);
}

TEST_F(CanvasInput, AWireIsHitAlongItsWholeLength)
{
    doc->edit(std::make_unique<CreateLinkCommand>(PinRef{ doc->graph.nodes()[0].id, "out" },
                                                  PinRef{ doc->graph.nodes()[1].id, "in" }, "float"));
    doc->editor.zoom_around(ImVec2{ 340.0f, 100.0f }, 6.0f);
    frames(2);
    canvas::BezierPoints const curve = *doc->editor.link_curve(doc->adapter.links()[0]);
    for (int i = 10; i <= 90; ++i)
    {
        move(canvas::bezier_at(curve, float(i) / 100.0f));
        EXPECT_EQ(doc->editor.hovered_link(), doc->adapter.links()[0].id) << i;
    }
}

TEST_F(CanvasInput, PressInsideASmallNodeDragsIt)
{
    doc->editor.zoom_around(ImVec2{ 0.0f, 0.0f }, -14.0f);
    frames(2);
    canvas::Node const& node = doc->adapter.nodes()[0];
    canvas::Aabb const  box  = canvas::node_aabb(node, doc->editor.layout());
    ImVec2 const        pin  = canvas::pin_center_in_node(node, canvas::PinKind::Output, 0, doc->editor.layout());
    ImVec2 const inside = doc->editor.canvas_to_screen(ImVec2{ pin.x - 0.25f * (box.max.x - box.min.x), pin.y });
    move(inside);
    button(true);
    frames(2);
    EXPECT_EQ(doc->editor.dragged_output(), canvas::invalid_pin_id);
    move(ImVec2{ inside.x + 40.0f, inside.y });
    button(false);
    frames(2);
    EXPECT_EQ(moves().size(), 1u);

    // Just outside, the pin is as easy to grab as ever.
    ImVec2 const at = doc->editor.canvas_to_screen(pin);
    move(ImVec2{ at.x + 8.0f, at.y });
    button(true);
    frames(2);
    EXPECT_NE(doc->editor.dragged_output(), canvas::invalid_pin_id);
    button(false);
    frames(2);
}
