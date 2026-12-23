#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "piper/app/scope.h"
#include "piper/app/scope_csv.h"
#include "piper/app/scope_view.h"
#include "piper/app/ui.h"

namespace piper::studio::scope
{
    // Keeps the next group on this line when `width` still fits, else starts a new line.
    void flow(float width, float gap)
    {
        ImGui::SameLine(0.0f, gap);
        if (ImGui::GetContentRegionAvail().x < width)
        {
            ImGui::NewLine();
        }
    }

    // flow() for a row of small buttons.
    void flow_buttons(std::initializer_list<char const*> labels, float gap)
    {
        float width = 0.0f;
        for (char const* label : labels)
        {
            width += ui::small_button_width(label) + ui::scaled(2.0f);
        }
        flow(width, gap);
    }

    std::string single_blocker(Capture const& capture, bool acquiring)
    {
        if (not acquiring)
        {
            return "Engine stopped: start it to capture a single";
        }
        return capture.source_blocker();
    }

    std::string status_text(Scope const& scope, Window const& shown, ui::Tone& tone)
    {
        tone = ui::Tone::ok;
        if (scope.capture.single() != Single::idle)
        {
            tone = ui::Tone::info;
            return "Single armed";
        }
        switch (shown.view)
        {
            case View::empty:
            {
                tone = ui::Tone::idle;
                return "No data";
            }
            case View::scan:
            {
                return "Scan";
            }
            case View::roll:
            {
                return "Roll";
            }
            case View::triggered:
            {
                if (shown.waiting)
                {
                    tone = ui::Tone::warn;
                    return "Held";
                }
                return "Triggered";
            }
            case View::free_run:
            {
                tone = ui::Tone::warn;
                return "Auto";
            }
            case View::waiting:
            {
                tone = ui::Tone::warn;
                return "Waiting";
            }
            case View::stopped:
            {
                tone = ui::Tone::idle;
                return "Stopped";
            }
        }
        return {};
    }

    void draw_toolbar(Scope& scope, Window const& shown, bool acquiring, Log const& log)
    {
        Capture& capture = scope.capture;
        float const group_gap = ui::scaled(14.0f);
        float const tight     = ui::scaled(2.0f);

        if (capture.running())
        {
            if (ui::small_button("Stop", ui::Look::stop, {}, "Freeze the screen to browse the capture"))
            {
                capture.stop();
            }
        }
        else if (ui::small_button(" Run ", ui::Look::go, {}, "Back to live acquisition"))
        {
            capture.run();
        }
        ImGui::SameLine();
        std::string const single_reason = single_blocker(capture, acquiring);
        char const* single_label = "Single";
        if (capture.single() != Single::idle)
        {
            single_label = "Re-arm";
        }
        if (ui::small_button(single_label, ui::Look::plain, single_reason,
                             "Capture the next trigger once, then stop"))
        {
            capture.arm_single();
        }

        struct ModeItem
        {
            char const* label;
            Mode        mode;
            char const* tooltip;
        };
        ModeItem const modes[] = {
            { "Scan", Mode::scan,      "Sweep left to right over a fixed screen" },
            { "Roll", Mode::roll,      "Strip chart: the newest sample on the right" },
            { "Trig", Mode::triggered, "Hold the screen on a trigger event" },
        };
        flow_buttons({ "Scan", "Roll", "Trig" }, group_gap);
        for (auto const& m : modes)
        {
            if (ui::small_toggle(m.label, capture.mode() == m.mode, m.tooltip))
            {
                capture.set_mode(m.mode);
            }
            if (m.mode != Mode::triggered)
            {
                ImGui::SameLine(0.0f, tight);
            }
        }

        double const shown_timebase = shown.span / horizontal_divisions;
        std::string const per_division = format_seconds(shown_timebase) + "/div";
        flow(2.0f * ui::small_button_width("+") + ImGui::CalcTextSize("500 ms/div").x + 2.0f * tight, group_gap);
        std::string_view faster_reason;
        if (shown_timebase <= Capture::min_timebase * 1.0001)
        {
            faster_reason = "Already the fastest timebase";
        }
        if (ui::small_button("-##faster", ui::Look::plain, faster_reason,
                             "Faster timebase; zooms in on a stopped capture (wheel)"))
        {
            capture.step_timebase(-1);
        }
        ImGui::SameLine(0.0f, tight);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(per_division.c_str());
        ImGui::SameLine(0.0f, tight);
        std::string_view slower_reason;
        if (shown_timebase >= Capture::max_timebase * 0.9999)
        {
            slower_reason = "Already the slowest timebase: the history keeps 20 s";
        }
        if (ui::small_button("+##slower", ui::Look::plain, slower_reason,
                             "Slower timebase; zooms out on a stopped capture (wheel)"))
        {
            capture.step_timebase(1);
        }

        flow_buttons({ "Auto-set", "CSV..." }, group_gap);
        std::string_view auto_reason;
        if (shown.data->empty())
        {
            auto_reason = "No samples yet: run the engine";
        }
        char const* auto_tip = "Pick the timebase and every channel's scale once";
        char const* csv_tip  = "Export the whole history to a CSV file";
        if (not capture.running())
        {
            csv_tip  = "Export the picture to a CSV file";
            auto_tip = "Fit every channel's scale to the picture once";
        }
        if (ui::small_button("Auto-set", ui::Look::plain, auto_reason,
                             auto_tip))
        {
            auto_set(scope, shown, log);
        }
        ImGui::SameLine(0.0f, tight);
        scope.export_csv = ui::small_button("CSV...", ui::Look::plain, csv_blocker(capture), csv_tip);

        flow_buttons({ "cursors", "off", "time", "level" }, group_gap);
        ImGui::AlignTextToFramePadding();
        ui::muted("cursors");
        ImGui::SameLine();
        std::string_view level_reason;
        if (selected_channel(scope) == nullptr)
        {
            level_reason = "Level cursors read a channel: none to select";
        }
        if (ui::small_toggle("off", scope.cursors == Cursors::off, "No cursors"))
        {
            scope.cursors = Cursors::off;
        }
        ImGui::SameLine(0.0f, tight);
        if (ui::small_toggle("time", scope.cursors == Cursors::time, "Two time cursors: drag them on the screen"))
        {
            scope.cursors = Cursors::time;
        }
        ImGui::SameLine(0.0f, tight);
        if (ui::small_toggle("level", scope.cursors == Cursors::level,
                           "Two level cursors on the selected channel", level_reason))
        {
            scope.cursors = Cursors::level;
        }

        ui::Tone tone = ui::Tone::ok;
        std::string const status = status_text(scope, shown, tone);
        flow(ImGui::CalcTextSize(status.c_str()).x + ui::scaled(18.0f), group_gap);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y - ui::scaled(1.0f));
        ui::pill(status.c_str(), tone);
    }

    void draw_trigger_bar(Scope& scope, std::vector<std::string> const& stages)
    {
        Capture& capture = scope.capture;
        Trigger trigger  = capture.trigger();
        bool changed     = false;
        float const tight = ui::scaled(2.0f);

        ImGui::AlignTextToFramePadding();
        ui::muted("trigger");
        ImGui::SameLine();
        std::string preview = trigger.label;
        if (trigger.name.empty())
        {
            preview = "(none)";
        }
        else if (trigger.source == Source::stage)
        {
            preview = "stage " + trigger.label;
        }
        ImGui::SetNextItemWidth(ui::scaled(150.0f));
        if (ImGui::BeginCombo("##trigger_source", preview.c_str()))
        {
            for (auto const& c : scope.channels)
            {
                if (not c.on)
                {
                    continue;
                }
                bool const current = trigger.source == Source::channel and trigger.name == c.signal.id;
                ImGui::PushID(c.signal.id.c_str());
                if (ImGui::Selectable(c.signal.label.c_str(), current))
                {
                    trigger.source = Source::channel;
                    trigger.name   = c.signal.id;
                    trigger.label  = c.signal.label;
                    changed        = true;
                }
                ImGui::PopID();
            }
            for (std::size_t i = 0; i < stages.size(); ++i)
            {
                std::string const& s = stages[i];
                bool const current = trigger.source == Source::stage and trigger.name == s;
                std::string const label = "stage " + s;
                std::string_view reason;
                if (i >= max_trigger_stages)
                {
                    reason = "Only the first 64 stages can trigger";
                }
                ui::begin_greyed(reason);
                if (ImGui::Selectable(label.c_str(), current))
                {
                    trigger.source = Source::stage;
                    trigger.name   = s;
                    trigger.label  = s;
                    changed        = true;
                }
                ui::end_greyed(reason);
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("A shown channel crossing the level, or a stage running on that tick");

        std::string_view edge_reason;
        if (trigger.source == Source::stage)
        {
            edge_reason = "A stage event has no edge or level";
        }
        bool const on_channel = trigger.source == Source::channel;
        float const gap = ImGui::GetStyle().ItemSpacing.x;
        flow_buttons({ "rise", "fall" }, gap);
        if (ui::small_toggle("rise", on_channel and trigger.edge == Edge::rising, "Rising edge", edge_reason))
        {
            trigger.edge = Edge::rising;
            changed      = true;
        }
        ImGui::SameLine(0.0f, tight);
        if (ui::small_toggle("fall", on_channel and trigger.edge == Edge::falling, "Falling edge", edge_reason))
        {
            trigger.edge = Edge::falling;
            changed      = true;
        }
        flow(ui::scaled(100.0f), gap);
        ui::begin_greyed(edge_reason);
        ImGui::SetNextItemWidth(ui::scaled(100.0f));
        if (ImGui::DragScalar("##level", ImGuiDataType_Double, &trigger.level, 0.01f, nullptr, nullptr, "level %.4g"))
        {
            changed = true;
        }
        ui::end_greyed(edge_reason);

        flow(ui::scaled(80.0f), gap);
        float pre = float(trigger.pre * 100.0);
        ImGui::SetNextItemWidth(ui::scaled(80.0f));
        if (ImGui::DragFloat("##pre", &pre, 0.5f, 0.0f, 100.0f, "pre %.0f %%", ImGuiSliderFlags_AlwaysClamp))
        {
            trigger.pre = double(pre) / 100.0;
            changed     = true;
        }
        ImGui::SetItemTooltip("Share of the screen before the trigger");

        flow(ui::scaled(110.0f), gap);
        float holdoff = float(trigger.holdoff * 1000.0);
        ImGui::SetNextItemWidth(ui::scaled(110.0f));
        if (ImGui::DragFloat("##holdoff", &holdoff, 1.0f, 0.0f, 10000.0f, "holdoff %.0f ms",
                             ImGuiSliderFlags_AlwaysClamp))
        {
            trigger.holdoff = double(holdoff) / 1000.0;
            changed         = true;
        }
        ImGui::SetItemTooltip("Triggers this soon after an accepted one are ignored");

        flow_buttons({ "Auto", "Normal" }, gap);
        if (ui::small_toggle("Auto", trigger.sweep == Sweep::automatic,
                           "Free-run when no trigger comes"))
        {
            trigger.sweep = Sweep::automatic;
            changed       = true;
        }
        ImGui::SameLine(0.0f, tight);
        if (ui::small_toggle("Normal", trigger.sweep == Sweep::normal,
                           "Hold the last capture until the next trigger"))
        {
            trigger.sweep = Sweep::normal;
            changed       = true;
        }
        if (changed)
        {
            capture.set_trigger(std::move(trigger));
        }
    }
}
