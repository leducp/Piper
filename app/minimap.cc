#include <algorithm>
#include <cstdio>
#include <unordered_map>

#include <imgui.h>

#include "piper/app/minimap.h"

#include "piper/app/map_view.h"
#include "piper/app/rate_view.h"
#include "piper/app/theme_loader.h"
#include "piper/app/ui.h"

namespace piper::studio
{
    Box map_box(canvas::Aabb const& a)
    {
        return Box{ Point{ a.min.x, a.min.y }, Point{ a.max.x, a.max.y } };
    }

    ImVec2 map_vec(Point p)
    {
        return ImVec2{ p.x, p.y };
    }

    ImU32 map_alpha(ImU32 colour, float alpha)
    {
        float const a = float((colour >> IM_COL32_A_SHIFT) & 0xFFu) * alpha;
        return (colour & ~IM_COL32_A_MASK) | (ImU32(a) << IM_COL32_A_SHIFT);
    }

    // Worst error or warning per node.
    std::unordered_map<NodeId, Diagnostic::Severity> map_problems(Document const& doc)
    {
        std::unordered_map<NodeId, Diagnostic::Severity> worst;
        for (auto const* list : { &doc.lint_diagnostics, &doc.diagnostics })
        {
            for (Diagnostic const& d : *list)
            {
                if (d.severity() == Diagnostic::Severity::Info)
                {
                    continue;
                }
                auto const it = worst.find(d.node_id);
                if (it == worst.end() or d.severity() == Diagnostic::Severity::Error)
                {
                    worst[d.node_id] = d.severity();
                }
            }
        }
        return worst;
    }

    // Scope channel index of each shown external output, by node.
    std::unordered_map<NodeId, std::size_t> map_probes(Document const& doc)
    {
        std::unordered_map<NodeId, std::size_t> probes;
        for (Node const& n : doc.graph.nodes())
        {
            for (Attribute const& a : n.attrs)
            {
                if (a.role != AttributeSpec::Role::ExternalOutput or a.value.empty())
                {
                    continue;
                }
                for (std::size_t i = 0; i < doc.scope.channels.size(); ++i)
                {
                    if (doc.scope.channels[i].on and doc.scope.channels[i].name == a.value)
                    {
                        probes.emplace(n.id, i);
                    }
                }
            }
        }
        return probes;
    }

    bool draw_minimap(Document& doc, canvas::LayoutMetrics const& layout)
    {
        auto const nodes = doc.adapter.nodes();
        auto const vp    = doc.editor.viewport();
        if (nodes.empty() or vp.zoom <= 0.0f)
        {
            return false;
        }

        std::unordered_map<NodeId, Box> boxes;
        Box graph = map_box(canvas::node_aabb(nodes[0], layout));
        for (canvas::Node const& cn : nodes)
        {
            Box const b = map_box(canvas::node_aabb(cn, layout));
            boxes[NodeId(cn.id.v)] = b;
            graph = merge(graph, b);
        }

        ImVec2 const size{ ui::scaled(200.0f), ui::scaled(130.0f) };
        float  const margin = ui::scaled(12.0f);
        if (vp.size_screen.x < size.x + 2.0f * margin or vp.size_screen.y < size.y + 2.0f * margin)
        {
            return false;
        }
        ImVec2 const at{ vp.origin_screen.x + vp.size_screen.x - size.x - margin,
                         vp.origin_screen.y + vp.size_screen.y - size.y - margin };
        Box const map{ Point{ at.x, at.y }, Point{ at.x + size.x, at.y + size.y } };
        Box const view{ Point{ vp.pan.x, vp.pan.y },
                        Point{ vp.pan.x + vp.size_screen.x / vp.zoom, vp.pan.y + vp.size_screen.y / vp.zoom } };
        MapTransform const t = fit_map(merge(graph, view), map, ui::scaled(8.0f));

        ImGui::SetCursorScreenPos(at);
        ImGui::BeginChild("##minimap", size, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                          | ImGuiWindowFlags_NoBackground);
        ImGui::SetCursorScreenPos(at);
        ImGui::InvisibleButton("##minimap_input", size);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        bool const hovered = ImGui::IsItemHovered();
        bool const active  = ImGui::IsItemActive();
        ImGuiIO const& io  = ImGui::GetIO();

        Box const view_map = intersect(t.to_map(view), map);
        Point const mouse{ io.MousePos.x, io.MousePos.y };
        if (ImGui::IsItemActivated() and not view_map.contains(mouse))
        {
            Point const p = t.to_canvas(mouse);
            doc.editor.center_on(ImVec2{ p.x, p.y });
        }
        else if (active and (io.MouseDelta.x != 0.0f or io.MouseDelta.y != 0.0f))
        {
            Point const c = view.centre();
            doc.editor.center_on(ImVec2{ c.x + io.MouseDelta.x / t.scale, c.y + io.MouseDelta.y / t.scale });
        }
        if (hovered and io.MouseWheel != 0.0f)
        {
            Point const p = t.to_canvas(mouse);
            if (not view.contains(p))
            {
                doc.editor.center_on(ImVec2{ p.x, p.y });
            }
            doc.editor.zoom_around(ImVec2{ p.x, p.y }, io.MouseWheel);
        }

        float alpha = 1.0f;
        if (shows_all(view, graph) and not hovered and not active)
        {
            alpha = 0.35f;
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ui::Palette const& palette = ui::palette();
        float const rounding = ui::scaled(5.0f);
        dl->AddRectFilled(at, map_vec(map.max), map_alpha(palette.bar, 0.92f * alpha), rounding);

        for (auto const& l : doc.graph.links())
        {
            auto const from = boxes.find(l.from.node);
            auto const to   = boxes.find(l.to.node);
            if (from == boxes.end() or to == boxes.end())
            {
                continue;
            }
            Point const a{ from->second.max.x, from->second.centre().y };
            Point const b{ to->second.min.x, to->second.centre().y };
            dl->AddLine(map_vec(t.to_map(a)), map_vec(t.to_map(b)), map_alpha(palette.dim, 0.6f * alpha), 1.0f);
        }

        std::unordered_map<NodeId, Diagnostic::Severity> const problems = map_problems(doc);
        std::unordered_map<NodeId, std::size_t> const probes = map_probes(doc);
        auto const selection = doc.editor.selection_ids();
        float const ring = ui::scaled(1.5f);
        float const least = ui::scaled(3.0f);
        for (canvas::Node const& cn : nodes)
        {
            Box b = t.to_map(boxes[NodeId(cn.id.v)]);
            b.max.x = std::max(b.max.x, b.min.x + least);
            b.max.y = std::max(b.max.y, b.min.y + least);
            ImVec2 const lo = map_vec(b.min);
            ImVec2 const hi = map_vec(b.max);

            NodeId const id = NodeId(cn.id.v);
            Node const*  n  = doc.graph.find_node(id);
            ImU32 colour = map_alpha(cn.header_color, 0.6f);
            float shade  = 0.85f;
            if (n != nullptr)
            {
                colour = palette.dim;
                std::optional<rgba> const home = stage_colour(doc.graph, n->stage);
                if (home.has_value())
                {
                    colour = to_imu32(*home);
                }
                if (not node_active_in_stage(*n, doc.current_stage))
                {
                    shade = 0.25f;
                }
            }
            dl->AddRectFilled(lo, hi, map_alpha(colour, shade * alpha), ui::scaled(1.5f));

            auto const problem = problems.find(id);
            if (problem != problems.end())
            {
                dl->AddRect(ImVec2{ lo.x - ring, lo.y - ring }, ImVec2{ hi.x + ring, hi.y + ring },
                            map_alpha(ui::tone_colour(ui::severity_tone(problem->second)), alpha),
                            ui::scaled(2.0f), 0, ring);
            }
            if (std::find(selection.begin(), selection.end(), cn.id) != selection.end())
            {
                float const out = 2.0f * ring;
                dl->AddRect(ImVec2{ lo.x - out, lo.y - out }, ImVec2{ hi.x + out, hi.y + out },
                            map_alpha(palette.ink, alpha), ui::scaled(2.5f), 0, ring);
            }
            auto const probe = probes.find(id);
            if (probe != probes.end())
            {
                ImU32 const c = palette.channels[probe->second % palette.channels.size()];
                dl->AddCircleFilled(ImVec2{ hi.x, lo.y }, ui::scaled(2.5f), map_alpha(c, alpha));
            }
        }

        if (view_map.width() > 0.0f and view_map.height() > 0.0f)
        {
            dl->AddRectFilled(map_vec(view_map.min), map_vec(view_map.max), map_alpha(palette.accent, 0.10f * alpha));
            dl->AddRect(map_vec(view_map.min), map_vec(view_map.max), map_alpha(palette.accent, alpha),
                        ui::scaled(2.0f), 0, ui::scaled(1.5f));
        }
        dl->AddRect(at, map_vec(map.max), map_alpha(palette.line, alpha), rounding);

        if (hovered or active)
        {
            char caption[48];
            std::snprintf(caption, sizeof(caption), "%d%%  drag or wheel", int(vp.zoom * 100.0f + 0.5f));
            ImVec2 const pad{ ui::scaled(6.0f), ui::scaled(3.0f) };
            dl->AddText(ImVec2{ at.x + pad.x, at.y + pad.y }, palette.muted, caption);
        }
        ImGui::EndChild();
        return hovered or active;
    }
}
