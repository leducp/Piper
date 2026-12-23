#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>

#include <imgui.h>

#include "piper/app/actions.h"
#include "piper/app/main_window.h"
#include "piper/app/palette.h"
#include "piper/app/ui.h"
#include "piper/app/workspace.h"
#include "piper/observed.h"

namespace piper::studio
{
    std::string MainWindow::stages_blocker(Document const& doc) const
    {
        if (doc.graph.stages().empty())
        {
            return "This pipeline has no stages";
        }
        return {};
    }

    void MainWindow::select_stage(Document& doc, std::string const& name)
    {
        doc.current_stage = name;
        doc.adapter.set_current_stage(doc.current_stage);
        doc.adapter.rebuild();
    }

    void MainWindow::step_stage(Document& doc, int step)
    {
        if (not stages_blocker(doc).empty())
        {
            return;
        }
        auto const& stages = doc.graph.stages();
        int const count = int(stages.size());
        // From "(all)": the first stage going forward, the last going back.
        int next = std::min(step, 0);
        if (Stage const* shown = find_stage(doc.graph, doc.current_stage))
        {
            next = int(shown - stages.data()) + step;
        }
        select_stage(doc, stages[std::size_t((next + count) % count)].name);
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
        step_stage(doc, 1);
        stage_cycle_next_advance_ = now + std::chrono::milliseconds(2000);
    }

    void MainWindow::ensure_active_profile(Document& doc)
    {
        if (find_profile(doc.graph, doc.active_profile) != nullptr)
        {
            return;
        }
        doc.active_profile = doc.graph.default_profile_name();
        doc.adapter.set_active_profile(doc.active_profile);
        doc.adapter.rebuild();
        doc.lint_dirty = true;
        apply_live_profile(doc);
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
}
