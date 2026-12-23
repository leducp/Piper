#include <array>
#include <cstdio>
#include <cstring>
#include <string>

#include <imgui.h>

#include "piper/app/canvas_overlay.h"
#include "piper/app/main_window.h"
#include "piper/app/minimap.h"
#include "piper/app/probe_overlay.h"
#include "piper/app/probes.h"
#include "piper/app/rate_overlay.h"
#include "piper/app/theme_loader.h"
#include "piper/canvas/cull.h"

namespace piper::studio
{
    void MainWindow::toggle_snap()
    {
        canvas_style_.snap_to_grid = not canvas_style_.snap_to_grid;
        for (auto& d : documents_)
        {
            d->editor.set_style(canvas_style_);
        }
    }

    void MainWindow::wire_document_callbacks(Document& doc)
    {
        Document* dp = &doc;
        doc.editor.set_body_renderer(
            [dp](canvas::NodeId nid, ImDrawList* draw_list,
                 ImVec2 const& rect_min, ImVec2 const& rect_max, float zoom)
            {
                (void)rect_max;
                piper::Node const* node = dp->graph.find_node(piper::NodeId{ nid.v });
                if (node == nullptr)
                {
                    return;
                }
                // Rows match the height reserved by the canvas adapter.
                ImFont* const font      = ImGui::GetFont();
                float   const font_size = ImGui::GetFontSize() * zoom;
                float   const row_h     = dp->adapter.probe_row_height();
                float   const text_dy   = 0.5f * (row_h - ImGui::GetFontSize());
                float line = 0.0f;
                for (auto const& a : node->attrs)
                {
                    if (a.role != AttributeSpec::Role::ExternalOutput)
                    {
                        continue;
                    }
                    result<double> const latest = dp->scope.capture.latest(scope::external_id(a.value));
                    if (not latest)
                    {
                        line += 1.0f;
                        continue;
                    }
                    char buf[32];
                    std::snprintf(buf, sizeof(buf), "%.4g", *latest);
                    ImVec2 const text_pos{
                        rect_min.x + 8.0f * zoom,
                        rect_min.y + (text_dy + row_h * line) * zoom,
                    };
                    draw_list->AddText(font, font_size, text_pos,
                                       IM_COL32(0xE0, 0xFF, 0xE0, 0xFF),
                                       buf, buf + std::strlen(buf));
                    line += 1.0f;
                }
            });
        doc.editor.set_background_renderer(
            [dp](ImDrawList* draw_list, ImVec2 const& origin,
                 ImVec2 const& size, float zoom, ImVec2 const& pan)
            {
                (void)size;
                ImFont* const font      = ImGui::GetFont();
                float   const font_size = ImGui::GetFontSize() * zoom;
                for (auto const& a : dp->graph.annotations())
                {
                    ImVec2 const tl{
                        origin.x + (a.pos.x - pan.x) * zoom,
                        origin.y + (a.pos.y - pan.y) * zoom,
                    };
                    ImVec2 const br{
                        tl.x + a.size.x * zoom,
                        tl.y + a.size.y * zoom,
                    };
                    ImU32 const fill   = to_imu32(a.color);
                    ImU32 const border = to_imu32(a.color.with_alpha(0xFF));
                    draw_list->AddRectFilled(tl, br, fill, 4.0f);
                    draw_list->AddRect(tl, br, border, 4.0f, 0, 1.5f * zoom);
                    if (not a.text.empty())
                    {
                        ImVec2 const text_pos{ tl.x + 6.0f * zoom, tl.y + 4.0f * zoom };
                        draw_list->AddText(font, font_size, text_pos,
                                           IM_COL32(0xFF, 0xFF, 0xFF, 0xFF),
                                           a.text.data(),
                                           a.text.data() + a.text.size());
                    }
                }
            });
        doc.editor.set_context_menu([this, dp](canvas::NodeId hovered, ImVec2 const& canvas_pos)
        {
            draw_context_menu(*dp, hovered, canvas_pos);
        });
        doc.editor.set_extra_hit_test([dp](ImVec2 const& canvas_pos) -> bool
        {
            for (auto const& a : dp->graph.annotations())
            {
                if (canvas_pos.x >= a.pos.x and canvas_pos.x < a.pos.x + a.size.x
                    and canvas_pos.y >= a.pos.y and canvas_pos.y < a.pos.y + a.size.y)
                {
                    return true;
                }
            }
            return false;
        });
    }

    void MainWindow::select_and_centre(Document& doc, NodeId id)
    {
        doc.selection.clear();
        doc.selection.push_back(id);
        canvas::NodeId const cn{ id };
        std::array<canvas::NodeId, 1> ids{ cn };
        doc.editor.set_selection(ids);
        doc.editor.center_on(cn);
    }

    void MainWindow::select_and_centre(Document& doc, Link const& link)
    {
        doc.selection.clear();
        doc.editor.select_link(canvas::LinkId{ link.id });
        auto const position = [&](PinRef const& ref)
        {
            return doc.adapter.ref_to_pin_id(ref).and_then([&](canvas::PinId pin) { return doc.editor.pin_screen_pos(pin); });
        };
        result<ImVec2> const from = position(link.from);
        result<ImVec2> const to   = position(link.to);
        if (from.has_value() and to.has_value())
        {
            doc.editor.center_on(doc.editor.screen_to_canvas(ImVec2{ 0.5f * (from->x + to->x), 0.5f * (from->y + to->y) }));
        }
    }

    void MainWindow::set_colour_by(ColourBy colour_by)
    {
        colour_by_ = colour_by;
        for (auto& d : documents_)
        {
            d->adapter.set_colour_by(colour_by_);
            d->adapter.rebuild();
        }
    }

    void MainWindow::draw_canvas(Document& doc)
    {
        // Output value rows follow the current font, which changes with
        // the font settings and DPI. Rebuild only when the height moves.
        float const probe_row_h = ImGui::GetFontSize() * 1.25f;
        if (doc.adapter.probe_row_height() != probe_row_h)
        {
            doc.adapter.set_probe_row_height(probe_row_h);
            doc.adapter.rebuild();
        }
        // The canvas ends the drag on release, so read the dragged pin before it draws.
        canvas::PinId const dragged = doc.editor.dragged_output();
        if (dragged != canvas::invalid_pin_id and ImGui::IsMouseReleased(ImGuiMouseButton_Left)
            and ImGui::IsMouseHoveringRect(scope_drop_min_, scope_drop_max_, false))
        {
            ProbeTarget const target = probe_at(doc.graph, doc.adapter.pin_id_to_ref(dragged).value_or(PinRef{}));
            if (target.blocker.empty())
            {
                add_probe(doc, *target.probe);
            }
            else
            {
                log(Diagnostic::Severity::Warning, "Not probed: " + target.blocker);
            }
        }
        // In Run a click on a wire probes it.
        doc.editor.set_links_selectable(workspace_ != Workspace::Run);
        doc.editor.draw(ImGui::GetContentRegionAvail());
        process_editor_events(doc);
        refresh_problems(doc);

        auto const vp = doc.editor.viewport();
        float legend_right = vp.origin_screen.x + vp.size_screen.x;
        bool  map_hovered  = false;
        OverlayOptions overlay;
        if (result<canvas::Aabb> const map = minimap_rect(doc); minimap_visible_ and map.has_value())
        {
            map_hovered  = draw_minimap(doc, canvas_layout_);
            legend_right = map->min.x;
            overlay.reserved.push_back(*map);
        }
        RateOverlayResult const rates = draw_rate_overlay(doc, theme_, colour_by_, legend_right);
        if (rates.colour_by.has_value())
        {
            set_colour_by(*rates.colour_by);
        }
        overlay.reserved.push_back(rates.legend);

        overlay.problems = workspace_ != Workspace::Check;
        overlay.callouts = workspace_ == Workspace::Edit;
        if (workspace_ == Workspace::Edit)
        {
            overlay.highlight_profile = profiles_panel_.hovered_profile();
        }
        OverlayResult shown = draw_canvas_overlay(doc, registry_, overlay);
        if (not shown.fixed.empty())
        {
            log(Diagnostic::Severity::Info, "Fixed: " + shown.fixed);
        }
        ProbeOverlayResult const probed = draw_probe_overlay(doc, workspace_ == Workspace::Run);
        shown.hovered = shown.hovered or probed.hovered;
        if (probed.add.has_value())
        {
            add_probe(doc, *probed.add);
        }
        if (probed.remove.has_value())
        {
            remove_probe(doc, *probed.remove);
        }
        canvas_hovered_ = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) and not ImGui::GetIO().WantTextInput;

        canvas::NodeId const hovered = doc.editor.hovered_node();
        Node const*     hn  = nullptr;
        NodeType const* hnt = nullptr;
        if (hovered.v != 0)
        {
            hn = doc.graph.find_node(NodeId(hovered.v));
            if (hn != nullptr)
            {
                hnt = registry_.find(hn->type);
            }
        }

        // Label cluster hover-highlight: when the cursor is over a
        // Label, outline every other Label that shares its `name`.
        if (hovered.v != 0)
        {
            Label const* hovered_label = doc.graph.find_label(hovered.v);
            if (hovered_label != nullptr and not hovered_label->name.empty())
            {
                std::string const target_name = hovered_label->name;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                for (auto const& cn : doc.adapter.nodes())
                {
                    Label const* sibling = doc.graph.find_label(cn.id.v);
                    if (sibling == nullptr or sibling->name != target_name)
                    {
                        continue;
                    }
                    canvas::Aabb const a = canvas::node_aabb(cn, canvas_layout_);
                    ImVec2 const tl = doc.editor.canvas_to_screen(a.min);
                    ImVec2 const br = doc.editor.canvas_to_screen(a.max);
                    ImU32 const col = IM_COL32(0xFF, 0xC0, 0x40, 0xFF);
                    dl->AddRect(tl, br, col, 6.0f, 0, 2.5f);
                }
            }
        }

        bool const has_help = hnt != nullptr and not hnt->help.empty();
        bool const has_note = hn != nullptr and not hn->note.empty();
        if ((has_help or has_note) and not shown.hovered and not rates.hovered and not map_hovered)
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(360.0f);
            if (hn != nullptr)
            {
                ImGui::TextUnformatted(hn->name.c_str());
            }
            if (has_help)
            {
                ImGui::TextDisabled("%s", hnt->help.c_str());
            }
            if (has_note)
            {
                if (has_help)
                {
                    ImGui::Separator();
                }
                ImGui::TextUnformatted(hn->note.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
}
