#include <functional>
#include <unordered_map>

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
        canvas_style.node_rounding        = theme.node_rounding;
        canvas_style.link_thickness       = theme.link_thickness;
        canvas_style.link_bezier_strength = theme.link_bezier_strength;
        canvas_style.link_invalid         = to_imu32(theme.link_invalid);
        ui::apply(theme.ui, scale, imgui_style);
    }

    rgba named_or_pastel(std::unordered_map<std::string, rgba> const& colors, std::string const& name)
    {
        auto const it = colors.find(name);
        if (it != colors.end())
        {
            return it->second;
        }
        // Fallback for tags the theme does not name: deterministic
        // pastel from the hashed type name. The index space is much
        // wider than the number of perceptually distinct hues on
        // purpose -- it costs nothing and keeps a handful of custom
        // tags from landing on one another the way a 32-slot space
        // did (int16_t, int32_t and uint8_t all hashed to one slot).
        std::size_t const h = std::hash<std::string>{}(name);
        return pastel_from_hue_index(int(h % 4096u));
    }

    rgba color_for_type(piper::Theme const& theme, std::string const& data_type)
    {
        return named_or_pastel(theme.type_colors, data_type);
    }

    rgba color_for_mode(piper::Theme const& theme, std::string const& mode)
    {
        return named_or_pastel(theme.mode_colors, mode);
    }

    ImU32 to_imu32(rgba c)
    {
        return IM_COL32(c.r(), c.g(), c.b(), c.a());
    }
}
