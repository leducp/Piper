#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui.h>

#include "piper/app/main_window.h"
#include "piper/app/minimap.h"

namespace piper::studio
{
    std::size_t severity_index(Diagnostic::Severity severity)
    {
        return static_cast<std::size_t>(severity);
    }

    ImU32 severity_color(Diagnostic::Severity severity)
    {
        switch (severity)
        {
            case Diagnostic::Severity::Error:
            {
                return IM_COL32(0xF5, 0x7A, 0x7A, 0xFF);
            }
            case Diagnostic::Severity::Warning:
            {
                return IM_COL32(0xEA, 0x90, 0x12, 0xFF);
            }
            case Diagnostic::Severity::Info:
            {
                return IM_COL32(0x89, 0x8A, 0xC1, 0xFF);
            }
        }
        return IM_COL32(0xF5, 0x7A, 0x7A, 0xFF);
    }

    // "1 error", "3 warnings", "2 info".
    std::string severity_count(Diagnostic::Severity severity, std::size_t count)
    {
        std::string word = "info";
        if (severity == Diagnostic::Severity::Error)
        {
            word = "error";
        }
        else if (severity == Diagnostic::Severity::Warning)
        {
            word = "warning";
        }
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

    // Lints first, then load diagnostics.
    std::vector<Diagnostic const*> document_problems(Document const& doc)
    {
        std::vector<Diagnostic const*> all;
        all.reserve(doc.lint_diagnostics.size() + doc.diagnostics.size());
        for (auto const& d : doc.lint_diagnostics)
        {
            all.push_back(&d);
        }
        for (auto const& d : doc.diagnostics)
        {
            all.push_back(&d);
        }
        return all;
    }

    std::array<std::size_t, 3> count_by_severity(std::vector<Diagnostic const*> const& problems)
    {
        std::array<std::size_t, 3> counts{};
        for (Diagnostic const* d : problems)
        {
            ++counts[severity_index(d->severity())];
        }
        return counts;
    }

    // One segment of a toggle group: optional coloured dot, label, then a
    // muted hint (e.g. the shortcut). Unselected, it takes ImGuiCol_Button.
    bool segment_button(char const* id, char const* label, char const* hint,
                        bool selected, ImU32 dot)
    {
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

        if (selected)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        bool const pressed = ImGui::Button(id, size);
        if (selected)
        {
            ImGui::PopStyleColor();
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 const min = ImGui::GetItemRectMin();
        float x = min.x + style.FramePadding.x;
        float const y = min.y + style.FramePadding.y;
        if (dot != 0)
        {
            float const r = line * 0.25f;
            dl->AddCircleFilled(ImVec2{ x + r, y + line * 0.5f }, r, dot);
            x += dot_w;
        }
        dl->AddText(ImVec2{ x, y }, ImGui::GetColorU32(ImGuiCol_Text), label);
        if (hint != nullptr)
        {
            x += label_size.x + gap * 2.0f;
            ImU32 hint_color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
            if (selected)
            {
                hint_color = ImGui::GetColorU32(ImGuiCol_Text, 0.7f);
            }
            dl->AddText(ImVec2{ x, y }, hint_color, hint);
        }
        return pressed;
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

    void MainWindow::toggle_inspector()
    {
        if (workspace_ == Workspace::Check)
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

    void MainWindow::draw_toolbar(Document& doc)
    {
        struct Tab
        {
            Workspace   workspace;
            char const* id;
            char const* label;
            char const* key;
            char const* tip;
        };
        Tab const tabs[] = {
            { Workspace::Edit,  "##ws_edit",  "Edit",  "F1", "Edit: canvas, inspector, profiles (F1)" },
            { Workspace::Run,   "##ws_run",   "Run",   "F2", "Run: canvas, stage timing, live inputs and plots (F2)" },
            { Workspace::Check, "##ws_check", "Check", "F3", "Check: problems by severity (F3)" },
        };
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2{ 1.0f, ImGui::GetStyle().ItemSpacing.y });
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        for (auto const& tab : tabs)
        {
            if (segment_button(tab.id, tab.label, tab.key, workspace_ == tab.workspace, 0))
            {
                set_workspace(tab.workspace);
            }
            ImGui::SetItemTooltip("%s", tab.tip);
            ImGui::SameLine();
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        // Engine Run: the only control that starts the pipeline.
        ImGui::Dummy(ImVec2{ 16.0f * dpi_scale_, 0.0f });
        ImGui::SameLine();
        ImVec4 run_color{ 0.16f, 0.52f, 0.30f, 1.0f };
        char const* run_label = "Run##tb_engine_run";
        char const* run_tip   = "Start the live engine on the base tick";
        if (doc.engine_running)
        {
            run_color = ImVec4{ 0.68f, 0.24f, 0.24f, 1.0f };
            run_label = "Stop##tb_engine_run";
            run_tip   = "Stop the live engine";
        }
        ImGui::PushStyleColor(ImGuiCol_Button, run_color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImVec4{ run_color.x + 0.08f, run_color.y + 0.08f, run_color.z + 0.08f, 1.0f });
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, run_color);
        if (ImGui::Button(run_label, ImVec2{ 72.0f * dpi_scale_, 0.0f }))
        {
            toggle_engine_run(doc);
        }
        ImGui::PopStyleColor(3);
        ImGui::SetItemTooltip("%s", run_tip);
        if (doc.engine_running)
        {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::Text("t = %.3f s",
                        std::chrono::duration<double>(doc.live_timeline.time()).count());
        }

        ImGui::SameLine();
        ImGui::Dummy(ImVec2{ 16.0f * dpi_scale_, 0.0f });
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("profile");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140.0f * dpi_scale_);
        ensure_active_profile(doc);
        if (ImGui::BeginCombo("##tb_profile", doc.active_profile.c_str()))
        {
            for (auto const& mp : doc.graph.profiles())
            {
                bool const sel = (mp.name == doc.active_profile);
                if (ImGui::Selectable(mp.name.c_str(), sel) and not sel)
                {
                    doc.active_profile = mp.name;
                    doc.adapter.set_active_profile(doc.active_profile);
                    doc.adapter.rebuild();
                    doc.lint_dirty = true;
                    if (doc.engine != nullptr)
                    {
                        doc.engine->set_profile(doc.active_profile);
                    }
                }
            }
            ImGui::EndCombo();
        }

        // Display stage: only dims the canvas, never runs anything.
        ImGui::SameLine();
        ImGui::Dummy(ImVec2{ 16.0f * dpi_scale_, 0.0f });
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("show stage");
        ImGui::SetItemTooltip("Highlight one stage on the canvas (Alt+Left / Alt+Right)");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(140.0f * dpi_scale_);
        char const* stage_preview = "(all)";
        if (not doc.current_stage.empty())
        {
            stage_preview = doc.current_stage.c_str();
        }
        if (ImGui::BeginCombo("##tb_stage", stage_preview))
        {
            if (ImGui::Selectable("(all)", doc.current_stage.empty()))
            {
                doc.current_stage.clear();
                doc.adapter.set_current_stage(doc.current_stage);
                doc.adapter.rebuild();
            }
            for (auto const& s : doc.graph.stages())
            {
                bool const sel = (s.name == doc.current_stage);
                if (ImGui::Selectable(s.name.c_str(), sel) and not sel)
                {
                    doc.current_stage = s.name;
                    doc.adapter.set_current_stage(doc.current_stage);
                    doc.adapter.rebuild();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("##tb_stage_prev", ImGuiDir_Left))
        {
            goto_prev_stage(doc);
        }
        ImGui::SetItemTooltip("Previous stage (Alt+Left)");
        ImGui::SameLine();
        if (ImGui::ArrowButton("##tb_stage_next", ImGuiDir_Right))
        {
            goto_next_stage(doc);
        }
        ImGui::SetItemTooltip("Next stage (Alt+Right)");
        ImGui::SameLine();
        bool cycle = stage_cycle_active_;
        if (ImGui::Checkbox("cycle##tb_stage_cycle", &cycle))
        {
            toggle_stage_cycle();
        }
        ImGui::SetItemTooltip("Show the next stage every 2 s (display only)");
    }

    void MainWindow::draw_workspace(Document& doc, ImVec2 origin, ImVec2 size)
    {
        WorkspaceLayout& layout = layouts_[std::size_t(workspace_)];
        float const split       = 6.0f * dpi_scale_;
        float const min_panel   = 180.0f * dpi_scale_;
        float const max_panel   = std::max(min_panel, size.x * 0.45f);
        bool  const run         = workspace_ == Workspace::Run;
        bool  const has_inspector = workspace_ != Workspace::Check;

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
                draw_problems(doc);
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
            float const inputs_w = std::min(300.0f * dpi_scale_, canvas_w * 0.4f);
            ImGui::BeginChild("##live_inputs", ImVec2{ inputs_w, 0.0f }, ImGuiChildFlags_None);
            ImGui::TextUnformatted("Live");
            draw_live_inputs(doc);
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##live_probes", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_None);
            draw_live_probes(doc);
            ImGui::EndChild();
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
        doc.editor.draw(ImGui::GetContentRegionAvail());
        process_editor_events(doc);
        if (minimap_visible_)
        {
            draw_minimap(doc, canvas_layout_, dpi_scale_);
        }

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
        if (has_help or has_note)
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

    void MainWindow::draw_inspector(Document& doc)
    {
        NodeId selected = invalid_node_id;
        if (not doc.selection.empty())
        {
            selected = doc.selection.front();
        }
        if (inspector_.draw(doc.graph, registry_, doc.command_stack, selected, doc.active_profile))
        {
            doc.dirty = true;
            doc.lint_dirty = true;
            doc.adapter.rebuild();
        }
    }

    void MainWindow::draw_profiles(Document& doc)
    {
        std::string const previous_profile = doc.active_profile;
        if (profiles_panel_.draw(doc.graph, registry_, doc.command_stack, doc.active_profile))
        {
            doc.dirty = true;
            doc.lint_dirty = true;
            doc.adapter.set_active_profile(doc.active_profile);
            doc.adapter.rebuild();
        }
        if (doc.active_profile != previous_profile and doc.engine != nullptr)
        {
            doc.engine->set_profile(doc.active_profile);
        }
    }

    void MainWindow::draw_run_side(Document& doc)
    {
        ImGui::TextUnformatted("Stages - run order");
        ImGui::Separator();
        draw_stage_timing(doc);
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Timing is a studio setting, not saved in the file.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Edit stages"))
        {
            if (stages_panel_.draw(doc.graph, doc.command_stack, doc.current_stage))
            {
                doc.dirty = true;
                doc.lint_dirty = true;
                doc.adapter.set_current_stage(doc.current_stage);
                doc.adapter.rebuild();
            }
        }
    }

    void MainWindow::draw_problems(Document& doc)
    {
        std::vector<Diagnostic const*> const problems = document_problems(doc);
        std::array<std::size_t, 3> const counts = count_by_severity(problems);

        ImGui::TextUnformatted("Problems");
        ImGui::SameLine();
        ImGui::TextDisabled("%zu", problems.size());
        ImGui::Separator();

        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Show");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2{ 1.0f, ImGui::GetStyle().ItemSpacing.y });
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        for (Diagnostic::Severity severity : all_severities)
        {
            std::size_t const i = severity_index(severity);
            ImGui::SameLine();
            std::string const label = severity_count(severity, counts[i]);
            ImGui::PushID(int(i));
            if (segment_button("##show", label.c_str(), nullptr, problems_shown_[i],
                               severity_color(severity)))
            {
                problems_shown_[i] = not problems_shown_[i];
            }
            ImGui::PopID();
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::Spacing();

        ImGuiStyle const& style = ImGui::GetStyle();
        float const line = ImGui::GetTextLineHeight();
        bool any_shown = false;
        int row = 0;
        for (Diagnostic::Severity severity : all_severities)
        {
            std::size_t const i = severity_index(severity);
            if (not problems_shown_[i] or counts[i] == 0)
            {
                continue;
            }
            any_shown = true;
            char const* title = "ERRORS";
            if (severity == Diagnostic::Severity::Warning)
            {
                title = "WARNINGS";
            }
            else if (severity == Diagnostic::Severity::Info)
            {
                title = "INFO";
            }
            ImU32 const color = severity_color(severity);
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::Text("%s - %zu", title, counts[i]);
            ImGui::PopStyleColor();

            for (Diagnostic const* d : problems)
            {
                if (d->severity() != severity)
                {
                    continue;
                }
                Node const* node = nullptr;
                if (d->node_id != invalid_node_id)
                {
                    node = doc.graph.find_node(d->node_id);
                }
                std::string where;
                if (node != nullptr)
                {
                    where = node->name;
                    if (not d->attr_name.empty())
                    {
                        where += "." + d->attr_name;
                    }
                }
                std::string const key = d->message + '\n' + std::to_string(d->node_id);
                bool const selected = problem_selected_ == key;

                float const indent = line + style.ItemSpacing.x;
                float const wrap_w = std::max(ImGui::GetContentRegionAvail().x - indent, 40.0f);
                float height = ImGui::CalcTextSize(d->message.c_str(), nullptr, false, wrap_w).y;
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
                    if (node != nullptr)
                    {
                        select_and_centre(doc, node->id);
                    }
                }
                if (node != nullptr)
                {
                    ImGui::SetItemTooltip("Select and centre %s", node->name.c_str());
                }

                ImDrawList* dl = ImGui::GetWindowDrawList();
                float const glyph = line * 0.9f;
                ImVec2 const c{ p.x + glyph * 0.5f, p.y + line * 0.5f };
                char const* mark = "!";
                if (severity == Diagnostic::Severity::Warning)
                {
                    dl->AddRectFilled(ImVec2{ c.x - glyph * 0.5f, c.y - glyph * 0.5f },
                                      ImVec2{ c.x + glyph * 0.5f, c.y + glyph * 0.5f }, color, 2.0f);
                }
                else
                {
                    dl->AddCircleFilled(c, glyph * 0.5f, color);
                }
                if (severity == Diagnostic::Severity::Info)
                {
                    mark = "i";
                }
                ImVec2 const mark_size = ImGui::CalcTextSize(mark);
                dl->AddText(ImVec2{ c.x - mark_size.x * 0.5f, c.y - mark_size.y * 0.5f },
                            IM_COL32(0x0B, 0x0B, 0x14, 0xFF), mark);

                ImGui::SetCursorScreenPos(ImVec2{ p.x + indent, p.y });
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
                ImGui::TextUnformatted(d->message.c_str());
                ImGui::PopTextWrapPos();
                if (not where.empty())
                {
                    ImGui::SetCursorScreenPos(ImVec2{ p.x + indent, ImGui::GetCursorScreenPos().y });
                    ImGui::TextDisabled("%s", where.c_str());
                }
                ImGui::PopID();
            }
        }

        ImGui::Spacing();
        if (problems.empty())
        {
            ImGui::TextDisabled("No problems.");
        }
        else if (not any_shown)
        {
            ImGui::TextDisabled("All problems are hidden by the severity filter.");
        }
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Click a problem to select and centre its node.");
        ImGui::PopTextWrapPos();
    }

    void MainWindow::draw_status_bar(Document& doc)
    {
        ImGui::AlignTextToFramePadding();
        if (not doc.loaded_path.empty())
        {
            ImGui::TextDisabled("%s", doc.loaded_path.c_str());
        }
        else
        {
            ImGui::TextDisabled("(unsaved)");
        }

        if (doc.engine_running)
        {
            double const tick_s = std::chrono::duration<double>(doc.live_timeline.tick_period()).count();
            ImGui::SameLine(0.0f, 16.0f * dpi_scale_);
            ImGui::TextColored(ImVec4{ 0.45f, 0.86f, 0.60f, 1.0f },
                               "running - %.4g Hz base tick - %llu ticks",
                               1.0 / tick_s,
                               static_cast<unsigned long long>(doc.live_timeline.ticks()));
        }

        if (workspace_ != Workspace::Check)
        {
            std::vector<Diagnostic const*> const problems = document_problems(doc);
            std::array<std::size_t, 3> const counts = count_by_severity(problems);
            ImU32 dot = IM_COL32(0x6F, 0xDC, 0x98, 0xFF);
            for (auto it = all_severities.rbegin(); it != all_severities.rend(); ++it)
            {
                if (counts[severity_index(*it)] > 0)
                {
                    dot = severity_color(*it);
                }
            }
            std::string label = std::to_string(problems.size()) + " problems";
            if (problems.size() == 1)
            {
                label = "1 problem";
            }
            ImGui::SameLine(0.0f, 16.0f * dpi_scale_);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.0f, 0.0f, 0.0f, 0.0f });
            if (segment_button("##status_problems", label.c_str(), nullptr, false, dot))
            {
                set_workspace(Workspace::Check);
            }
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s - %s - %s - open Check (F3)",
                                  severity_count(Diagnostic::Severity::Error,   counts[0]).c_str(),
                                  severity_count(Diagnostic::Severity::Warning, counts[1]).c_str(),
                                  severity_count(Diagnostic::Severity::Info,    counts[2]).c_str());
        }

        ImGui::SameLine(0.0f, 16.0f * dpi_scale_);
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
        ImGui::SameLine(0.0f, 16.0f * dpi_scale_);
        ImGui::TextDisabled("zoom: %.0f%%", doc.editor.zoom() * 100.0f);
    }
}
