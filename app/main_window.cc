#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include <imgui.h>

#include "piper/app/autosave.h"
#include "piper/app/bundled_theme.h"
#include "piper/app/main_window.h"
#include "piper/app/node_packs.h"
#include "piper/app/palette.h"
#include "piper/app/settings.h"
#include "piper/app/theme_loader.h"
#include "piper/app/ui.h"
#include "piper/builtin_nodes.h"
#include "piper/theme.h"

namespace piper::studio
{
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

        if (check_settings())
        {
            log(Diagnostic::Severity::Warning, "The settings cannot be read: the next change of a setting keeps them as "
                                                   + settings_path() + ".bad");
        }
        Settings const s = load_settings();
        if (s.recent_files.has_value())
        {
            recent_files_ = *s.recent_files;
        }
        use_saved_font(s);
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
                save_font();
            }
        }

        apply_current_theme();

        autosave_pending_ = scan_autosave_dir();
        if (not autosave_pending_.empty())
        {
            autosave_recovery_open_ = true;
        }
    }

    void MainWindow::use_saved_font(Settings const& settings)
    {
        if (settings.font_path.has_value())
        {
            theme_.font_path = *settings.font_path;
        }
        if (settings.font_size.has_value())
        {
            theme_.font_size = *settings.font_size;
        }
    }

    void MainWindow::save_font()
    {
        Settings settings;
        settings.font_path = theme_.font_path;
        settings.font_size = theme_.font_size;
        store_settings(settings);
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
        bool const snap = canvas_style_.snap_to_grid;
        canvas_style_  = canvas::Style{};
        canvas_style_.snap_to_grid = snap;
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
            piper::Theme const previous = std::exchange(theme_, std::move(result.theme));
            use_saved_font(load_settings());
            apply_current_theme();
            if (theme_.font_path != previous.font_path or theme_.font_size != previous.font_size)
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

    void MainWindow::draw_menu_bar(Document const& doc)
    {
        bool const recent_was_open = recent_menu_open_;
        recent_menu_open_ = false;
        if (ImGui::BeginMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                action_menu_item(actions_, "file.new");
                action_menu_item(actions_, "file.open");
                draw_recent_menu(recent_was_open);
                action_menu_item(actions_, "file.save");
                action_menu_item(actions_, "file.save_as");
                ImGui::Separator();
                action_menu_item(actions_, "file.node_types");
                ImGui::Separator();
                action_menu_item(actions_, "file.next_tab");
                action_menu_item(actions_, "file.close");
                ImGui::Separator();
                action_menu_item(actions_, "file.quit");
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit"))
            {
                action_menu_item(actions_, "edit.undo");
                action_menu_item(actions_, "edit.redo");
                ImGui::Separator();
                for (char const* id : { "edit.cut", "edit.copy", "edit.paste", "edit.duplicate", "edit.delete" })
                {
                    action_menu_item(actions_, id);
                }
                ImGui::Separator();
                std::string const align_reason = arrange_blocker(doc, 2);
                bool const align_open = ImGui::BeginMenu("Align", align_reason.empty());
                ui::reason_tooltip(align_reason);
                if (align_open)
                {
                    for (char const* id : { "align.left", "align.right", "align.top", "align.bottom" })
                    {
                        action_menu_item(actions_, id);
                    }
                    ImGui::Separator();
                    action_menu_item(actions_, "align.centre_h");
                    action_menu_item(actions_, "align.centre_v");
                    ImGui::EndMenu();
                }
                std::string const distribute_reason = arrange_blocker(doc, 3);
                bool const distribute_open = ImGui::BeginMenu("Distribute", distribute_reason.empty());
                ui::reason_tooltip(distribute_reason);
                if (distribute_open)
                {
                    action_menu_item(actions_, "distribute.h");
                    action_menu_item(actions_, "distribute.v");
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View"))
            {
                for (char const* id : { "workspace.edit", "workspace.run", "workspace.check" })
                {
                    action_menu_item(actions_, id);
                }
                ImGui::Separator();
                for (char const* id : { "view.inspector", "view.fit", "view.snap", "view.minimap",
                                        "view.colour_rate", "view.colour_type", "view.find", "view.palette",
                                        "view.font" })
                {
                    action_menu_item(actions_, id);
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help"))
            {
                for (char const* id : { "view.palette", "help.shortcuts", "help.about" })
                {
                    action_menu_item(actions_, id);
                }
                ImGui::EndMenu();
            }
            ImGui::EndMenuBar();
        }
    }

    bool MainWindow::draw()
    {
        if (documents_.empty())
        {
            add_untitled_document();
        }

        actions_ = menu_actions(*active());
        run_shortcuts();
        Document& doc = *active();

        doc.scope.hovered = false;

        poll_theme_reload();
        poll_autosave();
        tick_stage_cycle(doc);
        refresh_probes(doc);
        for (auto& d : documents_)
        {
            tick_engine_live(*d);
        }
        refresh_problems(doc);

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
        resolve_quit_request();

        draw_menu_bar(doc);
        draw_tabs();
        draw_confirm_quit();
        draw_confirm_close();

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

        run_palette(adoc);
        draw_font_picker();
        draw_shortcuts();
        draw_about();
        draw_autosave_recovery();

        settle_hidden_popups(adoc);
        draw_edit_popup(adoc);
        for (auto& d : documents_)
        {
            d->held_edit.end_frame();
        }

        process_pending_close();
        return running_;
    }
}
