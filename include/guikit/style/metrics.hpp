#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/sizing.hpp"
#include "keel/core.h"
#include "keel/ref.h"

namespace guikit {

/// Typographic metrics ratio representing line-height to font-size for standard UI text.
inline constexpr keel::f32 kDefaultLineHeightMultiplier = 1.35f;

/// Typographic metrics ratio representing average character advance to font-size for proportional text fallback.
inline constexpr keel::f32 kDefaultCharAdvanceRatio = 0.58f;

/// Typographic metrics ratio representing average character advance to font-size for monospace text fallback.
inline constexpr keel::f32 kMonospaceCharAdvanceRatio = 0.62f;

/// Metrics associated with a TextRole.
struct TypographyMetrics {
    keel::f32 fontSize;
    keel::f32 lineHeight;
    bool isMonospace;

    template <typename H>
    friend constexpr void keel_hash(H& h, const TypographyMetrics& m) noexcept {
        h.add(m.fontSize, m.lineHeight, m.isMonospace);
    }
};

/// Standardized component metrics associated with each UiSize.
struct ComponentMetrics {
    keel::f32 defaultHeight{0.0f};
    keel::f32 fontSize{0.0f};             ///< Primary label / control text size (LabelLarge level)
    keel::f32 companionFontSize{0.0f};    ///< Companion / inner control text size (LabelMedium level)
    keel::f32 descFontSize{0.0f};         ///< Helper description / caption text size (LabelSmall level)
    keel::f32 paddingX{0.0f};
    keel::f32 paddingY{0.0f};
    keel::f32 cornerRadius{0.0f};
    keel::f32 iconSize{0.0f};
    keel::f32 minWidth{48.0f};
    keel::f32 defaultWidth{60.0f};
    keel::f32 badgeFontSize{11.0f}; ///< Pill badge text size inside controls and form labels
    keel::f32 itemGap{4.5f};        ///< Horizontal gap between leading icon, label, and inline items
    keel::f32 badgeGap{6.0f};       ///< Horizontal gap before trailing pill badge
    keel::f32 lineGap{2.25f};       ///< Vertical gap between stacked label and description lines

    template <typename H>
    friend constexpr void keel_hash(H& h, const ComponentMetrics& m) noexcept {
        h.add(
            m.defaultHeight, m.fontSize, m.companionFontSize, m.descFontSize,
            m.paddingX, m.paddingY, m.cornerRadius, m.iconSize,
            m.minWidth, m.defaultWidth, m.badgeFontSize, m.itemGap, m.badgeGap, m.lineGap
        );
    }
};

/// Standardized metrics for scrollbars derived from UiSize tokens.
struct ScrollbarMetrics {
    keel::f32 trackWidth;      ///< Thickness of the scrollbar track and thumb in points
    keel::f32 minThumbLength;  ///< Minimum thumb size preventing it from becoming unclickable
    keel::f32 cornerRadius;    ///< Rounding radius of the thumb pill
    keel::f32 scrollStep;      ///< Pixels / points scrolled per mouse wheel tick
    keel::f32 margin;          ///< Margin between track and viewport edge / content
    keel::f32 gutter;          ///< Total reserved gutter (trackWidth + 2 * margin)

    template <typename H>
    friend constexpr void keel_hash(H& h, const ScrollbarMetrics& m) noexcept {
        h.add(m.trackWidth, m.minThumbLength, m.cornerRadius, m.scrollStep, m.margin, m.gutter);
    }
};

/// Standardized metrics for Carousel navigation arrows and ribbon scrolling derived from UiSize tokens.
struct CarouselMetrics {
    keel::f32 arrowButtonSize; ///< Width & height of the navigation arrow square button
    keel::f32 iconSize;        ///< Size of the vector chevron arrow icon
    keel::f32 cornerRadius;    ///< Rounding radius of the arrow button
    keel::f32 margin;          ///< Outer margin between arrow button and container edge
    keel::f32 gap;             ///< Inner gap between arrow button and scrollable viewport
    keel::f32 gutter;          ///< Total reserved gutter (margin + arrowButtonSize + gap)
    keel::f32 scrollStep;      ///< Scroll distance in points per arrow button click

    template <typename H>
    friend constexpr void keel_hash(H& h, const CarouselMetrics& m) noexcept {
        h.add(m.arrowButtonSize, m.iconSize, m.cornerRadius, m.margin, m.gap, m.gutter, m.scrollStep);
    }
};

/// Standardized metrics for Slider and StepSlider widgets according to UiSize.
struct SliderMetrics {
    keel::f32 defaultHeight{0.0f};  ///< Height of the interactive track/thumb row
    keel::f32 trackHeight{0.0f};    ///< Height/thickness of the horizontal track
    keel::f32 thumbSize{0.0f};      ///< Diameter/size of the circular thumb knob
    keel::f32 cornerRadius{0.0f};   ///< Rounding radius of track and thumb
    keel::f32 tickSize{0.0f};       ///< Diameter of tick marks on StepSlider track
    keel::f32 labelGap{0.0f};       ///< Vertical gap between header label and track
    keel::f32 tickGap{0.0f};        ///< Vertical gap between track and step labels
    keel::f32 descGap{0.0f};        ///< Vertical gap between slider and description
    keel::f32 defaultWidth{135.0f}; ///< Default track length in points

    template <typename H>
    friend constexpr void keel_hash(H& h, const SliderMetrics& m) noexcept {
        h.add(
            m.defaultHeight, m.trackHeight, m.thumbSize, m.cornerRadius,
            m.tickSize, m.labelGap, m.tickGap, m.descGap, m.defaultWidth
        );
    }
};

/// Standardized metrics for Switch widget according to UiSize.
struct SwitchMetrics {
    Vec2 trackSize;
    keel::f32 knobDiameter;
    keel::f32 knobPadding;
    keel::f32 gap;
    keel::f32 labelGap;
    keel::f32 descGap;

    template <typename H>
    friend constexpr void keel_hash(H& h, const SwitchMetrics& m) noexcept {
        h.add(m.trackSize, m.knobDiameter, m.knobPadding, m.gap, m.labelGap, m.descGap);
    }
};

/// Standardized metrics for Checkbox widget according to UiSize.
struct CheckboxMetrics {
    keel::f32 boxSize;
    keel::f32 cornerRadius;
    keel::f32 gap;
    keel::f32 labelGap;
    keel::f32 descGap;
    keel::f32 strokeWidth;

    template <typename H>
    friend constexpr void keel_hash(H& h, const CheckboxMetrics& m) noexcept {
        h.add(m.boxSize, m.cornerRadius, m.gap, m.labelGap, m.descGap, m.strokeWidth);
    }
};

/// Standardized metrics for InputField widget according to UiSize.
struct InputFieldMetrics {
    keel::f32 defaultHeight{0.0f};
    keel::f32 cornerRadius{0.0f};
    keel::f32 paddingX{0.0f};
    keel::f32 labelGap{0.0f};
    keel::f32 descGap{0.0f};
    keel::f32 strokeWidth{0.0f};
    keel::f32 iconSize{0.0f};
    keel::f32 defaultWidth{120.0f};
    keel::f32 minWidth{60.0f};

    template <typename H>
    friend constexpr void keel_hash(H& h, const InputFieldMetrics& m) noexcept {
        h.add(
            m.defaultHeight, m.cornerRadius, m.paddingX, m.labelGap, m.descGap,
            m.strokeWidth, m.iconSize, m.defaultWidth, m.minWidth
        );
    }
};

/// Standardized metrics for Select widget according to UiSize.
struct SelectMetrics {
    keel::f32 defaultHeight{0.0f};
    keel::f32 cornerRadius{0.0f};
    keel::f32 paddingX{0.0f};
    keel::f32 labelGap{0.0f};
    keel::f32 descGap{0.0f};
    keel::f32 strokeWidth{0.0f};
    keel::f32 iconSize{0.0f};
    keel::f32 itemHeight{0.0f};
    keel::f32 defaultWidth{120.0f};
    keel::f32 minWidth{60.0f};

    template <typename H>
    friend constexpr void keel_hash(H& h, const SelectMetrics& m) noexcept {
        h.add(
            m.defaultHeight, m.cornerRadius, m.paddingX, m.labelGap, m.descGap,
            m.strokeWidth, m.iconSize, m.itemHeight, m.defaultWidth, m.minWidth
        );
    }
};

/// Standardized metrics for section `Heading` typography according to `HeadingLevel` (`H1`–`H6`).
struct HeadingMetrics {
    keel::f32 titleFontSize;
    keel::f32 subtitleFontSize;
    keel::f32 badgeFontSize;
    keel::f32 iconSize;
    keel::f32 gap;
    keel::f32 badgeGap;
    keel::f32 lineGap;

    template <typename H>
    friend constexpr void keel_hash(H& h, const HeadingMetrics& m) noexcept {
        h.add(m.titleFontSize, m.subtitleFontSize, m.badgeFontSize, m.iconSize, m.gap, m.badgeGap, m.lineGap);
    }
};

/// OS window outer corner rounding preference synchronized with shell theme geometry.
enum class WindowCornerStyle : keel::u8 {
    Auto = 0,   ///< Derive from theme geometry (`radius <= 0` -> `Square`, small -> `RoundSmall`, otherwise `Round`)
    Square,     ///< Sharp 90-degree OS window corners (e.g. Classic 98 / Brutalist / DWMWCP_DONOTROUND)
    Round,      ///< Standard OS rounded corners (DWMWCP_ROUND)
    RoundSmall  ///< Subtle small OS rounded corners (DWMWCP_ROUNDSMALL)
};

/// Returns human-readable canonical name for a `WindowCornerStyle`.
[[nodiscard]] constexpr keel::StringRef WindowCornerStyleName(WindowCornerStyle style) noexcept {
    switch (style) {
        case WindowCornerStyle::Square:     return "Square";
        case WindowCornerStyle::Round:      return "Round";
        case WindowCornerStyle::RoundSmall: return "RoundSmall";
        case WindowCornerStyle::Auto:
        default:                            return "Auto";
    }
}

/// Theme-resolved geometric tokens for application shell framing.
struct ShellMetrics {
    Padding windowPadding{0.0f};   ///< Outer viewport inset around root shell containers
    keel::f32   panelGap{0.0f};        ///< Gap between adjacent shell panels (Toolbar, Sidebar, BottomPanel, StatusBar, Canvas)
    keel::f32   panelRadius{0.0f};     ///< Default corner radius of shell chrome panels
    keel::f32   panelBorderWidth{1.0f};///< Default border/divider stroke thickness of shell chrome panels
    WindowCornerStyle windowCorners{WindowCornerStyle::Auto}; ///< OS window corner rounding policy

    template <typename H>
    friend constexpr void keel_hash(H& h, const ShellMetrics& m) noexcept {
        h.add(m.windowPadding, m.panelGap, m.panelRadius, m.panelBorderWidth, m.windowCorners);
    }
};

} // namespace guikit
