#pragma once

#include "keel/core.h"
#include "keel/ref.h"
#include "keel/static_array.h"

namespace guikit {

/// Architectural framing style for application shell chrome (Toolbar, Sidebar, ActivityBar, BottomPanel, StatusBar).
enum class ShellStyle : keel::u8 {
    Docked = 0, ///< Flush edge-to-edge panels (0px outer padding, 0px panel gap, 0px radius, 1px inner-seam divider)
    Floating    ///< Detached floating islands (outer window padding, inter-panel gap, rounded corners, 4-sided border)
};

/// Structural visual language / look-and-feel (zero hardcoded colors; orthogonal to `ThemePalette`).
enum class ChromeStyle : keel::u8 {
    Modern = 0,  ///< Flat vector surfaces, soft ambient shadows, rounded corners, overlay scrollbars
    Fluent,      ///< Directional 1px lighting, bottom-accent input fields, left-accent selection bars (Win11 style)
    Classic3D,   ///< 2px raised/sunken/etched 3D bevels, sharp corners, 1dp press shift, 3D controls (Classic 98 style)
    Brutalist,   ///< Bold 2px borders, hard offset shadows, sharp corners, flat controls
    Glass,       ///< Frosted & refractive translucent glass with GPU backdrop blur and specular rim lighting
    Luminous,    ///< Modern studio tonal gradient surfaces with luminous top-left gradient borders (single-pass, zero blur)
    Terminal     ///< DOS text-mode UI (Norton Commander / FAR): double box-line frames, `[ ]` brackets, hard shadows, monospace
};

inline constexpr keel::usize kChromeStyleCount = 7u;

/// Human-readable display name for a `ChromeStyle`.
[[nodiscard]] constexpr keel::StringRef ChromeStyleName(ChromeStyle style) noexcept {
    switch (style) {
        case ChromeStyle::Modern:    return "Modern";
        case ChromeStyle::Fluent:    return "Fluent";
        case ChromeStyle::Classic3D: return "Classic 3D";
        case ChromeStyle::Brutalist: return "Brutalist";
        case ChromeStyle::Glass:     return "Glass";
        case ChromeStyle::Luminous:  return "Luminous";
        case ChromeStyle::Terminal:  return "Terminal";
    }
    return "Modern";
}

/// Canonical display-name table for all `kChromeStyleCount` chrome styles.
inline constexpr keel::StaticArray<keel::StringRef, kChromeStyleCount> kChromeStyleNames = []() constexpr noexcept {
    keel::StaticArray<keel::StringRef, kChromeStyleCount> arr{};
    for (keel::usize i = 0u; i < kChromeStyleCount; ++i) {
        arr[i] = ChromeStyleName(keel::from_underlying<ChromeStyle>(i));
    }
    return arr;
}();

/// Primary UI typeface family for default UI text (honored globally and locally inside any `ui.Zone(...)`).
enum class UiTypeface : keel::u8 {
    Proportional = 0, ///< Default proportional UI face (Roboto)
    Monospace         ///< Monospace UI face for all UI text (JetBrains Mono) - text-mode / terminal look
};

inline constexpr keel::usize kUiTypefaceCount = 2u;

/// Human-readable display name for a `UiTypeface`.
[[nodiscard]] constexpr keel::StringRef UiTypefaceName(UiTypeface face) noexcept {
    switch (face) {
        case UiTypeface::Proportional: return "Proportional";
        case UiTypeface::Monospace:    return "Monospace";
    }
    return "Proportional";
}

/// Semantic accent fill treatment applied to Primary / Success / Warning / Danger / Info variants.
enum class FillStyle : keel::u8 {
    Solid = 0,   ///< Saturated semantic fills with high-contrast foreground text (classic default)
    Soft,        ///< Material 3 / Radix tonal tinted surfaces with matching vibrant ink and hairline borders
    Outline,     ///< Minimalist transparent fill with crisp semantic borders and tinted hover states
    Gradient     ///< Palette-harmonized multi-hue gradients with luminous borders and Glass gradient tinting
};

inline constexpr keel::usize kFillStyleCount = 4u;

/// Human-readable display name for a `FillStyle`.
[[nodiscard]] constexpr keel::StringRef FillStyleName(FillStyle style) noexcept {
    switch (style) {
        case FillStyle::Solid:    return "Solid";
        case FillStyle::Soft:     return "Soft (Tonal)";
        case FillStyle::Outline:  return "Outline";
        case FillStyle::Gradient: return "Gradient";
    }
    return "Solid";
}

/// Canonical display-name table for all `kFillStyleCount` fill styles.
inline constexpr keel::StaticArray<keel::StringRef, kFillStyleCount> kFillStyleNames = []() constexpr noexcept {
    keel::StaticArray<keel::StringRef, kFillStyleCount> arr{};
    for (keel::usize i = 0u; i < kFillStyleCount; ++i) {
        arr[i] = FillStyleName(keel::from_underlying<FillStyle>(i));
    }
    return arr;
}();

/// Structural frame treatment applied by the active `IStylePainter` to surfaces and buttons.
enum class FrameTreatment : keel::u8 {
    Flat = 0,       ///< Clean vector fill + uniform stroke (Modern)
    Directional1px, ///< Subtle 1px top-bright / bottom-dark directional lighting (Fluent / Win11)
    Bevel3D,        ///< Classic 2px raised/sunken/etched 3D bevel frames (Classic3D / Classic 98)
    HardShadow,     ///< High-contrast crisp 2px border + hard non-blurred offset shadow (Brutalist)
    Glass,          ///< Refractive & frosted backdrop-blur glass with specular rim lighting (Glass)
    GradientSurface,///< Studio tonal gradient surfaces + directional luminous gradient borders (Luminous)
    BoxLine         ///< Text-mode box-drawing frames: double `═` panel/dialog lines, single `─` wells, `[ ]` buttons, hard shadow (Terminal)
};

/// Structural treatment for editable input & selection field wells (`fields/`).
enum class FieldTreatment : keel::u8 {
    Outlined = 0,   ///< Standard uniform border around input slot (Modern / Brutalist)
    BottomAccent,   ///< Subtle outline with emphasized bottom accent bar on focus (Fluent)
    Sunken3D,       ///< Classic 2px sunken 3D input well (Classic3D)
    Filled          ///< Soft tonal background fill with minimal resting border
};

/// Structural treatment for inline/embedded field action buttons (`Select` chevron, `DatePicker`, `SpinBox` steppers).
enum class FieldButtonStyle : keel::u8 {
    Ghost = 0,      ///< Transparent inline trigger with subtle hover tint (Modern / Fluent)
    Framed,         ///< Crisp outlined button inside/beside field (Brutalist)
    Raised3D,       ///< Classic raised 3D bevel trigger button (Classic3D)
    Glyph           ///< Bare frameless glyph trigger (`↓`, `▲▼`) without hover pill (Terminal)
};

/// Keyboard focus indicator treatment rendered by `IStylePainter`.
enum class FocusStyle : keel::u8 {
    OuterRing = 0,  ///< Standard outer focus ring stroke (Modern / Fluent)
    InnerFrame,     ///< Classic inset focus outline inside control bounds (Classic3D)
    BorderAccent,   ///< Bold border accent highlight (Brutalist)
    ColorOnly       ///< No ring: focus shown purely by color (highlighted `[ ]` brackets / fill) (Terminal)
};

/// Selected/hovered row highlight style for menus, popups, lists, sidebars, tables, and trees.
enum class SelectionHighlightStyle : keel::u8 {
    Tonal = 0,      ///< Soft surfaceHover / subtle accent tint preserving primary text ink (Modern)
    LeftAccentBar,  ///< Soft tonal fill + crisp vertical accent pill bar on leading edge (Fluent)
    SolidAccent     ///< Full solid accent fill with `palette.accentText` foreground ink (Classic3D / Brutalist)
};

/// Structural treatment for separators and docked panel seams.
enum class DividerStyle : keel::u8 {
    Hairline = 0,   ///< Clean 1px hairline stroke (Modern / Fluent)
    Etched3D,       ///< 2px etched 3D groove (Classic3D)
    Bold            ///< 2px high-contrast stroke (Brutalist)
};

/// Structural treatment for `Checkbox` and `Radio` indicators.
enum class CheckControlStyle : keel::u8 {
    FilledAccent = 0, ///< Solid accent fill with contrasting check/dot ink when checked (Modern / Fluent / Brutalist)
    SunkenInk,        ///< Sunken inputBackground well with primary-text check/dot ink (Classic3D)
    Glyph             ///< Text-mode `[x]` brackets / `(•)` parentheses with primary-text ink (Terminal)
};

/// Structural geometry of `Slider` / `StepSlider` / `RangeSlider` thumb knobs.
enum class SliderThumbShape : keel::u8 {
    Circle = 0,     ///< Modern circular thumb knob (`Modern`)
    Ring,           ///< Concentric outer ring with responsive accent inner core (`Fluent` / Win11)
    Square,         ///< Sharp rectangular thumb with bold border & hard shadow (`Brutalist` or zero radius)
    Pointer3D,      ///< Smooth vector pentagonal 3D pointer thumb with bevel edges (`Classic3D`)
    Bar             ///< Tactile cross-axis fader handle with center indicator notch (DAW / SCADA / CAD)
};

inline constexpr keel::usize kSliderThumbShapeCount = 5u;

/// Human-readable display name for a `SliderThumbShape`.
[[nodiscard]] constexpr keel::StringRef SliderThumbShapeName(SliderThumbShape shape) noexcept {
    switch (shape) {
        case SliderThumbShape::Circle:    return "Circle";
        case SliderThumbShape::Ring:      return "Ring (Fluent)";
        case SliderThumbShape::Square:    return "Square";
        case SliderThumbShape::Pointer3D: return "Pointer 3D";
        case SliderThumbShape::Bar:       return "Bar (Fader)";
    }
    return "Circle";
}

/// Structural fill treatment of slider tracks.
enum class SliderTrackStyle : keel::u8 {
    Filled = 0,     ///< Active track range filled with semantic accent color
    NeutralGroove   ///< Neutral recessed groove unless explicit accent is set (Classic3D)
};

inline constexpr keel::usize kSliderTrackStyleCount = 2u;

/// Human-readable display name for a `SliderTrackStyle`.
[[nodiscard]] constexpr keel::StringRef SliderTrackStyleName(SliderTrackStyle style) noexcept {
    switch (style) {
        case SliderTrackStyle::Filled:        return "Filled";
        case SliderTrackStyle::NeutralGroove: return "Neutral Groove";
    }
    return "Filled";
}

/// Visual style of discrete tick marks on `StepSlider` and `HybridSlider`.
enum class SliderTickStyle : keel::u8 {
    Dot = 0,        ///< Centered dots on the track (Modern / Fluent)
    Line,           ///< Short hairline marks below/beside the track (Classic3D / DAW / instruments)
    Notch           ///< Thin perpendicular notches cutting across the track
};

inline constexpr keel::usize kSliderTickStyleCount = 3u;

/// Human-readable display name for a `SliderTickStyle`.
[[nodiscard]] constexpr keel::StringRef SliderTickStyleName(SliderTickStyle style) noexcept {
    switch (style) {
        case SliderTickStyle::Dot:   return "Dot";
        case SliderTickStyle::Line:  return "Line";
        case SliderTickStyle::Notch: return "Notch";
    }
    return "Dot";
}

/// End-cap shape of slider tracks (`Slider`, `StepSlider`, `RangeSlider`, `HybridSlider`).
enum class SliderTrackCaps : keel::u8 {
    Round = 0,      ///< Pill-rounded end caps (radius = thickness * 0.5)
    Square          ///< Crisp 0dp rectangular end caps (DAW / SCADA / Classic3D / Brutalist)
};

inline constexpr keel::usize kSliderTrackCapsCount = 2u;

/// Human-readable display name for a `SliderTrackCaps`.
[[nodiscard]] constexpr keel::StringRef SliderTrackCapsName(SliderTrackCaps caps) noexcept {
    switch (caps) {
        case SliderTrackCaps::Round:  return "Round";
        case SliderTrackCaps::Square: return "Square";
    }
    return "Round";
}

/// Structural fill style for `ProgressBar`.
enum class ProgressFillStyle : keel::u8 {
    Smooth = 0,     ///< Continuous bar (rounded or sharp according to theme radius)
    Segmented,      ///< Classic sunken trough with segmented rectangular blocks (Classic3D)
    Blocks          ///< Text-mode `████░░░░` cell-quantized solid blocks on a shaded track (Terminal)
};

/// Structural rendering style for `TabBar`.
enum class TabBarChrome : keel::u8 {
    Modern = 0,     ///< Standard GuiKit Underline / Card / Pill / Folder tabs
    Classic3D,      ///< Contiguous chamfered 3D property-sheet tabs (zero gap)
    Bracket         ///< Text-mode `[ Tab ]` items: active tab on inverse fill, focus via highlighted brackets (Terminal)
};

/// Structural corner shape for badges, counters, and tags.
enum class BadgeShape : keel::u8 {
    Pill = 0,       ///< Fully rounded capsule (height * 0.5)
    Rounded,        ///< Subtle rounded corners (Fluent)
    Sharp           ///< 0dp sharp rectangular corners (Classic3D / Brutalist)
};

/// Text rendering treatment for disabled controls.
enum class DisabledTextStyle : keel::u8 {
    Opacity = 0,    ///< Standard alpha attenuation (`theme.disabledOpacity`)
    Embossed3D      ///< Classic 1px highlight-drop + shadow-ink embossing (derived from `BevelPalette`)
};

/// Structural chrome style for scrollbar track, thumb, and optional stepper buttons.
enum class ScrollbarChromeStyle : keel::u8 {
    Modern = 0,     ///< Rounded pill thumb without stepper buttons (Modern / Fluent)
    Flat,           ///< Wide sharp 0dp flat rectangular track, thumb & borderless chevron buttons (Windows 10 / VS Code)
    ClassicBevel,   ///< 3D raised bevel buttons & thumb, sunken track (Classic3D)
    Framed,         ///< Sharp 0dp geometric scrollbar with bold rail divider, bordered thumb & chevron buttons (Brutalist)
    Shaded          ///< Text-mode `▲ ░░▓░░ ▼` scrollbar: shaded track, solid block thumb, triangle steppers (Terminal)
};

inline constexpr keel::usize kScrollbarChromeStyleCount = 5u;

/// Human-readable display name for a `ScrollbarChromeStyle`.
[[nodiscard]] constexpr keel::StringRef ScrollbarChromeStyleName(ScrollbarChromeStyle style) noexcept {
    switch (style) {
        case ScrollbarChromeStyle::Modern:       return "Modern";
        case ScrollbarChromeStyle::Flat:         return "Flat";
        case ScrollbarChromeStyle::ClassicBevel: return "Classic 3D";
        case ScrollbarChromeStyle::Framed:       return "Framed";
        case ScrollbarChromeStyle::Shaded:       return "Shaded";
    }
    return "Modern";
}

/// 16-field declarative structural look-and-feel matrix consumed by `IStylePainter` (zero colors).
struct ChromeTokens {
    FrameTreatment          frame{FrameTreatment::Flat};
    FieldTreatment          field{FieldTreatment::Outlined};
    FieldButtonStyle        fieldButton{FieldButtonStyle::Ghost};
    FocusStyle              focus{FocusStyle::OuterRing};
    SelectionHighlightStyle selection{SelectionHighlightStyle::Tonal};
    DividerStyle            divider{DividerStyle::Hairline};
    CheckControlStyle       checkControl{CheckControlStyle::FilledAccent};
    SliderThumbShape        sliderThumb{SliderThumbShape::Circle};
    SliderTrackStyle        sliderTrack{SliderTrackStyle::Filled};
    ProgressFillStyle       progressFill{ProgressFillStyle::Smooth};
    TabBarChrome            tabChrome{TabBarChrome::Modern};
    BadgeShape              badgeShape{BadgeShape::Pill};
    DisabledTextStyle       disabledText{DisabledTextStyle::Opacity};
    ScrollbarChromeStyle    scrollbar{ScrollbarChromeStyle::Modern};
    keel::f32               buttonPressOffset{0.0f}; ///< Content shift in dp on pressed/active buttons
    keel::f32               tabGapOverride{-1.0f};   ///< >= 0 overrides default TabBar item gap (e.g. 0.0f for Classic3D)

    [[nodiscard]] static constexpr ChromeTokens FromStyle(ChromeStyle style) noexcept {
        switch (style) {
            case ChromeStyle::Modern:
                return ChromeTokens{};
            case ChromeStyle::Fluent:
                return ChromeTokens{
                    .frame             = FrameTreatment::Directional1px,
                    .field             = FieldTreatment::BottomAccent,
                    .fieldButton       = FieldButtonStyle::Ghost,
                    .focus             = FocusStyle::OuterRing,
                    .selection         = SelectionHighlightStyle::LeftAccentBar,
                    .divider           = DividerStyle::Hairline,
                    .checkControl      = CheckControlStyle::FilledAccent,
                    .sliderThumb       = SliderThumbShape::Ring,
                    .sliderTrack       = SliderTrackStyle::Filled,
                    .progressFill      = ProgressFillStyle::Smooth,
                    .tabChrome         = TabBarChrome::Modern,
                    .badgeShape        = BadgeShape::Rounded,
                    .disabledText      = DisabledTextStyle::Opacity,
                    .scrollbar         = ScrollbarChromeStyle::Modern,
                    .buttonPressOffset = 0.0f,
                    .tabGapOverride    = -1.0f
                };
            case ChromeStyle::Classic3D:
                return ChromeTokens{
                    .frame             = FrameTreatment::Bevel3D,
                    .field             = FieldTreatment::Sunken3D,
                    .fieldButton       = FieldButtonStyle::Raised3D,
                    .focus             = FocusStyle::InnerFrame,
                    .selection         = SelectionHighlightStyle::SolidAccent,
                    .divider           = DividerStyle::Etched3D,
                    .checkControl      = CheckControlStyle::SunkenInk,
                    .sliderThumb       = SliderThumbShape::Pointer3D,
                    .sliderTrack       = SliderTrackStyle::NeutralGroove,
                    .progressFill      = ProgressFillStyle::Segmented,
                    .tabChrome         = TabBarChrome::Classic3D,
                    .badgeShape        = BadgeShape::Sharp,
                    .disabledText      = DisabledTextStyle::Embossed3D,
                    .scrollbar         = ScrollbarChromeStyle::ClassicBevel,
                    .buttonPressOffset = 1.0f,
                    .tabGapOverride    = 0.0f
                };
            case ChromeStyle::Brutalist:
                return ChromeTokens{
                    .frame             = FrameTreatment::HardShadow,
                    .field             = FieldTreatment::Outlined,
                    .fieldButton       = FieldButtonStyle::Framed,
                    .focus             = FocusStyle::BorderAccent,
                    .selection         = SelectionHighlightStyle::SolidAccent,
                    .divider           = DividerStyle::Bold,
                    .checkControl      = CheckControlStyle::FilledAccent,
                    .sliderThumb       = SliderThumbShape::Square,
                    .sliderTrack       = SliderTrackStyle::Filled,
                    .progressFill      = ProgressFillStyle::Smooth,
                    .tabChrome         = TabBarChrome::Modern,
                    .badgeShape        = BadgeShape::Sharp,
                    .disabledText      = DisabledTextStyle::Opacity,
                    .scrollbar         = ScrollbarChromeStyle::Framed,
                    .buttonPressOffset = 1.0f,
                    .tabGapOverride    = 0.0f
                };
            case ChromeStyle::Glass:
                return ChromeTokens{
                    .frame             = FrameTreatment::Glass,
                    .field             = FieldTreatment::Filled,
                    .fieldButton       = FieldButtonStyle::Ghost,
                    .focus             = FocusStyle::OuterRing,
                    .selection         = SelectionHighlightStyle::Tonal,
                    .divider           = DividerStyle::Hairline,
                    .checkControl      = CheckControlStyle::FilledAccent,
                    .sliderThumb       = SliderThumbShape::Circle,
                    .sliderTrack       = SliderTrackStyle::Filled,
                    .progressFill      = ProgressFillStyle::Smooth,
                    .tabChrome         = TabBarChrome::Modern,
                    .badgeShape        = BadgeShape::Pill,
                    .disabledText      = DisabledTextStyle::Opacity,
                    .scrollbar         = ScrollbarChromeStyle::Modern,
                    .buttonPressOffset = 0.0f,
                    .tabGapOverride    = -1.0f
                };
            case ChromeStyle::Terminal:
                return ChromeTokens{
                    .frame             = FrameTreatment::BoxLine,
                    .field             = FieldTreatment::Filled,
                    .fieldButton       = FieldButtonStyle::Glyph,
                    .focus             = FocusStyle::ColorOnly,
                    .selection         = SelectionHighlightStyle::SolidAccent,
                    .divider           = DividerStyle::Hairline,
                    .checkControl      = CheckControlStyle::Glyph,
                    .sliderThumb       = SliderThumbShape::Square,
                    .sliderTrack       = SliderTrackStyle::Filled,
                    .progressFill      = ProgressFillStyle::Blocks,
                    .tabChrome         = TabBarChrome::Bracket,
                    .badgeShape        = BadgeShape::Sharp,
                    .disabledText      = DisabledTextStyle::Opacity,
                    .scrollbar         = ScrollbarChromeStyle::Shaded,
                    .buttonPressOffset = 0.0f,
                    .tabGapOverride    = 0.0f
                };
            case ChromeStyle::Luminous:
                return ChromeTokens{
                    .frame             = FrameTreatment::GradientSurface,
                    .field             = FieldTreatment::Filled,
                    .fieldButton       = FieldButtonStyle::Ghost,
                    .focus             = FocusStyle::OuterRing,
                    .selection         = SelectionHighlightStyle::Tonal,
                    .divider           = DividerStyle::Hairline,
                    .checkControl      = CheckControlStyle::FilledAccent,
                    .sliderThumb       = SliderThumbShape::Ring,
                    .sliderTrack       = SliderTrackStyle::Filled,
                    .progressFill      = ProgressFillStyle::Smooth,
                    .tabChrome         = TabBarChrome::Modern,
                    .badgeShape        = BadgeShape::Pill,
                    .disabledText      = DisabledTextStyle::Opacity,
                    .scrollbar         = ScrollbarChromeStyle::Modern,
                    .buttonPressOffset = 0.0f,
                    .tabGapOverride    = -1.0f
                };
        }
        return ChromeTokens{};
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const ChromeTokens& c) noexcept {
        h.add(
            c.frame, c.field, c.fieldButton, c.focus, c.selection,
            c.divider, c.checkControl, c.sliderThumb, c.sliderTrack,
            c.progressFill, c.tabChrome, c.badgeShape, c.disabledText,
            c.scrollbar, c.buttonPressOffset, c.tabGapOverride
        );
    }
};

/// Visual style of scrollbar stepper arrow glyphs (Up/Down or Left/Right).
enum class ScrollbarArrowStyle : keel::u8 {
    None = 0,       ///< Buttonless scrollbar
    Triangle,       ///< Solid filled triangle (Classic3D)
    Chevron         ///< Vector V-chevron (Framed / Brutalist)
};

/// Structural scrollbar configuration tokens in `UiTheme` (zero hardcoded colors; all colors derive from `ThemePalette`).
struct ScrollbarStyleTokens {
    ScrollbarChromeStyle chrome{ScrollbarChromeStyle::Modern};
    ScrollbarArrowStyle  arrowStyle{ScrollbarArrowStyle::None};
    bool                 showButtons{false};     ///< Show Up/Down (or Left/Right) stepper buttons
    bool                 alwaysShowTrack{true};  ///< Render track background even when not hovered
    bool                 showCornerBox{false};   ///< Fill bottom-right intersection when both V & H scrollbars are visible
    keel::f32            thumbInset{0.0f};       ///< Cross-axis inset of thumb inside track in dp
    keel::f32            buttonSize{0.0f};       ///< Stepper button length along scroll axis (0 = square matching trackWidth)

    [[nodiscard]] static constexpr ScrollbarStyleTokens Modern() noexcept {
        return ScrollbarStyleTokens{};
    }

    /// Palette-pure scrollbar tokens driven by `ScrollbarChromeStyle` (zero hardcoded colors; adapts to any Dark/Light theme).
    [[nodiscard]] static constexpr ScrollbarStyleTokens ForChrome(ScrollbarChromeStyle c) noexcept {
        ScrollbarStyleTokens s{};
        s.chrome = c;
        switch (c) {
            case ScrollbarChromeStyle::Modern:
                return s;
            case ScrollbarChromeStyle::Flat:
                s.arrowStyle      = ScrollbarArrowStyle::Chevron;
                s.showButtons     = true;
                s.showCornerBox   = true;
                s.thumbInset      = 0.0f;
                return s;
            case ScrollbarChromeStyle::ClassicBevel:
            case ScrollbarChromeStyle::Shaded:
                s.arrowStyle      = ScrollbarArrowStyle::Triangle;
                s.showButtons     = true;
                s.showCornerBox   = true;
                return s;
            case ScrollbarChromeStyle::Framed:
                s.arrowStyle      = ScrollbarArrowStyle::Chevron;
                s.showButtons     = true;
                s.showCornerBox   = true;
                s.thumbInset      = 2.0f;
                return s;
        }
        return s;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const ScrollbarStyleTokens& s) noexcept {
        h.add(s.chrome, s.arrowStyle, s.showButtons, s.alwaysShowTrack, s.showCornerBox, s.thumbInset, s.buttonSize);
    }
};

/// Structural slider configuration tokens in `UiTheme` (zero hardcoded colors; shared by Slider, StepSlider, RangeSlider, HybridSlider).
struct SliderStyleTokens {
    SliderThumbShape thumbShape{SliderThumbShape::Circle};
    SliderTrackStyle trackStyle{SliderTrackStyle::Filled};
    SliderTickStyle  tickStyle{SliderTickStyle::Dot};
    SliderTrackCaps  trackCaps{SliderTrackCaps::Round};
    keel::f32        trackHeight{0.0f}; ///< Optional Md track thickness override in dp (<= 0 = theme/chrome default)
    keel::f32        thumbSize{0.0f};   ///< Optional Md thumb size override in dp (<= 0 = theme size default)

    [[nodiscard]] static constexpr SliderStyleTokens Modern() noexcept {
        return SliderStyleTokens{};
    }

    [[nodiscard]] static constexpr SliderStyleTokens ForChrome(const ChromeTokens& chrome) noexcept {
        SliderStyleTokens s{};
        s.thumbShape = chrome.sliderThumb;
        s.trackStyle = chrome.sliderTrack;
        s.tickStyle  = (chrome.sliderThumb == SliderThumbShape::Pointer3D)
            ? SliderTickStyle::Line
            : SliderTickStyle::Dot;
        s.trackCaps  = (chrome.frame == FrameTreatment::Bevel3D || chrome.frame == FrameTreatment::HardShadow ||
                        chrome.frame == FrameTreatment::BoxLine)
            ? SliderTrackCaps::Square
            : SliderTrackCaps::Round;
        return s;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const SliderStyleTokens& s) noexcept {
        h.add(s.thumbShape, s.trackStyle, s.tickStyle, s.trackCaps, s.trackHeight, s.thumbSize);
    }
};

} // namespace guikit
