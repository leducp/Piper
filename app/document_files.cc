#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <portable-file-dialogs.h>

#include "piper/app/load_diagnostics.h"
#include "piper/app/main_window.h"
#include "piper/app/node_packs.h"
#include "piper/app/settings.h"
#include "piper/app/ui.h"
#include "piper/file.h"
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
            dialog_start_dir(doc.file->path),
            { "Piper graphs", "*.piper *.json", "All files", "*" }).result();
        if (not picked.empty())
        {
            load_file(picked.front());
        }
    }

    std::error_code MainWindow::load_file(std::string const& path)
    {
        std::shared_ptr<PipelineFile> file;
        if (Document const* shown = find_document(documents_, path))
        {
            file = shown->file;
            log(Diagnostic::Severity::Info, "'" + path + "' is already open");
        }
        else
        {
            result<PipelineFile> read = read_pipelines(path);
            if (not read)
            {
                return read.error();
            }
            file       = std::make_shared<PipelineFile>(std::move(*read));
            file->path = path;
        }
        if (std::error_code const error = open_tabs(file, path))
        {
            return error;
        }
        touch_recent_file(path);
        return {};
    }

    std::error_code MainWindow::recover_autosave(std::string const& path)
    {
        result<PipelineFile> read = read_pipelines(path);
        if (not read)
        {
            return read.error();
        }
        auto const file = std::make_shared<PipelineFile>(std::move(*read));
        if (std::error_code const error = open_tabs(file, path))
        {
            return error;
        }
        for (auto const& doc : documents_)
        {
            if (doc->file == file)
            {
                doc->dirty         = true;
                doc->autosave_path = path;
            }
        }
        return {};
    }

    result<PipelineFile> MainWindow::read_pipelines(std::string const& path)
    {
        result<std::string> const text = read_file(path);
        if (not text)
        {
            log(Diagnostic::Severity::Error, "Could not open " + path + ": " + text.error().message());
            return std::unexpected(text.error());
        }
        try
        {
            return PipelineFile{ {}, v2::split_bundle(*text) };
        }
        catch (std::exception const& e)
        {
            std::fprintf(stderr, "load failed: %s\n", e.what());
            log(Diagnostic::Severity::Error,
                std::string{"Load failed: "} + e.what());
            return std::unexpected(std::make_error_code(std::errc::invalid_argument));
        }
    }

    std::error_code MainWindow::open_tabs(std::shared_ptr<PipelineFile> const& file, std::string const& source)
    {
        int shown = -1;
        for (std::size_t i = 0; i < file->pipelines.size(); ++i)
        {
            auto const tab = std::find_if(documents_.begin(), documents_.end(),
                [&](auto const& doc) { return doc->file == file and doc->file_index == i; });
            if (tab != documents_.end())
            {
                if (shown < 0)
                {
                    shown = int(tab - documents_.begin());
                }
                continue;
            }
            v2::BundleLoadResult bundle = v2::deserialize_bundle(file->pipelines[i], registry_);
            for (auto const& d : bundle.diagnostics)
            {
                log(d.severity(), source + ": " + d.message);
            }
            for (v2::Pipeline& pipeline : bundle.pipelines)
            {
                open_pipeline(std::move(pipeline), file, i, source);
                shown = active_doc_idx_;
            }
        }
        if (shown < 0)
        {
            std::fprintf(stderr, "load: %s contained no pipelines\n", source.c_str());
            log(Diagnostic::Severity::Warning, "'" + source + "' contained no pipelines");
            return std::make_error_code(std::errc::invalid_argument);
        }
        active_doc_idx_ = shown;
        return {};
    }

    void MainWindow::open_pipeline(v2::Pipeline pipeline, std::shared_ptr<PipelineFile> const& file,
                                   std::size_t index, std::string const& source)
    {
        // An empty untitled tab is reused, so opening a file on startup
        // doesn't leave one behind.
        Document*  target   = active();
        bool const reusable = (target != nullptr
                               and target->file->path.empty()
                               and target->graph.nodes().empty()
                               and not target->dirty);
        if (not reusable)
        {
            target = &add_untitled_document();
        }

        stop_live_engine(*target);
        target->graph         = std::move(pipeline.graph);
        target->load_diagnostics.clear();
        for (auto const& d : pipeline.diagnostics)
        {
            if (describes_graph(d.kind))
            {
                target->load_diagnostics.push_back(d);
            }
        }
        target->problems.assign({});
        target->lint_dirty    = true;
        target->file          = file;
        target->file_index    = index;
        target->pipeline_name = std::move(pipeline.name);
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

        std::string origin = source;
        if (not target->pipeline_name.empty())
        {
            origin += " [" + target->pipeline_name + "]";
        }
        for (auto const& d : pipeline.diagnostics)
        {
            log(d.severity(), origin + ": " + d.message);
        }
    }

    std::error_code MainWindow::save(Document& doc)
    {
        if (not doc.file->path.empty())
        {
            return save_to(doc, doc.file->path);
        }
        return save_as(doc);
    }

    std::error_code MainWindow::save_as(Document& doc)
    {
        auto picked = pfd::save_file(
            "Save Piper file as",
            dialog_start_dir(doc.file->path),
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
        if (std::error_code const error = save_document(documents_, doc, path))
        {
            std::string reason = error.message();
            if (error == std::errc::device_or_resource_busy)
            {
                reason = "it is open in another tab";
            }
            log(Diagnostic::Severity::Error, "Could not save " + path + ": " + reason);
            return error;
        }
        log(Diagnostic::Severity::Info, "Saved " + std::filesystem::path{ path }.filename().string());
        for (auto const& tab : documents_)
        {
            if (tab->file == doc.file)
            {
                tab->probes.prune_dormant();
                save_probes(*tab);
                save_timing(*tab);
            }
        }
        touch_recent_file(path);
        return {};
    }

    void MainWindow::load_node_types(Document const& doc)
    {
        auto picked = pfd::open_file(
            "Load node types JSON",
            dialog_start_dir(doc.file->path),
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
