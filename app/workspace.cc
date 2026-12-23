#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

#include <imgui.h>

#include "piper/app/main_window.h"
#include "piper/app/ui.h"
#include "piper/app/workspace.h"

namespace piper::studio
{
    char const* severity_name(Diagnostic::Severity severity)
    {
        switch (severity)
        {
            case Diagnostic::Severity::Error:
            {
                return "error";
            }
            case Diagnostic::Severity::Warning:
            {
                return "warning";
            }
            case Diagnostic::Severity::Info:
            {
                return "info";
            }
        }
        return "error";
    }

    std::string severity_count(Diagnostic::Severity severity, std::size_t count)
    {
        std::string word = severity_name(severity);
        if (count != 1 and severity != Diagnostic::Severity::Info)
        {
            word += "s";
        }
        return std::to_string(count) + " " + word;
    }

    std::string log_line(SessionLog::Entry const& entry)
    {
        std::string text = clock_time(entry.time) + "  " + entry.text;
        if (entry.repeats > 0)
        {
            text += " (x" + std::to_string(entry.repeats + 1) + ")";
        }
        return text;
    }

    bool segment_button(char const* id, char const* label, char const* hint,
                        bool selected, ImU32 dot, std::string_view reason)
    {
        ui::Palette const& palette = ui::palette();
        ImGuiStyle const& style = ImGui::GetStyle();
        float const gap    = style.ItemInnerSpacing.x;
        float const line   = ImGui::GetTextLineHeight();
        float       dot_w  = 0.0f;
        if (dot != 0)
        {
            dot_w = line * 0.5f + gap;
        }
        ImVec2 const label_size = ImGui::CalcTextSize(label);
        float        hint_w     = 0.0f;
        if (hint != nullptr)
        {
            hint_w = gap * 2.0f + ImGui::CalcTextSize(hint).x;
        }
        ImVec2 const size{ style.FramePadding.x * 2.0f + dot_w + label_size.x + hint_w,
                           ImGui::GetFrameHeight() };

        ImU32 fill       = palette.panel;
        ImU32 hover      = palette.panel3;
        ImU32 text       = palette.muted;
        ImU32 hint_color = palette.dim;
        if (selected)
        {
            fill       = palette.accent2;
            hover      = palette.accent2;
            text       = IM_COL32(0xFF, 0xFF, 0xFF, 0xFF);
            hint_color = IM_COL32(0xFF, 0xFF, 0xFF, 0xB0);
        }
        ImGui::PushStyleColor(ImGuiCol_Button, fill);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, hover);
        ui::begin_greyed(reason);
        bool const pressed = ImGui::Button(id, size);
        ui::end_greyed(reason);
        ImGui::PopStyleColor(3);

        float alpha = 1.0f;
        if (not reason.empty())
        {
            alpha = style.DisabledAlpha;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 const min = ImGui::GetItemRectMin();
        float x = min.x + style.FramePadding.x;
        float const y = min.y + style.FramePadding.y;
        if (dot != 0)
        {
            float const r = line * 0.25f;
            dl->AddCircleFilled(ImVec2{ x + r, y + line * 0.5f }, r, ImGui::GetColorU32(dot, alpha));
            x += dot_w;
        }
        dl->AddText(ImVec2{ x, y }, ImGui::GetColorU32(text, alpha), label);
        if (hint != nullptr)
        {
            x += label_size.x + gap * 2.0f;
            dl->AddText(ImVec2{ x, y }, ImGui::GetColorU32(hint_color, alpha), hint);
        }
        return pressed and reason.empty();
    }

    void draw_splitter(char const* id, ImVec2 pos, ImVec2 size, float& value,
                       float direction, bool horizontal)
    {
        ImGui::SetCursorScreenPos(pos);
        ImGui::InvisibleButton(id, size);
        bool const active = ImGui::IsItemActive();
        if (active)
        {
            float delta = ImGui::GetIO().MouseDelta.x;
            if (horizontal)
            {
                delta = ImGui::GetIO().MouseDelta.y;
            }
            value += direction * delta;
        }
        if (active or ImGui::IsItemHovered())
        {
            ImGuiMouseCursor cursor = ImGuiMouseCursor_ResizeEW;
            if (horizontal)
            {
                cursor = ImGuiMouseCursor_ResizeNS;
            }
            ImGui::SetMouseCursor(cursor);
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                ImGui::GetColorU32(ImGuiCol_SeparatorHovered));
        }
    }

    void MainWindow::set_workspace(Workspace workspace)
    {
        workspace_ = workspace;
    }

    std::string MainWindow::inspector_blocker() const
    {
        if (workspace_ == Workspace::Check)
        {
            return "Check has no inspector";
        }
        return {};
    }

    void MainWindow::toggle_inspector()
    {
        if (not inspector_blocker().empty())
        {
            return;
        }
        WorkspaceLayout& layout = layouts_[std::size_t(workspace_)];
        layout.inspector_open = not layout.inspector_open;
    }

    void MainWindow::draw_workspace(Document& doc, ImVec2 origin, ImVec2 size)
    {
        WorkspaceLayout& layout = layouts_[std::size_t(workspace_)];
        float const split       = 6.0f * dpi_scale_;
        float const min_panel   = 180.0f * dpi_scale_;
        float const max_panel   = std::max(min_panel, size.x * 0.45f);
        bool  const run         = workspace_ == Workspace::Run;
        bool  const has_inspector = workspace_ != Workspace::Check;
        if (not run)
        {
            scope_drop_min_ = ImVec2{};
            scope_drop_max_ = ImVec2{};
        }

        layout.side_width = std::clamp(layout.side_width, min_panel, max_panel);
        float right_w = 0.0f;
        float const collapsed_w = ImGui::GetFrameHeight() + 2.0f * ImGui::GetStyle().WindowPadding.x;
        if (has_inspector)
        {
            right_w = collapsed_w + split;
            if (layout.inspector_open)
            {
                layout.inspector_width = std::clamp(layout.inspector_width, min_panel, max_panel);
                right_w = layout.inspector_width + split;
            }
        }
        float const canvas_w = std::max(size.x - layout.side_width - split - right_w, 80.0f);

        ImGui::SetCursorScreenPos(origin);
        ImGui::BeginChild("##side_pane", ImVec2{ layout.side_width, size.y }, ImGuiChildFlags_Borders);
        switch (workspace_)
        {
            case Workspace::Edit:
            {
                draw_profiles(doc);
                break;
            }
            case Workspace::Run:
            {
                draw_run_side(doc);
                break;
            }
            case Workspace::Check:
            {
                draw_check_side(doc);
                break;
            }
        }
        ImGui::EndChild();
        draw_splitter("##side_split", ImVec2{ origin.x + layout.side_width, origin.y },
                      ImVec2{ split, size.y }, layout.side_width, 1.0f, false);

        float const centre_x = origin.x + layout.side_width + split;
        float canvas_h = size.y;
        if (run)
        {
            float const min_dock = 120.0f * dpi_scale_;
            layout.dock_height = std::clamp(layout.dock_height, min_dock,
                                            std::max(min_dock, size.y - min_dock));
            canvas_h = size.y - layout.dock_height - split;
        }
        ImGui::SetCursorScreenPos(ImVec2{ centre_x, origin.y });
        ImGui::BeginChild("##canvas_pane", ImVec2{ canvas_w, canvas_h }, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        draw_canvas(doc);
        ImGui::EndChild();

        if (run)
        {
            draw_splitter("##dock_split", ImVec2{ centre_x, origin.y + canvas_h },
                          ImVec2{ canvas_w, split }, layout.dock_height, -1.0f, true);
            ImGui::SetCursorScreenPos(ImVec2{ centre_x, origin.y + canvas_h + split });
            ImGui::BeginChild("##live_dock", ImVec2{ canvas_w, layout.dock_height },
                              ImGuiChildFlags_Borders);
            draw_live_dock(doc, ImGui::GetContentRegionAvail());
            ImGui::EndChild();
        }

        if (not has_inspector)
        {
            return;
        }
        float const right_x = centre_x + canvas_w;
        if (not layout.inspector_open)
        {
            ImGui::SetCursorScreenPos(ImVec2{ right_x + split, origin.y });
            ImGui::BeginChild("##inspector_collapsed", ImVec2{ collapsed_w, size.y },
                              ImGuiChildFlags_Borders);
            if (ImGui::ArrowButton("##inspector_open", ImGuiDir_Left))
            {
                toggle_inspector();
            }
            ImGui::SetItemTooltip("Open the inspector (Ctrl+B)");
            ImGui::EndChild();
            return;
        }
        draw_splitter("##inspector_split", ImVec2{ right_x, origin.y },
                      ImVec2{ split, size.y }, layout.inspector_width, -1.0f, false);
        ImGui::SetCursorScreenPos(ImVec2{ right_x + split, origin.y });
        ImGui::BeginChild("##inspector_pane", ImVec2{ layout.inspector_width, size.y },
                          ImGuiChildFlags_Borders);
        // The button sits on the panel's own title row.
        ImVec2 const top = ImGui::GetCursorPos();
        ImGui::SetCursorPosX(top.x + ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight());
        if (ImGui::ArrowButton("##inspector_close", ImGuiDir_Right))
        {
            toggle_inspector();
        }
        ImGui::SetItemTooltip("Collapse the inspector (Ctrl+B)");
        ImGui::SetCursorPos(top);
        draw_inspector(doc);
        ImGui::EndChild();
    }

    void MainWindow::draw_inspector(Document& doc)
    {
        NodeId selected = invalid_node_id;
        if (not doc.editor.selection_ids().empty())
        {
            selected = doc.editor.selection_ids().front().v;
        }
        // Node ids repeat across tabs: a field must not stay active in the next one.
        ImGui::PushID(&doc);
        if (inspector_.draw(doc.graph, registry_, doc.command_stack, doc.held_edit, selected, doc.active_profile))
        {
            doc.edited();
        }
        ImGui::PopID();
    }

    void MainWindow::draw_profiles(Document& doc)
    {
        std::string const previous_profile = doc.active_profile;
        if (profiles_panel_.draw(doc.graph, registry_, doc.command_stack, doc.active_profile,
                                 doc.profile_rows))
        {
            doc.adapter.set_active_profile(doc.active_profile);
            doc.edited();
        }
        if (doc.active_profile != previous_profile)
        {
            doc.lint_dirty = true;
            apply_live_profile(doc);
        }
    }

    void MainWindow::draw_status_bar(Document& doc)
    {
        float const gap = ui::scaled(16.0f);
        // Plain text lines, centred in the frame-high bar, keep dots and pills aligned.
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);
        if (not doc.file->path.empty())
        {
            ui::muted(doc.file->path.c_str());
        }
        else
        {
            ui::muted("(unsaved)");
        }

        if (doc.engine_running)
        {
            double const tick_s = std::chrono::duration<double>(doc.live_timeline.tick_period()).count();
            result<double> const measured = doc.live_timeline.lagging_hz();
            char running[128];
            std::snprintf(running, sizeof(running), "running - %.4g Hz base tick - %llu ticks",
                          1.0 / tick_s, static_cast<unsigned long long>(doc.live_timeline.ticks()));
            ui::Tone tone = ui::Tone::ok;
            if (measured)
            {
                std::snprintf(running, sizeof(running), "behind real time - %.4g of %.4g Hz base tick - %llu ticks",
                              *measured, 1.0 / tick_s,
                              static_cast<unsigned long long>(doc.live_timeline.ticks()));
                tone = ui::Tone::warn;
            }
            if (doc.live_timeline.paused())
            {
                std::snprintf(running, sizeof(running), "paused - t = %.4f s - %llu ticks",
                              std::chrono::duration<double>(doc.live_timeline.time()).count(),
                              static_cast<unsigned long long>(doc.live_timeline.ticks()));
                tone = ui::Tone::info;
            }
            ImGui::SameLine(0.0f, gap);
            ui::dot(tone);
            ImGui::SameLine();
            ui::muted(running);
        }

        if (workspace_ != Workspace::Check)
        {
            std::span<Diagnostic const> const problems = doc.problems.all();
            ui::Tone tone = ui::Tone::ok;
            if (not problems.empty())
            {
                tone = ui::severity_tone(problems.front().severity());
            }
            std::string label = std::to_string(problems.size()) + " problems##status_problems";
            if (problems.size() == 1)
            {
                label = "1 problem##status_problems";
            }
            ImGui::SameLine(0.0f, gap);
            if (ui::pill(label.c_str(), tone, true))
            {
                set_workspace(Workspace::Check);
                check_tab_ = CheckTab::Problems;
            }
            std::string tip;
            for (Diagnostic::Severity severity : all_severities)
            {
                tip += severity_count(severity, doc.problems.of(severity).size()) + " - ";
            }
            ImGui::SetItemTooltip("%sopen Check (F3)", tip.c_str());
        }

        ImGui::SameLine(0.0f, gap);
        ImVec2 const mouse     = ImGui::GetMousePos();
        auto   const editor_vp = doc.editor.viewport();
        bool const inside =
            editor_vp.size_screen.x > 0.0f and editor_vp.size_screen.y > 0.0f
            and mouse.x >= editor_vp.origin_screen.x
            and mouse.x < editor_vp.origin_screen.x + editor_vp.size_screen.x
            and mouse.y >= editor_vp.origin_screen.y
            and mouse.y < editor_vp.origin_screen.y + editor_vp.size_screen.y;
        if (inside)
        {
            ImVec2 const c = doc.editor.screen_to_canvas(mouse);
            ImGui::TextDisabled("x: %.1f  y: %.1f", c.x, c.y);
        }
        else
        {
            ImGui::TextDisabled("x: --   y: --");
        }
        ImGui::SameLine(0.0f, gap);
        ImGui::TextDisabled("zoom: %.0f%%", doc.editor.zoom() * 100.0f);

        SessionLog::Entry const* latest = log_.latest_problem();
        if (latest == nullptr)
        {
            return;
        }
        ImGui::SameLine(0.0f, gap);
        ui::dot(ui::severity_tone(latest->severity));
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, ui::palette().muted);
        std::string const message = log_line(*latest) + "##status_log";
        if (ImGui::Selectable(message.c_str(), false, ImGuiSelectableFlags_None,
                              ImVec2{ ImGui::GetContentRegionAvail().x, 0.0f }))
        {
            set_workspace(Workspace::Check);
            check_tab_ = CheckTab::Log;
        }
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("Open the log (Check, F3)");
    }
}
