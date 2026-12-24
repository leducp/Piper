#include <cfloat>
#include <cstring>
#include <utility>

#include "piper/app/ui.h"

#include "piper/app/theme_loader.h"

namespace piper::studio::ui
{
    ImVec4 vec(ImU32 colour)
    {
        return ImGui::ColorConvertU32ToFloat4(colour);
    }

    ToneColours tone_of(piper::ToneColors const& tone)
    {
        return { to_imu32(tone.text), to_imu32(tone.border), to_imu32(tone.fill) };
    }

    Palette palette_{};
    float   scale_{1.0f};

    void apply(piper::UiTheme const& theme, float scale, ImGuiStyle& style)
    {
        scale_   = scale;
        palette_ = Palette{
            to_imu32(theme.background), to_imu32(theme.view), to_imu32(theme.bar),
            to_imu32(theme.panel), to_imu32(theme.panel2), to_imu32(theme.panel3), to_imu32(theme.line),
            to_imu32(theme.ink), to_imu32(theme.muted), to_imu32(theme.dim),
            to_imu32(theme.accent), to_imu32(theme.accent2),
            to_imu32(theme.ok), to_imu32(theme.warn), to_imu32(theme.bad),
            tone_of(theme.tone_ok), tone_of(theme.tone_warn), tone_of(theme.tone_bad),
            tone_of(theme.tone_info), tone_of(theme.tone_idle),
            theme.label_width,
            {},
        };
        for (std::size_t i = 0; i < palette_.channels.size(); ++i)
        {
            palette_.channels[i] = to_imu32(theme.channels[i]);
        }
        Palette const& p = palette_;

        style.WindowRounding    = scaled(theme.window_rounding);
        style.ChildRounding     = 0.0f;
        style.PopupRounding     = scaled(theme.popup_rounding);
        style.FrameRounding     = scaled(theme.frame_rounding);
        style.GrabRounding      = scaled(theme.grab_rounding);
        style.TabRounding       = scaled(theme.tab_rounding);
        style.WindowPadding     = ImVec2{ scaled(theme.window_padding[0]), scaled(theme.window_padding[1]) };
        style.FramePadding      = ImVec2{ scaled(theme.frame_padding[0]), scaled(theme.frame_padding[1]) };
        style.ItemSpacing       = ImVec2{ scaled(theme.item_spacing[0]), scaled(theme.item_spacing[1]) };
        style.ScrollbarSize     = scaled(theme.scrollbar_size);
        style.DisabledAlpha     = theme.disabled_alpha;
        style.WindowBorderSize  = theme.border_size;
        style.ChildBorderSize   = theme.border_size;
        style.PopupBorderSize   = theme.border_size;

        ImVec4* c = style.Colors;
        c[ImGuiCol_Text]                 = vec(p.ink);
        c[ImGuiCol_TextDisabled]         = vec(p.dim);
        c[ImGuiCol_WindowBg]             = vec(p.panel);
        c[ImGuiCol_ChildBg]              = vec(IM_COL32(0, 0, 0, 0));
        c[ImGuiCol_PopupBg]              = vec(p.panel2);
        c[ImGuiCol_Border]               = vec(p.line);
        c[ImGuiCol_FrameBg]              = vec(p.panel2);
        c[ImGuiCol_FrameBgHovered]       = vec(p.panel3);
        c[ImGuiCol_FrameBgActive]        = vec(p.panel3);
        c[ImGuiCol_TitleBg]              = vec(p.bar);
        c[ImGuiCol_TitleBgActive]        = vec(p.bar);
        c[ImGuiCol_MenuBarBg]            = vec(p.bar);
        c[ImGuiCol_ScrollbarBg]          = vec(IM_COL32(0, 0, 0, 0));
        c[ImGuiCol_ScrollbarGrab]        = vec(p.panel3);
        c[ImGuiCol_ScrollbarGrabHovered] = vec(p.line);
        c[ImGuiCol_ScrollbarGrabActive]  = vec(p.dim);
        c[ImGuiCol_Button]               = vec(p.panel3);
        c[ImGuiCol_ButtonHovered]        = vec(p.line);
        c[ImGuiCol_ButtonActive]         = vec(p.dim);
        c[ImGuiCol_Header]               = vec(p.panel3);
        c[ImGuiCol_HeaderHovered]        = vec(p.line);
        c[ImGuiCol_HeaderActive]         = vec(p.tone_info.fill);
        c[ImGuiCol_CheckMark]            = vec(p.accent);
        c[ImGuiCol_SliderGrab]           = vec(p.accent);
        c[ImGuiCol_SliderGrabActive]     = vec(p.accent);
        c[ImGuiCol_Separator]            = vec(p.line);
        c[ImGuiCol_SeparatorHovered]     = vec(p.accent2);
        c[ImGuiCol_SeparatorActive]      = vec(p.accent);
        c[ImGuiCol_ResizeGrip]           = vec(IM_COL32(0, 0, 0, 0));
        c[ImGuiCol_Tab]                  = vec(p.panel);
        c[ImGuiCol_TabHovered]           = vec(p.panel3);
        c[ImGuiCol_TabSelected]          = vec(p.view);
        c[ImGuiCol_TabSelectedOverline]  = vec(p.accent);
        c[ImGuiCol_TabDimmed]            = vec(p.panel);
        c[ImGuiCol_TabDimmedSelected]    = vec(p.view);
        c[ImGuiCol_TableHeaderBg]        = vec(p.panel2);
        c[ImGuiCol_TableBorderLight]     = vec(p.panel3);
        c[ImGuiCol_TableBorderStrong]    = vec(p.line);
        c[ImGuiCol_TableRowBgAlt]        = vec(IM_COL32(255, 255, 255, 6));
        c[ImGuiCol_PlotLines]            = vec(p.accent);
        c[ImGuiCol_PlotHistogram]        = vec(p.accent);
        c[ImGuiCol_TextSelectedBg]       = vec(p.accent2);
        c[ImGuiCol_TextSelectedBg].w     = 0.47f;
        c[ImGuiCol_NavCursor]            = vec(p.accent);
        c[ImGuiCol_ModalWindowDimBg]     = vec(IM_COL32(4, 5, 7, 160));
    }

    Palette const& palette()
    {
        return palette_;
    }

    float scaled(float size)
    {
        return size * scale_;
    }

    Tone severity_tone(Diagnostic::Severity severity)
    {
        switch (severity)
        {
            case Diagnostic::Severity::Error:
            {
                return Tone::bad;
            }
            case Diagnostic::Severity::Warning:
            {
                return Tone::warn;
            }
            case Diagnostic::Severity::Info:
            {
                return Tone::info;
            }
        }
        return Tone::bad;
    }

    ImU32 tone_colour(Tone tone)
    {
        switch (tone)
        {
            case Tone::ok:
            {
                return palette_.ok;
            }
            case Tone::warn:
            {
                return palette_.warn;
            }
            case Tone::bad:
            {
                return palette_.bad;
            }
            case Tone::info:
            {
                return palette_.accent;
            }
            case Tone::idle:
            {
                return palette_.dim;
            }
        }
        return palette_.dim;
    }

    ToneColours const& tone_colours(Tone tone)
    {
        switch (tone)
        {
            case Tone::ok:
            {
                return palette_.tone_ok;
            }
            case Tone::warn:
            {
                return palette_.tone_warn;
            }
            case Tone::bad:
            {
                return palette_.tone_bad;
            }
            case Tone::info:
            {
                return palette_.tone_info;
            }
            case Tone::idle:
            {
                return palette_.tone_idle;
            }
        }
        return palette_.tone_idle;
    }

    int push_look(Look look)
    {
        ImU32 const white = IM_COL32(255, 255, 255, 255);
        switch (look)
        {
            case Look::primary:
            {
                ImGui::PushStyleColor(ImGuiCol_Button, palette_.accent2);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(53, 119, 220, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(63, 127, 224, 255));
                ImGui::PushStyleColor(ImGuiCol_Text, white);
                return 4;
            }
            case Look::go:
            {
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(31, 107, 69, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(37, 122, 80, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(44, 138, 90, 255));
                ImGui::PushStyleColor(ImGuiCol_Text, white);
                return 4;
            }
            case Look::stop:
            {
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(122, 43, 38, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(140, 50, 44, 255));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(154, 58, 51, 255));
                ImGui::PushStyleColor(ImGuiCol_Text, white);
                return 4;
            }
            case Look::ghost:
            {
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
                return 1;
            }
            case Look::plain:
            {
                return 0;
            }
        }
        return 0;
    }

    void reason_tooltip(std::string_view reason)
    {
        if (not reason.empty())
        {
            ImGui::SetItemTooltip("%.*s", int(reason.size()), reason.data());
        }
    }

    void tooltip(std::string const& text)
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(scaled(360.0f));
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    bool button(char const* label, Look look, std::string_view reason, std::string_view tooltip, ImVec2 size)
    {
        int const pushed = push_look(look);
        ImGui::BeginDisabled(not reason.empty());
        bool const clicked = ImGui::Button(label, size);
        ImGui::EndDisabled();
        ImGui::PopStyleColor(pushed);
        if (not reason.empty())
        {
            reason_tooltip(reason);
            return false;
        }
        reason_tooltip(tooltip);
        return clicked;
    }

    constexpr float small_padding = 7.0f;

    bool small_button(char const* label, Look look, std::string_view reason, std::string_view tooltip)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ scaled(small_padding), scaled(2.0f) });
        bool const clicked = button(label, look, reason, tooltip);
        ImGui::PopStyleVar();
        return clicked;
    }

    float small_button_width(char const* label)
    {
        return ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * scaled(small_padding);
    }

    bool small_toggle(char const* label, bool selected, std::string_view tooltip, std::string_view reason)
    {
        Look look = Look::plain;
        if (selected)
        {
            look = Look::primary;
        }
        return small_button(label, look, reason, tooltip);
    }

    void begin_greyed(std::string_view reason)
    {
        ImGui::BeginDisabled(not reason.empty());
    }

    void end_greyed(std::string_view reason)
    {
        ImGui::EndDisabled();
        reason_tooltip(reason);
    }

    void dot(Tone tone)
    {
        float const radius = scaled(4.5f);
        float const height = ImGui::GetTextLineHeight();
        ImVec2 const at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2{ at.x + radius, at.y + height / 2.0f }, radius,
                                                    tone_colour(tone));
        ImGui::Dummy(ImVec2{ 2.0f * radius, height });
    }

    bool pill(char const* text, Tone tone, bool clickable)
    {
        ImVec2 const padding{ scaled(9.0f), scaled(1.0f) };
        ImVec2 const label = ImGui::CalcTextSize(text, nullptr, true);
        ImVec2 const size{ label.x + 2.0f * padding.x, label.y + 2.0f * padding.y };
        ImVec2 const at = ImGui::GetCursorScreenPos();
        bool clicked = false;
        if (clickable)
        {
            clicked = ImGui::InvisibleButton(text, size);
        }
        else
        {
            ImGui::Dummy(size);
        }
        tone_box(ImGui::GetWindowDrawList(), at, ImVec2{ at.x + size.x, at.y + size.y }, text, tone);
        return clicked;
    }

    void tone_box(ImDrawList* drawing, ImVec2 min, ImVec2 max, char const* text, Tone tone, float font_size)
    {
        if (font_size == 0.0f)
        {
            font_size = ImGui::GetFontSize();
        }
        ToneColours const& colours = tone_colours(tone);
        char const* const end      = std::strstr(text, "##");
        ImVec2 const label         = ImGui::GetFont()->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text, end);
        float const rounding       = (max.y - min.y) / 2.0f;
        drawing->AddRectFilled(min, max, colours.fill, rounding);
        drawing->AddRect(min, max, colours.border, rounding);
        drawing->AddText(ImGui::GetFont(), font_size,
                         ImVec2{ (min.x + max.x - label.x) / 2.0f, (min.y + max.y - label.y) / 2.0f },
                         colours.text, text, end);
    }

    void severity_glyph(ImDrawList* drawing, ImVec2 centre, float size, Diagnostic::Severity severity)
    {
        ImU32 const colour = tone_colour(severity_tone(severity));
        float const r      = size / 2.0f;
        if (severity == Diagnostic::Severity::Warning)
        {
            drawing->AddRectFilled(ImVec2{ centre.x - r, centre.y - r }, ImVec2{ centre.x + r, centre.y + r }, colour,
                                   scaled(2.0f));
        }
        else
        {
            drawing->AddCircleFilled(centre, r, colour);
        }
        char const* mark = "!";
        if (severity == Diagnostic::Severity::Info)
        {
            mark = "i";
        }
        ImVec2 const mark_size = ImGui::CalcTextSize(mark);
        drawing->AddText(ImVec2{ centre.x - mark_size.x / 2.0f, centre.y - mark_size.y / 2.0f }, palette_.view, mark);
    }

    void tag(ImDrawList* drawing, ImVec2 centre, char const* text, ImU32 fill)
    {
        ImVec2 const size = ImGui::CalcTextSize(text);
        float const pad   = scaled(3.0f);
        ImVec2 const min{ centre.x - size.x / 2.0f, centre.y - size.y / 2.0f };
        drawing->AddRectFilled(ImVec2{ min.x - pad, min.y }, ImVec2{ min.x + size.x + pad, min.y + size.y }, fill,
                               scaled(2.0f));
        drawing->AddText(min, palette_.view, text);
    }

    bool colour_edit(char const* label, rgba& colour, ImGuiColorEditFlags flags)
    {
        ImVec4 value = vec(to_imu32(colour));
        ImGui::ColorEdit4(label, &value.x, flags);
        ImU32 const c = ImGui::ColorConvertFloat4ToU32(value);
        rgba const picked = rgba::from_components(uint8_t(c >> IM_COL32_R_SHIFT), uint8_t(c >> IM_COL32_G_SHIFT),
                                                  uint8_t(c >> IM_COL32_B_SHIFT), uint8_t(c >> IM_COL32_A_SHIFT));
        return std::exchange(colour, picked) != picked;
    }

    void muted(char const* text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, palette_.muted);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
    }

    void note(char const* text)
    {
        ImGui::PushTextWrapPos(0.0f);
        muted(text);
        ImGui::PopTextWrapPos();
    }

    void section(char const* title, char const* aside)
    {
        ImGui::Spacing();
        ImGui::TextUnformatted(title);
        if (aside != nullptr)
        {
            ImGui::SameLine();
            muted(aside);
        }
        ImGui::Spacing();
    }

    void row(char const* label)
    {
        ImGui::AlignTextToFramePadding();
        muted(label);
        ImGui::SameLine(scaled(palette_.label_width));
        ImGui::SetNextItemWidth(-FLT_MIN);
    }
}
