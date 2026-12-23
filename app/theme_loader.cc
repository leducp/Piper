#include <functional>

#include "piper/app/theme_loader.h"

#include "piper/app/ui.h"

namespace piper::studio
{
    void apply_theme(piper::Theme const& theme,
                     canvas::Style&      canvas_style,
                     ImGuiStyle&         imgui_style,
                     float               scale)
    {
        canvas_style.canvas_bg            = to_imu32(theme.canvas_bg);
        canvas_style.grid_line            = to_imu32(theme.grid_line);
        canvas_style.grid_spacing         = theme.grid_spacing;
        canvas_style.node_default_header  = to_imu32(theme.node_default_header);
        canvas_style.node_default_body    = to_imu32(theme.node_default_body);
        canvas_style.node_rounding        = theme.node_rounding;
        canvas_style.link_thickness       = theme.link_thickness;
        canvas_style.link_bezier_strength = theme.link_bezier_strength;
        canvas_style.link_invalid         = to_imu32(theme.link_invalid);
        ui::apply(theme.ui, scale, imgui_style);
    }

    rgba color_for_type(piper::Theme const& theme, std::string const& data_type)
    {
        auto const it = theme.type_colors.find(data_type);
        if (it != theme.type_colors.end())
        {
            return it->second;
        }
        // Fallback for tags the theme does not name: deterministic
        // pastel from the hashed type name. The index space is much
        // wider than the number of perceptually distinct hues on
        // purpose -- it costs nothing and keeps a handful of custom
        // tags from landing on one another the way a 32-slot space
        // did (int16_t, int32_t and uint8_t all hashed to one slot).
        std::size_t const h = std::hash<std::string>{}(data_type);
        return pastel_from_hue_index(int(h % 4096u));
    }

    rgba color_for_mode(piper::Theme const& theme, std::string const& mode)
    {
        auto const it = theme.mode_colors.find(mode);
        if (it != theme.mode_colors.end())
        {
            return it->second;
        }
        std::size_t const h = std::hash<std::string>{}(mode);
        return pastel_from_hue_index(int(h % 4096u));
    }
}
