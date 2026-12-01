#include "guikit/style/theme.hpp"

#include "guikit/core/assets.hpp"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/json.h"
#include "keel/math.h"

namespace guikit {

namespace {

using keel::json::JsonError;
using keel::json::JsonErrorCode;
using keel::json::ParseOptions;
using keel::json::ValueView;
using keel::json::WriteOptions;
using keel::json::Writer;

// ==============================================================================
// Color Formatting & Parsing (#RGB, #RGBA, #RRGGBB, #RRGGBBAA, [r,g,b,a], {r,g,b,a})
// ==============================================================================

[[nodiscard]] keel::FixedString<16> FormatHexColor(Color c) noexcept {
    if (c.a == 255u) {
        return keel::format_fixed<16>("#{:02X}{:02X}{:02X}", c.r, c.g, c.b);
    }
    return keel::format_fixed<16>("#{:02X}{:02X}{:02X}{:02X}", c.r, c.g, c.b, c.a);
}

[[nodiscard]] constexpr keel::i32 HexDigit(char ch) noexcept {
    if (ch >= '0' && ch <= '9') return keel::as<keel::i32>(ch - '0');
    if (ch >= 'a' && ch <= 'f') return 10 + keel::as<keel::i32>(ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + keel::as<keel::i32>(ch - 'A');
    return -1;
}

[[nodiscard]] keel::Optional<Color> ParseHexColorString(keel::StringRef s) noexcept {
    s = s.trim();
    if (!s.empty() && s[0] == '#') {
        s = s.substr(1u);
    }
    if (s.size() == 3u || s.size() == 4u) {
        const keel::i32 r = HexDigit(s[0]);
        const keel::i32 g = HexDigit(s[1]);
        const keel::i32 b = HexDigit(s[2]);
        const keel::i32 a = (s.size() == 4u) ? HexDigit(s[3]) : 15;
        if (r < 0 || g < 0 || b < 0 || a < 0) return keel::kNullOpt;
        return Color(
            keel::as<keel::u8>((r << 4) | r),
            keel::as<keel::u8>((g << 4) | g),
            keel::as<keel::u8>((b << 4) | b),
            keel::as<keel::u8>((a << 4) | a)
        );
    }
    if (s.size() != 6u && s.size() != 8u) {
        return keel::kNullOpt;
    }
    auto byteAt = [&](keel::usize i) noexcept -> keel::i32 {
        const keel::i32 hi = HexDigit(s[i]);
        const keel::i32 lo = HexDigit(s[i + 1u]);
        return (hi >= 0 && lo >= 0) ? ((hi << 4) | lo) : -1;
    };
    const keel::i32 r = byteAt(0u);
    const keel::i32 g = byteAt(2u);
    const keel::i32 b = byteAt(4u);
    const keel::i32 a = (s.size() == 8u) ? byteAt(6u) : 255;
    if (r < 0 || g < 0 || b < 0 || a < 0) return keel::kNullOpt;
    return Color(keel::as<keel::u8>(r), keel::as<keel::u8>(g), keel::as<keel::u8>(b), keel::as<keel::u8>(a));
}

[[nodiscard]] keel::Optional<Color> ParseColorView(ValueView v) noexcept {
    if (!v.exists()) return keel::kNullOpt;
    if (const auto s = v.as_str(); s.has_value()) {
        return ParseHexColorString(*s);
    }
    if (v.is_array() && (v.size() == 3u || v.size() == 4u)) {
        const auto r = v[0u].as_i32();
        const auto g = v[1u].as_i32();
        const auto b = v[2u].as_i32();
        const keel::i32 a = (v.size() == 4u) ? v[3u].i32_or(-1) : 255;
        if (!r.has_value() || !g.has_value() || !b.has_value()) return keel::kNullOpt;
        if (*r < 0 || *r > 255 || *g < 0 || *g > 255 || *b < 0 || *b > 255 || a < 0 || a > 255) {
            return keel::kNullOpt;
        }
        return Color(keel::as<keel::u8>(*r), keel::as<keel::u8>(*g), keel::as<keel::u8>(*b), keel::as<keel::u8>(a));
    }
    if (v.is_object()) {
        const auto r = v["r"].as_i32();
        const auto g = v["g"].as_i32();
        const auto b = v["b"].as_i32();
        const keel::i32 a = v["a"].exists() ? v["a"].i32_or(-1) : 255;
        if (!r.has_value() || !g.has_value() || !b.has_value()) return keel::kNullOpt;
        if (*r < 0 || *r > 255 || *g < 0 || *g > 255 || *b < 0 || *b > 255 || a < 0 || a > 255) {
            return keel::kNullOpt;
        }
        return Color(keel::as<keel::u8>(*r), keel::as<keel::u8>(*g), keel::as<keel::u8>(*b), keel::as<keel::u8>(a));
    }
    return keel::kNullOpt;
}

void WriteColorField(Writer& w, keel::StringRef name, Color c) {
    const auto hex = FormatHexColor(c);
    w.field(name, hex.as_ref());
}

[[nodiscard]] bool ReadColorField(ValueView obj, keel::StringRef name, Color& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    const auto parsed = ParseColorView(field);
    if (!parsed.has_value()) return false;
    target = *parsed;
    return true;
}

[[nodiscard]] bool ReadOptColorField(ValueView obj, keel::StringRef name, keel::Optional<Color>& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists() || field.is_null()) return true;
    const auto parsed = ParseColorView(field);
    if (!parsed.has_value()) return false;
    target = *parsed;
    return true;
}

[[nodiscard]] bool ReadFloatField(ValueView obj, keel::StringRef name, keel::f32& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    const auto v = field.as_f32();
    if (!v.has_value() || !keel::is_finite(*v)) return false;
    target = *v;
    return true;
}

[[nodiscard]] bool ReadBoolField(ValueView obj, keel::StringRef name, bool& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    const auto v = field.as_bool();
    if (!v.has_value()) return false;
    target = *v;
    return true;
}

[[nodiscard]] bool ReadVec2Field(ValueView obj, keel::StringRef name, Vec2& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    if (field.is_array() && field.size() == 2u) {
        const auto x = field[0u].as_f32();
        const auto y = field[1u].as_f32();
        if (!x.has_value() || !y.has_value() || !keel::is_finite(*x) || !keel::is_finite(*y)) return false;
        target = Vec2(*x, *y);
        return true;
    }
    if (field.is_object()) {
        return ReadFloatField(field, "x", target.x) && ReadFloatField(field, "y", target.y);
    }
    return false;
}

void WriteVec2Field(Writer& w, keel::StringRef name, Vec2 v) {
    w.key(name);
    w.begin_object();
    w.field("x", v.x);
    w.field("y", v.y);
    w.end_object();
}

// ==============================================================================
// Enum String Tables (Canonical Keys + Case-Insensitive / Display Name Matching)
// ==============================================================================

[[nodiscard]] bool EqKey(keel::StringRef a, keel::StringRef b) noexcept {
    return a.equals_ignore_ascii_case(b);
}

[[nodiscard]] keel::StringRef PresetJsonKey(ThemePreset p) noexcept {
    switch (p) {
        case ThemePreset::Dark:              return "Dark";
        case ThemePreset::Light:             return "Light";
        case ThemePreset::Nord:              return "Nord";
        case ThemePreset::Dracula:           return "Dracula";
        case ThemePreset::CatppuccinMocha:   return "CatppuccinMocha";
        case ThemePreset::CatppuccinLatte:   return "CatppuccinLatte";
        case ThemePreset::Industrial:        return "Industrial";
        case ThemePreset::IndustrialLight:   return "IndustrialLight";
        case ThemePreset::HighContrastDark:  return "HighContrastDark";
        case ThemePreset::HighContrastLight: return "HighContrastLight";
        case ThemePreset::Classic98:         return "Classic98";
        case ThemePreset::Pulse:             return "Pulse";
        case ThemePreset::PulseLight:        return "PulseLight";
    }
    return "Dark";
}

[[nodiscard]] keel::Optional<ThemePreset> ParsePresetKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kThemePresetCount; ++i) {
        const auto p = keel::from_underlying<ThemePreset>(i);
        if (EqKey(s, PresetJsonKey(p)) || EqKey(s, ThemePresetName(p))) {
            return p;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef ModeJsonKey(ThemeMode m) noexcept {
    return (m == ThemeMode::Light) ? "Light" : "Dark";
}

[[nodiscard]] keel::Optional<ThemeMode> ParseModeKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Dark")) return ThemeMode::Dark;
    if (EqKey(s, "Light")) return ThemeMode::Light;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef ShellStyleJsonKey(ShellStyle s) noexcept {
    return (s == ShellStyle::Floating) ? "Floating" : "Docked";
}

[[nodiscard]] keel::Optional<ShellStyle> ParseShellStyleKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Docked")) return ShellStyle::Docked;
    if (EqKey(s, "Floating")) return ShellStyle::Floating;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef ChromeStyleJsonKey(ChromeStyle s) noexcept {
    switch (s) {
        case ChromeStyle::Modern:    return "Modern";
        case ChromeStyle::Fluent:    return "Fluent";
        case ChromeStyle::Classic3D: return "Classic3D";
        case ChromeStyle::Brutalist: return "Brutalist";
        case ChromeStyle::Glass:     return "Glass";
        case ChromeStyle::Luminous:  return "Luminous";
    }
    return "Modern";
}

[[nodiscard]] keel::Optional<ChromeStyle> ParseChromeStyleKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kChromeStyleCount; ++i) {
        const auto st = keel::from_underlying<ChromeStyle>(i);
        if (EqKey(s, ChromeStyleJsonKey(st)) || EqKey(s, ChromeStyleName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef FillStyleJsonKey(FillStyle s) noexcept {
    switch (s) {
        case FillStyle::Solid:    return "Solid";
        case FillStyle::Soft:     return "Soft";
        case FillStyle::Outline:  return "Outline";
        case FillStyle::Gradient: return "Gradient";
    }
    return "Solid";
}

[[nodiscard]] keel::Optional<FillStyle> ParseFillStyleKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kFillStyleCount; ++i) {
        const auto st = keel::from_underlying<FillStyle>(i);
        if (EqKey(s, FillStyleJsonKey(st)) || EqKey(s, FillStyleName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef SyntaxPresetJsonKey(SyntaxPreset p) noexcept {
    switch (p) {
        case SyntaxPreset::Auto:          return "Auto";
        case SyntaxPreset::VsCodeDark:    return "VsCodeDark";
        case SyntaxPreset::Monokai:       return "Monokai";
        case SyntaxPreset::Dracula:       return "Dracula";
        case SyntaxPreset::OneDark:       return "OneDark";
        case SyntaxPreset::Solarized:     return "Solarized";
        case SyntaxPreset::GitHubLight:   return "GitHubLight";
        case SyntaxPreset::MatlabClassic: return "MatlabClassic";
    }
    return "Auto";
}

[[nodiscard]] keel::Optional<SyntaxPreset> ParseSyntaxPresetKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kSyntaxPresetCount; ++i) {
        const auto p = keel::from_underlying<SyntaxPreset>(i);
        if (EqKey(s, SyntaxPresetJsonKey(p)) || EqKey(s, SyntaxPresetName(p))) {
            return p;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::Optional<WindowCornerStyle> ParseWindowCornerKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Auto")) return WindowCornerStyle::Auto;
    if (EqKey(s, "Square")) return WindowCornerStyle::Square;
    if (EqKey(s, "Round")) return WindowCornerStyle::Round;
    if (EqKey(s, "RoundSmall")) return WindowCornerStyle::RoundSmall;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef FrameTreatmentJsonKey(FrameTreatment f) noexcept {
    switch (f) {
        case FrameTreatment::Flat:            return "Flat";
        case FrameTreatment::Directional1px:  return "Directional1px";
        case FrameTreatment::Bevel3D:         return "Bevel3D";
        case FrameTreatment::HardShadow:      return "HardShadow";
        case FrameTreatment::Glass:           return "Glass";
        case FrameTreatment::GradientSurface: return "GradientSurface";
    }
    return "Flat";
}

[[nodiscard]] keel::Optional<FrameTreatment> ParseFrameTreatmentKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Flat")) return FrameTreatment::Flat;
    if (EqKey(s, "Directional1px")) return FrameTreatment::Directional1px;
    if (EqKey(s, "Bevel3D")) return FrameTreatment::Bevel3D;
    if (EqKey(s, "HardShadow")) return FrameTreatment::HardShadow;
    if (EqKey(s, "Glass")) return FrameTreatment::Glass;
    if (EqKey(s, "GradientSurface")) return FrameTreatment::GradientSurface;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef FieldTreatmentJsonKey(FieldTreatment f) noexcept {
    switch (f) {
        case FieldTreatment::Outlined:     return "Outlined";
        case FieldTreatment::BottomAccent: return "BottomAccent";
        case FieldTreatment::Sunken3D:     return "Sunken3D";
        case FieldTreatment::Filled:       return "Filled";
    }
    return "Outlined";
}

[[nodiscard]] keel::Optional<FieldTreatment> ParseFieldTreatmentKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Outlined")) return FieldTreatment::Outlined;
    if (EqKey(s, "BottomAccent")) return FieldTreatment::BottomAccent;
    if (EqKey(s, "Sunken3D")) return FieldTreatment::Sunken3D;
    if (EqKey(s, "Filled")) return FieldTreatment::Filled;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef FieldButtonJsonKey(FieldButtonStyle f) noexcept {
    switch (f) {
        case FieldButtonStyle::Ghost:    return "Ghost";
        case FieldButtonStyle::Framed:   return "Framed";
        case FieldButtonStyle::Raised3D: return "Raised3D";
    }
    return "Ghost";
}

[[nodiscard]] keel::Optional<FieldButtonStyle> ParseFieldButtonKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Ghost")) return FieldButtonStyle::Ghost;
    if (EqKey(s, "Framed")) return FieldButtonStyle::Framed;
    if (EqKey(s, "Raised3D")) return FieldButtonStyle::Raised3D;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef FocusStyleJsonKey(FocusStyle f) noexcept {
    switch (f) {
        case FocusStyle::OuterRing:    return "OuterRing";
        case FocusStyle::InnerFrame:   return "InnerFrame";
        case FocusStyle::BorderAccent: return "BorderAccent";
    }
    return "OuterRing";
}

[[nodiscard]] keel::Optional<FocusStyle> ParseFocusStyleKey(keel::StringRef s) noexcept {
    if (EqKey(s, "OuterRing")) return FocusStyle::OuterRing;
    if (EqKey(s, "InnerFrame")) return FocusStyle::InnerFrame;
    if (EqKey(s, "BorderAccent")) return FocusStyle::BorderAccent;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef SelectionJsonKey(SelectionHighlightStyle s) noexcept {
    switch (s) {
        case SelectionHighlightStyle::Tonal:         return "Tonal";
        case SelectionHighlightStyle::LeftAccentBar: return "LeftAccentBar";
        case SelectionHighlightStyle::SolidAccent:   return "SolidAccent";
    }
    return "Tonal";
}

[[nodiscard]] keel::Optional<SelectionHighlightStyle> ParseSelectionKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Tonal")) return SelectionHighlightStyle::Tonal;
    if (EqKey(s, "LeftAccentBar")) return SelectionHighlightStyle::LeftAccentBar;
    if (EqKey(s, "SolidAccent")) return SelectionHighlightStyle::SolidAccent;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef DividerStyleJsonKey(DividerStyle d) noexcept {
    switch (d) {
        case DividerStyle::Hairline: return "Hairline";
        case DividerStyle::Etched3D: return "Etched3D";
        case DividerStyle::Bold:     return "Bold";
    }
    return "Hairline";
}

[[nodiscard]] keel::Optional<DividerStyle> ParseDividerStyleKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Hairline")) return DividerStyle::Hairline;
    if (EqKey(s, "Etched3D")) return DividerStyle::Etched3D;
    if (EqKey(s, "Bold")) return DividerStyle::Bold;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef CheckControlJsonKey(CheckControlStyle c) noexcept {
    switch (c) {
        case CheckControlStyle::FilledAccent: return "FilledAccent";
        case CheckControlStyle::SunkenInk:    return "SunkenInk";
    }
    return "FilledAccent";
}

[[nodiscard]] keel::Optional<CheckControlStyle> ParseCheckControlKey(keel::StringRef s) noexcept {
    if (EqKey(s, "FilledAccent")) return CheckControlStyle::FilledAccent;
    if (EqKey(s, "SunkenInk")) return CheckControlStyle::SunkenInk;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef SliderThumbJsonKey(SliderThumbShape s) noexcept {
    switch (s) {
        case SliderThumbShape::Circle:    return "Circle";
        case SliderThumbShape::Ring:      return "Ring";
        case SliderThumbShape::Square:    return "Square";
        case SliderThumbShape::Pointer3D: return "Pointer3D";
        case SliderThumbShape::Bar:       return "Bar";
    }
    return "Circle";
}

[[nodiscard]] keel::Optional<SliderThumbShape> ParseSliderThumbKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kSliderThumbShapeCount; ++i) {
        const auto st = keel::from_underlying<SliderThumbShape>(i);
        if (EqKey(s, SliderThumbJsonKey(st)) || EqKey(s, SliderThumbShapeName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef SliderTrackStyleJsonKey(SliderTrackStyle s) noexcept {
    switch (s) {
        case SliderTrackStyle::Filled:        return "Filled";
        case SliderTrackStyle::NeutralGroove: return "NeutralGroove";
    }
    return "Filled";
}

[[nodiscard]] keel::Optional<SliderTrackStyle> ParseSliderTrackStyleKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kSliderTrackStyleCount; ++i) {
        const auto st = keel::from_underlying<SliderTrackStyle>(i);
        if (EqKey(s, SliderTrackStyleJsonKey(st)) || EqKey(s, SliderTrackStyleName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef SliderTickStyleJsonKey(SliderTickStyle s) noexcept {
    switch (s) {
        case SliderTickStyle::Dot:   return "Dot";
        case SliderTickStyle::Line:  return "Line";
        case SliderTickStyle::Notch: return "Notch";
    }
    return "Dot";
}

[[nodiscard]] keel::Optional<SliderTickStyle> ParseSliderTickStyleKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kSliderTickStyleCount; ++i) {
        const auto st = keel::from_underlying<SliderTickStyle>(i);
        if (EqKey(s, SliderTickStyleJsonKey(st)) || EqKey(s, SliderTickStyleName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef SliderTrackCapsJsonKey(SliderTrackCaps s) noexcept {
    switch (s) {
        case SliderTrackCaps::Round:  return "Round";
        case SliderTrackCaps::Square: return "Square";
    }
    return "Round";
}

[[nodiscard]] keel::Optional<SliderTrackCaps> ParseSliderTrackCapsKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kSliderTrackCapsCount; ++i) {
        const auto st = keel::from_underlying<SliderTrackCaps>(i);
        if (EqKey(s, SliderTrackCapsJsonKey(st)) || EqKey(s, SliderTrackCapsName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef ProgressFillJsonKey(ProgressFillStyle p) noexcept {
    return (p == ProgressFillStyle::Segmented) ? "Segmented" : "Smooth";
}

[[nodiscard]] keel::Optional<ProgressFillStyle> ParseProgressFillKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Smooth")) return ProgressFillStyle::Smooth;
    if (EqKey(s, "Segmented")) return ProgressFillStyle::Segmented;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef TabBarChromeJsonKey(TabBarChrome t) noexcept {
    return (t == TabBarChrome::Classic3D) ? "Classic3D" : "Modern";
}

[[nodiscard]] keel::Optional<TabBarChrome> ParseTabBarChromeKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Modern")) return TabBarChrome::Modern;
    if (EqKey(s, "Classic3D") || EqKey(s, "Classic 3D")) return TabBarChrome::Classic3D;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef BadgeShapeJsonKey(BadgeShape b) noexcept {
    switch (b) {
        case BadgeShape::Pill:    return "Pill";
        case BadgeShape::Rounded: return "Rounded";
        case BadgeShape::Sharp:   return "Sharp";
    }
    return "Pill";
}

[[nodiscard]] keel::Optional<BadgeShape> ParseBadgeShapeKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Pill")) return BadgeShape::Pill;
    if (EqKey(s, "Rounded")) return BadgeShape::Rounded;
    if (EqKey(s, "Sharp")) return BadgeShape::Sharp;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef DisabledTextJsonKey(DisabledTextStyle d) noexcept {
    return (d == DisabledTextStyle::Embossed3D) ? "Embossed3D" : "Opacity";
}

[[nodiscard]] keel::Optional<DisabledTextStyle> ParseDisabledTextKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Opacity")) return DisabledTextStyle::Opacity;
    if (EqKey(s, "Embossed3D")) return DisabledTextStyle::Embossed3D;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef ScrollbarChromeJsonKey(ScrollbarChromeStyle s) noexcept {
    switch (s) {
        case ScrollbarChromeStyle::Modern:       return "Modern";
        case ScrollbarChromeStyle::Flat:         return "Flat";
        case ScrollbarChromeStyle::ClassicBevel: return "ClassicBevel";
        case ScrollbarChromeStyle::Framed:       return "Framed";
    }
    return "Modern";
}

[[nodiscard]] keel::Optional<ScrollbarChromeStyle> ParseScrollbarChromeKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kScrollbarChromeStyleCount; ++i) {
        const auto st = keel::from_underlying<ScrollbarChromeStyle>(i);
        if (EqKey(s, ScrollbarChromeJsonKey(st)) || EqKey(s, ScrollbarChromeStyleName(st))) {
            return st;
        }
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef ScrollbarArrowJsonKey(ScrollbarArrowStyle a) noexcept {
    switch (a) {
        case ScrollbarArrowStyle::None:     return "None";
        case ScrollbarArrowStyle::Triangle: return "Triangle";
        case ScrollbarArrowStyle::Chevron:  return "Chevron";
    }
    return "None";
}

[[nodiscard]] keel::Optional<ScrollbarArrowStyle> ParseScrollbarArrowKey(keel::StringRef s) noexcept {
    if (EqKey(s, "None")) return ScrollbarArrowStyle::None;
    if (EqKey(s, "Triangle")) return ScrollbarArrowStyle::Triangle;
    if (EqKey(s, "Chevron")) return ScrollbarArrowStyle::Chevron;
    return keel::kNullOpt;
}

constexpr keel::StaticArray<keel::StringRef, 4> kElevationKeys{{"None", "Sm", "Md", "Lg"}};
constexpr keel::StaticArray<keel::StringRef, 6> kSizeKeys{{"None", "Xs", "Sm", "Md", "Lg", "Xl"}};
constexpr keel::StaticArray<keel::StringRef, 6> kHeadingKeys{{"H1", "H2", "H3", "H4", "H5", "H6"}};
constexpr keel::StaticArray<keel::StringRef, 9> kVariantKeys{{
    "Default", "Primary", "Secondary", "Success", "Warning", "Danger", "Info", "Ghost", "Muted"
}};
constexpr keel::StaticArray<keel::StringRef, 18> kTextRoleKeys{{
    "DisplayLarge", "DisplayMedium", "DisplaySmall",
    "HeadlineLarge", "HeadlineMedium", "HeadlineSmall",
    "TitleLarge", "TitleMedium", "TitleSmall",
    "BodyLarge", "BodyMedium", "BodySmall",
    "LabelLarge", "LabelMedium", "LabelSmall",
    "CodeLarge", "CodeMedium", "CodeSmall"
}};

// ==============================================================================
// Shared Recipe Extraction (ThemeSpec) from ValueView
// ==============================================================================

[[nodiscard]] keel::Result<ThemeSpec, JsonError> ParseThemeSpecFromObject(
    ValueView root,
    bool strictEnums
) noexcept {
    if (!root.is_object()) {
        return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
    }

    ThemeSpec spec{};

    const ValueView baseField = root["base"].exists() ? root["base"] : root["preset"];
    if (baseField.exists()) {
        const auto s = baseField.as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParsePresetKey(*s);
        if (parsed.has_value()) {
            spec.base = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["mode"].exists()) {
        const auto s = root["mode"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseModeKey(*s);
        if (parsed.has_value()) {
            spec.mode = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    const ValueView chromeField = root["chrome"].is_string()
        ? root["chrome"]
        : (root["chromeStyle"].exists() ? root["chromeStyle"] : ValueView{});
    if (chromeField.exists()) {
        const auto s = chromeField.as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseChromeStyleKey(*s);
        if (parsed.has_value()) {
            spec.chrome = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["fillStyle"].exists()) {
        const auto s = root["fillStyle"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseFillStyleKey(*s);
        if (parsed.has_value()) {
            spec.fillStyle = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["syntaxPreset"].exists()) {
        const auto s = root["syntaxPreset"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseSyntaxPresetKey(*s);
        if (parsed.has_value()) {
            spec.syntaxPreset = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["scrollbarChrome"].exists()) {
        const auto s = root["scrollbarChrome"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseScrollbarChromeKey(*s);
        if (parsed.has_value()) {
            spec.scrollbarChrome = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["scrollbarWidth"].exists()) {
        const auto n = root["scrollbarWidth"].as_f32();
        if (!n.has_value() || !keel::is_finite(*n)) return JsonError(JsonErrorCode::InvalidNumber, 0u, 1u, 1u, 0);
        spec.scrollbarWidth = keel::clamp(*n, 4.0f, 28.0f);
    }

    if (root["sliderThumb"].exists()) {
        const auto s = root["sliderThumb"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseSliderThumbKey(*s);
        if (parsed.has_value()) {
            spec.sliderThumb = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["sliderTrackStyle"].exists()) {
        const auto s = root["sliderTrackStyle"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseSliderTrackStyleKey(*s);
        if (parsed.has_value()) {
            spec.sliderTrackStyle = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["sliderTickStyle"].exists()) {
        const auto s = root["sliderTickStyle"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseSliderTickStyleKey(*s);
        if (parsed.has_value()) {
            spec.sliderTickStyle = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["sliderTrackCaps"].exists()) {
        const auto s = root["sliderTrackCaps"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        const auto parsed = ParseSliderTrackCapsKey(*s);
        if (parsed.has_value()) {
            spec.sliderTrackCaps = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["sliderTrackHeight"].exists()) {
        const auto n = root["sliderTrackHeight"].as_f32();
        if (!n.has_value() || !keel::is_finite(*n)) return JsonError(JsonErrorCode::InvalidNumber, 0u, 1u, 1u, 0);
        spec.sliderTrackHeight = keel::clamp(*n, 2.0f, 12.0f);
    }

    if (root["sliderThumbSize"].exists()) {
        const auto n = root["sliderThumbSize"].as_f32();
        if (!n.has_value() || !keel::is_finite(*n)) return JsonError(JsonErrorCode::InvalidNumber, 0u, 1u, 1u, 0);
        spec.sliderThumbSize = keel::clamp(*n, 10.0f, 24.0f);
    }

    if (root["shellStyle"].exists()) {
        const auto s = root["shellStyle"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        if (const auto parsed = ParseShellStyleKey(*s); parsed.has_value()) {
            spec.shellStyle = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (root["windowCorners"].exists()) {
        const auto s = root["windowCorners"].as_str();
        if (!s.has_value()) return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
        if (const auto parsed = ParseWindowCornerKey(*s); parsed.has_value()) {
            spec.windowCorners = *parsed;
        } else if (strictEnums) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
    }

    if (!ReadOptColorField(root, "accent", spec.accent) ||
        !ReadOptColorField(root, "neutral", spec.neutral) ||
        !ReadOptColorField(root, "background", spec.background) ||
        !ReadOptColorField(root, "surface", spec.surface) ||
        !ReadOptColorField(root, "border", spec.border) ||
        !ReadOptColorField(root, "textPrimary", spec.textPrimary) ||
        !ReadOptColorField(root, "success", spec.success) ||
        !ReadOptColorField(root, "warning", spec.warning) ||
        !ReadOptColorField(root, "danger", spec.danger) ||
        !ReadOptColorField(root, "info", spec.info)) {
        return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
    }

    auto readClampedScale = [&](keel::StringRef name, keel::f32& dst, keel::f32 lo, keel::f32 hi) noexcept -> bool {
        const ValueView f = root[name];
        if (!f.exists()) return true;
        const auto num = f.as_f32();
        if (!num.has_value() || !keel::is_finite(*num)) return false;
        dst = keel::clamp(*num, lo, hi);
        return true;
    };

    if (!readClampedScale("surfaceContrast", spec.surfaceContrast, 0.5f, 1.8f) ||
        !readClampedScale("radiusScale", spec.radiusScale, 0.0f, 3.0f) ||
        !readClampedScale("spacingScale", spec.spacingScale, 0.5f, 2.0f) ||
        !readClampedScale("fontScale", spec.fontScale, 0.7f, 2.0f) ||
        !readClampedScale("lineHeightMultiplier", spec.lineHeightMultiplier, 1.05f, 2.0f) ||
        !readClampedScale("borderScale", spec.borderScale, 0.0f, 3.0f) ||
        !readClampedScale("shadowIntensity", spec.shadowIntensity, 0.0f, 2.5f) ||
        !readClampedScale("focusRingWidth", spec.focusRingWidth, 1.0f, 5.0f) ||
        !readClampedScale("disabledOpacity", spec.disabledOpacity, 0.15f, 0.85f) ||
        !readClampedScale("animationScale", spec.animationScale, 0.0f, 2.0f)) {
        return JsonError(JsonErrorCode::InvalidNumber, 0u, 1u, 1u, 0);
    }

    return spec;
}

// ==============================================================================
// Fine-Grained Section Readers & Writers for UiTheme
// ==============================================================================

void WriteShellMetrics(Writer& w, const ShellMetrics& shell) {
    w.key("shell");
    w.begin_object();
    w.key("windowPadding");
    w.begin_object();
    w.field("left", shell.windowPadding.left);
    w.field("top", shell.windowPadding.top);
    w.field("right", shell.windowPadding.right);
    w.field("bottom", shell.windowPadding.bottom);
    w.end_object();
    w.field("panelGap", shell.panelGap);
    w.field("panelRadius", shell.panelRadius);
    w.field("panelBorderWidth", shell.panelBorderWidth);
    w.field("windowCorners", WindowCornerStyleName(shell.windowCorners));
    w.end_object();
}

[[nodiscard]] bool ReadShellMetrics(ValueView obj, ShellMetrics& shell) noexcept {
    if (!obj.exists()) return true;
    if (!obj.is_object()) return false;
    const ValueView wp = obj["windowPadding"];
    if (wp.exists()) {
        if (const auto uniform = wp.as_f32(); uniform.has_value() && keel::is_finite(*uniform)) {
            shell.windowPadding = Padding::All(*uniform);
        } else if (wp.is_object()) {
            if (!ReadFloatField(wp, "left", shell.windowPadding.left) ||
                !ReadFloatField(wp, "top", shell.windowPadding.top) ||
                !ReadFloatField(wp, "right", shell.windowPadding.right) ||
                !ReadFloatField(wp, "bottom", shell.windowPadding.bottom)) {
                return false;
            }
        } else {
            return false;
        }
    }
    if (!ReadFloatField(obj, "panelGap", shell.panelGap) ||
        !ReadFloatField(obj, "panelRadius", shell.panelRadius) ||
        !ReadFloatField(obj, "panelBorderWidth", shell.panelBorderWidth)) {
        return false;
    }
    if (obj["windowCorners"].exists()) {
        const auto s = obj["windowCorners"].as_str();
        if (!s.has_value()) return false;
        const auto wc = ParseWindowCornerKey(*s);
        if (!wc.has_value()) return false;
        shell.windowCorners = *wc;
    }
    return true;
}

void WriteShadows(Writer& w, const keel::StaticArray<ShadowStyle, 4>& shadows) {
    w.key("shadows");
    w.begin_object();
    for (keel::usize i = 0u; i < shadows.size(); ++i) {
        w.key(kElevationKeys[i]);
        w.begin_object();
        w.field("blur", shadows[i].blur);
        WriteVec2Field(w, "offset", shadows[i].offset);
        WriteColorField(w, "color", shadows[i].color);
        w.end_object();
    }
    w.end_object();
}

[[nodiscard]] bool ReadShadowEntry(ValueView v, ShadowStyle& dst) noexcept {
    if (!v.is_object()) return false;
    return ReadFloatField(v, "blur", dst.blur) &&
           ReadVec2Field(v, "offset", dst.offset) &&
           ReadColorField(v, "color", dst.color);
}

[[nodiscard]] bool ReadShadows(ValueView v, keel::StaticArray<ShadowStyle, 4>& shadows) noexcept {
    if (!v.exists()) return true;
    if (v.is_array()) {
        if (v.size() > shadows.size()) return false;
        for (keel::usize i = 0u; i < v.size(); ++i) {
            if (!ReadShadowEntry(v[i], shadows[i])) return false;
        }
        return true;
    }
    if (v.is_object()) {
        for (keel::usize i = 0u; i < shadows.size(); ++i) {
            const ValueView item = v[kElevationKeys[i]];
            if (item.exists() && !ReadShadowEntry(item, shadows[i])) return false;
        }
        return true;
    }
    return false;
}

void WriteBevelPalette(Writer& w, const BevelPalette& bevel) {
    w.key("bevel");
    w.begin_object();
    WriteColorField(w, "highlightOuter", bevel.highlightOuter);
    WriteColorField(w, "highlightInner", bevel.highlightInner);
    WriteColorField(w, "shadowInner", bevel.shadowInner);
    WriteColorField(w, "shadowOuter", bevel.shadowOuter);
    w.end_object();
}

[[nodiscard]] bool ReadBevelPalette(ValueView v, BevelPalette& bevel) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    return ReadColorField(v, "highlightOuter", bevel.highlightOuter) &&
           ReadColorField(v, "highlightInner", bevel.highlightInner) &&
           ReadColorField(v, "shadowInner", bevel.shadowInner) &&
           ReadColorField(v, "shadowOuter", bevel.shadowOuter);
}

void WriteChromeTokens(Writer& w, const ChromeTokens& c) {
    w.key("chromeTokens");
    w.begin_object();
    w.field("frame", FrameTreatmentJsonKey(c.frame));
    w.field("field", FieldTreatmentJsonKey(c.field));
    w.field("fieldButton", FieldButtonJsonKey(c.fieldButton));
    w.field("focus", FocusStyleJsonKey(c.focus));
    w.field("selection", SelectionJsonKey(c.selection));
    w.field("divider", DividerStyleJsonKey(c.divider));
    w.field("checkControl", CheckControlJsonKey(c.checkControl));
    w.field("sliderThumb", SliderThumbJsonKey(c.sliderThumb));
    w.field("sliderTrack", SliderTrackStyleJsonKey(c.sliderTrack));
    w.field("progressFill", ProgressFillJsonKey(c.progressFill));
    w.field("tabChrome", TabBarChromeJsonKey(c.tabChrome));
    w.field("badgeShape", BadgeShapeJsonKey(c.badgeShape));
    w.field("disabledText", DisabledTextJsonKey(c.disabledText));
    w.field("scrollbar", ScrollbarChromeJsonKey(c.scrollbar));
    w.field("buttonPressOffset", c.buttonPressOffset);
    w.field("tabGapOverride", c.tabGapOverride);
    w.end_object();
}

template <typename EnumT, typename ParseFn>
[[nodiscard]] bool ReadEnumField(ValueView obj, keel::StringRef name, EnumT& target, ParseFn parseFn) noexcept {
    const ValueView f = obj[name];
    if (!f.exists()) return true;
    const auto s = f.as_str();
    if (!s.has_value()) return false;
    const auto parsed = parseFn(*s);
    if (!parsed.has_value()) return false;
    target = *parsed;
    return true;
}

[[nodiscard]] bool ReadChromeTokens(ValueView v, ChromeTokens& c) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    return ReadEnumField(v, "frame", c.frame, ParseFrameTreatmentKey) &&
           ReadEnumField(v, "field", c.field, ParseFieldTreatmentKey) &&
           ReadEnumField(v, "fieldButton", c.fieldButton, ParseFieldButtonKey) &&
           ReadEnumField(v, "focus", c.focus, ParseFocusStyleKey) &&
           ReadEnumField(v, "selection", c.selection, ParseSelectionKey) &&
           ReadEnumField(v, "divider", c.divider, ParseDividerStyleKey) &&
           ReadEnumField(v, "checkControl", c.checkControl, ParseCheckControlKey) &&
           ReadEnumField(v, "sliderThumb", c.sliderThumb, ParseSliderThumbKey) &&
           ReadEnumField(v, "sliderTrack", c.sliderTrack, ParseSliderTrackStyleKey) &&
           ReadEnumField(v, "progressFill", c.progressFill, ParseProgressFillKey) &&
           ReadEnumField(v, "tabChrome", c.tabChrome, ParseTabBarChromeKey) &&
           ReadEnumField(v, "badgeShape", c.badgeShape, ParseBadgeShapeKey) &&
           ReadEnumField(v, "disabledText", c.disabledText, ParseDisabledTextKey) &&
           ReadEnumField(v, "scrollbar", c.scrollbar, ParseScrollbarChromeKey) &&
           ReadFloatField(v, "buttonPressOffset", c.buttonPressOffset) &&
           ReadFloatField(v, "tabGapOverride", c.tabGapOverride);
}

void WriteScrollbarStyle(Writer& w, const ScrollbarStyleTokens& s) {
    w.key("scrollbarStyle");
    w.begin_object();
    w.field("chrome", ScrollbarChromeJsonKey(s.chrome));
    w.field("arrowStyle", ScrollbarArrowJsonKey(s.arrowStyle));
    w.field("showButtons", s.showButtons);
    w.field("alwaysShowTrack", s.alwaysShowTrack);
    w.field("showCornerBox", s.showCornerBox);
    w.field("thumbInset", s.thumbInset);
    w.field("buttonSize", s.buttonSize);
    w.end_object();
}

[[nodiscard]] bool ReadScrollbarStyle(ValueView v, ScrollbarStyleTokens& s) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    return ReadEnumField(v, "chrome", s.chrome, ParseScrollbarChromeKey) &&
           ReadEnumField(v, "arrowStyle", s.arrowStyle, ParseScrollbarArrowKey) &&
           ReadBoolField(v, "showButtons", s.showButtons) &&
           ReadBoolField(v, "alwaysShowTrack", s.alwaysShowTrack) &&
           ReadBoolField(v, "showCornerBox", s.showCornerBox) &&
           ReadFloatField(v, "thumbInset", s.thumbInset) &&
           ReadFloatField(v, "buttonSize", s.buttonSize);
}

void WriteSliderStyle(Writer& w, const SliderStyleTokens& s) {
    w.key("sliderStyle");
    w.begin_object();
    w.field("thumbShape", SliderThumbJsonKey(s.thumbShape));
    w.field("trackStyle", SliderTrackStyleJsonKey(s.trackStyle));
    w.field("tickStyle", SliderTickStyleJsonKey(s.tickStyle));
    w.field("trackCaps", SliderTrackCapsJsonKey(s.trackCaps));
    w.field("trackHeight", s.trackHeight);
    w.field("thumbSize", s.thumbSize);
    w.end_object();
}

[[nodiscard]] bool ReadSliderStyle(ValueView v, SliderStyleTokens& s) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    return ReadEnumField(v, "thumbShape", s.thumbShape, ParseSliderThumbKey) &&
           ReadEnumField(v, "trackStyle", s.trackStyle, ParseSliderTrackStyleKey) &&
           ReadEnumField(v, "tickStyle", s.tickStyle, ParseSliderTickStyleKey) &&
           ReadEnumField(v, "trackCaps", s.trackCaps, ParseSliderTrackCapsKey) &&
           ReadFloatField(v, "trackHeight", s.trackHeight) &&
           ReadFloatField(v, "thumbSize", s.thumbSize);
}

void WritePalette(Writer& w, const ThemePalette& p) {
    w.key("palette");
    w.begin_object();
    WriteColorField(w, "background", p.background);
    WriteColorField(w, "surface", p.surface);
    WriteColorField(w, "surfaceHover", p.surfaceHover);
    WriteColorField(w, "surfaceActive", p.surfaceActive);
    WriteColorField(w, "surfaceElevated", p.surfaceElevated);
    WriteColorField(w, "border", p.border);
    WriteColorField(w, "borderHover", p.borderHover);
    WriteColorField(w, "borderSubtle", p.borderSubtle);
    WriteColorField(w, "focusRing", p.focusRing);
    WriteColorField(w, "textPrimary", p.textPrimary);
    WriteColorField(w, "textSecondary", p.textSecondary);
    WriteColorField(w, "textMuted", p.textMuted);
    WriteColorField(w, "textDisabled", p.textDisabled);
    WriteColorField(w, "inputBackground", p.inputBackground);
    WriteColorField(w, "inputBorder", p.inputBorder);
    WriteColorField(w, "caret", p.caret);
    WriteColorField(w, "controlTrack", p.controlTrack);
    WriteColorField(w, "controlTrackHover", p.controlTrackHover);
    WriteColorField(w, "controlKnob", p.controlKnob);
    WriteColorField(w, "controlKnobHover", p.controlKnobHover);
    WriteColorField(w, "controlKnobActive", p.controlKnobActive);
    WriteColorField(w, "accent", p.accent);
    WriteColorField(w, "accentHover", p.accentHover);
    WriteColorField(w, "accentText", p.accentText);
    w.end_object();
}

[[nodiscard]] bool ReadPalette(ValueView v, ThemePalette& p) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    return ReadColorField(v, "background", p.background) &&
           ReadColorField(v, "surface", p.surface) &&
           ReadColorField(v, "surfaceHover", p.surfaceHover) &&
           ReadColorField(v, "surfaceActive", p.surfaceActive) &&
           ReadColorField(v, "surfaceElevated", p.surfaceElevated) &&
           ReadColorField(v, "border", p.border) &&
           ReadColorField(v, "borderHover", p.borderHover) &&
           ReadColorField(v, "borderSubtle", p.borderSubtle) &&
           ReadColorField(v, "focusRing", p.focusRing) &&
           ReadColorField(v, "textPrimary", p.textPrimary) &&
           ReadColorField(v, "textSecondary", p.textSecondary) &&
           ReadColorField(v, "textMuted", p.textMuted) &&
           ReadColorField(v, "textDisabled", p.textDisabled) &&
           ReadColorField(v, "inputBackground", p.inputBackground) &&
           ReadColorField(v, "inputBorder", p.inputBorder) &&
           ReadColorField(v, "caret", p.caret) &&
           ReadColorField(v, "controlTrack", p.controlTrack) &&
           ReadColorField(v, "controlTrackHover", p.controlTrackHover) &&
           ReadColorField(v, "controlKnob", p.controlKnob) &&
           ReadColorField(v, "controlKnobHover", p.controlKnobHover) &&
           ReadColorField(v, "controlKnobActive", p.controlKnobActive) &&
           ReadColorField(v, "accent", p.accent) &&
           ReadColorField(v, "accentHover", p.accentHover) &&
           ReadColorField(v, "accentText", p.accentText);
}

void WriteSyntaxPalette(Writer& w, const SyntaxPalette& s) {
    w.key("syntax");
    w.begin_object();
    WriteColorField(w, "keyword", s.keyword);
    WriteColorField(w, "type", s.type);
    WriteColorField(w, "function", s.function);
    WriteColorField(w, "string", s.string);
    WriteColorField(w, "number", s.number);
    WriteColorField(w, "comment", s.comment);
    WriteColorField(w, "preprocessor", s.preprocessor);
    WriteColorField(w, "punctuation", s.punctuation);
    WriteColorField(w, "identifier", s.identifier);
    WriteColorField(w, "lineHighlight", s.lineHighlight);
    WriteColorField(w, "selectionBg", s.selectionBg);
    WriteColorField(w, "editorBg", s.editorBg);
    WriteColorField(w, "gutterBg", s.gutterBg);
    w.end_object();
}

[[nodiscard]] bool ReadSyntaxPalette(ValueView v, SyntaxPalette& s) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    return ReadColorField(v, "keyword", s.keyword) &&
           ReadColorField(v, "type", s.type) &&
           ReadColorField(v, "function", s.function) &&
           ReadColorField(v, "string", s.string) &&
           ReadColorField(v, "number", s.number) &&
           ReadColorField(v, "comment", s.comment) &&
           ReadColorField(v, "preprocessor", s.preprocessor) &&
           ReadColorField(v, "punctuation", s.punctuation) &&
           ReadColorField(v, "identifier", s.identifier) &&
           ReadColorField(v, "lineHighlight", s.lineHighlight) &&
           ReadColorField(v, "selectionBg", s.selectionBg) &&
           ReadColorField(v, "editorBg", s.editorBg) &&
           ReadColorField(v, "gutterBg", s.gutterBg);
}

void WriteVariants(Writer& w, const keel::StaticArray<VariantColors, 9>& variants) {
    w.key("variants");
    w.begin_object();
    for (keel::usize i = 0u; i < variants.size(); ++i) {
        w.key(kVariantKeys[i]);
        w.begin_object();
        WriteColorField(w, "bg", variants[i].bg);
        WriteColorField(w, "bgHover", variants[i].bgHover);
        WriteColorField(w, "bgActive", variants[i].bgActive);
        WriteColorField(w, "text", variants[i].text);
        WriteColorField(w, "border", variants[i].border);
        w.field("borderWidth", variants[i].borderWidth);
        w.end_object();
    }
    w.end_object();
}

[[nodiscard]] bool ReadVariantEntry(ValueView v, VariantColors& dst) noexcept {
    if (!v.is_object()) return false;
    return ReadColorField(v, "bg", dst.bg) &&
           ReadColorField(v, "bgHover", dst.bgHover) &&
           ReadColorField(v, "bgActive", dst.bgActive) &&
           ReadColorField(v, "text", dst.text) &&
           ReadColorField(v, "border", dst.border) &&
           ReadFloatField(v, "borderWidth", dst.borderWidth);
}

[[nodiscard]] bool ReadVariants(ValueView v, keel::StaticArray<VariantColors, 9>& variants) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    for (keel::usize i = 0u; i < variants.size(); ++i) {
        const ValueView item = v[kVariantKeys[i]];
        if (item.exists() && !ReadVariantEntry(item, variants[i])) return false;
    }
    return true;
}

void WriteFloatScale6(Writer& w, keel::StringRef name, const keel::StaticArray<keel::f32, 6>& arr) {
    w.key(name);
    w.begin_object();
    for (keel::usize i = 0u; i < arr.size(); ++i) {
        w.field(kSizeKeys[i], arr[i]);
    }
    w.end_object();
}

[[nodiscard]] bool ReadFloatScale6(ValueView v, keel::StaticArray<keel::f32, 6>& arr) noexcept {
    if (!v.exists()) return true;
    if (v.is_array()) {
        if (v.size() > arr.size()) return false;
        for (keel::usize i = 0u; i < v.size(); ++i) {
            const auto f = v[i].as_f32();
            if (!f.has_value() || !keel::is_finite(*f)) return false;
            arr[i] = *f;
        }
        return true;
    }
    if (v.is_object()) {
        for (keel::usize i = 0u; i < arr.size(); ++i) {
            if (!ReadFloatField(v, kSizeKeys[i], arr[i])) return false;
        }
        return true;
    }
    return false;
}

void WriteTypography(Writer& w, const keel::StaticArray<TypographyMetrics, 18>& typo) {
    w.key("typography");
    w.begin_object();
    for (keel::usize i = 0u; i < typo.size(); ++i) {
        w.key(kTextRoleKeys[i]);
        w.begin_object();
        w.field("fontSize", typo[i].fontSize);
        w.field("lineHeight", typo[i].lineHeight);
        w.field("isMonospace", typo[i].isMonospace);
        w.end_object();
    }
    w.end_object();
}

[[nodiscard]] bool ReadTypography(ValueView v, keel::StaticArray<TypographyMetrics, 18>& typo) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return false;
    for (keel::usize i = 0u; i < typo.size(); ++i) {
        const ValueView item = v[kTextRoleKeys[i]];
        if (!item.exists()) continue;
        if (!item.is_object()) return false;
        if (!ReadFloatField(item, "fontSize", typo[i].fontSize) ||
            !ReadFloatField(item, "lineHeight", typo[i].lineHeight) ||
            !ReadBoolField(item, "isMonospace", typo[i].isMonospace)) {
            return false;
        }
    }
    return true;
}

template <typename T, keel::usize N, typename WriteElemFn>
void WriteKeyedTable(
    Writer& w,
    keel::StringRef sectionName,
    const keel::StaticArray<keel::StringRef, N>& keys,
    const keel::StaticArray<T, N>& table,
    WriteElemFn writeElem
) {
    w.key(sectionName);
    w.begin_object();
    for (keel::usize i = 0u; i < N; ++i) {
        w.key(keys[i]);
        w.begin_object();
        writeElem(w, table[i]);
        w.end_object();
    }
    w.end_object();
}

template <typename T, keel::usize N, typename ReadElemFn>
[[nodiscard]] bool ReadKeyedTable(
    ValueView v,
    const keel::StaticArray<keel::StringRef, N>& keys,
    keel::StaticArray<T, N>& table,
    ReadElemFn readElem
) noexcept {
    if (!v.exists()) return true;
    if (v.is_array()) {
        if (v.size() > N) return false;
        for (keel::usize i = 0u; i < v.size(); ++i) {
            if (!v[i].is_object() || !readElem(v[i], table[i])) return false;
        }
        return true;
    }
    if (v.is_object()) {
        for (keel::usize i = 0u; i < N; ++i) {
            const ValueView item = v[keys[i]];
            if (!item.exists()) continue;
            if (!item.is_object() || !readElem(item, table[i])) return false;
        }
        return true;
    }
    return false;
}

} // namespace

// ==============================================================================
// ThemeSpec JSON API
// ==============================================================================

keel::String ThemeSpec::ToJson(bool pretty) const {
    keel::String out;
    out.reserve(512u);
    const WriteOptions opts = pretty ? WriteOptions::pretty_print(2u) : WriteOptions::compact();
    Writer w(out, opts);

    w.begin_object();
    w.field("base", PresetJsonKey(base));
    if (mode.has_value()) {
        w.field("mode", ModeJsonKey(*mode));
    }
    if (chrome.has_value()) {
        w.field("chrome", ChromeStyleJsonKey(*chrome));
    }
    if (fillStyle.has_value()) {
        w.field("fillStyle", FillStyleJsonKey(*fillStyle));
    }
    if (syntaxPreset != SyntaxPreset::Auto) {
        w.field("syntaxPreset", SyntaxPresetJsonKey(syntaxPreset));
    }
    if (accent.has_value()) WriteColorField(w, "accent", *accent);
    if (neutral.has_value()) WriteColorField(w, "neutral", *neutral);
    if (background.has_value()) WriteColorField(w, "background", *background);
    if (surface.has_value()) WriteColorField(w, "surface", *surface);
    if (border.has_value()) WriteColorField(w, "border", *border);
    if (textPrimary.has_value()) WriteColorField(w, "textPrimary", *textPrimary);
    if (success.has_value()) WriteColorField(w, "success", *success);
    if (warning.has_value()) WriteColorField(w, "warning", *warning);
    if (danger.has_value()) WriteColorField(w, "danger", *danger);
    if (info.has_value()) WriteColorField(w, "info", *info);

    if (scrollbarChrome.has_value()) {
        w.field("scrollbarChrome", ScrollbarChromeJsonKey(*scrollbarChrome));
    }
    if (scrollbarWidth.has_value()) {
        w.field("scrollbarWidth", *scrollbarWidth);
    }
    if (sliderThumb.has_value()) {
        w.field("sliderThumb", SliderThumbJsonKey(*sliderThumb));
    }
    if (sliderTrackStyle.has_value()) {
        w.field("sliderTrackStyle", SliderTrackStyleJsonKey(*sliderTrackStyle));
    }
    if (sliderTickStyle.has_value()) {
        w.field("sliderTickStyle", SliderTickStyleJsonKey(*sliderTickStyle));
    }
    if (sliderTrackCaps.has_value()) {
        w.field("sliderTrackCaps", SliderTrackCapsJsonKey(*sliderTrackCaps));
    }
    if (sliderTrackHeight.has_value()) {
        w.field("sliderTrackHeight", *sliderTrackHeight);
    }
    if (sliderThumbSize.has_value()) {
        w.field("sliderThumbSize", *sliderThumbSize);
    }

    w.field("surfaceContrast", surfaceContrast);
    w.field("radiusScale", radiusScale);
    w.field("spacingScale", spacingScale);
    w.field("fontScale", fontScale);
    w.field("lineHeightMultiplier", lineHeightMultiplier);
    w.field("borderScale", borderScale);
    w.field("shadowIntensity", shadowIntensity);
    w.field("focusRingWidth", focusRingWidth);
    w.field("disabledOpacity", disabledOpacity);
    w.field("animationScale", animationScale);
    if (windowCorners != WindowCornerStyle::Auto) {
        w.field("windowCorners", WindowCornerStyleName(windowCorners));
    }
    w.field("shellStyle", ShellStyleJsonKey(shellStyle));
    w.end_object();
    w.finish();
    return out;
}

keel::Result<ThemeSpec, keel::json::JsonError> ThemeSpec::FromJsonWithError(keel::StringRef jsonText) noexcept {
    auto docRes = keel::json::parse(jsonText, ParseOptions::jsonc());
    if (docRes.is_err()) {
        return docRes.error();
    }
    return ParseThemeSpecFromObject(docRes->root(), /*strictEnums=*/false);
}

keel::Optional<ThemeSpec> ThemeSpec::FromJson(keel::StringRef json) noexcept {
    auto res = FromJsonWithError(json);
    if (res.is_err()) {
        return keel::kNullOpt;
    }
    return res.value();
}

keel::Result<ThemeSpec, keel::json::JsonError> ThemeSpec::LoadJsonFile(keel::StringRef path) noexcept {
    auto textRes = keel::fs_read_text(path);
    if (textRes.is_err()) {
        return JsonError(JsonErrorCode::IoError, 0u, 1u, 1u, textRes.error().os_error);
    }
    return FromJsonWithError(textRes->as_ref());
}

keel::Error ThemeSpec::SaveJsonFile(keel::StringRef path, bool pretty) const noexcept {
    keel::String text = ToJson(pretty);
    if (pretty && !text.ends_with('\n')) {
        text.push_back('\n');
    }
    return keel::fs_write_text_atomic(path, text.as_ref());
}

// ==============================================================================
// UiTheme Full Cascading JSON / JSONC API
// ==============================================================================

keel::String UiTheme::ToJson(bool pretty) const {
    keel::String out;
    out.reserve(8192u);
    const WriteOptions opts = pretty ? WriteOptions::pretty_print(2u) : WriteOptions::compact();
    Writer w(out, opts);

    w.begin_object();

    // 0. Top-level metadata & global scalars
    w.field("preset", PresetJsonKey(preset));
    w.field("mode", ModeJsonKey(mode));
    w.field("shellStyle", ShellStyleJsonKey(shellStyle));
    w.field("chromeStyle", ChromeStyleJsonKey(chromeStyle));
    w.field("fillStyle", FillStyleJsonKey(fillStyle));
    w.field("syntaxPreset", SyntaxPresetJsonKey(syntaxPreset));
    w.field("lineHeightMultiplier", lineHeightMultiplier);
    w.field("focusRingWidth", focusRingWidth);
    w.field("disabledOpacity", disabledOpacity);
    w.field("borderScale", borderScale);
    w.field("animationScale", animationScale);
    w.field("shadowsEnabled", shadowsEnabled);

    // 1. Shell, shadows, bevel, chrome tokens, scrollbar & slider style tokens
    WriteShellMetrics(w, shell);
    WriteShadows(w, shadows);
    WriteBevelPalette(w, bevel);
    WriteChromeTokens(w, chrome);
    WriteScrollbarStyle(w, scrollbarStyle);
    WriteSliderStyle(w, sliderStyle);

    // 2. Color palettes & semantic state variants
    WritePalette(w, palette);
    WriteSyntaxPalette(w, syntax);
    WriteVariants(w, variants);

    // 3. Layout scales & typography matrix
    WriteFloatScale6(w, "spacing", spacing);
    WriteFloatScale6(w, "radius", radius);
    WriteTypography(w, typography);

    // 4. Component & widget metric tables
    WriteKeyedTable(w, "metrics", kSizeKeys, metrics, [](Writer& wr, const ComponentMetrics& m) {
        wr.field("defaultHeight", m.defaultHeight);
        wr.field("fontSize", m.fontSize);
        wr.field("companionFontSize", m.companionFontSize);
        wr.field("descFontSize", m.descFontSize);
        wr.field("paddingX", m.paddingX);
        wr.field("paddingY", m.paddingY);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("iconSize", m.iconSize);
        wr.field("minWidth", m.minWidth);
        wr.field("defaultWidth", m.defaultWidth);
        wr.field("badgeFontSize", m.badgeFontSize);
        wr.field("itemGap", m.itemGap);
        wr.field("badgeGap", m.badgeGap);
        wr.field("lineGap", m.lineGap);
    });

    WriteKeyedTable(w, "scrollbars", kSizeKeys, scrollbars, [](Writer& wr, const ScrollbarMetrics& m) {
        wr.field("trackWidth", m.trackWidth);
        wr.field("minThumbLength", m.minThumbLength);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("scrollStep", m.scrollStep);
        wr.field("margin", m.margin);
        wr.field("gutter", m.gutter);
    });

    WriteKeyedTable(w, "carousels", kSizeKeys, carousels, [](Writer& wr, const CarouselMetrics& m) {
        wr.field("arrowButtonSize", m.arrowButtonSize);
        wr.field("iconSize", m.iconSize);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("margin", m.margin);
        wr.field("gap", m.gap);
        wr.field("gutter", m.gutter);
        wr.field("scrollStep", m.scrollStep);
    });

    WriteKeyedTable(w, "switches", kSizeKeys, switches, [](Writer& wr, const SwitchMetrics& m) {
        WriteVec2Field(wr, "trackSize", m.trackSize);
        wr.field("knobDiameter", m.knobDiameter);
        wr.field("knobPadding", m.knobPadding);
        wr.field("gap", m.gap);
        wr.field("labelGap", m.labelGap);
        wr.field("descGap", m.descGap);
    });

    WriteKeyedTable(w, "checkboxes", kSizeKeys, checkboxes, [](Writer& wr, const CheckboxMetrics& m) {
        wr.field("boxSize", m.boxSize);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("gap", m.gap);
        wr.field("labelGap", m.labelGap);
        wr.field("descGap", m.descGap);
        wr.field("strokeWidth", m.strokeWidth);
    });

    WriteKeyedTable(w, "inputs", kSizeKeys, inputs, [](Writer& wr, const InputFieldMetrics& m) {
        wr.field("defaultHeight", m.defaultHeight);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("paddingX", m.paddingX);
        wr.field("labelGap", m.labelGap);
        wr.field("descGap", m.descGap);
        wr.field("strokeWidth", m.strokeWidth);
        wr.field("iconSize", m.iconSize);
        wr.field("defaultWidth", m.defaultWidth);
        wr.field("minWidth", m.minWidth);
    });

    WriteKeyedTable(w, "selects", kSizeKeys, selects, [](Writer& wr, const SelectMetrics& m) {
        wr.field("defaultHeight", m.defaultHeight);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("paddingX", m.paddingX);
        wr.field("labelGap", m.labelGap);
        wr.field("descGap", m.descGap);
        wr.field("strokeWidth", m.strokeWidth);
        wr.field("iconSize", m.iconSize);
        wr.field("itemHeight", m.itemHeight);
        wr.field("defaultWidth", m.defaultWidth);
        wr.field("minWidth", m.minWidth);
    });

    WriteKeyedTable(w, "headings", kHeadingKeys, headings, [](Writer& wr, const HeadingMetrics& m) {
        wr.field("titleFontSize", m.titleFontSize);
        wr.field("subtitleFontSize", m.subtitleFontSize);
        wr.field("badgeFontSize", m.badgeFontSize);
        wr.field("iconSize", m.iconSize);
        wr.field("gap", m.gap);
        wr.field("badgeGap", m.badgeGap);
        wr.field("lineGap", m.lineGap);
    });

    WriteKeyedTable(w, "sliders", kSizeKeys, sliders, [](Writer& wr, const SliderMetrics& m) {
        wr.field("defaultHeight", m.defaultHeight);
        wr.field("trackHeight", m.trackHeight);
        wr.field("thumbSize", m.thumbSize);
        wr.field("cornerRadius", m.cornerRadius);
        wr.field("tickSize", m.tickSize);
        wr.field("labelGap", m.labelGap);
        wr.field("tickGap", m.tickGap);
        wr.field("descGap", m.descGap);
        wr.field("defaultWidth", m.defaultWidth);
    });

    w.end_object();
    w.finish();
    return out;
}

keel::Result<UiTheme, keel::json::JsonError> UiTheme::FromJsonWithError(keel::StringRef jsonText) noexcept {
    auto docRes = keel::json::parse(jsonText, ParseOptions::jsonc());
    if (docRes.is_err()) {
        return docRes.error();
    }

    const ValueView root = docRes->root();
    if (!root.is_object()) {
        return JsonError(JsonErrorCode::UnexpectedToken, 0u, 1u, 1u, 0);
    }

    // Layer 1: Compile generative ThemeSpec recipe first (strict validation on enum names)
    auto specRes = ParseThemeSpecFromObject(root, /*strictEnums=*/true);
    if (specRes.is_err()) {
        return specRes.error();
    }
    UiTheme theme = UiTheme::Build(specRes.value());

    // Exact top-level scalar overrides (unclamped so full ToJson() round-trips bit-identically)
    if (!ReadFloatField(root, "lineHeightMultiplier", theme.lineHeightMultiplier) ||
        !ReadFloatField(root, "focusRingWidth", theme.focusRingWidth) ||
        !ReadFloatField(root, "disabledOpacity", theme.disabledOpacity) ||
        !ReadFloatField(root, "borderScale", theme.borderScale) ||
        !ReadFloatField(root, "animationScale", theme.animationScale) ||
        !ReadBoolField(root, "shadowsEnabled", theme.shadowsEnabled)) {
        return JsonError(JsonErrorCode::InvalidNumber, 0u, 1u, 1u, 0);
    }

    // Layer 2: Cascading fine-grained section overrides
    const ValueView chromeObj = root["chromeTokens"].exists()
        ? root["chromeTokens"]
        : (root["chrome"].is_object() ? root["chrome"] : ValueView{});
    const ValueView scrollbarObj = root["scrollbarStyle"].exists()
        ? root["scrollbarStyle"]
        : (root["scrollbar"].is_object() ? root["scrollbar"] : ValueView{});
    const ValueView sliderObj = root["sliderStyle"].exists()
        ? root["sliderStyle"]
        : (root["slider"].is_object() ? root["slider"] : ValueView{});

    // If user customized chromeTokens without explicitly specifying scrollbarStyle/sliderStyle,
    // sync derived tokens first, then apply explicit scrollbarStyle/sliderStyle & metric tables.
    if (chromeObj.exists()) {
        ChromeTokens ct = theme.chrome;
        if (!ReadChromeTokens(chromeObj, ct)) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
        if (!scrollbarObj.exists() && !root["scrollbars"].exists()) {
            theme.SetChromeTokens(ct);
        } else {
            theme.chrome = ct;
        }
    }

    if (scrollbarObj.exists()) {
        ScrollbarStyleTokens sb = theme.scrollbarStyle;
        if (!ReadScrollbarStyle(scrollbarObj, sb)) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
        if (!root["scrollbars"].exists()) {
            theme.SetScrollbarStyle(sb);
        } else {
            theme.scrollbarStyle = sb;
        }
    }

    if (sliderObj.exists()) {
        SliderStyleTokens sl = theme.sliderStyle;
        if (!ReadSliderStyle(sliderObj, sl)) {
            return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
        }
        if (!root["sliders"].exists()) {
            theme.SetSliderStyle(sl);
        } else {
            theme.sliderStyle = sl;
        }
    }

    if (!ReadShellMetrics(root["shell"], theme.shell) ||
        !ReadShadows(root["shadows"], theme.shadows) ||
        !ReadBevelPalette(root["bevel"], theme.bevel) ||
        !ReadPalette(root["palette"], theme.palette) ||
        !ReadSyntaxPalette(root["syntax"], theme.syntax) ||
        !ReadVariants(root["variants"], theme.variants) ||
        !ReadFloatScale6(root["spacing"], theme.spacing) ||
        !ReadFloatScale6(root["radius"], theme.radius) ||
        !ReadTypography(root["typography"], theme.typography)) {
        return JsonError(JsonErrorCode::InvalidLiteral, 0u, 1u, 1u, 0);
    }

    const bool okMetrics = ReadKeyedTable(root["metrics"], kSizeKeys, theme.metrics, [](ValueView v, ComponentMetrics& m) {
        return ReadFloatField(v, "defaultHeight", m.defaultHeight) &&
               ReadFloatField(v, "fontSize", m.fontSize) &&
               ReadFloatField(v, "companionFontSize", m.companionFontSize) &&
               ReadFloatField(v, "descFontSize", m.descFontSize) &&
               ReadFloatField(v, "paddingX", m.paddingX) &&
               ReadFloatField(v, "paddingY", m.paddingY) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "iconSize", m.iconSize) &&
               ReadFloatField(v, "minWidth", m.minWidth) &&
               ReadFloatField(v, "defaultWidth", m.defaultWidth) &&
               ReadFloatField(v, "badgeFontSize", m.badgeFontSize) &&
               ReadFloatField(v, "itemGap", m.itemGap) &&
               ReadFloatField(v, "badgeGap", m.badgeGap) &&
               ReadFloatField(v, "lineGap", m.lineGap);
    });

    const bool okScrollbars = ReadKeyedTable(root["scrollbars"], kSizeKeys, theme.scrollbars, [](ValueView v, ScrollbarMetrics& m) {
        return ReadFloatField(v, "trackWidth", m.trackWidth) &&
               ReadFloatField(v, "minThumbLength", m.minThumbLength) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "scrollStep", m.scrollStep) &&
               ReadFloatField(v, "margin", m.margin) &&
               ReadFloatField(v, "gutter", m.gutter);
    });

    const bool okCarousels = ReadKeyedTable(root["carousels"], kSizeKeys, theme.carousels, [](ValueView v, CarouselMetrics& m) {
        return ReadFloatField(v, "arrowButtonSize", m.arrowButtonSize) &&
               ReadFloatField(v, "iconSize", m.iconSize) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "margin", m.margin) &&
               ReadFloatField(v, "gap", m.gap) &&
               ReadFloatField(v, "gutter", m.gutter) &&
               ReadFloatField(v, "scrollStep", m.scrollStep);
    });

    const bool okSwitches = ReadKeyedTable(root["switches"], kSizeKeys, theme.switches, [](ValueView v, SwitchMetrics& m) {
        return ReadVec2Field(v, "trackSize", m.trackSize) &&
               ReadFloatField(v, "knobDiameter", m.knobDiameter) &&
               ReadFloatField(v, "knobPadding", m.knobPadding) &&
               ReadFloatField(v, "gap", m.gap) &&
               ReadFloatField(v, "labelGap", m.labelGap) &&
               ReadFloatField(v, "descGap", m.descGap);
    });

    const bool okCheckboxes = ReadKeyedTable(root["checkboxes"], kSizeKeys, theme.checkboxes, [](ValueView v, CheckboxMetrics& m) {
        return ReadFloatField(v, "boxSize", m.boxSize) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "gap", m.gap) &&
               ReadFloatField(v, "labelGap", m.labelGap) &&
               ReadFloatField(v, "descGap", m.descGap) &&
               ReadFloatField(v, "strokeWidth", m.strokeWidth);
    });

    const bool okInputs = ReadKeyedTable(root["inputs"], kSizeKeys, theme.inputs, [](ValueView v, InputFieldMetrics& m) {
        return ReadFloatField(v, "defaultHeight", m.defaultHeight) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "paddingX", m.paddingX) &&
               ReadFloatField(v, "labelGap", m.labelGap) &&
               ReadFloatField(v, "descGap", m.descGap) &&
               ReadFloatField(v, "strokeWidth", m.strokeWidth) &&
               ReadFloatField(v, "iconSize", m.iconSize) &&
               ReadFloatField(v, "defaultWidth", m.defaultWidth) &&
               ReadFloatField(v, "minWidth", m.minWidth);
    });

    const bool okSelects = ReadKeyedTable(root["selects"], kSizeKeys, theme.selects, [](ValueView v, SelectMetrics& m) {
        return ReadFloatField(v, "defaultHeight", m.defaultHeight) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "paddingX", m.paddingX) &&
               ReadFloatField(v, "labelGap", m.labelGap) &&
               ReadFloatField(v, "descGap", m.descGap) &&
               ReadFloatField(v, "strokeWidth", m.strokeWidth) &&
               ReadFloatField(v, "iconSize", m.iconSize) &&
               ReadFloatField(v, "itemHeight", m.itemHeight) &&
               ReadFloatField(v, "defaultWidth", m.defaultWidth) &&
               ReadFloatField(v, "minWidth", m.minWidth);
    });

    const bool okHeadings = ReadKeyedTable(root["headings"], kHeadingKeys, theme.headings, [](ValueView v, HeadingMetrics& m) {
        return ReadFloatField(v, "titleFontSize", m.titleFontSize) &&
               ReadFloatField(v, "subtitleFontSize", m.subtitleFontSize) &&
               ReadFloatField(v, "badgeFontSize", m.badgeFontSize) &&
               ReadFloatField(v, "iconSize", m.iconSize) &&
               ReadFloatField(v, "gap", m.gap) &&
               ReadFloatField(v, "badgeGap", m.badgeGap) &&
               ReadFloatField(v, "lineGap", m.lineGap);
    });

    const bool okSliders = ReadKeyedTable(root["sliders"], kSizeKeys, theme.sliders, [](ValueView v, SliderMetrics& m) {
        return ReadFloatField(v, "defaultHeight", m.defaultHeight) &&
               ReadFloatField(v, "trackHeight", m.trackHeight) &&
               ReadFloatField(v, "thumbSize", m.thumbSize) &&
               ReadFloatField(v, "cornerRadius", m.cornerRadius) &&
               ReadFloatField(v, "tickSize", m.tickSize) &&
               ReadFloatField(v, "labelGap", m.labelGap) &&
               ReadFloatField(v, "tickGap", m.tickGap) &&
               ReadFloatField(v, "descGap", m.descGap) &&
               ReadFloatField(v, "defaultWidth", m.defaultWidth);
    });

    if (!okMetrics || !okScrollbars || !okCarousels || !okSwitches || !okCheckboxes ||
        !okInputs || !okSelects || !okHeadings || !okSliders) {
        return JsonError(JsonErrorCode::InvalidNumber, 0u, 1u, 1u, 0);
    }

    return theme;
}

keel::Optional<UiTheme> UiTheme::FromJson(keel::StringRef jsonText) noexcept {
    auto res = FromJsonWithError(jsonText);
    if (res.is_err()) {
        return keel::kNullOpt;
    }
    return res.value();
}

keel::Result<UiTheme, keel::json::JsonError> UiTheme::LoadJsonFile(keel::StringRef path) noexcept {
    auto textRes = keel::fs_read_text(path);
    if (textRes.is_err()) {
        return JsonError(JsonErrorCode::IoError, 0u, 1u, 1u, textRes.error().os_error);
    }
    return FromJsonWithError(textRes->as_ref());
}

keel::Error UiTheme::SaveJsonFile(keel::StringRef path, bool pretty) const noexcept {
    keel::String text = ToJson(pretty);
    if (pretty && !text.ends_with('\n')) {
        text.push_back('\n');
    }
    return keel::fs_write_text_atomic(path, text.as_ref());
}

keel::Optional<UiTheme> UiTheme::LoadJsonAsset(keel::StringRef virtualPath) noexcept {
    const auto asset = Assets::Find(virtualPath);
    if (!asset.has_value() || asset->Empty()) {
        return keel::kNullOpt;
    }
    return FromJson(asset->AsStringView());
}

} // namespace guikit
