#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <portable-file-dialogs.h>

#include "piper/app/autosave.h"
#include "piper/app/load_diagnostics.h"
#include "piper/app/main_window.h"
#include "piper/app/node_packs.h"
#include "piper/app/settings.h"
#include "piper/app/ui.h"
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

    void MainWindow::store_settings(Settings const& settings)
    {
        if (std::error_code const error = save_settings(settings))
        {
            log(Diagnostic::Severity::Warning, "Settings not saved: " + error.message());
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
        store_settings(s);
    }

    void MainWindow::draw_recent_menu(bool recent_was_open)
    {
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
                store_settings(cleared);
            }
            ImGui::EndMenu();
            if (not to_open.empty())
            {
                load_file(to_open);
            }
        }
    }

    void MainWindow::open_file(Document const& doc)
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

    std::error_code MainWindow::load_file(std::string const& path)
    {
        std::string const blocker = open_file_blocker(path);
        if (not blocker.empty())
        {
            log(Diagnostic::Severity::Error, "Could not open " + path + ": " + blocker);
            return std::make_error_code(std::errc::no_such_file_or_directory);
        }
        std::ifstream f(path);
        if (not f.is_open())
        {
            log(Diagnostic::Severity::Error, "Could not open " + path);
            return std::make_error_code(std::errc::io_error);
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
            return std::make_error_code(std::errc::invalid_argument);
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
            return std::make_error_code(std::errc::invalid_argument);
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

            stop_live_engine(*target);
            target->graph         = std::move(p.graph);
            target->load_diagnostics.clear();
            for (auto const& d : p.diagnostics)
            {
                if (describes_graph(d.kind))
                {
                    target->load_diagnostics.push_back(d);
                }
            }
            target->problems.assign({});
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
            target->editor.request_fit({}, 1.0f);
            restore_file_settings(*target);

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
        return {};
    }

    std::error_code MainWindow::save(Document& doc)
    {
        if (not doc.loaded_path.empty())
        {
            return save_to(doc, doc.loaded_path);
        }
        return save_as(doc);
    }

    std::error_code MainWindow::save_as(Document& doc)
    {
        auto picked = pfd::save_file(
            "Save Piper file as",
            dialog_start_dir(doc.loaded_path),
            { "Piper graphs", "*.piper", "All files", "*" }).result();
        if (picked.empty())
        {
            return std::make_error_code(std::errc::operation_canceled);
        }
        return save_to(doc, picked);
    }

    std::error_code MainWindow::save_all()
    {
        for (int i = 0; i < int(documents_.size()); ++i)
        {
            if (documents_[i]->dirty)
            {
                active_doc_idx_ = i;
                if (std::error_code const error = save(*documents_[i]))
                {
                    return error;
                }
            }
        }
        return {};
    }

    std::error_code MainWindow::save_to(Document& doc, std::string const& path)
    {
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
            if (other->loaded_path == path)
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
                return std::make_error_code(std::errc::io_error);
            }
            f << json;
            if (not f)
            {
                log(Diagnostic::Severity::Error, "Save failed: could not write " + tmp_path.string());
                return std::make_error_code(std::errc::io_error);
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
            return ec;
        }

        log(Diagnostic::Severity::Info, "Saved " + target.filename().string());
        doc.loaded_path = path;
        doc.dirty       = false;
        doc.probes.prune_dormant();
        save_probes(doc);
        save_timing(doc);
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
            if (other->loaded_path == path)
            {
                other->dirty = false;
            }
        }
        return {};
    }

    void MainWindow::load_node_types(Document const& doc)
    {
        auto picked = pfd::open_file(
            "Load node types JSON",
            dialog_start_dir(doc.loaded_path),
            { "Node packs", "*.json", "All files", "*" }).result();
        if (picked.empty())
        {
            return;
        }
        NodePackLoadResult const r = load_node_pack(picked.front(), registry_);
        if (r.added > 0)
        {
            log(Diagnostic::Severity::Info, "Loaded " + std::to_string(r.added) + " node type(s)");
            refresh_after_pack_load();
        }
        if (r.skipped > 0)
        {
            log(Diagnostic::Severity::Warning, std::to_string(r.skipped) + " duplicate type(s) skipped");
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
}
