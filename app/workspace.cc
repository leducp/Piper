#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "piper/app/canvas_overlay.h"
#include "piper/app/main_window.h"
#include "piper/app/minimap.h"
#include "piper/app/probe_overlay.h"
#include "piper/app/rate_overlay.h"
#include "piper/app/ui.h"

namespace piper::studio
{
    std::size_t severity_index(Diagnostic::Severity severity)
    {
        return static_cast<std::size_t>(severity);
    }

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

    // "1 error", "3 warnings", "2 info".
    std::string severity_count(Diagnostic::Severity severity, std::size_t count)
    {
        std::string word = severity_name(severity);
        if (count != 1 and severity != Diagnostic::Severity::Info)
        {
            word += "s";
        }
        return std::to_string(count) + " " + word;
    }

    constexpr std::array<Diagnostic::Severity, 3> all_severities{
        Diagnostic::Severity::Error,
        Diagnostic::Severity::Warning,
        Diagnostic::Severity::Info,
    };

    // One segment of a toggle group: optional coloured dot, label, then a
    // muted hint (e.g. the shortcut or a count).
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

    // Drag handle between two panels; `direction` is +1 when dragging
    // right / down grows `value`, -1 when it shrinks it.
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

    void MainWindow::select_and_centre(Document& doc, NodeId id)
    {
        doc.selection.clear();
        doc.selection.push_back(id);
        canvas::NodeId const cn{ id };
        std::array<canvas::NodeId, 1> ids{ cn };
        doc.editor.set_selection(ids);
        doc.editor.center_on(cn);
    }

    void MainWindow::select_and_centre(Document& doc, Link const& link)
    {
        doc.selection.clear();
        doc.editor.select_link(canvas::LinkId{ link.id });
        std::optional<ImVec2> const from = doc.editor.pin_screen_pos(doc.adapter.ref_to_pin_id(link.from));
        std::optional<ImVec2> const to   = doc.editor.pin_screen_pos(doc.adapter.ref_to_pin_id(link.to));
        if (from.has_value() and to.has_value())
        {
            doc.editor.center_on(doc.editor.screen_to_canvas(ImVec2{ 0.5f * (from->x + to->x), 0.5f * (from->y + to->y) }));
        }
    }

    std::string MainWindow::run_blocker(Document const& doc) const
    {
        // The errors of the last build may be gone when it is tried again.
        auto const errors = std::ranges::count_if(doc.problems.of(Diagnostic::Severity::Error), [](Diagnostic const& d)
        {
            return d.kind != Diagnostic::Kind::BuildFailed;
        });
        if (errors > 0)
        {
            return "Fix " + severity_count(Diagnostic::Severity::Error, std::size_t(errors)) + " first (Check, F3)";
        }
        for (Node const& node : doc.graph.nodes())
        {
            if (step_registry_.find(node.type) == nullptr)
            {
                return "The studio cannot run '" + node.name + "': no step is built in for type '" + node.type + "'";
            }
        }
        return {};
    }

    void MainWindow::draw_stage_menu(Document& doc)
    {
        std::string const stage_reason = stages_blocker(doc);
        if (ImGui::MenuItem("(all)", nullptr, doc.current_stage.empty(), stage_reason.empty()))
        {
            select_stage(doc, {});
        }
        ui::reason_tooltip(stage_reason);
        for (auto const& s : doc.graph.stages())
        {
            if (ImGui::MenuItem(s.name.c_str(), nullptr, s.name == doc.current_stage))
            {
                select_stage(doc, s.name);
            }
        }
        ImGui::Separator();
        for (char const* id : { "stage.prev", "stage.next", "stage.cycle" })
        {
            action_menu_item(actions_, id);
        }
    }

    void MainWindow::select_profile(Document& doc, std::string const& name)
    {
        if (name == doc.active_profile)
        {
            return;
        }
        doc.active_profile = name;
        doc.adapter.set_active_profile(doc.active_profile);
        doc.adapter.rebuild();
        doc.lint_dirty = true;
        apply_live_profile(doc);
    }

    void MainWindow::draw_profile_combo(Document& doc, float width)
    {
        ImGui::SetNextItemWidth(width);
        ensure_active_profile(doc);
        std::string profile_reason;
        if (doc.graph.profiles().empty())
        {
            profile_reason = "This pipeline has no profiles";
        }
        ui::begin_greyed(profile_reason);
        if (ImGui::BeginCombo("##tb_profile", doc.active_profile.c_str()))
        {
            for (auto const& mp : doc.graph.profiles())
            {
                if (ImGui::Selectable(mp.name.c_str(), mp.name == doc.active_profile))
                {
                    select_profile(doc, mp.name);
                }
            }
            ImGui::EndCombo();
        }
        ui::end_greyed(profile_reason);
        if (profile_reason.empty())
        {
            ImGui::SetItemTooltip("Profile: the mode of every node");
        }
    }

    void MainWindow::draw_toolbar(Document& doc)
    {
        struct Tab
        {
            Workspace   workspace;
            char const* id;
            char const* label;
            std::string key;
            char const* tip;
        };
        auto const key_of = [&](char const* action) { return chord_text(find_action(actions_, action)->chords[0]); };
        Tab const tabs[] = {
            { Workspace::Edit,  "##ws_edit",  "Edit",  key_of("workspace.edit"),
              "Edit: canvas, inspector, profiles" },
            { Workspace::Run,   "##ws_run",   "Run",   key_of("workspace.run"),
              "Run: canvas, stage timing, live inputs and plots" },
            { Workspace::Check, "##ws_check", "Check", key_of("workspace.check"),
              "Check: problems by severity and the session log" },
        };
        ImGuiStyle const& style = ImGui::GetStyle();
        float const gap      = ui::scaled(16.0f);
        float const tight    = ui::scaled(2.0f);
        float const frame    = ImGui::GetFrameHeight();
        float const pad      = style.FramePadding.x * 2.0f;
        auto const  text_w   = [](char const* text) { return ImGui::CalcTextSize(text).x; };

        // Widest first; the first layout that fits is drawn, the overflow menu always does.
        float tabs_full    = 0.0f;
        float tabs_compact = 0.0f;
        for (auto const& tab : tabs)
        {
            tabs_full    += pad + text_w(tab.label) + style.ItemInnerSpacing.x * 2.0f + text_w(tab.key.c_str()) + tight;
            tabs_compact += pad + text_w(tab.label) + tight;
        }
        float const run_w     = 72.0f * dpi_scale_;
        float const pace_w    = style.ItemSpacing.x + run_w;
        float const time_w    = style.ItemSpacing.x + text_w("t = 0000.000 s");
        float const profile_full    = gap + text_w("profile") + style.ItemSpacing.x + 140.0f * dpi_scale_;
        float const profile_compact = gap + 120.0f * dpi_scale_;
        std::string stage_label = "stage: all";
        if (not doc.current_stage.empty())
        {
            stage_label = "stage: " + doc.current_stage;
        }
        if (stage_cycle_active_)
        {
            stage_label += " (cycle)";
        }
        float const stage_w         = gap + pad + text_w(stage_label.c_str()) + style.ItemInnerSpacing.x + frame;
        float const avail           = ImGui::GetContentRegionAvail().x;

        enum class Fit { full, compact, overflow };
        Fit fit = Fit::overflow;
        if (tabs_full + gap + run_w + 2.0f * pace_w + time_w + profile_full + stage_w <= avail)
        {
            fit = Fit::full;
        }
        else if (tabs_compact + gap + run_w + 2.0f * pace_w + profile_compact + stage_w <= avail)
        {
            fit = Fit::compact;
        }
        bool const tab_hints = fit == Fit::full;

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ tight, style.ItemSpacing.y });
        for (auto const& tab : tabs)
        {
            char const* hint = nullptr;
            if (tab_hints)
            {
                hint = tab.key.c_str();
            }
            if (segment_button(tab.id, tab.label, hint, workspace_ == tab.workspace, 0, {}))
            {
                set_workspace(tab.workspace);
            }
            ImGui::SetItemTooltip("%s (%s)", tab.tip, tab.key.c_str());
            ImGui::SameLine();
        }
        ImGui::PopStyleVar();

        // Engine Run: the only control that starts the pipeline.
        ImGui::SameLine(0.0f, gap);
        ui::Look    run_look  = ui::Look::go;
        char const* run_label = "Run##tb_engine_run";
        std::string run_tip   = "Start the live engine on the base tick";
        std::string run_reason;
        if (doc.engine_running)
        {
            char time[64];
            std::snprintf(time, sizeof(time), " (t = %.3f s)",
                          std::chrono::duration<double>(doc.live_timeline.time()).count());
            run_look  = ui::Look::stop;
            run_label = "Stop##tb_engine_run";
            run_tip   = std::string{ "Stop the live engine" } + time;
        }
        else
        {
            run_reason = run_blocker(doc);
        }
        if (ui::button(run_label, run_look, run_reason, run_tip, ImVec2{ run_w, 0.0f }))
        {
            toggle_engine_run(doc);
        }
        std::string pause_label = "Pause##tb_engine_pause";
        if (doc.live_timeline.paused())
        {
            pause_label = "Resume##tb_engine_pause";
        }
        for (auto const& [id, label] : { std::pair{ "engine.pause", pause_label.c_str() },
                                         std::pair{ "engine.step", "Step##tb_engine_step" } })
        {
            Action const& action = *find_action(actions_, id);
            ImGui::SameLine();
            if (ui::button(label, ui::Look::plain, action.reason, action.label + " (" + chord_text(action.chords[0]) + ")",
                           ImVec2{ run_w, 0.0f }))
            {
                action.run();
            }
        }
        if (doc.engine_running and tab_hints)
        {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::Text("t = %.3f s", std::chrono::duration<double>(doc.live_timeline.time()).count());
        }

        if (fit == Fit::overflow)
        {
            ImGui::SameLine(0.0f, gap);
            if (ui::button("...##tb_more", ui::Look::plain, {}, "Profile and stage: no room on the toolbar"))
            {
                ImGui::OpenPopup("##tb_more_popup");
            }
            if (ImGui::BeginPopup("##tb_more_popup"))
            {
                ImGui::AlignTextToFramePadding();
                ui::muted("profile");
                ImGui::SameLine();
                draw_profile_combo(doc, 140.0f * dpi_scale_);
                ImGui::SeparatorText("show stage");
                draw_stage_menu(doc);
                ImGui::EndPopup();
            }
            return;
        }

        ImGui::SameLine(0.0f, gap);
        float profile_w = 120.0f * dpi_scale_;
        if (fit != Fit::compact)
        {
            ImGui::AlignTextToFramePadding();
            ui::muted("profile");
            ImGui::SameLine();
            profile_w = 140.0f * dpi_scale_;
        }
        draw_profile_combo(doc, profile_w);

        // Display stage: only dims the canvas, never runs anything.
        std::string stage_reason = stages_blocker(doc);
        if (stage_cycle_active_)
        {
            stage_reason.clear();
        }
        ImGui::SameLine(0.0f, gap);
        ui::begin_greyed(stage_reason);
        bool const open = ImGui::BeginCombo("##tb_stage_menu", stage_label.c_str(),
                                            ImGuiComboFlags_WidthFitPreview | ImGuiComboFlags_HeightLargest);
        if (open)
        {
            draw_stage_menu(doc);
            ImGui::EndCombo();
        }
        ui::end_greyed(stage_reason);
        if (stage_reason.empty() and not open)
        {
            ImGui::SetItemTooltip("Highlight one stage on the canvas, step or cycle through them (display only)");
        }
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

    void MainWindow::draw_live_dock(Document& doc, ImVec2 size)
    {
        WorkspaceLayout& layout = layouts_[std::size_t(workspace_)];
        float const split   = 6.0f * dpi_scale_;
        // Stacked when the scope would get less than its useful width beside the inputs.
        bool  const stacked = size.x - layout.inputs_width < 620.0f * dpi_scale_;
        ImVec2 const origin = ImGui::GetCursorScreenPos();

        // Header row: collapse arrow and title, shared by both layouts.
        auto const header = [&](ImGuiDir open_dir, ImGuiDir closed_dir)
        {
            ImGuiDir dir = closed_dir;
            char const* tip = "Show the live inputs";
            if (layout.inputs_open)
            {
                dir = open_dir;
                tip = "Hide the live inputs: more room for the scope";
            }
            if (ImGui::ArrowButton("##inputs_toggle", dir))
            {
                layout.inputs_open = not layout.inputs_open;
            }
            ImGui::SetItemTooltip("%s", tip);
        };

        float scope_x = origin.x;
        float scope_y = origin.y;
        if (stacked)
        {
            float const header_h = ImGui::GetFrameHeightWithSpacing();
            float inputs_h = header_h;
            if (layout.inputs_open)
            {
                float const max_h = std::max(header_h * 2.0f, size.y * 0.45f);
                layout.inputs_height = std::clamp(layout.inputs_height, header_h * 2.0f, max_h);
                inputs_h = layout.inputs_height;
            }
            ImGui::BeginChild("##live_inputs", ImVec2{ size.x, inputs_h }, ImGuiChildFlags_None);
            header(ImGuiDir_Up, ImGuiDir_Down);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Inputs");
            if (layout.inputs_open)
            {
                draw_live_inputs(doc);
            }
            ImGui::EndChild();
            scope_y = origin.y + inputs_h;
            if (layout.inputs_open)
            {
                draw_splitter("##inputs_split", ImVec2{ origin.x, scope_y }, ImVec2{ size.x, split },
                              layout.inputs_height, 1.0f, true);
                scope_y += split;
            }
        }
        else
        {
            float inputs_w = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
            if (layout.inputs_open)
            {
                float const min_w = 160.0f * dpi_scale_;
                layout.inputs_width = std::clamp(layout.inputs_width, min_w, std::max(min_w, size.x * 0.5f));
                inputs_w = layout.inputs_width;
            }
            ImGui::BeginChild("##live_inputs", ImVec2{ inputs_w, size.y }, ImGuiChildFlags_None);
            header(ImGuiDir_Left, ImGuiDir_Right);
            if (layout.inputs_open)
            {
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Inputs");
                draw_live_inputs(doc);
            }
            ImGui::EndChild();
            scope_x = origin.x + inputs_w;
            if (layout.inputs_open)
            {
                draw_splitter("##inputs_split", ImVec2{ scope_x, origin.y }, ImVec2{ split, size.y },
                              layout.inputs_width, 1.0f, false);
                scope_x += split;
            }
            else
            {
                scope_x += ImGui::GetStyle().ItemSpacing.x;
            }
        }
        ImGui::SetCursorScreenPos(ImVec2{ scope_x, scope_y });
        ImVec2 const scope_size{ origin.x + size.x - scope_x, origin.y + size.y - scope_y };
        ImGui::BeginChild("##live_scope", scope_size, ImGuiChildFlags_None);
        draw_scope(doc);
        ImGui::EndChild();
    }

    void MainWindow::draw_canvas(Document& doc)
    {
        // Output value rows follow the current font, which changes with
        // the font settings and DPI. Rebuild only when the height moves.
        float const probe_row_h = ImGui::GetFontSize() * 1.25f;
        if (doc.adapter.probe_row_height() != probe_row_h)
        {
            doc.adapter.set_probe_row_height(probe_row_h);
            doc.adapter.rebuild();
        }
        // The canvas ends the drag on release, so read the dragged pin before it draws.
        canvas::PinId const dragged = doc.editor.dragged_output();
        if (dragged != canvas::invalid_pin_id and ImGui::IsMouseReleased(ImGuiMouseButton_Left)
            and ImGui::IsMouseHoveringRect(scope_drop_min_, scope_drop_max_, false))
        {
            ProbeTarget const target = probe_at(doc.graph, doc.adapter.pin_id_to_ref(dragged));
            if (target.blocker.empty())
            {
                add_probe(doc, *target.probe);
            }
            else
            {
                log(Diagnostic::Severity::Warning, "Not probed: " + target.blocker);
            }
        }
        // In Run a click on a wire probes it.
        doc.editor.set_links_selectable(workspace_ != Workspace::Run);
        doc.editor.draw(ImGui::GetContentRegionAvail());
        process_editor_events(doc);
        refresh_problems(doc);

        auto const vp = doc.editor.viewport();
        float legend_right = vp.origin_screen.x + vp.size_screen.x;
        bool  map_hovered  = false;
        OverlayOptions overlay;
        if (std::optional<canvas::Aabb> const map = minimap_rect(doc); minimap_visible_ and map.has_value())
        {
            map_hovered  = draw_minimap(doc, canvas_layout_);
            legend_right = map->min.x;
            overlay.reserved.push_back(*map);
        }
        RateOverlayResult const rates = draw_rate_overlay(doc, theme_, colour_by_, legend_right);
        if (rates.colour_by.has_value())
        {
            set_colour_by(*rates.colour_by);
        }
        overlay.reserved.push_back(rates.legend);

        overlay.problems = workspace_ != Workspace::Check;
        overlay.callouts = workspace_ == Workspace::Edit;
        if (workspace_ == Workspace::Edit)
        {
            overlay.highlight_profile = profiles_panel_.hovered_profile();
        }
        OverlayResult shown = draw_canvas_overlay(doc, registry_, overlay);
        if (not shown.fixed.empty())
        {
            log(Diagnostic::Severity::Info, "Fixed: " + shown.fixed);
        }
        ProbeOverlayResult const probed = draw_probe_overlay(doc, workspace_ == Workspace::Run);
        shown.hovered = shown.hovered or probed.hovered;
        if (probed.add.has_value())
        {
            add_probe(doc, *probed.add);
        }
        if (probed.remove.has_value())
        {
            remove_probe(doc, *probed.remove);
        }
        canvas_hovered_ = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) and not ImGui::GetIO().WantTextInput;

        canvas::NodeId const hovered = doc.editor.hovered_node();
        Node const*     hn  = nullptr;
        NodeType const* hnt = nullptr;
        if (hovered.v != 0)
        {
            hn = doc.graph.find_node(NodeId(hovered.v));
            if (hn != nullptr)
            {
                hnt = registry_.find(hn->type);
            }
        }

        // Label cluster hover-highlight: when the cursor is over a
        // Label, outline every other Label that shares its `name`.
        if (hovered.v != 0)
        {
            Label const* hovered_label = doc.graph.find_label(hovered.v);
            if (hovered_label != nullptr and not hovered_label->name.empty())
            {
                std::string const target_name = hovered_label->name;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                for (auto const& cn : doc.adapter.nodes())
                {
                    Label const* sibling = doc.graph.find_label(cn.id.v);
                    if (sibling == nullptr or sibling->name != target_name)
                    {
                        continue;
                    }
                    canvas::Aabb const a = canvas::node_aabb(cn, canvas_layout_);
                    ImVec2 const tl = doc.editor.canvas_to_screen(a.min);
                    ImVec2 const br = doc.editor.canvas_to_screen(a.max);
                    ImU32 const col = IM_COL32(0xFF, 0xC0, 0x40, 0xFF);
                    dl->AddRect(tl, br, col, 6.0f, 0, 2.5f);
                }
            }
        }

        bool const has_help = hnt != nullptr and not hnt->help.empty();
        bool const has_note = hn != nullptr and not hn->note.empty();
        if ((has_help or has_note) and not shown.hovered and not rates.hovered and not map_hovered)
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(360.0f);
            if (hn != nullptr)
            {
                ImGui::TextUnformatted(hn->name.c_str());
            }
            if (has_help)
            {
                ImGui::TextDisabled("%s", hnt->help.c_str());
            }
            if (has_note)
            {
                if (has_help)
                {
                    ImGui::Separator();
                }
                ImGui::TextUnformatted(hn->note.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    void MainWindow::set_colour_by(ColourBy colour_by)
    {
        colour_by_ = colour_by;
        for (auto& d : documents_)
        {
            d->adapter.set_colour_by(colour_by_);
            d->adapter.rebuild();
        }
    }

    void MainWindow::draw_inspector(Document& doc)
    {
        NodeId selected = invalid_node_id;
        if (not doc.selection.empty())
        {
            selected = doc.selection.front();
        }
        if (inspector_.draw(doc.graph, registry_, doc.command_stack, selected, doc.active_profile))
        {
            doc.edited();
        }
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

    void MainWindow::draw_run_side(Document& doc)
    {
        ImGui::TextUnformatted("Stages");
        ImGui::SameLine();
        ui::muted("run order");
        ImGui::Separator();
        draw_stage_timing(doc);
        ImGui::Spacing();
        ui::note("Timing is a studio setting: remembered for this file, not saved in it.");
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Edit stages"))
        {
            if (stages_panel_.draw(doc.graph, doc.command_stack, doc.current_stage))
            {
                doc.adapter.set_current_stage(doc.current_stage);
                doc.edited();
            }
        }
    }

    void MainWindow::draw_check_side(Document& doc)
    {
        std::string const problem_count = std::to_string(doc.problems.all().size());
        std::string const log_count     = std::to_string(log_.entries().size());
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2{ ui::scaled(2.0f), ImGui::GetStyle().ItemSpacing.y });
        if (segment_button("##check_problems", "Problems", problem_count.c_str(),
                           check_tab_ == CheckTab::Problems, 0, {}))
        {
            check_tab_ = CheckTab::Problems;
        }
        ImGui::SetItemTooltip("What the lints, the load and the last engine build found in this pipeline");
        ImGui::SameLine();
        if (segment_button("##check_log", "Log", log_count.c_str(), check_tab_ == CheckTab::Log, 0, {}))
        {
            check_tab_ = CheckTab::Log;
        }
        ImGui::SetItemTooltip("Messages of this session: saves, loads, engine builds");
        ImGui::PopStyleVar();
        ImGui::Separator();
        switch (check_tab_)
        {
            case CheckTab::Problems:
            {
                draw_problems(doc);
                break;
            }
            case CheckTab::Log:
            {
                draw_log();
                break;
            }
        }
    }

    void MainWindow::draw_problems(Document& doc)
    {
        ImGui::AlignTextToFramePadding();
        ui::muted("Show");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2{ ui::scaled(2.0f), ImGui::GetStyle().ItemSpacing.y });
        for (Diagnostic::Severity severity : all_severities)
        {
            std::size_t const i = severity_index(severity);
            std::size_t const count = doc.problems.of(severity).size();
            ImGui::SameLine();
            std::string const label = severity_count(severity, count);
            std::string reason;
            if (count == 0)
            {
                reason = "Nothing to show or hide: " + label;
            }
            ImGui::PushID(int(i));
            if (segment_button("##show", label.c_str(), nullptr, problems_shown_[i],
                               ui::tone_colour(ui::severity_tone(severity)), reason))
            {
                problems_shown_[i] = not problems_shown_[i];
            }
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::Spacing();

        ImGuiStyle const& style = ImGui::GetStyle();
        float const line = ImGui::GetTextLineHeight();
        bool any_shown = false;
        int row = 0;
        for (Diagnostic::Severity severity : all_severities)
        {
            std::span<Diagnostic const> const problems = doc.problems.of(severity);
            if (not problems_shown_[severity_index(severity)] or problems.empty())
            {
                continue;
            }
            any_shown = true;
            ImGui::Spacing();
            ui::pill(severity_count(severity, problems.size()).c_str(), ui::severity_tone(severity));

            for (Diagnostic const& d : problems)
            {
                Link const* link = doc.graph.find_link(d.link_id);
                std::string target;
                std::string where;
                if (Node const* node = doc.graph.find_node(d.node_id))
                {
                    target = node->name;
                    where  = node->name;
                    if (not d.attr_name.empty())
                    {
                        where += "." + d.attr_name;
                    }
                }
                else if (Label const* label = doc.graph.find_label(d.node_id))
                {
                    target = "label " + label->name;
                    where  = target;
                }
                if (link != nullptr)
                {
                    target = "its wire";
                }
                std::string const key = d.message + '\n' + std::to_string(d.node_id);
                bool const selected = problem_selected_ == key;

                float fix_w = 0.0f;
                if (severity != Diagnostic::Severity::Info)
                {
                    fix_w = problem_fix_width() + style.ItemSpacing.x;
                }
                float const indent = line + style.ItemSpacing.x;
                float const wrap_w = std::max(ImGui::GetContentRegionAvail().x - indent - fix_w, 40.0f);
                float height = ImGui::CalcTextSize(d.message.c_str(), nullptr, false, wrap_w).y;
                if (not where.empty())
                {
                    height += style.ItemSpacing.y + line;
                }

                ImGui::PushID(row++);
                ImVec2 const p = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##problem", selected, ImGuiSelectableFlags_AllowOverlap,
                                      ImVec2{ 0.0f, height }))
                {
                    problem_selected_ = key;
                    if (link != nullptr)
                    {
                        select_and_centre(doc, *link);
                    }
                    else if (not target.empty())
                    {
                        select_and_centre(doc, d.node_id);
                    }
                }
                if (not target.empty())
                {
                    ImGui::SetItemTooltip("Select and centre %s", target.c_str());
                }

                if (severity != Diagnostic::Severity::Info)
                {
                    ImGui::SetCursorScreenPos(ImVec2{ p.x + indent + wrap_w + style.ItemSpacing.x, p.y });
                    std::string const fixed = problem_fix_button(doc, d, registry_);
                    if (not fixed.empty())
                    {
                        log(Diagnostic::Severity::Info, "Fixed: " + fixed);
                    }
                }

                float const glyph = line * 0.9f;
                ui::severity_glyph(ImGui::GetWindowDrawList(), ImVec2{ p.x + glyph * 0.5f, p.y + line * 0.5f }, glyph,
                                   severity);

                ImGui::SetCursorScreenPos(ImVec2{ p.x + indent, p.y });
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
                ImGui::TextUnformatted(d.message.c_str());
                ImGui::PopTextWrapPos();
                if (not where.empty())
                {
                    ImGui::SetCursorScreenPos(ImVec2{ p.x + indent, ImGui::GetCursorScreenPos().y });
                    ui::muted(where.c_str());
                }
                ImGui::PopID();
            }
        }

        ImGui::Spacing();
        if (doc.problems.all().empty())
        {
            ui::muted("No problems.");
        }
        else if (not any_shown)
        {
            ui::muted("All problems are hidden by the severity filter.");
        }
        ImGui::Spacing();
        ui::note("Click a problem to select and centre its node; Fix applies the one obvious fix.");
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

    void MainWindow::draw_log()
    {
        std::string empty_reason;
        if (log_.entries().empty())
        {
            empty_reason = "The log is empty";
        }
        if (ui::small_button("Copy", ui::Look::plain, empty_reason, "Copy the log to the clipboard"))
        {
            std::string all;
            for (SessionLog::Entry const& entry : log_.entries())
            {
                all += log_line(entry) + "  [" + severity_name(entry.severity) + "]\n";
            }
            ImGui::SetClipboardText(all.c_str());
        }
        ImGui::SameLine();
        if (ui::small_button("Clear", ui::Look::plain, empty_reason))
        {
            log_.clear();
        }
        ImGui::Spacing();

        if (ImGui::BeginChild("##log_lines", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Borders))
        {
            bool const follow = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
            if (log_.entries().empty())
            {
                ui::muted("No messages.");
            }
            ImGui::PushTextWrapPos(0.0f);
            for (SessionLog::Entry const& entry : log_.entries())
            {
                ui::Tone tone = ui::Tone::idle;
                ImU32 ink = ui::palette().ink;
                if (entry.severity != Diagnostic::Severity::Info)
                {
                    tone = ui::severity_tone(entry.severity);
                    ink  = ui::tone_colour(tone);
                }
                ui::dot(tone);
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, ink);
                ImGui::TextUnformatted(log_line(entry).c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PopTextWrapPos();
            if (follow)
            {
                ImGui::SetScrollHereY(1.0f);
            }
        }
        ImGui::EndChild();
    }

    void MainWindow::draw_status_bar(Document& doc)
    {
        float const gap = ui::scaled(16.0f);
        // Plain text lines, centred in the frame-high bar, keep dots and pills aligned.
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);
        if (not doc.loaded_path.empty())
        {
            ui::muted(doc.loaded_path.c_str());
        }
        else
        {
            ui::muted("(unsaved)");
        }

        if (doc.engine_running)
        {
            double const tick_s = std::chrono::duration<double>(doc.live_timeline.tick_period()).count();
            std::optional<double> const measured = doc.live_timeline.lagging_hz();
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
