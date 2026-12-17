#include <gtest/gtest.h>

#include "piper/theme.h"

#include "test_helpers.h"

using namespace piper;
using piper::fixtures::any_of_kind;


TEST(Theme, DefaultsAreSane)
{
    Theme t;
    EXPECT_GT(t.grid_spacing, 0.0f);
    EXPECT_GT(t.link_thickness, 0.0f);
    EXPECT_GE(t.node_body_alpha_disabled, 0.0f);
    EXPECT_LE(t.node_body_alpha_disabled, 1.0f);
    EXPECT_GE(t.pin_alpha_inactive, 0.0f);
    EXPECT_LE(t.pin_alpha_inactive, 1.0f);
}

TEST(Theme, BuiltInModeColorsAlwaysPresent)
{
    auto loaded = load_theme_from_string(R"({"version": 2})");
    EXPECT_TRUE(loaded.diagnostics.empty());
    EXPECT_NE(loaded.theme.mode_colors.find("enable"),  loaded.theme.mode_colors.end());
    EXPECT_NE(loaded.theme.mode_colors.find("disable"), loaded.theme.mode_colors.end());
}

TEST(Theme, LoadFromStringPopulatesFields)
{
    std::string text = R"({
        "version": 2,
        "canvas": {
            "bg":   "#101010FF",
            "grid": { "color": "#202020FF", "spacing": 50 }
        },
        "node": {
            "header_default":     "#404040FF",
            "body_default":       "#303030FF",
            "rounding":            6.0,
            "body_alpha_disabled": 0.5,
            "pin_alpha_inactive":  0.3
        },
        "link": {
            "thickness":       3.0,
            "bezier_strength": 70.0,
            "invalid":         "#FF8080FF"
        },
        "types": {
            "float": "#80C0FFFF",
            "vec3":  "#FF80FFFF"
        },
        "modes": {
            "neutral": "#808080FF"
        }
    })";

    auto loaded = load_theme_from_string(text);
    EXPECT_TRUE(loaded.diagnostics.empty());

    Theme const& t = loaded.theme;
    EXPECT_EQ(t.canvas_bg.value,  0x101010FFu);
    EXPECT_EQ(t.grid_line.value,  0x202020FFu);
    EXPECT_EQ(t.grid_spacing,     50.0f);
    EXPECT_EQ(t.node_rounding,    6.0f);
    EXPECT_EQ(t.link_thickness,   3.0f);
    EXPECT_EQ(t.link_invalid.value, 0xFF8080FFu);

    ASSERT_NE(t.type_colors.find("float"), t.type_colors.end());
    EXPECT_EQ(t.type_colors.at("float").value, 0x80C0FFFFu);
    EXPECT_EQ(t.type_colors.at("vec3").value,  0xFF80FFFFu);

    // Built-ins still present, custom label added.
    EXPECT_NE(t.mode_colors.find("enable"),  t.mode_colors.end());
    EXPECT_NE(t.mode_colors.find("disable"), t.mode_colors.end());
    ASSERT_NE(t.mode_colors.find("neutral"), t.mode_colors.end());
    EXPECT_EQ(t.mode_colors.at("neutral").value, 0x808080FFu);
}

TEST(Theme, ThrowsOnMalformedJson)
{
    EXPECT_THROW(load_theme_from_string("not json"),       std::runtime_error);
    EXPECT_THROW(load_theme_from_string("{}"),             std::runtime_error);   // version 0
}

TEST(Theme, ThrowsOnUnsupportedVersion)
{
    EXPECT_THROW(load_theme_from_string(R"({"version": 1})"),  std::runtime_error);
    EXPECT_THROW(load_theme_from_string(R"({"version": 4})"),  std::runtime_error);
    EXPECT_THROW(load_theme_from_string(R"({"version": 99})"), std::runtime_error);
}

TEST(Theme, MalformedColorFiresSchemaError)
{
    std::string text = R"({
        "version": 2,
        "canvas": { "bg": "not_a_color" }
    })";
    auto loaded = load_theme_from_string(text);
    EXPECT_TRUE(any_of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError));
}

TEST(Theme, TypeMapEntryWithBadColorFiresSchemaError)
{
    std::string text = R"({
        "version": 2,
        "types": { "float": "#80C0FFFF", "vec3": "bogus" }
    })";
    auto loaded = load_theme_from_string(text);
    EXPECT_TRUE(any_of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError));
    // The good entry still loads.
    EXPECT_NE(loaded.theme.type_colors.find("float"), loaded.theme.type_colors.end());
}

TEST(Theme, MissingFieldsKeepDefaults)
{
    auto loaded = load_theme_from_string(R"({"version": 2})");
    Theme const& t = loaded.theme;
    Theme defaults;
    EXPECT_EQ(t.canvas_bg,    defaults.canvas_bg);
    EXPECT_EQ(t.grid_spacing, defaults.grid_spacing);
    EXPECT_EQ(t.link_invalid, defaults.link_invalid);
}

TEST(Theme, ThrowsOnMissingFile)
{
    EXPECT_THROW(load_theme("/nonexistent/path/theme.json"), std::runtime_error);
}

TEST(Theme, DataThemeJsonLoadsWithoutDiagnostics)
{
    std::string path = std::string(PIPER_SOURCE_DIR) + "/data/theme.json";
    auto loaded = load_theme(path);
    EXPECT_TRUE(loaded.diagnostics.empty()) << "data/theme.json has schema issues";
    // Spot-check that builtin mode colors are populated and stock
    // type colors are loaded.
    EXPECT_NE(loaded.theme.mode_colors.find("enable"),  loaded.theme.mode_colors.end());
    EXPECT_NE(loaded.theme.mode_colors.find("disable"), loaded.theme.mode_colors.end());
    EXPECT_NE(loaded.theme.type_colors.find("float"),   loaded.theme.type_colors.end());
    EXPECT_NE(loaded.theme.type_colors.find("vec3"),    loaded.theme.type_colors.end());
}

TEST(Theme, WrongTypeColorValueFiresSchemaError)
{
    auto loaded = load_theme_from_string(R"({"version": 2, "canvas": {"bg": 255}})");
    EXPECT_TRUE(any_of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError));
}

TEST(Theme, WrongTypeSectionFiresSchemaError)
{
    auto loaded = load_theme_from_string(R"({"version": 2, "types": "oops"})");
    EXPECT_TRUE(any_of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError));
}

TEST(Theme, UiTokensLoad)
{
    std::string text = R"({
        "version": 3,
        "ui": {
            "colors": { "panel": "#202224FF", "accent": "#0080FFFF" },
            "tones":  { "bad": { "text": "#FF0000FF", "border": "#800000FF", "fill": "#200000FF" } },
            "metrics": { "frame_rounding": 3.0, "frame_padding": [6, 2], "label_width": 90 }
        }
    })";
    auto loaded = load_theme_from_string(text);
    EXPECT_TRUE(loaded.diagnostics.empty());

    UiTheme const& ui = loaded.theme.ui;
    UiTheme const defaults;
    EXPECT_EQ(ui.panel.value,         0x202224FFu);
    EXPECT_EQ(ui.accent.value,        0x0080FFFFu);
    EXPECT_EQ(ui.ink,                 defaults.ink);
    EXPECT_EQ(ui.tone_bad.text.value,   0xFF0000FFu);
    EXPECT_EQ(ui.tone_bad.border.value, 0x800000FFu);
    EXPECT_EQ(ui.tone_bad.fill.value,   0x200000FFu);
    EXPECT_EQ(ui.tone_ok.text,        defaults.tone_ok.text);
    EXPECT_EQ(ui.frame_rounding,      3.0f);
    EXPECT_EQ(ui.frame_padding[0],    6.0f);
    EXPECT_EQ(ui.frame_padding[1],    2.0f);
    EXPECT_EQ(ui.label_width,         90.0f);
    EXPECT_EQ(ui.window_rounding,     defaults.window_rounding);
}

TEST(Theme, ScopeChannelColorsLoad)
{
    auto loaded = load_theme_from_string(R"({"version": 3, "ui": {"channels": ["#102030FF", "#405060FF"]}})");
    EXPECT_TRUE(loaded.diagnostics.empty());
    EXPECT_EQ(loaded.theme.ui.channels[0].value, 0x102030FFu);
    EXPECT_EQ(loaded.theme.ui.channels[1].value, 0x405060FFu);
    EXPECT_EQ(loaded.theme.ui.channels[2], UiTheme{}.channels[2]);

    auto malformed = load_theme_from_string(R"({"version": 3, "ui": {"channels": ["nope"]}})");
    EXPECT_TRUE(any_of_kind(malformed.diagnostics, Diagnostic::Kind::SchemaError));
    auto too_many = load_theme_from_string(
        R"({"version": 3, "ui": {"channels": ["#000000FF", "#000000FF", "#000000FF", "#000000FF",
                                              "#000000FF", "#000000FF", "#000000FF", "#000000FF", "#000000FF"]}})");
    EXPECT_TRUE(any_of_kind(too_many.diagnostics, Diagnostic::Kind::SchemaError));
}

TEST(Theme, Version2LoadsWithUiDefaults)
{
    auto loaded = load_theme_from_string(R"({"version": 2, "canvas": {"bg": "#101010FF"}})");
    EXPECT_TRUE(loaded.diagnostics.empty());
    EXPECT_EQ(loaded.theme.canvas_bg.value, 0x101010FFu);
    EXPECT_EQ(loaded.theme.ui.panel, UiTheme{}.panel);
}

TEST(Theme, UiSectionNeedsVersion3)
{
    auto loaded = load_theme_from_string(R"({"version": 2, "ui": {"colors": {"panel": "#202224FF"}}})");
    EXPECT_TRUE(any_of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(loaded.theme.ui.panel, UiTheme{}.panel);
}

TEST(Theme, UnknownUiKeyFiresSchemaError)
{
    auto colour = load_theme_from_string(R"({"version": 3, "ui": {"colors": {"pannel": "#202224FF"}}})");
    EXPECT_TRUE(any_of_kind(colour.diagnostics, Diagnostic::Kind::SchemaError));

    auto tone = load_theme_from_string(R"({"version": 3, "ui": {"tones": {"busy": {"text": "#FFFFFFFF"}}}})");
    EXPECT_TRUE(any_of_kind(tone.diagnostics, Diagnostic::Kind::SchemaError));

    auto metric = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"rounding": 2}}})");
    EXPECT_TRUE(any_of_kind(metric.diagnostics, Diagnostic::Kind::SchemaError));
}

TEST(Theme, MalformedUiMetricFiresSchemaError)
{
    auto number = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"frame_rounding": "5"}}})");
    EXPECT_TRUE(any_of_kind(number.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(number.theme.ui.frame_rounding, UiTheme{}.frame_rounding);

    auto pair = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"item_spacing": [8]}}})");
    EXPECT_TRUE(any_of_kind(pair.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(pair.theme.ui.item_spacing, UiTheme{}.item_spacing);
}

TEST(Theme, OutOfRangeUiMetricKeepsTheDefault)
{
    auto alpha = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"disabled_alpha": 1.5}}})");
    EXPECT_TRUE(any_of_kind(alpha.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(alpha.theme.ui.disabled_alpha, UiTheme{}.disabled_alpha);

    auto size = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"scrollbar_size": -4}}})");
    EXPECT_TRUE(any_of_kind(size.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(size.theme.ui.scrollbar_size, UiTheme{}.scrollbar_size);

    auto pad = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"frame_padding": [6, -1]}}})");
    EXPECT_TRUE(any_of_kind(pad.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(pad.theme.ui.frame_padding, UiTheme{}.frame_padding);

    auto huge = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"border_size": 1e300}}})");
    EXPECT_TRUE(any_of_kind(huge.diagnostics, Diagnostic::Kind::SchemaError));
    EXPECT_EQ(huge.theme.ui.border_size, UiTheme{}.border_size);

    auto valid = load_theme_from_string(R"({"version": 3, "ui": {"metrics": {"disabled_alpha": 1.0, "border_size": 0}}})");
    EXPECT_TRUE(valid.diagnostics.empty());
    EXPECT_EQ(valid.theme.ui.disabled_alpha, 1.0f);
    EXPECT_EQ(valid.theme.ui.border_size, 0.0f);
}

TEST(Theme, DataThemeJsonMatchesUiDefaults)
{
    std::string path = std::string(PIPER_SOURCE_DIR) + "/data/theme.json";
    UiTheme const& ui = load_theme(path).theme.ui;
    UiTheme const defaults;
    EXPECT_EQ(ui.panel,          defaults.panel);
    EXPECT_EQ(ui.accent,         defaults.accent);
    EXPECT_EQ(ui.tone_info.fill, defaults.tone_info.fill);
    EXPECT_EQ(ui.channels,       defaults.channels);
    EXPECT_EQ(ui.tone_idle.fill, defaults.tone_idle.fill);
    EXPECT_EQ(ui.item_spacing,   defaults.item_spacing);
}
