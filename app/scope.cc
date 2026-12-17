#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include <imgui.h>

#include "piper/app/scope.h"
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

    void sync_channels(Scope& scope, std::vector<std::string> const& outputs,
                       std::vector<std::string> const& probes)
    {
        std::vector<std::pair<std::string, bool>> wanted;
        for (auto const& name : outputs)
        {
            wanted.emplace_back(name, false);
        }
        for (auto const& name : probes)
        {
            wanted.emplace_back(name, true);
        }
        bool same = scope.channels.size() == wanted.size();
        for (std::size_t i = 0; same and i < wanted.size(); ++i)
        {
            same = scope.channels[i].name == wanted[i].first and scope.channels[i].probe == wanted[i].second;
        }
        if (same)
        {
            return;
        }
        std::vector<Channel>     next;
        std::vector<Channel>     coloured;
        std::vector<std::size_t> fresh;
        for (auto const& [name, probe] : wanted)
        {
            auto const it = std::find_if(scope.channels.begin(), scope.channels.end(),
                                         [&](Channel const& c) { return c.name == name and c.probe == probe; });
            if (it != scope.channels.end())
            {
                next.push_back(*it);
                coloured.push_back(*it);
                continue;
            }
            Channel channel;
            channel.name  = name;
            channel.probe = probe;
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

    ImU32 faded(ImU32 colour, float alpha)
    {
        ImVec4 c = ImGui::ColorConvertU32ToFloat4(colour);
        c.w *= alpha;
        return ImGui::ColorConvertFloat4ToU32(c);
    }

    bool segment_button(char const* label, bool selected, char const* tooltip, std::string_view reason)
    {
        ui::Look look = ui::Look::plain;
        if (selected)
        {
            look = ui::Look::primary;
        }
        return ui::small_button(label, look, reason, tooltip);
    }

    Channel* selected_channel(Scope& scope)
    {
        if (scope.selected < 0 or std::size_t(scope.selected) >= scope.channels.size())
        {
            return nullptr;
        }
        return &scope.channels[std::size_t(scope.selected)];
    }

    // Auto-range from what is on screen.
    void update_scales(Scope& scope, Window const& shown)
    {
        auto const [t0, t1] = shown.range();
        uint64_t const revision = scope.capture.revision();
        for (auto& c : scope.channels)
        {
            if (not c.auto_range or not c.on)
            {
                continue;
            }
            bool const fresh = c.ranged and c.ranged->data == shown.data and c.ranged->revision == revision
                               and c.ranged->t0 == t0 and c.ranged->t1 == t1;
            if (not fresh)
            {
                c.ranged = Channel::Ranged{ shown.data, revision, t0, t1,
                                            extent(*shown.data, shown.data->channel(c.name), t0, t1) };
            }
            Extent const& e = c.ranged->extent;
            if (e.count >= 2 and c.range.update(e.min, e.max, ImGui::GetTime()))
            {
                c.scale = c.range.scale();
            }
        }
    }

    float button_width(char const* label)
    {
        return ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * ui::scaled(7.0f);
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

    void auto_set(Scope& scope, Window const& shown, Log const& log)
    {
        Capture& capture = scope.capture;
        Samples const& data = *shown.data;
        if (data.empty())
        {
            return;
        }
        double const newest = data.time.back();
        for (auto const& c : scope.channels)
        {
            if (not c.on)
            {
                continue;
            }
            Measurements const m = measure(data, data.channel(c.name), newest - 4.0, newest);
            if (m.frequency)
            {
                capture.set_timebase(fit_timebase(m.frequency, capture.timebase()));
                break;
            }
        }
        for (auto& c : scope.channels)
        {
            Measurements const m = measure(data, data.channel(c.name), newest - capture.span(), newest);
            if (m.count < 2)
            {
                continue;
            }
            c.scale      = fit(m.min, m.max);
            c.auto_range = false;
        }
        if (not capture.running())
        {
            capture.run();
        }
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
        flow(button_width("Scan") + button_width("Roll") + button_width("Trig") + 2.0f * tight, group_gap);
        for (auto const& m : modes)
        {
            if (segment_button(m.label, capture.mode() == m.mode, m.tooltip, {}))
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
        flow(2.0f * button_width("+") + ImGui::CalcTextSize("500 ms/div").x + 2.0f * tight, group_gap);
        std::string_view faster_reason;
        if (shown_timebase <= Capture::min_timebase * 1.0001)
        {
            faster_reason = "Already the fastest timebase";
        }
        if (ui::small_button("-##faster", ui::Look::plain, faster_reason,
                             "Faster timebase; zooms in on a stopped capture"))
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
                             "Slower timebase; zooms out on a stopped capture"))
        {
            capture.step_timebase(1);
        }

        flow(button_width("Auto-set"), group_gap);
        std::string_view auto_reason;
        if (shown.data->empty())
        {
            auto_reason = "No samples yet: run the engine";
        }
        if (ui::small_button("Auto-set", ui::Look::plain, auto_reason,
                             "Pick the timebase and every channel's scale once"))
        {
            auto_set(scope, shown, log);
        }

        flow(ImGui::CalcTextSize("cursors").x + button_width("off") + button_width("time") + button_width("level")
             + ImGui::GetStyle().ItemSpacing.x + 2.0f * tight, group_gap);
        ImGui::AlignTextToFramePadding();
        ui::muted("cursors");
        ImGui::SameLine();
        std::string_view level_reason;
        if (selected_channel(scope) == nullptr)
        {
            level_reason = "Level cursors read a channel: none to select";
        }
        if (segment_button("off", scope.cursors == Cursors::off, "No cursors", {}))
        {
            scope.cursors = Cursors::off;
        }
        ImGui::SameLine(0.0f, tight);
        if (segment_button("time", scope.cursors == Cursors::time, "Two time cursors: drag them on the screen", {}))
        {
            scope.cursors = Cursors::time;
        }
        ImGui::SameLine(0.0f, tight);
        if (segment_button("level", scope.cursors == Cursors::level,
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
        std::string preview = trigger.name;
        if (trigger.name.empty())
        {
            preview = "(none)";
        }
        else if (trigger.source == Source::stage)
        {
            preview = "stage " + trigger.name;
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
                bool const current = trigger.source == Source::channel and trigger.name == c.name;
                if (ImGui::Selectable(c.name.c_str(), current))
                {
                    trigger.source = Source::channel;
                    trigger.name   = c.name;
                    changed        = true;
                }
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
        flow(button_width("rise") + button_width("fall") + tight, gap);
        if (segment_button("rise", on_channel and trigger.edge == Edge::rising, "Rising edge", edge_reason))
        {
            trigger.edge = Edge::rising;
            changed      = true;
        }
        ImGui::SameLine(0.0f, tight);
        if (segment_button("fall", on_channel and trigger.edge == Edge::falling, "Falling edge", edge_reason))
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

        flow(button_width("Auto") + button_width("Normal") + tight, gap);
        if (segment_button("Auto", trigger.sweep == Sweep::automatic,
                           "Free-run when no trigger comes", {}))
        {
            trigger.sweep = Sweep::automatic;
            changed       = true;
        }
        ImGui::SameLine(0.0f, tight);
        if (segment_button("Normal", trigger.sweep == Sweep::normal,
                           "Hold the last capture until the next trigger", {}))
        {
            trigger.sweep = Sweep::normal;
            changed       = true;
        }
        if (changed)
        {
            capture.set_trigger(std::move(trigger));
        }
    }

    struct Screen
    {
        ImVec2 min;
        ImVec2 max;

        float width() const    { return max.x - min.x; }
        float height() const   { return max.y - min.y; }
        float centre() const   { return 0.5f * (min.y + max.y); }
        float division() const { return height() / float(vertical_divisions); }
        float x(double fraction) const { return min.x + float(fraction) * width(); }
        // Divisions from the centre, positive up.
        float y_divisions(double divisions) const { return centre() - float(divisions) * division(); }
        float y(Channel const& c, double value) const
        {
            return y_divisions(value / c.scale.per_division + c.scale.offset);
        }
    };

    void dashed_line(ImDrawList* drawing, ImVec2 from, ImVec2 to, ImU32 colour)
    {
        float const dash = ui::scaled(4.0f);
        float const length = std::hypot(to.x - from.x, to.y - from.y);
        if (length <= 0.0f)
        {
            return;
        }
        ImVec2 const step{ (to.x - from.x) / length, (to.y - from.y) / length };
        for (float d = 0.0f; d < length; d += 2.0f * dash)
        {
            float const e = std::min(d + dash, length);
            drawing->AddLine(ImVec2{ from.x + step.x * d, from.y + step.y * d },
                             ImVec2{ from.x + step.x * e, from.y + step.y * e }, colour);
        }
    }

    std::pair<ImVec2, ImVec2> tag_box(ImVec2 centre, char const* text)
    {
        ImVec2 const size = ImGui::CalcTextSize(text);
        float const pad = ui::scaled(3.0f);
        return { ImVec2{ centre.x - size.x / 2.0f - pad, centre.y - size.y / 2.0f },
                 ImVec2{ centre.x + size.x / 2.0f + pad, centre.y + size.y / 2.0f } };
    }

    void tag(ImDrawList* drawing, ImVec2 centre, char const* text, ImU32 fill)
    {
        auto const [min, max] = tag_box(centre, text);
        drawing->AddRectFilled(min, max, fill, ui::scaled(2.0f));
        drawing->AddText(ImVec2{ min.x + ui::scaled(3.0f), min.y }, ui::palette().view, text);
    }

    // Number tag of a channel on the screen's left edge, at the channel's zero.
    ImVec2 channel_tag_centre(Screen const& s, Channel const& c)
    {
        float const half_line = ImGui::GetFontSize() / 2.0f;
        return ImVec2{ s.min.x + ui::scaled(8.0f), std::clamp(s.y(c, 0.0), s.min.y + half_line, s.max.y - half_line) };
    }

    // Index of the channel whose screen tag is under `at`; -1 when none.
    int channel_tag_at(Scope const& scope, Screen const& s, ImVec2 at)
    {
        for (std::size_t i = scope.channels.size(); i-- > 0;)
        {
            Channel const& c = scope.channels[i];
            if (not c.on)
            {
                continue;
            }
            std::string const number = std::to_string(i + 1);
            auto const [min, max] = tag_box(channel_tag_centre(s, c), number.c_str());
            if (at.x >= min.x and at.x <= max.x and at.y >= min.y and at.y <= max.y)
            {
                return int(i);
            }
        }
        return -1;
    }

    char const* channel_close_tip(Channel const& c)
    {
        if (c.probe)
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

    void draw_graticule(ImDrawList* drawing, Screen const& s)
    {
        ui::Palette const& p = ui::palette();
        drawing->AddRectFilled(s.min, s.max, p.view);
        for (int i = 1; i < horizontal_divisions; ++i)
        {
            ImU32 colour = p.panel3;
            if (i == horizontal_divisions / 2)
            {
                colour = p.line;
            }
            float const x = s.x(double(i) / horizontal_divisions);
            drawing->AddLine(ImVec2{ x, s.min.y }, ImVec2{ x, s.max.y }, colour);
        }
        for (int j = 1; j < vertical_divisions; ++j)
        {
            ImU32 colour = p.panel3;
            if (j == vertical_divisions / 2)
            {
                colour = p.line;
            }
            float const y = s.min.y + float(j) * s.division();
            drawing->AddLine(ImVec2{ s.min.x, y }, ImVec2{ s.max.x, y }, colour);
        }
        float const tick = ui::scaled(3.0f);
        float const cx = s.x(0.5);
        float const cy = s.centre();
        for (int k = 1; k < horizontal_divisions * 5; ++k)
        {
            float const x = s.x(double(k) / (horizontal_divisions * 5));
            drawing->AddLine(ImVec2{ x, cy - tick }, ImVec2{ x, cy + tick }, p.line);
        }
        for (int k = 1; k < vertical_divisions * 5; ++k)
        {
            float const y = s.min.y + float(k) * s.height() / float(vertical_divisions * 5);
            drawing->AddLine(ImVec2{ cx - tick, y }, ImVec2{ cx + tick, y }, p.line);
        }
        drawing->AddRect(s.min, s.max, p.line);
    }

    void draw_trace(ImDrawList* drawing, Screen const& s, Window const& shown, Channel const& c, ImU32 colour)
    {
        int const index = shown.data->channel(c.name);
        if (index < 0)
        {
            return;
        }
        int const columns = std::max(1, int(s.width()));
        float const top    = s.min.y - 2.0f;
        float const bottom = s.max.y + 2.0f;
        float const thickness = ui::scaled(1.5f);
        auto const y = [&](float v) { return std::clamp(s.y(c, v), top, bottom); };
        for (auto const& segment : shown.segments)
        {
            std::vector<Column> const cols = envelope(*shown.data, index, segment, shown.span, columns);
            bool   joined = false;
            ImVec2 last{};
            for (int x = 0; x < columns; ++x)
            {
                Column const& col = cols[std::size_t(x)];
                if (not col.any)
                {
                    continue;
                }
                float const px = s.min.x + float(x) + 0.5f;
                if (joined)
                {
                    drawing->AddLine(last, ImVec2{ px, y(col.first) }, colour, thickness);
                }
                if (col.max > col.min)
                {
                    drawing->AddLine(ImVec2{ px, y(col.min) }, ImVec2{ px, y(col.max) }, colour, thickness);
                }
                last   = ImVec2{ px, y(col.last) };
                joined = true;
            }
        }
    }

    void draw_stage_ticks(ImDrawList* drawing, Screen const& s, Window const& shown, std::string const& stage)
    {
        int const bit = shown.data->stage(stage);
        if (bit < 0 or bit >= int(max_trigger_stages))
        {
            return;
        }
        ImU32 const colour = ui::palette().warn;
        float const height = ui::scaled(5.0f);
        for (auto const& segment : shown.segments)
        {
            std::size_t const i0 = shown.data->lower_bound(segment.from);
            std::size_t const i1 = std::max(i0, shown.data->upper_bound(segment.to));
            int previous = -1;
            for (std::size_t i = i0; i < i1; ++i)
            {
                if (((shown.data->fired[i] >> unsigned(bit)) & 1u) == 0)
                {
                    continue;
                }
                float const x = s.x((shown.data->time[i] - segment.origin) / shown.span);
                if (int(x) == previous)
                {
                    continue;
                }
                previous = int(x);
                drawing->AddLine(ImVec2{ x, s.max.y - height }, ImVec2{ x, s.max.y - 1.0f }, colour);
            }
        }
    }

    void draw_markers(ImDrawList* drawing, Screen const& s, Scope const& scope, Window const& shown)
    {
        ui::Palette const& p = ui::palette();
        if (shown.write >= 0.0)
        {
            float const x = s.x(shown.write);
            drawing->AddLine(ImVec2{ x, s.min.y }, ImVec2{ x, s.max.y }, faded(p.ink, 0.6f), ui::scaled(1.5f));
        }

        Trigger const& trigger = scope.capture.trigger();
        if (shown.trigger and not shown.segments.empty())
        {
            double const f = (*shown.trigger - shown.segments.front().origin) / shown.span;
            if (f >= 0.0 and f <= 1.0)
            {
                float const x = s.x(f);
                dashed_line(drawing, ImVec2{ x, s.min.y }, ImVec2{ x, s.max.y }, faded(p.warn, 0.7f));
                tag(drawing, ImVec2{ x, s.min.y + ImGui::GetFontSize() / 2.0f + 1.0f }, "T", p.warn);
            }
        }
        bool const triggering = scope.capture.mode() == Mode::triggered or shown.trigger;
        if (triggering and trigger.source == Source::stage)
        {
            draw_stage_ticks(drawing, s, shown, trigger.name);
        }
        else if (triggering)
        {
            for (std::size_t i = 0; i < scope.channels.size(); ++i)
            {
                Channel const& c = scope.channels[i];
                if (c.name != trigger.name or not c.on)
                {
                    continue;
                }
                float const y = std::clamp(s.y(c, trigger.level), s.min.y, s.max.y);
                float const size = ui::scaled(6.0f);
                drawing->AddTriangleFilled(ImVec2{ s.max.x - size, y }, ImVec2{ s.max.x, y - size },
                                           ImVec2{ s.max.x, y + size }, p.warn);
            }
        }

        float const half_line = ImGui::GetFontSize() / 2.0f;
        for (std::size_t i = 0; i < scope.channels.size(); ++i)
        {
            Channel const& c = scope.channels[i];
            if (not c.on)
            {
                continue;
            }
            std::string const number = std::to_string(i + 1);
            tag(drawing, channel_tag_centre(s, c), number.c_str(), channel_colour(c));
        }

        if (scope.cursors == Cursors::time)
        {
            ImU32 const colour = ui::tone_colours(ui::Tone::warn).text;
            for (std::size_t k = 0; k < 2; ++k)
            {
                float const x = s.x(scope.time_cursors[k]);
                dashed_line(drawing, ImVec2{ x, s.min.y }, ImVec2{ x, s.max.y }, colour);
                std::string const label = std::to_string(k + 1);
                tag(drawing, ImVec2{ x, s.max.y - half_line - 1.0f }, label.c_str(), colour);
            }
        }
        if (scope.cursors == Cursors::level)
        {
            ImU32 const colour = ui::tone_colours(ui::Tone::info).text;
            for (std::size_t k = 0; k < 2; ++k)
            {
                float const y = s.y_divisions(scope.level_cursors[k]);
                dashed_line(drawing, ImVec2{ s.min.x, y }, ImVec2{ s.max.x, y }, colour);
                std::string const label = std::to_string(k + 1);
                tag(drawing, ImVec2{ s.max.x - ui::scaled(20.0f), y }, label.c_str(), colour);
            }
        }
    }

    void draw_messages(ImDrawList* drawing, Screen const& s, Scope const& scope, Window const& shown)
    {
        ui::Palette const& p = ui::palette();
        float const pad = ui::scaled(8.0f);
        char const* centred = nullptr;
        if (scope.channels.empty())
        {
            centred = "No named external output: give an output an external name to probe it";
        }
        else if (shown.view == View::empty)
        {
            centred = "Run the engine to acquire";
        }
        if (centred != nullptr)
        {
            ImVec2 const size = ImGui::CalcTextSize(centred);
            drawing->AddText(ImVec2{ s.x(0.5) - size.x / 2.0f, s.centre() - size.y / 2.0f }, p.muted, centred);
        }
        if (shown.waiting)
        {
            char const* text = "Waiting for trigger...";
            if (scope.capture.single() != Single::idle)
            {
                text = "Single armed: waiting for trigger...";
            }
            drawing->AddText(ImVec2{ s.min.x + ui::scaled(22.0f), s.max.y - ImGui::GetFontSize() - pad },
                             p.warn, text);
        }
        if (shown.view == View::free_run)
        {
            drawing->AddText(ImVec2{ s.min.x + ui::scaled(22.0f), s.min.y + pad }, p.muted,
                             "Auto: no trigger, free running");
        }
    }

    void handle_screen_input(Scope& scope, Screen const& s, bool hovered, bool active, bool clicked,
                             std::string& close)
    {
        ImGuiIO const& io = ImGui::GetIO();
        Capture& capture  = scope.capture;
        if (hovered)
        {
            int const over = channel_tag_at(scope, s, io.MousePos);
            std::string name;
            if (over >= 0)
            {
                Channel const& c = scope.channels[std::size_t(over)];
                name = c.name;
                ImGui::SetTooltip("%d  %s\n%s", over + 1, c.name.c_str(), channel_close_tip(c));
            }
            close = middle_close(scope, name);
        }
        // A middle press on a tag is a close, never a pan.
        if (not scope.middle_press.empty())
        {
            return;
        }
        double const fx = std::clamp(double(io.MousePos.x - s.min.x) / double(s.width()), 0.0, 1.0);
        double const fy = std::clamp(double(s.centre() - io.MousePos.y) / double(s.division()),
                                     -vertical_divisions / 2.0, vertical_divisions / 2.0);

        if (hovered)
        {
            float wheel = io.MouseWheel;
            if (wheel == 0.0f and io.KeyShift)
            {
                wheel = io.MouseWheelH;
            }
            if (wheel != 0.0f)
            {
                int    steps  = 1;
                double factor = 1.25;
                if (wheel > 0.0f)
                {
                    steps  = -1;
                    factor = 0.8;
                }
                if (io.KeyShift)
                {
                    for (auto& c : scope.channels)
                    {
                        if (c.on)
                        {
                            c.scale.per_division = step_125(c.scale.per_division, steps);
                            c.auto_range = false;
                        }
                    }
                }
                else
                {
                    capture.zoom(factor, fx);
                }
            }
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) and not capture.running())
            {
                capture.run();
                scope.dragged_cursor = -1;
                return;
            }
        }

        if (clicked and scope.cursors != Cursors::off)
        {
            scope.dragged_cursor = 0;
            if (scope.cursors == Cursors::time)
            {
                if (std::abs(scope.time_cursors[1] - fx) < std::abs(scope.time_cursors[0] - fx))
                {
                    scope.dragged_cursor = 1;
                }
            }
            else if (std::abs(scope.level_cursors[1] - fy) < std::abs(scope.level_cursors[0] - fy))
            {
                scope.dragged_cursor = 1;
            }
        }
        if (not active)
        {
            scope.dragged_cursor = -1;
            return;
        }
        if (scope.dragged_cursor >= 0 and io.MouseDown[ImGuiMouseButton_Left])
        {
            std::size_t const k = std::size_t(scope.dragged_cursor);
            if (scope.cursors == Cursors::time)
            {
                scope.time_cursors[k] = fx;
            }
            else if (scope.cursors == Cursors::level)
            {
                scope.level_cursors[k] = fy;
            }
            return;
        }
        bool const panning = io.MouseDown[ImGuiMouseButton_Right] or io.MouseDown[ImGuiMouseButton_Middle]
                             or (io.MouseDown[ImGuiMouseButton_Left] and scope.cursors == Cursors::off);
        if (panning and io.MouseDelta.x != 0.0f)
        {
            capture.pan(-double(io.MouseDelta.x) / double(s.width()));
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

    void draw_time_axis(Screen const& s, Window const& shown)
    {
        ImDrawList* drawing = ImGui::GetWindowDrawList();
        float free_from = s.min.x;
        for (int i = 0; i <= horizontal_divisions; i += 2)
        {
            double const f = double(i) / horizontal_divisions;
            std::string const label = axis_label(shown, f);
            ImVec2 const size = ImGui::CalcTextSize(label.c_str());
            float const x = std::clamp(s.x(f) - size.x / 2.0f, s.min.x, s.max.x - size.x);
            if (x < free_from)
            {
                continue;
            }
            free_from = x + size.x + ui::scaled(8.0f);
            drawing->AddText(ImVec2{ x, s.max.y + ui::scaled(2.0f) }, ui::palette().dim, label.c_str());
        }
    }

    void draw_readout(Scope& scope, Window const& shown)
    {
        Channel const* channel = selected_channel(scope);
        int index = -1;
        if (channel != nullptr)
        {
            index = shown.data->channel(channel->name);
        }
        char buf[192];
        if (scope.cursors == Cursors::time)
        {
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
            std::optional<double> delta;
            if (at[0] and at[1])
            {
                delta = *at[1] - *at[0];
            }
            std::snprintf(buf, sizeof(buf), "%s   1: %s   2: %s   \xCE\x94 %s", channel->name.c_str(),
                          format_reading(at[0]).c_str(), format_reading(at[1]).c_str(),
                          format_reading(delta).c_str());
            ImGui::SameLine(0.0f, ui::scaled(18.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, channel_colour(scope.channels[std::size_t(scope.selected)]));
            ImGui::TextUnformatted(buf);
            ImGui::PopStyleColor();
            return;
        }
        if (scope.cursors == Cursors::level and channel != nullptr)
        {
            double v[2];
            for (std::size_t k = 0; k < 2; ++k)
            {
                v[k] = (scope.level_cursors[k] - channel->scale.offset) * channel->scale.per_division;
            }
            std::snprintf(buf, sizeof(buf), "%s   1: %s   2: %s   \xCE\x94 %s", channel->name.c_str(),
                          format_reading(v[0]).c_str(), format_reading(v[1]).c_str(),
                          format_reading(v[1] - v[0]).c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, channel_colour(scope.channels[std::size_t(scope.selected)]));
            ImGui::TextUnformatted(buf);
            ImGui::PopStyleColor();
            return;
        }
        if (scope.capture.running())
        {
            ui::muted("Shift+wheel: vertical scale   \xC2\xB7   Stop or Single to browse the capture");
            return;
        }
        ui::muted("Wheel: zoom time   \xC2\xB7   Shift+wheel: vertical scale   \xC2\xB7   drag: pan   \xC2\xB7   "
                  "double-click: back to live");
    }

    void draw_browse_bar(Scope& scope, Screen const& s)
    {
        ui::ToneColours const& tone = ui::tone_colours(ui::Tone::info);
        char const* text  = "Viewing captured history";
        char const* label = "Back to live";
        ImGuiStyle const& style = ImGui::GetStyle();
        float const pad    = ui::scaled(8.0f);
        ImVec2 const text_size   = ImGui::CalcTextSize(text);
        ImVec2 const button_size = ImGui::CalcTextSize(label);
        float const height = ImGui::GetFrameHeight() + ui::scaled(4.0f);
        float const margin = ui::scaled(24.0f);
        float text_w = text_size.x + pad;
        if (text_size.x + button_size.x + 2.0f * style.FramePadding.x + 3.0f * pad > s.width() - 2.0f * margin)
        {
            text_w = 0.0f;
        }
        float const width = text_w + button_size.x + 2.0f * style.FramePadding.x + 2.0f * pad;
        ImVec2 const min{ std::max(s.min.x + margin, s.max.x - width - margin), s.min.y + pad };
        ImVec2 const max{ min.x + width, min.y + height };
        ImDrawList* drawing = ImGui::GetWindowDrawList();
        drawing->AddRectFilled(min, max, tone.fill, ui::scaled(4.0f));
        drawing->AddRect(min, max, tone.border, ui::scaled(4.0f));
        if (text_w > 0.0f)
        {
            drawing->AddText(ImVec2{ min.x + pad, min.y + (height - text_size.y) / 2.0f }, tone.text, text);
        }
        ImGui::SetCursorScreenPos(ImVec2{ min.x + pad + text_w, min.y + ui::scaled(2.0f) });
        if (ImGui::Button(label))
        {
            scope.capture.run();
        }
        ImGui::SetItemTooltip("Viewing captured history. Double-click the screen also goes back to live.");
    }

    void draw_screen(Scope& scope, Window const& shown, std::string& close)
    {
        float const below = ImGui::GetTextLineHeight() + ui::scaled(4.0f) + ImGui::GetTextLineHeightWithSpacing();
        ImVec2 const at    = ImGui::GetCursorScreenPos();
        ImVec2 const avail = ImGui::GetContentRegionAvail();
        Screen const s{ at, ImVec2{ at.x + avail.x, at.y + std::max(avail.y - below, ui::scaled(60.0f)) } };

        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##screen", ImVec2{ s.width(), s.height() },
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight
                               | ImGuiButtonFlags_MouseButtonMiddle);
        bool const hovered = ImGui::IsItemHovered();
        bool const active  = ImGui::IsItemActive();
        bool const clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        handle_screen_input(scope, s, hovered, active, clicked, close);

        ImDrawList* drawing = ImGui::GetWindowDrawList();
        draw_graticule(drawing, s);
        drawing->PushClipRect(s.min, s.max, true);
        for (std::size_t i = 0; i < scope.channels.size(); ++i)
        {
            if (scope.channels[i].on)
            {
                draw_trace(drawing, s, shown, scope.channels[i], channel_colour(scope.channels[i]));
            }
        }
        draw_markers(drawing, s, scope, shown);
        draw_messages(drawing, s, scope, shown);
        drawing->PopClipRect();

        if (shown.view == View::stopped)
        {
            draw_browse_bar(scope, s);
        }
        draw_time_axis(s, shown);
        ImGui::SetCursorScreenPos(ImVec2{ s.min.x, s.max.y + ImGui::GetTextLineHeight() + ui::scaled(4.0f) });
        draw_readout(scope, shown);
    }

    void draw_measurements(Channel const& c, Window const& shown)
    {
        auto const [t0, t1] = shown.range();
        Measurements const m = measure(*shown.data, shown.data->channel(c.name), t0, t1);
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
            tag(ImGui::GetWindowDrawList(), ImVec2{ at.x + swatch / 2.0f, at.y + swatch / 2.0f }, number.c_str(),
                channel_colour(c));
            ImGui::SameLine(0.0f, ui::scaled(4.0f));
            std::optional<double> latest;
            if (std::optional<float> const v = scope.capture.latest(c.name))
            {
                latest = *v;
            }
            std::string const value = format_reading(latest);
            float const value_w = ImGui::CalcTextSize(value.c_str()).x;
            float const name_w  = std::max(ui::scaled(40.0f),
                                           ImGui::GetContentRegionAvail().x - value_w - ui::scaled(8.0f));
            ImGui::AlignTextToFramePadding();
            if (not c.on)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ui::palette().dim);
            }
            if (ImGui::Selectable(c.name.c_str(), scope.selected == int(i), ImGuiSelectableFlags_None,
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
                over = c.name;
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
        ImGui::PushStyleColor(ImGuiCol_Text, channel_colour(scope.channels[std::size_t(scope.selected)]));
        ImGui::TextUnformatted(selected->name.c_str());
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
        std::vector<std::string> shown_channels;
        for (auto const& c : scope.channels)
        {
            if (c.on)
            {
                shown_channels.push_back(c.name);
            }
        }
        capture.check_source(shown_channels, stages);
        for (auto& entry : capture.take_log())
        {
            log(entry.severity, std::move(entry.text));
        }

        Window const shown = capture.window();
        update_scales(scope, shown);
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
