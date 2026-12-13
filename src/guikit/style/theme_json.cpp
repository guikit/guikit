#include "guikit/style/theme.hpp"
#include "guikit/style/theme_spec.hpp"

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

struct ReadCtx {
    keel::StringRef src{};
    JsonError err{};

    [[nodiscard]] bool fail(ValueView v, JsonErrorCode code) noexcept {
        err = v.exists() ? v.error_at(code, src) : keel::json::make_error_at(code, src, 0u);
        return false;
    }
};

[[nodiscard]] constexpr bool SameF(keel::f32 a, keel::f32 b) noexcept {
    return keel::abs(a - b) <= 1e-6f;
}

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

void WriteColorDiff(Writer& w, keel::StringRef name, Color c, Color ref) {
    if (c != ref) WriteColorField(w, name, c);
}

void WriteFloatDiff(Writer& w, keel::StringRef name, keel::f32 v, keel::f32 ref) {
    if (!SameF(v, ref)) w.field(name, v);
}

void WriteBoolDiff(Writer& w, keel::StringRef name, bool v, bool ref) {
    if (v != ref) w.field(name, v);
}

[[nodiscard]] bool ReadColorField(ReadCtx& ctx, ValueView obj, keel::StringRef name, Color& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    const auto parsed = ParseColorView(field);
    if (!parsed.has_value()) return ctx.fail(field, JsonErrorCode::InvalidLiteral);
    target = *parsed;
    return true;
}

[[nodiscard]] bool ReadOptColorField(ReadCtx& ctx, ValueView obj, keel::StringRef name, keel::Optional<Color>& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists() || field.is_null()) return true;
    const auto parsed = ParseColorView(field);
    if (!parsed.has_value()) return ctx.fail(field, JsonErrorCode::InvalidLiteral);
    target = *parsed;
    return true;
}

[[nodiscard]] bool ReadFloatField(ReadCtx& ctx, ValueView obj, keel::StringRef name, keel::f32& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    const auto v = field.as_f32();
    if (!v.has_value() || !keel::is_finite(*v)) return ctx.fail(field, JsonErrorCode::InvalidNumber);
    target = *v;
    return true;
}

[[nodiscard]] bool ReadBoolField(ReadCtx& ctx, ValueView obj, keel::StringRef name, bool& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    const auto v = field.as_bool();
    if (!v.has_value()) return ctx.fail(field, JsonErrorCode::InvalidLiteral);
    target = *v;
    return true;
}

[[nodiscard]] bool ReadVec2Field(ReadCtx& ctx, ValueView obj, keel::StringRef name, Vec2& target) noexcept {
    const ValueView field = obj[name];
    if (!field.exists()) return true;
    if (field.is_array() && field.size() == 2u) {
        const auto x = field[0u].as_f32();
        const auto y = field[1u].as_f32();
        if (!x.has_value() || !keel::is_finite(*x)) return ctx.fail(field[0u], JsonErrorCode::InvalidNumber);
        if (!y.has_value() || !keel::is_finite(*y)) return ctx.fail(field[1u], JsonErrorCode::InvalidNumber);
        target = Vec2(*x, *y);
        return true;
    }
    if (field.is_object()) {
        return ReadFloatField(ctx, field, "x", target.x) && ReadFloatField(ctx, field, "y", target.y);
    }
    return ctx.fail(field, JsonErrorCode::UnexpectedToken);
}

void WriteVec2Field(Writer& w, keel::StringRef name, Vec2 v) {
    w.key(name);
    w.begin_object();
    w.field("x", v.x);
    w.field("y", v.y);
    w.end_object();
}

void WriteVec2Diff(Writer& w, keel::StringRef name, Vec2 v, Vec2 ref) {
    if (!SameF(v.x, ref.x) || !SameF(v.y, ref.y)) {
        WriteVec2Field(w, name, v);
    }
}

// ==============================================================================
// Enum String Tables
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
        case ThemePreset::Pulse:             return "Pulse";
        case ThemePreset::PulseLight:        return "PulseLight";
        case ThemePreset::Classic98:         return "Classic98";
        case ThemePreset::Commander:         return "Commander";
    }
    return "Dark";
}

[[nodiscard]] keel::Optional<ThemePreset> ParsePresetKey(keel::StringRef s) noexcept {
    if (EqKey(s, "PulseDark")) {
        return ThemePreset::Pulse;
    }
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
        case ChromeStyle::Terminal:  return "Terminal";
    }
    return "Modern";
}

[[nodiscard]] keel::Optional<ChromeStyle> ParseChromeStyleKey(keel::StringRef s) noexcept {
    if (EqKey(s, "TextMode") || EqKey(s, "Text Mode")) {
        return ChromeStyle::Terminal;
    }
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

[[nodiscard]] keel::StringRef TypefaceJsonKey(UiTypeface f) noexcept {
    return UiTypefaceName(f);
}

[[nodiscard]] keel::Optional<UiTypeface> ParseTypefaceKey(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < kUiTypefaceCount; ++i) {
        const auto f = keel::from_underlying<UiTypeface>(i);
        if (EqKey(s, UiTypefaceName(f))) {
            return f;
        }
    }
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
        case FrameTreatment::BoxLine:         return "BoxLine";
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
    if (EqKey(s, "BoxLine")) return FrameTreatment::BoxLine;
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
        case FieldButtonStyle::Glyph:    return "Glyph";
    }
    return "Ghost";
}

[[nodiscard]] keel::Optional<FieldButtonStyle> ParseFieldButtonKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Ghost")) return FieldButtonStyle::Ghost;
    if (EqKey(s, "Framed")) return FieldButtonStyle::Framed;
    if (EqKey(s, "Raised3D")) return FieldButtonStyle::Raised3D;
    if (EqKey(s, "Glyph")) return FieldButtonStyle::Glyph;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef FocusStyleJsonKey(FocusStyle f) noexcept {
    switch (f) {
        case FocusStyle::OuterRing:    return "OuterRing";
        case FocusStyle::InnerFrame:   return "InnerFrame";
        case FocusStyle::BorderAccent: return "BorderAccent";
        case FocusStyle::ColorOnly:    return "ColorOnly";
    }
    return "OuterRing";
}

[[nodiscard]] keel::Optional<FocusStyle> ParseFocusStyleKey(keel::StringRef s) noexcept {
    if (EqKey(s, "OuterRing")) return FocusStyle::OuterRing;
    if (EqKey(s, "InnerFrame")) return FocusStyle::InnerFrame;
    if (EqKey(s, "BorderAccent")) return FocusStyle::BorderAccent;
    if (EqKey(s, "ColorOnly")) return FocusStyle::ColorOnly;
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
        case CheckControlStyle::Glyph:        return "Glyph";
    }
    return "FilledAccent";
}

[[nodiscard]] keel::Optional<CheckControlStyle> ParseCheckControlKey(keel::StringRef s) noexcept {
    if (EqKey(s, "FilledAccent")) return CheckControlStyle::FilledAccent;
    if (EqKey(s, "SunkenInk")) return CheckControlStyle::SunkenInk;
    if (EqKey(s, "Glyph")) return CheckControlStyle::Glyph;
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
    switch (p) {
        case ProgressFillStyle::Smooth:    return "Smooth";
        case ProgressFillStyle::Segmented: return "Segmented";
        case ProgressFillStyle::Blocks:    return "Blocks";
    }
    return "Smooth";
}

[[nodiscard]] keel::Optional<ProgressFillStyle> ParseProgressFillKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Smooth")) return ProgressFillStyle::Smooth;
    if (EqKey(s, "Segmented")) return ProgressFillStyle::Segmented;
    if (EqKey(s, "Blocks")) return ProgressFillStyle::Blocks;
    return keel::kNullOpt;
}

[[nodiscard]] keel::StringRef TabBarChromeJsonKey(TabBarChrome t) noexcept {
    switch (t) {
        case TabBarChrome::Modern:    return "Modern";
        case TabBarChrome::Classic3D: return "Classic3D";
        case TabBarChrome::Bracket:   return "Bracket";
    }
    return "Modern";
}

[[nodiscard]] keel::Optional<TabBarChrome> ParseTabBarChromeKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Modern")) return TabBarChrome::Modern;
    if (EqKey(s, "Classic3D") || EqKey(s, "Classic 3D")) return TabBarChrome::Classic3D;
    if (EqKey(s, "Bracket")) return TabBarChrome::Bracket;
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
        case ScrollbarChromeStyle::Shaded:       return "Shaded";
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
// Shared Recipe Extraction (ThemeSpec) with Exact Error Location
// ==============================================================================

[[nodiscard]] bool ParseThemeSpecFromObject(ReadCtx& ctx, ValueView root, ThemeSpec& spec, bool strictEnums) noexcept {
    if (!root.is_object()) {
        return ctx.fail(root, JsonErrorCode::UnexpectedToken);
    }

    auto readEnumOpt = [&](ValueView f, auto& dst, auto parseFn) noexcept -> bool {
        if (!f.exists()) return true;
        const auto s = f.as_str();
        if (!s.has_value()) return ctx.fail(f, JsonErrorCode::UnexpectedToken);
        const auto parsed = parseFn(*s);
        if (parsed.has_value()) {
            dst = *parsed;
            return true;
        }
        return strictEnums ? ctx.fail(f, JsonErrorCode::InvalidLiteral) : true;
    };

    const ValueView baseField = root["base"].exists() ? root["base"] : root["preset"];
    if (!readEnumOpt(baseField, spec.base, ParsePresetKey)) return false;
    if (!readEnumOpt(root["mode"], spec.mode, ParseModeKey)) return false;

    const ValueView chromeField = root["chrome"].is_string()
        ? root["chrome"]
        : (root["chromeStyle"].exists() ? root["chromeStyle"] : ValueView{});
    if (!readEnumOpt(chromeField, spec.chrome, ParseChromeStyleKey)) return false;
    if (!readEnumOpt(root["fillStyle"], spec.fillStyle, ParseFillStyleKey)) return false;
    if (!readEnumOpt(root["syntaxPreset"], spec.syntaxPreset, ParseSyntaxPresetKey)) return false;
    if (!readEnumOpt(root["scrollbarChrome"], spec.scrollbarChrome, ParseScrollbarChromeKey)) return false;
    if (!readEnumOpt(root["sliderThumb"], spec.sliderThumb, ParseSliderThumbKey)) return false;
    if (!readEnumOpt(root["sliderTrackStyle"], spec.sliderTrackStyle, ParseSliderTrackStyleKey)) return false;
    if (!readEnumOpt(root["sliderTickStyle"], spec.sliderTickStyle, ParseSliderTickStyleKey)) return false;
    if (!readEnumOpt(root["sliderTrackCaps"], spec.sliderTrackCaps, ParseSliderTrackCapsKey)) return false;
    if (!readEnumOpt(root["shellStyle"], spec.shellStyle, ParseShellStyleKey)) return false;
    if (!readEnumOpt(root["windowCorners"], spec.windowCorners, ParseWindowCornerKey)) return false;
    if (!readEnumOpt(root["typeface"], spec.typeface, ParseTypefaceKey)) return false;

    auto readClampedOptFloat = [&](keel::StringRef name, keel::Optional<keel::f32>& dst, keel::f32 lo, keel::f32 hi) noexcept -> bool {
        const ValueView f = root[name];
        if (!f.exists() || f.is_null()) return true;
        const auto n = f.as_f32();
        if (!n.has_value() || !keel::is_finite(*n)) return ctx.fail(f, JsonErrorCode::InvalidNumber);
        dst = keel::clamp(*n, lo, hi);
        return true;
    };

    if (!readClampedOptFloat("scrollbarWidth", spec.scrollbarWidth, 4.0f, 28.0f) ||
        !readClampedOptFloat("sliderTrackHeight", spec.sliderTrackHeight, 2.0f, 12.0f) ||
        !readClampedOptFloat("sliderThumbSize", spec.sliderThumbSize, 10.0f, 24.0f)) {
        return false;
    }

    if (!ReadOptColorField(ctx, root, "accent", spec.accent) ||
        !ReadOptColorField(ctx, root, "neutral", spec.neutral) ||
        !ReadOptColorField(ctx, root, "background", spec.background) ||
        !ReadOptColorField(ctx, root, "surface", spec.surface) ||
        !ReadOptColorField(ctx, root, "border", spec.border) ||
        !ReadOptColorField(ctx, root, "textPrimary", spec.textPrimary) ||
        !ReadOptColorField(ctx, root, "success", spec.success) ||
        !ReadOptColorField(ctx, root, "warning", spec.warning) ||
        !ReadOptColorField(ctx, root, "danger", spec.danger) ||
        !ReadOptColorField(ctx, root, "info", spec.info)) {
        return false;
    }

    auto readClampedScale = [&](keel::StringRef name, keel::f32& dst, keel::f32 lo, keel::f32 hi) noexcept -> bool {
        const ValueView f = root[name];
        if (!f.exists()) return true;
        const auto num = f.as_f32();
        if (!num.has_value() || !keel::is_finite(*num)) return ctx.fail(f, JsonErrorCode::InvalidNumber);
        dst = keel::clamp(*num, lo, hi);
        return true;
    };

    return readClampedScale("surfaceContrast", spec.surfaceContrast, 0.5f, 1.8f) &&
           readClampedScale("radiusScale", spec.radiusScale, 0.0f, 3.0f) &&
           readClampedScale("spacingScale", spec.spacingScale, 0.5f, 2.0f) &&
           readClampedScale("fontScale", spec.fontScale, 0.7f, 2.0f) &&
           readClampedScale("lineHeightMultiplier", spec.lineHeightMultiplier, 1.05f, 2.0f) &&
           readClampedScale("borderScale", spec.borderScale, 0.0f, 3.0f) &&
           readClampedScale("shadowIntensity", spec.shadowIntensity, 0.0f, 2.5f) &&
           readClampedScale("focusRingWidth", spec.focusRingWidth, 1.0f, 5.0f) &&
           readClampedScale("disabledOpacity", spec.disabledOpacity, 0.15f, 0.85f) &&
           readClampedScale("animationScale", spec.animationScale, 0.0f, 2.0f);
}

// ==============================================================================
// Fine-Grained Section Readers & Writers for UiTheme
// ==============================================================================

template <typename EnumT, typename ParseFn>
[[nodiscard]] bool ReadEnumField(ReadCtx& ctx, ValueView obj, keel::StringRef name, EnumT& target, ParseFn parseFn) noexcept {
    const ValueView f = obj[name];
    if (!f.exists()) return true;
    const auto s = f.as_str();
    if (!s.has_value()) return ctx.fail(f, JsonErrorCode::UnexpectedToken);
    const auto parsed = parseFn(*s);
    if (!parsed.has_value()) return ctx.fail(f, JsonErrorCode::InvalidLiteral);
    target = *parsed;
    return true;
}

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

[[nodiscard]] bool ReadShellMetrics(ReadCtx& ctx, ValueView obj, ShellMetrics& shell) noexcept {
    if (!obj.exists()) return true;
    if (!obj.is_object()) return ctx.fail(obj, JsonErrorCode::UnexpectedToken);
    const ValueView wp = obj["windowPadding"];
    if (wp.exists()) {
        if (const auto uniform = wp.as_f32(); uniform.has_value() && keel::is_finite(*uniform)) {
            shell.windowPadding = Padding::All(*uniform);
        } else if (wp.is_object()) {
            if (!ReadFloatField(ctx, wp, "left", shell.windowPadding.left) ||
                !ReadFloatField(ctx, wp, "top", shell.windowPadding.top) ||
                !ReadFloatField(ctx, wp, "right", shell.windowPadding.right) ||
                !ReadFloatField(ctx, wp, "bottom", shell.windowPadding.bottom)) {
                return false;
            }
        } else {
            return ctx.fail(wp, JsonErrorCode::UnexpectedToken);
        }
    }
    return ReadFloatField(ctx, obj, "panelGap", shell.panelGap) &&
           ReadFloatField(ctx, obj, "panelRadius", shell.panelRadius) &&
           ReadFloatField(ctx, obj, "panelBorderWidth", shell.panelBorderWidth) &&
           ReadEnumField(ctx, obj, "windowCorners", shell.windowCorners, ParseWindowCornerKey);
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

[[nodiscard]] bool ReadShadowEntry(ReadCtx& ctx, ValueView v, ShadowStyle& dst) noexcept {
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadFloatField(ctx, v, "blur", dst.blur) &&
           ReadVec2Field(ctx, v, "offset", dst.offset) &&
           ReadColorField(ctx, v, "color", dst.color);
}

[[nodiscard]] bool ReadShadows(ReadCtx& ctx, ValueView v, keel::StaticArray<ShadowStyle, 4>& shadows) noexcept {
    if (!v.exists()) return true;
    if (v.is_array()) {
        if (v.size() > shadows.size()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
        for (keel::usize i = 0u; i < v.size(); ++i) {
            if (!ReadShadowEntry(ctx, v[i], shadows[i])) return false;
        }
        return true;
    }
    if (v.is_object()) {
        for (keel::usize i = 0u; i < shadows.size(); ++i) {
            const ValueView item = v[kElevationKeys[i]];
            if (item.exists() && !ReadShadowEntry(ctx, item, shadows[i])) return false;
        }
        return true;
    }
    return ctx.fail(v, JsonErrorCode::UnexpectedToken);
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

[[nodiscard]] bool ReadBevelPalette(ReadCtx& ctx, ValueView v, BevelPalette& bevel) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadColorField(ctx, v, "highlightOuter", bevel.highlightOuter) &&
           ReadColorField(ctx, v, "highlightInner", bevel.highlightInner) &&
           ReadColorField(ctx, v, "shadowInner", bevel.shadowInner) &&
           ReadColorField(ctx, v, "shadowOuter", bevel.shadowOuter);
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

[[nodiscard]] bool ReadChromeTokens(ReadCtx& ctx, ValueView v, ChromeTokens& c) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadEnumField(ctx, v, "frame", c.frame, ParseFrameTreatmentKey) &&
           ReadEnumField(ctx, v, "field", c.field, ParseFieldTreatmentKey) &&
           ReadEnumField(ctx, v, "fieldButton", c.fieldButton, ParseFieldButtonKey) &&
           ReadEnumField(ctx, v, "focus", c.focus, ParseFocusStyleKey) &&
           ReadEnumField(ctx, v, "selection", c.selection, ParseSelectionKey) &&
           ReadEnumField(ctx, v, "divider", c.divider, ParseDividerStyleKey) &&
           ReadEnumField(ctx, v, "checkControl", c.checkControl, ParseCheckControlKey) &&
           ReadEnumField(ctx, v, "sliderThumb", c.sliderThumb, ParseSliderThumbKey) &&
           ReadEnumField(ctx, v, "sliderTrack", c.sliderTrack, ParseSliderTrackStyleKey) &&
           ReadEnumField(ctx, v, "progressFill", c.progressFill, ParseProgressFillKey) &&
           ReadEnumField(ctx, v, "tabChrome", c.tabChrome, ParseTabBarChromeKey) &&
           ReadEnumField(ctx, v, "badgeShape", c.badgeShape, ParseBadgeShapeKey) &&
           ReadEnumField(ctx, v, "disabledText", c.disabledText, ParseDisabledTextKey) &&
           ReadEnumField(ctx, v, "scrollbar", c.scrollbar, ParseScrollbarChromeKey) &&
           ReadFloatField(ctx, v, "buttonPressOffset", c.buttonPressOffset) &&
           ReadFloatField(ctx, v, "tabGapOverride", c.tabGapOverride);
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

[[nodiscard]] bool ReadScrollbarStyle(ReadCtx& ctx, ValueView v, ScrollbarStyleTokens& s) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadEnumField(ctx, v, "chrome", s.chrome, ParseScrollbarChromeKey) &&
           ReadEnumField(ctx, v, "arrowStyle", s.arrowStyle, ParseScrollbarArrowKey) &&
           ReadBoolField(ctx, v, "showButtons", s.showButtons) &&
           ReadBoolField(ctx, v, "alwaysShowTrack", s.alwaysShowTrack) &&
           ReadBoolField(ctx, v, "showCornerBox", s.showCornerBox) &&
           ReadFloatField(ctx, v, "thumbInset", s.thumbInset) &&
           ReadFloatField(ctx, v, "buttonSize", s.buttonSize);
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

[[nodiscard]] bool ReadSliderStyle(ReadCtx& ctx, ValueView v, SliderStyleTokens& s) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadEnumField(ctx, v, "thumbShape", s.thumbShape, ParseSliderThumbKey) &&
           ReadEnumField(ctx, v, "trackStyle", s.trackStyle, ParseSliderTrackStyleKey) &&
           ReadEnumField(ctx, v, "tickStyle", s.tickStyle, ParseSliderTickStyleKey) &&
           ReadEnumField(ctx, v, "trackCaps", s.trackCaps, ParseSliderTrackCapsKey) &&
           ReadFloatField(ctx, v, "trackHeight", s.trackHeight) &&
           ReadFloatField(ctx, v, "thumbSize", s.thumbSize);
}

void WritePalette(Writer& w, const ThemePalette& p, keel::StringRef key = "palette") {
    w.key(key);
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

[[nodiscard]] bool ReadPalette(ReadCtx& ctx, ValueView v, ThemePalette& p) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadColorField(ctx, v, "background", p.background) &&
           ReadColorField(ctx, v, "surface", p.surface) &&
           ReadColorField(ctx, v, "surfaceHover", p.surfaceHover) &&
           ReadColorField(ctx, v, "surfaceActive", p.surfaceActive) &&
           ReadColorField(ctx, v, "surfaceElevated", p.surfaceElevated) &&
           ReadColorField(ctx, v, "border", p.border) &&
           ReadColorField(ctx, v, "borderHover", p.borderHover) &&
           ReadColorField(ctx, v, "borderSubtle", p.borderSubtle) &&
           ReadColorField(ctx, v, "focusRing", p.focusRing) &&
           ReadColorField(ctx, v, "textPrimary", p.textPrimary) &&
           ReadColorField(ctx, v, "textSecondary", p.textSecondary) &&
           ReadColorField(ctx, v, "textMuted", p.textMuted) &&
           ReadColorField(ctx, v, "textDisabled", p.textDisabled) &&
           ReadColorField(ctx, v, "inputBackground", p.inputBackground) &&
           ReadColorField(ctx, v, "inputBorder", p.inputBorder) &&
           ReadColorField(ctx, v, "caret", p.caret) &&
           ReadColorField(ctx, v, "controlTrack", p.controlTrack) &&
           ReadColorField(ctx, v, "controlTrackHover", p.controlTrackHover) &&
           ReadColorField(ctx, v, "controlKnob", p.controlKnob) &&
           ReadColorField(ctx, v, "controlKnobHover", p.controlKnobHover) &&
           ReadColorField(ctx, v, "controlKnobActive", p.controlKnobActive) &&
           ReadColorField(ctx, v, "accent", p.accent) &&
           ReadColorField(ctx, v, "accentHover", p.accentHover) &&
           ReadColorField(ctx, v, "accentText", p.accentText);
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
    auto writeDiagStyle = [&](keel::StringRef name, const DiagnosticStyle& ds) {
        w.key(name);
        w.begin_object();
        WriteColorField(w, "color", ds.color);
        WriteColorField(w, "background", ds.background);
        const char* ulKey = "Wavy";
        switch (ds.underline) {
            case DiagnosticUnderlineStyle::Auto:   ulKey = "Auto"; break;
            case DiagnosticUnderlineStyle::Wavy:   ulKey = "Wavy"; break;
            case DiagnosticUnderlineStyle::Dashed: ulKey = "Dashed"; break;
            case DiagnosticUnderlineStyle::Dotted: ulKey = "Dotted"; break;
            case DiagnosticUnderlineStyle::Solid:  ulKey = "Solid"; break;
            case DiagnosticUnderlineStyle::None:   ulKey = "None"; break;
        }
        w.field("underline", keel::StringRef(ulKey));
        w.end_object();
    };
    writeDiagStyle("error", s.error);
    writeDiagStyle("warning", s.warning);
    writeDiagStyle("info", s.info);
    writeDiagStyle("hint", s.hint);
    writeDiagStyle("callSite", s.callSite);
    WriteColorField(w, "searchMatchBg", s.searchMatchBg);
    WriteColorField(w, "activeSearchMatchBg", s.activeSearchMatchBg);
    WriteColorField(w, "breakpoint", s.breakpoint);
    WriteColorField(w, "executionLine", s.executionLine);
    w.end_object();
}

[[nodiscard]] keel::Optional<DiagnosticUnderlineStyle> ParseDiagnosticUnderlineKey(keel::StringRef s) noexcept {
    if (EqKey(s, "Auto"))   return DiagnosticUnderlineStyle::Auto;
    if (EqKey(s, "Wavy"))   return DiagnosticUnderlineStyle::Wavy;
    if (EqKey(s, "Dashed")) return DiagnosticUnderlineStyle::Dashed;
    if (EqKey(s, "Dotted")) return DiagnosticUnderlineStyle::Dotted;
    if (EqKey(s, "Solid"))  return DiagnosticUnderlineStyle::Solid;
    if (EqKey(s, "None"))   return DiagnosticUnderlineStyle::None;
    return keel::kNullOpt;
}

[[nodiscard]] bool ReadDiagnosticStyleField(
    ReadCtx& ctx,
    ValueView parent,
    keel::StringRef name,
    DiagnosticStyle& dst
) noexcept {
    const ValueView v = parent[name];
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadColorField(ctx, v, "color", dst.color) &&
           ReadColorField(ctx, v, "background", dst.background) &&
           ReadEnumField(ctx, v, "underline", dst.underline, ParseDiagnosticUnderlineKey);
}

[[nodiscard]] bool ReadSyntaxPalette(ReadCtx& ctx, ValueView v, SyntaxPalette& s) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadColorField(ctx, v, "keyword", s.keyword) &&
           ReadColorField(ctx, v, "type", s.type) &&
           ReadColorField(ctx, v, "function", s.function) &&
           ReadColorField(ctx, v, "string", s.string) &&
           ReadColorField(ctx, v, "number", s.number) &&
           ReadColorField(ctx, v, "comment", s.comment) &&
           ReadColorField(ctx, v, "preprocessor", s.preprocessor) &&
           ReadColorField(ctx, v, "punctuation", s.punctuation) &&
           ReadColorField(ctx, v, "identifier", s.identifier) &&
           ReadColorField(ctx, v, "lineHighlight", s.lineHighlight) &&
           ReadColorField(ctx, v, "selectionBg", s.selectionBg) &&
           ReadColorField(ctx, v, "editorBg", s.editorBg) &&
           ReadColorField(ctx, v, "gutterBg", s.gutterBg) &&
           ReadDiagnosticStyleField(ctx, v, "error", s.error) &&
           ReadDiagnosticStyleField(ctx, v, "warning", s.warning) &&
           ReadDiagnosticStyleField(ctx, v, "info", s.info) &&
           ReadDiagnosticStyleField(ctx, v, "hint", s.hint) &&
           ReadDiagnosticStyleField(ctx, v, "callSite", s.callSite) &&
           ReadColorField(ctx, v, "searchMatchBg", s.searchMatchBg) &&
           ReadColorField(ctx, v, "activeSearchMatchBg", s.activeSearchMatchBg) &&
           ReadColorField(ctx, v, "breakpoint", s.breakpoint) &&
           ReadColorField(ctx, v, "executionLine", s.executionLine);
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

[[nodiscard]] bool ReadVariantEntry(ReadCtx& ctx, ValueView v, VariantColors& dst) noexcept {
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    return ReadColorField(ctx, v, "bg", dst.bg) &&
           ReadColorField(ctx, v, "bgHover", dst.bgHover) &&
           ReadColorField(ctx, v, "bgActive", dst.bgActive) &&
           ReadColorField(ctx, v, "text", dst.text) &&
           ReadColorField(ctx, v, "border", dst.border) &&
           ReadFloatField(ctx, v, "borderWidth", dst.borderWidth);
}

[[nodiscard]] bool ReadVariants(ReadCtx& ctx, ValueView v, keel::StaticArray<VariantColors, 9>& variants) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    for (keel::usize i = 0u; i < variants.size(); ++i) {
        const ValueView item = v[kVariantKeys[i]];
        if (item.exists() && !ReadVariantEntry(ctx, item, variants[i])) return false;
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

[[nodiscard]] bool ReadFloatScale6(ReadCtx& ctx, ValueView v, keel::StaticArray<keel::f32, 6>& arr) noexcept {
    if (!v.exists()) return true;
    if (v.is_array()) {
        if (v.size() > arr.size()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
        for (keel::usize i = 0u; i < v.size(); ++i) {
            const auto f = v[i].as_f32();
            if (!f.has_value() || !keel::is_finite(*f)) return ctx.fail(v[i], JsonErrorCode::InvalidNumber);
            arr[i] = *f;
        }
        return true;
    }
    if (v.is_object()) {
        for (keel::usize i = 0u; i < arr.size(); ++i) {
            if (!ReadFloatField(ctx, v, kSizeKeys[i], arr[i])) return false;
        }
        return true;
    }
    return ctx.fail(v, JsonErrorCode::UnexpectedToken);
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

[[nodiscard]] bool ReadTypography(ReadCtx& ctx, ValueView v, keel::StaticArray<TypographyMetrics, 18>& typo) noexcept {
    if (!v.exists()) return true;
    if (!v.is_object()) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
    for (keel::usize i = 0u; i < typo.size(); ++i) {
        const ValueView item = v[kTextRoleKeys[i]];
        if (!item.exists()) continue;
        if (!item.is_object()) return ctx.fail(item, JsonErrorCode::UnexpectedToken);
        if (!ReadFloatField(ctx, item, "fontSize", typo[i].fontSize) ||
            !ReadFloatField(ctx, item, "lineHeight", typo[i].lineHeight) ||
            !ReadBoolField(ctx, item, "isMonospace", typo[i].isMonospace)) {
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

template <typename T, keel::usize N, typename EqElemFn, typename WriteDiffElemFn>
void WriteKeyedTableDiff(
    Writer& w,
    keel::StringRef sectionName,
    const keel::StaticArray<keel::StringRef, N>& keys,
    const keel::StaticArray<T, N>& cur,
    const keel::StaticArray<T, N>& ref,
    EqElemFn eqElem,
    WriteDiffElemFn writeDiffElem
) {
    bool anyDiff = false;
    for (keel::usize i = 0u; i < N; ++i) {
        if (!eqElem(cur[i], ref[i])) {
            anyDiff = true;
            break;
        }
    }
    if (!anyDiff) return;

    w.key(sectionName);
    w.begin_object();
    for (keel::usize i = 0u; i < N; ++i) {
        if (eqElem(cur[i], ref[i])) continue;
        w.key(keys[i]);
        w.begin_object();
        writeDiffElem(w, cur[i], ref[i]);
        w.end_object();
    }
    w.end_object();
}

template <typename T, keel::usize N, typename ReadElemFn>
[[nodiscard]] bool ReadKeyedTable(
    ReadCtx& ctx,
    ValueView v,
    const keel::StaticArray<keel::StringRef, N>& keys,
    keel::StaticArray<T, N>& table,
    ReadElemFn readElem
) noexcept {
    if (!v.exists()) return true;
    if (v.is_array()) {
        if (v.size() > N) return ctx.fail(v, JsonErrorCode::UnexpectedToken);
        for (keel::usize i = 0u; i < v.size(); ++i) {
            if (!v[i].is_object()) return ctx.fail(v[i], JsonErrorCode::UnexpectedToken);
            if (!readElem(ctx, v[i], table[i])) return false;
        }
        return true;
    }
    if (v.is_object()) {
        for (keel::usize i = 0u; i < N; ++i) {
            const ValueView item = v[keys[i]];
            if (!item.exists()) continue;
            if (!item.is_object()) return ctx.fail(item, JsonErrorCode::UnexpectedToken);
            if (!readElem(ctx, item, table[i])) return false;
        }
        return true;
    }
    return ctx.fail(v, JsonErrorCode::UnexpectedToken);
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
    if (typeface.has_value()) {
        w.field("typeface", TypefaceJsonKey(*typeface));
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
    ReadCtx ctx{jsonText, {}};
    ThemeSpec spec{};
    if (!ParseThemeSpecFromObject(ctx, docRes->root(), spec, /*strictEnums=*/false)) {
        return ctx.err;
    }
    return spec;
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
// UiTheme Full & Minimal-Diff Cascading JSON / JSONC API
// ==============================================================================

keel::String UiTheme::ToJson(bool pretty) const {
    keel::String out;
    out.reserve(8192u);
    const WriteOptions opts = pretty ? WriteOptions::pretty_print(2u) : WriteOptions::compact();
    Writer w(out, opts);

    w.begin_object();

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
    // Emitted only when it deviates from the implicit default (Proportional outside Terminal) so JSON of
    // every proportional theme stays byte-identical.
    if (typeface != UiTypeface::Proportional || chromeStyle == ChromeStyle::Terminal) {
        w.field("typeface", TypefaceJsonKey(typeface));
    }

    WriteShellMetrics(w, shell);
    WriteShadows(w, shadows);
    WriteBevelPalette(w, bevel);
    WriteChromeTokens(w, chrome);
    WriteScrollbarStyle(w, scrollbarStyle);
    WriteSliderStyle(w, sliderStyle);

    WritePalette(w, palette);
    if (overlayPalette.has_value()) {
        WritePalette(w, *overlayPalette, "overlayPalette");
    } else if (UiTheme::FromPreset(preset).overlayPalette.has_value()) {
        w.key("overlayPalette");
        w.null_value();
    }
    WriteSyntaxPalette(w, syntax);
    WriteVariants(w, variants);

    WriteFloatScale6(w, "spacing", spacing);
    WriteFloatScale6(w, "radius", radius);
    WriteTypography(w, typography);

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

keel::String UiTheme::ToJsonDiff(bool pretty) const {
    const UiTheme presetDefault = UiTheme::FromPreset(preset);

    ThemeSpec baseSpec{};
    baseSpec.base = preset;
    if (mode != presetDefault.mode) baseSpec.mode = mode;
    if (chromeStyle != presetDefault.chromeStyle) baseSpec.chrome = chromeStyle;
    if (fillStyle != presetDefault.fillStyle) baseSpec.fillStyle = fillStyle;
    if (syntaxPreset != presetDefault.syntaxPreset) baseSpec.syntaxPreset = syntaxPreset;
    baseSpec.shellStyle = shellStyle;
    baseSpec.windowCorners = shell.windowCorners;

    const UiTheme ref = UiTheme::Build(baseSpec);

    keel::String out;
    out.reserve(512u);
    const WriteOptions opts = pretty ? WriteOptions::pretty_print(2u) : WriteOptions::compact();
    Writer w(out, opts);

    w.begin_object();
    w.field("preset", PresetJsonKey(preset));
    if (mode != presetDefault.mode) w.field("mode", ModeJsonKey(mode));
    if (shellStyle != presetDefault.shellStyle) w.field("shellStyle", ShellStyleJsonKey(shellStyle));
    if (chromeStyle != presetDefault.chromeStyle) w.field("chromeStyle", ChromeStyleJsonKey(chromeStyle));
    if (fillStyle != presetDefault.fillStyle) w.field("fillStyle", FillStyleJsonKey(fillStyle));
    if (syntaxPreset != presetDefault.syntaxPreset) w.field("syntaxPreset", SyntaxPresetJsonKey(syntaxPreset));

    WriteFloatDiff(w, "lineHeightMultiplier", lineHeightMultiplier, ref.lineHeightMultiplier);
    WriteFloatDiff(w, "focusRingWidth", focusRingWidth, ref.focusRingWidth);
    WriteFloatDiff(w, "disabledOpacity", disabledOpacity, ref.disabledOpacity);
    WriteFloatDiff(w, "borderScale", borderScale, ref.borderScale);
    WriteFloatDiff(w, "animationScale", animationScale, ref.animationScale);
    WriteBoolDiff(w, "shadowsEnabled", shadowsEnabled, ref.shadowsEnabled);
    if (typeface != ref.typeface) w.field("typeface", TypefaceJsonKey(typeface));
    if (!overlayPalette.has_value() && ref.overlayPalette.has_value()) {
        w.key("overlayPalette");
        w.null_value();
    } else if (overlayPalette.has_value()) {
        const ThemePalette& op = *overlayPalette;
        const ThemePalette rp = ref.overlayPalette.has_value() ? *ref.overlayPalette : palette;
        if (!ref.overlayPalette.has_value() || op.background != rp.background || op.surface != rp.surface ||
            op.surfaceHover != rp.surfaceHover || op.surfaceActive != rp.surfaceActive ||
            op.surfaceElevated != rp.surfaceElevated || op.border != rp.border ||
            op.borderHover != rp.borderHover || op.borderSubtle != rp.borderSubtle ||
            op.focusRing != rp.focusRing || op.textPrimary != rp.textPrimary ||
            op.textSecondary != rp.textSecondary || op.textMuted != rp.textMuted ||
            op.textDisabled != rp.textDisabled || op.inputBackground != rp.inputBackground ||
            op.inputBorder != rp.inputBorder || op.caret != rp.caret ||
            op.controlTrack != rp.controlTrack || op.controlTrackHover != rp.controlTrackHover ||
            op.controlKnob != rp.controlKnob || op.controlKnobHover != rp.controlKnobHover ||
            op.controlKnobActive != rp.controlKnobActive || op.accent != rp.accent ||
            op.accentHover != rp.accentHover || op.accentText != rp.accentText) {
            // Overlay palettes are small (24 colors): emit the full object for an unambiguous round-trip.
            WritePalette(w, op, "overlayPalette");
        }
    }

    // shell
    if (!(shell.windowPadding == ref.shell.windowPadding) ||
        !SameF(shell.panelGap, ref.shell.panelGap) ||
        !SameF(shell.panelRadius, ref.shell.panelRadius) ||
        !SameF(shell.panelBorderWidth, ref.shell.panelBorderWidth) ||
        shell.windowCorners != ref.shell.windowCorners) {
        w.key("shell");
        w.begin_object();
        if (!(shell.windowPadding == ref.shell.windowPadding)) {
            w.key("windowPadding");
            w.begin_object();
            w.field("left", shell.windowPadding.left);
            w.field("top", shell.windowPadding.top);
            w.field("right", shell.windowPadding.right);
            w.field("bottom", shell.windowPadding.bottom);
            w.end_object();
        }
        WriteFloatDiff(w, "panelGap", shell.panelGap, ref.shell.panelGap);
        WriteFloatDiff(w, "panelRadius", shell.panelRadius, ref.shell.panelRadius);
        WriteFloatDiff(w, "panelBorderWidth", shell.panelBorderWidth, ref.shell.panelBorderWidth);
        if (shell.windowCorners != ref.shell.windowCorners) {
            w.field("windowCorners", WindowCornerStyleName(shell.windowCorners));
        }
        w.end_object();
    }

    // shadows
    WriteKeyedTableDiff(
        w, "shadows", kElevationKeys, shadows, ref.shadows,
        [](const ShadowStyle& a, const ShadowStyle& b) {
            return SameF(a.blur, b.blur) && SameF(a.offset.x, b.offset.x) &&
                   SameF(a.offset.y, b.offset.y) && a.color == b.color;
        },
        [](Writer& wr, const ShadowStyle& a, const ShadowStyle& b) {
            WriteFloatDiff(wr, "blur", a.blur, b.blur);
            WriteVec2Diff(wr, "offset", a.offset, b.offset);
            WriteColorDiff(wr, "color", a.color, b.color);
        }
    );

    // bevel
    if (bevel.highlightOuter != ref.bevel.highlightOuter ||
        bevel.highlightInner != ref.bevel.highlightInner ||
        bevel.shadowInner != ref.bevel.shadowInner ||
        bevel.shadowOuter != ref.bevel.shadowOuter) {
        w.key("bevel");
        w.begin_object();
        WriteColorDiff(w, "highlightOuter", bevel.highlightOuter, ref.bevel.highlightOuter);
        WriteColorDiff(w, "highlightInner", bevel.highlightInner, ref.bevel.highlightInner);
        WriteColorDiff(w, "shadowInner", bevel.shadowInner, ref.bevel.shadowInner);
        WriteColorDiff(w, "shadowOuter", bevel.shadowOuter, ref.bevel.shadowOuter);
        w.end_object();
    }

    // chromeTokens
    if (chrome.frame != ref.chrome.frame || chrome.field != ref.chrome.field ||
        chrome.fieldButton != ref.chrome.fieldButton || chrome.focus != ref.chrome.focus ||
        chrome.selection != ref.chrome.selection || chrome.divider != ref.chrome.divider ||
        chrome.checkControl != ref.chrome.checkControl || chrome.sliderThumb != ref.chrome.sliderThumb ||
        chrome.sliderTrack != ref.chrome.sliderTrack || chrome.progressFill != ref.chrome.progressFill ||
        chrome.tabChrome != ref.chrome.tabChrome || chrome.badgeShape != ref.chrome.badgeShape ||
        chrome.disabledText != ref.chrome.disabledText || chrome.scrollbar != ref.chrome.scrollbar ||
        !SameF(chrome.buttonPressOffset, ref.chrome.buttonPressOffset) ||
        !SameF(chrome.tabGapOverride, ref.chrome.tabGapOverride)) {
        w.key("chromeTokens");
        w.begin_object();
        if (chrome.frame != ref.chrome.frame) w.field("frame", FrameTreatmentJsonKey(chrome.frame));
        if (chrome.field != ref.chrome.field) w.field("field", FieldTreatmentJsonKey(chrome.field));
        if (chrome.fieldButton != ref.chrome.fieldButton) w.field("fieldButton", FieldButtonJsonKey(chrome.fieldButton));
        if (chrome.focus != ref.chrome.focus) w.field("focus", FocusStyleJsonKey(chrome.focus));
        if (chrome.selection != ref.chrome.selection) w.field("selection", SelectionJsonKey(chrome.selection));
        if (chrome.divider != ref.chrome.divider) w.field("divider", DividerStyleJsonKey(chrome.divider));
        if (chrome.checkControl != ref.chrome.checkControl) w.field("checkControl", CheckControlJsonKey(chrome.checkControl));
        if (chrome.sliderThumb != ref.chrome.sliderThumb) w.field("sliderThumb", SliderThumbJsonKey(chrome.sliderThumb));
        if (chrome.sliderTrack != ref.chrome.sliderTrack) w.field("sliderTrack", SliderTrackStyleJsonKey(chrome.sliderTrack));
        if (chrome.progressFill != ref.chrome.progressFill) w.field("progressFill", ProgressFillJsonKey(chrome.progressFill));
        if (chrome.tabChrome != ref.chrome.tabChrome) w.field("tabChrome", TabBarChromeJsonKey(chrome.tabChrome));
        if (chrome.badgeShape != ref.chrome.badgeShape) w.field("badgeShape", BadgeShapeJsonKey(chrome.badgeShape));
        if (chrome.disabledText != ref.chrome.disabledText) w.field("disabledText", DisabledTextJsonKey(chrome.disabledText));
        if (chrome.scrollbar != ref.chrome.scrollbar) w.field("scrollbar", ScrollbarChromeJsonKey(chrome.scrollbar));
        WriteFloatDiff(w, "buttonPressOffset", chrome.buttonPressOffset, ref.chrome.buttonPressOffset);
        WriteFloatDiff(w, "tabGapOverride", chrome.tabGapOverride, ref.chrome.tabGapOverride);
        w.end_object();
    }

    // scrollbarStyle
    if (scrollbarStyle.chrome != ref.scrollbarStyle.chrome ||
        scrollbarStyle.arrowStyle != ref.scrollbarStyle.arrowStyle ||
        scrollbarStyle.showButtons != ref.scrollbarStyle.showButtons ||
        scrollbarStyle.alwaysShowTrack != ref.scrollbarStyle.alwaysShowTrack ||
        scrollbarStyle.showCornerBox != ref.scrollbarStyle.showCornerBox ||
        !SameF(scrollbarStyle.thumbInset, ref.scrollbarStyle.thumbInset) ||
        !SameF(scrollbarStyle.buttonSize, ref.scrollbarStyle.buttonSize)) {
        w.key("scrollbarStyle");
        w.begin_object();
        if (scrollbarStyle.chrome != ref.scrollbarStyle.chrome) w.field("chrome", ScrollbarChromeJsonKey(scrollbarStyle.chrome));
        if (scrollbarStyle.arrowStyle != ref.scrollbarStyle.arrowStyle) w.field("arrowStyle", ScrollbarArrowJsonKey(scrollbarStyle.arrowStyle));
        WriteBoolDiff(w, "showButtons", scrollbarStyle.showButtons, ref.scrollbarStyle.showButtons);
        WriteBoolDiff(w, "alwaysShowTrack", scrollbarStyle.alwaysShowTrack, ref.scrollbarStyle.alwaysShowTrack);
        WriteBoolDiff(w, "showCornerBox", scrollbarStyle.showCornerBox, ref.scrollbarStyle.showCornerBox);
        WriteFloatDiff(w, "thumbInset", scrollbarStyle.thumbInset, ref.scrollbarStyle.thumbInset);
        WriteFloatDiff(w, "buttonSize", scrollbarStyle.buttonSize, ref.scrollbarStyle.buttonSize);
        w.end_object();
    }

    // sliderStyle
    if (sliderStyle.thumbShape != ref.sliderStyle.thumbShape ||
        sliderStyle.trackStyle != ref.sliderStyle.trackStyle ||
        sliderStyle.tickStyle != ref.sliderStyle.tickStyle ||
        sliderStyle.trackCaps != ref.sliderStyle.trackCaps ||
        !SameF(sliderStyle.trackHeight, ref.sliderStyle.trackHeight) ||
        !SameF(sliderStyle.thumbSize, ref.sliderStyle.thumbSize)) {
        w.key("sliderStyle");
        w.begin_object();
        if (sliderStyle.thumbShape != ref.sliderStyle.thumbShape) w.field("thumbShape", SliderThumbJsonKey(sliderStyle.thumbShape));
        if (sliderStyle.trackStyle != ref.sliderStyle.trackStyle) w.field("trackStyle", SliderTrackStyleJsonKey(sliderStyle.trackStyle));
        if (sliderStyle.tickStyle != ref.sliderStyle.tickStyle) w.field("tickStyle", SliderTickStyleJsonKey(sliderStyle.tickStyle));
        if (sliderStyle.trackCaps != ref.sliderStyle.trackCaps) w.field("trackCaps", SliderTrackCapsJsonKey(sliderStyle.trackCaps));
        WriteFloatDiff(w, "trackHeight", sliderStyle.trackHeight, ref.sliderStyle.trackHeight);
        WriteFloatDiff(w, "thumbSize", sliderStyle.thumbSize, ref.sliderStyle.thumbSize);
        w.end_object();
    }

    // palette
    if (palette.background != ref.palette.background || palette.surface != ref.palette.surface ||
        palette.surfaceHover != ref.palette.surfaceHover || palette.surfaceActive != ref.palette.surfaceActive ||
        palette.surfaceElevated != ref.palette.surfaceElevated || palette.border != ref.palette.border ||
        palette.borderHover != ref.palette.borderHover || palette.borderSubtle != ref.palette.borderSubtle ||
        palette.focusRing != ref.palette.focusRing || palette.textPrimary != ref.palette.textPrimary ||
        palette.textSecondary != ref.palette.textSecondary || palette.textMuted != ref.palette.textMuted ||
        palette.textDisabled != ref.palette.textDisabled || palette.inputBackground != ref.palette.inputBackground ||
        palette.inputBorder != ref.palette.inputBorder || palette.caret != ref.palette.caret ||
        palette.controlTrack != ref.palette.controlTrack || palette.controlTrackHover != ref.palette.controlTrackHover ||
        palette.controlKnob != ref.palette.controlKnob || palette.controlKnobHover != ref.palette.controlKnobHover ||
        palette.controlKnobActive != ref.palette.controlKnobActive || palette.accent != ref.palette.accent ||
        palette.accentHover != ref.palette.accentHover || palette.accentText != ref.palette.accentText) {
        w.key("palette");
        w.begin_object();
        WriteColorDiff(w, "background", palette.background, ref.palette.background);
        WriteColorDiff(w, "surface", palette.surface, ref.palette.surface);
        WriteColorDiff(w, "surfaceHover", palette.surfaceHover, ref.palette.surfaceHover);
        WriteColorDiff(w, "surfaceActive", palette.surfaceActive, ref.palette.surfaceActive);
        WriteColorDiff(w, "surfaceElevated", palette.surfaceElevated, ref.palette.surfaceElevated);
        WriteColorDiff(w, "border", palette.border, ref.palette.border);
        WriteColorDiff(w, "borderHover", palette.borderHover, ref.palette.borderHover);
        WriteColorDiff(w, "borderSubtle", palette.borderSubtle, ref.palette.borderSubtle);
        WriteColorDiff(w, "focusRing", palette.focusRing, ref.palette.focusRing);
        WriteColorDiff(w, "textPrimary", palette.textPrimary, ref.palette.textPrimary);
        WriteColorDiff(w, "textSecondary", palette.textSecondary, ref.palette.textSecondary);
        WriteColorDiff(w, "textMuted", palette.textMuted, ref.palette.textMuted);
        WriteColorDiff(w, "textDisabled", palette.textDisabled, ref.palette.textDisabled);
        WriteColorDiff(w, "inputBackground", palette.inputBackground, ref.palette.inputBackground);
        WriteColorDiff(w, "inputBorder", palette.inputBorder, ref.palette.inputBorder);
        WriteColorDiff(w, "caret", palette.caret, ref.palette.caret);
        WriteColorDiff(w, "controlTrack", palette.controlTrack, ref.palette.controlTrack);
        WriteColorDiff(w, "controlTrackHover", palette.controlTrackHover, ref.palette.controlTrackHover);
        WriteColorDiff(w, "controlKnob", palette.controlKnob, ref.palette.controlKnob);
        WriteColorDiff(w, "controlKnobHover", palette.controlKnobHover, ref.palette.controlKnobHover);
        WriteColorDiff(w, "controlKnobActive", palette.controlKnobActive, ref.palette.controlKnobActive);
        WriteColorDiff(w, "accent", palette.accent, ref.palette.accent);
        WriteColorDiff(w, "accentHover", palette.accentHover, ref.palette.accentHover);
        WriteColorDiff(w, "accentText", palette.accentText, ref.palette.accentText);
        w.end_object();
    }

    // syntax
    if (syntax != ref.syntax) {
        w.key("syntax");
        w.begin_object();
        WriteColorDiff(w, "keyword", syntax.keyword, ref.syntax.keyword);
        WriteColorDiff(w, "type", syntax.type, ref.syntax.type);
        WriteColorDiff(w, "function", syntax.function, ref.syntax.function);
        WriteColorDiff(w, "string", syntax.string, ref.syntax.string);
        WriteColorDiff(w, "number", syntax.number, ref.syntax.number);
        WriteColorDiff(w, "comment", syntax.comment, ref.syntax.comment);
        WriteColorDiff(w, "preprocessor", syntax.preprocessor, ref.syntax.preprocessor);
        WriteColorDiff(w, "punctuation", syntax.punctuation, ref.syntax.punctuation);
        WriteColorDiff(w, "identifier", syntax.identifier, ref.syntax.identifier);
        WriteColorDiff(w, "lineHighlight", syntax.lineHighlight, ref.syntax.lineHighlight);
        WriteColorDiff(w, "selectionBg", syntax.selectionBg, ref.syntax.selectionBg);
        WriteColorDiff(w, "editorBg", syntax.editorBg, ref.syntax.editorBg);
        WriteColorDiff(w, "gutterBg", syntax.gutterBg, ref.syntax.gutterBg);
        auto writeDiagDiff = [&](keel::StringRef name, const DiagnosticStyle& cur, const DiagnosticStyle& base) {
            if (cur == base) return;
            w.key(name);
            w.begin_object();
            WriteColorDiff(w, "color", cur.color, base.color);
            WriteColorDiff(w, "background", cur.background, base.background);
            if (cur.underline != base.underline) {
                const char* ulKey = "Wavy";
                switch (cur.underline) {
                    case DiagnosticUnderlineStyle::Auto:   ulKey = "Auto"; break;
                    case DiagnosticUnderlineStyle::Wavy:   ulKey = "Wavy"; break;
                    case DiagnosticUnderlineStyle::Dashed: ulKey = "Dashed"; break;
                    case DiagnosticUnderlineStyle::Dotted: ulKey = "Dotted"; break;
                    case DiagnosticUnderlineStyle::Solid:  ulKey = "Solid"; break;
                    case DiagnosticUnderlineStyle::None:   ulKey = "None"; break;
                }
                w.field("underline", keel::StringRef(ulKey));
            }
            w.end_object();
        };
        writeDiagDiff("error", syntax.error, ref.syntax.error);
        writeDiagDiff("warning", syntax.warning, ref.syntax.warning);
        writeDiagDiff("info", syntax.info, ref.syntax.info);
        writeDiagDiff("hint", syntax.hint, ref.syntax.hint);
        writeDiagDiff("callSite", syntax.callSite, ref.syntax.callSite);
        WriteColorDiff(w, "searchMatchBg", syntax.searchMatchBg, ref.syntax.searchMatchBg);
        WriteColorDiff(w, "activeSearchMatchBg", syntax.activeSearchMatchBg, ref.syntax.activeSearchMatchBg);
        WriteColorDiff(w, "breakpoint", syntax.breakpoint, ref.syntax.breakpoint);
        WriteColorDiff(w, "executionLine", syntax.executionLine, ref.syntax.executionLine);
        w.end_object();
    }

    // variants
    WriteKeyedTableDiff(
        w, "variants", kVariantKeys, variants, ref.variants,
        [](const VariantColors& a, const VariantColors& b) {
            return a.bg == b.bg && a.bgHover == b.bgHover && a.bgActive == b.bgActive &&
                   a.text == b.text && a.border == b.border && SameF(a.borderWidth, b.borderWidth);
        },
        [](Writer& wr, const VariantColors& a, const VariantColors& b) {
            WriteColorDiff(wr, "bg", a.bg, b.bg);
            WriteColorDiff(wr, "bgHover", a.bgHover, b.bgHover);
            WriteColorDiff(wr, "bgActive", a.bgActive, b.bgActive);
            WriteColorDiff(wr, "text", a.text, b.text);
            WriteColorDiff(wr, "border", a.border, b.border);
            WriteFloatDiff(wr, "borderWidth", a.borderWidth, b.borderWidth);
        }
    );

    // spacing & radius
    auto writeScaleDiff = [&](keel::StringRef name, const keel::StaticArray<keel::f32, 6>& a, const keel::StaticArray<keel::f32, 6>& b) {
        bool diff = false;
        for (keel::usize i = 0u; i < 6u; ++i) {
            if (!SameF(a[i], b[i])) {
                diff = true;
                break;
            }
        }
        if (!diff) return;
        w.key(name);
        w.begin_object();
        for (keel::usize i = 0u; i < 6u; ++i) {
            WriteFloatDiff(w, kSizeKeys[i], a[i], b[i]);
        }
        w.end_object();
    };
    writeScaleDiff("spacing", spacing, ref.spacing);
    writeScaleDiff("radius", radius, ref.radius);

    // typography
    WriteKeyedTableDiff(
        w, "typography", kTextRoleKeys, typography, ref.typography,
        [](const TypographyMetrics& a, const TypographyMetrics& b) {
            return SameF(a.fontSize, b.fontSize) && SameF(a.lineHeight, b.lineHeight) && a.isMonospace == b.isMonospace;
        },
        [](Writer& wr, const TypographyMetrics& a, const TypographyMetrics& b) {
            WriteFloatDiff(wr, "fontSize", a.fontSize, b.fontSize);
            WriteFloatDiff(wr, "lineHeight", a.lineHeight, b.lineHeight);
            WriteBoolDiff(wr, "isMonospace", a.isMonospace, b.isMonospace);
        }
    );

    // metrics & widget tables
    WriteKeyedTableDiff(
        w, "metrics", kSizeKeys, metrics, ref.metrics,
        [](const ComponentMetrics& a, const ComponentMetrics& b) {
            return SameF(a.defaultHeight, b.defaultHeight) && SameF(a.fontSize, b.fontSize) &&
                   SameF(a.companionFontSize, b.companionFontSize) && SameF(a.descFontSize, b.descFontSize) &&
                   SameF(a.paddingX, b.paddingX) && SameF(a.paddingY, b.paddingY) &&
                   SameF(a.cornerRadius, b.cornerRadius) && SameF(a.iconSize, b.iconSize) &&
                   SameF(a.minWidth, b.minWidth) && SameF(a.defaultWidth, b.defaultWidth) &&
                   SameF(a.badgeFontSize, b.badgeFontSize) && SameF(a.itemGap, b.itemGap) &&
                   SameF(a.badgeGap, b.badgeGap) && SameF(a.lineGap, b.lineGap);
        },
        [](Writer& wr, const ComponentMetrics& a, const ComponentMetrics& b) {
            WriteFloatDiff(wr, "defaultHeight", a.defaultHeight, b.defaultHeight);
            WriteFloatDiff(wr, "fontSize", a.fontSize, b.fontSize);
            WriteFloatDiff(wr, "companionFontSize", a.companionFontSize, b.companionFontSize);
            WriteFloatDiff(wr, "descFontSize", a.descFontSize, b.descFontSize);
            WriteFloatDiff(wr, "paddingX", a.paddingX, b.paddingX);
            WriteFloatDiff(wr, "paddingY", a.paddingY, b.paddingY);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "iconSize", a.iconSize, b.iconSize);
            WriteFloatDiff(wr, "minWidth", a.minWidth, b.minWidth);
            WriteFloatDiff(wr, "defaultWidth", a.defaultWidth, b.defaultWidth);
            WriteFloatDiff(wr, "badgeFontSize", a.badgeFontSize, b.badgeFontSize);
            WriteFloatDiff(wr, "itemGap", a.itemGap, b.itemGap);
            WriteFloatDiff(wr, "badgeGap", a.badgeGap, b.badgeGap);
            WriteFloatDiff(wr, "lineGap", a.lineGap, b.lineGap);
        }
    );

    WriteKeyedTableDiff(
        w, "scrollbars", kSizeKeys, scrollbars, ref.scrollbars,
        [](const ScrollbarMetrics& a, const ScrollbarMetrics& b) {
            return SameF(a.trackWidth, b.trackWidth) && SameF(a.minThumbLength, b.minThumbLength) &&
                   SameF(a.cornerRadius, b.cornerRadius) && SameF(a.scrollStep, b.scrollStep) &&
                   SameF(a.margin, b.margin) && SameF(a.gutter, b.gutter);
        },
        [](Writer& wr, const ScrollbarMetrics& a, const ScrollbarMetrics& b) {
            WriteFloatDiff(wr, "trackWidth", a.trackWidth, b.trackWidth);
            WriteFloatDiff(wr, "minThumbLength", a.minThumbLength, b.minThumbLength);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "scrollStep", a.scrollStep, b.scrollStep);
            WriteFloatDiff(wr, "margin", a.margin, b.margin);
            WriteFloatDiff(wr, "gutter", a.gutter, b.gutter);
        }
    );

    WriteKeyedTableDiff(
        w, "carousels", kSizeKeys, carousels, ref.carousels,
        [](const CarouselMetrics& a, const CarouselMetrics& b) {
            return SameF(a.arrowButtonSize, b.arrowButtonSize) && SameF(a.iconSize, b.iconSize) &&
                   SameF(a.cornerRadius, b.cornerRadius) && SameF(a.margin, b.margin) &&
                   SameF(a.gap, b.gap) && SameF(a.gutter, b.gutter) && SameF(a.scrollStep, b.scrollStep);
        },
        [](Writer& wr, const CarouselMetrics& a, const CarouselMetrics& b) {
            WriteFloatDiff(wr, "arrowButtonSize", a.arrowButtonSize, b.arrowButtonSize);
            WriteFloatDiff(wr, "iconSize", a.iconSize, b.iconSize);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "margin", a.margin, b.margin);
            WriteFloatDiff(wr, "gap", a.gap, b.gap);
            WriteFloatDiff(wr, "gutter", a.gutter, b.gutter);
            WriteFloatDiff(wr, "scrollStep", a.scrollStep, b.scrollStep);
        }
    );

    WriteKeyedTableDiff(
        w, "switches", kSizeKeys, switches, ref.switches,
        [](const SwitchMetrics& a, const SwitchMetrics& b) {
            return SameF(a.trackSize.x, b.trackSize.x) && SameF(a.trackSize.y, b.trackSize.y) &&
                   SameF(a.knobDiameter, b.knobDiameter) && SameF(a.knobPadding, b.knobPadding) &&
                   SameF(a.gap, b.gap) && SameF(a.labelGap, b.labelGap) && SameF(a.descGap, b.descGap);
        },
        [](Writer& wr, const SwitchMetrics& a, const SwitchMetrics& b) {
            WriteVec2Diff(wr, "trackSize", a.trackSize, b.trackSize);
            WriteFloatDiff(wr, "knobDiameter", a.knobDiameter, b.knobDiameter);
            WriteFloatDiff(wr, "knobPadding", a.knobPadding, b.knobPadding);
            WriteFloatDiff(wr, "gap", a.gap, b.gap);
            WriteFloatDiff(wr, "labelGap", a.labelGap, b.labelGap);
            WriteFloatDiff(wr, "descGap", a.descGap, b.descGap);
        }
    );

    WriteKeyedTableDiff(
        w, "checkboxes", kSizeKeys, checkboxes, ref.checkboxes,
        [](const CheckboxMetrics& a, const CheckboxMetrics& b) {
            return SameF(a.boxSize, b.boxSize) && SameF(a.cornerRadius, b.cornerRadius) &&
                   SameF(a.gap, b.gap) && SameF(a.labelGap, b.labelGap) &&
                   SameF(a.descGap, b.descGap) && SameF(a.strokeWidth, b.strokeWidth);
        },
        [](Writer& wr, const CheckboxMetrics& a, const CheckboxMetrics& b) {
            WriteFloatDiff(wr, "boxSize", a.boxSize, b.boxSize);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "gap", a.gap, b.gap);
            WriteFloatDiff(wr, "labelGap", a.labelGap, b.labelGap);
            WriteFloatDiff(wr, "descGap", a.descGap, b.descGap);
            WriteFloatDiff(wr, "strokeWidth", a.strokeWidth, b.strokeWidth);
        }
    );

    WriteKeyedTableDiff(
        w, "inputs", kSizeKeys, inputs, ref.inputs,
        [](const InputFieldMetrics& a, const InputFieldMetrics& b) {
            return SameF(a.defaultHeight, b.defaultHeight) && SameF(a.cornerRadius, b.cornerRadius) &&
                   SameF(a.paddingX, b.paddingX) && SameF(a.labelGap, b.labelGap) &&
                   SameF(a.descGap, b.descGap) && SameF(a.strokeWidth, b.strokeWidth) &&
                   SameF(a.iconSize, b.iconSize) && SameF(a.defaultWidth, b.defaultWidth) && SameF(a.minWidth, b.minWidth);
        },
        [](Writer& wr, const InputFieldMetrics& a, const InputFieldMetrics& b) {
            WriteFloatDiff(wr, "defaultHeight", a.defaultHeight, b.defaultHeight);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "paddingX", a.paddingX, b.paddingX);
            WriteFloatDiff(wr, "labelGap", a.labelGap, b.labelGap);
            WriteFloatDiff(wr, "descGap", a.descGap, b.descGap);
            WriteFloatDiff(wr, "strokeWidth", a.strokeWidth, b.strokeWidth);
            WriteFloatDiff(wr, "iconSize", a.iconSize, b.iconSize);
            WriteFloatDiff(wr, "defaultWidth", a.defaultWidth, b.defaultWidth);
            WriteFloatDiff(wr, "minWidth", a.minWidth, b.minWidth);
        }
    );

    WriteKeyedTableDiff(
        w, "selects", kSizeKeys, selects, ref.selects,
        [](const SelectMetrics& a, const SelectMetrics& b) {
            return SameF(a.defaultHeight, b.defaultHeight) && SameF(a.cornerRadius, b.cornerRadius) &&
                   SameF(a.paddingX, b.paddingX) && SameF(a.labelGap, b.labelGap) &&
                   SameF(a.descGap, b.descGap) && SameF(a.strokeWidth, b.strokeWidth) &&
                   SameF(a.iconSize, b.iconSize) && SameF(a.itemHeight, b.itemHeight) &&
                   SameF(a.defaultWidth, b.defaultWidth) && SameF(a.minWidth, b.minWidth);
        },
        [](Writer& wr, const SelectMetrics& a, const SelectMetrics& b) {
            WriteFloatDiff(wr, "defaultHeight", a.defaultHeight, b.defaultHeight);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "paddingX", a.paddingX, b.paddingX);
            WriteFloatDiff(wr, "labelGap", a.labelGap, b.labelGap);
            WriteFloatDiff(wr, "descGap", a.descGap, b.descGap);
            WriteFloatDiff(wr, "strokeWidth", a.strokeWidth, b.strokeWidth);
            WriteFloatDiff(wr, "iconSize", a.iconSize, b.iconSize);
            WriteFloatDiff(wr, "itemHeight", a.itemHeight, b.itemHeight);
            WriteFloatDiff(wr, "defaultWidth", a.defaultWidth, b.defaultWidth);
            WriteFloatDiff(wr, "minWidth", a.minWidth, b.minWidth);
        }
    );

    WriteKeyedTableDiff(
        w, "headings", kHeadingKeys, headings, ref.headings,
        [](const HeadingMetrics& a, const HeadingMetrics& b) {
            return SameF(a.titleFontSize, b.titleFontSize) && SameF(a.subtitleFontSize, b.subtitleFontSize) &&
                   SameF(a.badgeFontSize, b.badgeFontSize) && SameF(a.iconSize, b.iconSize) &&
                   SameF(a.gap, b.gap) && SameF(a.badgeGap, b.badgeGap) && SameF(a.lineGap, b.lineGap);
        },
        [](Writer& wr, const HeadingMetrics& a, const HeadingMetrics& b) {
            WriteFloatDiff(wr, "titleFontSize", a.titleFontSize, b.titleFontSize);
            WriteFloatDiff(wr, "subtitleFontSize", a.subtitleFontSize, b.subtitleFontSize);
            WriteFloatDiff(wr, "badgeFontSize", a.badgeFontSize, b.badgeFontSize);
            WriteFloatDiff(wr, "iconSize", a.iconSize, b.iconSize);
            WriteFloatDiff(wr, "gap", a.gap, b.gap);
            WriteFloatDiff(wr, "badgeGap", a.badgeGap, b.badgeGap);
            WriteFloatDiff(wr, "lineGap", a.lineGap, b.lineGap);
        }
    );

    WriteKeyedTableDiff(
        w, "sliders", kSizeKeys, sliders, ref.sliders,
        [](const SliderMetrics& a, const SliderMetrics& b) {
            return SameF(a.defaultHeight, b.defaultHeight) && SameF(a.trackHeight, b.trackHeight) &&
                   SameF(a.thumbSize, b.thumbSize) && SameF(a.cornerRadius, b.cornerRadius) &&
                   SameF(a.tickSize, b.tickSize) && SameF(a.labelGap, b.labelGap) &&
                   SameF(a.tickGap, b.tickGap) && SameF(a.descGap, b.descGap) && SameF(a.defaultWidth, b.defaultWidth);
        },
        [](Writer& wr, const SliderMetrics& a, const SliderMetrics& b) {
            WriteFloatDiff(wr, "defaultHeight", a.defaultHeight, b.defaultHeight);
            WriteFloatDiff(wr, "trackHeight", a.trackHeight, b.trackHeight);
            WriteFloatDiff(wr, "thumbSize", a.thumbSize, b.thumbSize);
            WriteFloatDiff(wr, "cornerRadius", a.cornerRadius, b.cornerRadius);
            WriteFloatDiff(wr, "tickSize", a.tickSize, b.tickSize);
            WriteFloatDiff(wr, "labelGap", a.labelGap, b.labelGap);
            WriteFloatDiff(wr, "tickGap", a.tickGap, b.tickGap);
            WriteFloatDiff(wr, "descGap", a.descGap, b.descGap);
            WriteFloatDiff(wr, "defaultWidth", a.defaultWidth, b.defaultWidth);
        }
    );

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
    ReadCtx ctx{jsonText, {}};
    if (!root.is_object()) {
        keel::discard(ctx.fail(root, JsonErrorCode::UnexpectedToken));
        return ctx.err;
    }

    // Layer 1: Compile generative ThemeSpec recipe first (strict validation with exact source location)
    ThemeSpec spec{};
    if (!ParseThemeSpecFromObject(ctx, root, spec, /*strictEnums=*/true)) {
        return ctx.err;
    }
    if (!root["shellStyle"].exists()) {
        spec.shellStyle = UiTheme::FromPreset(spec.base).shellStyle;
    }
    UiTheme theme = UiTheme::Build(spec);

    // Exact top-level scalar overrides (unclamped so full ToJson() round-trips bit-identically)
    if (!ReadFloatField(ctx, root, "lineHeightMultiplier", theme.lineHeightMultiplier) ||
        !ReadFloatField(ctx, root, "focusRingWidth", theme.focusRingWidth) ||
        !ReadFloatField(ctx, root, "disabledOpacity", theme.disabledOpacity) ||
        !ReadFloatField(ctx, root, "borderScale", theme.borderScale) ||
        !ReadFloatField(ctx, root, "animationScale", theme.animationScale) ||
        !ReadBoolField(ctx, root, "shadowsEnabled", theme.shadowsEnabled)) {
        return ctx.err;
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

    if (chromeObj.exists()) {
        ChromeTokens ct = theme.chrome;
        if (!ReadChromeTokens(ctx, chromeObj, ct)) {
            return ctx.err;
        }
        if (chromeObj["scrollbar"].exists() && !scrollbarObj.exists() && !root["scrollbars"].exists()) {
            theme.SetChromeTokens(ct);
        } else {
            theme.chrome = ct;
        }
    }

    if (scrollbarObj.exists()) {
        ScrollbarStyleTokens sb = theme.scrollbarStyle;
        if (!ReadScrollbarStyle(ctx, scrollbarObj, sb)) {
            return ctx.err;
        }
        if (!root["scrollbars"].exists()) {
            theme.SetScrollbarStyle(sb);
        } else {
            theme.scrollbarStyle = sb;
        }
    }

    if (sliderObj.exists()) {
        SliderStyleTokens sl = theme.sliderStyle;
        if (!ReadSliderStyle(ctx, sliderObj, sl)) {
            return ctx.err;
        }
        if (!root["sliders"].exists()) {
            theme.SetSliderStyle(sl);
        } else {
            theme.sliderStyle = sl;
        }
    }

    if (!ReadShellMetrics(ctx, root["shell"], theme.shell) ||
        !ReadShadows(ctx, root["shadows"], theme.shadows) ||
        !ReadBevelPalette(ctx, root["bevel"], theme.bevel) ||
        !ReadPalette(ctx, root["palette"], theme.palette) ||
        !ReadSyntaxPalette(ctx, root["syntax"], theme.syntax) ||
        !ReadVariants(ctx, root["variants"], theme.variants) ||
        !ReadFloatScale6(ctx, root["spacing"], theme.spacing) ||
        !ReadFloatScale6(ctx, root["radius"], theme.radius) ||
        !ReadTypography(ctx, root["typography"], theme.typography)) {
        return ctx.err;
    }

    // Optional dialog overlay palette (`null` clears a preset-provided overlay)
    if (const ValueView overlayObj = root["overlayPalette"]; overlayObj.exists()) {
        if (overlayObj.is_null()) {
            theme.overlayPalette = keel::kNullOpt;
        } else {
            ThemePalette op = theme.overlayPalette.has_value() ? *theme.overlayPalette : theme.palette;
            if (!ReadPalette(ctx, overlayObj, op)) {
                return ctx.err;
            }
            theme.overlayPalette = op;
        }
    }

    const bool okTables =
        ReadKeyedTable(ctx, root["metrics"], kSizeKeys, theme.metrics, [](ReadCtx& c, ValueView v, ComponentMetrics& m) {
            return ReadFloatField(c, v, "defaultHeight", m.defaultHeight) &&
                   ReadFloatField(c, v, "fontSize", m.fontSize) &&
                   ReadFloatField(c, v, "companionFontSize", m.companionFontSize) &&
                   ReadFloatField(c, v, "descFontSize", m.descFontSize) &&
                   ReadFloatField(c, v, "paddingX", m.paddingX) &&
                   ReadFloatField(c, v, "paddingY", m.paddingY) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "iconSize", m.iconSize) &&
                   ReadFloatField(c, v, "minWidth", m.minWidth) &&
                   ReadFloatField(c, v, "defaultWidth", m.defaultWidth) &&
                   ReadFloatField(c, v, "badgeFontSize", m.badgeFontSize) &&
                   ReadFloatField(c, v, "itemGap", m.itemGap) &&
                   ReadFloatField(c, v, "badgeGap", m.badgeGap) &&
                   ReadFloatField(c, v, "lineGap", m.lineGap);
        }) &&
        ReadKeyedTable(ctx, root["scrollbars"], kSizeKeys, theme.scrollbars, [](ReadCtx& c, ValueView v, ScrollbarMetrics& m) {
            return ReadFloatField(c, v, "trackWidth", m.trackWidth) &&
                   ReadFloatField(c, v, "minThumbLength", m.minThumbLength) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "scrollStep", m.scrollStep) &&
                   ReadFloatField(c, v, "margin", m.margin) &&
                   ReadFloatField(c, v, "gutter", m.gutter);
        }) &&
        ReadKeyedTable(ctx, root["carousels"], kSizeKeys, theme.carousels, [](ReadCtx& c, ValueView v, CarouselMetrics& m) {
            return ReadFloatField(c, v, "arrowButtonSize", m.arrowButtonSize) &&
                   ReadFloatField(c, v, "iconSize", m.iconSize) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "margin", m.margin) &&
                   ReadFloatField(c, v, "gap", m.gap) &&
                   ReadFloatField(c, v, "gutter", m.gutter) &&
                   ReadFloatField(c, v, "scrollStep", m.scrollStep);
        }) &&
        ReadKeyedTable(ctx, root["switches"], kSizeKeys, theme.switches, [](ReadCtx& c, ValueView v, SwitchMetrics& m) {
            return ReadVec2Field(c, v, "trackSize", m.trackSize) &&
                   ReadFloatField(c, v, "knobDiameter", m.knobDiameter) &&
                   ReadFloatField(c, v, "knobPadding", m.knobPadding) &&
                   ReadFloatField(c, v, "gap", m.gap) &&
                   ReadFloatField(c, v, "labelGap", m.labelGap) &&
                   ReadFloatField(c, v, "descGap", m.descGap);
        }) &&
        ReadKeyedTable(ctx, root["checkboxes"], kSizeKeys, theme.checkboxes, [](ReadCtx& c, ValueView v, CheckboxMetrics& m) {
            return ReadFloatField(c, v, "boxSize", m.boxSize) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "gap", m.gap) &&
                   ReadFloatField(c, v, "labelGap", m.labelGap) &&
                   ReadFloatField(c, v, "descGap", m.descGap) &&
                   ReadFloatField(c, v, "strokeWidth", m.strokeWidth);
        }) &&
        ReadKeyedTable(ctx, root["inputs"], kSizeKeys, theme.inputs, [](ReadCtx& c, ValueView v, InputFieldMetrics& m) {
            return ReadFloatField(c, v, "defaultHeight", m.defaultHeight) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "paddingX", m.paddingX) &&
                   ReadFloatField(c, v, "labelGap", m.labelGap) &&
                   ReadFloatField(c, v, "descGap", m.descGap) &&
                   ReadFloatField(c, v, "strokeWidth", m.strokeWidth) &&
                   ReadFloatField(c, v, "iconSize", m.iconSize) &&
                   ReadFloatField(c, v, "defaultWidth", m.defaultWidth) &&
                   ReadFloatField(c, v, "minWidth", m.minWidth);
        }) &&
        ReadKeyedTable(ctx, root["selects"], kSizeKeys, theme.selects, [](ReadCtx& c, ValueView v, SelectMetrics& m) {
            return ReadFloatField(c, v, "defaultHeight", m.defaultHeight) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "paddingX", m.paddingX) &&
                   ReadFloatField(c, v, "labelGap", m.labelGap) &&
                   ReadFloatField(c, v, "descGap", m.descGap) &&
                   ReadFloatField(c, v, "strokeWidth", m.strokeWidth) &&
                   ReadFloatField(c, v, "iconSize", m.iconSize) &&
                   ReadFloatField(c, v, "itemHeight", m.itemHeight) &&
                   ReadFloatField(c, v, "defaultWidth", m.defaultWidth) &&
                   ReadFloatField(c, v, "minWidth", m.minWidth);
        }) &&
        ReadKeyedTable(ctx, root["headings"], kHeadingKeys, theme.headings, [](ReadCtx& c, ValueView v, HeadingMetrics& m) {
            return ReadFloatField(c, v, "titleFontSize", m.titleFontSize) &&
                   ReadFloatField(c, v, "subtitleFontSize", m.subtitleFontSize) &&
                   ReadFloatField(c, v, "badgeFontSize", m.badgeFontSize) &&
                   ReadFloatField(c, v, "iconSize", m.iconSize) &&
                   ReadFloatField(c, v, "gap", m.gap) &&
                   ReadFloatField(c, v, "badgeGap", m.badgeGap) &&
                   ReadFloatField(c, v, "lineGap", m.lineGap);
        }) &&
        ReadKeyedTable(ctx, root["sliders"], kSizeKeys, theme.sliders, [](ReadCtx& c, ValueView v, SliderMetrics& m) {
            return ReadFloatField(c, v, "defaultHeight", m.defaultHeight) &&
                   ReadFloatField(c, v, "trackHeight", m.trackHeight) &&
                   ReadFloatField(c, v, "thumbSize", m.thumbSize) &&
                   ReadFloatField(c, v, "cornerRadius", m.cornerRadius) &&
                   ReadFloatField(c, v, "tickSize", m.tickSize) &&
                   ReadFloatField(c, v, "labelGap", m.labelGap) &&
                   ReadFloatField(c, v, "tickGap", m.tickGap) &&
                   ReadFloatField(c, v, "descGap", m.descGap) &&
                   ReadFloatField(c, v, "defaultWidth", m.defaultWidth);
        });

    if (!okTables) {
        return ctx.err;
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

keel::Error UiTheme::SaveJsonFile(keel::StringRef path, bool pretty, bool minimalDiff) const noexcept {
    keel::String text = minimalDiff ? ToJsonDiff(pretty) : ToJson(pretty);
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
