#include "style_painter_textmode.hpp"

#include "guikit/backend/i_canvas.hpp"
#include "guikit/core/pixel_grid.hpp"
#include "guikit/graphics/icon.hpp"
#include "keel/math.h"

// Text-mode (Norton Commander / FAR Manager) look-and-feel primitives.
//
// Character-cell UIs are emulated with pixel-snapped vector geometry:
//   * double box-line frames (`╔═╗`) for panels & dialogs, single lines (`┌─┐`) for popups & wells,
//   * `[ OK ]` bracket buttons and `[x]` / `(•)` toggles,
//   * shaded `░` tracks with solid `█` thumbs and `▲`/`▼` steppers,
//   * hard, unblurred drop shadows.
// Line spacing is expressed in device-pixel steps (`PixelGrid::UnitStepPx`) so frames stay crisp at any scale.

namespace guikit::detail::textmode {

namespace {

using SnappedPxRect = PixelGrid::SnappedPxRect;

/// Device-pixel geometry of box-drawing frames for the current canvas scale.
struct BoxGeom {
    keel::i32 step{1};   ///< Line thickness (1 logical px, snapped)
    keel::i32 gap{2};    ///< Gap between the two strokes of a double line
    keel::i32 inset{3};  ///< Inset of panel/dialog frames from the surface edge (half a character cell)
};

[[nodiscard]] BoxGeom ResolveBoxGeom(const PixelGrid& pg) noexcept {
    const keel::i32 step = pg.UnitStepPx();
    return BoxGeom{step, step * 2, step * 3};
}

void FillPx(ICanvas& canvas, const PixelGrid& pg, keel::i32 x0, keel::i32 y0, keel::i32 x1, keel::i32 y1, Color col) {
    if (x1 <= x0 || y1 <= y0 || col.a == 0u) return;
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1, y1), col);
}

/// Strokes an axis-aligned rectangle outline of thickness `t` (device px) fully inside `[x0, x1) x [y0, y1)`.
void StrokeRectPx(
    ICanvas& canvas,
    const PixelGrid& pg,
    keel::i32 x0, keel::i32 y0, keel::i32 x1, keel::i32 y1,
    keel::i32 t,
    Color col
) {
    if (x1 - x0 < t * 2 || y1 - y0 < t * 2 || col.a == 0u) return;
    FillPx(canvas, pg, x0, y0, x1, y0 + t, col);
    FillPx(canvas, pg, x0, y1 - t, x1, y1, col);
    FillPx(canvas, pg, x0, y0 + t, x0 + t, y1 - t, col);
    FillPx(canvas, pg, x1 - t, y0 + t, x1, y1 - t, col);
}

/// Single box-line frame (`┌─┐`) inset by `insetPx` from the snapped rect.
void DrawSingleBox(ICanvas& canvas, const PixelGrid& pg, const SnappedPxRect& r, keel::i32 insetPx, const BoxGeom& g, Color col) {
    StrokeRectPx(canvas, pg, r.x0 + insetPx, r.y0 + insetPx, r.x1 - insetPx, r.y1 - insetPx, g.step, col);
}

/// Double box-line frame (`╔═╗`): two parallel strokes separated by `g.gap`; falls back to a single line
/// when the rect is too small to host both strokes.
void DrawDoubleBox(ICanvas& canvas, const PixelGrid& pg, const SnappedPxRect& r, keel::i32 insetPx, const BoxGeom& g, Color col) {
    const keel::i32 innerInset = insetPx + g.step + g.gap;
    const keel::i32 minSpan = (innerInset + g.step) * 2 + g.step * 2;
    if (r.Width() < minSpan || r.Height() < minSpan) {
        DrawSingleBox(canvas, pg, r, 0, g, col);
        return;
    }
    DrawSingleBox(canvas, pg, r, insetPx, g, col);
    DrawSingleBox(canvas, pg, r, innerInset, g, col);
}

/// `[` and `]` brackets hugging the left/right edges of a control (text-mode button / toggle chrome).
void DrawBracketsPx(ICanvas& canvas, const PixelGrid& pg, const SnappedPxRect& r, Color col, keel::i32 hInsetPx, keel::i32 vInsetPx) {
    if (col.a == 0u) return;
    const keel::i32 step = pg.UnitStepPx();
    const keel::i32 t = keel::max(step, pg.StrokePx(1.25f));
    const keel::i32 arm = keel::max(step * 3, t * 2);
    const keel::i32 y0 = r.y0 + vInsetPx;
    const keel::i32 y1 = r.y1 - vInsetPx;
    if (y1 - y0 < t * 3 || r.Width() < (hInsetPx + arm) * 2 + step * 2) return;

    // Left `[`
    const keel::i32 lx = r.x0 + hInsetPx;
    FillPx(canvas, pg, lx, y0, lx + t, y1, col);
    FillPx(canvas, pg, lx + t, y0, lx + arm, y0 + t, col);
    FillPx(canvas, pg, lx + t, y1 - t, lx + arm, y1, col);

    // Right `]`
    const keel::i32 rx = r.x1 - hInsetPx;
    FillPx(canvas, pg, rx - t, y0, rx, y1, col);
    FillPx(canvas, pg, rx - arm, y0, rx - t, y0 + t, col);
    FillPx(canvas, pg, rx - arm, y1 - t, rx - t, y1, col);
}

void DrawHardShadow(ICanvas& canvas, const UiTheme& theme, Rect r, Elevation elev, keel::f32 shadowScale) {
    if (elev == Elevation::None) return;
    const ShadowStyle sh = theme.GetShadow(elev, shadowScale);
    if (!sh.IsVisible()) return;
    canvas.DrawRect(Rect(r.x + sh.offset.x, r.y + sh.offset.y, r.w, r.h), sh.color);
}

/// Shaded `░` tone: `fg` laid over `bg` at quarter density.
[[nodiscard]] Color ShadeTone(Color bg, Color fg) noexcept {
    return Color::Lerp(bg.WithAlpha(255u), fg.WithAlpha(255u), 0.25f);
}

void DrawSolidTriangle(ICanvas& canvas, Rect btn, bool horizontal, bool isStart, Color col) {
    if (col.a == 0u) return;
    const Vec2 c = btn.Center();
    const keel::f32 dim = keel::min(btn.w, btn.h);
    const keel::f32 halfBase = keel::clamp(keel::floor(dim * 0.28f), 2.5f, 6.0f);
    const keel::f32 tip = keel::clamp(keel::floor(dim * 0.20f), 2.0f, 4.5f);
    const keel::f32 dir = isStart ? -1.0f : 1.0f;
    if (horizontal) {
        canvas.DrawTriangle(
            Vec2(c.x + dir * tip, c.y),
            Vec2(c.x - dir * tip, c.y - halfBase),
            Vec2(c.x - dir * tip, c.y + halfBase),
            col
        );
    } else {
        canvas.DrawTriangle(
            Vec2(c.x, c.y + dir * tip),
            Vec2(c.x - halfBase, c.y - dir * tip),
            Vec2(c.x + halfBase, c.y - dir * tip),
            col
        );
    }
}

[[nodiscard]] Color FrameInk(const UiTheme& theme, Color explicitBorder) noexcept {
    return (explicitBorder.a > 0u) ? explicitBorder : theme.palette.border;
}

} // namespace

// ==============================================================================
// Surfaces & frames
// ==============================================================================

void DrawSurfaceBg(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p) {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect r = pg.SnapRect(p.rect);
    const bool hasGrad = (p.bgGradient != nullptr && p.bgGradient->HasVisibleColor());
    if (p.bg.a == 0u && !hasGrad) return;

    Elevation elev = p.elevation;
    if (elev == Elevation::None) {
        if (p.role == SurfaceRole::Raised) elev = Elevation::Md;
        else if (p.role == SurfaceRole::Popup) elev = Elevation::Lg;
    }
    DrawHardShadow(canvas, theme, r, elev, p.shadowScale);

    if (hasGrad) {
        canvas.DrawGradientRoundRect(r, 0.0f, *p.bgGradient, Color::Transparent(), 0.0f);
    } else {
        canvas.DrawRect(r, p.bg);
    }
}

void DrawSurfaceFrame(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p) {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f || p.role == SurfaceRole::None) return;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(p.rect);
    const BoxGeom g = ResolveBoxGeom(pg);

    // Docked shell seams: a single box line along the docked edge
    if (p.role == SurfaceRole::DockEdge && p.dockSeam != DockSeam::None) {
        if (p.borderWidth <= 0.0f || p.border.a == 0u) return;
        const Color col = p.border;
        switch (p.dockSeam) {
            case DockSeam::Left:   FillPx(canvas, pg, r.x0, r.y0, r.x0 + g.step, r.y1, col); return;
            case DockSeam::Right:  FillPx(canvas, pg, r.x1 - g.step, r.y0, r.x1, r.y1, col); return;
            case DockSeam::Top:    FillPx(canvas, pg, r.x0, r.y0, r.x1, r.y0 + g.step, col); return;
            case DockSeam::Bottom: FillPx(canvas, pg, r.x0, r.y1 - g.step, r.x1, r.y1, col); return;
            case DockSeam::None:   return;
        }
        return;
    }

    if (p.borderWidth <= 0.0f && p.role != SurfaceRole::Popup && p.role != SurfaceRole::Raised && p.role != SurfaceRole::Sunken) {
        return;
    }

    const Color col = FrameInk(theme, p.border);
    switch (p.role) {
        case SurfaceRole::Flat:
        case SurfaceRole::Raised:
            DrawDoubleBox(canvas, pg, r, g.inset, g, col);   // Panels & dialogs: ╔═╗
            return;
        case SurfaceRole::Popup:
            DrawSingleBox(canvas, pg, r, g.step * 2, g, col); // Menus & dropdowns: ┌─┐
            return;
        case SurfaceRole::Sunken:
        case SurfaceRole::DockEdge:
            DrawSingleBox(canvas, pg, r, 0, g, col);          // Wells (lists, trees, tables)
            return;
        case SurfaceRole::None:
            return;
    }
}

keel::f32 FrameCaptionLineOffset(const ICanvas& canvas, const UiTheme& /*theme*/, SurfaceRole role) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const BoxGeom g = ResolveBoxGeom(pg);
    switch (role) {
        case SurfaceRole::Flat:
        case SurfaceRole::Raised:
            // Center of the double stroke pair
            return pg.PxToDp(g.inset + g.step + g.gap / 2);
        case SurfaceRole::Popup:
            return pg.PxToDp(g.step * 2) + pg.PxToDp(g.step) * 0.5f;
        case SurfaceRole::None:
        case SurfaceRole::Sunken:
        case SurfaceRole::DockEdge:
            break;
    }
    return pg.PxToDp(g.step) * 0.5f;
}

void DrawFrame(ICanvas& canvas, const UiTheme& theme, FrameKind kind, const FramePaintParams& p) {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(p.rect);
    const Rect sr = pg.PxRectToLogical(r);
    const BoxGeom g = ResolveBoxGeom(pg);

    DrawHardShadow(canvas, theme, sr, p.elevation, p.shadowScale);

    const bool hasGrad = (p.bgGradient != nullptr && p.bgGradient->HasVisibleColor());
    auto fillFace = [&](Color bg) {
        if (hasGrad) {
            canvas.DrawGradientRoundRect(sr, 0.0f, *p.bgGradient, Color::Transparent(), 0.0f);
        } else if (bg.a > 0u) {
            canvas.DrawRect(sr, bg);
        }
    };

    switch (kind) {
        case FrameKind::Input: {
            // Filled cell run (command line / dialog edit field); focus is shown by the caret only.
            fillFace(p.disabled ? p.bg.WithAlphaF(theme.disabledOpacity) : p.bg);
            if (p.hasStatusAccent && !p.disabled && p.accent.a > 0u) {
                const keel::i32 barPx = g.step * 2;
                FillPx(canvas, pg, r.x0, r.y1 - barPx, r.x1, r.y1, p.accent);
            }
            if (p.explicitBorder && p.borderWidth > 0.0f && p.border.a > 0u) {
                DrawSingleBox(canvas, pg, r, 0, g, p.border);
            }
            return;
        }
        case FrameKind::Button:
        case FrameKind::DropdownButton: {
            fillFace(p.bg);
            const Color face = (p.bg.a >= 200u) ? p.bg : pal.surface;
            Color ink = (p.border.a > 0u) ? p.border : pal.textPrimary;
            if (p.focused && !p.disabled) {
                ink = pal.focusRing;
            }
            ink = theme.EnsureReadableInk(ink, face);
            if (p.disabled) ink = ink.WithAlphaF(theme.disabledOpacity);
            const keel::i32 vInset = keel::max(g.step * 2, r.Height() / 6);
            const keel::i32 hInset = (kind == FrameKind::DropdownButton) ? g.step : (g.step * 2);
            DrawBracketsPx(canvas, pg, r, ink, hInset, vInset);
            return;
        }
        case FrameKind::ToolbarButton: {
            fillFace(p.bg);
            if (p.focused && !p.disabled) {
                const keel::i32 vInset = keel::max(g.step * 2, r.Height() / 6);
                DrawBracketsPx(canvas, pg, r, theme.EnsureReadableInk(pal.focusRing, (p.bg.a >= 200u) ? p.bg : pal.surface), g.step, vInset);
            }
            return;
        }
        case FrameKind::Badge:
        case FrameKind::Keycap: {
            fillFace(p.bg);
            if (p.explicitBorder && p.borderWidth > 0.0f && p.border.a > 0u) {
                DrawSingleBox(canvas, pg, r, 0, g, p.border);
            }
            return;
        }
    }
}

// ==============================================================================
// Fields & controls
// ==============================================================================

keel::f32 DrawFieldButton(
    ICanvas& /*canvas*/,
    const UiTheme& theme,
    Rect fieldRect,
    keel::f32 paddingX,
    keel::f32 iconSize,
    bool disabled,
    Rect& outIconRect,
    Color& outIconColor
) {
    // Bare glyph trigger (`↓`) at the right of the field, no pill / frame.
    const keel::f32 iconX = fieldRect.x + fieldRect.w - paddingX - iconSize;
    outIconRect = Rect(iconX, fieldRect.y + (fieldRect.h - iconSize) * 0.5f, iconSize, iconSize);
    outIconColor = disabled ? theme.palette.textDisabled : theme.palette.textPrimary;
    return iconX - 6.0f;
}

Color DrawCheckboxBox(ICanvas& canvas, const UiTheme& theme, Rect boxRect, bool focused, bool disabled) {
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(boxRect);
    const Color ink = disabled ? pal.textDisabled : pal.textPrimary;
    const Color bracketInk = (focused && !disabled) ? pal.focusRing : ink;
    DrawBracketsPx(canvas, pg, r, bracketInk, 0, 0);
    return ink;
}

Color DrawRadioCircle(ICanvas& canvas, const UiTheme& theme, Vec2 center, keel::f32 radius, bool focused, bool disabled) {
    const auto& pal = theme.palette;
    const Color ink = disabled ? pal.textDisabled : pal.textPrimary;
    const Color parenInk = (focused && !disabled) ? pal.focusRing : ink;
    const keel::f32 stroke = keel::max(1.0f, PixelGrid::From(canvas).StrokeDp(1.25f));
    const keel::f32 kDeg = keel::pi<keel::f32> / 180.0f;
    // `(` and `)` arcs (0 rad = +X, clockwise in screen space)
    canvas.DrawArc(center, radius, 125.0f * kDeg, 235.0f * kDeg, parenInk, stroke, false);
    canvas.DrawArc(center, radius, -55.0f * kDeg, 55.0f * kDeg, parenInk, stroke, false);
    return ink;
}

void DrawSwitch(ICanvas& canvas, const UiTheme& theme, Rect trackRect, bool checked, bool focused, bool disabled) {
    if (trackRect.w <= 0.0f || trackRect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(trackRect);
    if (r.Width() <= 0 || r.Height() <= 0) return;

    const keel::i32 step = pg.UnitStepPx();
    const Color face = disabled
        ? pal.surface.WithAlphaF(theme.disabledOpacity)
        : (checked ? ShadeTone(pal.surface, pal.accent) : pal.surface);
    canvas.DrawRect(pg.PxRectToLogical(r), face);

    const Color refFace = (face.a >= 200u) ? face : pal.surface;
    Color bracketInk = disabled
        ? pal.textDisabled
        : theme.EnsureReadableInk(focused ? pal.focusRing : pal.textPrimary, refFace);
    DrawBracketsPx(canvas, pg, r, bracketInk, 0, step);

    // `[■ ]` (off) / `[ ■]` (on) solid block knob inside the brackets
    const keel::i32 padX = keel::max(step * 3, r.Width() / 7);
    const keel::i32 padY = keel::max(step * 3, r.Height() / 4);
    const keel::i32 innerW = r.Width() - padX * 2;
    const keel::i32 knobW = keel::max(step * 3, (innerW * 9) / 20);
    const keel::i32 ky0 = r.y0 + padY;
    const keel::i32 ky1 = r.y1 - padY;
    if (innerW > knobW && ky1 > ky0) {
        const keel::i32 kx0 = checked ? (r.x1 - padX - knobW) : (r.x0 + padX);
        Color knobInk = disabled
            ? pal.textDisabled
            : theme.EnsureReadableInk(checked ? (focused ? pal.focusRing : pal.accent) : pal.textMuted, refFace);
        FillPx(canvas, pg, kx0, ky0, kx0 + knobW, ky1, knobInk);
    }
}

void DrawSliderTrack(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect trackRect,
    Rect fillRect,
    bool /*vertical*/,
    bool drawFill,
    Color fillColor
) {
    if (trackRect.w <= 0.0f || trackRect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect snappedTrack = pg.SnapRect(trackRect);
    if (snappedTrack.w <= 0.0f || snappedTrack.h <= 0.0f) return;

    // `░░░░` shaded cell band with optional solid `████` active span
    canvas.DrawRect(snappedTrack, ShadeTone(pal.surface, pal.textMuted));
    if (drawFill && fillRect.w > 0.0f && fillRect.h > 0.0f && fillColor.a > 0u) {
        const Rect clipped = pg.SnapRect(fillRect).Intersect(snappedTrack);
        if (clipped.w > 0.0f && clipped.h > 0.0f) {
            canvas.DrawRect(clipped, fillColor);
        }
    }
}

void DrawSliderThumb(ICanvas& canvas, const UiTheme& theme, const SliderThumbPaintParams& p) {
    const auto& pal = theme.palette;
    // Solid `█` cell: narrow along the travel axis, full cell height across it.
    const keel::f32 along = keel::round(keel::max(6.0f, p.thumbSize * 0.62f));
    const keel::f32 across = keel::round(keel::max(10.0f, p.thumbSize * 1.10f));
    const keel::f32 w = p.vertical ? across : along;
    const keel::f32 h = p.vertical ? along : across;
    const Rect cell = PixelGrid::From(canvas).SnapRect(Rect(p.center.x - w * 0.5f, p.center.y - h * 0.5f, w, h));
    Color col = p.disabled ? pal.textDisabled
              : ((p.active || p.focused) ? pal.focusRing
              : (p.hovered ? pal.borderHover : pal.textPrimary));
    canvas.DrawRect(cell, col);
}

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
) {
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect track = pg.SnapRect(trackRect);
    if (track.w <= 0.0f || track.h <= 0.0f) return;

    const Color fill = disabled ? fillColor.WithAlphaF(theme.disabledOpacity) : fillColor;
    const Color shade = ShadeTone(pal.surface, fillColor);
    canvas.DrawRect(track, disabled ? shade.WithAlphaF(theme.disabledOpacity) : shade); // `░░░░`

    // Character-cell quantization of the solid `████` run
    const keel::f32 axisLen = vertical ? track.h : track.w;
    const keel::f32 cell = keel::clamp(keel::round(theme.GetTypography(TextRole::BodyMedium).fontSize * 0.6f), 4.0f, 16.0f);
    const keel::i32 cells = keel::max(1, keel::as<keel::i32>(keel::floor(axisLen / cell)));
    const keel::f32 cellLen = axisLen / keel::as<keel::f32>(cells);

    keel::f32 start = 0.0f;
    keel::f32 len = 0.0f;
    if (indeterminate) {
        const keel::i32 shuttle = keel::min(3, cells);
        const keel::f32 pingPong = 1.0f - keel::abs(keel::fmod(animPhase * 2.0f, 2.0f) - 1.0f);
        const keel::i32 first = keel::as<keel::i32>(keel::round(pingPong * keel::as<keel::f32>(cells - shuttle)));
        start = keel::as<keel::f32>(first) * cellLen;
        len = keel::as<keel::f32>(shuttle) * cellLen;
    } else {
        const keel::i32 filled = keel::as<keel::i32>(keel::round(keel::clamp(ratio, 0.0f, 1.0f) * keel::as<keel::f32>(cells)));
        len = keel::as<keel::f32>(filled) * cellLen;
    }
    if (len <= 0.0f) return;
    const Rect run = vertical
        ? Rect(track.x, track.Bottom() - start - len, track.w, len)
        : Rect(track.x + start, track.y, len, track.h);
    canvas.DrawRect(pg.SnapRect(run), fill);
}

// ==============================================================================
// Navigation chrome
// ==============================================================================

void DrawTabBarBaseline(ICanvas& canvas, const UiTheme& theme, Rect barRect) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(barRect);
    if (r.Width() <= 0 || r.Height() <= 0) return;
    const keel::i32 step = pg.UnitStepPx();
    FillPx(canvas, pg, r.x0, r.y1 - step, r.x1, r.y1, theme.palette.borderSubtle);
}

keel::f32 DrawTabChrome(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect bounds,
    bool active,
    bool hovered,
    bool focused,
    bool disabled,
    Color accentCol
) {
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(bounds);
    if (r.Width() <= 0 || r.Height() <= 0) return 0.0f;
    const Rect sr = pg.PxRectToLogical(r);

    const Color face = active ? pal.surfaceActive : ((hovered && !disabled) ? pal.surfaceHover : Color::Transparent());
    if (face.a > 0u) {
        canvas.DrawRect(sr, face);
    }
    if ((active || focused) && !disabled) {
        const Color ink = theme.EnsureReadableInk(focused ? pal.focusRing : accentCol, (face.a > 0u) ? face : pal.surface);
        const keel::i32 step = pg.UnitStepPx();
        DrawBracketsPx(canvas, pg, r, ink, step, keel::max(step * 2, r.Height() / 6));
    }
    return 0.0f;
}

void DrawMenuBarTrigger(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect rect,
    bool hovered,
    bool open,
    bool disabled,
    Color& outTextColor,
    Vec2& outTextShift
) {
    const auto& pal = theme.palette;
    outTextShift = Vec2{0.0f, 0.0f};
    outTextColor = disabled ? pal.textDisabled : pal.textPrimary;
    if (disabled) return;
    if (open) {
        // Inverse cursor cell (black on cyan)
        canvas.DrawRect(rect, pal.accent);
        outTextColor = pal.accentText;
    } else if (hovered) {
        canvas.DrawRect(rect, pal.surfaceHover);
    }
}

// ==============================================================================
// Scrollbars, sashes, headers
// ==============================================================================

void DrawScrollbar(ICanvas& canvas, const UiTheme& theme, const ScrollbarPaintParams& p) {
    if (p.trackRect.w <= 0.0f || p.trackRect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);

    // `░░░` shaded track
    const Color trackBg = ShadeTone(pal.surface, pal.textMuted);
    canvas.DrawRect(pg.SnapRect(p.trackRect), trackBg);

    // `█` solid thumb (dim ink when it separates clearly from the shade, otherwise primary ink)
    if (p.thumbRect.w > 0.0f && p.thumbRect.h > 0.0f) {
        auto pickInk = [&trackBg](Color preferred, Color fallback) noexcept -> Color {
            return (Color::ContrastRatio(preferred, trackBg) >= 4.5f) ? preferred : fallback;
        };
        const bool thumbHot = p.thumbHovered || (p.hovered && !p.startHovered && !p.endHovered);
        const Color thumbCol = p.dragging
            ? pickInk(pal.focusRing, pal.textPrimary)
            : (thumbHot ? pal.textPrimary : pickInk(pal.textMuted, pal.textPrimary));
        canvas.DrawRect(pg.SnapRect(p.thumbRect), thumbCol);
    }

    // `▲` / `▼` steppers on the panel field
    if (p.hasButtons) {
        auto drawBtn = [&](Rect r, bool isStart, bool hov, bool press) {
            if (r.w <= 1.0f || r.h <= 1.0f) return;
            const Color bg = press ? pal.surfaceActive : (hov ? pal.surfaceHover : pal.surface);
            canvas.DrawRect(pg.SnapRect(r), bg);
            DrawSolidTriangle(canvas, r, p.horizontal, isStart, theme.EnsureReadableInk(pal.textPrimary, bg));
        };
        drawBtn(p.startButtonRect, true, p.startHovered, p.startPressed);
        drawBtn(p.endButtonRect, false, p.endHovered, p.endPressed);
    }
}

void DrawScrollbarCorner(ICanvas& canvas, const UiTheme& theme, Rect cornerRect) {
    if (cornerRect.w <= 0.0f || cornerRect.h <= 0.0f) return;
    canvas.DrawRect(cornerRect, theme.palette.surface);
}

void DrawSplitSash(ICanvas& canvas, const UiTheme& theme, Rect sashRect, bool verticalBar, bool hovered, bool dragging, bool disabled) {
    if (sashRect.w <= 0.0f || sashRect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(sashRect);
    const BoxGeom g = ResolveBoxGeom(pg);
    canvas.DrawRect(pg.PxRectToLogical(r), pal.surface);

    const bool active = !disabled && (hovered || dragging);
    const Color ink = disabled ? pal.borderSubtle : (active ? pal.focusRing : pal.border);
    const keel::i32 span = g.step * 2 + g.gap;
    if (verticalBar) {
        const keel::i32 thick = r.Width();
        const keel::i32 cx = r.x0 + thick / 2;
        if (thick >= span + g.step) {                    // `║`
            const keel::i32 x0 = cx - span / 2;
            FillPx(canvas, pg, x0, r.y0, x0 + g.step, r.y1, ink);
            FillPx(canvas, pg, x0 + g.step + g.gap, r.y0, x0 + span, r.y1, ink);
        } else {                                          // `│`
            FillPx(canvas, pg, cx, r.y0, cx + g.step, r.y1, ink);
        }
    } else {
        const keel::i32 thick = r.Height();
        const keel::i32 cy = r.y0 + thick / 2;
        if (thick >= span + g.step) {                    // `═`
            const keel::i32 y0 = cy - span / 2;
            FillPx(canvas, pg, r.x0, y0, r.x1, y0 + g.step, ink);
            FillPx(canvas, pg, r.x0, y0 + g.step + g.gap, r.x1, y0 + span, ink);
        } else {                                          // `─`
            FillPx(canvas, pg, r.x0, cy, r.x1, cy + g.step, ink);
        }
    }
}

void DrawTableHeaderCell(ICanvas& canvas, const UiTheme& theme, const TableHeaderCellPaintParams& p) {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(p.rect);
    const keel::i32 step = pg.UnitStepPx();
    const Color face = p.pressed ? pal.surfaceActive : (p.hovered ? pal.surfaceHover : pal.surface);
    canvas.DrawRect(pg.PxRectToLogical(r), face);
    if (p.showRightDivider) {                             // `│` full-height column separator
        const Color ink = p.dividerActive ? pal.focusRing : pal.border;
        const keel::i32 t = p.dividerActive ? step * 2 : step;
        FillPx(canvas, pg, r.x1 - t, r.y0, r.x1, r.y1, ink);
    }
}

void DrawTreeExpander(ICanvas& canvas, const UiTheme& theme, Rect rect, bool expanded, bool hovered, bool disabled, Color fallbackColor) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::i32 step = pg.UnitStepPx();
    const Color ink = disabled ? pal.textDisabled : (hovered ? pal.focusRing : ((fallbackColor.a > 0u) ? fallbackColor : pal.textPrimary));

    // `[+]` / `[-]`
    const keel::f32 side = keel::max(7.0f, keel::floor(keel::min(rect.w, rect.h) * 0.80f));
    const SnappedPxRect r = pg.SnapRectPx(Rect(rect.Center().x - side * 0.5f, rect.Center().y - side * 0.5f, side, side));
    DrawBracketsPx(canvas, pg, r, ink, 0, 0);
    const keel::i32 cx = (r.x0 + r.x1) / 2;
    const keel::i32 cy = (r.y0 + r.y1) / 2;
    const keel::i32 half = keel::max(step * 2, r.Width() / 4);
    FillPx(canvas, pg, cx - half, cy - step / 2, cx + half, cy - step / 2 + step, ink);
    if (!expanded) {
        FillPx(canvas, pg, cx - step / 2, cy - half, cx - step / 2 + step, cy + half, ink);
    }
}

// ==============================================================================
// Window chrome
// ==============================================================================

HeaderBarChromeMetrics GetHeaderBarMetrics(const UiTheme& theme, bool focused) noexcept {
    const auto& pal = theme.palette;
    const Color barBg = focused ? pal.accent : pal.surfaceActive;
    const Color ink = theme.EnsureReadableInk(focused ? pal.accentText : pal.textSecondary, barBg);
    return HeaderBarChromeMetrics{
        .titleColor = ink,
        .subtitleColor = ink.WithAlphaF(0.80f),
        .defaultHeightDelta = -4.0f,
        .controlBtnWidth = 30.0f,
        .controlBtnHeight = 0.0f,
        .controlGap = 0.0f,
        .closeExtraGap = 0.0f,
        .rightEdgePadding = 2.0f,
        .accentCaption = true
    };
}

void DrawHeaderBar(ICanvas& canvas, const UiTheme& theme, const HeaderBarPaintParams& p) {
    if (p.rect.w <= 0.5f || p.rect.h <= 0.5f) return;
    const auto& pal = theme.palette;
    const Rect sr = PixelGrid::From(canvas).SnapRect(p.rect);
    // Top menu-line strip: cyan bar with black ink (inactive window: black bar)
    const Color bg = (p.explicitBg && p.bg.a > 0u) ? p.bg : (p.focused ? pal.accent : pal.surfaceActive);
    canvas.DrawRect(sr, bg);
}

void DrawWindowControlButton(ICanvas& canvas, const UiTheme& theme, const WindowControlPaintParams& p) {
    const Rect& rect = p.rect;
    if (rect.w <= 1.0f || rect.h <= 1.0f) return;
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const SnappedPxRect r = pg.SnapRectPx(rect);
    const keel::i32 step = pg.UnitStepPx();

    const Color barBg = p.focused ? pal.accent : pal.surfaceActive;
    Color face = Color::Transparent();
    if (!p.disabled && p.pressed) {
        face = pal.surfaceActive;
    } else if (!p.disabled && p.hovered) {
        face = (p.kind == WindowControlKind::Close) ? theme.GetSemanticAccent(UiVariant::Danger) : pal.accentHover;
    }
    if (face.a > 0u) {
        canvas.DrawRect(pg.PxRectToLogical(r), face);
    }
    const Color ref = (face.a > 0u) ? face : barBg;
    Color ink = theme.EnsureReadableInk(p.focused ? pal.accentText : pal.textSecondary, ref);
    if (p.disabled) ink = ink.WithAlphaF(theme.disabledOpacity);

    // `[_]`, `[■]`, `[x]`
    const keel::i32 vInset = keel::max(step * 3, r.Height() / 5);
    DrawBracketsPx(canvas, pg, r, ink, step * 3, vInset);
    const keel::i32 cx = (r.x0 + r.x1) / 2;
    const keel::i32 cy = (r.y0 + r.y1) / 2;
    const keel::i32 half = keel::max(step * 3, (r.Height() - vInset * 2) / 3);
    switch (p.kind) {
        case WindowControlKind::Minimize:
            FillPx(canvas, pg, cx - half, cy + half - step, cx + half, cy + half, ink);
            break;
        case WindowControlKind::Maximize:
            if (p.maximized) {
                StrokeRectPx(canvas, pg, cx - half + step * 2, cy - half, cx + half, cy + half - step * 2, step, ink);
                FillPx(canvas, pg, cx - half, cy - half + step * 2, cx + half - step * 2, cy + half, ref);
                StrokeRectPx(canvas, pg, cx - half, cy - half + step * 2, cx + half - step * 2, cy + half, step, ink);
            } else {
                FillPx(canvas, pg, cx - half, cy - half, cx + half, cy + half, ink);
            }
            break;
        case WindowControlKind::Close: {
            const keel::f32 x0 = pg.PxToLogicalX(cx - half);
            const keel::f32 x1 = pg.PxToLogicalX(cx + half);
            const keel::f32 y0 = pg.PxToLogicalY(cy - half);
            const keel::f32 y1 = pg.PxToLogicalY(cy + half);
            const keel::f32 stroke = keel::max(1.0f, pg.StrokeDp(1.5f));
            canvas.DrawLine(Vec2(x0, y0), Vec2(x1, y1), ink, stroke);
            canvas.DrawLine(Vec2(x1, y0), Vec2(x0, y1), ink, stroke);
            break;
        }
    }
}

} // namespace guikit::detail::textmode
