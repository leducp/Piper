#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>

#include <imgui.h>
#include <implot.h>

#include "piper/app/scope.h"
#include "piper/app/scope_csv.h"
#include "piper/app/ui.h"

namespace piper::studio::scope
{
    std::size_t free_colour(std::vector<Channel> const& taken)
    {
        std::size_t const count = ui::palette().channels.size();
        for (std::size_t colour = 0; colour < count; ++colour)
        {
            auto const used = std::find_if(taken.begin(), taken.end(),
                                           [&](Channel const& c) { return c.colour % count == colour; });
            if (used == taken.end())
            {
                return colour;
            }
        }
        return taken.size();
    }

    void sync_channels(Scope& scope, std::vector<Signal> const& signals)
    {
        bool same = scope.channels.size() == signals.size();
        for (std::size_t i = 0; same and i < signals.size(); ++i)
        {
            same = scope.channels[i].signal.id == signals[i].id;
        }
        if (same)
        {
            for (std::size_t i = 0; i < signals.size(); ++i)
            {
                scope.channels[i].signal.label = signals[i].label;
            }
            return;
        }
        std::vector<Channel>     next;
        std::vector<Channel>     coloured;
        std::vector<std::size_t> fresh;
        for (Signal const& signal : signals)
        {
            auto const it = std::find_if(scope.channels.begin(), scope.channels.end(),
                                         [&](Channel const& c) { return c.signal.id == signal.id; });
            if (it != scope.channels.end())
            {
                next.push_back(*it);
                next.back().signal = signal;
                coloured.push_back(*it);
                continue;
            }
            Channel channel;
            channel.signal = signal;
            fresh.push_back(next.size());
            next.push_back(std::move(channel));
        }
        for (std::size_t const i : fresh)
        {
            next[i].colour = free_colour(coloured);
            coloured.push_back(next[i]);
        }
        scope.channels = std::move(next);
        scope.selected = std::clamp(scope.selected, 0, std::max(0, int(scope.channels.size()) - 1));
    }

    void record(Scope& scope, double time, uint64_t fired)
    {
        scope.values.resize(scope.readers.size());
        for (std::size_t i = 0; i < scope.readers.size(); ++i)
        {
            scope.values[i] = scope.readers[i]();
        }
        scope.capture.record(time, fired, scope.values);
    }

    std::string format_seconds(double seconds)
    {
        char buf[32];
        double const magnitude = std::abs(seconds);
        if (magnitude < 1.0e-9)
        {
            return "0 s";
        }
        if (magnitude < 1.0e-3)
        {
            std::snprintf(buf, sizeof(buf), "%.3g us", seconds * 1.0e6);
        }
        else if (magnitude < 1.0)
        {
            std::snprintf(buf, sizeof(buf), "%.3g ms", seconds * 1.0e3);
        }
        else
        {
            std::snprintf(buf, sizeof(buf), "%.3g s", seconds);
        }
        return buf;
    }

    std::string format_reading(std::optional<double> value)
    {
        if (not value)
        {
            return "\xE2\x80\x94";
        }
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.4g", *value);
        return buf;
    }

    ImU32 channel_colour(Channel const& channel)
    {
        auto const& colours = ui::palette().channels;
        return colours[channel.colour % colours.size()];
    }

    Channel* selected_channel(Scope& scope)
    {
        if (scope.selected < 0 or std::size_t(scope.selected) >= scope.channels.size())
        {
            return nullptr;
        }
        return &scope.channels[std::size_t(scope.selected)];
    }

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

    void fit_scales(Scope& scope, Samples const& data, double t0, double t1)
    {
        for (auto& c : scope.channels)
        {
            Extent const e = extent(data, data.channel(c.signal.id), t0, t1);
            if (e.count >= 2)
            {
                c.scale      = fit(e.min, e.max);
                c.auto_range = false;
            }
        }
    }

    void auto_set(Scope& scope, Window const& shown, Log const& log)
    {
        Capture& capture = scope.capture;
        Samples const& data = *shown.data;
        if (data.empty())
        {
            return;
        }
        if (not capture.running())
        {
            auto const [t0, t1] = shown.range();
            fit_scales(scope, data, t0, t1);
            log(Diagnostic::Severity::Info, "Scope auto-set: channel scales fitted to the picture (auto range off)");
            return;
        }
        double const newest = data.time.back();
        for (auto const& c : scope.channels)
        {
            if (not c.on)
            {
                continue;
            }
            Measurements const m = measure(data, data.channel(c.signal.id), newest - 4.0, newest);
            if (m.frequency)
            {
                capture.set_timebase(fit_timebase(m.frequency, capture.timebase()));
                break;
            }
        }
        fit_scales(scope, data, newest - capture.span(), newest);
        log(Diagnostic::Severity::Info, "Scope auto-set: " + format_seconds(capture.timebase())
                                        + "/div, channel scales fitted once (auto range off)");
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

    // Records what a cache is computed from; true when it has to be recomputed.
    bool refresh(Picture& cached, Window const& shown, int columns)
    {
        Picture now{ shown.data, shown.revision, shown.span, shown.segments, columns };
        if (now == cached)
        {
            return false;
        }
        cached = std::move(now);
        return true;
    }

    void refresh_trace(Channel& c, Window const& shown, int columns)
    {
        if (not refresh(c.traced, shown, columns))
        {
            return;
        }
        c.lines.clear();
        int const index = shown.data->channel(c.signal.id);
        for (auto const& segment : shown.segments)
        {
            std::vector<TracePoint>& line = c.lines.emplace_back();
            std::vector<Column> const cols = envelope(*shown.data, index, segment, shown.span, columns);
            for (std::size_t i = 0; i < cols.size(); ++i)
            {
                Column const& col = cols[i];
                if (not col.any)
                {
                    continue;
                }
                double const x = (double(i) + 0.5) / double(columns);
                line.push_back({ x, col.first });
                if (col.max > col.min)
                {
                    line.push_back({ x, col.min });
                    line.push_back({ x, col.max });
                    line.push_back({ x, col.last });
                }
            }
        }
    }

    // Auto-range from what is on screen. A stopped picture is ranged once, when it appears.
    void update_scales(Scope& scope, Window const& shown)
    {
        if (shown.view == View::stopped and scope.ranged == shown.revision)
        {
            return;
        }
        scope.ranged = shown.revision;
        for (auto& c : scope.channels)
        {
            if (not c.auto_range or not c.on)
            {
                continue;
            }
            std::size_t count = 0;
            double lo = std::numeric_limits<double>::max();
            double hi = std::numeric_limits<double>::lowest();
            for (auto const& line : c.lines)
            {
                count += line.size();
                for (TracePoint const& p : line)
                {
                    lo = std::min(lo, p.y);
                    hi = std::max(hi, p.y);
                }
            }
            if (count >= 2 and c.range.update(lo, hi, ImGui::GetTime()))
            {
                c.scale = c.range.scale();
            }
        }
    }

    constexpr double top_division = vertical_divisions / 2.0;
    // Bounds what is drawn: huge or infinite samples stay finite in pixels.
    constexpr double off_screen   = 100.0;

    double to_divisions(Scale const& scale, double value)
    {
        return value / scale.per_division + scale.offset;
    }

    double on_screen(double divisions)
    {
        return std::clamp(divisions, -top_division, top_division);
    }

    ImVec4 colour(ImU32 value)
    {
        return ImGui::ColorConvertU32ToFloat4(value);
    }

    void draw_trace(Channel const& c, int number, ImU32 ink)
    {
        struct Line
        {
            TracePoint const* points;
            Scale             scale;
        };
        std::string const id = "##trace" + std::to_string(number);
        for (auto const& line : c.lines)
        {
            Line drawn{ line.data(), c.scale };
            ImPlot::SetNextLineStyle(colour(ink), ui::scaled(1.5f));
            ImPlot::PlotLineG(id.c_str(), [](int i, void* user)
            {
                Line const& from = *static_cast<Line const*>(user);
                double const y = to_divisions(from.scale, from.points[i].y);
                return ImPlotPoint{ from.points[i].x, std::clamp(y, -off_screen, off_screen) };
            }, &drawn, int(line.size()));
        }
    }

    // One mark per pixel column on the bottom edge where the stage ran.
    void draw_stage_ticks(Window const& shown, std::string const& stage, int columns)
    {
        int const bit = shown.data->stage(stage);
        if (bit < 0 or bit >= int(max_trigger_stages))
        {
            return;
        }
        std::vector<double> marks;
        for (auto const& segment : shown.segments)
        {
            std::size_t const i1 = shown.data->upper_bound(segment.to);
            for (std::size_t i = shown.data->lower_bound(segment.from); i < i1; ++i)
            {
                double const x = (shown.data->time[i] - segment.origin) / shown.span;
                if (((shown.data->fired[i] >> unsigned(bit)) & 1u) != 0
                    and (marks.empty() or std::abs(x - marks.back()) * columns >= 1.0))
                {
                    marks.push_back(x);
                }
            }
        }
        std::vector<double> const edge(marks.size(), 0.15 - top_division);
        ImVec4 const warn = colour(ui::palette().warn);
        ImPlot::SetNextMarkerStyle(ImPlotMarker_Up, ui::scaled(4.0f), warn, 0.0f, warn);
        ImPlot::PlotScatter("##stage", marks.data(), edge.data(), int(marks.size()));
    }

    void draw_trigger(Scope& scope, Window const& shown, int columns)
    {
        Capture& capture = scope.capture;
        ImVec4 const warn = colour(ui::palette().warn);
        if (shown.trigger and not shown.segments.empty())
        {
            double x = (*shown.trigger - shown.segments.front().origin) / shown.span;
            if (x >= 0.0 and x <= 1.0)
            {
                ImPlot::DragLineX(0, &x, warn, 1.0f, ImPlotDragToolFlags_NoInputs);
                ImPlot::TagX(x, warn, "T");
            }
        }
        if (capture.mode() != Mode::triggered and not shown.trigger)
        {
            return;
        }
        Trigger trigger = capture.trigger();
        if (trigger.source == Source::stage)
        {
            draw_stage_ticks(shown, trigger.name, columns);
            return;
        }
        for (Channel const& c : scope.channels)
        {
            if (c.signal.id != trigger.name or not c.on)
            {
                continue;
            }
            double level = on_screen(to_divisions(c.scale, trigger.level));
            if (ImPlot::DragLineY(1, &level, warn))
            {
                level = on_screen(level);
                trigger.level = (level - c.scale.offset) * c.scale.per_division;
                capture.set_trigger(trigger);
            }
            ImPlot::TagY(level, warn, "T");
        }
    }

    void draw_cursors(Scope& scope)
    {
        for (int k = 0; k < 2; ++k)
        {
            if (scope.cursors == Cursors::time)
            {
                ImVec4 const ink = colour(ui::tone_colours(ui::Tone::warn).text);
                double& at = scope.time_cursors[std::size_t(k)];
                ImPlot::DragLineX(2 + k, &at, ink);
                at = std::clamp(at, 0.0, 1.0);
                ImPlot::TagX(at, ink, "%d", k + 1);
            }
            else if (scope.cursors == Cursors::level)
            {
                ImVec4 const ink = colour(ui::tone_colours(ui::Tone::info).text);
                double& at = scope.level_cursors[std::size_t(k)];
                ImPlot::DragLineY(2 + k, &at, ink);
                at = on_screen(at);
                ImPlot::TagY(at, ink, "%d", k + 1);
            }
        }
    }

    char const* channel_close_tip(Channel const& c)
    {
        if (c.signal.probe)
        {
            return "Probe of an output pin. Middle-click here, or click its clip on the wire, to remove it.";
        }
        return "Named external output of the pipeline: a channel as long as it is named. "
               "Uncheck it to hide the trace.";
    }

    // Middle press and release over the same channel closes it; returns it then.
    std::string middle_close(Scope& scope, std::string const& over)
    {
        if (not over.empty() and ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
        {
            scope.middle_press = over;
        }
        if (over.empty() or over != scope.middle_press or not ImGui::IsMouseReleased(ImGuiMouseButton_Middle))
        {
            return {};
        }
        return over;
    }

    // Tooltip and middle-click of the channel tags left of the screen; returns the channel to close.
    std::string channel_tags_input(Scope& scope)
    {
        ImVec2 const mouse  = ImGui::GetIO().MousePos;
        float const reach   = ImGui::GetTextLineHeight() / 2.0f + ImPlot::GetStyle().AnnotationPadding.y;
        if (not ImPlot::IsAxisHovered(ImAxis_Y1))
        {
            return {};
        }
        std::string over;
        for (std::size_t i = scope.channels.size(); i-- > 0 and over.empty();)
        {
            Channel const& c = scope.channels[i];
            if (c.on and std::abs(ImPlot::PlotToPixels(0.0, on_screen(c.scale.offset)).y - mouse.y) <= reach)
            {
                over = c.signal.id;
                ImGui::SetTooltip("%zu  %s\n%s", i + 1, c.signal.label.c_str(), channel_close_tip(c));
            }
        }
        return middle_close(scope, over);
    }

    void draw_message(char const* text, double divisions, ImU32 ink)
    {
        ImPlot::PushStyleColor(ImPlotCol_InlayText, ink);
        ImPlot::PlotText(text, 0.5, divisions);
        ImPlot::PopStyleColor();
    }

    void draw_messages(Scope const& scope, Window const& shown)
    {
        ui::Palette const& p = ui::palette();
        if (scope.channels.empty())
        {
            draw_message("No named external output: give an output an external name to probe it", 0.0, p.muted);
        }
        else if (shown.view == View::empty)
        {
            draw_message("Run the engine to acquire", 0.0, p.muted);
        }
        if (shown.waiting)
        {
            char const* text = "Waiting for trigger...";
            if (scope.capture.single() != Single::idle)
            {
                text = "Single armed: waiting for trigger...";
            }
            draw_message(text, 0.5 - top_division, p.warn);
        }
        if (shown.view == View::free_run)
        {
            draw_message("Auto: no trigger, free running", top_division - 0.5, p.muted);
        }
    }

    std::string axis_label(Window const& shown, double fraction)
    {
        double const offset = fraction * shown.span;
        double origin = 0.0;
        if (not shown.segments.empty())
        {
            origin = shown.segments.front().origin;
        }
        if (shown.trigger)
        {
            return format_seconds(origin + offset - *shown.trigger);
        }
        switch (shown.view)
        {
            case View::roll:
            case View::free_run:
            {
                return format_seconds(offset - shown.span);
            }
            case View::stopped:
            {
                return format_seconds(origin + offset);
            }
            case View::empty:
            case View::scan:
            case View::triggered:
            case View::waiting:
            {
                return format_seconds(offset);
            }
        }
        return {};
    }

    void draw_pair(Channel const& c, std::optional<double> a, std::optional<double> b)
    {
        std::optional<double> delta;
        if (a and b)
        {
            delta = *b - *a;
        }
        std::string const text = c.signal.label + "   1: " + format_reading(a) + "   2: " + format_reading(b)
                                 + "   \xCE\x94 " + format_reading(delta);
        ImGui::PushStyleColor(ImGuiCol_Text, channel_colour(c));
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopStyleColor();
    }

    void draw_readout(Scope& scope, Window const& shown)
    {
        Channel const* channel = selected_channel(scope);
        int index = -1;
        if (channel != nullptr)
        {
            index = shown.data->channel(channel->signal.id);
        }
        if (scope.cursors == Cursors::time)
        {
            char buf[96];
            std::optional<double> const dt = shown.interval(scope.time_cursors[0], scope.time_cursors[1]);
            std::string dt_text = format_reading(std::nullopt);
            std::optional<double> rate;
            if (dt)
            {
                dt_text = format_seconds(*dt);
                if (std::abs(*dt) > 0.0)
                {
                    rate = 1.0 / std::abs(*dt);
                }
            }
            std::snprintf(buf, sizeof(buf), "\xCE\x94t %s   1/\xCE\x94t %s Hz", dt_text.c_str(),
                          format_reading(rate).c_str());
            ImGui::TextUnformatted(buf);
            if (channel == nullptr)
            {
                return;
            }
            std::optional<double> at[2];
            for (std::size_t k = 0; k < 2; ++k)
            {
                std::optional<double> const t = shown.time_at(scope.time_cursors[k]);
                if (t)
                {
                    at[k] = shown.data->value_at(index, *t);
                }
            }
            ImGui::SameLine(0.0f, ui::scaled(18.0f));
            draw_pair(*channel, at[0], at[1]);
            return;
        }
        if (scope.cursors == Cursors::level and channel != nullptr)
        {
            double v[2];
            for (std::size_t k = 0; k < 2; ++k)
            {
                v[k] = (scope.level_cursors[k] - channel->scale.offset) * channel->scale.per_division;
            }
            draw_pair(*channel, v[0], v[1]);
            return;
        }
        ui::muted("wheel: time   \xC2\xB7   drag: browse   \xC2\xB7   Shift+wheel: scale   \xC2\xB7   Esc: reset");
    }

    void push_plot_style()
    {
        ui::Palette const& p = ui::palette();
        ImPlot::PushStyleColor(ImPlotCol_FrameBg,    IM_COL32(0, 0, 0, 0));
        ImPlot::PushStyleColor(ImPlotCol_PlotBg,     p.view);
        ImPlot::PushStyleColor(ImPlotCol_PlotBorder, p.line);
        ImPlot::PushStyleColor(ImPlotCol_AxisGrid,   p.line);
        ImPlot::PushStyleColor(ImPlotCol_AxisTick,   p.line);
        ImPlot::PushStyleColor(ImPlotCol_AxisText,   p.dim);
        ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding,  ImVec2{ ui::scaled(24.0f), ui::scaled(2.0f) });
        ImPlot::PushStyleVar(ImPlotStyleVar_LabelPadding, ImVec2{ ui::scaled(3.0f), ui::scaled(3.0f) });
        ImPlot::PushStyleVar(ImPlotStyleVar_PlotMinSize,  ImVec2{ 1.0f, 1.0f });
        ImPlot::GetInputMap().ZoomRate = 0.2f;
    }

    void pop_plot_style()
    {
        ImPlot::PopStyleVar(3);
        ImPlot::PopStyleColor(6);
    }

    // x is the screen fraction, y divisions from the centre: channels keep their own scales.
    void setup_axes(Window const& shown, double& left, double& right)
    {
        ImPlotAxisFlags const quiet = ImPlotAxisFlags_NoInitialFit | ImPlotAxisFlags_NoMenus
                                      | ImPlotAxisFlags_NoSideSwitch | ImPlotAxisFlags_NoHighlight;
        ImPlotAxisFlags time_flags  = quiet;
        if (shown.data->empty() or ImGui::GetIO().KeyShift)
        {
            time_flags |= ImPlotAxisFlags_Lock;
        }
        ImPlot::SetupAxis(ImAxis_X1, nullptr, time_flags);
        ImPlot::SetupAxis(ImAxis_Y1, nullptr, quiet | ImPlotAxisFlags_Lock);
        ImPlot::SetupAxis(ImAxis_Y2, nullptr, quiet | ImPlotAxisFlags_Lock | ImPlotAxisFlags_Opposite
                                              | ImPlotAxisFlags_NoGridLines);
        ImPlot::SetupAxisLinks(ImAxis_X1, &left, &right);
        ImPlot::SetupAxisZoomConstraints(ImAxis_X1, Capture::min_timebase * horizontal_divisions / shown.span,
                                         2.0 * Capture::history_seconds / shown.span);
        std::vector<std::string> times;
        std::vector<char const*> labels;
        for (int i = 0; i <= horizontal_divisions; ++i)
        {
            times.push_back({});
            if (i % 2 == 0)
            {
                times.back() = axis_label(shown, double(i) / horizontal_divisions);
            }
        }
        for (auto const& text : times)
        {
            labels.push_back(text.c_str());
        }
        ImPlot::SetupAxisTicks(ImAxis_X1, 0.0, 1.0, horizontal_divisions + 1, labels.data());
        // Empty labels: the axis then makes room for the tags.
        std::array<char const*, vertical_divisions + 1> blank;
        blank.fill("");
        for (ImAxis const axis : { ImAxis_Y1, ImAxis_Y2 })
        {
            ImPlot::SetupAxisLimits(axis, -top_division, top_division, ImPlotCond_Always);
            ImPlot::SetupAxisTicks(axis, -top_division, top_division, vertical_divisions + 1, blank.data());
        }
        ImPlot::SetupFinish();
    }

    // Applies what the wheel and the drag did to the screen's 0 to 1 range.
    void browse(Capture& capture, ImPlotRange const& range)
    {
        constexpr double epsilon = 1.0e-6;
        double const factor = range.Size();
        if (std::abs(factor - 1.0) > epsilon)
        {
            capture.zoom(factor, range.Min / (1.0 - factor));
        }
        else if (std::abs(range.Min) > epsilon and ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        {
            capture.pan(range.Min);
        }
    }

    void step_scales(Scope& scope)
    {
        ImGuiIO const& io = ImGui::GetIO();
        float const wheel = io.MouseWheel + io.MouseWheelH;
        if (not io.KeyShift or wheel == 0.0f)
        {
            return;
        }
        int steps = 1;
        if (wheel > 0.0f)
        {
            steps = -1;
        }
        for (auto& c : scope.channels)
        {
            if (c.on)
            {
                c.scale.per_division = step_125(c.scale.per_division, steps);
                c.auto_range = false;
            }
        }
    }

    void draw_screen(Scope& scope, Window const& shown, std::string& close)
    {
        Capture& capture = scope.capture;
        float const height = ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing();
        double left  = 0.0;
        double right = 1.0;
        push_plot_style();
        if (ImPlot::BeginPlot("##screen", ImVec2{ -1.0f, std::max(height, ui::scaled(60.0f)) },
                              ImPlotFlags_CanvasOnly))
        {
            setup_axes(shown, left, right);
            browse(capture, ImPlot::GetPlotLimits().X);
            ImVec2 const corner{ ImPlot::GetPlotPos().x + ImPlot::GetPlotSize().x, ImPlot::GetPlotPos().y };
            bool const hovered = ImPlot::IsPlotHovered();
            int const columns  = std::max(1, int(ImPlot::GetPlotSize().x));
            for (auto& c : scope.channels)
            {
                if (c.on)
                {
                    refresh_trace(c, shown, columns);
                }
            }
            update_scales(scope, shown);
            for (std::size_t i = 0; i < scope.channels.size(); ++i)
            {
                Channel const& c = scope.channels[i];
                if (c.on)
                {
                    draw_trace(c, int(i), channel_colour(c));
                    ImPlot::TagY(on_screen(c.scale.offset), colour(channel_colour(c)), "%d", int(i + 1));
                }
            }
            close = channel_tags_input(scope);
            if (shown.write >= 0.0)
            {
                ImPlot::SetNextLineStyle(colour(ImGui::GetColorU32(ui::palette().ink, 0.6f)), ui::scaled(1.5f));
                ImPlot::PlotInfLines("##write", &shown.write, 1);
            }
            draw_messages(scope, shown);
            ImPlot::SetAxes(ImAxis_X1, ImAxis_Y2);
            draw_trigger(scope, shown, columns);
            draw_cursors(scope);
            ImPlot::EndPlot();

            scope.hovered = hovered and not ImGui::GetIO().WantTextInput;
            if (hovered)
            {
                step_scales(scope);
            }
            if (shown.view == View::stopped)
            {
                ImVec2 const below = ImGui::GetCursorScreenPos();
                char const* label  = "Back to live";
                ImGui::SetCursorScreenPos(ImVec2{ corner.x - ui::small_button_width(label) - ui::scaled(8.0f),
                                                  corner.y + ui::scaled(8.0f) });
                bool const back = ui::small_button(label, ui::Look::go, {},
                                                   "Viewing captured history. Double-click also goes back.");
                if (back or (hovered and ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)))
                {
                    capture.run();
                }
                ImGui::SetCursorScreenPos(below);
            }
        }
        pop_plot_style();
        draw_readout(scope, shown);
    }

    void draw_measurements(Channel& c, Window const& shown)
    {
        if (refresh(c.measured, shown, 0))
        {
            auto const [t0, t1] = shown.range();
            c.measurements = measure(*shown.data, shown.data->channel(c.signal.id), t0, t1);
        }
        Measurements const& m = c.measurements;
        std::optional<double> values[6];
        if (m.count > 0)
        {
            values[0] = m.min;
            values[1] = m.max;
            values[2] = m.peak_to_peak;
            values[3] = m.mean;
            values[4] = m.rms;
        }
        values[5] = m.frequency;
        char const* const names[6] = { "min", "max", "pk-pk", "mean", "RMS", "freq" };
        if (not ImGui::BeginTable("##measurements", 4, ImGuiTableFlags_SizingStretchProp))
        {
            return;
        }
        for (int i = 0; i < 6; ++i)
        {
            ImGui::TableNextColumn();
            ui::muted(names[i]);
            ImGui::TableNextColumn();
            std::string text = format_reading(values[i]);
            if (i == 5 and values[i])
            {
                text += " Hz";
            }
            ImGui::TextUnformatted(text.c_str());
        }
        ImGui::EndTable();
    }

    void draw_channel_settings(Channel& c, Window const& shown)
    {
        float const column = ui::scaled(64.0f);
        float const tight  = ui::scaled(2.0f);
        ImGui::AlignTextToFramePadding();
        ui::muted("scale");
        ImGui::SameLine(column);
        if (ui::small_button("-##smaller", ui::Look::plain, {}, "Smaller units per division: taller trace"))
        {
            c.scale.per_division = step_125(c.scale.per_division, -1);
            c.auto_range = false;
        }
        ImGui::SameLine(0.0f, tight);
        ImGui::Text("%.4g /div", c.scale.per_division);
        ImGui::SameLine(0.0f, tight);
        if (ui::small_button("+##larger", ui::Look::plain, {}, "Larger units per division: flatter trace"))
        {
            c.scale.per_division = step_125(c.scale.per_division, 1);
            c.auto_range = false;
        }

        ImGui::AlignTextToFramePadding();
        ui::muted("offset");
        ImGui::SameLine(column);
        ImGui::SetNextItemWidth(-1.0f);
        double const lo = -4.0 * vertical_divisions;
        double const hi = 4.0 * vertical_divisions;
        if (ImGui::DragScalar("##offset", ImGuiDataType_Double, &c.scale.offset, 0.05f, &lo, &hi, "%.2f div"))
        {
            c.auto_range = false;
        }
        ImGui::SetItemTooltip("Divisions the trace is moved up");

        if (ImGui::Checkbox("auto range", &c.auto_range))
        {
            c.range.reset();
        }
        ImGui::SetItemTooltip("Grows the scale at once; shrinks it after the signal stayed 2 s inside a smaller one");
        draw_measurements(c, shown);
    }

    void draw_channels(Scope& scope, Window const& shown, std::string& close)
    {
        ImGui::TextUnformatted("Channels");
        if (scope.channels.empty())
        {
            ui::note("Every named external output becomes a channel. In Run, click a wire on the canvas to probe it.");
            return;
        }
        float const swatch = ImGui::GetFrameHeight();
        for (std::size_t i = 0; i < scope.channels.size(); ++i)
        {
            Channel& c = scope.channels[i];
            ImGui::PushID(int(i));
            ImVec2 const row_min = ImGui::GetCursorScreenPos();
            ImGui::Checkbox("##on", &c.on);
            ImGui::SetItemTooltip("Show on the screen");
            ImGui::SameLine(0.0f, ui::scaled(4.0f));
            ImVec2 const at = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2{ swatch, swatch });
            std::string const number = std::to_string(i + 1);
            ui::tag(ImGui::GetWindowDrawList(), ImVec2{ at.x + swatch / 2.0f, at.y + swatch / 2.0f }, number.c_str(),
                    channel_colour(c));
            ImGui::SameLine(0.0f, ui::scaled(4.0f));
            std::string const value = format_reading(scope.capture.latest(c.signal.id));
            float const value_w = ImGui::CalcTextSize(value.c_str()).x;
            float const name_w  = std::max(ui::scaled(40.0f),
                                           ImGui::GetContentRegionAvail().x - value_w - ui::scaled(8.0f));
            ImGui::AlignTextToFramePadding();
            if (not c.on)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ui::palette().dim);
            }
            if (ImGui::Selectable(c.signal.label.c_str(), scope.selected == int(i), ImGuiSelectableFlags_None,
                                  ImVec2{ name_w, 0.0f }))
            {
                scope.selected = int(i);
            }
            if (not c.on)
            {
                ImGui::PopStyleColor();
            }
            ImGui::SetItemTooltip("%s", channel_close_tip(c));
            ImGui::SameLine();
            ui::muted(value.c_str());
            ImVec2 const row_max{ row_min.x + ImGui::GetWindowContentRegionMax().x, ImGui::GetItemRectMax().y };
            std::string over;
            if (ImGui::IsWindowHovered() and ImGui::IsMouseHoveringRect(row_min, row_max))
            {
                over = c.signal.id;
            }
            std::string const closed = middle_close(scope, over);
            if (not closed.empty())
            {
                close = closed;
            }
            ImGui::PopID();
        }

        Channel* selected = selected_channel(scope);
        if (selected == nullptr)
        {
            return;
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, channel_colour(*selected));
        ImGui::TextUnformatted(selected->signal.label.c_str());
        ImGui::PopStyleColor();
        draw_channel_settings(*selected, shown);
    }

    std::string draw(Scope& scope, std::vector<std::string> const& stages, bool acquiring, Log const& log)
    {
        std::string close;
        Capture& capture = scope.capture;
        if (not acquiring)
        {
            capture.cancel_single("the engine stopped");
        }
        std::vector<Signal> shown_channels;
        for (auto const& c : scope.channels)
        {
            if (c.on)
            {
                shown_channels.push_back(c.signal);
            }
        }
        capture.check_source(shown_channels, stages);
        for (auto& entry : capture.take_log())
        {
            log(entry.severity, std::move(entry.text));
        }

        Window const shown = capture.window();
        draw_toolbar(scope, shown, acquiring, log);
        if (capture.mode() == Mode::triggered)
        {
            draw_trigger_bar(scope, stages);
        }

        ImVec2 const avail   = ImGui::GetContentRegionAvail();
        float const spacing  = ImGui::GetStyle().ItemSpacing.x;
        float const list_w   = std::min(ui::scaled(250.0f), avail.x * 0.4f);
        ImGui::BeginChild("##scope_screen", ImVec2{ avail.x - list_w - spacing, avail.y }, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        draw_screen(scope, shown, close);
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##scope_channels", ImVec2{ 0.0f, avail.y }, ImGuiChildFlags_None);
        draw_channels(scope, shown, close);
        ImGui::EndChild();
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Middle))
        {
            scope.middle_press.clear();
        }
        return close;
    }
}
