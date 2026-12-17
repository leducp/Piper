#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "piper/theme.h"

#include "diagnostic_helpers.h"
#include "piper/rgba_io.h"

namespace piper
{
    using nlohmann::json;
    constexpr int theme_format_version = 3;
    constexpr int theme_oldest_version = 2;

    void parse_color_field(json const& obj,
                           char const* key,
                           rgba& out,
                           std::vector<Diagnostic>& diags)
    {
        auto it = obj.find(key);
        if (it == obj.end())
        {
            return;
        }
        if (not it->is_string())
        {
            diags.push_back(schema_error(
                std::string("expected string color for '") + key + "'"));
            return;
        }
        auto parsed = parse_rgba(it->get<std::string>());
        if (parsed.has_value())
        {
            out = *parsed;
        }
        else
        {
            diags.push_back(schema_error(
                std::string("malformed color for '") + key + "'"));
        }
    }

    void require_object(json const& doc,
                        char const* section,
                        std::vector<Diagnostic>& diags)
    {
        auto it = doc.find(section);
        if (it != doc.end() and not it->is_object())
        {
            diags.push_back(schema_error(
                std::string("'") + section + "' must be an object"));
        }
    }

    void parse_color_map(json const& obj,
                         std::unordered_map<std::string, rgba>& out,
                         std::string const& kind_label,
                         std::vector<Diagnostic>& diags)
    {
        for (auto const& [key, value] : obj.items())
        {
            if (not value.is_string())
            {
                continue;
            }
            auto parsed = parse_rgba(value.get<std::string>());
            if (parsed.has_value())
            {
                out[key] = *parsed;
            }
            else
            {
                diags.push_back(schema_error(
                    "malformed color for " + kind_label + " '" + key + "'"));
            }
        }
    }

    struct MetricRange
    {
        float min;
        float max;
    };

    bool metric_in_range(float value, MetricRange range)
    {
        return std::isfinite(value) and value >= range.min and value <= range.max;
    }

    Diagnostic out_of_range_error(char const* key, MetricRange range)
    {
        std::ostringstream text;
        text << "'" << key << "' must be between " << range.min << " and " << range.max
             << "; kept the default";
        return schema_error(text.str());
    }

    void parse_number_field(json const& obj,
                            char const* key,
                            MetricRange range,
                            float& out,
                            std::vector<Diagnostic>& diags)
    {
        auto it = obj.find(key);
        if (it == obj.end())
        {
            return;
        }
        if (not it->is_number())
        {
            diags.push_back(schema_error(std::string("expected number for '") + key + "'"));
            return;
        }
        float const value = it->get<float>();
        if (not metric_in_range(value, range))
        {
            diags.push_back(out_of_range_error(key, range));
            return;
        }
        out = value;
    }

    void parse_pair_field(json const& obj,
                          char const* key,
                          MetricRange range,
                          std::array<float, 2>& out,
                          std::vector<Diagnostic>& diags)
    {
        auto it = obj.find(key);
        if (it == obj.end())
        {
            return;
        }
        if (not it->is_array() or it->size() != 2 or not (*it)[0].is_number() or not (*it)[1].is_number())
        {
            diags.push_back(schema_error(std::string("expected [x, y] numbers for '") + key + "'"));
            return;
        }
        std::array<float, 2> const value{ (*it)[0].get<float>(), (*it)[1].get<float>() };
        if (not metric_in_range(value[0], range) or not metric_in_range(value[1], range))
        {
            diags.push_back(out_of_range_error(key, range));
            return;
        }
        out = value;
    }

    void reject_unknown_keys(json const& obj,
                             std::initializer_list<std::string_view> known,
                             std::string const& section,
                             std::vector<Diagnostic>& diags)
    {
        for (auto const& [key, value] : obj.items())
        {
            if (std::find(known.begin(), known.end(), key) == known.end())
            {
                diags.push_back(schema_error("unknown key '" + key + "' in '" + section + "'"));
            }
        }
    }

    void parse_ui(json const& ui, UiTheme& out, std::vector<Diagnostic>& diags)
    {
        reject_unknown_keys(ui, { "colors", "tones", "channels", "metrics" }, "ui", diags);

        if (auto colors_it = ui.find("colors"); colors_it != ui.end())
        {
            if (not colors_it->is_object())
            {
                diags.push_back(schema_error("'ui.colors' must be an object"));
            }
            else
            {
                std::pair<char const*, rgba*> const colors[] = {
                    { "background", &out.background },
                    { "view",       &out.view },
                    { "bar",        &out.bar },
                    { "panel",      &out.panel },
                    { "panel2",     &out.panel2 },
                    { "panel3",     &out.panel3 },
                    { "line",       &out.line },
                    { "ink",        &out.ink },
                    { "muted",      &out.muted },
                    { "dim",        &out.dim },
                    { "accent",     &out.accent },
                    { "accent2",    &out.accent2 },
                    { "ok",         &out.ok },
                    { "warn",       &out.warn },
                    { "bad",        &out.bad },
                };
                for (auto const& [key, value] : colors_it->items())
                {
                    rgba* target = nullptr;
                    for (auto const& [name, slot] : colors)
                    {
                        if (key == name)
                        {
                            target = slot;
                        }
                    }
                    if (target == nullptr)
                    {
                        diags.push_back(schema_error("unknown key '" + key + "' in 'ui.colors'"));
                        continue;
                    }
                    parse_color_field(*colors_it, key.c_str(), *target, diags);
                }
            }
        }

        if (auto tones_it = ui.find("tones"); tones_it != ui.end())
        {
            if (not tones_it->is_object())
            {
                diags.push_back(schema_error("'ui.tones' must be an object"));
            }
            else
            {
                std::pair<char const*, ToneColors*> const tones[] = {
                    { "ok",   &out.tone_ok },
                    { "warn", &out.tone_warn },
                    { "bad",  &out.tone_bad },
                    { "info", &out.tone_info },
                    { "idle", &out.tone_idle },
                };
                for (auto const& [key, value] : tones_it->items())
                {
                    ToneColors* target = nullptr;
                    for (auto const& [name, slot] : tones)
                    {
                        if (key == name)
                        {
                            target = slot;
                        }
                    }
                    if (target == nullptr)
                    {
                        diags.push_back(schema_error("unknown key '" + key + "' in 'ui.tones'"));
                        continue;
                    }
                    if (not value.is_object())
                    {
                        diags.push_back(schema_error("'ui.tones." + key + "' must be an object"));
                        continue;
                    }
                    reject_unknown_keys(value, { "text", "border", "fill" }, "ui.tones." + key, diags);
                    parse_color_field(value, "text",   target->text,   diags);
                    parse_color_field(value, "border", target->border, diags);
                    parse_color_field(value, "fill",   target->fill,   diags);
                }
            }
        }

        if (auto channels_it = ui.find("channels"); channels_it != ui.end())
        {
            if (not channels_it->is_array() or channels_it->size() > out.channels.size())
            {
                diags.push_back(schema_error("'ui.channels' must be an array of at most "
                                             + std::to_string(out.channels.size()) + " colors"));
            }
            else
            {
                for (std::size_t i = 0; i < channels_it->size(); ++i)
                {
                    json const& value = (*channels_it)[i];
                    std::optional<rgba> parsed;
                    if (value.is_string())
                    {
                        parsed = parse_rgba(value.get<std::string>());
                    }
                    if (not parsed.has_value())
                    {
                        diags.push_back(schema_error("malformed color in 'ui.channels' at " + std::to_string(i)));
                        continue;
                    }
                    out.channels[i] = *parsed;
                }
            }
        }

        if (auto metrics_it = ui.find("metrics"); metrics_it != ui.end())
        {
            if (not metrics_it->is_object())
            {
                diags.push_back(schema_error("'ui.metrics' must be an object"));
                return;
            }
            json const& m = *metrics_it;
            reject_unknown_keys(m, { "window_rounding", "popup_rounding", "frame_rounding", "grab_rounding",
                                     "tab_rounding", "window_padding", "frame_padding", "item_spacing",
                                     "scrollbar_size", "border_size", "disabled_alpha", "label_width" },
                                "ui.metrics", diags);
            MetricRange const rounding{ 0.0f, 32.0f };
            MetricRange const spacing{ 0.0f, 64.0f };
            parse_number_field(m, "window_rounding", rounding,           out.window_rounding, diags);
            parse_number_field(m, "popup_rounding",  rounding,           out.popup_rounding,  diags);
            parse_number_field(m, "frame_rounding",  rounding,           out.frame_rounding,  diags);
            parse_number_field(m, "grab_rounding",   rounding,           out.grab_rounding,   diags);
            parse_number_field(m, "tab_rounding",    rounding,           out.tab_rounding,    diags);
            parse_pair_field(m,   "window_padding",  spacing,            out.window_padding,  diags);
            parse_pair_field(m,   "frame_padding",   spacing,            out.frame_padding,   diags);
            parse_pair_field(m,   "item_spacing",    spacing,            out.item_spacing,    diags);
            parse_number_field(m, "scrollbar_size",  { 1.0f, 64.0f },    out.scrollbar_size,  diags);
            parse_number_field(m, "border_size",     { 0.0f, 4.0f },     out.border_size,     diags);
            parse_number_field(m, "disabled_alpha",  { 0.0f, 1.0f },     out.disabled_alpha,  diags);
            parse_number_field(m, "label_width",     { 16.0f, 1024.0f }, out.label_width,     diags);
        }
    }

    ThemeLoadResult load_theme_from_string(std::string_view text)
    {
        json doc;
        try
        {
            doc = json::parse(text);
        }
        catch (json::parse_error const& e)
        {
            throw std::runtime_error(std::string("malformed theme JSON: ") + e.what());
        }

        int version = doc.value("version", 0);
        if (version < theme_oldest_version or version > theme_format_version)
        {
            throw std::runtime_error(
                "unsupported theme version " + std::to_string(version)
                + " (expected " + std::to_string(theme_oldest_version)
                + " to " + std::to_string(theme_format_version) + ")");
        }

        ThemeLoadResult result;
        Theme& t = result.theme;

        // Built-in mode colors: present even when the JSON omits them.
        // JSON values for the same modes override these.
        t.mode_colors["enable"]  = rgba::from_components(0xFF, 0xFF, 0xFF, 0xFF);
        t.mode_colors["disable"] = rgba::from_components(0x66, 0x66, 0x66, 0xFF);

        for (char const* section : { "canvas", "node", "link", "types", "modes" })
        {
            require_object(doc, section, result.diagnostics);
        }

        if (auto canvas_it = doc.find("canvas"); canvas_it != doc.end() and canvas_it->is_object())
        {
            parse_color_field(*canvas_it, "bg", t.canvas_bg, result.diagnostics);
            if (auto grid_it = canvas_it->find("grid"); grid_it != canvas_it->end() and grid_it->is_object())
            {
                parse_color_field(*grid_it, "color", t.grid_line, result.diagnostics);
                t.grid_spacing = grid_it->value("spacing", t.grid_spacing);
            }
        }

        if (auto node_it = doc.find("node"); node_it != doc.end() and node_it->is_object())
        {
            parse_color_field(*node_it, "header_default", t.node_default_header, result.diagnostics);
            parse_color_field(*node_it, "body_default",   t.node_default_body,   result.diagnostics);
            t.node_rounding            = node_it->value("rounding",            t.node_rounding);
            t.node_body_alpha_disabled = node_it->value("body_alpha_disabled", t.node_body_alpha_disabled);
            t.node_body_alpha_idle     = node_it->value("body_alpha_idle",     t.node_body_alpha_idle);
            t.pin_alpha_inactive       = node_it->value("pin_alpha_inactive",  t.pin_alpha_inactive);
        }

        if (auto link_it = doc.find("link"); link_it != doc.end() and link_it->is_object())
        {
            t.link_thickness       = link_it->value("thickness",       t.link_thickness);
            t.link_bezier_strength = link_it->value("bezier_strength", t.link_bezier_strength);
            parse_color_field(*link_it, "invalid", t.link_invalid, result.diagnostics);
        }

        if (auto font_it = doc.find("font"); font_it != doc.end() and font_it->is_object())
        {
            t.font_path = font_it->value("path", t.font_path);
            t.font_size = font_it->value("size", t.font_size);
        }

        if (auto types_it = doc.find("types"); types_it != doc.end() and types_it->is_object())
        {
            parse_color_map(*types_it, t.type_colors, "type", result.diagnostics);
        }

        if (auto modes_it = doc.find("modes"); modes_it != doc.end() and modes_it->is_object())
        {
            parse_color_map(*modes_it, t.mode_colors, "mode", result.diagnostics);
        }

        if (auto ui_it = doc.find("ui"); ui_it != doc.end())
        {
            if (version < 3)
            {
                result.diagnostics.push_back(schema_error("'ui' needs theme version 3; ignored"));
            }
            else if (not ui_it->is_object())
            {
                result.diagnostics.push_back(schema_error("'ui' must be an object"));
            }
            else
            {
                parse_ui(*ui_it, t.ui, result.diagnostics);
            }
        }

        return result;
    }

    ThemeLoadResult load_theme(std::string_view path)
    {
        std::ifstream in{std::string(path)};
        if (not in.is_open())
        {
            throw std::runtime_error("cannot open theme: " + std::string(path));
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        return load_theme_from_string(buf.str());
    }
}
