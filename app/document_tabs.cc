#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#include <imgui.h>

#include "piper/app/autosave.h"
#include "piper/app/main_window.h"

namespace piper::studio
{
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
        return ref;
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
        title += std::to_string(doc.session_id);
        return title;
    }

    void MainWindow::draw_tabs()
    {
        ImGuiTabBarFlags const flags = ImGuiTabBarFlags_Reorderable
                                      | ImGuiTabBarFlags_FittingPolicyScroll
                                      | ImGuiTabBarFlags_TabListPopupButton;
        if (ImGui::BeginTabBar("##doc_tabs", flags))
        {
            // Changed by anything but a click on a tab: the bar follows, one frame later.
            bool const pushed = active()->session_id != shown_tab_;
            for (int i = 0; i < int(documents_.size()); ++i)
            {
                ImGuiTabItemFlags tab_flags = ImGuiTabItemFlags_None;
                if (pushed and i == active_doc_idx_)
                {
                    tab_flags = ImGuiTabItemFlags_SetSelected;
                }
                bool open = true;
                if (ImGui::BeginTabItem(tab_title(*documents_[i], i).c_str(), &open, tab_flags))
                {
                    shown_tab_ = documents_[i]->session_id;
                    if (not pushed)
                    {
                        active_doc_idx_ = i;
                    }
                    ImGui::EndTabItem();
                }
                if (not open)
                {
                    request_close(i);
                }
            }
            ImGui::EndTabBar();
        }
    }

    void MainWindow::request_close(int idx)
    {
        if (idx < 0 or idx >= int(documents_.size()))
        {
            return;
        }
        if (documents_[idx]->dirty)
        {
            confirm_close_idx_     = idx;
            confirm_close_pending_ = true;
            return;
        }
        pending_close_idx_ = idx;
    }

    void MainWindow::draw_confirm_close()
    {
        if (confirm_close_pending_)
        {
            confirm_close_pending_ = false;
            ImGui::OpenPopup("##confirm_close");
        }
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
                    if (not save(cd))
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
        if (pending_close_idx_ < active_doc_idx_ or active_doc_idx_ == int(documents_.size()))
        {
            --active_doc_idx_;
        }
        pending_close_idx_ = -1;
    }

    void MainWindow::request_quit()
    {
        // Just mark; the next draw() decides whether to pop a dialog
        // or quit straight away. Lets us be called from outside an
        // ImGui frame (e.g. main.cc when GLFW reports the window was
        // closed via the title-bar X).
        quit_requested_ = true;
    }

    void MainWindow::resolve_quit_request()
    {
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
                ImGui::OpenPopup("##confirm_quit");
            }
            else
            {
                running_ = false;
            }
        }
    }

    void MainWindow::draw_confirm_quit()
    {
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
                if (not save_all())
                {
                    running_ = false;
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard and quit"))
            {
                running_ = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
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
                std::error_code const error = autosave_write(*doc);
                if (error and error != doc->autosave_error)
                {
                    log(Diagnostic::Severity::Warning, "Autosave failed: " + error.message());
                }
                doc->autosave_error = error;
            }
        }
    }

    void MainWindow::draw_autosave_recovery()
    {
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
                if (not load_file(to_open))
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
    }
}
