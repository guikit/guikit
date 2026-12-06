#pragma once

// Private (non-installed) shared helpers across `DefaultStylePainter` implementation units
// (`style_painter_bevel.cpp`, `style_painter_surfaces.cpp`, `style_painter_controls.cpp`, `style_painter_navigation.cpp`).

#include "guikit/backend/i_canvas.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/math.h"

namespace guikit::detail::painter {

[[nodiscard]] inline Color ResolveContrastInk(Color bg, Color preferredInk, const BevelPalette& bevel) noexcept {
    return (Color::ContrastRatio(bg, preferredInk) >= 4.5f)
        ? preferredInk
        : Color::BestTextColor(bg, bevel.shadowOuter, bevel.highlightOuter);
}

[[nodiscard]] inline BevelPalette DeriveBevelPalette(Color base, const BevelPalette& ref) noexcept {
    const keel::u8 a = base.a;
    return BevelPalette{
        .highlightOuter = ref.highlightOuter.WithAlpha(a),
        .highlightInner = Color::Lerp(base, ref.highlightOuter, 0.35f).WithAlpha(a),
        .shadowInner    = base,
        .shadowOuter    = Color::Lerp(base, ref.shadowOuter, 0.65f).WithAlpha(a)
    };
}

/// Estimates chroma [0..1] of an sRGB color to distinguish saturated semantic tints from neutral surfaces.
[[nodiscard]] inline keel::f32 EstimateColorChroma(Color c) noexcept {
    const keel::u8 hi = keel::max(c.r, keel::max(c.g, c.b));
    const keel::u8 lo = keel::min(c.r, keel::min(c.g, c.b));
    return keel::as<keel::f32>(hi - lo) / 255.0f;
}

inline void DrawShadowForRect(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect r,
    keel::f32 radius,
    Elevation elev,
    keel::f32 shadowScale
) {
    if (elev == Elevation::None) return;
    const ShadowStyle sh = theme.GetShadow(elev, shadowScale);
    if (!sh.IsVisible()) return;
    if (sh.blur <= 0.01f) {
        const Rect hardR(r.x + sh.offset.x, r.y + sh.offset.y, r.w, r.h);
        canvas.DrawRect(hardR, sh.color);
    } else {
        canvas.DrawShadow(r, radius, sh.blur, sh.offset, sh.color);
    }
}

void DrawCustomBevelFrame(
    ICanvas& canvas,
    Rect r,
    Color baseColor,
    const BevelPalette& refBevel,
    keel::f32 borderWidth,
    bool sunken,
    bool etched
);

void DrawScrollbarArrowGlyph(
    ICanvas& canvas,
    Rect btnRect,
    bool horizontal,
    bool isStart,
    ScrollbarArrowStyle style,
    Color color,
    keel::f32 shift
);

} // namespace guikit::detail::painter
