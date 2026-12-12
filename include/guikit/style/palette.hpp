#pragma once

#include "guikit/graphics/color.hpp"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/static_array.h"

namespace guikit {

/// Universal color theme modes.
enum class ThemeMode : keel::u8 {
    Dark,
    Light
};

/// Curated built-in design system theme presets.
enum class ThemePreset : keel::u8 {
    Dark = 0,         ///< Modern Slate Dark (default)
    Light,            ///< Crisp Slate Light
    Nord,             ///< Arctic bluish dark (Polar Night + Frost)
    Dracula,          ///< Vibrant purple-charcoal dark
    CatppuccinMocha,  ///< Warm pastel dark (Catppuccin Mocha)
    CatppuccinLatte,  ///< Warm cream light (Catppuccin Latte)
    Industrial,       ///< High-contrast amber-on-obsidian SCADA / cockpit (Dark)
    IndustrialLight,  ///< Daylight brushed-steel & amber SCADA / engineering HMI (Light)
    HighContrastDark, ///< WCAG AAA high-contrast dark (sharp borders, max legibility)
    HighContrastLight,///< WCAG AAA high-contrast light
    Pulse,            ///< Signature GuiKit gradient dark theme (Obsidian + Hot Magenta + Electric Lime, Luminous x Gradient)
    PulseLight,       ///< Signature GuiKit gradient light theme (Pearl + Berry Magenta + Vivid Lime, Luminous x Gradient)
    Classic98,        ///< Classic 98 retro silver-gray & navy blue (0dp sharp corners)
    Commander         ///< Classic DOS/TUI file-manager palette (CGA blue panels, light-cyan ink, gray dialogs; Terminal chrome, monospace)
};

inline constexpr keel::usize kThemePresetCount = 14u;

/// Human-readable display name for a `ThemePreset`.
[[nodiscard]] constexpr keel::StringRef ThemePresetName(ThemePreset preset) noexcept {
    switch (preset) {
        case ThemePreset::Dark:              return "Dark";
        case ThemePreset::Light:             return "Light";
        case ThemePreset::Nord:              return "Nord";
        case ThemePreset::Dracula:           return "Dracula";
        case ThemePreset::CatppuccinMocha:   return "Catppuccin Mocha";
        case ThemePreset::CatppuccinLatte:   return "Catppuccin Latte";
        case ThemePreset::Industrial:        return "Industrial Dark";
        case ThemePreset::IndustrialLight:   return "Industrial Light";
        case ThemePreset::HighContrastDark:  return "High Contrast Dark";
        case ThemePreset::HighContrastLight: return "High Contrast Light";
        case ThemePreset::Pulse:             return "Pulse Dark";
        case ThemePreset::PulseLight:        return "Pulse Light";
        case ThemePreset::Classic98:         return "Classic 98";
        case ThemePreset::Commander:         return "Commander";
    }
    return "Dark";
}

/// Canonical display-name table for all `kThemePresetCount` presets (loop-populated so no entry can ever be omitted).
inline constexpr keel::StaticArray<keel::StringRef, kThemePresetCount> kThemePresetNames = []() constexpr noexcept {
    keel::StaticArray<keel::StringRef, kThemePresetCount> arr{};
    for (keel::usize i = 0u; i < kThemePresetCount; ++i) {
        arr[i] = ThemePresetName(keel::from_underlying<ThemePreset>(i));
    }
    return arr;
}();

/// Curated syntax highlighting scheme selectable independently from UI theme preset.
enum class SyntaxPreset : keel::u8 {
    Auto = 0,       ///< Match the active `ThemePreset` syntax palette
    VsCodeDark,     ///< VS Code Dark+ Modern
    Monokai,        ///< Monokai Pro
    Dracula,        ///< Dracula
    OneDark,        ///< Atom One Dark Pro
    Solarized,      ///< Solarized Dark
    GitHubLight,    ///< GitHub Light
    MatlabClassic   ///< MATLAB Classic Light
};

inline constexpr keel::usize kSyntaxPresetCount = 8u;

/// Human-readable display name for a `SyntaxPreset`.
[[nodiscard]] constexpr keel::StringRef SyntaxPresetName(SyntaxPreset preset) noexcept {
    switch (preset) {
        case SyntaxPreset::Auto:          return "Auto (Match Preset)";
        case SyntaxPreset::VsCodeDark:    return "VS Code Dark+";
        case SyntaxPreset::Monokai:       return "Monokai Pro";
        case SyntaxPreset::Dracula:       return "Dracula";
        case SyntaxPreset::OneDark:       return "One Dark Pro";
        case SyntaxPreset::Solarized:     return "Solarized Dark";
        case SyntaxPreset::GitHubLight:   return "GitHub Light";
        case SyntaxPreset::MatlabClassic: return "MATLAB Classic";
    }
    return "Auto (Match Preset)";
}

/// Canonical display-name table for all `kSyntaxPresetCount` syntax presets.
inline constexpr keel::StaticArray<keel::StringRef, kSyntaxPresetCount> kSyntaxPresetNames = []() constexpr noexcept {
    keel::StaticArray<keel::StringRef, kSyntaxPresetCount> arr{};
    for (keel::usize i = 0u; i < kSyntaxPresetCount; ++i) {
        arr[i] = SyntaxPresetName(keel::from_underlying<SyntaxPreset>(i));
    }
    return arr;
}();

/// 4-tone 3D bevel color palette dynamically derived from `ThemePalette` (for both Dark and Light palettes).
struct BevelPalette {
    Color highlightOuter{255, 255, 255, 255}; ///< Outer top/left bright edge
    Color highlightInner{223, 223, 223, 255}; ///< Inner top/left light edge
    Color shadowInner{128, 128, 128, 255};    ///< Inner bottom/right shadow edge
    Color shadowOuter{0, 0, 0, 255};          ///< Outer bottom/right deep edge

    template <typename H>
    friend constexpr void keel_hash(H& h, const BevelPalette& b) noexcept {
        h.add(b.highlightOuter, b.highlightInner, b.shadowInner, b.shadowOuter);
    }
};

/// Color palette definition for an entire theme.
struct ThemePalette {
    // 1. Surface and viewport backgrounds
    Color background;       ///< Main viewport clear color (#0B0F19 dark / #F1F5F9 light)
    Color surface;          ///< Card / container fill (#1E293B dark / #FFFFFF light)
    Color surfaceHover;     ///< Hovered container / list item fill (#33415580 dark / #F1F5F9FF light)
    Color surfaceActive;    ///< Active / pressed item fill (#334155FF dark / #E2E8F0FF light)
    Color surfaceElevated;  ///< Dropdowns, floating popups, toolbars (#1E293B dark / #FFFFFF light)

    // 2. Borders and dividers
    Color border;           ///< Card / container border (#334155 dark / #E2E8F0 light)
    Color borderHover;      ///< Hovered control / card border (#64748B dark / #94A3B8 light)
    Color borderSubtle;     ///< Subtle separators and dividers (#33415580 dark / #E2E8F0FF light)
    Color focusRing;        ///< Focus outline glow (#38BDF8FF Sky-400 / #0284C7FF Sky-600)

    // 3. Text hierarchy
    Color textPrimary;      ///< High-contrast primary text (#F8FAFC dark / #0F172A light)
    Color textSecondary;    ///< Medium-contrast muted text (#94A3B8 dark / #64748B light)
    Color textMuted;        ///< Low-contrast subtle text (#64748B dark / #94A3B8 light)
    Color textDisabled;     ///< Disabled interaction text (#64748B80 dark / #94A3B880 light)

    // 4. Text input fields
    Color inputBackground;  ///< Textbox / input slot fill (#0F172A dark / #F8FAFC light)
    Color inputBorder;      ///< Textbox idle border (#334155 dark / #CBD5E1 light)
    Color caret;            ///< Text cursor caret (#38BDF8FF dark / #0284C7FF light)

    // 5. Interactive controls (Switch, Checkbox, Slider, Radio)
    Color controlTrack;        ///< Idle track fill of switch / checkbox (#1E293B dark / #E2E8F0 light)
    Color controlTrackHover;   ///< Hovered track fill (#334155 dark / #CBD5E1 light)
    Color controlKnob;         ///< Idle switch thumb / checkbox uncheck (#94A3B8 dark / #F8FAFC light)
    Color controlKnobHover;    ///< Hovered switch thumb (#E2E8F0 dark / #FFFFFF light)
    Color controlKnobActive;   ///< Checked thumb / active marker (#FFFFFF dark / #FFFFFF light)

    // 6. Accent brand
    Color accent;           ///< Primary brand / highlight color (#38BDF8 Sky-400 / #0284C7 Sky-600)
    Color accentHover;      ///< Primary brand hover color (#7DD3FC Sky-300 / #0369A1 Sky-700)
    Color accentText;       ///< Foreground text on accent fill (#0F172A dark / #FFFFFF light)

    template <typename H>
    friend constexpr void keel_hash(H& h, const ThemePalette& p) noexcept {
        h.add(
            p.background, p.surface, p.surfaceHover, p.surfaceActive, p.surfaceElevated,
            p.border, p.borderHover, p.borderSubtle, p.focusRing,
            p.textPrimary, p.textSecondary, p.textMuted, p.textDisabled,
            p.inputBackground, p.inputBorder, p.caret,
            p.controlTrack, p.controlTrackHover, p.controlKnob, p.controlKnobHover, p.controlKnobActive,
            p.accent, p.accentHover, p.accentText
        );
    }
};

/// Color set for rendering a widget variant across its interaction states.
struct VariantColors {
    Color bg;
    Color bgHover;
    Color bgActive;
    Color text;
    Color border;
    keel::f32 borderWidth{0.0f};

    template <typename H>
    friend constexpr void keel_hash(H& h, const VariantColors& v) noexcept {
        h.add(v.bg, v.bgHover, v.bgActive, v.text, v.border, v.borderWidth);
    }
};

/// Semantic category / severity level for inline code diagnostics and stack-trace markers.
enum class DiagnosticSeverity : keel::u8 {
    Info = 0,     ///< Informational diagnostic
    Warning = 1,  ///< Compiler / static analyzer / runtime warning
    Error = 2,    ///< Compiler / runtime throw-site error
    Hint = 3,     ///< Subtle unused-code / refactoring hint
    CallSite = 4  ///< Call-stack trace frame entering a failing callee
};

/// Returns monotonic priority rank for `DiagnosticSeverity` (`Hint = 0 < CallSite = 1 < Info = 2 < Warning = 3 < Error = 4`).
[[nodiscard]] constexpr keel::u8 DiagnosticSeverityRank(DiagnosticSeverity sev) noexcept {
    switch (sev) {
        case DiagnosticSeverity::Hint:     return 0u;
        case DiagnosticSeverity::CallSite: return 1u;
        case DiagnosticSeverity::Info:     return 2u;
        case DiagnosticSeverity::Warning:  return 3u;
        case DiagnosticSeverity::Error:    return 4u;
    }
    return 2u;
}

/// Visual underline geometry for inline `CodeDiagnostic` spans.
enum class DiagnosticUnderlineStyle : keel::u8 {
    Auto = 0, ///< Inherit from `SyntaxPalette::GetDiagnosticStyle(severity).underline`
    Wavy,     ///< Classic compiler/linter squiggle (`~~~`)
    Dashed,   ///< Crisp dashed underline (`- - -`, default for `CallSite`)
    Dotted,   ///< Subtle dotted underline (`· · ·`, default for `Hint`)
    Solid,    ///< Clean straight underline (`___`, ideal for TUI/terminal themes or links)
    None      ///< Suppress inline underline while preserving background tint, tooltip & ruler marker
};

/// Theme-configurable visual treatment for a semantic `DiagnosticSeverity` role inside `SyntaxPalette`.
struct DiagnosticStyle {
    Color color{0, 0, 0, 0};                                            ///< Underline / ruler / status ink (`alpha == 0` inherits `UiTheme` semantic accent with WCAG contrast)
    Color background{0, 0, 0, 0};                                       ///< Optional inline token background tint (`alpha == 0` = none)
    DiagnosticUnderlineStyle underline{DiagnosticUnderlineStyle::Wavy}; ///< Default inline underline geometry for this role

    [[nodiscard]] constexpr bool operator==(const DiagnosticStyle& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const DiagnosticStyle& d) noexcept {
        h.add(d.color, d.background, d.underline);
    }
};

/// Color palette for configurable code syntax highlighting and editor overlays.
struct SyntaxPalette {
    Color keyword;        ///< Control flow / language keywords (if, return, struct, const...)
    Color type;           ///< Built-in and standard types (int, float, std, string, UiTheme...)
    Color function;       ///< Function & method calls (Button, Format, DrawRect...)
    Color string;         ///< String and character literals ("...", '...')
    Color number;         ///< Numeric literals (42, 3.14f, 0xFF...)
    Color comment;        ///< Line and block comments (//..., /*...*/)
    Color preprocessor;   ///< Preprocessor directives (#include, #pragma...)
    Color punctuation;    ///< Operators, braces, parentheses, semicolons
    Color identifier;     ///< Default identifiers and plain code text
    Color lineHighlight;  ///< Subtle background tint for the active cursor line
    Color selectionBg;    ///< Background fill for selected text ranges
    Color editorBg{0, 0, 0, 0}; ///< Optional editor canvas background (alpha > 0 overrides theme inputBackground)
    Color gutterBg{0, 0, 0, 0}; ///< Optional gutter, minimap & status bar surface (alpha > 0 overrides theme default)
    DiagnosticStyle error{.underline = DiagnosticUnderlineStyle::Wavy};      ///< Error decoration style (`Wavy` by default, incl. MATLAB Classic)
    DiagnosticStyle warning{.underline = DiagnosticUnderlineStyle::Wavy};    ///< Warning decoration style
    DiagnosticStyle info{.underline = DiagnosticUnderlineStyle::Wavy};       ///< Info decoration style
    DiagnosticStyle hint{.underline = DiagnosticUnderlineStyle::Dotted};     ///< Hint decoration style (`Dotted` by default)
    DiagnosticStyle callSite{.underline = DiagnosticUnderlineStyle::Dashed}; ///< Stack-trace call-site decoration style (`Dashed` by default)
    Color searchMatchBg{0, 0, 0, 0};       ///< Optional passive Find match fill (alpha == 0 inherits theme Warning tint)
    Color activeSearchMatchBg{0, 0, 0, 0}; ///< Optional active Find match fill (alpha == 0 inherits theme Warning emphasis tint)
    Color breakpoint{0, 0, 0, 0};          ///< Optional debugger breakpoint marker color (alpha == 0 inherits theme Danger)
    Color executionLine{0, 0, 0, 0};       ///< Optional debugger active execution line accent (alpha == 0 inherits theme Warning)

    /// Returns the `DiagnosticStyle` rule corresponding to `sev`.
    [[nodiscard]] constexpr const DiagnosticStyle& GetDiagnosticStyle(DiagnosticSeverity sev) const noexcept {
        switch (sev) {
            case DiagnosticSeverity::Error:    return error;
            case DiagnosticSeverity::Warning:  return warning;
            case DiagnosticSeverity::Info:     return info;
            case DiagnosticSeverity::Hint:     return hint;
            case DiagnosticSeverity::CallSite: return callSite;
        }
        return info;
    }

    /// Mutable overload of `GetDiagnosticStyle(sev)`.
    [[nodiscard]] constexpr DiagnosticStyle& GetDiagnosticStyle(DiagnosticSeverity sev) noexcept {
        switch (sev) {
            case DiagnosticSeverity::Error:    return error;
            case DiagnosticSeverity::Warning:  return warning;
            case DiagnosticSeverity::Info:     return info;
            case DiagnosticSeverity::Hint:     return hint;
            case DiagnosticSeverity::CallSite: return callSite;
        }
        return info;
    }

    /// VS Code Dark+ Modern color scheme.
    [[nodiscard]] static constexpr SyntaxPalette VsCodeDark() noexcept {
        return SyntaxPalette{
            .keyword       = Color(197, 134, 192), // #C586C0 Orchid Purple
            .type          = Color(78, 201, 176),  // #4EC9B0 Teal Cyan
            .function      = Color(220, 220, 170), // #DCDCAA Soft Yellow
            .string        = Color(206, 145, 120), // #CE9178 Terracotta Orange
            .number        = Color(181, 206, 168), // #B5CEA8 Sage Green
            .comment       = Color(106, 153, 85),  // #6A9955 Olive Green
            .preprocessor  = Color(86, 156, 214),  // #569CD6 VS Code Blue
            .punctuation   = Color(212, 212, 212), // #D4D4D4 Light Silver
            .identifier    = Color(156, 220, 254), // #9CDCFE Ice Blue
            .lineHighlight = Color(255, 255, 255, 16),
            .selectionBg   = Color(38, 79, 120, 170),
            .editorBg      = Color(30, 30, 30),    // #1E1E1E VS Code Dark+ Editor
            .gutterBg      = Color(23, 23, 23),    // #171717 VS Code Dark+ Gutter
            .error         = {.color = Color(241, 76, 76, 240),   .underline = DiagnosticUnderlineStyle::Wavy},   // #F14C4C VS Code Error
            .warning       = {.color = Color(204, 167, 0, 240),   .underline = DiagnosticUnderlineStyle::Wavy},   // #CCA700 VS Code Warning
            .info          = {.color = Color(55, 148, 255, 235),  .underline = DiagnosticUnderlineStyle::Wavy},   // #3794FF VS Code Info
            .hint          = {.color = Color(176, 176, 176, 215), .underline = DiagnosticUnderlineStyle::Dotted}, // #B0B0B0 VS Code Hint
            .callSite      = {.color = Color(78, 201, 176, 235),  .underline = DiagnosticUnderlineStyle::Dashed}  // #4EC9B0 VS Code Teal
        };
    }

    /// Monokai Pro color scheme.
    [[nodiscard]] static constexpr SyntaxPalette Monokai() noexcept {
        return SyntaxPalette{
            .keyword       = Color(255, 97, 136),  // #FF6188 Monokai Pink/Red
            .type          = Color(120, 220, 232), // #78DCE8 Cyan
            .function      = Color(169, 220, 118), // #A9DC76 Lime Green
            .string        = Color(255, 216, 102), // #FFD866 Warm Yellow
            .number        = Color(171, 157, 242), // #AB9DF2 Lavender Purple
            .comment       = Color(114, 112, 114), // #727072 Warm Grey
            .preprocessor  = Color(252, 152, 103), // #FC9867 Coral Orange
            .punctuation   = Color(147, 146, 147), // #939293 Muted Silver
            .identifier    = Color(252, 252, 250), // #FCFCFA Warm White
            .lineHighlight = Color(255, 255, 255, 16),
            .selectionBg   = Color(255, 97, 136, 65),
            .editorBg      = Color(39, 40, 34),    // #272822 Authentic Monokai Olive-Charcoal
            .gutterBg      = Color(31, 32, 27),    // #1F201B Monokai Gutter
            .error         = {.color = Color(255, 97, 136, 240),  .underline = DiagnosticUnderlineStyle::Wavy},   // #FF6188 Monokai Red-Pink
            .warning       = {.color = Color(255, 216, 102, 240), .underline = DiagnosticUnderlineStyle::Wavy},   // #FFD866 Monokai Yellow
            .info          = {.color = Color(120, 220, 232, 235), .underline = DiagnosticUnderlineStyle::Wavy},   // #78DCE8 Monokai Cyan
            .hint          = {.color = Color(147, 146, 147, 220), .underline = DiagnosticUnderlineStyle::Dotted}, // #939293 Monokai Silver
            .callSite      = {.color = Color(252, 152, 103, 235), .underline = DiagnosticUnderlineStyle::Dashed}  // #FC9867 Monokai Coral
        };
    }

    /// Dracula color scheme.
    [[nodiscard]] static constexpr SyntaxPalette Dracula() noexcept {
        return SyntaxPalette{
            .keyword       = Color(255, 121, 198), // #FF79C6 Neon Pink
            .type          = Color(139, 233, 253), // #8BE9FD Cyan
            .function      = Color(80, 250, 123),  // #50FA7B Emerald Green
            .string        = Color(241, 250, 140), // #F1FA8C Pale Yellow
            .number        = Color(189, 147, 249), // #BD93F9 Violet
            .comment       = Color(98, 114, 164),  // #6272A4 Slate Blue-Grey
            .preprocessor  = Color(255, 184, 108), // #FFB86C Pastel Orange
            .punctuation   = Color(248, 248, 242), // #F8F8F2 Foreground
            .identifier    = Color(248, 248, 242), // #F8F8F2 Foreground
            .lineHighlight = Color(68, 71, 90, 95),
            .selectionBg   = Color(68, 71, 90, 185),
            .editorBg      = Color(40, 42, 54),    // #282A36 Authentic Dracula Background
            .gutterBg      = Color(33, 34, 44),    // #21222C Dracula Gutter
            .error         = {.color = Color(255, 85, 85, 240),   .underline = DiagnosticUnderlineStyle::Wavy},   // #FF5555 Dracula Red
            .warning       = {.color = Color(255, 184, 108, 240), .underline = DiagnosticUnderlineStyle::Wavy},   // #FFB86C Dracula Orange
            .info          = {.color = Color(139, 233, 253, 235), .underline = DiagnosticUnderlineStyle::Wavy},   // #8BE9FD Dracula Cyan
            .hint          = {.color = Color(138, 154, 198, 220), .underline = DiagnosticUnderlineStyle::Dotted}, // #8A9AC6 Lightened Comment
            .callSite      = {.color = Color(189, 147, 249, 235), .underline = DiagnosticUnderlineStyle::Dashed}  // #BD93F9 Dracula Purple
        };
    }

    /// Atom One Dark Pro color scheme.
    [[nodiscard]] static constexpr SyntaxPalette OneDark() noexcept {
        return SyntaxPalette{
            .keyword       = Color(198, 120, 221), // #C678DD Purple
            .type          = Color(229, 192, 123), // #E5C07B Gold
            .function      = Color(97, 175, 239),  // #61AFEF Blue
            .string        = Color(152, 195, 121), // #98C379 Green
            .number        = Color(209, 154, 102), // #D19A66 Orange
            .comment       = Color(92, 99, 112),   // #5C6370 Cool Grey
            .preprocessor  = Color(224, 108, 117), // #E06C75 Crimson Red
            .punctuation   = Color(171, 178, 191), // #ABB2BF Light Grey
            .identifier    = Color(224, 108, 117), // #E06C75 Coral Identifier
            .lineHighlight = Color(44, 49, 60, 120),
            .selectionBg   = Color(62, 68, 81, 185),
            .editorBg      = Color(40, 44, 52),    // #282C34 Authentic One Dark Background
            .gutterBg      = Color(33, 37, 43),    // #21252B One Dark Gutter
            .error         = {.color = Color(224, 108, 117, 240), .underline = DiagnosticUnderlineStyle::Wavy},   // #E06C75 One Dark Red
            .warning       = {.color = Color(229, 192, 123, 240), .underline = DiagnosticUnderlineStyle::Wavy},   // #E5C07B One Dark Gold
            .info          = {.color = Color(97, 175, 239, 235),  .underline = DiagnosticUnderlineStyle::Wavy},   // #61AFEF One Dark Blue
            .hint          = {.color = Color(132, 140, 156, 220), .underline = DiagnosticUnderlineStyle::Dotted}, // #848C9C Cool Slate
            .callSite      = {.color = Color(86, 182, 194, 235),  .underline = DiagnosticUnderlineStyle::Dashed}  // #56B6C2 One Dark Cyan
        };
    }

    /// MATLAB Editor Classic color scheme (authentic light desktop editor & Code Analyzer squiggles).
    [[nodiscard]] static constexpr SyntaxPalette MatlabClassic() noexcept {
        return SyntaxPalette{
            .keyword             = Color(0, 0, 255),        // #0000FF Classic MATLAB Blue
            .type                = Color(0, 114, 189),      // #0072BD MATLAB Ocean Blue
            .function            = Color(15, 23, 42),       // #0F172A Crisp Dark Function Call
            .string              = Color(160, 32, 240),     // #A020F0 Classic MATLAB Purple ('string')
            .number              = Color(180, 83, 9),       // #B45309 Deep Amber Numeric
            .comment             = Color(34, 139, 34),      // #228B22 Classic MATLAB Forest Green (% comment)
            .preprocessor        = Color(161, 98, 7),       // #A16207 Section Header (%%)
            .punctuation         = Color(51, 65, 85),       // #334155 Slate Operators
            .identifier          = Color(15, 23, 42),       // #0F172A Crisp Black/Charcoal
            .lineHighlight       = Color(254, 249, 195, 160), // Subtle MATLAB warm section/line tint
            .selectionBg         = Color(0, 114, 189, 55),
            .editorBg            = Color(255, 255, 255),    // #FFFFFF Classic MATLAB White Canvas
            .gutterBg            = Color(240, 242, 245),    // #F0F2F5 Classic MATLAB Light Grey Gutter
            .error               = {.color = Color(204, 0, 0, 245),     .underline = DiagnosticUnderlineStyle::Wavy},   // #CC0000 Classic MATLAB Error Red
            .warning             = {.color = Color(217, 119, 0, 245),   .underline = DiagnosticUnderlineStyle::Wavy},   // #D97700 Classic MATLAB Code Analyzer Amber-Orange
            .info                = {.color = Color(0, 114, 189, 240),   .underline = DiagnosticUnderlineStyle::Wavy},   // #0072BD Classic MATLAB Ocean Blue
            .hint                = {.color = Color(100, 116, 139, 220), .underline = DiagnosticUnderlineStyle::Dotted}, // #64748B Muted Slate
            .callSite            = {.color = Color(217, 83, 25, 245),   .underline = DiagnosticUnderlineStyle::Wavy},   // #D95319 Classic MATLAB Orange-Vermilion (Wavy)
            .searchMatchBg       = Color(255, 215, 0, 95),
            .activeSearchMatchBg = Color(255, 165, 0, 155),
            .breakpoint          = Color(204, 0, 0),
            .executionLine       = Color(217, 119, 6)
        };
    }

    /// Solarized Dark color scheme.
    [[nodiscard]] static constexpr SyntaxPalette Solarized() noexcept {
        return SyntaxPalette{
            .keyword       = Color(133, 153, 0),   // #859900 Solarized Green
            .type          = Color(181, 137, 0),   // #B58900 Solarized Yellow
            .function      = Color(38, 139, 210),  // #268BD2 Solarized Blue
            .string        = Color(42, 161, 152),  // #2AA198 Solarized Cyan
            .number        = Color(211, 54, 130),  // #D33682 Solarized Magenta
            .comment       = Color(88, 110, 117),  // #586E75 Base01
            .preprocessor  = Color(203, 75, 22),   // #CB4B16 Solarized Orange
            .punctuation   = Color(147, 161, 161), // #93A1A1 Base1
            .identifier    = Color(131, 148, 150), // #839496 Base0
            .lineHighlight = Color(7, 54, 66, 180),
            .selectionBg   = Color(38, 139, 210, 80),
            .editorBg      = Color(0, 43, 54),     // #002B36 Authentic Solarized Base03
            .gutterBg      = Color(7, 54, 66),     // #073642 Authentic Solarized Base02
            .error         = {.color = Color(220, 50, 47, 240),   .underline = DiagnosticUnderlineStyle::Wavy},   // #DC322F Solarized Red
            .warning       = {.color = Color(181, 137, 0, 240),   .underline = DiagnosticUnderlineStyle::Wavy},   // #B58900 Solarized Yellow
            .info          = {.color = Color(38, 139, 210, 235),  .underline = DiagnosticUnderlineStyle::Wavy},   // #268BD2 Solarized Blue
            .hint          = {.color = Color(131, 148, 150, 220), .underline = DiagnosticUnderlineStyle::Dotted}, // #839496 Base0
            .callSite      = {.color = Color(42, 161, 152, 235),  .underline = DiagnosticUnderlineStyle::Dashed}  // #2AA198 Solarized Cyan
        };
    }

    /// GitHub Light high-contrast color scheme.
    [[nodiscard]] static constexpr SyntaxPalette GitHubLight() noexcept {
        return SyntaxPalette{
            .keyword       = Color(207, 34, 46),   // #CF222E Crimson
            .type          = Color(149, 56, 0),    // #953800 Rust Orange
            .function      = Color(130, 80, 223),  // #8250DF Royal Purple
            .string        = Color(10, 48, 105),   // #0A3069 Deep Navy
            .number        = Color(5, 80, 174),    // #0550AE Cobalt Blue
            .comment       = Color(110, 119, 129), // #6E7781 Slate Grey
            .preprocessor  = Color(130, 80, 223),  // #8250DF Purple
            .punctuation   = Color(36, 41, 47),    // #24292F Charcoal
            .identifier    = Color(36, 41, 47),    // #24292F Charcoal
            .lineHighlight = Color(234, 245, 255, 190),
            .selectionBg   = Color(9, 105, 218, 55),
            .editorBg      = Color(255, 255, 255), // #FFFFFF GitHub Light Canvas
            .gutterBg      = Color(246, 248, 250), // #F6F8FA GitHub Light Subtle Gutter
            .error         = {.color = Color(207, 34, 46, 245),  .underline = DiagnosticUnderlineStyle::Wavy},   // #CF222E GitHub Primer Danger
            .warning       = {.color = Color(154, 103, 0, 245),  .underline = DiagnosticUnderlineStyle::Wavy},   // #9A6700 GitHub Primer Attention
            .info          = {.color = Color(9, 105, 218, 240),  .underline = DiagnosticUnderlineStyle::Wavy},   // #0969DA GitHub Primer Accent
            .hint          = {.color = Color(87, 96, 106, 220),  .underline = DiagnosticUnderlineStyle::Dotted}, // #57606A GitHub Primer Muted
            .callSite      = {.color = Color(130, 80, 223, 240), .underline = DiagnosticUnderlineStyle::Dashed}  // #8250DF GitHub Primer Done
        };
    }

    [[nodiscard]] constexpr bool operator==(const SyntaxPalette& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const SyntaxPalette& s) noexcept {
        h.add(
            s.keyword, s.type, s.function, s.string, s.number, s.comment,
            s.preprocessor, s.punctuation, s.identifier,
            s.lineHighlight, s.selectionBg, s.editorBg, s.gutterBg,
            s.error, s.warning, s.info, s.hint, s.callSite,
            s.searchMatchBg, s.activeSearchMatchBg, s.breakpoint, s.executionLine
        );
    }
};

} // namespace guikit
