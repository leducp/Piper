#ifndef PIPER_APP_UI_H
#define PIPER_APP_UI_H

#include <array>
#include <string>
#include <string_view>

#include <imgui.h>

#include "piper/diagnostic.h"
#include "piper/theme.h"

namespace piper::studio::ui
{
    struct ToneColours
    {
        ImU32 text;
        ImU32 border;
        ImU32 fill;
    };

    struct Palette
    {
        ImU32 background;
        ImU32 view;
        ImU32 bar;
        ImU32 panel;
        ImU32 panel2;
        ImU32 panel3;
        ImU32 line;
        ImU32 ink;
        ImU32 muted;
        ImU32 dim;
        ImU32 accent;
        ImU32 accent2;
        ImU32 ok;
        ImU32 warn;
        ImU32 bad;
        ToneColours tone_ok;
        ToneColours tone_warn;
        ToneColours tone_bad;
        ToneColours tone_info;
        ToneColours tone_idle;
        float label_width;
        std::array<ImU32, 8> channels;
    };

    // Sets the palette and the ImGui chrome; sizes are multiplied by scale.
    void apply(piper::UiTheme const& theme, float scale, ImGuiStyle& style);
    Palette const& palette();
    float scaled(float size);

    enum class Tone
    {
        idle,
        ok,
        warn,
        bad,
        info,
    };

    Tone severity_tone(Diagnostic::Severity severity);
    ImU32 tone_colour(Tone tone);
    ToneColours const& tone_colours(Tone tone);

    enum class Look
    {
        plain,
        primary,
        go,
        stop,
        ghost,
    };

    // A non-empty reason greys the control and becomes its tooltip; a greyed control never reports a click.
    bool button(char const* label, Look look = Look::plain, std::string_view reason = {},
                std::string_view tooltip = {}, ImVec2 size = ImVec2{ 0.0f, 0.0f });
    bool small_button(char const* label, Look look = Look::plain, std::string_view reason = {},
                      std::string_view tooltip = {});
    float small_button_width(char const* label);
    // One choice of a group of small buttons.
    bool small_toggle(char const* label, bool selected, std::string_view tooltip, std::string_view reason = {});

    // Pair each begin_greyed with end_greyed: the reason becomes the last item's tooltip.
    void begin_greyed(std::string_view reason);
    void end_greyed(std::string_view reason);
    void reason_tooltip(std::string_view reason);
    // Wrapped text at the mouse, for what is drawn without an item.
    void tooltip(std::string const& text);

    void dot(Tone tone);
    bool pill(char const* text, Tone tone, bool clickable = false);
    // Tone-coloured box with `text` in its middle; font size 0 is the current one.
    void tone_box(ImDrawList* drawing, ImVec2 min, ImVec2 max, char const* text, Tone tone, float font_size = 0.0f);
    // Error and info: a circle; warning: a rounded square.
    void severity_glyph(ImDrawList* drawing, ImVec2 centre, float size, Diagnostic::Severity severity);
    // Text on a filled box centred at `centre`.
    void tag(ImDrawList* drawing, ImVec2 centre, char const* text, ImU32 fill);
    // ColorEdit4 on a graph colour; true when it changed.
    bool colour_edit(char const* label, rgba& colour, ImGuiColorEditFlags flags = 0);
    void muted(char const* text);
    void note(char const* text);
    void section(char const* title, char const* aside = nullptr);
    // Label in a fixed column; the next item fills the rest of the line.
    void row(char const* label);
}

#endif
