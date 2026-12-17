#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <imgui.h>
#include <imgui_stdlib.h>
#include <portable-file-dialogs.h>

#include "piper/app/main_window.h"

#include "piper/app/autosave.h"
#include "piper/app/bundled_fonts.h"
#include "piper/app/bundled_licenses.h"
#include "piper/app/live_engine.h"
#include "piper/app/load_diagnostics.h"
#include "piper/app/minimap.h"
#include "piper/app/panels/mode_picker.h"
#include "piper/app/node_packs.h"
#include "piper/app/project_license.h"
#include "piper/app/rate_view.h"
#include "piper/app/scalar_type.h"
#include "piper/app/settings.h"
#include "piper/app/bundled_theme.h"
#include "piper/app/theme_loader.h"
#include "piper/app/ui.h"
#include "piper/builtin_nodes.h"
#include "piper/builtin_types.h"
#include "piper/canvas/event.h"
#include "piper/commands.h"
#include "piper/connect.h"
#include "piper/modes.h"
#include "piper/serialize_v2.h"

namespace piper::studio
{
    // Native dialogs interpret the second argument as a path-to-open-at.
    // A relative file path like "examples/foo.piper" confuses some
    // platforms' OS dialogs (gtk shows weird URI prefixes). Convert to
    // an absolute parent directory; fall back to cwd when the path is
    // empty or invalid.
    std::string dialog_start_dir(std::string const& reference)
    {
        std::error_code ec;
        if (reference.empty())
        {
            auto cwd = std::filesystem::current_path(ec);
            if (ec)
            {
                return std::string{};
            }
            return cwd.string();
        }
        auto abs = std::filesystem::absolute(reference, ec);
        if (ec)
        {
            return std::string{};
        }
        return abs.parent_path().string();
    }

    // Empty when `path` can be opened.
    std::string open_file_blocker(std::string const& path)
    {
        std::error_code ec;
        if (not std::filesystem::exists(path, ec))
        {
            return "File not found";
        }
        return {};
    }

    std::vector<std::string> scan_system_fonts()
    {
        std::vector<std::filesystem::path> roots;
        char const* home = std::getenv("HOME");
        if (home != nullptr)
        {
            roots.emplace_back(std::string(home) + "/.local/share/fonts");
            roots.emplace_back(std::string(home) + "/.fonts");
        }
        roots.emplace_back("/usr/share/fonts");
        roots.emplace_back("/usr/local/share/fonts");

        std::vector<std::string> out;
        for (auto const& root : roots)
        {
            std::error_code ec;
            if (not std::filesystem::is_directory(root, ec))
            {
                continue;
            }
            for (auto it = std::filesystem::recursive_directory_iterator(
                     root, std::filesystem::directory_options::skip_permission_denied, ec);
                 not ec and it != std::filesystem::recursive_directory_iterator{};
                 it.increment(ec))
            {
                auto const& p = it->path();
                auto const ext = p.extension().string();
                if (ext == ".ttf" or ext == ".otf"
                    or ext == ".TTF" or ext == ".OTF")
                {
                    out.push_back(p.string());
                }
            }
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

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
        doc.dirty = true;
        doc.lint_dirty = true;
        doc.adapter.rebuild();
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
        doc.dirty = true;
        doc.lint_dirty = true;
        doc.adapter.rebuild();
    }

    void MainWindow::poll_autosave()
    {
        constexpr auto interval = std::chrono::seconds(30);
        auto const now = std::chrono::steady_clock::now();
        if (now - autosave_last_check_ < std::chrono::seconds(5))
        {
            return;
        }
        autosave_last_check_ = now;
        for (auto& doc : documents_)
        {
            if (not doc->dirty)
            {
                continue;
            }
            if (doc->last_autosave_at.time_since_epoch().count() == 0
                or now - doc->last_autosave_at >= interval)
            {
                autosave_write(*doc);
            }
        }
    }

    void MainWindow::refresh_after_pack_load()
    {
        for (auto& doc : documents_)
        {
            // First pass: collect nodes whose saved type now resolves
            // and drop their UnknownNodeType diagnostic. Second pass:
            // run check_attribute_drift on each so AttributeMissing /
            // AttributeAdded / AttributeDrift diagnostics that would
            // have been emitted at load (had the type been known)
            // surface now without a reload.
            std::vector<NodeId> resolved_ids;
            auto const remove_resolved = [&](Diagnostic const& d)
            {
                if (d.kind != Diagnostic::Kind::UnknownNodeType)
                {
                    return false;
                }
                Node const* n = doc->graph.find_node(d.node_id);
                if (n == nullptr) { return false; }
                if (registry_.find(n->type) == nullptr) { return false; }
                resolved_ids.push_back(d.node_id);
                return true;
            };
            std::size_t const before = doc->load_diagnostics.size();
            doc->load_diagnostics.erase(
                std::remove_if(doc->load_diagnostics.begin(),
                                doc->load_diagnostics.end(),
                                remove_resolved),
                doc->load_diagnostics.end());
            for (NodeId id : resolved_ids)
            {
                Node const* n = doc->graph.find_node(id);
                if (n == nullptr) { continue; }
                NodeType const* spec = registry_.find(n->type);
                if (spec == nullptr) { continue; }
                piper::v2::check_attribute_drift(*n, *spec, doc->load_diagnostics);
            }
            if (doc->load_diagnostics.size() != before
                or not resolved_ids.empty())
            {
                doc->lint_dirty = true;
                doc->adapter.rebuild();
            }
        }
    }

    void MainWindow::touch_recent_file(std::string const& path)
    {
        if (path.empty())
        {
            return;
        }
        std::error_code ec;
        std::string const abs = std::filesystem::absolute(path, ec).string();
        std::string key = abs;
        if (ec)
        {
            key = path;
        }
        recent_files_.erase(
            std::remove(recent_files_.begin(), recent_files_.end(), key),
            recent_files_.end());
        recent_files_.insert(recent_files_.begin(), key);
        constexpr std::size_t cap = 10;
        if (recent_files_.size() > cap)
        {
            recent_files_.resize(cap);
        }
        Settings s;
        s.recent_files = recent_files_;
        save_settings(s);
    }

    void MainWindow::log(Diagnostic::Severity severity, std::string message)
    {
        log_.add(severity, std::move(message));
    }

    MainWindow::MainWindow(float dpi_scale)
    {
        if (dpi_scale > 0.0f)
        {
            dpi_scale_ = dpi_scale;
        }
        layouts_[std::size_t(Workspace::Run)].inspector_open = false;
        layouts_[std::size_t(Workspace::Check)].side_width   = 380.0f;
        for (auto& layout : layouts_)
        {
            layout.side_width      *= dpi_scale_;
            layout.inspector_width *= dpi_scale_;
            layout.dock_height     *= dpi_scale_;
            layout.inputs_width    *= dpi_scale_;
            layout.inputs_height   *= dpi_scale_;
        }
        register_builtin_nodes(registry_);
        piper::engine::register_builtin_steps(step_registry_);
        // External node packs from $XDG_CONFIG_HOME/piper/nodes (or
        // $HOME/.config/piper/nodes). Builtins win on duplicate names.
        {
            NodePackLoadResult const r = auto_load_node_packs(registry_);
            if (r.added > 0)
            {
                log(Diagnostic::Severity::Info,
                    "Loaded " + std::to_string(r.added)
                    + " external node type(s)");
            }
            for (auto const& w : r.warnings)
            {
                log(Diagnostic::Severity::Warning, w);
            }
            for (auto const& e : r.errors)
            {
                log(Diagnostic::Severity::Error, e);
            }
        }
        try_load_theme();

        Settings const s = load_settings();
        if (s.recent_files.has_value())
        {
            recent_files_ = *s.recent_files;
        }
        if (s.font_path.has_value())
        {
            theme_.font_path = *s.font_path;
        }
        if (s.font_size.has_value())
        {
            theme_.font_size = *s.font_size;
        }
        if (not theme_.font_path.empty()
            and not theme_.font_path.starts_with("bundled:"))
        {
            std::error_code ec;
            if (not std::filesystem::exists(theme_.font_path, ec))
            {
                log(Diagnostic::Severity::Warning,
                    "Saved font '" + theme_.font_path
                    + "' not found, using default");
                theme_.font_path.clear();
                Settings cleared;
                cleared.font_path = theme_.font_path;
                cleared.font_size = theme_.font_size;
                save_settings(cleared);
            }
        }

        apply_current_theme();

        autosave_pending_ = scan_autosave_dir();
        if (not autosave_pending_.empty())
        {
            autosave_recovery_open_ = true;
        }
    }

    Document* MainWindow::active()
    {
        if (active_doc_idx_ < 0
            or active_doc_idx_ >= int(documents_.size()))
        {
            return nullptr;
        }
        return documents_[active_doc_idx_].get();
    }

    Document const* MainWindow::active() const
    {
        if (active_doc_idx_ < 0
            or active_doc_idx_ >= int(documents_.size()))
        {
            return nullptr;
        }
        return documents_[active_doc_idx_].get();
    }

    std::vector<Diagnostic> const& MainWindow::diagnostics() const
    {
        static std::vector<Diagnostic> const empty{};
        Document const* d = active();
        if (d == nullptr)
        {
            return empty;
        }
        return d->diagnostics;
    }

    Document& MainWindow::add_untitled_document()
    {
        auto doc = std::make_unique<Document>(theme_, registry_);
        doc->session_id = next_session_id_++;
        wire_document_callbacks(*doc);
        doc->editor.set_style(canvas_style_);
        doc->editor.set_layout(canvas_layout_);
        doc->adapter.set_colour_by(colour_by_);
        doc->adapter.rebuild();
        Document& ref = *doc;
        documents_.push_back(std::move(doc));
        active_doc_idx_ = int(documents_.size()) - 1;
        ++next_untitled_id_;
        return ref;
    }

    ImU32 to_im_alpha(rgba c, float alpha_mul)
    {
        uint32_t r = c.r();
        uint32_t g = c.g();
        uint32_t b = c.b();
        uint32_t a = uint32_t(float(c.a()) * alpha_mul);
        if (a > 255u) { a = 255u; }
        return IM_COL32(r, g, b, a);
    }

    // Visit named external I/O attributes of the requested role.
    template<typename Fn>
    void for_each_external(piper::Graph const& graph, AttributeSpec::Role role, Fn&& fn)
    {
        for (auto const& n : graph.nodes())
        {
            for (auto const& a : n.attrs)
            {
                if (a.role == role and not a.value.empty())
                {
                    fn(n, a);
                }
            }
        }
    }

    template<typename T>
    ImGuiDataType imgui_data_type()
    {
        if      constexpr (std::is_same_v<T, float>)    { return ImGuiDataType_Float;  }
        else if constexpr (std::is_same_v<T, double>)   { return ImGuiDataType_Double; }
        else if constexpr (std::is_same_v<T, int8_t>)   { return ImGuiDataType_S8;     }
        else if constexpr (std::is_same_v<T, int16_t>)  { return ImGuiDataType_S16;    }
        else if constexpr (std::is_same_v<T, int32_t>)  { return ImGuiDataType_S32;    }
        else if constexpr (std::is_same_v<T, int64_t>)  { return ImGuiDataType_S64;    }
        else if constexpr (std::is_same_v<T, uint8_t>)  { return ImGuiDataType_U8;     }
        else if constexpr (std::is_same_v<T, uint16_t>) { return ImGuiDataType_U16;    }
        else if constexpr (std::is_same_v<T, uint32_t>) { return ImGuiDataType_U32;    }
        else if constexpr (std::is_same_v<T, uint64_t>) { return ImGuiDataType_U64;    }
        else
        {
            static_assert(sizeof(T) == 0, "imgui_data_type<T>: unsupported T");
        }
    }

    // Reads back the slider field that carries T, saturating rather
    // than wrapping so a stored value from a wider sibling type cannot
    // reappear as garbage after the user retypes a pin.
    template<typename T>
    T live_value_as(LiveInputValue const& v)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            return static_cast<T>(v.as_double);
        }
        else if constexpr (std::is_signed_v<T>)
        {
            int64_t const lo = static_cast<int64_t>(std::numeric_limits<T>::min());
            int64_t const hi = static_cast<int64_t>(std::numeric_limits<T>::max());
            if (v.as_signed < lo) { return std::numeric_limits<T>::min(); }
            if (v.as_signed > hi) { return std::numeric_limits<T>::max(); }
            return static_cast<T>(v.as_signed);
        }
        else
        {
            uint64_t const hi = static_cast<uint64_t>(std::numeric_limits<T>::max());
            if (v.as_unsigned > hi) { return std::numeric_limits<T>::max(); }
            return static_cast<T>(v.as_unsigned);
        }
    }

    template<typename T>
    void live_value_store(LiveInputValue& v, T value)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            v.as_double = static_cast<double>(value);
        }
        else if constexpr (std::is_signed_v<T>)
        {
            v.as_signed = static_cast<int64_t>(value);
        }
        else
        {
            v.as_unsigned = static_cast<uint64_t>(value);
        }
    }

    // Slider bound off a min/max Member string. Parses in the widest
    // representation for T's signedness class, then saturates, so a
    // bound outside T's range clamps instead of wrapping.
    template<typename T>
    T parse_bound(char const* text, T fallback)
    {
        try
        {
            LiveInputValue v;
            if constexpr (std::is_floating_point_v<T>)
            {
                v.as_double = std::stod(text);
            }
            else if constexpr (std::is_signed_v<T>)
            {
                v.as_signed = std::stoll(text);
            }
            else
            {
                std::string_view const s{text};
                std::size_t const first = s.find_first_not_of(" \t");
                if (first != std::string_view::npos and s[first] == '-')
                {
                    return T{0};
                }
                v.as_unsigned = std::stoull(text);
            }
            return live_value_as<T>(v);
        }
        catch (std::exception const&)
        {
            return fallback;
        }
    }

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
                    std::optional<float> const latest = dp->scope.capture.latest(a.value);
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
                    ImU32 const fill   = to_im_alpha(a.color, 1.0f);
                    ImU32 const border = to_im_alpha(a.color.with_alpha(0xFF), 1.0f);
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
            if (canvas::PinId const cpin = dp->editor.context_menu_pin();
                cpin != canvas::invalid_pin_id)
            {
                PinRef const ref = dp->adapter.pin_id_to_ref(cpin);
                if (not ref.attr.empty())
                {
                    if (ImGui::MenuItem("Flip pin side"))
                    {
                        bool cur = false;
                        if (Node const* n = dp->graph.find_node(ref.node); n != nullptr)
                        {
                            if (Attribute const* a = n->find_attr(ref.attr); a != nullptr)
                            {
                                cur = a->flip_side;
                            }
                        }
                        dp->command_stack.push(
                            std::make_unique<SetPinFlipSideCommand>(ref.node, ref.attr, not cur),
                            dp->graph);
                        dp->adapter.rebuild();
                        dp->dirty = true;
                    }
                    ImGui::Separator();
                }
            }

            if (hovered == canvas::invalid_node_id)
            {
                AnnotationId hovered_anno = invalid_annotation_id;
                for (auto const& a : dp->graph.annotations())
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
                    Annotation const* a = dp->graph.find_annotation(hovered_anno);
                    if (a != nullptr)
                    {
                        ImGui::Text("Annotation");
                        ImGui::Separator();
                        if (ImGui::MenuItem("Edit..."))
                        {
                            dp->popup.editing_annotation = hovered_anno;
                        }
                        if (ImGui::MenuItem("Delete annotation"))
                        {
                            dp->command_stack.push(std::make_unique<DeleteAnnotationCommand>(hovered_anno), dp->graph);
                            dp->dirty      = true;
                            dp->lint_dirty = true;
                        }
                        return;
                    }
                }

                if (ImGui::MenuItem("Add annotation"))
                {
                    Annotation a;
                    a.pos  = Point{ canvas_pos.x, canvas_pos.y };
                    a.text = "Note";
                    dp->command_stack.push(std::make_unique<AddAnnotationCommand>(a), dp->graph);
                    dp->dirty      = true;
                    dp->lint_dirty = true;
                }

                if (ImGui::BeginMenu("Add label"))
                {
                    if (ImGui::MenuItem("Source"))
                    {
                        dp->command_stack.push(std::make_unique<AddLabelCommand>(
                            LabelKind::In, std::string{},
                            Point{ canvas_pos.x, canvas_pos.y }), dp->graph);
                        dp->dirty      = true;
                        dp->lint_dirty = true;
                        dp->adapter.rebuild();
                    }
                    if (ImGui::MenuItem("Sink"))
                    {
                        dp->command_stack.push(std::make_unique<AddLabelCommand>(
                            LabelKind::Out, std::string{},
                            Point{ canvas_pos.x, canvas_pos.y }), dp->graph);
                        dp->dirty      = true;
                        dp->lint_dirty = true;
                        dp->adapter.rebuild();
                    }
                    ImGui::EndMenu();
                }

                if (ImGui::BeginMenu("Add node"))
                {
                    AddNodeMenuTree const tree = build_add_node_tree(registry_.all());
                    if (piper::NodeType const* nt = draw_add_node_tree(tree))
                    {
                        add_node_at(*dp, *nt, canvas_pos);
                    }
                    ImGui::EndMenu();
                }

                ImGui::Separator();
                ImGui::TextDisabled("Display stage");
                bool const all_selected = dp->current_stage.empty();
                if (ImGui::MenuItem("(all)", nullptr, all_selected) and not all_selected)
                {
                    dp->current_stage.clear();
                    dp->adapter.set_current_stage(dp->current_stage);
                    dp->adapter.rebuild();
                }
                for (auto const& s : dp->graph.stages())
                {
                    bool const sel = (s.name == dp->current_stage);
                    if (ImGui::MenuItem(s.name.c_str(), nullptr, sel) and not sel)
                    {
                        dp->current_stage = s.name;
                        dp->adapter.set_current_stage(dp->current_stage);
                        dp->adapter.rebuild();
                    }
                }
                return;
            }

            // Label: separate context-menu path. Labels share the
            // NodeId space with nodes; check labels before falling
            // through to the node menu.
            if (Label const* lbl = dp->graph.find_label(NodeId(hovered.v));
                lbl != nullptr)
            {
                char const* label_title = "(unnamed)";
                if (not lbl->name.empty()) { label_title = lbl->name.c_str(); }
                ImGui::Text("Label: %s", label_title);
                ImGui::Separator();
                if (ImGui::MenuItem("Delete label"))
                {
                    dp->command_stack.push(std::make_unique<DeleteLabelCommand>(NodeId(hovered.v)), dp->graph);
                    dp->dirty      = true;
                    dp->lint_dirty = true;
                    dp->adapter.rebuild();
                }
                return;
            }

            piper::Node const* node = dp->graph.find_node(NodeId(hovered.v));
            if (node == nullptr)
            {
                return;
            }
            ImGui::Text("Node: %s", node->name.c_str());
            ImGui::Separator();

            std::string const stage_reason = stages_blocker(*dp);
            bool const stage_open = ImGui::BeginMenu("Set stage", stage_reason.empty());
            ui::reason_tooltip(stage_reason);
            if (stage_open)
            {
                bool const unset_sel = node->stage.empty();
                if (ImGui::MenuItem("(unset)", nullptr, unset_sel)
                    and not unset_sel)
                {
                    dp->command_stack.push(std::make_unique<SetNodeStageCommand>(
                        node->id, std::string{}), dp->graph);
                    dp->dirty      = true;
                    dp->lint_dirty = true;
                    dp->adapter.rebuild();
                }
                for (auto const& s : dp->graph.stages())
                {
                    bool const sel = (s.name == node->stage);
                    if (ImGui::MenuItem(s.name.c_str(), nullptr, sel)
                        and not sel)
                    {
                        dp->command_stack.push(std::make_unique<SetNodeStageCommand>(
                            node->id, s.name), dp->graph);
                        dp->dirty      = true;
                        dp->lint_dirty = true;
                        dp->adapter.rebuild();
                    }
                }
                ImGui::EndMenu();
            }

            if (dp->active_profile.empty())
            {
                ImGui::BeginMenu("Set mode", false);
                ui::reason_tooltip("No active profile: add one under Profiles (Edit, F1)");
            }
            else
            {
                std::string current_mode;
                for (auto const& mp : dp->graph.profiles())
                {
                    if (mp.name != dp->active_profile)
                    {
                        continue;
                    }
                    auto const it = mp.per_node.find(node->id);
                    if (it != mp.per_node.end())
                    {
                        current_mode = it->second;
                    }
                    break;
                }

                std::string menu_title = "Set mode (";
                menu_title += dp->active_profile;
                menu_title += ")";
                if (ImGui::BeginMenu(menu_title.c_str()))
                {
                    if (auto picked = draw_mode_items(*node, registry_, current_mode))
                    {
                        dp->command_stack.push(std::make_unique<SetNodeModeCommand>(
                            dp->active_profile, node->id, *picked), dp->graph);
                        dp->dirty      = true;
                        dp->lint_dirty = true;
                        dp->adapter.rebuild();
                    }
                    ImGui::EndMenu();
                }
            }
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

    bool MainWindow::load_file(std::string const& path)
    {
        std::string const blocker = open_file_blocker(path);
        if (not blocker.empty())
        {
            log(Diagnostic::Severity::Error, "Could not open " + path + ": " + blocker);
            return false;
        }
        std::ifstream f(path);
        if (not f.is_open())
        {
            log(Diagnostic::Severity::Error, "Could not open " + path);
            return false;
        }
        std::ostringstream buf;
        buf << f.rdbuf();
        piper::v2::BundleLoadResult bundle;
        try
        {
            bundle = v2::deserialize_bundle(buf.str(), registry_);
        }
        catch (std::exception const& e)
        {
            std::fprintf(stderr, "load failed: %s\n", e.what());
            log(Diagnostic::Severity::Error,
                std::string{"Load failed: "} + e.what());
            return false;
        }

        if (bundle.pipelines.empty())
        {
            std::fprintf(stderr, "load: %s contained no pipelines\n", path.c_str());
            log(Diagnostic::Severity::Warning,
                std::string{"'"} + path + "' contained no pipelines");
            for (auto const& d : bundle.diagnostics)
            {
                log(d.severity(), path + ": " + d.message);
            }
            return false;
        }

        // The first pipeline reuses the active untitled doc (so opening
        // a file on startup doesn't leave an empty tab). Extra pipelines
        // always open as new tabs.
        bool first = true;
        for (auto& p : bundle.pipelines)
        {
            Document* target = nullptr;
            if (first)
            {
                Document* a = active();
                bool const reusable = (a != nullptr
                                       and a->loaded_path.empty()
                                       and a->graph.nodes().empty()
                                       and not a->dirty);
                if (reusable)
                {
                    target = a;
                }
                first = false;
            }
            if (target == nullptr)
            {
                target = &add_untitled_document();
            }

            target->graph         = std::move(p.graph);
            target->load_diagnostics.clear();
            for (auto const& d : p.diagnostics)
            {
                if (describes_graph(d.kind))
                {
                    target->load_diagnostics.push_back(d);
                }
            }
            target->diagnostics   = target->load_diagnostics;
            target->lint_dirty    = true;
            target->loaded_path   = path;
            target->pipeline_name = std::move(p.name);
            target->dirty         = false;
            target->command_stack.clear();
            target->selection.clear();
            target->current_stage.clear();
            target->active_profile = target->graph.default_profile_name();
            target->adapter.set_current_stage(target->current_stage);
            target->adapter.set_active_profile(target->active_profile);
            target->adapter.rebuild();
            target->editor.request_fit();
            restore_probes(*target);

            std::string source = path;
            if (not target->pipeline_name.empty())
            {
                source += " [" + target->pipeline_name + "]";
            }
            for (auto const& d : p.diagnostics)
            {
                log(d.severity(), source + ": " + d.message);
            }
        }
        for (auto const& d : bundle.diagnostics)
        {
            log(d.severity(), path + ": " + d.message);
        }
        touch_recent_file(path);
        return true;
    }

    void MainWindow::try_load_theme()
    {
        char const* candidates[] = {
            "data/theme.json",
            "../data/theme.json",
            "../../data/theme.json",
        };
        for (char const* p : candidates)
        {
            std::error_code ec;
            if (not std::filesystem::exists(p, ec))
            {
                continue;
            }
            try
            {
                auto result = piper::load_theme(p);
                theme_       = std::move(result.theme);
                theme_path_  = p;
                theme_mtime_ = std::filesystem::last_write_time(p, ec);
                for (auto const& d : result.diagnostics)
                {
                    log(Diagnostic::Severity::Warning, std::string{"Theme "} + p + ": " + d.message);
                }
                return;
            }
            catch (std::exception const& e)
            {
                log(Diagnostic::Severity::Error, std::string{"Theme "} + p + " not loaded: " + e.what());
            }
        }
        auto result = piper::load_theme_from_string(bundled_theme());
        theme_ = std::move(result.theme);
        log(Diagnostic::Severity::Info, "No data/theme.json found: using the bundled theme");
    }

    void MainWindow::apply_current_theme()
    {
        canvas_style_  = canvas::Style{};
        canvas_layout_ = canvas::LayoutMetrics{};
        apply_theme(theme_, canvas_style_, ImGui::GetStyle(), dpi_scale_);

        canvas_style_.grid_spacing         *= dpi_scale_;
        canvas_style_.node_rounding        *= dpi_scale_;
        canvas_style_.node_padding.x       *= dpi_scale_;
        canvas_style_.node_padding.y       *= dpi_scale_;
        canvas_style_.pin_radius           *= dpi_scale_;
        canvas_style_.link_thickness       *= dpi_scale_;
        canvas_style_.link_bezier_strength *= dpi_scale_;

        canvas_layout_.header_height   *= dpi_scale_;
        canvas_layout_.pin_row_height  *= dpi_scale_;
        canvas_layout_.min_width       *= dpi_scale_;
        canvas_layout_.min_body_height *= dpi_scale_;
        canvas_layout_.label_padding   *= dpi_scale_;

        for (auto& doc : documents_)
        {
            doc->editor.set_style(canvas_style_);
            doc->editor.set_layout(canvas_layout_);
        }
    }

    bool MainWindow::consume_font_reload(std::string& path, float& size)
    {
        if (not wants_font_reload_)
        {
            return false;
        }
        wants_font_reload_ = false;
        path = theme_.font_path;
        size = theme_.font_size;
        return true;
    }

    void MainWindow::poll_theme_reload()
    {
        if (theme_path_.empty())
        {
            return;
        }
        auto const now = std::chrono::steady_clock::now();
        if (now - theme_last_check_ < std::chrono::seconds(1))
        {
            return;
        }
        theme_last_check_ = now;

        std::error_code ec;
        auto const mt = std::filesystem::last_write_time(theme_path_, ec);
        if (ec or mt == theme_mtime_)
        {
            return;
        }
        theme_mtime_ = mt;
        try
        {
            auto result = piper::load_theme(theme_path_);
            bool const font_changed =
                  result.theme.font_path != theme_.font_path
               or result.theme.font_size != theme_.font_size;
            theme_ = std::move(result.theme);
            apply_current_theme();
            if (font_changed)
            {
                wants_font_reload_ = true;
            }
            for (auto& doc : documents_)
            {
                doc->adapter.rebuild();
            }
            for (auto const& d : result.diagnostics)
            {
                log(Diagnostic::Severity::Warning, "Theme reload: " + d.message);
            }
        }
        catch (std::exception const& e)
        {
            log(Diagnostic::Severity::Error,
                std::string{"Theme reload failed: "} + e.what());
        }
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
        doc.dirty = true;
        doc.lint_dirty = true;
        return true;
    }

    std::string MainWindow::stages_blocker(Document const& doc) const
    {
        if (doc.graph.stages().empty())
        {
            return "This pipeline has no stages";
        }
        return {};
    }

    void MainWindow::goto_next_stage(Document& doc)
    {
        if (not stages_blocker(doc).empty())
        {
            return;
        }
        auto const& stages = doc.graph.stages();
        int idx = -1;
        for (std::size_t i = 0; i < stages.size(); ++i)
        {
            if (stages[i].name == doc.current_stage)
            {
                idx = int(i);
                break;
            }
        }
        std::size_t next_idx = 0;
        if (idx >= 0)
        {
            next_idx = (std::size_t(idx) + 1) % stages.size();
        }
        doc.current_stage = stages[next_idx].name;
        doc.adapter.set_current_stage(doc.current_stage);
        doc.adapter.rebuild();
    }

    void MainWindow::goto_prev_stage(Document& doc)
    {
        if (not stages_blocker(doc).empty())
        {
            return;
        }
        auto const& stages = doc.graph.stages();
        int idx = -1;
        for (std::size_t i = 0; i < stages.size(); ++i)
        {
            if (stages[i].name == doc.current_stage)
            {
                idx = int(i);
                break;
            }
        }
        std::size_t prev_idx = stages.size() - 1;
        if (idx > 0)
        {
            prev_idx = std::size_t(idx) - 1;
        }
        doc.current_stage = stages[prev_idx].name;
        doc.adapter.set_current_stage(doc.current_stage);
        doc.adapter.rebuild();
    }

    void MainWindow::toggle_stage_cycle()
    {
        stage_cycle_active_ = not stage_cycle_active_;
        if (stage_cycle_active_)
        {
            stage_cycle_next_advance_ =
                std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
        }
    }

    nanoseconds wall_now()
    {
        return std::chrono::duration_cast<nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch());
    }

    double to_seconds(nanoseconds t)
    {
        return std::chrono::duration<double>(t).count();
    }

    void MainWindow::draw_live_inputs(Document& doc)
    {
        if (doc.engine_running)
        {
            ImGui::TextDisabled("running -- t = %.3f s", to_seconds(doc.live_timeline.time()));
        }
        else if (doc.scope.capture.history().empty())
        {
            ui::note("Click Run on the toolbar to start the engine. This panel "
                     "drives every named external input; the scope shows every "
                     "named external output and every wire you probe.");
            return;
        }
        else
        {
            ImGui::TextDisabled("stopped -- the scope keeps the last run");
        }

        // Use a bounded slider when matching min/max members exist;
        // otherwise use an unbounded drag field.
        ImGui::Separator();
        bool any_input = false;
        for_each_external(doc.graph, AttributeSpec::Role::ExternalInput,
                          [&](Node const& n, piper::Attribute const& ext)
        {
            std::string const& ext_name = ext.value;
            LiveInputValue& stored = doc.live_input[ext_name];
            bool const drawn = with_scalar_type(ext.data_type, [&]<typename T>()
            {
                auto const bound = [&](std::string_view name) -> piper::Attribute const*
                {
                    piper::Attribute const* b = n.find_attr(name);
                    if (b == nullptr or b->role != AttributeSpec::Role::Member
                        or b->data_type != ext.data_type)
                    {
                        return nullptr;
                    }
                    return b;
                };
                piper::Attribute const* min_attr = bound("min");
                piper::Attribute const* max_attr = bound("max");

                char const* fmt = "%d";
                if constexpr (std::is_floating_point_v<T>)  { fmt = "%.4f";     }
                else if constexpr (std::is_unsigned_v<T>)   { fmt = "%llu";     }
                else if constexpr (sizeof(T) == 8)          { fmt = "%lld";     }

                T val = live_value_as<T>(stored);
                ImGui::PushID(int(n.id));
                ImGui::PushID(ext.name.c_str());
                ImGui::SetNextItemWidth(-ImGui::CalcTextSize(ext_name.c_str()).x
                                        - ImGui::GetStyle().ItemInnerSpacing.x);
                if (min_attr != nullptr and max_attr != nullptr)
                {
                    T lo = parse_bound<T>(min_attr->value.c_str(),
                                          std::numeric_limits<T>::lowest());
                    T hi = parse_bound<T>(max_attr->value.c_str(),
                                          std::numeric_limits<T>::max());
                    if (hi <= lo)
                    {
                        hi = lo;
                    }
                    if (val < lo) { val = lo; }
                    if (val > hi) { val = hi; }
                    // Ctrl+click the slider for direct numeric entry.
                    ImGui::SliderScalar(ext_name.c_str(), imgui_data_type<T>(),
                                        &val, &lo, &hi, fmt,
                                        ImGuiSliderFlags_AlwaysClamp);
                }
                else
                {
                    float speed = 1.0f;
                    if constexpr (std::is_floating_point_v<T>)
                    {
                        speed = 0.01f;
                    }
                    ImGui::DragScalar(ext_name.c_str(), imgui_data_type<T>(),
                                      &val, speed, nullptr, nullptr, fmt);
                }
                ImGui::PopID();
                ImGui::PopID();
                live_value_store<T>(stored, val);
            });
            if (drawn)
            {
                any_input = true;
            }
        });
        if (not any_input)
        {
            ImGui::TextDisabled("(no named external inputs in the graph)");
        }
    }

    void MainWindow::add_probe(Document& doc, Probe const& probe)
    {
        std::string const name = probe_name(doc.graph, probe);
        std::string const blocker = probe_blocker(doc.graph, probe);
        if (not blocker.empty())
        {
            log(Diagnostic::Severity::Warning, "Cannot probe " + name + ": " + blocker);
            return;
        }
        if (doc.probes.find(probe) != nullptr)
        {
            log(Diagnostic::Severity::Info, name + " is already on the scope");
            return;
        }
        doc.probes.add(doc.graph, probe);
        log(Diagnostic::Severity::Info, "Probed " + name + " on the scope");
        attach_probe(doc, *doc.probes.find(probe));
        save_probes(doc);
    }

    std::string probes_key(Document const& doc)
    {
        return doc.loaded_path + "#" + doc.pipeline_name;
    }

    void MainWindow::save_probes(Document const& doc)
    {
        if (doc.loaded_path.empty())
        {
            return;
        }
        std::vector<std::string> pins;
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            pins.push_back(probe_text(entry.probe));
        }
        Settings s;
        s.probes = std::map<std::string, std::vector<std::string>>{ { probes_key(doc), std::move(pins) } };
        save_settings(s);
    }

    void MainWindow::restore_probes(Document& doc)
    {
        doc.probes = Probes{};
        Settings const settings = load_settings();
        if (not settings.probes.has_value())
        {
            return;
        }
        auto const it = settings.probes->find(probes_key(doc));
        if (it == settings.probes->end())
        {
            return;
        }
        for (std::string const& text : it->second)
        {
            std::optional<Probe> const probe = probe_from_text(text);
            if (not probe.has_value() or not doc.probes.add(doc.graph, *probe))
            {
                log(Diagnostic::Severity::Info, "Dropped a saved probe that no longer matches an output: " + text);
            }
        }
    }

    void MainWindow::remove_probe(Document& doc, Probe const& probe)
    {
        Probes::Entry const* entry = doc.probes.find(probe);
        if (entry == nullptr)
        {
            return;
        }
        std::string const name = entry->name;
        int const c = doc.scope.capture.remove_channel(name);
        if (c >= 0 and std::size_t(c) < doc.scope.readers.size())
        {
            doc.scope.readers.erase(doc.scope.readers.begin() + c);
        }
        doc.probes.remove(probe);
        log(Diagnostic::Severity::Info, "Removed probe " + name);
        save_probes(doc);
    }

    void MainWindow::attach_probe(Document& doc, Probes::Entry const& entry)
    {
        if (doc.engine == nullptr or doc.scope.readers.size() != doc.scope.capture.history().names.size())
        {
            return;
        }
        ProbeReader const reader = probe_reader(*doc.engine, doc.graph, entry.probe);
        if (not reader.read)
        {
            log(Diagnostic::Severity::Warning, "Probe " + entry.name + " reads nothing: " + reader.error);
            return;
        }
        doc.scope.capture.add_channel(entry.name);
        doc.scope.readers.push_back([read = reader.read] { return static_cast<float>(read()); });
    }

    void MainWindow::refresh_probes(Document& doc)
    {
        for (Probes::Change const& change : doc.probes.refresh(doc.graph))
        {
            if (change.to.empty())
            {
                int const c = doc.scope.capture.remove_channel(change.from);
                if (c >= 0 and std::size_t(c) < doc.scope.readers.size())
                {
                    doc.scope.readers.erase(doc.scope.readers.begin() + c);
                }
                log(Diagnostic::Severity::Info, "Removed probe " + change.from + ": its pin is gone");
                save_probes(doc);
                continue;
            }
            doc.scope.capture.rename_channel(change.from, change.to);
            for (scope::Channel& c : doc.scope.channels)
            {
                if (c.probe and c.name == change.from)
                {
                    c.name = change.to;
                }
            }
        }
    }

    void MainWindow::draw_scope(Document& doc)
    {
        scope_drop_min_ = ImGui::GetWindowPos();
        scope_drop_max_ = ImVec2{ scope_drop_min_.x + ImGui::GetWindowSize().x,
                                  scope_drop_min_.y + ImGui::GetWindowSize().y };
        canvas::PinId const dragged = doc.editor.dragged_output();
        if (dragged != canvas::invalid_pin_id and ImGui::IsMouseHoveringRect(scope_drop_min_, scope_drop_max_, false))
        {
            std::optional<Probe> const probe = probe_at(doc.graph, doc.adapter.pin_id_to_ref(dragged));
            std::string text = "Drop to probe this pin";
            if (probe.has_value())
            {
                text = "Drop to probe " + probe_name(doc.graph, *probe);
            }
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            fg->AddRectFilled(scope_drop_min_, scope_drop_max_, ui::tone_colours(ui::Tone::info).fill, ui::scaled(6.0f));
            fg->AddRect(scope_drop_min_, scope_drop_max_, ui::palette().accent, ui::scaled(6.0f), 0, ui::scaled(2.0f));
            ImVec2 const size = ImGui::CalcTextSize(text.c_str());
            fg->AddText(ImVec2{ 0.5f * (scope_drop_min_.x + scope_drop_max_.x - size.x),
                                0.5f * (scope_drop_min_.y + scope_drop_max_.y - size.y) },
                        ui::palette().ink, text.c_str());
        }
        std::vector<std::string> outputs;
        for_each_external(doc.graph, AttributeSpec::Role::ExternalOutput,
                          [&](Node const&, piper::Attribute const& ext)
        {
            with_scalar_type(ext.data_type, [&]<typename T>() { outputs.push_back(ext.value); });
        });
        std::vector<std::string> stages;
        for (auto const& stage : doc.graph.stages())
        {
            stages.push_back(stage.name);
        }
        std::vector<std::string> probes;
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            probes.push_back(entry.name);
        }
        scope::sync_channels(doc.scope, outputs, probes);
        bool const acquiring = doc.engine_running and doc.engine != nullptr;
        std::string const closed = scope::draw(doc.scope, stages, acquiring,
                                               [this](Diagnostic::Severity severity, std::string message)
        {
            log(severity, std::move(message));
        });
        if (closed.empty())
        {
            return;
        }
        if (Probes::Entry const* entry = doc.probes.find(closed))
        {
            remove_probe(doc, Probe{ entry->probe });
            return;
        }
        log(Diagnostic::Severity::Info, closed + " is a named external output: it stays a channel while it is named");
    }

    void MainWindow::draw_stage_timing(Document& doc)
    {
        LiveTimeline& timeline = doc.live_timeline;
        double const tick_s = to_seconds(timeline.tick_period());

        ui::row("base tick");
        float period_ms = static_cast<float>(tick_s * 1000.0);
        ImGui::SetNextItemWidth(90.0f * dpi_scale_);
        if (ImGui::DragFloat("##base_tick", &period_ms, 0.01f, 0.1f, 100.0f, "%.2f ms",
                             ImGuiSliderFlags_AlwaysClamp))
        {
            timeline.set_tick_period(
                nanoseconds{ std::llround(static_cast<double>(period_ms) * 1.0e6) }, wall_now());
        }
        ImGui::SetItemTooltip("Base tick of the live run, paced on the wall clock.\n"
                              "Step::now() advances by one base tick per tick; the dt\n"
                              "member of time-stepped nodes is not tied to it.");
        ImGui::SameLine();
        ui::muted(format_rate(1.0 / tick_s).c_str());

        int index = 0;
        for (auto const& stage : doc.graph.stages())
        {
            ++index;
            ImGui::PushID(stage.name.c_str());
            StageTiming timing = timeline.timing(stage.name);

            ImGui::Spacing();
            ImGui::Separator();
            ui::muted(std::to_string(index).c_str());
            ImGui::SameLine();
            ImVec2 const p  = ImGui::GetCursorScreenPos();
            float  const sz = ImGui::GetTextLineHeight() * 0.7f;
            float  const dy = (ImGui::GetTextLineHeight() - sz) * 0.5f;
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2{ p.x, p.y + dy }, ImVec2{ p.x + sz, p.y + dy + sz },
                IM_COL32(stage.color.r(), stage.color.g(), stage.color.b(), 0xFF), 2.0f);
            ImGui::Dummy(ImVec2{ sz, ImGui::GetTextLineHeight() });
            ImGui::SameLine();
            ImGui::TextUnformatted(stage.name.c_str());

            float const field_w = 56.0f * dpi_scale_;
            bool changed = false;
            ui::row("every");
            ImGui::SetNextItemWidth(field_w);
            changed |= ImGui::InputInt("##every", &timing.period, 0, 0);
            ImGui::SetItemTooltip("Base ticks between two runs");
            ImGui::SameLine();
            ui::muted("+/-");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(field_w);
            changed |= ImGui::InputInt("##jitter", &timing.jitter, 0, 0);
            ImGui::SetItemTooltip("Each run is drawn within this many base ticks of its nominal time");
            if (changed)
            {
                timeline.set_timing(stage.name, timing);
                timing = timeline.timing(stage.name);
            }

            double const period_s = tick_s * timing.period;
            char rate[96];
            if (timing.jitter > 0)
            {
                std::snprintf(rate, sizeof(rate), "%s (every %.4g ms +/- %.4g ms)",
                              format_rate(1.0 / period_s).c_str(), period_s * 1000.0,
                              tick_s * timing.jitter * 1000.0);
            }
            else
            {
                std::snprintf(rate, sizeof(rate), "%s (every %.4g ms)",
                              format_rate(1.0 / period_s).c_str(), period_s * 1000.0);
            }
            ui::row("rate");
            ImGui::TextUnformatted(rate);
            ImGui::PopID();
        }
        if (doc.graph.stages().empty())
        {
            ui::muted("(no stages)");
        }
    }

    bool MainWindow::build_live_engine(Document& doc, char const* failure)
    {
        // Readers point into the engine being replaced.
        doc.scope.readers.clear();
        doc.engine = std::make_unique<piper::engine::Engine>();
        doc.engine->set_name(doc.pipeline_name);
        LiveTimeline const* timeline = &doc.live_timeline;
        doc.engine->set_clock([timeline] { return timeline->time(); });
        doc.live_timeline.restart(wall_now());
        auto const r = doc.engine->build(doc.graph, step_registry_);
        if (not r.ok)
        {
            std::string msg = failure;
            char const* separator = " ";
            for (auto const& d : r.diagnostics)
            {
                msg += separator + d.message;
                separator = "; ";
            }
            log(Diagnostic::Severity::Error, msg);
            stop_live_engine(doc);
            return false;
        }
        // Apply the UI selection over the graph's default profile.
        if (not apply_live_profile(doc))
        {
            return false;
        }
        doc.engine_built_revision = doc.command_stack.revision();
        // Fresh capture: engine state and time restart from scratch.
        std::vector<std::string> channels;
        piper::engine::Engine const& engine = *doc.engine;
        for_each_external(doc.graph, AttributeSpec::Role::ExternalOutput,
                          [&](Node const&, piper::Attribute const& ext)
        {
            with_scalar_type(ext.data_type, [&]<typename T>()
            {
                T const* out = engine.output<T>(ext.value);
                if (out != nullptr)
                {
                    channels.push_back(ext.value);
                    doc.scope.readers.push_back([out] { return static_cast<float>(*out); });
                }
            });
        });
        std::vector<std::string> stages;
        for (auto const& stage : engine.stages())
        {
            stages.emplace_back(stage.name);
        }
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            ProbeReader const reader = probe_reader(engine, doc.graph, entry.probe);
            if (not reader.read)
            {
                log(Diagnostic::Severity::Warning, "Probe " + entry.name + " reads nothing: " + reader.error);
                continue;
            }
            channels.push_back(entry.name);
            doc.scope.readers.push_back([read = reader.read] { return static_cast<float>(read()); });
        }
        doc.scope.capture.restart(std::move(channels), std::move(stages));
        // Paced from here so a slow build does not start with a catch-up burst.
        doc.live_timeline.resume(wall_now());
        return true;
    }

    void MainWindow::stop_live_engine(Document& doc)
    {
        // Keeps the scope's history so the Live dock and canvas still
        // show the last capture; its readers point into this engine.
        doc.engine_running        = false;
        doc.scope.readers.clear();
        doc.engine.reset();
        doc.engine_built_revision = 0;
    }

    bool MainWindow::apply_live_profile(Document& doc)
    {
        if (doc.engine == nullptr)
        {
            return true;
        }
        std::string const failure = activate_profile(*doc.engine, doc.active_profile);
        if (failure.empty())
        {
            return true;
        }
        stop_live_engine(doc);
        log(Diagnostic::Severity::Error,
            "Live engine stopped: profile '" + doc.active_profile + "' failed: " + failure);
        return false;
    }

    void MainWindow::toggle_engine_run(Document& doc)
    {
        if (doc.engine_running)
        {
            stop_live_engine(doc);
            return;
        }
        std::string const blocked = run_blocker(doc);
        if (not blocked.empty())
        {
            log(Diagnostic::Severity::Warning, "Run refused: " + blocked);
            return;
        }
        if (not build_live_engine(doc, "Engine build failed:"))
        {
            return;
        }
        doc.engine_running = true;
        set_workspace(Workspace::Run);
    }

    void MainWindow::tick_engine_live(Document& doc)
    {
        if (not doc.engine_running or doc.engine == nullptr)
        {
            return;
        }
        // Graph edits trigger a rebuild, resetting integrals and filter history.
        if (doc.command_stack.revision() != doc.engine_built_revision)
        {
            if (not build_live_engine(doc, "Live engine rebuild failed, run stopped:"))
            {
                return;
            }
        }

        // Write Live panel values using each external input's declared type.
        for_each_external(doc.graph, AttributeSpec::Role::ExternalInput,
                          [&](Node const&, piper::Attribute const& ext)
        {
            auto const it = doc.live_input.find(ext.value);
            if (it == doc.live_input.end())
            {
                return;
            }
            with_scalar_type(ext.data_type, [&]<typename T>()
            {
                if (T* in = doc.engine->input<T>(ext.value))
                {
                    *in = live_value_as<T>(it->second);
                }
            });
        });

        LiveTimeline& timeline = doc.live_timeline;
        uint64_t const due = timeline.due_ticks(wall_now());
        for (uint64_t i = 0; i < due; ++i)
        {
            timeline.advance();
            uint64_t fired = 0;
            unsigned bit   = 0;
            for (auto const& stage : doc.engine->stages())
            {
                if (timeline.fires(stage.name))
                {
                    doc.engine->tick(stage);
                    if (bit < 64)
                    {
                        fired |= uint64_t{ 1 } << bit;
                    }
                }
                ++bit;
            }
            scope::record(doc.scope, to_seconds(timeline.time()), fired);
        }
    }

    void MainWindow::tick_stage_cycle(Document& doc)
    {
        if (not stage_cycle_active_)
        {
            return;
        }
        auto const now = std::chrono::steady_clock::now();
        if (now < stage_cycle_next_advance_)
        {
            return;
        }
        goto_next_stage(doc);
        stage_cycle_next_advance_ = now + std::chrono::milliseconds(2000);
    }

    std::vector<std::pair<NodeId, std::string>>
    MainWindow::unwired_required_inputs(Document const& doc) const
    {
        std::set<std::pair<NodeId, std::string>> connected;
        for (auto const& l : doc.graph.links())
        {
            connected.insert({ l.to.node,   l.to.attr });
            connected.insert({ l.from.node, l.from.attr });
        }

        std::vector<std::pair<NodeId, std::string>> missing;
        for (auto const& n : doc.graph.nodes())
        {
            // Optional inputs set is_optional in the spec and the step
            // falls back when unwired (e.g. dt_in on sin_wave/low_pass/pid).
            NodeType const* spec = registry_.find(n.type);
            for (auto const& a : n.attrs)
            {
                if (a.role != AttributeSpec::Role::Input)
                {
                    continue;
                }
                bool optional = false;
                if (spec != nullptr)
                {
                    for (auto const& s : spec->attributes)
                    {
                        if (s.name == a.name and s.is_optional)
                        {
                            optional = true;
                            break;
                        }
                    }
                }
                if (optional)
                {
                    continue;
                }
                if (connected.count({ n.id, a.name }) == 0)
                {
                    missing.push_back({ n.id, a.name });
                }
            }
        }
        return missing;
    }

    void MainWindow::ensure_active_profile(Document& doc)
    {
        for (auto const& profile : doc.graph.profiles())
        {
            if (profile.name == doc.active_profile)
            {
                return;
            }
        }
        doc.active_profile = doc.graph.default_profile_name();
        doc.adapter.set_active_profile(doc.active_profile);
        doc.adapter.rebuild();
        apply_live_profile(doc);
    }

    void MainWindow::recompute_lints(Document& doc)
    {
        doc.diagnostics = still_applying(doc.load_diagnostics, doc.graph, registry_);
        doc.lint_diagnostics.clear();

        std::set<std::pair<NodeId, std::string>> connected;
        for (auto const& l : doc.graph.links())
        {
            connected.insert({ l.from.node, l.from.attr });
            connected.insert({ l.to.node,   l.to.attr });
        }

        bool const stages_defined = not doc.graph.stages().empty();

        for (auto const& n : doc.graph.nodes())
        {
            if (stages_defined and n.stage.empty())
            {
                Diagnostic d;
                d.kind    = Diagnostic::Kind::NodeWithoutStage;
                d.message = "node '" + n.name + "' has no stage";
                d.node_id = n.id;
                doc.lint_diagnostics.push_back(d);
            }

            bool any_io        = false;
            bool any_connected = false;
            for (auto const& a : n.attrs)
            {
                if (not piper::is_pin(a.role))
                {
                    continue;
                }
                any_io = true;
                if (connected.count({ n.id, a.name }) > 0)
                {
                    any_connected = true;
                    break;
                }
            }
            if (any_io and not any_connected)
            {
                Diagnostic d;
                d.kind    = Diagnostic::Kind::DisconnectedNode;
                d.message = "node '" + n.name + "' is disconnected";
                d.node_id = n.id;
                doc.lint_diagnostics.push_back(d);
            }
        }

        for (auto& d : check_profile_modes(doc.graph, registry_))
        {
            doc.lint_diagnostics.push_back(std::move(d));
        }

        // Unnamed external I/O is not exported (a warning, not a build
        // error). Names must be unique within each direction.
        std::map<std::string, std::size_t> ext_in_uses;
        std::map<std::string, std::size_t> ext_out_uses;
        for (auto const& n : doc.graph.nodes())
        {
            for (auto const& a : n.attrs)
            {
                if (not piper::is_external(a.role))
                {
                    continue;
                }
                bool const is_input = a.role == AttributeSpec::Role::ExternalInput;
                if (a.value.empty())
                {
                    std::string what = "external output '";
                    if (is_input)
                    {
                        what = "external input '";
                    }
                    Diagnostic d;
                    d.kind      = Diagnostic::Kind::UnnamedExternal;
                    d.message   = what + n.name + "." + a.name
                                + "' has no external name -- not exported to the host";
                    d.node_id   = n.id;
                    d.attr_name = a.name;
                    doc.lint_diagnostics.push_back(d);
                    continue;
                }
                auto* uses = &ext_out_uses;
                if (is_input)
                {
                    uses = &ext_in_uses;
                }
                ++(*uses)[a.value];
            }
        }
        for (auto const& n : doc.graph.nodes())
        {
            for (auto const& a : n.attrs)
            {
                if (not piper::is_external(a.role) or a.value.empty())
                {
                    continue;
                }
                auto* uses        = &ext_out_uses;
                std::string what  = "external output";
                if (a.role == AttributeSpec::Role::ExternalInput)
                {
                    uses = &ext_in_uses;
                    what = "external input";
                }
                if ((*uses)[a.value] < 2)
                {
                    continue;
                }
                Diagnostic d;
                d.kind      = Diagnostic::Kind::DuplicateExternalName;
                d.message   = what + " name '" + a.value + "' is used more than once";
                d.node_id   = n.id;
                d.attr_name = a.name;
                doc.lint_diagnostics.push_back(d);
            }
        }

        for (auto const& [nid, attr] : unwired_required_inputs(doc))
        {
            std::string nname;
            if (Node const* n = doc.graph.find_node(nid); n != nullptr)
            {
                nname = n->name;
            }
            Diagnostic d;
            d.kind      = Diagnostic::Kind::UnwiredInput;
            d.message   = "input '" + nname + "." + attr + "' has no source";
            d.node_id   = nid;
            d.attr_name = attr;
            doc.lint_diagnostics.push_back(d);
        }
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
        doc.command_stack.push(std::make_unique<AddNodeCommand>(type, name, doc.current_stage, pos), doc.graph);
        doc.dirty = true;
        doc.lint_dirty = true;
        doc.adapter.rebuild();
    }

    bool MainWindow::save(Document& doc)
    {
        if (not doc.loaded_path.empty())
        {
            return save_to(doc, doc.loaded_path);
        }
        auto picked = pfd::save_file(
            "Save Piper file as",
            dialog_start_dir(doc.loaded_path),
            { "Piper graphs", "*.piper", "All files", "*" }).result();
        if (picked.empty())
        {
            return false;
        }
        return save_to(doc, picked);
    }

    bool MainWindow::save_to(Document& doc, std::string const& path)
    {
        if (path.empty())
        {
            return false;
        }

        // Save all tabs sharing this path to keep the bundle intact.
        // The current document comes first, followed by siblings in tab order.
        std::vector<v2::PipelineRef> refs;
        refs.reserve(documents_.size());
        refs.push_back({ doc.pipeline_name, &doc.graph });
        for (auto& other : documents_)
        {
            if (other.get() == &doc)
            {
                continue;
            }
            if (other->loaded_path == path and not path.empty())
            {
                refs.push_back({ other->pipeline_name, &other->graph });
            }
        }

        std::string const json = v2::serialize_bundle(refs);
        std::filesystem::path const target{path};
        std::filesystem::path const tmp_path = target.string() + ".tmp";
        std::filesystem::path const bak_path = target.string() + ".bak";

        {
            std::ofstream f(tmp_path);
            if (not f.is_open())
            {
                log(Diagnostic::Severity::Error, "Save failed: could not open " + tmp_path.string() + " for writing");
                return false;
            }
            f << json;
            if (not f)
            {
                log(Diagnostic::Severity::Error, "Save failed: could not write " + tmp_path.string());
                return false;
            }
        }

        std::error_code ec;
        if (std::filesystem::exists(target, ec))
        {
            // Best-effort: replace previous backup with the soon-to-be-
            // overwritten file. Failure here is non-fatal.
            std::filesystem::remove(bak_path, ec);
            std::filesystem::rename(target, bak_path, ec);
            if (ec)
            {
                log(Diagnostic::Severity::Warning,
                    "No backup of " + target.string() + " before saving: " + ec.message());
                ec.clear();
            }
        }
        std::filesystem::rename(tmp_path, target, ec);
        if (ec)
        {
            std::string const msg = "rename " + tmp_path.string() + " -> "
                                  + target.string() + " failed: " + ec.message();
            std::fprintf(stderr, "%s\n", msg.c_str());
            log(Diagnostic::Severity::Error, "Save failed: " + ec.message());
            return false;
        }

        log(Diagnostic::Severity::Info, "Saved " + target.filename().string());
        doc.loaded_path = path;
        doc.dirty       = false;
        save_probes(doc);
        autosave_remove(doc);
        touch_recent_file(path);
        // Sibling tabs that contributed to the bundle also become clean
        // (their on-disk content matches their in-memory graph again).
        for (auto& other : documents_)
        {
            if (other.get() == &doc)
            {
                continue;
            }
            if (other->loaded_path == path and not path.empty())
            {
                other->dirty = false;
            }
        }
        return true;
    }

    std::string MainWindow::tab_title(Document const& doc, int idx) const
    {
        std::string title;
        if (doc.loaded_path.empty())
        {
            title = "untitled-" + std::to_string(idx + 1);
            if (not doc.pipeline_name.empty())
            {
                title += ": ";
                title += doc.pipeline_name;
            }
        }
        else
        {
            title = std::filesystem::path(doc.loaded_path).filename().string();
            if (title.empty())
            {
                title = doc.loaded_path;
            }
            // Append the pipeline name when this file holds more than
            // one pipeline (so the user can distinguish siblings).
            if (not doc.pipeline_name.empty())
            {
                int siblings = 0;
                for (auto const& other : documents_)
                {
                    if (other->loaded_path == doc.loaded_path)
                    {
                        ++siblings;
                    }
                }
                if (siblings > 1)
                {
                    title += " : ";
                    title += doc.pipeline_name;
                }
            }
        }
        if (doc.dirty)
        {
            title += "*";
        }
        // Append an ImGui-stable id so two tabs with the same filename
        // (siblings in different directories) do not collide.
        title += "###doc";
        title += std::to_string(idx);
        return title;
    }

    void MainWindow::request_quit()
    {
        // Just mark; the next draw() decides whether to pop a dialog
        // or quit straight away. Lets us be called from outside an
        // ImGui frame (e.g. main.cc when GLFW reports the window was
        // closed via the title-bar X).
        quit_requested_ = true;
    }

    void MainWindow::request_close(int idx)
    {
        if (idx < 0 or idx >= int(documents_.size()))
        {
            return;
        }
        if (documents_[idx]->dirty)
        {
            confirm_close_idx_ = idx;
            ImGui::OpenPopup("##confirm_close");
            return;
        }
        pending_close_idx_ = idx;
    }

    void MainWindow::process_pending_close()
    {
        if (pending_close_idx_ < 0
            or pending_close_idx_ >= int(documents_.size()))
        {
            pending_close_idx_ = -1;
            return;
        }
        autosave_remove(*documents_[pending_close_idx_]);
        documents_.erase(documents_.begin() + pending_close_idx_);
        if (active_doc_idx_ >= int(documents_.size()))
        {
            active_doc_idx_ = int(documents_.size()) - 1;
        }
        if (active_doc_idx_ < 0 and not documents_.empty())
        {
            active_doc_idx_ = 0;
        }
        pending_close_idx_ = -1;
    }

    bool MainWindow::draw()
    {
        if (documents_.empty())
        {
            add_untitled_document();
        }

        Document& doc = *active();

        poll_theme_reload();
        poll_autosave();
        tick_stage_cycle(doc);
        refresh_probes(doc);
        for (auto& d : documents_)
        {
            tick_engine_live(*d);
        }
        if (doc.lint_dirty)
        {
            recompute_lints(doc);
            doc.lint_dirty = false;
        }

        ImGuiViewport const* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ ui::scaled(8.0f), ui::scaled(6.0f) });
        ImGui::Begin("##piper_root",
                     nullptr,
                     ImGuiWindowFlags_NoTitleBar     |
                     ImGuiWindowFlags_NoResize       |
                     ImGuiWindowFlags_NoMove         |
                     ImGuiWindowFlags_NoCollapse     |
                     ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_MenuBar);
        ImGui::PopStyleVar(3);

        // Resolve any pending quit attempt now that we're inside the
        // root window scope: ImGui::OpenPopup needs a current window
        // to bind the popup to. Covers all paths -- menu, shortcut,
        // GLFW close button funnelled through request_quit().
        if (quit_requested_)
        {
            quit_requested_ = false;
            bool any_dirty = false;
            for (auto const& d : documents_)
            {
                if (d->dirty) { any_dirty = true; break; }
            }
            if (any_dirty)
            {
                quit_confirming_ = true;
                ImGui::OpenPopup("##confirm_quit");
            }
            else
            {
                running_ = false;
            }
        }

        bool const recent_was_open = recent_menu_open_;
        recent_menu_open_ = false;
        if (ImGui::BeginMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("New", "Ctrl+T"))
                {
                    add_untitled_document();
                }
                if (ImGui::MenuItem("Open..."))
                {
                    auto picked = pfd::open_file(
                        "Open Piper file",
                        dialog_start_dir(doc.loaded_path),
                        { "Piper graphs", "*.piper *.json", "All files", "*" }).result();
                    if (not picked.empty())
                    {
                        load_file(picked.front());
                    }
                }
                std::string recent_reason;
                if (recent_files_.empty())
                {
                    recent_reason = "No recent files";
                }
                bool const recent_open = ImGui::BeginMenu("Open Recent", recent_reason.empty());
                ui::reason_tooltip(recent_reason);
                if (recent_open)
                {
                    recent_menu_open_ = true;
                    if (not recent_was_open or recent_reasons_.size() != recent_files_.size())
                    {
                        recent_reasons_.clear();
                        for (auto const& path : recent_files_)
                        {
                            recent_reasons_.push_back(open_file_blocker(path));
                        }
                    }
                    std::string to_open;
                    for (std::size_t i = 0; i < recent_files_.size(); ++i)
                    {
                        std::string const& path = recent_files_[i];
                        std::string const label =
                            std::filesystem::path(path).filename().string();
                        ImGui::PushID(int(i));
                        ui::begin_greyed(recent_reasons_[i]);
                        if (ImGui::MenuItem(label.c_str(), path.c_str()))
                        {
                            to_open = path;
                        }
                        ui::end_greyed(recent_reasons_[i]);
                        ImGui::PopID();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Clear list"))
                    {
                        recent_files_.clear();
                        Settings cleared;
                        cleared.recent_files = recent_files_;
                        save_settings(cleared);
                    }
                    ImGui::EndMenu();
                    if (not to_open.empty())
                    {
                        load_file(to_open);
                    }
                }
                if (ImGui::MenuItem("Save", "Ctrl+S"))
                {
                    save(doc);
                }
                if (ImGui::MenuItem("Save As..."))
                {
                    auto picked = pfd::save_file(
                        "Save Piper file as",
                        dialog_start_dir(doc.loaded_path),
                        { "Piper graphs", "*.piper", "All files", "*" }).result();
                    if (not picked.empty())
                    {
                        save_to(doc, picked);
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Load node types..."))
                {
                    auto picked = pfd::open_file(
                        "Load node types JSON",
                        dialog_start_dir(doc.loaded_path),
                        { "Node packs", "*.json", "All files", "*" }).result();
                    if (not picked.empty())
                    {
                        NodePackLoadResult const r =
                            load_node_pack(picked.front(), registry_);
                        if (r.added > 0)
                        {
                            log(Diagnostic::Severity::Info,
                                "Loaded " + std::to_string(r.added)
                                + " node type(s)");
                            refresh_after_pack_load();
                        }
                        if (r.skipped > 0)
                        {
                            log(Diagnostic::Severity::Warning,
                                std::to_string(r.skipped)
                                + " duplicate type(s) skipped");
                        }
                        for (auto const& w : r.warnings)
                        {
                            log(Diagnostic::Severity::Warning, w);
                        }
                        for (auto const& e : r.errors)
                        {
                            log(Diagnostic::Severity::Error, e);
                        }
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Close tab", "Ctrl+W",
                                    false, not documents_.empty()))
                {
                    request_close(active_doc_idx_);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Quit", "Ctrl+Q"))
                {
                    request_quit();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit"))
            {
                Document* d = active();
                std::string const align_reason = arrange_blocker(*d, 2);
                bool const align_open = ImGui::BeginMenu("Align", align_reason.empty());
                ui::reason_tooltip(align_reason);
                if (align_open)
                {
                    if (ImGui::MenuItem("Left"))                { align_selection(*d, AlignMode::Left);    }
                    if (ImGui::MenuItem("Right"))               { align_selection(*d, AlignMode::Right);   }
                    if (ImGui::MenuItem("Top"))                 { align_selection(*d, AlignMode::Top);     }
                    if (ImGui::MenuItem("Bottom"))              { align_selection(*d, AlignMode::Bottom);  }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Center horizontally")) { align_selection(*d, AlignMode::CenterH); }
                    if (ImGui::MenuItem("Center vertically"))   { align_selection(*d, AlignMode::CenterV); }
                    ImGui::EndMenu();
                }
                std::string const distribute_reason = arrange_blocker(*d, 3);
                bool const distribute_open = ImGui::BeginMenu("Distribute", distribute_reason.empty());
                ui::reason_tooltip(distribute_reason);
                if (distribute_open)
                {
                    if (ImGui::MenuItem("Horizontally")) { distribute_selection(*d, true);  }
                    if (ImGui::MenuItem("Vertically"))   { distribute_selection(*d, false); }
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View"))
            {
                if (ImGui::MenuItem("Edit workspace", "F1", workspace_ == Workspace::Edit))
                {
                    set_workspace(Workspace::Edit);
                }
                if (ImGui::MenuItem("Run workspace", "F2", workspace_ == Workspace::Run))
                {
                    set_workspace(Workspace::Run);
                }
                if (ImGui::MenuItem("Check workspace", "F3", workspace_ == Workspace::Check))
                {
                    set_workspace(Workspace::Check);
                }
                ImGui::Separator();
                std::string const inspector_reason = inspector_blocker();
                bool inspector_open = false;
                if (inspector_reason.empty())
                {
                    inspector_open = layouts_[std::size_t(workspace_)].inspector_open;
                }
                if (ImGui::MenuItem("Inspector", "Ctrl+B", inspector_open, inspector_reason.empty()))
                {
                    toggle_inspector();
                }
                ui::reason_tooltip(inspector_reason);
                if (Document* d = active(); d != nullptr)
                {
                    if (ImGui::MenuItem("Fit view", "F"))
                    {
                        d->editor.zoom_to_fit(d->editor.selection_ids());
                    }
                }
                if (ImGui::MenuItem("Snap to grid", "Ctrl+G",
                                    canvas_style_.snap_to_grid))
                {
                    canvas_style_.snap_to_grid = not canvas_style_.snap_to_grid;
                    for (auto& d : documents_)
                    {
                        d->editor.set_style(canvas_style_);
                    }
                }
                if (ImGui::MenuItem("Mini-map", "M", minimap_visible_))
                {
                    minimap_visible_ = not minimap_visible_;
                }
                if (ImGui::MenuItem("Colour by rate", nullptr, colour_by_ == ColourBy::rate))
                {
                    set_colour_by(ColourBy::rate);
                }
                if (ImGui::MenuItem("Colour by type", nullptr, colour_by_ == ColourBy::type))
                {
                    set_colour_by(ColourBy::type);
                }
                if (ImGui::MenuItem("Font..."))
                {
                    font_picker_open_ = true;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help"))
            {
                if (ImGui::MenuItem("Shortcuts..."))    { shortcuts_open_ = true; }
                if (ImGui::MenuItem("About Piper...")) { about_open_     = true; }
                ImGui::EndMenu();
            }
            ImGui::EndMenuBar();
        }

        // ----- Document tabs -----
        {
            ImGuiTabBarFlags const flags = ImGuiTabBarFlags_Reorderable
                                          | ImGuiTabBarFlags_FittingPolicyScroll
                                          | ImGuiTabBarFlags_TabListPopupButton;
            if (ImGui::BeginTabBar("##doc_tabs", flags))
            {
                int requested_close = -1;
                int new_active      = active_doc_idx_;
                for (int i = 0; i < int(documents_.size()); ++i)
                {
                    bool open = true;
                    std::string title = tab_title(*documents_[i], i);
                    if (ImGui::BeginTabItem(title.c_str(), &open,
                                            ImGuiTabItemFlags_None))
                    {
                        new_active = i;
                        ImGui::EndTabItem();
                    }
                    if (not open)
                    {
                        requested_close = i;
                    }
                }
                ImGui::EndTabBar();
                if (new_active != active_doc_idx_)
                {
                    active_doc_idx_ = new_active;
                }
                if (requested_close >= 0)
                {
                    request_close(requested_close);
                }
            }

            // Confirmation popup for quitting with unsaved changes.
            if (ImGui::BeginPopupModal("##confirm_quit", nullptr,
                                       ImGuiWindowFlags_AlwaysAutoResize))
            {
                int dirty_count = 0;
                for (auto const& d : documents_)
                {
                    if (d->dirty) { ++dirty_count; }
                }
                char const* plural = "s";
                if (dirty_count == 1)
                {
                    plural = "";
                }
                ImGui::Text("%d document%s with unsaved changes:",
                            dirty_count, plural);
                for (auto const& d : documents_)
                {
                    if (not d->dirty) { continue; }
                    std::string label{"untitled"};
                    if (not d->loaded_path.empty())
                    {
                        label = std::filesystem::path(d->loaded_path).filename().string();
                    }
                    ImGui::BulletText("%s", label.c_str());
                }
                ImGui::Separator();
                if (ImGui::Button("Save all and quit"))
                {
                    bool all_saved = true;
                    for (auto const& d : documents_)
                    {
                        if (not d->dirty) { continue; }
                        std::string target = d->loaded_path;
                        if (target.empty())
                        {
                            // Untitled doc: prompt for a path. Activate
                            // the tab first so the dialog title makes
                            // sense in context.
                            for (int k = 0; k < int(documents_.size()); ++k)
                            {
                                if (documents_[k].get() == d.get())
                                {
                                    active_doc_idx_ = k;
                                    break;
                                }
                            }
                            auto picked = pfd::save_file(
                                "Save Piper file as",
                                dialog_start_dir(d->loaded_path),
                                { "Piper graphs", "*.piper", "All files", "*" }).result();
                            if (picked.empty())
                            {
                                all_saved = false;
                                break;   // user cancelled -> abort the whole quit
                            }
                            target = picked;
                        }
                        if (not save_to(*d, target))
                        {
                            all_saved = false;
                            break;
                        }
                    }
                    if (all_saved)
                    {
                        running_ = false;
                    }
                    quit_confirming_ = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Discard and quit"))
                {
                    running_         = false;
                    quit_confirming_ = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                {
                    quit_confirming_ = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            // Confirmation popup for closing a dirty document.
            if (ImGui::BeginPopupModal("##confirm_close", nullptr,
                                       ImGuiWindowFlags_AlwaysAutoResize))
            {
                if (confirm_close_idx_ >= 0
                    and confirm_close_idx_ < int(documents_.size()))
                {
                    Document& cd = *documents_[confirm_close_idx_];
                    std::string label{"untitled"};
                    if (not cd.loaded_path.empty())
                    {
                        label = std::filesystem::path(cd.loaded_path).filename().string();
                    }
                    ImGui::Text("'%s' has unsaved changes.", label.c_str());
                    ImGui::Separator();
                    if (ImGui::Button("Save"))
                    {
                        if (save(cd))
                        {
                            pending_close_idx_ = confirm_close_idx_;
                        }
                        confirm_close_idx_ = -1;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Discard"))
                    {
                        pending_close_idx_ = confirm_close_idx_;
                        confirm_close_idx_ = -1;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel"))
                    {
                        confirm_close_idx_ = -1;
                        ImGui::CloseCurrentPopup();
                    }
                }
                else
                {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
        }

        // The active document may have changed via the tab bar; re-bind.
        Document& adoc = *active();

        draw_toolbar(adoc);
        ImGui::Separator();

        ImGuiStyle const& style    = ImGui::GetStyle();
        float const       status_h = ImGui::GetFrameHeight() + 2.0f * style.ItemSpacing.y + 1.0f;
        ImVec2 const      origin   = ImGui::GetCursorScreenPos();
        ImVec2 const      avail    = ImGui::GetContentRegionAvail();
        draw_workspace(adoc, origin, ImVec2{ avail.x, avail.y - status_h });
        ImGui::SetCursorScreenPos(ImVec2{ origin.x, origin.y + avail.y - status_h });
        ImGui::Separator();
        draw_status_bar(adoc);

        ImGui::End();

        // App-level shortcuts. Each is claimed with RouteAlways so
        // ImGui built-ins (menu nav on Alt, word nav on Ctrl, list
        // nav on PageUp/Down, ...) cannot fire alongside us.
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Q,
                            ImGuiInputFlags_RouteAlways))
        {
            request_quit();
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_T,
                            ImGuiInputFlags_RouteAlways))
        {
            add_untitled_document();
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_W,
                            ImGuiInputFlags_RouteAlways))
        {
            request_close(active_doc_idx_);
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Tab,
                            ImGuiInputFlags_RouteAlways))
        {
            if (not documents_.empty())
            {
                active_doc_idx_ = (active_doc_idx_ + 1) % int(documents_.size());
            }
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_B,
                            ImGuiInputFlags_RouteAlways))
        {
            toggle_inspector();
        }
        if (ImGui::Shortcut(ImGuiKey_F1, ImGuiInputFlags_RouteAlways))
        {
            set_workspace(Workspace::Edit);
        }
        if (ImGui::Shortcut(ImGuiKey_F2, ImGuiInputFlags_RouteAlways))
        {
            set_workspace(Workspace::Run);
        }
        if (ImGui::Shortcut(ImGuiKey_F3, ImGuiInputFlags_RouteAlways))
        {
            set_workspace(Workspace::Check);
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_G,
                            ImGuiInputFlags_RouteAlways))
        {
            canvas_style_.snap_to_grid = not canvas_style_.snap_to_grid;
            for (auto& d : documents_)
            {
                d->editor.set_style(canvas_style_);
            }
        }
        if (ImGui::Shortcut(ImGuiMod_Alt | ImGuiKey_LeftArrow,
                            ImGuiInputFlags_RouteAlways))
        {
            goto_prev_stage(adoc);
        }
        if (ImGui::Shortcut(ImGuiMod_Alt | ImGuiKey_RightArrow,
                            ImGuiInputFlags_RouteAlways))
        {
            goto_next_stage(adoc);
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_F,
                            ImGuiInputFlags_RouteAlways))
        {
            find_open_     = true;
            find_focus_    = true;
            find_buf_.clear();
            find_selected_ = 0;
        }
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S,
                            ImGuiInputFlags_RouteAlways))
        {
            save(adoc);
        }

        if (font_picker_open_)
        {
            ImGui::OpenPopup("##font_picker");
            font_picker_open_ = false;
            if (not system_fonts_scanned_)
            {
                system_fonts_         = scan_system_fonts();
                system_fonts_scanned_ = true;
            }
            font_path_buf_     = theme_.font_path;
            font_pending_size_ = theme_.font_size;
            font_filter_buf_.clear();
        }
        if (ImGui::BeginPopup("##font_picker"))
        {
            ImGui::TextUnformatted("Font");
            ImGui::Separator();

            ImGui::SetNextItemWidth(360.0f);
            ImGui::InputTextWithHint("filter", "search...", &font_filter_buf_);

            ImVec2 const list_size{ 480.0f, 240.0f };
            if (ImGui::BeginListBox("##font_list", list_size))
            {
                for (auto const& bf : piper::studio::bundled_fonts())
                {
                    std::string const path = std::string{"bundled:"} + bf.name;
                    if (not font_filter_buf_.empty()
                        and path.find(font_filter_buf_) == std::string::npos)
                    {
                        continue;
                    }
                    std::string const label = std::string{"(bundled) "} + bf.name;
                    bool const sel = (path == font_path_buf_);
                    ImGui::PushID(path.c_str());
                    if (ImGui::Selectable(label.c_str(), sel)) { font_path_buf_ = path; }
                    ImGui::PopID();
                }
                for (auto const& path : system_fonts_)
                {
                    if (not font_filter_buf_.empty()
                        and path.find(font_filter_buf_) == std::string::npos)
                    {
                        continue;
                    }
                    std::string const label = std::filesystem::path(path).filename().string();
                    bool const sel = (path == font_path_buf_);
                    ImGui::PushID(path.c_str());
                    if (ImGui::Selectable(label.c_str(), sel)) { font_path_buf_ = path; }
                    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", path.c_str()); }
                    ImGui::PopID();
                }
                ImGui::EndListBox();
            }

            ImGui::SetNextItemWidth(360.0f);
            ImGui::InputText("path", &font_path_buf_);
            ImGui::SameLine();
            if (ImGui::Button("Browse..."))
            {
                auto picked = pfd::open_file(
                    "Select font",
                    dialog_start_dir(font_path_buf_),
                    { "Fonts", "*.ttf *.otf *.TTF *.OTF", "All files", "*" }).result();
                if (not picked.empty()) { font_path_buf_ = picked.front(); }
            }
            ImGui::TextDisabled("Empty path = ImGui built-in");

            ImGui::SetNextItemWidth(120.0f);
            ImGui::DragFloat("size", &font_pending_size_, 0.5f, 8.0f, 48.0f, "%.1f px");

            ImGui::Separator();
            if (ImGui::Button("Apply"))
            {
                if (font_path_buf_ != theme_.font_path
                    or font_pending_size_ != theme_.font_size)
                {
                    theme_.font_path   = font_path_buf_;
                    theme_.font_size   = font_pending_size_;
                    wants_font_reload_ = true;
                    Settings s;
                    s.font_path = theme_.font_path;
                    s.font_size = theme_.font_size;
                    save_settings(s);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Use default"))
            {
                if (not theme_.font_path.empty())
                {
                    theme_.font_path.clear();
                    wants_font_reload_ = true;
                    Settings s;
                    s.font_path = theme_.font_path;
                    s.font_size = theme_.font_size;
                    save_settings(s);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (shortcuts_open_)
        {
            ImGui::OpenPopup("##shortcuts");
            shortcuts_open_ = false;
        }
        if (ImGui::BeginPopup("##shortcuts"))
        {
            struct ShortcutRow { char const* keys; char const* desc; };
            ShortcutRow const file_rows[] = {
                { "Ctrl+S",        "Save"               },
                { "Ctrl+T",        "New tab"            },
                { "Ctrl+W",        "Close tab"          },
                { "Ctrl+Tab",      "Switch tab"         },
                { "Ctrl+Q",        "Quit"               },
            };
            ShortcutRow const edit_rows[] = {
                { "Ctrl+Z",        "Undo"               },
                { "Ctrl+Shift+Z",  "Redo"               },
                { "Ctrl+C",        "Copy selection"     },
                { "Ctrl+V",        "Paste"              },
                { "Ctrl+X",        "Cut selection"      },
                { "Ctrl+D",        "Duplicate selection"},
                { "Delete",        "Delete selection"   },
            };
            ShortcutRow const view_rows[] = {
                { "F1 / F2 / F3",  "Edit / Run / Check workspace" },
                { "F",             "Fit view to selection or all" },
                { "Ctrl+B",        "Toggle inspector"   },
                { "Ctrl+G",        "Toggle snap to grid"},
                { "M",             "Toggle mini-map"    },
                { "Ctrl+F",        "Find node"          },
            };
            ShortcutRow const stage_rows[] = {
                { "Alt+Left",      "Previous stage"     },
                { "Alt+Right",     "Next stage"         },
            };

            auto render_section = [](char const* title,
                                     ShortcutRow const* rows,
                                     std::size_t n)
            {
                ImGui::TextDisabled("%s", title);
                for (std::size_t i = 0; i < n; ++i)
                {
                    ImGui::Text("  %-14s  %s", rows[i].keys, rows[i].desc);
                }
                ImGui::Spacing();
            };
            render_section("File",  file_rows,  sizeof(file_rows)  / sizeof(ShortcutRow));
            render_section("Edit",  edit_rows,  sizeof(edit_rows)  / sizeof(ShortcutRow));
            render_section("View",  view_rows,  sizeof(view_rows)  / sizeof(ShortcutRow));
            render_section("Stage", stage_rows, sizeof(stage_rows) / sizeof(ShortcutRow));

            ImGui::Separator();
            if (ImGui::Button("Close"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (find_open_)
        {
            ImGui::OpenPopup("##find");
            find_open_ = false;
        }
        if (ImGui::BeginPopup("##find"))
        {
            ImGui::SetNextItemWidth(360.0f);
            if (find_focus_)
            {
                ImGui::SetKeyboardFocusHere();
                find_focus_ = false;
            }
            bool const enter = ImGui::InputText(
                "##find_input", &find_buf_,
                ImGuiInputTextFlags_EnterReturnsTrue);

            std::vector<NodeId> matches;
            for (auto const& n : adoc.graph.nodes())
            {
                if (find_buf_.empty()
                    or n.name.find(find_buf_) != std::string::npos)
                {
                    matches.push_back(n.id);
                }
            }
            if (find_selected_ >= int(matches.size()))
            {
                find_selected_ = 0;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)
                and not matches.empty())
            {
                find_selected_ = (find_selected_ + 1) % int(matches.size());
            }
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)
                and not matches.empty())
            {
                find_selected_ = (find_selected_ - 1 + int(matches.size())) % int(matches.size());
            }

            ImVec2 const list_size{ 360.0f, 240.0f };
            if (ImGui::BeginListBox("##find_results", list_size))
            {
                for (int i = 0; i < int(matches.size()); ++i)
                {
                    Node const* n = adoc.graph.find_node(matches[i]);
                    if (n == nullptr)
                    {
                        continue;
                    }
                    ImGui::PushID(i);
                    bool const sel = (i == find_selected_);
                    if (ImGui::Selectable(n->name.c_str(), sel,
                                          ImGuiSelectableFlags_AllowDoubleClick))
                    {
                        find_selected_ = i;
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        {
                            std::array<canvas::NodeId, 1> ids{ canvas::NodeId{ n->id } };
                            adoc.editor.set_selection(ids);
                            adoc.editor.scroll_to(canvas::NodeId{ n->id });
                            ImGui::CloseCurrentPopup();
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::EndListBox();
            }
            ImGui::TextDisabled("%d match(es)", int(matches.size()));

            if (enter and not matches.empty())
            {
                Node const* n = adoc.graph.find_node(matches[find_selected_]);
                if (n != nullptr)
                {
                    std::array<canvas::NodeId, 1> ids{ canvas::NodeId{ n->id } };
                    adoc.editor.set_selection(ids);
                    adoc.editor.scroll_to(canvas::NodeId{ n->id });
                }
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (about_open_)
        {
            ImGui::OpenPopup("##about");
            about_open_ = false;
        }
        if (ImGui::BeginPopup("##about"))
        {
            ImGui::TextUnformatted("Piper");
            ImGui::TextDisabled("Node-graph editor");
            ImGui::Separator();

            ImGui::TextUnformatted("License");
            ImGui::BeginChild("##project_license_text",
                              ImVec2{ 720.0f, 200.0f },
                              ImGuiChildFlags_Borders);
            ImGui::TextUnformatted(piper::studio::project_license());
            ImGui::EndChild();

            ImGui::Separator();
            ImGui::TextUnformatted("Bundled assets");

            auto licenses = piper::studio::bundled_licenses();
            if (licenses.empty())
            {
                ImGui::TextDisabled("(none)");
            }
            else
            {
                if (about_selected_ >= int(licenses.size()))
                {
                    about_selected_ = 0;
                }
                if (ImGui::BeginListBox("##license_names", ImVec2{ 220.0f, 120.0f }))
                {
                    for (int i = 0; i < int(licenses.size()); ++i)
                    {
                        bool const sel = (i == about_selected_);
                        if (ImGui::Selectable(licenses[i].name, sel))
                        {
                            about_selected_ = i;
                        }
                    }
                    ImGui::EndListBox();
                }
                ImGui::SameLine();
                ImGui::BeginChild("##license_text",
                                  ImVec2{ 480.0f, 200.0f },
                                  ImGuiChildFlags_Borders);
                ImGui::TextUnformatted(licenses[about_selected_].text);
                ImGui::EndChild();
            }
            ImGui::Separator();
            if (ImGui::Button("Close"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (autosave_recovery_open_)
        {
            ImGui::OpenPopup("##autosave_recovery");
            autosave_recovery_open_ = false;
        }
        if (ImGui::BeginPopupModal("##autosave_recovery", nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Autosave recovery");
            ImGui::TextDisabled(
                "%zu autosaved document(s) from a previous session.",
                autosave_pending_.size());
            ImGui::Separator();
            std::string to_open;
            std::string to_discard;
            for (auto const& path : autosave_pending_)
            {
                ImGui::PushID(path.c_str());
                ImGui::TextUnformatted(
                    std::filesystem::path(path).filename().string().c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Open"))
                {
                    to_open = path;
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Discard"))
                {
                    to_discard = path;
                }
                ImGui::PopID();
            }
            ImGui::Separator();
            if (ImGui::Button("Discard all"))
            {
                for (auto const& p : autosave_pending_)
                {
                    std::error_code ec;
                    std::filesystem::remove(p, ec);
                }
                autosave_pending_.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Close"))
            {
                ImGui::CloseCurrentPopup();
            }
            if (not to_open.empty())
            {
                std::string const fname =
                    std::filesystem::path(to_open).filename().string();
                if (load_file(to_open))
                {
                    log(Diagnostic::Severity::Info, "Recovered " + fname);
                    // Only drop the autosave once its contents are safely
                    // loaded -- a failed load must keep the sole copy.
                    std::error_code ec;
                    std::filesystem::remove(to_open, ec);
                    autosave_pending_.erase(
                        std::remove(autosave_pending_.begin(), autosave_pending_.end(), to_open),
                        autosave_pending_.end());
                    if (autosave_pending_.empty())
                    {
                        ImGui::CloseCurrentPopup();
                    }
                }
                else
                {
                    log(Diagnostic::Severity::Error,
                        "Could not recover " + fname + " -- autosave kept");
                }
            }
            if (not to_discard.empty())
            {
                std::error_code ec;
                std::filesystem::remove(to_discard, ec);
                autosave_pending_.erase(
                    std::remove(autosave_pending_.begin(), autosave_pending_.end(), to_discard),
                    autosave_pending_.end());
                if (autosave_pending_.empty())
                {
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }

        // Sweep popups left open on docs that are no longer active.
        // Switching tabs (or closing one) would otherwise leave a doc
        // with editing/dragging state that, on next visit, opens
        // popups against stale ids -- or worse, lets a frame in the
        // outgoing tab corrupt the incoming doc through ImGui's
        // global popup state. This pass coalesces any pending text
        // edit, reverts any abandoned drag, and clears the flags.
        // Iterate by index against a captured size so a future
        // doc-add inside the loop body doesn't invalidate references.
        std::size_t const sweep_count = documents_.size();
        for (std::size_t doc_i = 0; doc_i < sweep_count; ++doc_i)
        {
            std::unique_ptr<Document>& d = documents_[doc_i];
            if (d.get() == &adoc) { continue; }
            PopupState& p = d->popup;
            if (p.editing_annotation != invalid_annotation_id)
            {
                Annotation* a = d->graph.find_annotation_mut(p.editing_annotation);
                if (a != nullptr and a->text != p.anno_original_text)
                {
                    std::string const final_text = a->text;
                    a->text = p.anno_original_text;
                    d->command_stack.push(std::make_unique<SetAnnotationTextCommand>(
                            p.editing_annotation, final_text), d->graph);
                    d->dirty      = true;
                    d->lint_dirty = true;
                }
                if (p.annotation_group_open)
                {
                    d->command_stack.close_group();
                    p.annotation_group_open = false;
                }
                p.editing_annotation = invalid_annotation_id;
                p.annotation_buf_id  = invalid_annotation_id;
            }
            if (p.editing_node != invalid_node_id)
            {
                // Symmetric with the active-doc click-outside path:
                // commit any typed name before clearing the popup so
                // tab-switching doesn't silently drop user input.
                piper::Node const* n = d->graph.find_node(p.editing_node);
                if (n != nullptr and p.node_name_buf != n->name)
                {
                    d->command_stack.push(std::make_unique<RenameNodeCommand>(
                        p.editing_node, p.node_name_buf), d->graph);
                    d->dirty      = true;
                    d->lint_dirty = true;
                    d->adapter.rebuild();
                }
                p.editing_node     = invalid_node_id;
                p.node_name_buf_id = invalid_node_id;
            }
            if (p.editing_label != invalid_label_id)
            {
                Label const* l = d->graph.find_label(p.editing_label);
                if (l != nullptr and p.label_name_buf != l->name)
                {
                    d->command_stack.push(std::make_unique<SetLabelNameCommand>(
                        p.editing_label, p.label_name_buf), d->graph);
                    d->dirty      = true;
                    d->lint_dirty = true;
                    d->adapter.rebuild();
                }
                if (p.label_group_open)
                {
                    d->command_stack.close_group();
                    p.label_group_open = false;
                }
                p.editing_label     = invalid_label_id;
                p.label_name_buf_id = invalid_label_id;
            }
            if (p.dragging_annotation != invalid_annotation_id)
            {
                // Drag abandoned mid-flight (no live mouse on this
                // doc); revert to start position and clear.
                Annotation* a = d->graph.find_annotation_mut(p.dragging_annotation);
                if (a != nullptr) { a->pos = p.annotation_drag_start_pos; }
                p.dragging_annotation = invalid_annotation_id;
            }
        }

        // Live-edit popup: every keystroke writes Annotation::text
        // directly so the canvas updates per stroke. On close we
        // restore the captured original and push ONE command
        // (original -> final) so the editing session collapses to a
        // single undo step.
        char const* const anno_popup_id = "##edit_annotation";
        if (adoc.popup.editing_annotation != invalid_annotation_id
            and not ImGui::IsPopupOpen(anno_popup_id))
        {
            ImGui::OpenPopup(anno_popup_id);
        }
        auto coalesce_annotation_text = [&]()
        {
            Annotation* a = adoc.graph.find_annotation_mut(adoc.popup.editing_annotation);
            if (a == nullptr) { return; }
            if (a->text == adoc.popup.anno_original_text) { return; }
            std::string const final_text = a->text;
            a->text = adoc.popup.anno_original_text;
            adoc.command_stack.push(std::make_unique<SetAnnotationTextCommand>(
                            adoc.popup.editing_annotation, final_text), adoc.graph);
            adoc.dirty      = true;
            adoc.lint_dirty = true;
        };
        auto close_annotation_popup = [&]()
        {
            // Close the per-popup undo group. CommandStack folds the
            // accumulated text/color/pos/size mutations into a single
            // CompositeCommand so the popup undoes in one step. Each
            // command kind also merges within itself (try_merge), so
            // a slider drag of N frames stays one entry.
            if (adoc.popup.annotation_group_open)
            {
                adoc.command_stack.close_group();
                adoc.popup.annotation_group_open = false;
            }
            adoc.popup.editing_annotation = invalid_annotation_id;
            adoc.popup.annotation_buf_id  = invalid_annotation_id;
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::BeginPopup(anno_popup_id))
        {
            Annotation* a = adoc.graph.find_annotation_mut(adoc.popup.editing_annotation);
            if (a == nullptr)
            {
                close_annotation_popup();
            }
            else
            {
                ImGui::TextUnformatted("Edit annotation  (Esc to close)");
                ImGui::Separator();

                if (adoc.popup.annotation_buf_id != adoc.popup.editing_annotation)
                {
                    adoc.popup.annotation_buf_id   = adoc.popup.editing_annotation;
                    adoc.popup.anno_original_text  = a->text;
                    adoc.popup.annotation_text_buf = a->text;
                    ImGui::SetKeyboardFocusHere();
                    if (not adoc.popup.annotation_group_open)
                    {
                        adoc.command_stack.open_group();
                        adoc.popup.annotation_group_open = true;
                    }
                }

                // ImGui's InputText reverts its buffer to the initial
                // value when the user presses Escape. Sample the key
                // BEFORE drawing the input so we know whether to skip
                // the buffer->text mirror this frame; otherwise we'd
                // overwrite the user's typed-up state with the revert.
                bool const esc_now =
                    ImGui::IsKeyPressed(ImGuiKey_Escape, false);

                ImVec2 const text_size{ 360.0f, ImGui::GetTextLineHeight() * 5.0f };
                ImGui::InputTextMultiline("##anno_text",
                                           &adoc.popup.annotation_text_buf,
                                           text_size);
                // Mirror the buffer into the live Annotation each
                // frame so the canvas reflects typing immediately.
                if (not esc_now and adoc.popup.annotation_text_buf != a->text)
                {
                    a->text    = adoc.popup.annotation_text_buf;
                    adoc.dirty = true;
                }

                float col[4] = {
                    float(a->color.r()) / 255.0f,
                    float(a->color.g()) / 255.0f,
                    float(a->color.b()) / 255.0f,
                    float(a->color.a()) / 255.0f,
                };
                ImGui::SetNextItemWidth(360.0f);
                if (ImGui::ColorEdit4("color", col))
                {
                    auto to_byte = [](float x) -> uint8_t
                    {
                        if (x <= 0.0f) { return 0; }
                        if (x >= 1.0f) { return 255; }
                        return uint8_t(x * 255.0f + 0.5f);
                    };
                    rgba const new_c = rgba::from_components(
                        to_byte(col[0]), to_byte(col[1]),
                        to_byte(col[2]), to_byte(col[3]));
                    if (new_c != a->color)
                    {
                        adoc.command_stack.push(std::make_unique<SetAnnotationColorCommand>(
                            adoc.popup.editing_annotation, new_c), adoc.graph);
                        adoc.dirty = true;
                    }
                }

                float pos[2] = { a->pos.x, a->pos.y };
                ImGui::SetNextItemWidth(360.0f);
                if (ImGui::DragFloat2("pos", pos, 1.0f))
                {
                    Point const np{ pos[0], pos[1] };
                    if (np != a->pos)
                    {
                        adoc.command_stack.push(std::make_unique<SetAnnotationPosCommand>(
                            adoc.popup.editing_annotation, np), adoc.graph);
                        adoc.dirty = true;
                    }
                }

                float size[2] = { a->size.x, a->size.y };
                ImGui::SetNextItemWidth(360.0f);
                if (ImGui::DragFloat2("size", size, 1.0f, 8.0f, 4096.0f))
                {
                    Point const ns{ size[0], size[1] };
                    if (ns != a->size)
                    {
                        adoc.command_stack.push(std::make_unique<SetAnnotationSizeCommand>(
                            adoc.popup.editing_annotation, ns), adoc.graph);
                        adoc.dirty = true;
                    }
                }

                if (esc_now)
                {
                    coalesce_annotation_text();
                    close_annotation_popup();
                }
            }
            ImGui::EndPopup();
        }
        else if (adoc.popup.editing_annotation != invalid_annotation_id)
        {
            // Popup got dismissed externally (click-outside). ImGui
            // already closed the popup, so close_annotation_popup's
            // CloseCurrentPopup is a no-op; the helper still runs the
            // group close + flag clear consistently with all other
            // close paths.
            coalesce_annotation_text();
            close_annotation_popup();
        }

        char const* const node_popup_id = "##rename_node";
        if (adoc.popup.editing_node != invalid_node_id
            and not ImGui::IsPopupOpen(node_popup_id))
        {
            ImGui::OpenPopup(node_popup_id);
        }
        auto commit_node_rename = [&]()
        {
            piper::Node const* n = adoc.graph.find_node(adoc.popup.editing_node);
            if (n == nullptr) { return; }
            if (adoc.popup.node_name_buf == n->name) { return; }
            adoc.command_stack.push(std::make_unique<RenameNodeCommand>(
                            adoc.popup.editing_node, adoc.popup.node_name_buf), adoc.graph);
            adoc.dirty      = true;
            adoc.lint_dirty = true;
            adoc.adapter.rebuild();
        };
        auto close_node_popup = [&]()
        {
            adoc.popup.editing_node     = invalid_node_id;
            adoc.popup.node_name_buf_id = invalid_node_id;
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::BeginPopup(node_popup_id))
        {
            piper::Node const* n = adoc.graph.find_node(adoc.popup.editing_node);
            if (n == nullptr)
            {
                close_node_popup();
            }
            else
            {
                if (adoc.popup.node_name_buf_id != adoc.popup.editing_node)
                {
                    adoc.popup.node_name_buf_id = adoc.popup.editing_node;
                    adoc.popup.node_name_buf    = n->name;
                    ImGui::SetKeyboardFocusHere();
                }
                ImGui::TextUnformatted("Rename node");
                ImGui::Separator();
                ImGui::SetNextItemWidth(280.0f);
                bool const submit = ImGui::InputText(
                    "##node_name", &adoc.popup.node_name_buf,
                    ImGuiInputTextFlags_EnterReturnsTrue);
                if (submit)
                {
                    commit_node_rename();
                    close_node_popup();
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                {
                    close_node_popup();
                }
            }
            ImGui::EndPopup();
        }
        else if (adoc.popup.editing_node != invalid_node_id)
        {
            // Click-outside dismiss: persist the typed name.
            commit_node_rename();
            close_node_popup();
        }

        char const* const label_popup_id = "##rename_label";
        if (adoc.popup.editing_label != invalid_label_id
            and not ImGui::IsPopupOpen(label_popup_id))
        {
            ImGui::OpenPopup(label_popup_id);
        }
        auto commit_label_rename = [&]()
        {
            Label const* l = adoc.graph.find_label(adoc.popup.editing_label);
            if (l == nullptr) { return; }
            if (adoc.popup.label_name_buf == l->name) { return; }
            adoc.command_stack.push(std::make_unique<SetLabelNameCommand>(
                            adoc.popup.editing_label, adoc.popup.label_name_buf), adoc.graph);
            adoc.dirty      = true;
            adoc.lint_dirty = true;
            adoc.adapter.rebuild();
        };
        auto close_label_popup = [&]()
        {
            if (adoc.popup.label_group_open)
            {
                adoc.command_stack.close_group();
                adoc.popup.label_group_open = false;
            }
            adoc.popup.editing_label     = invalid_label_id;
            adoc.popup.label_name_buf_id = invalid_label_id;
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::BeginPopup(label_popup_id))
        {
            Label const* l = adoc.graph.find_label(adoc.popup.editing_label);
            if (l == nullptr)
            {
                close_label_popup();
            }
            else
            {
                if (adoc.popup.label_name_buf_id != adoc.popup.editing_label)
                {
                    adoc.popup.label_name_buf_id = adoc.popup.editing_label;
                    adoc.popup.label_name_buf    = l->name;
                    ImGui::SetKeyboardFocusHere();
                    if (not adoc.popup.label_group_open)
                    {
                        adoc.command_stack.open_group();
                        adoc.popup.label_group_open = true;
                    }
                }
                ImGui::TextUnformatted("Edit label  (Enter saves, Esc cancels)");
                ImGui::Separator();
                ImGui::TextUnformatted("Name");
                ImGui::SameLine(80.0f);
                ImGui::SetNextItemWidth(280.0f);
                bool const submit = ImGui::InputText(
                    "##label_name", &adoc.popup.label_name_buf,
                    ImGuiInputTextFlags_EnterReturnsTrue);

                float col[4] = {
                    float(l->color.r()) / 255.0f,
                    float(l->color.g()) / 255.0f,
                    float(l->color.b()) / 255.0f,
                    float(l->color.a()) / 255.0f,
                };
                ImGui::TextUnformatted("Color");
                ImGui::SameLine(80.0f);
                ImGui::SetNextItemWidth(280.0f);
                if (ImGui::ColorEdit4("##label_color", col,
                                       ImGuiColorEditFlags_AlphaBar))
                {
                    auto to_byte = [](float x) -> uint8_t
                    {
                        if (x <= 0.0f) { return 0; }
                        if (x >= 1.0f) { return 255; }
                        return uint8_t(x * 255.0f + 0.5f);
                    };
                    rgba const new_c = rgba::from_components(
                        to_byte(col[0]), to_byte(col[1]),
                        to_byte(col[2]), to_byte(col[3]));
                    if (new_c != l->color)
                    {
                        adoc.command_stack.push(std::make_unique<SetLabelColorCommand>(
                            adoc.popup.editing_label, new_c), adoc.graph);
                        adoc.dirty = true;
                        adoc.adapter.rebuild();
                    }
                }

                // Submit only fires on the name field's Enter; Esc
                // closes regardless of which widget has focus.
                if (submit)
                {
                    commit_label_rename();
                    close_label_popup();
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                {
                    close_label_popup();
                }
            }
            ImGui::EndPopup();
        }
        else if (adoc.popup.editing_label != invalid_label_id)
        {
            // Click-outside dismiss: persist the typed name.
            commit_label_rename();
            close_label_popup();
        }

        process_pending_close();
        return running_;
    }

    void MainWindow::process_editor_events(Document& doc)
    {
        auto const events = doc.editor.consume_events();

        int mutating = 0;
        for (auto const& ev : events)
        {
            switch (ev.kind)
            {
                case canvas::Event::NodeMoved:
                case canvas::Event::NodeDeleted:
                case canvas::Event::LinkCreated:
                case canvas::Event::PasteRequested:
                {
                    ++mutating;
                    break;
                }
                default:
                {
                    break;
                }
            }
        }
        bool const group_dispatch = mutating > 1;
        if (group_dispatch)
        {
            doc.command_stack.open_group();
        }

        bool dirty_rebuild = false;
        for (auto const& ev : events)
        {
            switch (ev.kind)
            {
                case canvas::Event::SelectionChanged:
                {
                    doc.selection.clear();
                    doc.selection.reserve(ev.selection.size());
                    for (auto const& cid : ev.selection)
                    {
                        doc.selection.push_back(NodeId(cid.v));
                    }
                    break;
                }
                case canvas::Event::NodeMoved:
                {
                    NodeId const id = NodeId(ev.node.v);
                    Point  const new_pos{ ev.pos.x, ev.pos.y };
                    // Labels share the NodeId space; route them to
                    // MoveLabelCommand since MoveNodeCommand silently
                    // no-ops on label IDs.
                    if (doc.graph.find_label(id) != nullptr)
                    {
                        doc.command_stack.push(std::make_unique<MoveLabelCommand>(id, new_pos), doc.graph);
                    }
                    else
                    {
                        doc.command_stack.push(std::make_unique<MoveNodeCommand>(id, new_pos), doc.graph);
                    }
                    doc.dirty     = true;
                    // NodeMoved doesn't change topology so lints are
                    // unaffected; flag is intentionally NOT set here.
                    dirty_rebuild = true;
                    break;
                }
                case canvas::Event::NodeDeleted:
                {
                    NodeId const id = NodeId(ev.node.v);
                    if (doc.graph.find_label(id) != nullptr)
                    {
                        doc.command_stack.push(std::make_unique<DeleteLabelCommand>(id), doc.graph);
                    }
                    else
                    {
                        doc.command_stack.push(std::make_unique<DeleteNodeCommand>(id), doc.graph);
                    }
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
                    break;
                }
                case canvas::Event::LinkCreated:
                {
                    PinRef const from = doc.adapter.pin_id_to_ref(ev.pin_from);
                    PinRef const to   = doc.adapter.pin_id_to_ref(ev.pin_to);
                    if (from.attr.empty() or to.attr.empty())
                    {
                        break;
                    }
                    // Authoritative domain check for node<->node links
                    // (same-node, kind/type mismatch, fan-in). Label
                    // endpoints resolve type/direction at build via the
                    // label cluster, so skip the node-only validator there.
                    bool const involves_label =
                        doc.graph.find_label(from.node) != nullptr
                        or doc.graph.find_label(to.node) != nullptr;
                    if (not involves_label)
                    {
                        piper::TypeCheck const tc;
                        if (piper::validate_connection(doc.graph, from, to, tc)
                            != piper::Connect::Allow)
                        {
                            break;
                        }
                    }
                    // Either endpoint may be a label (wildcard pin); the
                    // declared data_type comes from whichever side is a
                    // real Node attribute.
                    std::string data_type;
                    if (Node const* fn = doc.graph.find_node(from.node); fn != nullptr)
                    {
                        if (Attribute const* a = fn->find_attr(from.attr); a != nullptr)
                        {
                            data_type = a->data_type;
                        }
                    }
                    if (data_type.empty())
                    {
                        if (Node const* tn = doc.graph.find_node(to.node); tn != nullptr)
                        {
                            if (Attribute const* a = tn->find_attr(to.attr); a != nullptr)
                            {
                                data_type = a->data_type;
                            }
                        }
                    }
                    doc.command_stack.push(std::make_unique<CreateLinkCommand>(from, to, data_type), doc.graph);
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
                    break;
                }
                case canvas::Event::LinkDeleted:
                {
                    doc.command_stack.push(std::make_unique<DeleteLinkCommand>(LinkId(ev.link.v)), doc.graph);
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
                    break;
                }
                case canvas::Event::PinSideToggled:
                {
                    PinRef const ref = doc.adapter.pin_id_to_ref(ev.pin_from);
                    if (ref.attr.empty())
                    {
                        break;
                    }
                    bool cur = false;
                    if (Node const* n = doc.graph.find_node(ref.node); n != nullptr)
                    {
                        if (Attribute const* a = n->find_attr(ref.attr); a != nullptr)
                        {
                            cur = a->flip_side;
                        }
                    }
                    doc.command_stack.push(
                        std::make_unique<SetPinFlipSideCommand>(ref.node, ref.attr, not cur),
                        doc.graph);
                    doc.dirty     = true;
                    dirty_rebuild = true;
                    break;
                }
                case canvas::Event::CopyRequested:
                {
                    copy_to_clipboard(doc, ev.selection);
                    break;
                }
                case canvas::Event::PasteRequested:
                {
                    doc.command_stack.open_group();
                    if (paste_from_clipboard(doc, ev.pos))
                    {
                        doc.dirty      = true;
                        doc.lint_dirty = true;
                        dirty_rebuild  = true;
                    }
                    doc.command_stack.close_group();
                    break;
                }
                case canvas::Event::CutRequested:
                {
                    if (ev.selection.empty())
                    {
                        break;
                    }
                    copy_to_clipboard(doc, ev.selection);
                    doc.command_stack.open_group();
                    for (canvas::NodeId const cn : ev.selection)
                    {
                        NodeId const id = NodeId(cn.v);
                        // Labels share the NodeId space; route them to
                        // DeleteLabelCommand or DeleteNodeCommand
                        // silently no-ops on label ids.
                        if (doc.graph.find_label(id) != nullptr)
                        {
                            doc.command_stack.push(std::make_unique<DeleteLabelCommand>(id), doc.graph);
                        }
                        else
                        {
                            doc.command_stack.push(std::make_unique<DeleteNodeCommand>(id), doc.graph);
                        }
                    }
                    doc.command_stack.close_group();
                    doc.dirty      = true;
                    doc.lint_dirty = true;
                    dirty_rebuild  = true;
                    break;
                }
                case canvas::Event::DuplicateRequested:
                {
                    if (ev.selection.empty())
                    {
                        break;
                    }
                    copy_to_clipboard(doc, ev.selection);
                    // Anchor the duplicates at +offset from the originals
                    // (a tiny diagonal nudge), not at the cursor — Ctrl+D
                    // should not teleport a selection across the canvas.
                    ImVec2 const anchor{
                        clipboard_.origin.x + 20.0f,
                        clipboard_.origin.y + 20.0f,
                    };
                    doc.command_stack.open_group();
                    if (paste_from_clipboard(doc, anchor))
                    {
                        doc.dirty      = true;
                        doc.lint_dirty = true;
                        dirty_rebuild  = true;
                    }
                    doc.command_stack.close_group();
                    break;
                }
                case canvas::Event::UndoRequested:
                {
                    if (doc.command_stack.can_undo())
                    {
                        doc.command_stack.undo(doc.graph);
                        doc.dirty      = true;
                        doc.lint_dirty = true;
                        dirty_rebuild  = true;
                    }
                    break;
                }
                case canvas::Event::RedoRequested:
                {
                    if (doc.command_stack.can_redo())
                    {
                        doc.command_stack.redo(doc.graph);
                        doc.dirty      = true;
                        doc.lint_dirty = true;
                        dirty_rebuild  = true;
                    }
                    break;
                }
                case canvas::Event::DoubleClicked:
                {
                    NodeId const id = NodeId(ev.node.v);
                    if (id != invalid_node_id)
                    {
                        // Label takes priority over Node since labels
                        // share the NodeId space.
                        if (doc.graph.find_label(id) != nullptr)
                        {
                            doc.popup.editing_label     = id;
                            doc.popup.label_name_buf_id = invalid_label_id;
                        }
                        else if (doc.graph.find_node(id) != nullptr)
                        {
                            doc.popup.editing_node     = id;
                            doc.popup.node_name_buf_id = invalid_node_id;
                        }
                    }
                    else
                    {
                        // Hit-test annotations on empty canvas.
                        Point const p{ ev.pos.x, ev.pos.y };
                        for (auto const& a : doc.graph.annotations())
                        {
                            if (p.x >= a.pos.x and p.x < a.pos.x + a.size.x
                                and p.y >= a.pos.y and p.y < a.pos.y + a.size.y)
                            {
                                doc.popup.editing_annotation = a.id;
                                break;
                            }
                        }
                    }
                    break;
                }
                case canvas::Event::ExtraDragStarted:
                {
                    Point const p{ ev.pos.x, ev.pos.y };
                    for (auto const& a : doc.graph.annotations())
                    {
                        if (p.x >= a.pos.x and p.x < a.pos.x + a.size.x
                            and p.y >= a.pos.y and p.y < a.pos.y + a.size.y)
                        {
                            doc.popup.dragging_annotation          = a.id;
                            doc.popup.annotation_drag_start_pos    = a.pos;
                            doc.popup.annotation_drag_start_canvas = ev.pos;
                            break;
                        }
                    }
                    break;
                }
                case canvas::Event::ExtraDragMoved:
                {
                    if (doc.popup.dragging_annotation != invalid_annotation_id)
                    {
                        Annotation* a =
                            doc.graph.find_annotation_mut(doc.popup.dragging_annotation);
                        if (a != nullptr)
                        {
                            a->pos.x = doc.popup.annotation_drag_start_pos.x
                                     + (ev.pos.x - doc.popup.annotation_drag_start_canvas.x);
                            a->pos.y = doc.popup.annotation_drag_start_pos.y
                                     + (ev.pos.y - doc.popup.annotation_drag_start_canvas.y);
                        }
                    }
                    break;
                }
                case canvas::Event::ExtraDragEnded:
                {
                    if (doc.popup.dragging_annotation != invalid_annotation_id)
                    {
                        Annotation* a =
                            doc.graph.find_annotation_mut(doc.popup.dragging_annotation);
                        if (a != nullptr)
                        {
                            Point const final_pos{
                                doc.popup.annotation_drag_start_pos.x
                                    + (ev.pos.x - doc.popup.annotation_drag_start_canvas.x),
                                doc.popup.annotation_drag_start_pos.y
                                    + (ev.pos.y - doc.popup.annotation_drag_start_canvas.y),
                            };
                            // Restore the original position on the live
                            // graph, then apply the command so apply()
                            // moves it forward and revert() snaps back.
                            a->pos = doc.popup.annotation_drag_start_pos;
                            if (final_pos != doc.popup.annotation_drag_start_pos)
                            {
                                doc.command_stack.push(std::make_unique<SetAnnotationPosCommand>(
                            doc.popup.dragging_annotation, final_pos), doc.graph);
                                doc.dirty = true;
                            }
                        }
                        doc.popup.dragging_annotation = invalid_annotation_id;
                    }
                    break;
                }
                default:
                {
                    break;
                }
            }
        }

        if (group_dispatch)
        {
            doc.command_stack.close_group();
        }
        if (dirty_rebuild)
        {
            doc.adapter.rebuild();
        }
    }
}
