#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "piper/app/main_window.h"
#include "piper/app/panels/mode_picker.h"
#include "piper/app/profile_summary.h"
#include "piper/app/ui.h"
#include "piper/commands.h"
#include "piper/observed.h"

namespace piper::studio
{
    // The "Add node" menu tree. A node type's `category` is a '/'-
    // delimited path, so users grouping their own node packs (e.g.
    // "hal/motor") get nested submenus. Empty category -> the type
    // sits at the root level. std::map keeps submenus name-sorted.
    struct AddNodeMenuTree
    {
        std::map<std::string, AddNodeMenuTree> children;
        std::vector<piper::NodeType const*>    types;
    };

    void sort_add_node_tree(AddNodeMenuTree& tree)
    {
        std::sort(tree.types.begin(), tree.types.end(),
                  [](piper::NodeType const* a, piper::NodeType const* b)
                  {
                      return a->type < b->type;
                  });
        for (auto& kv : tree.children)
        {
            sort_add_node_tree(kv.second);
        }
    }

    AddNodeMenuTree build_add_node_tree(
        std::vector<piper::NodeType const*> const& types)
    {
        AddNodeMenuTree root;
        for (auto const* nt : types)
        {
            AddNodeMenuTree* cur = &root;
            std::string_view const cat = nt->category;
            std::size_t start = 0;
            while (start < cat.size())
            {
                std::size_t const slash = cat.find('/', start);
                std::size_t end = cat.size();
                if (slash != std::string_view::npos)
                {
                    end = slash;
                }
                std::string_view const seg = cat.substr(start, end - start);
                if (not seg.empty())
                {
                    cur = &cur->children[std::string(seg)];
                }
                if (slash == std::string_view::npos)
                {
                    break;
                }
                start = slash + 1;
            }
            cur->types.push_back(nt);
        }
        sort_add_node_tree(root);
        return root;
    }

    // Returns the type the user clicked this frame, or nullptr. The
    // caller owns node creation so this stays free of Document state.
    piper::NodeType const* draw_add_node_tree(AddNodeMenuTree const& tree)
    {
        piper::NodeType const* chosen = nullptr;
        for (auto const* nt : tree.types)
        {
            if (ImGui::MenuItem(nt->type.c_str()))
            {
                chosen = nt;
            }
        }
        if (not tree.types.empty() and not tree.children.empty())
        {
            ImGui::Separator();
        }
        for (auto const& kv : tree.children)
        {
            if (ImGui::BeginMenu(kv.first.c_str()))
            {
                piper::NodeType const* const c = draw_add_node_tree(kv.second);
                if (c != nullptr)
                {
                    chosen = c;
                }
                ImGui::EndMenu();
            }
        }
        return chosen;
    }

    void MainWindow::add_node_at(Document& doc,
                                  piper::NodeType const& type,
                                  ImVec2 const&         canvas_pos)
    {
        std::string base = type.type;
        std::string name = base;
        int counter = 1;
        while (true)
        {
            bool clash = false;
            for (auto const& n : doc.graph.nodes())
            {
                if (n.name == name)
                {
                    clash = true;
                    break;
                }
            }
            if (not clash)
            {
                break;
            }
            name = base + "_" + std::to_string(counter++);
        }

        Point const pos{ canvas_pos.x, canvas_pos.y };
        doc.edit(std::make_unique<AddNodeCommand>(type, name, doc.current_stage, pos));
    }

    void MainWindow::draw_context_menu(Document& doc, canvas::NodeId hovered, ImVec2 const& canvas_pos)
    {
        if (canvas::PinId const cpin = doc.editor.context_menu_pin();
            cpin != canvas::invalid_pin_id)
        {
            PinRef const ref = doc.adapter.pin_id_to_ref(cpin);
            if (not ref.attr.empty())
            {
                if (ImGui::MenuItem("Flip pin side"))
                {
                    bool cur = false;
                    if (Node const* n = doc.graph.find_node(ref.node); n != nullptr)
                    {
                        if (Attribute const* a = n->find_attr(ref.attr); a != nullptr)
                        {
                            cur = a->flip_side;
                        }
                    }
                    doc.edit(std::make_unique<SetPinFlipSideCommand>(ref.node, ref.attr, not cur));
                }
                ImGui::Separator();
            }
        }

        if (hovered == canvas::invalid_node_id)
        {
            AnnotationId hovered_anno = invalid_annotation_id;
            for (auto const& a : doc.graph.annotations())
            {
                if (canvas_pos.x >= a.pos.x and canvas_pos.x < a.pos.x + a.size.x
                    and canvas_pos.y >= a.pos.y and canvas_pos.y < a.pos.y + a.size.y)
                {
                    hovered_anno = a.id;
                    break;
                }
            }
            if (hovered_anno != invalid_annotation_id)
            {
                Annotation const* a = doc.graph.find_annotation(hovered_anno);
                if (a != nullptr)
                {
                    ImGui::Text("Annotation");
                    ImGui::Separator();
                    if (ImGui::MenuItem("Edit..."))
                    {
                        doc.popup.editing_annotation = hovered_anno;
                    }
                    if (ImGui::MenuItem("Delete annotation"))
                    {
                        doc.edit(std::make_unique<DeleteAnnotationCommand>(hovered_anno));
                    }
                    return;
                }
            }

            if (ImGui::MenuItem("Add annotation"))
            {
                Annotation a;
                a.pos  = Point{ canvas_pos.x, canvas_pos.y };
                a.text = "Note";
                doc.edit(std::make_unique<AddAnnotationCommand>(a));
            }

            if (ImGui::BeginMenu("Add label"))
            {
                if (ImGui::MenuItem("Source"))
                {
                    doc.edit(std::make_unique<AddLabelCommand>(
                        LabelKind::In, std::string{},
                        Point{ canvas_pos.x, canvas_pos.y }));
                }
                if (ImGui::MenuItem("Sink"))
                {
                    doc.edit(std::make_unique<AddLabelCommand>(
                        LabelKind::Out, std::string{},
                        Point{ canvas_pos.x, canvas_pos.y }));
                }
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Add node"))
            {
                AddNodeMenuTree const tree = build_add_node_tree(registry_.all());
                if (piper::NodeType const* nt = draw_add_node_tree(tree))
                {
                    add_node_at(doc, *nt, canvas_pos);
                }
                ImGui::EndMenu();
            }
            return;
        }

        // Label: separate context-menu path. Labels share the
        // NodeId space with nodes; check labels before falling
        // through to the node menu.
        if (Label const* lbl = doc.graph.find_label(NodeId(hovered.v));
            lbl != nullptr)
        {
            char const* label_title = "(unnamed)";
            if (not lbl->name.empty()) { label_title = lbl->name.c_str(); }
            ImGui::Text("Label: %s", label_title);
            ImGui::Separator();
            if (ImGui::MenuItem("Delete label"))
            {
                doc.edit(std::make_unique<DeleteLabelCommand>(NodeId(hovered.v)));
            }
            return;
        }

        piper::Node const* node = doc.graph.find_node(NodeId(hovered.v));
        if (node == nullptr)
        {
            return;
        }
        ImGui::Text("Node: %s", node->name.c_str());
        ImGui::Separator();

        std::string const stage_reason = stages_blocker(doc);
        bool const stage_open = ImGui::BeginMenu("Set stage", stage_reason.empty());
        ui::reason_tooltip(stage_reason);
        if (stage_open)
        {
            bool const unset_sel = node->stage.empty();
            if (ImGui::MenuItem("(unset)", nullptr, unset_sel)
                and not unset_sel)
            {
                doc.edit(std::make_unique<SetNodeStageCommand>(node->id, std::string{}));
            }
            for (auto const& s : doc.graph.stages())
            {
                bool const sel = (s.name == node->stage);
                if (ImGui::MenuItem(s.name.c_str(), nullptr, sel)
                    and not sel)
                {
                    doc.edit(std::make_unique<SetNodeStageCommand>(node->id, s.name));
                }
            }
            ImGui::EndMenu();
        }

        if (doc.active_profile.empty())
        {
            ImGui::BeginMenu("Set mode", false);
            ui::reason_tooltip("No active profile: add one under Profiles (Edit, F1)");
        }
        else
        {
            std::string current_mode;
            if (Profile const* profile = find_profile(doc.graph, doc.active_profile))
            {
                current_mode = mode_in(*profile, node->id);
            }
            std::string menu_title = "Set mode (";
            menu_title += doc.active_profile;
            menu_title += ")";
            if (ImGui::BeginMenu(menu_title.c_str()))
            {
                if (auto picked = draw_mode_items(*node, registry_, current_mode))
                {
                    doc.edit(std::make_unique<SetNodeModeCommand>(doc.active_profile, node->id, *picked));
                }
                ImGui::EndMenu();
            }
        }
    }
}
