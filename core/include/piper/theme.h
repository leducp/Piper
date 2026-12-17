#ifndef PIPER_THEME_H
#define PIPER_THEME_H

#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "piper/color.h"
#include "piper/diagnostic.h"

namespace piper
{
    struct ToneColors
    {
        rgba text;
        rgba border;
        rgba fill;
    };

    // Studio chrome: palette, tones and ImGui metrics. Sizes are in unscaled pixels.
    struct UiTheme
    {
        rgba background{ rgba::from_components(0x0D, 0x0F, 0x12, 0xFF) };
        rgba view{       rgba::from_components(0x0B, 0x0C, 0x0E, 0xFF) };
        rgba bar{        rgba::from_components(0x12, 0x14, 0x17, 0xFF) };
        rgba panel{      rgba::from_components(0x16, 0x19, 0x1D, 0xFF) };
        rgba panel2{     rgba::from_components(0x1C, 0x20, 0x24, 0xFF) };
        rgba panel3{     rgba::from_components(0x25, 0x2A, 0x30, 0xFF) };
        rgba line{       rgba::from_components(0x2F, 0x35, 0x3C, 0xFF) };
        rgba ink{        rgba::from_components(0xE8, 0xEA, 0xED, 0xFF) };
        rgba muted{      rgba::from_components(0xA3, 0xAB, 0xB6, 0xFF) };
        rgba dim{        rgba::from_components(0x6F, 0x77, 0x81, 0xFF) };
        rgba accent{     rgba::from_components(0x5A, 0xA2, 0xFF, 0xFF) };
        rgba accent2{    rgba::from_components(0x2C, 0x6B, 0xD0, 0xFF) };
        rgba ok{         rgba::from_components(0x4C, 0xC3, 0x8A, 0xFF) };
        rgba warn{       rgba::from_components(0xF2, 0xA9, 0x3B, 0xFF) };
        rgba bad{        rgba::from_components(0xFF, 0x6F, 0x61, 0xFF) };

        ToneColors tone_ok{   rgba::from_components(0x9F, 0xE3, 0xC0, 0xFF),
                              rgba::from_components(0x28, 0x5A, 0x40, 0xFF),
                              rgba::from_components(0x15, 0x29, 0x1F, 0xFF) };
        ToneColors tone_warn{ rgba::from_components(0xF3, 0xD3, 0x9B, 0xFF),
                              rgba::from_components(0x6B, 0x4B, 0x17, 0xFF),
                              rgba::from_components(0x2A, 0x24, 0x17, 0xFF) };
        ToneColors tone_bad{  rgba::from_components(0xFF, 0xB4, 0xAC, 0xFF),
                              rgba::from_components(0x6D, 0x2A, 0x24, 0xFF),
                              rgba::from_components(0x2E, 0x15, 0x12, 0xFF) };
        ToneColors tone_info{ rgba::from_components(0xBC, 0xD7, 0xFB, 0xFF),
                              rgba::from_components(0x24, 0x46, 0x6E, 0xFF),
                              rgba::from_components(0x16, 0x26, 0x3A, 0xFF) };
        ToneColors tone_idle{ rgba::from_components(0xE8, 0xEA, 0xED, 0xFF),
                              rgba::from_components(0x2F, 0x35, 0x3C, 0xFF),
                              rgba::from_components(0x12, 0x14, 0x17, 0xE1) };

        // Scope channels, in channel order; the palette repeats past the last one.
        std::array<rgba, 8> channels{
            rgba::from_components(0x9C, 0xE6, 0x55, 0xFF),
            rgba::from_components(0xFF, 0xCC, 0x40, 0xFF),
            rgba::from_components(0x66, 0xCC, 0xFF, 0xFF),
            rgba::from_components(0xFF, 0x80, 0x80, 0xFF),
            rgba::from_components(0xC0, 0x9C, 0xFF, 0xFF),
            rgba::from_components(0xFF, 0xB0, 0x60, 0xFF),
            rgba::from_components(0x5E, 0xE0, 0xC0, 0xFF),
            rgba::from_components(0xF0, 0x8C, 0xD8, 0xFF),
        };

        float                window_rounding{8.0f};
        float                popup_rounding{6.0f};
        float                frame_rounding{5.0f};
        float                grab_rounding{4.0f};
        float                tab_rounding{6.0f};
        std::array<float, 2> window_padding{ 14.0f, 12.0f };
        std::array<float, 2> frame_padding{ 8.0f, 4.0f };
        std::array<float, 2> item_spacing{ 8.0f, 6.0f };
        float                scrollbar_size{12.0f};
        float                border_size{1.0f};
        float                disabled_alpha{0.42f};
        float                label_width{112.0f};
    };

    struct Theme
    {
        // Canvas
        rgba  canvas_bg{ rgba::from_components(0x0B, 0x0C, 0x0E, 0xFF) };
        rgba  grid_line{ rgba::from_components(0x1A, 0x1D, 0x21, 0xFF) };
        float grid_spacing{30.0f};

        // Nodes
        rgba  node_default_header{ rgba::from_components(0x2F, 0x35, 0x3C, 0xFF) };
        rgba  node_default_body{   rgba::from_components(0x1C, 0x20, 0x24, 0xFF) };
        float node_rounding{5.0f};
        float node_body_alpha_disabled{0.35f};
        float node_body_alpha_idle{0.5f};
        float pin_alpha_inactive{0.25f};

        // Links
        float link_thickness{2.0f};
        float link_bezier_strength{50.0f};
        rgba  link_invalid{ rgba::from_components(0xFF, 0x6F, 0x61, 0xFF) };

        // Empty path = ImGui's built-in default font.
        std::string font_path;
        float       font_size{16.0f};

        // Per-data-type pin/link colors keyed by AttributeSpec::data_type.
        std::unordered_map<std::string, rgba> type_colors;

        // Colors keyed by node mode (Profile::per_node).
        // Built-ins ("enable", "disable") are pre-populated by load_theme;
        // host applications may add custom modes at runtime.
        std::unordered_map<std::string, rgba> mode_colors;

        UiTheme ui;
    };

    struct ThemeLoadResult
    {
        Theme                   theme;
        std::vector<Diagnostic> diagnostics;
    };

    // Accepts versions 2 and 3; the "ui" section needs version 3.
    // Throws std::runtime_error on read errors, malformed JSON, or
    // unsupported version. Schema-level issues are diagnostics.
    ThemeLoadResult load_theme(std::string_view path);

    // Throws std::runtime_error on malformed JSON or unsupported
    // version. Schema-level issues are diagnostics.
    ThemeLoadResult load_theme_from_string(std::string_view json);
}

#endif
