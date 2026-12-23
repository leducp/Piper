#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>
#include <implot.h>

#include "piper/app/scope.h"
#include "piper/app/scope_view.h"
#include "piper/app/ui.h"

namespace piper::studio::scope
{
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
}
