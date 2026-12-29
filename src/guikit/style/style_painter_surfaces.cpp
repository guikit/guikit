#include "style_painter_common.hpp"
#include "style_painter_terminal.hpp"

// Surface, Control Frame, ChromeMetrics, Glass/Gradient, and Window HeaderBar rendering for `DefaultStylePainter`.

namespace guikit {

namespace {

using detail::painter::DeriveBevelPalette;
using detail::painter::DrawCustomBevelFrame;
using detail::painter::DrawShadowForRect;
using detail::painter::EstimateColorChroma;

/// Subtle 1px top-bright / bottom-dark directional lighting for `FrameTreatment::Directional1px` (`Fluent`).
void DrawDirectionalSheen(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect r,
    keel::f32 radius,
    bool pressed,
    bool includeBottomShade
) {
    if (r.w < 6.0f || r.h < 6.0f) return;
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect sp = pg.SnapRectPx(r);
    const keel::i32 step = pg.UnitStepPx();
    const keel::f32 stepDp = pg.PxToDp(step);
    const keel::f32 inset = keel::clamp(radius * 0.65f, stepDp, r.w * 0.25f);
    const keel::f32 x0 = pg.SnapEdgeX(r.x + inset);
    const keel::f32 x1 = pg.SnapEdgeX(r.Right() - inset);
    if (x1 <= x0) return;

    const bool isDark = (theme.mode == ThemeMode::Dark);
    if (!pressed) {
        const Color hi = theme.bevel.highlightOuter.WithAlphaF(isDark ? 0.14f : 0.45f);
        const keel::f32 topY = pg.PxToLogicalY(sp.y0) + stepDp * 0.5f;
        canvas.DrawLine(Vec2(x0, topY), Vec2(x1, topY), hi, stepDp);
    }
    if (includeBottomShade) {
        const Color lo = theme.bevel.shadowOuter.WithAlphaF(isDark ? 0.34f : 0.14f);
        const keel::f32 botY = pg.PxToLogicalY(sp.y1) - stepDp * 0.5f;
        canvas.DrawLine(Vec2(x0, botY), Vec2(x1, botY), lo, stepDp);
    }
}

/// Derives palette-pure `GlassParams` for container surfaces (`SurfaceRole::Flat..DockEdge`).
[[nodiscard]] GlassParams BuildSurfaceGlassParams(
    const UiTheme& theme,
    const SurfacePaintParams& p
) noexcept {
    const bool isDark = (theme.mode == ThemeMode::Dark);
    const keel::f32 srcA = keel::as<keel::f32>(p.bg.a) / 255.0f;
    GlassParams gp{};
    gp.rimColor = theme.bevel.highlightOuter;
    gp.borderWidth = 0.0f; // Drawn in DrawSurfaceFrame on top of clipped children
    gp.borderColor = Color::Transparent();

    keel::f32 targetAlpha = isDark ? 0.42f : 0.56f;
    switch (p.role) {
        case SurfaceRole::Popup:
            targetAlpha   = isDark ? 0.70f : 0.80f;
            gp.blurRadius = 18.0f;
            gp.frost      = 0.86f;
            gp.refraction = 0.30f;
            gp.dispersion = 0.16f;
            gp.rimLight   = isDark ? 0.50f : 0.65f;
            gp.saturation = 1.24f;
            break;
        case SurfaceRole::Raised:
        case SurfaceRole::Window:
            targetAlpha   = isDark ? 0.46f : 0.58f;
            gp.blurRadius = 15.0f;
            gp.frost      = 0.72f;
            gp.refraction = 0.38f;
            gp.dispersion = 0.22f;
            gp.rimLight   = isDark ? 0.55f : 0.70f;
            gp.saturation = 1.28f;
            break;
        case SurfaceRole::DockEdge:
            targetAlpha   = isDark ? 0.54f : 0.66f;
            gp.blurRadius = 14.0f;
            gp.frost      = 0.78f;
            gp.refraction = 0.22f;
            gp.dispersion = 0.12f;
            gp.rimLight   = isDark ? 0.36f : 0.52f;
            gp.saturation = 1.20f;
            break;
        case SurfaceRole::Sunken:
            targetAlpha   = isDark ? 0.52f : 0.62f;
            gp.blurRadius = 10.0f;
            gp.frost      = 0.82f;
            gp.refraction = 0.14f;
            gp.dispersion = 0.06f;
            gp.rimLight   = isDark ? 0.18f : 0.32f;
            gp.saturation = 1.12f;
            break;
        case SurfaceRole::Flat:
        default:
            targetAlpha   = isDark ? 0.40f : 0.54f;
            gp.blurRadius = 12.0f;
            gp.frost      = 0.70f;
            gp.refraction = 0.32f;
            gp.dispersion = 0.18f;
            gp.rimLight   = isDark ? 0.42f : 0.58f;
            gp.saturation = 1.22f;
            break;
    }

    // Preserve explicit low-alpha translucency if caller intentionally dimmed p.bg
    const keel::f32 effAlpha = (srcA < 0.99f) ? keel::min(srcA, targetAlpha) : targetAlpha;
    gp.tint = p.bg.WithAlphaF(effAlpha);

    if (p.bgGradient.has_value() && p.bgGradient->IsValid()) {
        const Gradient& g = *p.bgGradient;
        const Color c0 = g.stops[0].color;
        const Color c1 = g.stops[(g.stopCount > 1u) ? (g.stopCount - 1u) : 0u].color;
        const keel::f32 a0 = (keel::as<keel::f32>(c0.a) / 255.0f < 0.99f) ? keel::min(keel::as<keel::f32>(c0.a) / 255.0f, targetAlpha) : targetAlpha;
        const keel::f32 a1 = (keel::as<keel::f32>(c1.a) / 255.0f < 0.99f) ? keel::min(keel::as<keel::f32>(c1.a) / 255.0f, targetAlpha) : targetAlpha;
        gp.tint = c0.WithAlphaF(a0);
        gp.tintEnd = c1.WithAlphaF(a1);
        gp.tintRadial = (g.kind == GradientKind::Radial);
        if (!gp.tintRadial) {
            const keel::f32 dx = g.end.x - g.start.x;
            const keel::f32 dy = g.end.y - g.start.y;
            gp.tintAngleDeg = keel::rad_to_deg(keel::atan2(dx, -dy));
        }
    } else if (theme.fillStyle == FillStyle::Gradient || p.role == SurfaceRole::Raised || p.role == SurfaceRole::Popup || p.role == SurfaceRole::Window) {
        const keel::f32 topLift = isDark ? 0.055f : 0.040f;
        const keel::f32 botDrop = isDark ? -0.035f : -0.025f;
        const Color cTop = p.bg.ShiftLightness(topLift);
        const Color cBot = (theme.fillStyle == FillStyle::Gradient)
            ? Color::Lerp(p.bg.ShiftLightness(botDrop), theme.palette.accent, isDark ? 0.14f : 0.08f)
            : p.bg.ShiftLightness(botDrop);
        gp.tint = cTop.WithAlphaF(effAlpha);
        gp.tintEnd = cBot.WithAlphaF(keel::min(0.92f, effAlpha + 0.05f));
        gp.tintAngleDeg = 145.0f;
        if (!p.explicitBorder && p.border.a > 0u) {
            gp.borderColor = Color::Lerp(p.border, theme.bevel.highlightOuter, isDark ? 0.44f : 0.65f)
                .WithAlphaF(isDark ? 0.65f : 0.80f);
            gp.borderColorEnd = p.border.WithAlphaF(isDark ? 0.34f : 0.48f);
        }
    }
    return gp;
}

/// Builds a subtle studio tonal gradient for `ChromeStyle::Luminous` (`FrameTreatment::GradientSurface`) surfaces.
[[nodiscard]] Gradient BuildLuminousSurfaceGradient(
    const UiTheme& theme,
    SurfaceRole role,
    Color base
) noexcept {
    const bool isDark = (theme.mode == ThemeMode::Dark);
    if (role == SurfaceRole::Sunken) {
        return Gradient::Linear(
            base.ShiftLightness(isDark ? -0.022f : -0.018f),
            base.ShiftLightness(isDark ? 0.016f : 0.012f),
            180.0f
        );
    }
    if (role == SurfaceRole::Raised || role == SurfaceRole::Popup || role == SurfaceRole::Window) {
        const Color c0 = base.ShiftLightness(isDark ? 0.048f : 0.022f);
        const Color c1 = base.ShiftLightness(isDark ? -0.024f : -0.022f);
        return Gradient::Linear(c0, c1, 165.0f);
    }
    const Color c0 = base.ShiftLightness(isDark ? 0.026f : 0.014f);
    const Color c1 = base.ShiftLightness(-0.014f);
    return Gradient::Linear(c0, c1, 180.0f);
}

/// Builds a directional top-left luminous 1px border gradient for studio cards and controls.
[[nodiscard]] Gradient BuildLuminousBorderGradient(
    const UiTheme& theme,
    Color baseBorder,
    bool emphasize
) noexcept {
    const bool isDark = (theme.mode == ThemeMode::Dark);
    const Color topLeft = Color::Lerp(
        baseBorder,
        theme.bevel.highlightOuter,
        emphasize ? (isDark ? 0.62f : 0.78f) : (isDark ? 0.42f : 0.60f)
    ).WithAlphaF(isDark ? 0.84f : 0.92f);
    const Color botRight = baseBorder.WithAlphaF(isDark ? 0.40f : 0.60f);
    return Gradient::Linear(topLeft, botRight, 135.0f);
}

/// Renders a subtle dual-corner studio ambient backdrop (palette-pure: top-left accent + bottom-right secondary accent)
/// behind Floating shells, Luminous cards, and Glass panels without any hardcoded colors.
void DrawAmbientStudioBackdrop(ICanvas& canvas, const UiTheme& theme, Rect rect, Color baseBg) {
    const bool isDark = (theme.mode == ThemeMode::Dark);
    canvas.DrawRect(rect, baseBg);

    const Color glowA = theme.palette.accent.WithAlphaF(isDark ? 0.11f : 0.065f);
    const Color glowB = theme.GetSemanticAccent(UiVariant::Success).WithAlphaF(isDark ? 0.085f : 0.055f);
    const Gradient cornerA = Gradient::Radial(glowA, glowA.WithAlpha(0u), Vec2{0.12f, 0.08f}, 1.25f);
    const Gradient cornerB = Gradient::Radial(glowB, glowB.WithAlpha(0u), Vec2{0.90f, 0.92f}, 1.20f);
    canvas.DrawGradientRoundRect(rect, 0.0f, cornerA, Color::Transparent(), 0.0f);
    canvas.DrawGradientRoundRect(rect, 0.0f, cornerB, Color::Transparent(), 0.0f);
}

/// Derives palette-pure `GlassParams` for interactive controls (`Button`, `Input`, `DropdownButton`).
[[nodiscard]] GlassParams BuildFrameGlassParams(
    const UiTheme& theme,
    FrameKind kind,
    const FramePaintParams& p,
    const Gradient* activeFillGrad = nullptr
) noexcept {
    const bool isDark = (theme.mode == ThemeMode::Dark);
    const auto& pal = theme.palette;
    const keel::f32 srcA = keel::as<keel::f32>(p.bg.a) / 255.0f;
    const keel::f32 chroma = EstimateColorChroma(p.bg);
    const bool isSemanticFill = (chroma >= 0.22f) && (srcA >= 0.75f);

    GlassParams gp{};
    gp.rimColor = theme.bevel.highlightOuter;

    const Color defaultGlassBorder = Color::Lerp(
        (p.border.a > 0u) ? p.border : pal.border,
        theme.bevel.highlightOuter,
        isDark ? 0.24f : 0.42f
    );
    gp.borderColor = (p.explicitBorder || p.focused || p.hasStatusAccent)
        ? p.border
        : defaultGlassBorder.WithAlphaF(p.disabled ? theme.disabledOpacity : (isDark ? 0.55f : 0.72f));
    gp.borderWidth = (p.borderWidth > 0.0f)
        ? p.borderWidth
        : (1.0f * keel::max(theme.borderScale, 0.5f));

    if (kind == FrameKind::Input) {
        const keel::f32 baseA = isDark ? 0.54f : 0.68f;
        gp.tint       = p.bg.WithAlphaF(keel::min(srcA, baseA));
        gp.blurRadius = 10.0f;
        gp.frost      = 0.84f;
        gp.refraction = 0.14f;
        gp.dispersion = 0.06f;
        gp.rimLight   = p.focused && !p.disabled ? 0.46f : 0.22f;
        gp.saturation = 1.12f;
        return gp;
    }

    // Button / DropdownButton / ToolbarButton / Keycap
    const bool hasGrad = (activeFillGrad != nullptr && activeFillGrad->IsValid());
    keel::f32 baseA = (isSemanticFill || hasGrad)
        ? (isDark ? 0.78f : 0.82f)
        : (isDark ? 0.38f : 0.54f);
    if (!p.disabled) {
        if (p.pressed || p.active) baseA = keel::min(0.92f, baseA + 0.10f);
        else if (p.hovered)        baseA = keel::min(0.88f, baseA + 0.06f);
    }
    const keel::f32 effA = (srcA < 0.75f && !hasGrad) ? srcA : baseA;
    if (hasGrad) {
        const Color c0 = activeFillGrad->stops[0].color;
        const Color c1 = activeFillGrad->stops[(activeFillGrad->stopCount > 1u) ? (activeFillGrad->stopCount - 1u) : 0u].color;
        gp.tint = c0.WithAlphaF(effA);
        gp.tintEnd = c1.WithAlphaF(effA);
        gp.tintRadial = (activeFillGrad->kind == GradientKind::Radial);
        if (!gp.tintRadial) {
            const keel::f32 dx = activeFillGrad->end.x - activeFillGrad->start.x;
            const keel::f32 dy = activeFillGrad->end.y - activeFillGrad->start.y;
            gp.tintAngleDeg = keel::rad_to_deg(keel::atan2(dx, -dy));
        }
        if (!p.explicitBorder && !p.focused) {
            gp.borderColor = Color::Lerp(c0, theme.bevel.highlightOuter, 0.48f).WithAlphaF(0.75f);
            gp.borderColorEnd = Color::Lerp(c1, theme.bevel.highlightOuter, 0.16f).WithAlphaF(0.45f);
        }
    } else {
        gp.tint = p.bg.WithAlphaF(effA);
    }
    gp.blurRadius = 11.0f;
    gp.frost      = (isSemanticFill || hasGrad) ? 0.68f : 0.58f;
    gp.refraction = p.disabled ? 0.12f : (p.hovered || p.active ? 0.44f : 0.34f);
    gp.dispersion = p.disabled ? 0.05f : (p.hovered || p.active ? 0.24f : 0.18f);
    gp.rimLight   = p.disabled ? 0.18f : (p.hovered || p.active ? 0.68f : 0.48f);
    gp.saturation = 1.26f;
    return gp;
}

void DrawWinCtrlMinimizeGlyph(ICanvas& canvas, Rect r, Color col, bool classicBold) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    if (classicBold) {
        const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 barW = keel::max(step * 5, keel::as<keel::i32>(keel::round(keel::as<keel::f32>(s.Width()) * 0.72f)));
        const keel::i32 x0 = s.x0 + (s.Width() - barW) / 2;
        const keel::i32 y1 = s.y1;
        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step * 2, x0 + barW, y1), col);
        return;
    }
    const keel::i32 strokePx = pg.StrokePx(1.25f);
    const keel::f32 y = pg.SnapLineCenterY(r.Center().y, strokePx);
    canvas.DrawLine(Vec2(pg.SnapEdgeX(r.x), y), Vec2(pg.SnapEdgeX(r.Right()), y), col, pg.PxToDp(strokePx));
}

void DrawWinCtrlMaximizeGlyph(ICanvas& canvas, Rect r, Color col, bool classicBold) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    if (classicBold) {
        const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 x0 = s.x0;
        const keel::i32 y0 = s.y0;
        const keel::i32 x1 = keel::max(x0 + step * 6, s.x1);
        const keel::i32 y1 = keel::max(y0 + step * 6, s.y1);
        canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1, y0 + step * 2), col);
        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), col);
        canvas.DrawRect(pg.PxRectToLogical(x0, y0, x0 + step, y1), col);
        canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), col);
        return;
    }
    const Rect sq = pg.SnapRect(r);
    canvas.DrawRoundRect(sq, 1.0f, Color::Transparent(), col, pg.StrokeDp(1.25f));
}

void DrawWinCtrlRestoreGlyph(ICanvas& canvas, Rect r, Color col, bool classicBold) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    if (classicBold) {
        const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 szPx = keel::max(step * 4, keel::as<keel::i32>(keel::round(keel::as<keel::f32>(s.Width()) * 0.76f)));
        const keel::i32 fx = s.x0;
        const keel::i32 fy = s.y1 - szPx;
        canvas.DrawRect(pg.PxRectToLogical(fx, fy, fx + szPx, fy + step * 2), col);
        canvas.DrawRect(pg.PxRectToLogical(fx, fy + szPx - step, fx + szPx, fy + szPx), col);
        canvas.DrawRect(pg.PxRectToLogical(fx, fy, fx + step, fy + szPx), col);
        canvas.DrawRect(pg.PxRectToLogical(fx + szPx - step, fy, fx + szPx, fy + szPx), col);

        const keel::i32 bx = s.x1 - szPx;
        const keel::i32 by = s.y0;
        canvas.DrawRect(pg.PxRectToLogical(bx, by, bx + szPx, by + step * 2), col);
        canvas.DrawRect(pg.PxRectToLogical(bx + szPx - step, by, bx + szPx, by + szPx), col);
        if (fy > by) {
            canvas.DrawRect(pg.PxRectToLogical(bx, by, bx + step, fy), col);
        }
        if (bx + szPx > fx + szPx) {
            canvas.DrawRect(pg.PxRectToLogical(fx + szPx, by + szPx - step, bx + szPx, by + szPx), col);
        }
        return;
    }
    const keel::f32 sz = keel::max(4.0f, keel::round(r.w * 0.76f));
    const Rect front = pg.SnapRect(Rect(r.x, r.Bottom() - sz, sz, sz));
    const keel::i32 strokePx = pg.StrokePx(1.2f);
    const keel::f32 strokeDp = pg.PxToDp(strokePx);
    canvas.DrawRoundRect(front, 1.0f, Color::Transparent(), col, strokeDp);
    const keel::f32 bx1 = pg.SnapLineCenterX(r.Right() - sz, strokePx);
    const keel::f32 by1 = pg.SnapLineCenterY(r.y, strokePx);
    const keel::f32 bx2 = pg.SnapLineCenterX(r.Right() - strokeDp, strokePx);
    const keel::f32 by2 = pg.SnapLineCenterY(r.y + sz - strokeDp, strokePx);
    canvas.DrawLine(Vec2(bx1, by1), Vec2(bx2, by1), col, strokeDp);
    canvas.DrawLine(Vec2(bx2, by1), Vec2(bx2, by2), col, strokeDp);
    canvas.DrawLine(Vec2(bx1, by1), Vec2(bx1, front.y), col, strokeDp);
    canvas.DrawLine(Vec2(front.Right(), by2), Vec2(bx2, by2), col, strokeDp);
}

void DrawWinCtrlCloseGlyph(ICanvas& canvas, Rect r, Color col, bool classicBold) noexcept {
    const keel::f32 x0 = keel::round(r.x) + 0.5f;
    const keel::f32 y0 = keel::round(r.y) + 0.5f;
    const keel::f32 x1 = keel::round(r.Right()) - 0.5f;
    const keel::f32 y1 = keel::round(r.Bottom()) - 0.5f;
    const keel::f32 stroke = classicBold ? 1.75f : 1.3f;
    canvas.DrawLine(Vec2(x0, y0), Vec2(x1, y1), col, stroke);
    canvas.DrawLine(Vec2(x1, y0), Vec2(x0, y1), col, stroke);
}

void DrawWinCtrlPopOutGlyph(ICanvas& canvas, Rect r, Color col, bool classicBold) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    if (classicBold) {
        const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 x0 = s.x0;
        const keel::i32 y0 = s.y0;
        const keel::i32 x1 = keel::max(x0 + step * 7, s.x1);
        const keel::i32 y1 = keel::max(y0 + step * 7, s.y1);
        // Bottom-left open frame box
        const keel::i32 bx1 = x0 + keel::max(step * 4, ((x1 - x0) * 6) / 10);
        const keel::i32 by0 = y1 - keel::max(step * 4, ((y1 - y0) * 6) / 10);
        canvas.DrawRect(pg.PxRectToLogical(x0, by0, x0 + step, y1), col);
        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, bx1, y1), col);
        canvas.DrawRect(pg.PxRectToLogical(x0, by0, x0 + keel::max(step * 2, (bx1 - x0) / 2), by0 + step), col);
        canvas.DrawRect(pg.PxRectToLogical(bx1 - step, y1 - keel::max(step * 2, (y1 - by0) / 2), bx1, y1), col);
        // Top-right arrow corner
        const keel::i32 arm = keel::max(step * 3, ((x1 - x0) * 45) / 100);
        canvas.DrawRect(pg.PxRectToLogical(x1 - arm, y0, x1, y0 + step), col);
        canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y0 + arm), col);
        // Diagonal arrow shaft
        const keel::f32 sx0 = pg.PxToLogicalX(x0 + step * 3);
        const keel::f32 sy0 = pg.PxToLogicalY(y1 - step * 3);
        const keel::f32 sx1 = pg.PxToLogicalX(x1 - step);
        const keel::f32 sy1 = pg.PxToLogicalY(y0 + step);
        canvas.DrawLine(Vec2(sx0, sy0), Vec2(sx1, sy1), col, pg.PxToDp(step));
        return;
    }
    const keel::f32 stroke = pg.StrokeDp(1.25f);
    const keel::f32 bx0 = r.x + 1.0f;
    const keel::f32 by1 = r.Bottom() - 1.0f;
    const keel::f32 boxSz = keel::max(4.0f, r.w * 0.58f);
    const keel::f32 bx1 = bx0 + boxSz;
    const keel::f32 by0 = by1 - boxSz;
    canvas.DrawLine(Vec2(bx0, by0), Vec2(bx0, by1), col, stroke);
    canvas.DrawLine(Vec2(bx0, by1), Vec2(bx1, by1), col, stroke);
    canvas.DrawLine(Vec2(bx0, by0), Vec2(bx0 + boxSz * 0.45f, by0), col, stroke);
    canvas.DrawLine(Vec2(bx1, by1), Vec2(bx1, by1 - boxSz * 0.45f), col, stroke);
    const keel::f32 ax = r.Right() - 1.0f;
    const keel::f32 ay = r.y + 1.0f;
    const keel::f32 arm = keel::max(3.0f, r.w * 0.36f);
    canvas.DrawLine(Vec2(ax - arm, ay), Vec2(ax, ay), col, stroke);
    canvas.DrawLine(Vec2(ax, ay), Vec2(ax, ay + arm), col, stroke);
    canvas.DrawLine(Vec2(r.Center().x - 1.0f, r.Center().y + 1.0f), Vec2(ax, ay), col, stroke);
}

void DrawWinCtrlRedockGlyph(ICanvas& canvas, Rect r, Color col, bool classicBold) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    if (classicBold) {
        const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 x0 = s.x0;
        const keel::i32 y0 = s.y0;
        const keel::i32 x1 = keel::max(x0 + step * 7, s.x1);
        const keel::i32 y1 = keel::max(y0 + step * 7, s.y1);
        // Bottom-left target box
        const keel::i32 bx1 = x0 + keel::max(step * 4, ((x1 - x0) * 55) / 100);
        const keel::i32 by0 = y1 - keel::max(step * 4, ((y1 - y0) * 55) / 100);
        canvas.DrawRect(pg.PxRectToLogical(x0, by0, x0 + step, y1), col);
        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, bx1, y1), col);
        canvas.DrawRect(pg.PxRectToLogical(x0, by0, bx1, by0 + step), col);
        canvas.DrawRect(pg.PxRectToLogical(bx1 - step, by0, bx1, y1), col);
        // Arrow head pointing down-left toward the target box
        const keel::i32 tipX = x0 + step * 2;
        const keel::i32 tipY = y1 - step * 2;
        const keel::i32 arm = keel::max(step * 2, ((x1 - x0) * 3) / 10);
        canvas.DrawRect(pg.PxRectToLogical(tipX, tipY - step, tipX + arm, tipY), col);
        canvas.DrawRect(pg.PxRectToLogical(tipX, tipY - arm, tipX + step, tipY), col);
        // Diagonal arrow shaft from top-right down-left into target box
        canvas.DrawLine(
            Vec2(pg.PxToLogicalX(x1 - step), pg.PxToLogicalY(y0 + step)),
            Vec2(pg.PxToLogicalX(tipX + step), pg.PxToLogicalY(tipY - step)),
            col,
            pg.PxToDp(step)
        );
        return;
    }
    const keel::f32 stroke = pg.StrokeDp(1.25f);
    const keel::f32 bx0 = r.x + 1.0f;
    const keel::f32 by1 = r.Bottom() - 1.0f;
    const keel::f32 boxSz = keel::max(4.0f, r.w * 0.50f);
    const keel::f32 bx1 = bx0 + boxSz;
    const keel::f32 by0 = by1 - boxSz;
    canvas.DrawLine(Vec2(bx0, by0), Vec2(bx1, by0), col, stroke);
    canvas.DrawLine(Vec2(bx0, by0), Vec2(bx0, by1), col, stroke);
    canvas.DrawLine(Vec2(bx0, by1), Vec2(bx1, by1), col, stroke);
    canvas.DrawLine(Vec2(bx1, by0), Vec2(bx1, by1), col, stroke);
    const keel::f32 ax = bx0 + boxSz * 0.55f;
    const keel::f32 ay = by1 - boxSz * 0.55f;
    const keel::f32 arm = keel::max(2.5f, r.w * 0.28f);
    canvas.DrawLine(Vec2(ax, ay), Vec2(ax + arm, ay), col, stroke);
    canvas.DrawLine(Vec2(ax, ay), Vec2(ax, ay - arm), col, stroke);
    canvas.DrawLine(Vec2(ax, ay), Vec2(r.Right() - 1.0f, r.y + 1.0f), col, stroke);
}

} // namespace

keel::f32 DefaultStylePainter::GetSurfaceTitleTopInset(
    const UiTheme& /*theme*/,
    SurfaceRole /*role*/,
    keel::f32 captionLineHeight
) const noexcept {
    // Default caption is notched across the top frame edge: reserve half a caption line above content.
    return keel::round(captionLineHeight * 0.5f);
}

keel::f32 DefaultStylePainter::GetSurfaceFrameInset(
    const UiTheme& theme,
    SurfaceRole role,
    keel::f32 borderWidth,
    bool roundedOverride,
    DockSeam dockSeam
) const noexcept {
    if (role == SurfaceRole::None || (role == SurfaceRole::DockEdge && dockSeam != DockSeam::None)) {
        return 0.0f;
    }
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        return detail::terminal::GetSurfaceFrameInset(role, borderWidth, dockSeam);
    }
    if (role == SurfaceRole::Window) {
        if (borderWidth <= 0.0f) {
            return 0.0f;
        }
        if (theme.chrome.frame == FrameTreatment::Bevel3D && !roundedOverride) {
            return 4.0f;
        }
        if (theme.chrome.frame == FrameTreatment::HardShadow) {
            return keel::max(borderWidth, 2.0f * keel::max(theme.borderScale, 0.5f));
        }
        return borderWidth;
    }
    if (theme.chrome.frame == FrameTreatment::Bevel3D && !roundedOverride) {
        if (borderWidth <= 0.0f && role != SurfaceRole::Popup && role != SurfaceRole::Raised && role != SurfaceRole::Sunken) {
            return 0.0f;
        }
        const bool thinBevel = (borderWidth > 0.0f && borderWidth < 1.0f);
        return thinBevel ? 1.0f : 2.0f;
    }
    if (borderWidth <= 0.0f) {
        return 0.0f;
    }
    if (theme.chrome.frame == FrameTreatment::HardShadow) {
        return keel::max(borderWidth, 1.5f * keel::max(theme.borderScale, 0.5f));
    }
    return borderWidth;
}

void DefaultStylePainter::DrawSurfaceTitle(
    ICanvas& canvas,
    const UiTheme& theme,
    const SurfacePaintParams& p
) const {
    if (p.title.empty() || p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;

    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect r = pg.SnapRect(p.rect);
    const bool boxLine = (theme.chrome.frame == FrameTreatment::BoxLine);
    const keel::f32 fontSize = theme.GetTypography(TextRole::LabelLarge).fontSize;
    const keel::f32 lineH = keel::max(fontSize, canvas.GetLineHeight(fontSize));
    const keel::f32 padX = boxLine ? keel::round(fontSize * 0.6f) : 5.0f; // One text cell / legend gap
    const keel::f32 sideMargin = boxLine ? 12.0f : 10.0f;
    const keel::f32 maxW = r.w - sideMargin * 2.0f;
    if (maxW <= padX * 2.0f + 4.0f) return;

    const keel::f32 textW = canvas.MeasureDefaultText(p.title, fontSize).x;
    const keel::f32 boxW = keel::min(textW + padX * 2.0f, maxW);
    const keel::f32 lineY = r.y + (boxLine
        ? detail::terminal::FrameCaptionLineOffset(canvas, theme, p.role)
        : pg.PxToDp(keel::max(1, pg.StrokePx(p.borderWidth))) * 0.5f);
    const keel::f32 x = boxLine ? keel::round(r.x + (r.w - boxW) * 0.5f) : keel::round(r.x + sideMargin);
    const Rect band = pg.SnapRect(Rect(x, lineY - lineH * 0.5f, boxW, lineH));

    const Color host = (boxLine && p.active)
        ? theme.palette.accent.WithAlpha(255u)
        : ((p.bg.a > 0u) ? p.bg.WithAlpha(255u) : theme.palette.surface.WithAlpha(255u));
    canvas.DrawRect(band, host);
    const Color ink = boxLine
        ? (p.active
            ? theme.EnsureReadableInk(theme.palette.accentText, host)
            : theme.EnsureReadableInk((p.border.a > 0u) ? p.border : theme.palette.border, host))
        : theme.EnsureReadableInk(p.active ? theme.palette.accent : theme.palette.textSecondary, host);
    canvas.PushClip(band);
    canvas.DrawDefaultTextBox(p.title, Rect(band.x + padX, band.y, keel::max(0.0f, band.w - padX * 2.0f), band.h), fontSize, ink, 0.5f, 0.5f);
    canvas.PopClip();
}

void DefaultStylePainter::DrawSurfaceBg(
    ICanvas& canvas,
    const UiTheme& theme,
    const SurfacePaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawSurfaceBg(canvas, theme, p);
        return;
    }

    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect r = pg.SnapRect(p.rect);
    const bool roundedOverride = p.explicitRadius && (p.radius > 0.01f);
    const bool useBevel = (theme.chrome.frame == FrameTreatment::Bevel3D) && !roundedOverride;
    const keel::f32 effRadius = useBevel ? 0.0f : p.radius;

    const bool hasExplicitGrad = (p.bgGradient.has_value() && p.bgGradient->HasVisibleColor());
    if (p.bg.a == 0u && !hasExplicitGrad) return;

    // Ambient studio backdrop on viewport-level `SurfaceRole::None` canvas in Glass / Luminous / Floating themes
    if (p.role == SurfaceRole::None && !hasExplicitGrad && p.bg == theme.palette.background &&
        (theme.chrome.frame == FrameTreatment::Glass ||
         theme.chrome.frame == FrameTreatment::GradientSurface ||
         theme.shellStyle == ShellStyle::Floating)) {
        DrawAmbientStudioBackdrop(canvas, theme, r, p.bg);
        return;
    }

    DrawShadowForRect(canvas, theme, r, effRadius, p.elevation, p.shadowScale);

    if (theme.chrome.frame == FrameTreatment::Glass && p.role != SurfaceRole::None) {
        const GlassParams gp = BuildSurfaceGlassParams(theme, p);
        canvas.DrawGlassRect(r, effRadius, gp);
        return;
    }

    if (hasExplicitGrad) {
        canvas.DrawGradientRoundRect(r, effRadius, *p.bgGradient, Color::Transparent(), 0.0f);
        return;
    }

    if (theme.chrome.frame == FrameTreatment::GradientSurface && p.role != SurfaceRole::None &&
        p.bg.a >= 240u && EstimateColorChroma(p.bg) < 0.25f) {
        const Gradient lumGrad = BuildLuminousSurfaceGradient(theme, p.role, p.bg);
        canvas.DrawGradientRoundRect(r, effRadius, lumGrad, Color::Transparent(), 0.0f);
        return;
    }

    if (effRadius > 0.0f) {
        canvas.DrawRoundRect(r, effRadius, p.bg);
    } else {
        canvas.DrawRect(r, p.bg);
    }
}

void DefaultStylePainter::DrawSurfaceFrame(
    ICanvas& canvas,
    const UiTheme& theme,
    const SurfacePaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f || p.role == SurfaceRole::None) return;

    // Optional frame caption (Card title): draw the untitled frame, then notch the caption into its top edge.
    if (!p.title.empty()) {
        SurfacePaintParams untitled = p;
        untitled.title = {};
        DrawSurfaceFrame(canvas, theme, untitled);
        DrawSurfaceTitle(canvas, theme, p);
        return;
    }
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawSurfaceFrame(canvas, theme, p);
        return;
    }

    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect r = pg.SnapRect(p.rect);
    const bool roundedOverride = p.explicitRadius && (p.radius > 0.01f);
    const bool useBevel = (theme.chrome.frame == FrameTreatment::Bevel3D) && !roundedOverride;

    // Docked single-edge seam for shell panels (Sidebar, Toolbar, MenuBar, BottomPanel, StatusBar)
    if (p.role == SurfaceRole::DockEdge && p.dockSeam != DockSeam::None && p.radius <= 0.01f) {
        if (p.borderWidth <= 0.0f || p.border.a == 0u) return;
        const bool isEtchedChrome = (theme.chrome.divider == DividerStyle::Etched3D);
        const bool thinSeam = (p.borderWidth < 1.0f);
        const keel::i32 step = pg.UnitStepPx();
        const keel::f32 seamThickness = (isEtchedChrome && !thinSeam)
            ? keel::max(pg.PxToDp(step * 2), pg.StrokeDp(p.borderWidth))
            : pg.StrokeDp(p.borderWidth);
        auto drawEdge = [&](Vec2 a, Vec2 b) {
            const bool horiz = (keel::abs(a.y - b.y) < 0.01f);
            if (isEtchedChrome && !thinSeam) {
                const BevelPalette seamPal = p.explicitBorder
                    ? DeriveBevelPalette(p.border, theme.bevel)
                    : theme.bevel;
                if (p.borderWidth <= 2.01f) {
                    if (horiz) {
                        DrawBevelDividerH(canvas, a.x, b.x, a.y, seamPal);
                    } else {
                        DrawBevelDividerV(canvas, a.x, a.y, b.y, seamPal);
                    }
                } else {
                    const keel::i32 thickPx = keel::max(step * 2, pg.StrokePx(p.borderWidth));
                    const keel::i32 ax = pg.SnapXToPx(keel::min(a.x, b.x));
                    const keel::i32 bx = pg.SnapXToPx(keel::max(a.x, b.x));
                    const keel::i32 ay = pg.SnapYToPx(keel::min(a.y, b.y));
                    const keel::i32 by = pg.SnapYToPx(keel::max(a.y, b.y));
                    if (horiz) {
                        canvas.DrawRect(pg.PxRectToLogical(ax, ay, bx, ay + thickPx), p.border);
                        canvas.DrawRect(pg.PxRectToLogical(ax, ay, bx, ay + step), seamPal.shadowOuter);
                        canvas.DrawRect(pg.PxRectToLogical(ax, ay + thickPx - step, bx, ay + thickPx), seamPal.highlightOuter);
                    } else {
                        canvas.DrawRect(pg.PxRectToLogical(ax, ay, ax + thickPx, by), p.border);
                        canvas.DrawRect(pg.PxRectToLogical(ax, ay, ax + step, by), seamPal.shadowOuter);
                        canvas.DrawRect(pg.PxRectToLogical(ax + thickPx - step, ay, ax + thickPx, by), seamPal.highlightOuter);
                    }
                }
            } else if (!isEtchedChrome) {
                DrawDivider(canvas, theme, a, b, p.border, p.borderWidth);
            } else {
                const Rect lineRect = horiz
                    ? Rect(keel::min(a.x, b.x), a.y, keel::abs(b.x - a.x), seamThickness)
                    : Rect(a.x, keel::min(a.y, b.y), seamThickness, keel::abs(b.y - a.y));
                canvas.DrawRect(pg.SnapRect(lineRect), p.border);
            }
        };
        switch (p.dockSeam) {
            case DockSeam::Left:
                drawEdge(Vec2(r.x, r.y), Vec2(r.x, r.Bottom()));
                return;
            case DockSeam::Right: {
                const keel::f32 x = keel::max(r.x, r.Right() - seamThickness);
                drawEdge(Vec2(x, r.y), Vec2(x, r.Bottom()));
                return;
            }
            case DockSeam::Top:
                drawEdge(Vec2(r.x, r.y), Vec2(r.Right(), r.y));
                return;
            case DockSeam::Bottom: {
                const keel::f32 y = keel::max(r.y, r.Bottom() - seamThickness);
                drawEdge(Vec2(r.x, y), Vec2(r.Right(), y));
                return;
            }
            case DockSeam::None:
                break;
        }
    }

    if (useBevel) {
        if (p.borderWidth <= 0.0f && p.role != SurfaceRole::Popup && p.role != SurfaceRole::Raised && p.role != SurfaceRole::Sunken) {
            return;
        }
        const bool hasCustomBevel = p.explicitBorder && p.borderWidth > 0.0f && p.border.a > 0u;
        const bool thinBevel = (p.borderWidth > 0.0f && p.borderWidth < 1.0f);
        switch (p.role) {
            case SurfaceRole::Flat:
                if (hasCustomBevel) {
                    DrawCustomBevelFrame(canvas, r, p.border, theme.bevel, p.borderWidth, /*sunken=*/false, /*etched=*/true);
                } else if (thinBevel) {
                    DrawBevelFrame(canvas, r, theme.bevel, /*sunken=*/true, /*thin=*/true);
                } else {
                    DrawBevelEtchedFrame(canvas, r, theme.bevel);
                }
                return;
            case SurfaceRole::Sunken:
                if (hasCustomBevel) {
                    DrawCustomBevelFrame(canvas, r, p.border, theme.bevel, p.borderWidth, /*sunken=*/true, /*etched=*/false);
                } else {
                    DrawBevelFrame(canvas, r, theme.bevel, /*sunken=*/true, thinBevel);
                }
                return;
            case SurfaceRole::Raised:
            case SurfaceRole::Popup:
            case SurfaceRole::DockEdge:
                if (hasCustomBevel) {
                    DrawCustomBevelFrame(canvas, r, p.border, theme.bevel, p.borderWidth, /*sunken=*/false, /*etched=*/false);
                } else {
                    DrawBevelFrame(canvas, r, theme.bevel, /*sunken=*/false, thinBevel);
                }
                return;
            case SurfaceRole::Window: {
                if (p.borderWidth <= 0.0f) {
                    return;
                }
                const BevelPalette bev = hasCustomBevel
                    ? DeriveBevelPalette(p.border, theme.bevel)
                    : theme.bevel;
                const Color face = (p.bg.a > 0u) ? p.bg : theme.palette.surface;
                DrawBevelWindowFrame(canvas, r, face, bev);
                return;
            }
            case SurfaceRole::None:
                return;
        }
    }

    const bool hasBorderGrad = (p.borderGradient.has_value() && p.borderGradient->HasVisibleColor());
    if (p.borderWidth > 0.0f && (p.border.a > 0u || hasBorderGrad)) {
        const keel::f32 rawBw = (theme.chrome.frame == FrameTreatment::HardShadow)
            ? keel::max(p.borderWidth, 1.5f * keel::max(theme.borderScale, 0.5f))
            : p.borderWidth;
        const keel::f32 bw = pg.StrokeDp(rawBw);
        if (hasBorderGrad) {
            canvas.DrawGradientRoundRect(r, p.radius, Gradient{}, p.border, bw, p.borderGradient);
        } else if (theme.chrome.frame == FrameTreatment::GradientSurface && !p.explicitBorder) {
            const Gradient lumBdr = BuildLuminousBorderGradient(
                theme,
                p.border,
                p.role == SurfaceRole::Raised || p.role == SurfaceRole::Popup || p.role == SurfaceRole::Window
            );
            canvas.DrawGradientRoundRect(r, p.radius, Gradient{}, p.border, bw, lumBdr);
        } else {
            Color strokeCol = p.border;
            if (theme.chrome.frame == FrameTreatment::Glass && !p.explicitBorder) {
                const bool isDark = (theme.mode == ThemeMode::Dark);
                strokeCol = Color::Lerp(p.border, theme.bevel.highlightOuter, isDark ? 0.24f : 0.45f)
                    .WithAlphaF(isDark ? 0.52f : 0.70f);
            }
            canvas.DrawRoundRect(r, p.radius, Color::Transparent(), strokeCol, bw);
        }
    }

    if (theme.chrome.frame == FrameTreatment::Directional1px &&
        (p.role == SurfaceRole::Raised || p.role == SurfaceRole::Popup || p.role == SurfaceRole::Window || p.role == SurfaceRole::Flat)) {
        DrawDirectionalSheen(canvas, theme, r, p.radius, /*pressed=*/false, /*includeBottomShade=*/(p.role == SurfaceRole::Raised || p.role == SurfaceRole::Window));
    }
}

void DefaultStylePainter::DrawFrame(
    ICanvas& canvas,
    const UiTheme& theme,
    FrameKind kind,
    const FramePaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawFrame(canvas, theme, kind, p);
        return;
    }

    const bool drawBg = (p.layer != FramePaintLayer::Border);
    const bool drawBdr = (p.layer != FramePaintLayer::Background);

    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect frameRect = pg.SnapRect(p.rect);
    const bool isInput = (kind == FrameKind::Input);
    const bool roundedOverride = p.explicitRadius && (p.radius > 0.01f);
    const bool useBevel = isInput
        ? ((theme.chrome.field == FieldTreatment::Sunken3D) && !roundedOverride)
        : ((theme.chrome.frame == FrameTreatment::Bevel3D) && !roundedOverride);

    if (isInput && p.borderless) {
        const Color fillCol = drawBg ? p.bg : Color::Transparent();
        const keel::f32 bw = (drawBdr && p.borderWidth > 0.0f && p.border.a > 0u) ? pg.StrokeDp(p.borderWidth) : 0.0f;
        const Color bdrCol = (bw > 0.0f) ? p.border : Color::Transparent();
        if (fillCol.a > 0u || (bw > 0.0f && bdrCol.a > 0u)) {
            canvas.DrawRoundRect(frameRect, useBevel ? 0.0f : p.radius, fillCol, bdrCol, bw);
        }
        return;
    }

    keel::f32 effRadius = useBevel ? 0.0f : p.radius;
    if (!useBevel && kind == FrameKind::Keycap) {
        if (theme.chrome.badgeShape == BadgeShape::Sharp) {
            effRadius = 0.0f;
        } else if (theme.chrome.badgeShape == BadgeShape::Rounded) {
            effRadius = keel::min(effRadius, 4.0f);
        }
    }

    if (drawBg) {
        Elevation effElev = p.elevation;
        if (effElev == Elevation::None && kind == FrameKind::Button &&
            theme.chrome.frame == FrameTreatment::HardShadow &&
            !p.disabled && !p.pressed && !p.active && p.bg.a > 0u) {
            effElev = Elevation::Sm;
        }
        DrawShadowForRect(canvas, theme, frameRect, effRadius, effElev, p.shadowScale);
    }

    // Non-Bevel path: Flat (Modern), Directional1px (Fluent), HardShadow (Brutalist), or rounded override
    if (!useBevel) {
        auto resolveBgPassRect = [&](keel::f32 plannedBwDp, bool translucentBdr, keel::f32& outRadius) noexcept -> Rect {
            outRadius = effRadius;
            if (p.layer != FramePaintLayer::Background || plannedBwDp <= 0.0f) {
                return frameRect;
            }
            const keel::f32 inset = translucentBdr
                ? plannedBwDp
                : keel::min(plannedBwDp * 0.5f, pg.UnitStepDp());
            if (inset <= 0.0f || frameRect.w <= inset * 4.0f || frameRect.h <= inset * 4.0f) {
                return frameRect;
            }
            outRadius = keel::max(0.0f, effRadius - inset);
            return Rect(
                frameRect.x + inset,
                frameRect.y + inset,
                frameRect.w - inset * 2.0f,
                frameRect.h - inset * 2.0f
            );
        };

        if (isInput && theme.chrome.field == FieldTreatment::BottomAccent) {
            const Color baseBorder = p.disabled
                ? p.border
                : theme.palette.border;
            const keel::f32 baseBw = pg.StrokeDp((p.borderWidth > 0.0f) ? keel::min(p.borderWidth, 1.0f) : 1.0f);
            const Color fillCol = drawBg ? p.bg : Color::Transparent();
            if (drawBg && !drawBdr) {
                if (fillCol.a > 0u) {
                    keel::f32 bgRad = effRadius;
                    const Rect bgRect = resolveBgPassRect(
                        (baseBorder.a > 0u) ? baseBw : 0.0f,
                        baseBorder.a < 255u,
                        bgRad
                    );
                    if (bgRad > 0.0f) {
                        canvas.DrawRoundRect(bgRect, bgRad, fillCol);
                    } else {
                        canvas.DrawRect(bgRect, fillCol);
                    }
                }
                return;
            }
            canvas.DrawRoundRect(frameRect, effRadius, fillCol, baseBorder, baseBw);

            if (frameRect.w > 6.0f && frameRect.h > 6.0f) {
                const keel::f32 inset = keel::clamp(effRadius * 0.55f, 1.0f, frameRect.w * 0.25f);
                const keel::f32 x0 = frameRect.x + inset;
                const keel::f32 x1 = frameRect.Right() - inset;
                if (x1 > x0) {
                    const Color accentBar = p.focused && !p.disabled
                        ? ((p.accent.a > 0u) ? p.accent : theme.palette.focusRing)
                        : (p.disabled ? theme.palette.border.WithAlphaF(theme.disabledOpacity) : theme.palette.borderHover);
                    const keel::i32 barPx = pg.StrokePx((p.focused && !p.disabled) ? 2.0f : 1.0f);
                    const keel::f32 barH = pg.PxToDp(barPx);
                    const keel::f32 barY = frameRect.Bottom() - barH * 0.5f;
                    canvas.DrawLine(Vec2(x0, barY), Vec2(x1, barY), accentBar, barH);
                }
            }
            return;
        }

        const bool hasExplicitBgGrad = (p.bgGradient.has_value() && p.bgGradient->HasVisibleColor());
        const bool hasExplicitBdrGrad = (p.borderGradient.has_value() && p.borderGradient->HasVisibleColor());
        const bool isSemanticSolid = !isInput && (p.bg.a >= 180u) && (EstimateColorChroma(p.bg) >= 0.22f);
        const bool autoGradFill = !hasExplicitBgGrad && (theme.fillStyle == FillStyle::Gradient) && isSemanticSolid;
        const bool isLuminousSurface = (theme.chrome.frame == FrameTreatment::GradientSurface) && !isInput && (p.bg.a > 0u);

        Gradient derivedBgGrad{};
        const Gradient* effBgGrad = nullptr;
        if (hasExplicitBgGrad) {
            effBgGrad = &*p.bgGradient;
        } else if (autoGradFill) {
            derivedBgGrad = theme.DeriveAccentGradient(p.bg, 135.0f);
            if (p.disabled) {
                derivedBgGrad = derivedBgGrad.WithAlphaF(theme.disabledOpacity);
            }
            effBgGrad = &derivedBgGrad;
        } else if (isLuminousSurface) {
            const bool isDark = (theme.mode == ThemeMode::Dark);
            const Color topC = p.bg.ShiftLightness(isDark ? 0.042f : 0.025f);
            const Color botC = p.bg.ShiftLightness(isDark ? -0.028f : -0.024f);
            derivedBgGrad = Gradient::Linear(topC, botC, 180.0f);
            effBgGrad = &derivedBgGrad;
        }

        // Subtle colored ambient glow on luminous / gradient semantic buttons
        if (drawBg && !p.disabled && (autoGradFill || (isLuminousSurface && isSemanticSolid) || hasExplicitBgGrad) &&
            (kind == FrameKind::Button || kind == FrameKind::DropdownButton) &&
            theme.shadowsEnabled && !p.pressed) {
            const Color glowSeed = effBgGrad ? effBgGrad->AverageColor() : p.bg;
            if (glowSeed.a >= 160u && EstimateColorChroma(glowSeed) >= 0.18f) {
                const bool isDark = (theme.mode == ThemeMode::Dark);
                const keel::f32 glowA = p.hovered ? (isDark ? 0.34f : 0.24f) : (isDark ? 0.20f : 0.14f);
                canvas.DrawShadow(p.rect, effRadius, p.hovered ? 12.0f : 8.0f, Vec2{0.0f, 3.0f}, glowSeed.WithAlphaF(glowA), 0.0f);
            }
        }

        if (theme.chrome.frame == FrameTreatment::Glass && (p.bg.a > 0u || effBgGrad != nullptr)) {
            GlassParams gp = BuildFrameGlassParams(theme, kind, p, effBgGrad);
            if (p.layer == FramePaintLayer::All) {
                canvas.DrawGlassRect(frameRect, effRadius, gp);
            } else if (p.layer == FramePaintLayer::Background) {
                const keel::f32 plannedGlassBw = (gp.borderWidth > 0.0f && (gp.borderColor.a > 0u || gp.borderColorEnd.a > 0u))
                    ? pg.StrokeDp(gp.borderWidth)
                    : 0.0f;
                const bool translucentGlassBdr = (gp.borderColorEnd.a > 0u) || (gp.borderColor.a < 255u);
                keel::f32 bgRad = effRadius;
                const Rect bgRect = resolveBgPassRect(plannedGlassBw, translucentGlassBdr, bgRad);
                gp.borderWidth = 0.0f;
                gp.borderColor = Color::Transparent();
                gp.borderColorEnd = Color::Transparent();
                gp.rimLight = 0.0f;
                canvas.DrawGlassRect(bgRect, bgRad, gp);
            } else {
                const keel::f32 glassBw = (gp.borderWidth > 0.0f) ? pg.StrokeDp(gp.borderWidth) : 0.0f;
                if (glassBw > 0.0f && (gp.borderColor.a > 0u || gp.borderColorEnd.a > 0u)) {
                    if (gp.borderColorEnd.a > 0u) {
                        const Gradient bdrGrad = Gradient::Linear(gp.borderColor, gp.borderColorEnd, gp.tintAngleDeg);
                        canvas.DrawGradientRoundRect(frameRect, effRadius, Gradient{}, gp.borderColor, glassBw, bdrGrad);
                    } else {
                        canvas.DrawRoundRect(frameRect, effRadius, Color::Transparent(), gp.borderColor, glassBw);
                    }
                }
                if (gp.rimLight > 0.01f && frameRect.w > 8.0f && frameRect.h > 4.0f) {
                    const keel::f32 rimInset = keel::clamp(effRadius * 0.65f, 1.5f, frameRect.w * 0.25f);
                    const keel::f32 rx0 = frameRect.x + rimInset;
                    const keel::f32 rx1 = frameRect.Right() - rimInset;
                    if (rx1 > rx0) {
                        const Color rim = gp.rimColor.WithAlphaF(keel::clamp(gp.rimLight * 0.55f, 0.0f, 0.85f));
                        canvas.DrawLine(Vec2(rx0, frameRect.y + 0.75f), Vec2(rx1, frameRect.y + 0.75f), rim, 1.0f);
                    }
                }
            }
            return;
        }

        Gradient derivedBdrGrad{};
        const Gradient* plannedBdrGrad = nullptr;
        keel::f32 effBw = p.borderWidth;
        Color effBdrCol = p.border;
        if (hasExplicitBdrGrad) {
            plannedBdrGrad = &*p.borderGradient;
        } else if ((isLuminousSurface || autoGradFill) && !p.explicitBorder && !p.focused && !p.hasStatusAccent &&
                   theme.chrome.frame != FrameTreatment::HardShadow) {
            const Color bdrSeed = (p.border.a > 0u) ? p.border : (effBgGrad ? effBgGrad->stops[0].color : theme.palette.border);
            derivedBdrGrad = BuildLuminousBorderGradient(theme, bdrSeed, p.hovered || p.active || isSemanticSolid);
            plannedBdrGrad = &derivedBdrGrad;
            if (effBw <= 0.0f) {
                effBw = 1.0f * keel::max(theme.borderScale, 0.5f);
            }
            effBdrCol = bdrSeed;
        }
        const keel::f32 plannedBw = (effBw > 0.0f && (effBdrCol.a > 0u || plannedBdrGrad != nullptr)) ? pg.StrokeDp(effBw) : 0.0f;
        const bool translucentBdr = (plannedBdrGrad != nullptr) || (effBdrCol.a < 255u);

        const Gradient* effBdrGrad = drawBdr ? plannedBdrGrad : nullptr;
        const keel::f32 snappedBw = (drawBdr && effBw > 0.0f) ? pg.StrokeDp(effBw) : 0.0f;
        if (!drawBg) {
            effBgGrad = nullptr;
        }

        keel::f32 drawRad = effRadius;
        const Rect drawRect = (drawBg && !drawBdr)
            ? resolveBgPassRect(plannedBw, translucentBdr, drawRad)
            : frameRect;

        if (effBgGrad != nullptr || effBdrGrad != nullptr) {
            const Gradient fillArg = (effBgGrad != nullptr)
                ? *effBgGrad
                : ((drawBg && p.bg.a > 0u) ? Gradient::Linear(p.bg, p.bg, 180.0f) : Gradient{});
            canvas.DrawGradientRoundRect(
                drawRect,
                drawRad,
                fillArg,
                drawBdr ? effBdrCol : Color::Transparent(),
                snappedBw,
                effBdrGrad ? keel::Optional<const Gradient&>(*effBdrGrad) : keel::kNullOpt
            );
            return;
        }

        const Color fillCol = drawBg ? p.bg : Color::Transparent();
        const Color strokeCol = (drawBdr && snappedBw > 0.0f) ? p.border : Color::Transparent();
        if (drawRad > 0.0f) {
            if (fillCol.a > 0u || (snappedBw > 0.0f && strokeCol.a > 0u)) {
                canvas.DrawRoundRect(drawRect, drawRad, fillCol, strokeCol, snappedBw);
            }
        } else if (snappedBw > 0.0f && strokeCol.a > 0u) {
            canvas.DrawRoundRect(drawRect, 0.0f, fillCol, strokeCol, snappedBw);
        } else if (fillCol.a > 0u) {
            canvas.DrawRect(drawRect, fillCol);
        }

        if (drawBdr && theme.chrome.frame == FrameTreatment::Directional1px && !p.disabled && p.bg.a > 0u &&
            (kind == FrameKind::Button || kind == FrameKind::DropdownButton)) {
            DrawDirectionalSheen(canvas, theme, frameRect, effRadius, p.pressed || p.active, /*includeBottomShade=*/true);
        }
        return;
    }

    // FrameTreatment::Bevel3D / FieldTreatment::Sunken3D path
    const PixelGrid::SnappedPxRect bevelPx = pg.SnapRectPx(p.rect);
    const Rect bevelRect = pg.PxRectToLogical(bevelPx);
    const keel::i32 step = pg.UnitStepPx();
    const keel::f32 stepDp = pg.PxToDp(step);
    const Color effBg = (isInput && p.disabled && p.bg.a > 0u) ? theme.palette.surface : p.bg;
    if (drawBg && effBg.a > 0u) {
        canvas.DrawRect(bevelRect, effBg);
    }
    if (!drawBdr) {
        return;
    }

    const bool hasCustomBevel = p.explicitBorder && p.borderWidth > 0.0f && p.border.a > 0u;
    const bool thinBevel = (p.borderWidth > 0.0f && p.borderWidth < 1.0f);
    switch (kind) {
        case FrameKind::Input:
            if (hasCustomBevel) {
                DrawCustomBevelFrame(canvas, bevelRect, p.border, theme.bevel, p.borderWidth, /*sunken=*/true, /*etched=*/false);
            } else {
                DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/true, thinBevel);
            }
            if ((p.focused || p.hasStatusAccent) && !p.disabled && bevelPx.Width() > step * 6 && bevelPx.Height() > step * 6) {
                const keel::i32 ringInsetPx = hasCustomBevel
                    ? keel::max(step * 2, pg.StrokePx(p.borderWidth))
                    : (thinBevel ? step : (step * 2));
                if (bevelPx.Width() > ringInsetPx * 2 + step * 2 && bevelPx.Height() > ringInsetPx * 2 + step * 2) {
                    canvas.DrawRoundRect(
                        pg.PxRectToLogical(
                            bevelPx.x0 + ringInsetPx,
                            bevelPx.y0 + ringInsetPx,
                            bevelPx.x1 - ringInsetPx,
                            bevelPx.y1 - ringInsetPx
                        ),
                        0.0f, Color::Transparent(), (p.accent.a > 0u) ? p.accent : theme.palette.focusRing, stepDp
                    );
                }
            }
            break;

        case FrameKind::Button:
        case FrameKind::DropdownButton:
            if (hasCustomBevel) {
                DrawCustomBevelFrame(
                    canvas, bevelRect, p.border, theme.bevel, p.borderWidth,
                    /*sunken=*/(!p.disabled && (p.pressed || p.active)),
                    /*etched=*/false
                );
            } else if (effBg.a > 0u) {
                DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/(!p.disabled && (p.pressed || p.active)), thinBevel);
            }
            if (p.focused && !p.disabled && bevelPx.Width() > step * 8 && bevelPx.Height() > step * 8) {
                const keel::i32 focusInsetPx = hasCustomBevel
                    ? keel::max(step * 3, pg.StrokePx(p.borderWidth) + step)
                    : (step * 3);
                if (bevelPx.Width() > focusInsetPx * 2 + step * 2 && bevelPx.Height() > focusInsetPx * 2 + step * 2) {
                    canvas.DrawRoundRect(
                        pg.PxRectToLogical(
                            bevelPx.x0 + focusInsetPx,
                            bevelPx.y0 + focusInsetPx,
                            bevelPx.x1 - focusInsetPx,
                            bevelPx.y1 - focusInsetPx
                        ),
                        0.0f, Color::Transparent(), theme.palette.focusRing, stepDp
                    );
                }
            }
            break;

        case FrameKind::ToolbarButton:
            if (!p.disabled && (p.pressed || p.active)) {
                DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/true, /*thin=*/true);
            } else if (!p.disabled && p.hovered) {
                DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/false, /*thin=*/true);
            }
            if (p.focused && !p.disabled && bevelPx.Width() > step * 6 && bevelPx.Height() > step * 6) {
                canvas.DrawRoundRect(
                    pg.PxRectToLogical(
                        bevelPx.x0 + step * 2,
                        bevelPx.y0 + step * 2,
                        bevelPx.x1 - step * 2,
                        bevelPx.y1 - step * 2
                    ),
                    0.0f, Color::Transparent(), theme.palette.focusRing, stepDp
                );
            }
            break;

        case FrameKind::Badge:
            DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/true, /*thin=*/true);
            break;

        case FrameKind::Keycap:
            DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/(!p.disabled && p.pressed), /*thin=*/true);
            break;
    }
}

ChromeMetrics DefaultStylePainter::GetChromeMetrics(const UiTheme& theme) const noexcept {
    ChromeMetrics m{};
    m.buttonPressOffset = theme.chrome.buttonPressOffset;
    m.tabGapOverride = theme.chrome.tabGapOverride;
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        m.frameBevelInset = 2.0f;
        m.sliderTrackMinHeight = 6.0f;
        m.recessedRegions = true;
        m.csdWindowFrame = true;
        m.recessedStatusCells = true;
        m.fieldHoverSurfaceFill = false;
    } else if (theme.chrome.frame == FrameTreatment::BoxLine) {
        m.sliderTrackMinHeight = 6.0f;
        m.csdWindowFrame = true;
        m.fieldHoverSurfaceFill = false;
    }
    if (theme.chrome.progressFill == ProgressFillStyle::Segmented) {
        m.progressBarMinHeight = 14.0f;
        m.progressBarHeightBonus = 4.0f;
    } else if (theme.chrome.progressFill == ProgressFillStyle::Blocks) {
        m.progressBarMinHeight = 10.0f;
    }
    m.badgeShape = theme.chrome.badgeShape;
    m.solidSelectionHighlight = (theme.chrome.selection == SelectionHighlightStyle::SolidAccent);
    m.suppressFocusRing = (theme.chrome.focus == FocusStyle::ColorOnly);
    return m;
}

HeaderBarChromeMetrics DefaultStylePainter::GetHeaderBarMetrics(
    const UiTheme& theme,
    bool focused
) const noexcept {
    const auto& pal = theme.palette;
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        return detail::terminal::GetHeaderBarMetrics(theme, focused);
    }
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const Color captionBase = focused ? pal.accent : pal.border;
        const Color preferredInk = focused ? pal.accentText : pal.surfaceHover;
        const Color titleInk = theme.EnsureReadableInk(preferredInk, captionBase);
        return HeaderBarChromeMetrics{
            .titleColor = titleInk,
            .subtitleColor = titleInk.WithAlphaF(0.82f),
            .defaultHeightDelta = -6.0f,
            .controlBtnWidth = 20.0f,
            .controlBtnHeight = 18.0f,
            .controlGap = 0.0f,
            .closeExtraGap = 2.0f,
            .leftEdgePadding = 3.0f,
            .rightEdgePadding = 2.0f,
            .bottomMargin = 2.0f,
            .accentCaption = true
        };
    }

    return HeaderBarChromeMetrics{
        .titleColor = focused ? pal.textPrimary : pal.textSecondary,
        .subtitleColor = focused ? pal.textSecondary : pal.textMuted,
        .defaultHeightDelta = 0.0f,
        .controlBtnWidth = 38.0f,
        .controlBtnHeight = 0.0f,
        .controlGap = 6.0f,
        .closeExtraGap = 0.0f,
        .leftEdgePadding = 8.0f,
        .rightEdgePadding = 4.0f,
        .bottomMargin = 0.0f,
        .accentCaption = false
    };
}

void DefaultStylePainter::DrawHeaderBar(
    ICanvas& canvas,
    const UiTheme& theme,
    const HeaderBarPaintParams& p
) const {
    if (p.rect.w <= 0.5f || p.rect.h <= 0.5f) return;
    const auto& pal = theme.palette;

    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawHeaderBar(canvas, theme, p);
        return;
    }
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const PixelGrid::SnappedPxRect sp = pg.SnapRectPx(p.rect);
        const Rect sr = pg.PxRectToLogical(sp);
        const keel::i32 step = pg.UnitStepPx();
        // Authentic Win98 caption bar: flush with the outer window frame's inner face rim on left/top/right,
        // with a clean 2-step 3D-face gap underneath instead of an etched horizontal divider groove.
        canvas.DrawRect(sr, pal.surface);

        const keel::i32 overlapPx = (p.topFrameOverlap > 0.0f)
            ? keel::max(0, pg.SnapYToPx(p.rect.y + p.topFrameOverlap) - sp.y0)
            : 0;
        const keel::i32 visY0 = sp.y0 + keel::min(overlapPx, keel::max(0, sp.Height() - step * 6));
        const keel::i32 bottomGapPx =
            (p.drawBottomBorder && p.borderWidth > 0.0f && p.borderColor.a > 0u && sp.Height() > step * 8)
                ? (step * 2)
                : 0;
        const Rect bar = pg.PxRectToLogical(
            sp.x0,
            visY0,
            keel::max(sp.x0 + step, sp.x1),
            keel::max(visY0 + step, sp.y1 - bottomGapPx)
        );
        if (p.explicitBg && p.bg.a > 0u) {
            canvas.DrawRect(bar, p.bg);
        } else {
            const Color startCol = p.focused ? pal.accent : pal.border;
            keel::f32 ah = 0.0f;
            keel::f32 as = 0.0f;
            keel::f32 al = 0.0f;
            pal.accent.ToHsl(ah, as, al);
            const keel::f32 accentDeltaL = (al > 0.55f) ? -0.14f : 0.19f;
            const Color endCol = p.focused
                ? pal.accent.ShiftHue(-36.0f, -0.14f, accentDeltaL)
                : pal.border.ShiftLightness(theme.mode == ThemeMode::Dark ? 0.14f : 0.22f);
            const Gradient grad = Gradient::LinearPoints(startCol, endCol, Vec2{0.0f, 0.5f}, Vec2{1.0f, 0.5f});
            canvas.DrawGradientRoundRect(bar, 0.0f, grad, Color::Transparent(), 0.0f);
        }
        return;
    }

    if (p.topRadius > 0.5f) {
        const keel::f32 tr = keel::min(p.topRadius, p.rect.h * 0.5f);
        canvas.PushClip(Rect(p.rect.x, p.rect.y, p.rect.w, tr));
        canvas.DrawRoundRect(p.rect, tr, p.bg);
        canvas.PopClip();
        if (p.rect.h > tr) {
            canvas.DrawRect(Rect(p.rect.x, p.rect.y + tr, p.rect.w, p.rect.h - tr), p.bg);
        }
    } else {
        DrawSurfaceBg(canvas, theme, SurfacePaintParams{
            .rect = p.rect,
            .role = SurfaceRole::Flat,
            .bg = p.bg
        });
    }

    if (p.drawBottomBorder && p.borderWidth > 0.0f && p.borderColor.a > 0u) {
        const keel::f32 y = p.rect.Bottom() - p.borderWidth * 0.5f;
        DrawDivider(canvas, theme, Vec2(p.rect.x, y), Vec2(p.rect.Right(), y), p.borderColor, p.borderWidth);
    }
}

void DefaultStylePainter::DrawWindowControlButton(
    ICanvas& canvas,
    const UiTheme& theme,
    const WindowControlPaintParams& p
) const {
    const Rect& r = p.rect;
    if (r.w <= 1.0f || r.h <= 1.0f) return;
    const auto& pal = theme.palette;

    if (p.macStyle) {
        const keel::f32 d = keel::min(12.0f, keel::min(r.w, r.h) - 4.0f);
        const Rect dot(r.Center().x - d * 0.5f, r.Center().y - d * 0.5f, d, d);
        UiVariant var = UiVariant::Danger;
        if (p.kind == WindowControlKind::Minimize) var = UiVariant::Warning;
        else if (p.kind == WindowControlKind::Maximize) var = UiVariant::Success;

        const Color semantic = theme.GetSemanticAccent(var);
        const Color fill = p.disabled
            ? pal.surfaceHover
            : (p.focused || p.hovered || p.pressed
                ? (p.pressed ? semantic.WithAlphaF(0.80f) : semantic)
                : pal.border);
        canvas.DrawRoundRect(dot, d * 0.5f, fill, pal.borderSubtle.WithAlphaF(0.5f), 0.75f);

        if ((p.hovered || p.pressed) && !p.disabled) {
            const keel::f32 g = d * 0.48f;
            const Rect gr(dot.Center().x - g * 0.5f, dot.Center().y - g * 0.5f, g, g);
            const Color ink = theme.EnsureReadableInk(pal.background, fill);
            if (p.kind == WindowControlKind::Minimize) DrawWinCtrlMinimizeGlyph(canvas, gr, ink, false);
            else if (p.kind == WindowControlKind::Maximize) DrawWinCtrlMaximizeGlyph(canvas, gr, ink, false);
            else DrawWinCtrlCloseGlyph(canvas, gr, ink, false);
        }
        return;
    }

    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawWindowControlButton(canvas, theme, p);
        return;
    }
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const Rect sr = PixelGrid::From(canvas).SnapRect(r);
        const Color face = p.disabled
            ? pal.surface
            : (p.pressed ? pal.surfaceActive : (p.hovered ? pal.surfaceHover : pal.surface));
        canvas.DrawRect(sr, face);
        DrawBevelFrame(canvas, sr, theme.bevel, /*sunken=*/p.pressed && !p.disabled, /*thin=*/false);

        const Color fg = p.disabled ? pal.textDisabled : pal.textPrimary;
        const keel::f32 shift = GetButtonContentOffset(theme, p.pressed, false, p.disabled);
        const keel::f32 gw = keel::min(9.0f, keel::max(6.0f, sr.w - 8.0f));
        const keel::f32 gh = keel::min(8.0f, keel::max(6.0f, sr.h - 8.0f));
        const Rect gr(sr.Center().x - gw * 0.5f + shift, sr.Center().y - gh * 0.5f + shift, gw, gh);
        auto drawGlyph = [&](Rect box, Color col) {
            switch (p.kind) {
                case WindowControlKind::Minimize:
                    DrawWinCtrlMinimizeGlyph(canvas, box, col, true);
                    break;
                case WindowControlKind::Maximize:
                    if (p.maximized) {
                        DrawWinCtrlRestoreGlyph(canvas, box, col, true);
                    } else {
                        DrawWinCtrlMaximizeGlyph(canvas, box, col, true);
                    }
                    break;
                case WindowControlKind::Close:
                    DrawWinCtrlCloseGlyph(canvas, box, col, true);
                    break;
                case WindowControlKind::PopOut:
                    DrawWinCtrlPopOutGlyph(canvas, box, col, true);
                    break;
                case WindowControlKind::Redock:
                    DrawWinCtrlRedockGlyph(canvas, box, col, true);
                    break;
                case WindowControlKind::Custom:
                    if (p.icon.IsValid()) {
                        const keel::f32 icSz = keel::min(11.0f, keel::max(8.0f, keel::min(sr.w, sr.h) - 6.0f));
                        const Rect icR(sr.Center().x - icSz * 0.5f + (box.x - gr.x), sr.Center().y - icSz * 0.5f + (box.y - gr.y), icSz, icSz);
                        p.icon.Draw(canvas, icR, col);
                    }
                    break;
            }
        };
        if (p.disabled) {
            const keel::f32 stepDp = PixelGrid::From(canvas).UnitStepDp();
            drawGlyph(Rect(gr.x + stepDp, gr.y + stepDp, gr.w, gr.h), theme.bevel.highlightOuter);
        }
        drawGlyph(gr, fg);
        return;
    }

    // Modern / Fluent / Luminous / Glass / Brutalist caption buttons
    Color bg = Color::Transparent();
    Color fg = p.disabled
        ? pal.textDisabled
        : (p.focused ? pal.textSecondary : pal.textMuted);

    if (!p.disabled) {
        if (p.kind == WindowControlKind::Close) {
            if (p.hovered || p.pressed) {
                const Color dangerBg = theme.GetSemanticAccent(UiVariant::Danger);
                bg = p.pressed ? dangerBg.WithAlphaF(0.85f) : dangerBg;
                fg = theme.EnsureReadableInk(pal.accentText, dangerBg);
            }
        } else {
            if (p.pressed) {
                bg = pal.surfaceActive;
                fg = pal.textPrimary;
            } else if (p.hovered) {
                bg = pal.surfaceHover;
                fg = pal.textPrimary;
            }
        }
    }

    if (bg.a > 0u || (!p.disabled && (p.hovered || p.pressed))) {
        DrawFrame(canvas, theme, FrameKind::ToolbarButton, FramePaintParams{
            .rect = r,
            .radius = keel::min(4.0f, theme.GetRadius(UiSize::Sm)),
            .bg = bg,
            .hovered = p.hovered,
            .pressed = p.pressed,
            .disabled = p.disabled,
            .accent = (p.kind == WindowControlKind::Close) ? theme.GetSemanticAccent(UiVariant::Danger) : pal.accent
        });
    }

    const keel::f32 glyphSz = 10.0f;
    const Rect gr(r.Center().x - glyphSz * 0.5f, r.Center().y - glyphSz * 0.5f, glyphSz, glyphSz);
    switch (p.kind) {
        case WindowControlKind::Minimize:
            DrawWinCtrlMinimizeGlyph(canvas, gr, fg, false);
            break;
        case WindowControlKind::Maximize:
            if (p.maximized) {
                DrawWinCtrlRestoreGlyph(canvas, gr, fg, false);
            } else {
                DrawWinCtrlMaximizeGlyph(canvas, gr, fg, false);
            }
            break;
        case WindowControlKind::Close:
            DrawWinCtrlCloseGlyph(canvas, gr, fg, false);
            break;
        case WindowControlKind::PopOut:
            DrawWinCtrlPopOutGlyph(canvas, gr, fg, false);
            break;
        case WindowControlKind::Redock:
            DrawWinCtrlRedockGlyph(canvas, gr, fg, false);
            break;
        case WindowControlKind::Custom:
            if (p.icon.IsValid()) {
                const keel::f32 icSz = 12.0f;
                p.icon.Draw(canvas, Rect(r.Center().x - icSz * 0.5f, r.Center().y - icSz * 0.5f, icSz, icSz), fg);
            }
            break;
    }
}

void DefaultStylePainter::DrawResizeGrip(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect rect
) const {
    if (rect.w <= 2.0f || rect.h <= 2.0f) return;
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        DrawBevelResizeGrip(canvas, rect, theme.bevel);
        return;
    }
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        return;
    }
    const keel::f32 rx = rect.Right() - 2.0f;
    const keel::f32 ry = rect.Bottom() - 2.0f;
    const Color gripCol = theme.palette.textMuted.WithAlphaF(0.45f);
    canvas.DrawLine(Vec2(rx - 7.0f, ry), Vec2(rx, ry - 7.0f), gripCol, 1.25f);
    canvas.DrawLine(Vec2(rx - 3.5f, ry), Vec2(rx, ry - 3.5f), gripCol, 1.25f);
}

const IStylePainter& GetDefaultStylePainter() noexcept {
    static const DefaultStylePainter kDefaultPainter{};
    return kDefaultPainter;
}

} // namespace guikit
