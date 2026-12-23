#include <gtest/gtest.h>

#include <memory>

#include <imgui.h>

#include "piper/app/document.h"
#include "piper/app/probe_overlay.h"
#include "piper/builtin_nodes.h"
#include "piper/canvas/cull.h"
#include "piper/registry.h"
#include "piper/theme.h"

using namespace piper;
using namespace piper::studio;

namespace piper_probe_overlay_test
{
    // The canvas and the probe overlay in one window, without a display.
    struct ProbeCanvas : ::testing::Test
    {
        Theme                     theme;
        NodeRegistry              registry;
        std::unique_ptr<Document> doc;
        LinkId                    wire{invalid_link_id};
        Probe                     probe;
        ProbeOverlayResult        last;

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
            Graph& g = doc->graph;
            g.add_stage(Stage{ "control", 0xFFFFFFFFu });
            NodeId const from = g.add_node(*registry.find("constant<float>"), "src", "control", Point{ 50.0f, 50.0f });
            NodeId const to   = g.add_node(*registry.find("low_pass<float>"), "lp", "control", Point{ 500.0f, 50.0f });
            wire  = *g.add_link(PinRef{ from, "out" }, PinRef{ to, "in" }, "float");
            probe = Probe{ from, "out" };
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

        void frame()
        {
            ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
            ImGui::NewFrame();
            ImGui::SetNextWindowPos(ImVec2{ 0.0f, 0.0f });
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
            ImGui::Begin("canvas", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
            doc->editor.draw(ImGui::GetContentRegionAvail());
            ProbeOverlayResult const result = draw_probe_overlay(*doc, true);
            if (result.add.has_value())
            {
                last.add = result.add;
            }
            if (result.remove.has_value())
            {
                last.remove = result.remove;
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

        void click(ImVec2 at)
        {
            last = {};
            ImGuiIO& io = ImGui::GetIO();
            io.AddMousePosEvent(at.x, at.y);
            frames(2);
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            frames(2);
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
            frames(2);
        }

        ImVec2 on_wire(float t) const
        {
            canvas::Link const link = doc->adapter.links().front();
            return canvas::bezier_at(*doc->editor.link_curve(link), t);
        }
    };
}

using piper_probe_overlay_test::ProbeCanvas;

TEST_F(ProbeCanvas, ClickOnAWireProbesItAndOnItsClipRemovesIt)
{
    click(on_wire(0.3f));
    EXPECT_EQ(last.add, probe);
    EXPECT_FALSE(last.remove.has_value());

    ASSERT_FALSE(doc->probes.add(doc->graph, probe));
    scope::sync_channels(doc->scope, { { probe_channel_id(probe), "src.out", true } });
    click(on_wire(0.5f));
    EXPECT_EQ(last.remove, probe);
    EXPECT_FALSE(last.add.has_value());
}

TEST_F(ProbeCanvas, ClickToProbeDoesNotSelectTheWire)
{
    auto const deletes_a_wire = [&]
    {
        doc->editor.delete_selection();
        bool deleted = false;
        for (canvas::EventPayload const& ev : doc->editor.consume_events())
        {
            deleted = deleted or ev.kind == canvas::Event::LinkDeleted;
        }
        return deleted;
    };

    click(on_wire(0.3f));
    EXPECT_EQ(doc->editor.selected_link().v, wire);
    doc->editor.set_links_selectable(false);
    EXPECT_FALSE(deletes_a_wire());

    click(on_wire(0.3f));
    EXPECT_EQ(last.add, probe);
    EXPECT_EQ(doc->editor.selected_link(), canvas::invalid_link_id);
    EXPECT_FALSE(deletes_a_wire());

    doc->editor.set_links_selectable(true);
    click(on_wire(0.3f));
    EXPECT_TRUE(deletes_a_wire());
}
