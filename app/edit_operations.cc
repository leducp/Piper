#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <imgui.h>

#include "piper/app/main_window.h"
#include "piper/commands.h"
#include "piper/modes.h"

namespace piper::studio
{
    std::vector<std::pair<NodeId, Point>> MainWindow::selected_node_positions(Document const& doc) const
    {
        std::vector<std::pair<NodeId, Point>> targets;
        targets.reserve(doc.editor.selection_ids().size());
        for (canvas::NodeId const cn : doc.editor.selection_ids())
        {
            Node const* n = doc.graph.find_node(NodeId(cn.v));
            if (n != nullptr)
            {
                targets.emplace_back(n->id, n->pos);
            }
        }
        return targets;
    }

    std::string MainWindow::arrange_blocker(Document const& doc, std::size_t needed) const
    {
        std::size_t const selected = selected_node_positions(doc).size();
        if (selected >= needed)
        {
            return {};
        }
        return "Select at least " + std::to_string(needed) + " nodes (" + std::to_string(selected) + " selected)";
    }

    void MainWindow::align_selection(Document& doc, AlignMode mode)
    {
        if (not arrange_blocker(doc, 2).empty())
        {
            return;
        }
        std::vector<std::pair<NodeId, Point>> const targets = selected_node_positions(doc);

        float min_x = targets.front().second.x;
        float max_x = min_x;
        float min_y = targets.front().second.y;
        float max_y = min_y;
        float sum_x = 0.0f;
        float sum_y = 0.0f;
        for (auto const& t : targets)
        {
            min_x = std::min(min_x, t.second.x);
            max_x = std::max(max_x, t.second.x);
            min_y = std::min(min_y, t.second.y);
            max_y = std::max(max_y, t.second.y);
            sum_x += t.second.x;
            sum_y += t.second.y;
        }
        float const mean_x = sum_x / float(targets.size());
        float const mean_y = sum_y / float(targets.size());

        doc.command_stack.open_group();
        for (auto const& t : targets)
        {
            Point np = t.second;
            switch (mode)
            {
                case AlignMode::Left:    { np.x = min_x;  break; }
                case AlignMode::Right:   { np.x = max_x;  break; }
                case AlignMode::Top:     { np.y = min_y;  break; }
                case AlignMode::Bottom:  { np.y = max_y;  break; }
                case AlignMode::CenterH: { np.y = mean_y; break; }
                case AlignMode::CenterV: { np.x = mean_x; break; }
            }
            if (np != t.second)
            {
                doc.command_stack.push(std::make_unique<MoveNodeCommand>(t.first, np), doc.graph);
            }
        }
        doc.command_stack.close_group();
        doc.edited();
    }

    void MainWindow::distribute_selection(Document& doc, bool horizontal)
    {
        if (not arrange_blocker(doc, 3).empty())
        {
            return;
        }
        std::vector<std::pair<NodeId, Point>> targets = selected_node_positions(doc);
        std::sort(targets.begin(), targets.end(),
                  [horizontal](auto const& a, auto const& b)
                  {
                      if (horizontal) { return a.second.x < b.second.x; }
                      return a.second.y < b.second.y;
                  });
        float start = targets.front().second.y;
        float end   = targets.back().second.y;
        if (horizontal)
        {
            start = targets.front().second.x;
            end   = targets.back().second.x;
        }
        float const step = (end - start) / float(targets.size() - 1);

        doc.command_stack.open_group();
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            Point np = targets[i].second;
            float const target = start + step * float(i);
            if (horizontal) { np.x = target; }
            else            { np.y = target; }
            if (np != targets[i].second)
            {
                doc.command_stack.push(std::make_unique<MoveNodeCommand>(targets[i].first, np), doc.graph);
            }
        }
        doc.command_stack.close_group();
        doc.edited();
    }

    void MainWindow::copy_to_clipboard(Document& doc, std::span<canvas::NodeId const> ids)
    {
        clipboard_ = Clipboard{};
        if (ids.empty())
        {
            return;
        }

        std::unordered_set<NodeId> sel;
        sel.reserve(ids.size());
        for (auto const& cid : ids)
        {
            sel.insert(NodeId(cid.v));
        }

        Point origin{ std::numeric_limits<float>::max(),
                      std::numeric_limits<float>::max() };
        bool any = false;
        for (auto id : sel)
        {
            Node const* n = doc.graph.find_node(id);
            if (n == nullptr)
            {
                continue;
            }
            any = true;
            if (n->pos.x < origin.x) { origin.x = n->pos.x; }
            if (n->pos.y < origin.y) { origin.y = n->pos.y; }
        }
        if (not any)
        {
            return;
        }
        clipboard_.origin = origin;

        for (auto id : sel)
        {
            Node const* n = doc.graph.find_node(id);
            if (n == nullptr)
            {
                continue;
            }
            ClipboardEntry e;
            e.node         = *n;
            e.relative_pos = Point{ n->pos.x - origin.x, n->pos.y - origin.y };
            e.modes        = doc.graph.node_modes(id);
            clipboard_.nodes.push_back(std::move(e));
        }
        for (auto const& l : doc.graph.links())
        {
            if (sel.count(l.from.node) and sel.count(l.to.node))
            {
                clipboard_.internal_links.push_back(l);
            }
        }
    }

    bool MainWindow::paste_from_clipboard(Document& doc, ImVec2 const& at_canvas)
    {
        if (clipboard_.nodes.empty())
        {
            return false;
        }
        std::unordered_map<NodeId, NodeId> id_map;

        for (auto const& e : clipboard_.nodes)
        {
            NodeType const* nt = registry_.find(e.node.type);
            if (nt == nullptr)
            {
                std::fprintf(stderr,
                             "paste: skipping node of unknown type '%s'\n",
                             e.node.type.c_str());
                continue;
            }
            Point const new_pos{ at_canvas.x + e.relative_pos.x,
                                 at_canvas.y + e.relative_pos.y };
            auto cmd = std::make_unique<AddNodeCommand>(
                *nt, e.node.name, e.node.stage, new_pos);
            AddNodeCommand* raw = cmd.get();
            doc.command_stack.push(std::move(cmd), doc.graph);
            NodeId const new_id = raw->node_id();
            id_map[e.node.id] = new_id;

            if (doc.graph.find_node(new_id)->modes != e.node.modes)
            {
                doc.command_stack.push(std::make_unique<SetNodeModesCommand>(new_id, e.node.modes), doc.graph);
            }

            for (auto const& a : e.node.attrs)
            {
                if (a.role == AttributeSpec::Role::Member)
                {
                    Node const*      live = doc.graph.find_node(new_id);
                    Attribute const* now  = nullptr;
                    if (live != nullptr)
                    {
                        now = live->find_attr(a.name);
                    }
                    if (now != nullptr and now->value != a.value)
                    {
                        doc.command_stack.push(std::make_unique<SetAttributeValueCommand>(new_id, a.name, a.value), doc.graph);
                    }
                    for (auto const& [mode, value] : a.mode_overloads)
                    {
                        doc.command_stack.push(std::make_unique<SetModeOverloadCommand>(new_id, a.name, mode, value), doc.graph);
                    }
                }
                if (not piper::is_pin(a.role) or a.stages.empty())
                {
                    continue;
                }
                doc.command_stack.push(std::make_unique<SetAttributeStagesCommand>(new_id, a.name, a.stages), doc.graph);
            }

            Node const* pasted = doc.graph.find_node(new_id);
            if (pasted == nullptr)
            {
                continue;
            }
            Node const copy = *pasted;
            std::string const first = modes_of(copy, registry_).front();
            for (auto const& [profile, current] : doc.graph.node_modes(new_id))
            {
                std::string wanted = first;
                for (auto const& [source_profile, source_mode] : e.modes)
                {
                    if (source_profile == profile and accepts_mode(copy, registry_, source_mode))
                    {
                        wanted = source_mode;
                        break;
                    }
                }
                if (wanted != current)
                {
                    doc.command_stack.push(std::make_unique<SetNodeModeCommand>(profile, new_id, wanted), doc.graph);
                }
            }
        }

        for (auto const& l : clipboard_.internal_links)
        {
            auto const it_from = id_map.find(l.from.node);
            auto const it_to   = id_map.find(l.to.node);
            if (it_from == id_map.end() or it_to == id_map.end())
            {
                continue;
            }
            PinRef nf{ it_from->second, l.from.attr };
            PinRef nt{ it_to->second,   l.to.attr };
            doc.command_stack.push(std::make_unique<CreateLinkCommand>(nf, nt, l.data_type), doc.graph);
        }
        return true;
    }
}
