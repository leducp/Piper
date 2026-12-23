#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <limits>
#include <stdint.h>
#include <string>
#include <string_view>
#include <type_traits>

#include <imgui.h>

#include "piper/app/external_io.h"
#include "piper/app/live_timeline.h"
#include "piper/app/main_window.h"
#include "piper/app/rate_view.h"
#include "piper/app/scalar_type.h"
#include "piper/app/ui.h"
#include "piper/app/workspace.h"

namespace piper::studio
{
    template<typename T>
    ImGuiDataType imgui_data_type()
    {
        if      constexpr (std::is_same_v<T, float>)    { return ImGuiDataType_Float;  }
        else if constexpr (std::is_same_v<T, double>)   { return ImGuiDataType_Double; }
        else if constexpr (std::is_same_v<T, int8_t>)   { return ImGuiDataType_S8;     }
        else if constexpr (std::is_same_v<T, int16_t>)  { return ImGuiDataType_S16;    }
        else if constexpr (std::is_same_v<T, int32_t>)  { return ImGuiDataType_S32;    }
        else if constexpr (std::is_same_v<T, int64_t>)  { return ImGuiDataType_S64;    }
        else if constexpr (std::is_same_v<T, uint8_t>)  { return ImGuiDataType_U8;     }
        else if constexpr (std::is_same_v<T, uint16_t>) { return ImGuiDataType_U16;    }
        else if constexpr (std::is_same_v<T, uint32_t>) { return ImGuiDataType_U32;    }
        else if constexpr (std::is_same_v<T, uint64_t>) { return ImGuiDataType_U64;    }
        else
        {
            static_assert(sizeof(T) == 0, "imgui_data_type<T>: unsupported T");
        }
    }

    template<typename T>
    void live_value_store(LiveInputValue& v, T value)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            v.as_double = static_cast<double>(value);
        }
        else if constexpr (std::is_signed_v<T>)
        {
            v.as_signed = static_cast<int64_t>(value);
        }
        else
        {
            v.as_unsigned = static_cast<uint64_t>(value);
        }
    }

    // Slider bound off a min/max Member string. Parses in the widest
    // representation for T's signedness class, then saturates, so a
    // bound outside T's range clamps instead of wrapping.
    template<typename T>
    T parse_bound(char const* text, T fallback)
    {
        try
        {
            LiveInputValue v;
            if constexpr (std::is_floating_point_v<T>)
            {
                v.as_double = std::stod(text);
            }
            else if constexpr (std::is_signed_v<T>)
            {
                v.as_signed = std::stoll(text);
            }
            else
            {
                std::string_view const s{text};
                std::size_t const first = s.find_first_not_of(" \t");
                if (first != std::string_view::npos and s[first] == '-')
                {
                    return T{0};
                }
                v.as_unsigned = std::stoull(text);
            }
            return live_value_as<T>(v);
        }
        catch (std::exception const&)
        {
            return fallback;
        }
    }

    double to_seconds(nanoseconds t)
    {
        return std::chrono::duration<double>(t).count();
    }

    void MainWindow::draw_live_inputs(Document& doc)
    {
        if (doc.engine_running)
        {
            char const* state = "running";
            if (doc.live_timeline.paused())
            {
                state = "paused";
            }
            ImGui::TextDisabled("%s -- t = %.3f s", state, to_seconds(doc.live_timeline.time()));
        }
        else if (doc.scope.capture.history().empty())
        {
            ui::note("Click Run on the toolbar to start the engine. This panel "
                     "drives every named external input; the scope shows every "
                     "named external output and every wire you probe.");
            return;
        }
        else
        {
            ImGui::TextDisabled("stopped -- the scope keeps the last run");
        }

        // Use a bounded slider when matching min/max members exist;
        // otherwise use an unbounded drag field.
        ImGui::Separator();
        bool any_input = false;
        for_each_external(doc.graph, AttributeSpec::Role::ExternalInput,
                          [&](Node const& n, piper::Attribute const& ext)
        {
            std::string const& ext_name = ext.value;
            LiveInputValue& stored = doc.live_input[ext_name];
            bool const drawn = with_scalar_type(ext.data_type, [&]<typename T>()
            {
                auto const bound = [&](std::string_view name) -> piper::Attribute const*
                {
                    piper::Attribute const* b = n.find_attr(name);
                    if (b == nullptr or b->role != AttributeSpec::Role::Member
                        or b->data_type != ext.data_type)
                    {
                        return nullptr;
                    }
                    return b;
                };
                piper::Attribute const* min_attr = bound("min");
                piper::Attribute const* max_attr = bound("max");

                char const* fmt = "%d";
                if constexpr (std::is_floating_point_v<T>)  { fmt = "%.4f";     }
                else if constexpr (std::is_unsigned_v<T>)   { fmt = "%llu";     }
                else if constexpr (sizeof(T) == 8)          { fmt = "%lld";     }

                T val = live_value_as<T>(stored);
                ImGui::PushID(int(n.id));
                ImGui::PushID(ext.name.c_str());
                ImGui::SetNextItemWidth(-ImGui::CalcTextSize(ext_name.c_str()).x
                                        - ImGui::GetStyle().ItemInnerSpacing.x);
                if (min_attr != nullptr and max_attr != nullptr)
                {
                    T lo = parse_bound<T>(min_attr->value.c_str(),
                                          std::numeric_limits<T>::lowest());
                    T hi = parse_bound<T>(max_attr->value.c_str(),
                                          std::numeric_limits<T>::max());
                    if (hi <= lo)
                    {
                        hi = lo;
                    }
                    if (val < lo) { val = lo; }
                    if (val > hi) { val = hi; }
                    // Ctrl+click the slider for direct numeric entry.
                    ImGui::SliderScalar(ext_name.c_str(), imgui_data_type<T>(),
                                        &val, &lo, &hi, fmt,
                                        ImGuiSliderFlags_AlwaysClamp);
                }
                else
                {
                    float speed = 1.0f;
                    if constexpr (std::is_floating_point_v<T>)
                    {
                        speed = 0.01f;
                    }
                    ImGui::DragScalar(ext_name.c_str(), imgui_data_type<T>(),
                                      &val, speed, nullptr, nullptr, fmt);
                }
                ImGui::PopID();
                ImGui::PopID();
                live_value_store<T>(stored, val);
            });
            if (drawn)
            {
                any_input = true;
            }
        });
        if (not any_input)
        {
            ImGui::TextDisabled("(no named external inputs in the graph)");
        }
    }

    void MainWindow::draw_stage_timing(Document& doc)
    {
        LiveTimeline& timeline = doc.live_timeline;
        double const tick_s = to_seconds(timeline.tick_period());

        ui::row("base tick");
        float period_ms = static_cast<float>(tick_s * 1000.0);
        ImGui::SetNextItemWidth(90.0f * dpi_scale_);
        if (ImGui::DragFloat("##base_tick", &period_ms, 0.01f, float(to_seconds(LiveTimeline::min_tick) * 1000.0),
                             float(to_seconds(LiveTimeline::max_tick) * 1000.0), "%.2f ms",
                             ImGuiSliderFlags_AlwaysClamp))
        {
            timeline.set_tick_period(
                nanoseconds{ std::llround(static_cast<double>(period_ms) * 1.0e6) }, wall_now());
            doc.lint_dirty = true;
        }
        bool edited = ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetItemTooltip("Base tick of the live run, paced on the wall clock.\n"
                              "Step::now() advances by one base tick per tick; the dt\n"
                              "member of time-stepped nodes is not tied to it.");
        ImGui::SameLine();
        ui::muted(format_rate(1.0 / tick_s).c_str());

        int index = 0;
        for (auto const& stage : doc.graph.stages())
        {
            ++index;
            ImGui::PushID(stage.name.c_str());
            StageTiming timing = timeline.timing(stage.name);

            ImGui::Spacing();
            ImGui::Separator();
            ui::muted(std::to_string(index).c_str());
            ImGui::SameLine();
            ImVec2 const p  = ImGui::GetCursorScreenPos();
            float  const sz = ImGui::GetTextLineHeight() * 0.7f;
            float  const dy = (ImGui::GetTextLineHeight() - sz) * 0.5f;
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2{ p.x, p.y + dy }, ImVec2{ p.x + sz, p.y + dy + sz },
                IM_COL32(stage.color.r(), stage.color.g(), stage.color.b(), 0xFF), 2.0f);
            ImGui::Dummy(ImVec2{ sz, ImGui::GetTextLineHeight() });
            ImGui::SameLine();
            ImGui::TextUnformatted(stage.name.c_str());

            float const field_w = 56.0f * dpi_scale_;
            bool changed = false;
            ui::row("every");
            ImGui::SetNextItemWidth(field_w);
            changed |= ImGui::InputInt("##every", &timing.period, 0, 0);
            edited |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetItemTooltip("Base ticks between two runs");
            ImGui::SameLine();
            ui::muted("+/-");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(field_w);
            changed |= ImGui::InputInt("##jitter", &timing.jitter, 0, 0);
            edited |= ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SetItemTooltip("Each run is drawn within this many base ticks of its nominal time");
            if (changed)
            {
                timeline.set_timing(stage.name, timing);
                timing = timeline.timing(stage.name);
                doc.lint_dirty = true;
            }

            double const period_s = tick_s * timing.period;
            char rate[96];
            if (timing.jitter > 0)
            {
                std::snprintf(rate, sizeof(rate), "%s (every %.4g ms +/- %.4g ms)",
                              format_rate(1.0 / period_s).c_str(), period_s * 1000.0,
                              tick_s * timing.jitter * 1000.0);
            }
            else
            {
                std::snprintf(rate, sizeof(rate), "%s (every %.4g ms)",
                              format_rate(1.0 / period_s).c_str(), period_s * 1000.0);
            }
            ui::row("rate");
            ImGui::TextUnformatted(rate);
            ImGui::PopID();
        }
        if (doc.graph.stages().empty())
        {
            ui::muted("(no stages)");
        }
        if (edited)
        {
            save_timing(doc);
        }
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
}
