#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <stdint.h>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "piper/app/scope.h"
#include "piper/app/scope_view.h"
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

    std::string format_reading(result<double> const& value)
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

    void fit_scales(Scope& scope, Samples const& data, double t0, double t1)
    {
        for (auto& c : scope.channels)
        {
            result<std::size_t> const index = data.channel(c.signal.id);
            if (not index)
            {
                continue;
            }
            Extent const e = extent(data, *index, t0, t1);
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
            result<std::size_t> const index = data.channel(c.signal.id);
            if (not c.on or not index)
            {
                continue;
            }
            Measurements const m = measure(data, *index, newest - 4.0, newest);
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

    char const* channel_close_tip(Channel const& c)
    {
        if (c.signal.probe)
        {
            return "Probe of an output pin. Middle-click here, or click its clip on the wire, to remove it.";
        }
        return "Named external output of the pipeline: a channel as long as it is named. "
               "Uncheck it to hide the trace.";
    }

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

    void draw_measurements(Channel& c, Window const& shown)
    {
        if (refresh(c.measured, shown, 0))
        {
            c.measurements = {};
            if (result<std::size_t> const index = shown.data->channel(c.signal.id))
            {
                auto const [t0, t1] = shown.range();
                c.measurements = measure(*shown.data, *index, t0, t1);
            }
        }
        Measurements const& m = c.measurements;
        std::array<result<double>, 6> values;
        values.fill(not_found());
        if (m.count > 0)
        {
            values[0] = m.min;
            values[1] = m.max;
            values[2] = m.peak_to_peak;
            values[3] = m.mean;
            values[4] = m.rms;
        }
        if (m.frequency)
        {
            values[5] = *m.frequency;
        }
        char const* const names[6] = { "min", "max", "pk-pk", "mean", "RMS", "freq" };
        if (not ImGui::BeginTable("##measurements", 4, ImGuiTableFlags_SizingStretchProp))
        {
            return;
        }
        for (std::size_t i = 0; i < values.size(); ++i)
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
