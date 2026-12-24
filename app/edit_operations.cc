#include <algorithm>
#include <cstddef>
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
#include "piper/app/problem_fix.h"
#include "piper/canvas/cull.h"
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
        struct Target
        {
            NodeId       id;
            Point        pos;
            canvas::Aabb box;
        };
        std::vector<Target> targets;
        for (canvas::Node const& cn : doc.adapter.nodes())
        {
            Node const* n = doc.graph.find_node(cn.id.v);
            if (n != nullptr and doc.editor.selected(cn.id))
            {
                targets.push_back({ n->id, n->pos, canvas::node_aabb(cn, doc.editor.layout()) });
            }
        }
        if (targets.size() < 2)
        {
            return;
        }
        canvas::Aabb bounds = targets.front().box;
        ImVec2 mean{ 0.0f, 0.0f };
        for (Target const& t : targets)
        {
            bounds = bounds.joined(t.box);
            mean.x += t.box.centre().x / float(targets.size());
            mean.y += t.box.centre().y / float(targets.size());
        }

        doc.command_stack.open_group();
        for (Target const& t : targets)
        {
            Point np = t.pos;
            switch (mode)
            {
                case AlignMode::Left:    { np.x += bounds.min.x - t.box.min.x; break; }
                case AlignMode::Right:   { np.x += bounds.max.x - t.box.max.x; break; }
                case AlignMode::Top:     { np.y += bounds.min.y - t.box.min.y; break; }
                case AlignMode::Bottom:  { np.y += bounds.max.y - t.box.max.y; break; }
                case AlignMode::CenterH: { np.y += mean.y - t.box.centre().y; break; }
                case AlignMode::CenterV: { np.x += mean.x - t.box.centre().x; break; }
            }
            if (np != t.pos)
            {
                doc.command_stack.push(std::make_unique<MoveNodeCommand>(t.id, np), doc.graph);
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
        std::unordered_set<NodeId> sel;
        sel.reserve(ids.size());
        for (auto const& cid : ids)
        {
            sel.insert(NodeId(cid.v));
        }

        Point origin{ std::numeric_limits<float>::max(),
                      std::numeric_limits<float>::max() };
        Clipboard copied;
        for (auto id : sel)
        {
            if (Label const* l = doc.graph.find_label(id))
            {
                copied.labels.push_back(*l);
                origin = Point{ std::min(origin.x, l->pos.x), std::min(origin.y, l->pos.y) };
            }
            if (Node const* n = doc.graph.find_node(id))
            {
                copied.nodes.push_back(ClipboardEntry{ *n, doc.graph.node_modes(id) });
                origin = Point{ std::min(origin.x, n->pos.x), std::min(origin.y, n->pos.y) };
            }
        }
        if (copied.nodes.empty() and copied.labels.empty())
        {
            return;
        }
        copied.origin = origin;
        for (auto const& l : doc.graph.links())
        {
            if (sel.count(l.from.node) and sel.count(l.to.node))
            {
                copied.internal_links.push_back(l);
            }
        }
        clipboard_ = std::move(copied);
    }

    bool MainWindow::paste_from_clipboard(Document& doc, ImVec2 const& at_canvas)
    {
        if (clipboard_.nodes.empty() and clipboard_.labels.empty())
        {
            return false;
        }
        std::unordered_map<NodeId, NodeId> id_map;
        auto const pasted_at = [&](Point pos)
        {
            return Point{ at_canvas.x + pos.x - clipboard_.origin.x, at_canvas.y + pos.y - clipboard_.origin.y };
        };

        for (Label const& l : clipboard_.labels)
        {
            bool const joins_group = not l.name.empty()
                                     and std::ranges::find(doc.graph.labels(), l.name, &Label::name) != doc.graph.labels().end();
            auto cmd = std::make_unique<AddLabelCommand>(l.kind, l.name, pasted_at(l.pos));
            AddLabelCommand const& added = *cmd;
            doc.command_stack.push(std::move(cmd), doc.graph);
            id_map[l.id] = added.label_id();
            if (not joins_group)
            {
                doc.command_stack.push(std::make_unique<SetLabelColorCommand>(added.label_id(), l.color), doc.graph);
            }
        }

        for (auto const& e : clipboard_.nodes)
        {
            NodeType const* nt = registry_.find(e.node.type);
            if (nt == nullptr)
            {
                log(Diagnostic::Severity::Warning,
                    "'" + e.node.name + "' not pasted: unknown type '" + e.node.type + "'");
                continue;
            }
            std::vector<Attribute> attrs = e.node.attrs;
            for (Attribute& a : attrs)
            {
                if (is_external(a.role) and not a.value.empty() and external_name_used(doc.graph, a.role, a.value))
                {
                    log(Diagnostic::Severity::Warning, "'" + e.node.name + "' pasted without its external name: '"
                                                           + a.value + "' is already used");
                    a.value.clear();
                }
            }
            auto cmd = std::make_unique<AddNodeCommand>(
                *nt, e.node.name, e.node.stage, pasted_at(e.node.pos));
            AddNodeCommand* raw = cmd.get();
            doc.command_stack.push(std::move(cmd), doc.graph);
            NodeId const new_id = raw->node_id();
            id_map[e.node.id] = new_id;

            if (doc.graph.find_node(new_id)->modes != e.node.modes)
            {
                doc.command_stack.push(std::make_unique<SetNodeModesCommand>(new_id, e.node.modes), doc.graph);
            }

            if (not e.node.note.empty())
            {
                doc.command_stack.push(std::make_unique<SetNodeNoteCommand>(new_id, e.node.note), doc.graph);
            }

            for (auto const& a : attrs)
            {
                if (a.role == AttributeSpec::Role::Member or is_external(a.role))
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
