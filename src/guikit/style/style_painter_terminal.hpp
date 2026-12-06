#pragma once

// Private (non-installed) header: text-mode (`ChromeStyle::Terminal`) painting primitives used by
// `DefaultStylePainter` when the active theme selects a text-mode chrome token value
// (`FrameTreatment::BoxLine`, `CheckControlStyle::Glyph`, `ProgressFillStyle::Blocks`,
// `ScrollbarChromeStyle::Shaded`, `TabBarChrome::Bracket`, `FieldButtonStyle::Glyph`).
//
// Every entry point is reached only through those token values, so all other chrome styles keep
// their exact rendering. All geometry is vector-drawn and pixel-snapped (no box-drawing glyphs
// required from the font), so frames stay crisp at any DPI and with any typeface.

#include "guikit/style/style_painter.hpp"
#include "keel/core.h"

namespace guikit::detail::terminal {

// --- Surfaces & frames (FrameTreatment::BoxLine) ---
void DrawSurfaceBg(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p);
void DrawSurfaceFrame(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p);
void DrawFrame(ICanvas& canvas, const UiTheme& theme, FrameKind kind, const FramePaintParams& p);

/// Vertical offset (dp) from a surface's top edge to the centerline of its box-line frame
/// (where a frame caption is centered).
[[nodiscard]] keel::f32 FrameCaptionLineOffset(const ICanvas& canvas, const UiTheme& theme, SurfaceRole role);

/// Structural inward frame thickness (dp) consumed by `DrawSurfaceFrame` for `role` and `dockSeam`.
[[nodiscard]] keel::f32 GetSurfaceFrameInset(SurfaceRole role, keel::f32 borderWidth, DockSeam dockSeam = DockSeam::None) noexcept;

// --- Fields & controls ---
[[nodiscard]] keel::f32 DrawFieldButton(ICanvas& canvas, const UiTheme& theme, const FieldButtonPaintParams& p);
void DrawCheckbox(ICanvas& canvas, const UiTheme& theme, const CheckboxPaintParams& p);
void DrawRadio(ICanvas& canvas, const UiTheme& theme, const RadioPaintParams& p);
void DrawSwitch(ICanvas& canvas, const UiTheme& theme, const SwitchPaintParams& p);
void DrawSliderTrack(ICanvas& canvas, const UiTheme& theme, const SliderTrackPaintParams& p, bool drawFill);
void DrawSliderThumb(ICanvas& canvas, const UiTheme& theme, const SliderThumbPaintParams& p);
void DrawProgressBar(ICanvas& canvas, const UiTheme& theme, const ProgressBarPaintParams& p);

// --- Navigation chrome ---
void DrawTabBarBaseline(ICanvas& canvas, const UiTheme& theme, Rect barRect);
[[nodiscard]] keel::f32 DrawTabChrome(ICanvas& canvas, const UiTheme& theme, const TabPaintParams& p);
[[nodiscard]] MenuBarTriggerResult DrawMenuBarTrigger(ICanvas& canvas, const UiTheme& theme, const MenuBarTriggerPaintParams& p);

// --- Scrollbars, sashes, headers ---
void DrawScrollbar(ICanvas& canvas, const UiTheme& theme, const ScrollbarPaintParams& p);
void DrawScrollbarCorner(ICanvas& canvas, const UiTheme& theme, Rect cornerRect);
void DrawSplitSash(ICanvas& canvas, const UiTheme& theme, const SplitSashPaintParams& p);
void DrawTableHeaderCell(ICanvas& canvas, const UiTheme& theme, const TableHeaderCellPaintParams& p);
void DrawTreeExpander(ICanvas& canvas, const UiTheme& theme, const TreeExpanderPaintParams& p);

// --- Window chrome ---
[[nodiscard]] HeaderBarChromeMetrics GetHeaderBarMetrics(const UiTheme& theme, bool focused) noexcept;
void DrawHeaderBar(ICanvas& canvas, const UiTheme& theme, const HeaderBarPaintParams& p);
void DrawWindowControlButton(ICanvas& canvas, const UiTheme& theme, const WindowControlPaintParams& p);

} // namespace guikit::detail::terminal
