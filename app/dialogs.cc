#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>
#include <portable-file-dialogs.h>

#include "piper/app/actions.h"
#include "piper/app/bundled_fonts.h"
#include "piper/app/bundled_licenses.h"
#include "piper/app/main_window.h"
#include "piper/app/project_license.h"
#include "piper/app/settings.h"
#include "piper/app/ui.h"

namespace piper::studio
{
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

    void MainWindow::draw_font_picker()
    {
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
                    store_settings(s);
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
                    store_settings(s);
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
    }

    void MainWindow::draw_shortcuts()
    {
        if (shortcuts_open_)
        {
            ImGui::OpenPopup("##shortcuts");
            shortcuts_open_ = false;
        }
        if (ImGui::BeginPopup("##shortcuts"))
        {
            std::string group;
            for (Action const& action : actions_)
            {
                if (action.chords[0] == 0)
                {
                    continue;
                }
                if (action.group != group)
                {
                    group = action.group;
                    ImGui::Spacing();
                    ImGui::TextDisabled("%s", group.c_str());
                }
                std::string keys = chord_text(action.chords[0]);
                if (action.chords[1] != 0)
                {
                    keys += " / " + chord_text(action.chords[1]);
                }
                ImGui::Text("  %-24s  %s", keys.c_str(), action.label.c_str());
            }
            ImGui::Spacing();
            ui::muted("Edit keys, F and M work with the mouse over the canvas, Escape over the scope.");
            ImGui::Separator();
            if (ImGui::Button("Close"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    void MainWindow::draw_about()
    {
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
    }
}
