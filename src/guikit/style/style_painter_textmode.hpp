#pragma once

// Private (non-installed) header: text-mode (`ChromeStyle::TextMode`) painting primitives used by
// `DefaultStylePainter` when the active theme selects a text-mode chrome token value
// (`FrameTreatment::BoxLine`, `CheckControlStyle::Glyph`, `ProgressFillStyle::Blocks`,
// `ScrollbarChromeStyle::Shaded`, `TabBarChrome::Bracket`, `FieldButtonStyle::Glyph`).
//
// Every entry point is reached only through those token values, so all other chrome styles keep
// their exact rendering. All geometry is vector-drawn and pixel-snapped (no box-drawing glyphs
// required from the font), so frames stay crisp at any DPI and with any typeface.

#include "guikit/style/style_painter.hpp"
#include "keel/core.h"

namespace guikit::detail::textmode {

// --- Surfaces & frames (FrameTreatment::BoxLine) ---
void DrawSurfaceBg(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p);
void DrawSurfaceFrame(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p);
void DrawFrame(ICanvas& canvas, const UiTheme& theme, FrameKind kind, const FramePaintParams& p);

/// Vertical offset (dp) from a surface's top edge to the centerline of its box-line frame
/// (where a frame caption is centered).
[[nodiscard]] keel::f32 FrameCaptionLineOffset(const ICanvas& canvas, const UiTheme& theme, SurfaceRole role);

// --- Fields & controls ---
[[nodiscard]] keel::f32 DrawFieldButton(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect fieldRect,
    keel::f32 paddingX,
    keel::f32 iconSize,
    bool disabled,
    Rect& outIconRect,
    Color& outIconColor
);
[[nodiscard]] Color DrawCheckboxBox(ICanvas& canvas, const UiTheme& theme, Rect boxRect, bool focused, bool disabled);
[[nodiscard]] Color DrawRadioCircle(ICanvas& canvas, const UiTheme& theme, Vec2 center, keel::f32 radius, bool focused, bool disabled);
void DrawSwitch(ICanvas& canvas, const UiTheme& theme, Rect trackRect, bool checked, bool focused, bool disabled);
void DrawSliderTrack(ICanvas& canvas, const UiTheme& theme, Rect trackRect, Rect fillRect, bool vertical, bool drawFill, Color fillColor);
void DrawSliderThumb(ICanvas& canvas, const UiTheme& theme, const SliderThumbPaintParams& p);
void DrawProgressBar(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect trackRect,
    keel::f32 ratio,
    bool vertical,
    bool indeterminate,
    keel::f32 animPhase,
    Color fillColor,
    bool disabled
);

// --- Navigation chrome ---
void DrawTabBarBaseline(ICanvas& canvas, const UiTheme& theme, Rect barRect);
[[nodiscard]] keel::f32 DrawTabChrome(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect bounds,
    bool active,
    bool hovered,
    bool focused,
    bool disabled,
    Color accentCol
);
void DrawMenuBarTrigger(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect rect,
    bool hovered,
    bool open,
    bool disabled,
    Color& outTextColor,
    Vec2& outTextShift
);

// --- Scrollbars, sashes, headers ---
void DrawScrollbar(ICanvas& canvas, const UiTheme& theme, const ScrollbarPaintParams& p);
void DrawScrollbarCorner(ICanvas& canvas, const UiTheme& theme, Rect cornerRect);
void DrawSplitSash(ICanvas& canvas, const UiTheme& theme, Rect sashRect, bool verticalBar, bool hovered, bool dragging, bool disabled);
void DrawTableHeaderCell(ICanvas& canvas, const UiTheme& theme, const TableHeaderCellPaintParams& p);
void DrawTreeExpander(ICanvas& canvas, const UiTheme& theme, Rect rect, bool expanded, bool hovered, bool disabled, Color fallbackColor);

// --- Window chrome ---
[[nodiscard]] HeaderBarChromeMetrics GetHeaderBarMetrics(const UiTheme& theme, bool focused) noexcept;
void DrawHeaderBar(ICanvas& canvas, const UiTheme& theme, const HeaderBarPaintParams& p);
void DrawWindowControlButton(ICanvas& canvas, const UiTheme& theme, const WindowControlPaintParams& p);

} // namespace guikit::detail::textmode
