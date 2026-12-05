#include "style_painter_common.hpp"
#include "style_painter_terminal.hpp"

#include "guikit/graphics/icon.hpp"

// Field triggers, dropdown surfaces, dividers, badges, toggles, sliders, and progress bars for `DefaultStylePainter`.

namespace guikit {

using detail::painter::DrawShadowForRect;
using detail::painter::EstimateColorChroma;
using detail::painter::ResolveContrastInk;

keel::f32 DefaultStylePainter::DrawFieldButton(
    ICanvas& canvas,
    const UiTheme& theme,
    const FieldButtonPaintParams& p
) const {
    const auto& pal = theme.palette;
    const bool roundedOverride = p.explicitRadius && (p.cornerRadius > 0.01f);
    if (theme.chrome.fieldButton == FieldButtonStyle::Glyph) {
        return detail::terminal::DrawFieldButton(canvas, theme, p);
    }
    const bool useRaised = (theme.chrome.fieldButton == FieldButtonStyle::Raised3D) && !roundedOverride;
    const bool useFramed = (theme.chrome.fieldButton == FieldButtonStyle::Framed);

    if (useRaised || useFramed) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const PixelGrid::SnappedPxRect fp = pg.SnapRectPx(p.fieldRect);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 insetPx = useRaised ? (step * 2) : step;
        const keel::i32 availHPx = keel::max(step * 4, fp.Height() - insetPx * 2);
        const keel::f32 rawBtnW = keel::max(18.0f, keel::min(pg.PxToDp(availHPx), p.paddingX + p.iconSize + 4.0f));
        const keel::i32 btnWPx = keel::max(step * 4, pg.StrokePx(rawBtnW));
        const keel::i32 bx1 = fp.x1 - insetPx;
        const keel::i32 bx0 = keel::max(fp.x0 + insetPx, bx1 - btnWPx);
        const Rect dropBtnRect = pg.PxRectToLogical(bx0, fp.y0 + insetPx, bx1, fp.y0 + insetPx + availHPx);
        const Color btnBg = p.disabled
            ? pal.surface.WithAlphaF(theme.disabledOpacity)
            : ((p.pressed || p.active) ? pal.surfaceActive : (p.hovered ? pal.surfaceHover : pal.surface));
        DrawFrame(canvas, theme, FrameKind::DropdownButton, FramePaintParams{
            .rect = dropBtnRect,
            .radius = useRaised ? 0.0f : keel::max(0.0f, p.cornerRadius - 1.0f),
            .explicitRadius = p.explicitRadius,
            .bg = btnBg,
            .border = useFramed ? pal.border : Color::Transparent(),
            .borderWidth = useFramed ? 1.0f : 0.0f,
            .hovered = p.hovered,
            .pressed = p.pressed,
            .active = p.active,
            .disabled = p.disabled,
            .accent = pal.accent
        });
        const keel::f32 shift = GetButtonContentOffset(theme, p.pressed, p.active, p.disabled);
        const Rect iconRect(
            dropBtnRect.x + (dropBtnRect.w - p.iconSize) * 0.5f + shift,
            dropBtnRect.y + (dropBtnRect.h - p.iconSize) * 0.5f + shift,
            p.iconSize,
            p.iconSize
        );
        const Color iconCol = p.disabled ? pal.textDisabled : ResolveContrastInk(btnBg, pal.textPrimary, theme.bevel);
        if (p.icon.IsValid()) {
            p.icon.Draw(canvas, iconRect, iconCol);
        }
        return dropBtnRect.x - 4.0f;
    }

    const keel::f32 iconX = p.fieldRect.x + p.fieldRect.w - p.paddingX - p.iconSize;
    if (p.showHoverPill && p.hovered && !p.disabled) {
        const keel::f32 btnSize = p.iconSize + 4.0f;
        const Rect chevBtnRect(iconX - 2.0f, p.fieldRect.y + (p.fieldRect.h - btnSize) * 0.5f, btnSize, btnSize);
        canvas.DrawRoundRect(chevBtnRect, keel::min(4.0f, p.cornerRadius), pal.surfaceHover, Color::Transparent(), 0.0f);
    }
    const Rect iconRect(iconX, p.fieldRect.y + (p.fieldRect.h - p.iconSize) * 0.5f, p.iconSize, p.iconSize);
    if (p.icon.IsValid()) {
        p.icon.Draw(canvas, iconRect, p.fallbackIconColor);
    }
    return iconX - 6.0f;
}

void DefaultStylePainter::DrawDropdownSurface(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect popupRect,
    keel::f32 cornerRadius
) const {
    if (popupRect.w <= 0.0f || popupRect.h <= 0.0f) return;
    const auto& pal = theme.palette;
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const Rect sr = pg.SnapRect(popupRect);
        DrawShadowForRect(canvas, theme, sr, 0.0f, Elevation::Md, 1.0f);
        canvas.DrawRoundRect(sr, 0.0f, pal.inputBackground, theme.bevel.shadowOuter, pg.UnitStepDp());
        return;
    }
    DrawSurface(canvas, theme, SurfacePaintParams{
        .rect = popupRect,
        .role = SurfaceRole::Popup,
        .radius = cornerRadius,
        .bg = pal.surfaceElevated,
        .border = pal.border,
        .borderWidth = 1.0f,
        .elevation = Elevation::Md
    });
}

void DefaultStylePainter::DrawSliderTick(
    ICanvas& canvas,
    const UiTheme& theme,
    const SliderTickPaintParams& p
) const {
    const SliderTickStyle tickStyle = theme.sliderStyle.tickStyle;
    if (tickStyle == SliderTickStyle::Line) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 lenPx = step * 3;
        const Color tickCol = p.disabled ? theme.palette.textDisabled : theme.palette.border;
        const keel::f32 tickOffset = keel::round(keel::max(6.0f, p.thumbSize * 0.75f));
        if (p.vertical) {
            const keel::i32 tx = pg.SnapXToPx(p.crossCoord + tickOffset);
            const keel::i32 ty = pg.SnapYToPx(p.center.y);
            canvas.DrawRect(pg.PxRectToLogical(tx, ty, tx + lenPx, ty + step), tickCol);
        } else {
            const keel::i32 tx = pg.SnapXToPx(p.center.x);
            const keel::i32 ty = pg.SnapYToPx(p.crossCoord + tickOffset);
            canvas.DrawRect(pg.PxRectToLogical(tx, ty, tx + step, ty + lenPx), tickCol);
        }
        return;
    }
    if (tickStyle == SliderTickStyle::Notch) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const keel::i32 notchPx = pg.StrokePx(1.5f);
        const keel::f32 notchDp = pg.PxToDp(notchPx);
        const keel::f32 span = keel::max(p.tickSize + 4.0f, 8.0f);
        const keel::f32 halfSpan = span * 0.5f;
        const Color notchCol = p.disabled ? p.color.WithAlphaF(theme.disabledOpacity) : p.color;
        if (p.vertical) {
            const keel::f32 y = pg.SnapLineCenterY(p.center.y, notchPx);
            canvas.DrawLine(Vec2(p.crossCoord - halfSpan, y), Vec2(p.crossCoord + halfSpan, y), notchCol, notchDp);
        } else {
            const keel::f32 x = pg.SnapLineCenterX(p.center.x, notchPx);
            canvas.DrawLine(Vec2(x, p.crossCoord - halfSpan), Vec2(x, p.crossCoord + halfSpan), notchCol, notchDp);
        }
        return;
    }
    const keel::f32 tickR = p.tickSize * 0.5f;
    canvas.DrawRoundRect(
        Rect(p.center.x - tickR, p.center.y - tickR, p.tickSize, p.tickSize),
        tickR,
        p.color
    );
}

void DefaultStylePainter::DrawDivider(
    ICanvas& canvas,
    const UiTheme& theme,
    Vec2 p0,
    Vec2 p1,
    Color fallbackColor,
    keel::f32 thickness
) const {
    const bool isHoriz = keel::abs(p1.x - p0.x) >= keel::abs(p1.y - p0.y);
    if (theme.chrome.divider == DividerStyle::Etched3D) {
        if (isHoriz) {
            DrawBevelDividerH(canvas, keel::min(p0.x, p1.x), keel::max(p0.x, p1.x), p0.y, theme.bevel);
        } else {
            DrawBevelDividerV(canvas, p0.x, keel::min(p0.y, p1.y), keel::max(p0.y, p1.y), theme.bevel);
        }
        return;
    }
    if (fallbackColor.a == 0u || thickness <= 0.0f) return;
    const keel::f32 effThick = (theme.chrome.divider == DividerStyle::Bold) ? keel::max(thickness, 2.0f) : thickness;
    PixelGrid::From(canvas).DrawAlignedLine(canvas, p0, p1, fallbackColor, effThick);
}

void DefaultStylePainter::DrawControlText(
    ICanvas& canvas,
    const UiTheme& theme,
    keel::StringRef text,
    Rect rect,
    keel::f32 fontSize,
    Color color,
    bool disabled,
    keel::f32 alignX,
    keel::f32 alignY
) const {
    if (disabled && theme.chrome.disabledText == DisabledTextStyle::Embossed3D) {
        const Rect shadowR(rect.x + 1.0f, rect.y + 1.0f, rect.w, rect.h);
        const Color hiCol = (theme.mode == ThemeMode::Dark)
            ? theme.bevel.highlightOuter.WithAlphaF(0.32f)
            : theme.bevel.highlightOuter;
        const Color fgCol = (theme.mode == ThemeMode::Dark)
            ? theme.palette.textDisabled
            : theme.bevel.shadowInner;
        canvas.DrawDefaultTextBox(text, shadowR, fontSize, hiCol, alignX, alignY);
        canvas.DrawDefaultTextBox(text, rect, fontSize, fgCol, alignX, alignY);
        return;
    }
    canvas.DrawDefaultTextBox(text, rect, fontSize, color, alignX, alignY);
}

void DefaultStylePainter::DrawSliderTrack(
    ICanvas& canvas,
    const UiTheme& theme,
    const SliderTrackPaintParams& p
) const {
    const auto& pal = theme.palette;
    const bool isBevel = (theme.chrome.frame == FrameTreatment::Bevel3D);
    const bool isBrutal = (theme.chrome.frame == FrameTreatment::HardShadow);
    const bool sharp = isBevel || (theme.sliderStyle.trackCaps == SliderTrackCaps::Square);
    const keel::f32 trackR = sharp ? 0.0f : ((p.vertical ? p.trackRect.w : p.trackRect.h) * 0.5f);
    const bool drawFill = p.hasFill && (theme.sliderStyle.trackStyle == SliderTrackStyle::Filled || p.explicitColor);
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawSliderTrack(canvas, theme, p, drawFill);
        return;
    }

    if (isBevel) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const PixelGrid::SnappedPxRect tr = pg.SnapRectPx(p.trackRect);
        const keel::i32 step = pg.UnitStepPx();
        const Rect snappedTrack = pg.PxRectToLogical(tr);

        const Color grooveBg = (Color::ContrastRatio(pal.background, pal.surface) >= 1.08f)
            ? pal.background
            : pal.controlTrack;
        canvas.DrawRect(snappedTrack, grooveBg);
        DrawBevelFrame(canvas, snappedTrack, theme.bevel, /*sunken=*/true, /*thin=*/false);

        if (drawFill) {
            const keel::i32 wPx = tr.Width();
            const keel::i32 hPx = tr.Height();
            const keel::i32 insetPx = (wPx >= step * 5 && hPx >= step * 5)
                ? (step * 2)
                : ((wPx >= step * 3 && hPx >= step * 3) ? step : 0);
            const keel::i32 innerX0 = tr.x0 + insetPx;
            const keel::i32 innerY0 = tr.y0 + insetPx;
            const keel::i32 innerX1 = tr.x1 - insetPx;
            const keel::i32 innerY1 = tr.y1 - insetPx;

            if (innerX1 > innerX0 && innerY1 > innerY0) {
                const PixelGrid::SnappedPxRect fr = pg.SnapRectPx(p.fillRect);
                const keel::i32 fx0 = p.vertical ? innerX0 : keel::max(innerX0, fr.x0);
                const keel::i32 fx1 = p.vertical ? innerX1 : keel::min(innerX1, fr.x1);
                const keel::i32 fy0 = p.vertical ? keel::max(innerY0, fr.y0) : innerY0;
                const keel::i32 fy1 = p.vertical ? keel::min(innerY1, fr.y1) : innerY1;
                if (fx1 > fx0 && fy1 > fy0) {
                    canvas.DrawRect(pg.PxRectToLogical(fx0, fy0, fx1, fy1), p.fillColor);
                }
            }
        }
        return;
    }

    if (isBrutal) {
        const keel::f32 bw = keel::max(1.5f, 1.5f * keel::max(theme.borderScale, 0.5f));
        const Color bdr = (Color::ContrastRatio(p.trackBorder, p.trackBg) >= 1.25f)
            ? p.trackBorder
            : pal.borderHover;
        canvas.DrawRoundRect(p.trackRect, trackR, p.trackBg, bdr, bw);
    } else {
        canvas.DrawRoundRect(p.trackRect, trackR, p.trackBg, p.trackBorder, 1.0f);
    }

    if (drawFill) {
        if (theme.fillStyle == FillStyle::Gradient) {
            const Gradient fillGrad = theme.DeriveAccentGradient(p.fillColor, p.vertical ? 0.0f : 90.0f);
            canvas.DrawGradientRoundRect(p.fillRect, trackR, fillGrad);
        } else if (sharp) {
            canvas.DrawRect(p.fillRect, p.fillColor);
        } else {
            canvas.DrawRoundRect(p.fillRect, trackR, p.fillColor);
        }
    }
}

void DefaultStylePainter::DrawSliderThumb(
    ICanvas& canvas,
    const UiTheme& theme,
    const SliderThumbPaintParams& p
) const {
    const auto& pal = theme.palette;
    const Color accent = (p.accent.a > 0u) ? p.accent : pal.accent;
    const SliderThumbShape shape = theme.sliderStyle.thumbShape;

    // 0. Text-mode solid block cell (BoxLine chrome with the default Square thumb)
    if (theme.chrome.frame == FrameTreatment::BoxLine && shape == SliderThumbShape::Square) {
        detail::terminal::DrawSliderThumb(canvas, theme, p);
        return;
    }

    // 1. Classic 3D vector pentagonal pointer
    if (shape == SliderThumbShape::Pointer3D) {
        const Color thumbBg = p.disabled ? pal.surface.WithAlphaF(theme.disabledOpacity) :
                              p.active   ? pal.surfaceActive.WithAlpha(255u) :
                              p.hovered  ? pal.surfaceHover.WithAlpha(255u) : pal.surface;
        DrawBevelSliderThumb(canvas, p.center, p.thumbSize, p.vertical, thumbBg, theme.bevel, pal.focusRing, p.focused && !p.disabled);
        return;
    }

    // 2. Fluent concentric ring (outer elevated shell + responsive inner accent core)
    if (shape == SliderThumbShape::Ring) {
        const keel::f32 halfThumb = p.thumbSize * 0.5f;
        const Rect outerRect(p.center.x - halfThumb, p.center.y - halfThumb, p.thumbSize, p.thumbSize);
        if (!p.disabled && theme.shadowsEnabled) {
            DrawShadowForRect(canvas, theme, outerRect, halfThumb, Elevation::Sm, 0.55f);
        }
        const Color outerBg = p.disabled ? pal.surface.WithAlphaF(theme.disabledOpacity) : pal.surfaceElevated;
        const Color outerBdr = p.disabled ? pal.border.WithAlphaF(theme.disabledOpacity) :
                               p.focused  ? pal.focusRing :
                               (p.hovered || p.active) ? pal.borderHover : pal.border;
        const keel::f32 outerBw = p.focused ? 2.0f : 1.0f;
        canvas.DrawRoundRect(outerRect, halfThumb, outerBg, outerBdr, outerBw);

        const keel::f32 coreRatio = p.active ? 0.42f : (p.hovered ? 0.64f : 0.52f);
        const keel::f32 coreDiam = keel::max(4.0f, p.thumbSize * coreRatio);
        const keel::f32 coreHalf = coreDiam * 0.5f;
        const Color coreCol = p.disabled ? pal.textDisabled : accent;
        canvas.DrawRoundRect(
            Rect(p.center.x - coreHalf, p.center.y - coreHalf, coreDiam, coreDiam),
            coreHalf, coreCol, Color::Transparent(), 0.0f
        );
        return;
    }

    // 3. Cross-axis fader bar with tactile center indicator notch (DAW / SCADA / CAD)
    if (shape == SliderThumbShape::Bar) {
        const keel::f32 thick = keel::round(keel::max(7.0f, p.thumbSize * 0.58f));
        const keel::f32 span  = keel::round(keel::max(12.0f, p.thumbSize * 1.15f));
        const keel::f32 w = p.vertical ? span : thick;
        const keel::f32 h = p.vertical ? thick : span;
        const Rect barRect(p.center.x - w * 0.5f, p.center.y - h * 0.5f, w, h);

        const bool isBevel = (theme.chrome.frame == FrameTreatment::Bevel3D);
        const bool isBrutal = (theme.chrome.frame == FrameTreatment::HardShadow);
        const bool sharp = isBevel || isBrutal || (p.cornerRadius <= 0.01f);
        const keel::f32 rad = sharp ? 0.0f : keel::min(p.cornerRadius, 2.5f);

        if (isBrutal && !p.disabled && !p.active) {
            const keel::f32 off = p.hovered ? 1.0f : 2.0f;
            const ShadowStyle sh = theme.GetShadow(Elevation::Sm);
            if (sh.color.a > 0u) {
                canvas.DrawRect(Rect(barRect.x + off, barRect.y + off, barRect.w, barRect.h), sh.color);
            }
        }

        const Color barBg = p.disabled ? pal.surface.WithAlphaF(theme.disabledOpacity) :
                            p.active   ? pal.surfaceActive.WithAlpha(255u) :
                            p.hovered  ? pal.surfaceHover.WithAlpha(255u) : pal.surfaceElevated;
        if (isBevel) {
            canvas.DrawRect(barRect, barBg);
            DrawBevelFrame(canvas, barRect, theme.bevel, /*sunken=*/false, /*thin=*/true);
            if (p.focused && !p.disabled) {
                canvas.DrawRoundRect(barRect, 0.0f, Color::Transparent(), pal.focusRing, 1.0f);
            }
        } else {
            const Color barBdr = p.disabled ? pal.border.WithAlphaF(theme.disabledOpacity) :
                                 p.focused  ? pal.focusRing :
                                 (p.active || p.hovered) ? accent :
                                 (isBrutal ? Color::BestTextColor(barBg, pal.textPrimary, pal.background) : pal.borderHover);
            const keel::f32 bw = isBrutal
                ? keel::max(1.5f, 1.5f * keel::max(theme.borderScale, 0.5f))
                : ((p.focused || p.active) ? 1.5f : 1.0f);
            canvas.DrawRoundRect(barRect, rad, barBg, barBdr, bw);
        }

        // Signature center indicator notch perpendicular to travel axis
        const Color notchCol = p.disabled ? pal.textDisabled : accent;
        if (p.vertical) {
            const keel::f32 notchW = keel::max(4.0f, w * 0.52f);
            canvas.DrawRect(Rect(p.center.x - notchW * 0.5f, p.center.y - 0.75f, notchW, 1.5f), notchCol);
        } else {
            const keel::f32 notchH = keel::max(4.0f, h * 0.52f);
            canvas.DrawRect(Rect(p.center.x - 0.75f, p.center.y - notchH * 0.5f, 1.5f, notchH), notchCol);
        }
        return;
    }

    // 4. Circle (Modern) & Square (Brutalist or zero-radius)
    const keel::f32 halfThumb = p.thumbSize * 0.5f;
    const Rect thumbRect(p.center.x - halfThumb, p.center.y - halfThumb, p.thumbSize, p.thumbSize);
    const bool isBrutal = (theme.chrome.frame == FrameTreatment::HardShadow);
    const bool sharp = (shape == SliderThumbShape::Square) || isBrutal || (p.cornerRadius <= 0.01f);

    if (isBrutal && !p.disabled && !p.active) {
        const keel::f32 off = p.hovered ? 1.0f : 2.0f;
        const ShadowStyle sh = theme.GetShadow(Elevation::Sm);
        if (sh.color.a > 0u) {
            canvas.DrawRect(Rect(thumbRect.x + off, thumbRect.y + off, thumbRect.w, thumbRect.h), sh.color);
        }
    }

    const Color thumbBg = p.disabled ? pal.surface.WithAlphaF(theme.disabledOpacity) :
                          p.active   ? accent : pal.surface;
    const Color thumbBorder = p.disabled ? pal.border.WithAlphaF(theme.disabledOpacity) :
                              p.focused  ? pal.focusRing :
                              (p.active || p.hovered) ? accent :
                              (isBrutal ? Color::BestTextColor(thumbBg, pal.textPrimary, pal.background) : pal.borderHover);
    const keel::f32 thumbBorderW = isBrutal
        ? (keel::max(1.5f, 1.5f * keel::max(theme.borderScale, 0.5f)) + ((p.active || p.focused) ? 0.5f : 0.0f))
        : ((p.active || p.hovered || p.focused) ? 2.5f : 2.0f);

    if (theme.chrome.frame == FrameTreatment::Glass && !sharp) {
        const bool isDark = (theme.mode == ThemeMode::Dark);
        if (!p.disabled && theme.shadowsEnabled) {
            DrawShadowForRect(canvas, theme, thumbRect, halfThumb, Elevation::Sm, 0.45f);
        }
        GlassParams gp{};
        gp.tint = thumbBg.WithAlphaF(p.disabled ? theme.disabledOpacity : (p.active ? 0.55f : (isDark ? 0.34f : 0.52f)));
        gp.blurRadius = 6.0f;
        gp.frost = 0.25f;
        gp.refraction = p.disabled ? 0.15f : 0.58f;
        gp.dispersion = p.disabled ? 0.05f : 0.28f;
        gp.rimLight = p.disabled ? 0.25f : 0.78f;
        gp.saturation = 1.30f;
        gp.borderWidth = (p.focused || p.active) ? 1.75f : 1.0f;
        gp.borderColor = (p.focused || p.active || p.hovered)
            ? thumbBorder
            : Color::Lerp(pal.border, theme.bevel.highlightOuter, 0.55f).WithAlphaF(0.75f);
        gp.rimColor = theme.bevel.highlightOuter;
        canvas.DrawGlassRect(thumbRect, halfThumb, gp);
        return;
    }

    canvas.DrawRoundRect(thumbRect, sharp ? 0.0f : halfThumb, thumbBg, thumbBorder, thumbBorderW);
}

void DefaultStylePainter::DrawProgressBar(
    ICanvas& canvas,
    const UiTheme& theme,
    const ProgressBarPaintParams& p
) const {
    if (theme.chrome.progressFill == ProgressFillStyle::Blocks) {
        detail::terminal::DrawProgressBar(canvas, theme, p);
        return;
    }
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect trackPx = pg.SnapRectPx(p.trackRect);
    const Rect snappedTrack = pg.PxRectToLogical(trackPx);
    const keel::i32 step = pg.UnitStepPx();
    const bool isSeg3D = (theme.chrome.progressFill == ProgressFillStyle::Segmented);
    const bool sharp = isSeg3D || (theme.chrome.frame == FrameTreatment::Bevel3D) || (p.cornerRadius <= 0.01f);
    const keel::f32 barDim = p.vertical ? snappedTrack.w : snappedTrack.h;

    if (isSeg3D) {
        const Color bg = p.disabled ? theme.palette.background.WithAlphaF(theme.disabledOpacity) : theme.palette.background;
        canvas.DrawRect(snappedTrack, bg);
        DrawBevelFrame(canvas, snappedTrack, theme.bevel, /*sunken=*/true, /*thin=*/false);

        const keel::i32 padPx = step * 2;
        if (trackPx.Width() < padPx * 2 + step * 2 || trackPx.Height() < padPx * 2 + step * 2) return;
        const Rect inner = pg.PxRectToLogical(
            trackPx.x0 + padPx,
            trackPx.y0 + padPx,
            trackPx.x1 - padPx,
            trackPx.y1 - padPx
        );

        const keel::f32 blockLen = 8.0f;
        const keel::f32 blockGap = 2.0f;
        const keel::f32 stride = blockLen + blockGap;
        canvas.PushClip(inner);

        if (p.indeterminate) {
            const keel::f32 axisLen = p.vertical ? inner.h : inner.w;
            const keel::f32 shuttleLen = keel::min(axisLen, blockLen * 3.0f + blockGap * 2.0f);
            const keel::f32 pingPong = 1.0f - keel::abs(keel::fmod(p.animPhase * 2.0f, 2.0f) - 1.0f);
            const keel::f32 offset = pingPong * keel::max(0.0f, axisLen - shuttleLen);
            for (keel::i32 b = 0; b < 3; ++b) {
                const keel::f32 pos = offset + keel::as<keel::f32>(b) * stride;
                if (p.vertical) {
                    canvas.DrawRect(pg.SnapRect(Rect(inner.x, inner.Bottom() - pos - blockLen, inner.w, blockLen)), p.fillColor);
                } else {
                    canvas.DrawRect(pg.SnapRect(Rect(inner.x + pos, inner.y, blockLen, inner.h)), p.fillColor);
                }
            }
        } else {
            const keel::f32 axisLen = p.vertical ? inner.h : inner.w;
            const keel::f32 fillLen = p.ratio * axisLen;
            for (keel::f32 pos = 0.0f; pos < fillLen - 0.5f; pos += stride) {
                const keel::f32 seg = keel::min(blockLen, fillLen - pos);
                if (seg >= 2.0f) {
                    if (p.vertical) {
                        canvas.DrawRect(pg.SnapRect(Rect(inner.x, inner.Bottom() - pos - seg, inner.w, seg)), p.fillColor);
                    } else {
                        canvas.DrawRect(pg.SnapRect(Rect(inner.x + pos, inner.y, seg, inner.h)), p.fillColor);
                    }
                }
            }
        }
        canvas.PopClip();
        return;
    }

    // Modern smooth or sharp bar
    const keel::f32 r = sharp ? 0.0f : (barDim * 0.5f);
    const bool useGradFill = (theme.fillStyle == FillStyle::Gradient) && !p.disabled;
    auto drawBarFill = [&](Rect fillR) {
        if (useGradFill) {
            const Gradient fillGrad = theme.DeriveAccentGradient(p.fillColor, p.vertical ? 0.0f : 90.0f);
            canvas.DrawGradientRoundRect(fillR, r, fillGrad);
        } else {
            canvas.DrawRoundRect(fillR, r, p.fillColor);
        }
    };
    canvas.DrawRoundRect(snappedTrack, r, p.trackBg, p.trackBorder, pg.UnitStepDp());
    if (p.indeterminate) {
        const keel::f32 pingPong = 1.0f - keel::abs(keel::fmod(p.animPhase * 2.0f, 2.0f) - 1.0f);
        const keel::f32 smoothT = pingPong * pingPong * (3.0f - 2.0f * pingPong);
        if (p.vertical) {
            const keel::f32 shuttleH = keel::max(snappedTrack.w, snappedTrack.h * 0.32f);
            const keel::f32 shuttleY = snappedTrack.y + (1.0f - smoothT) * keel::max(0.0f, snappedTrack.h - shuttleH);
            drawBarFill(Rect(snappedTrack.x, shuttleY, snappedTrack.w, shuttleH));
        } else {
            const keel::f32 shuttleW = keel::max(snappedTrack.h, snappedTrack.w * 0.32f);
            const keel::f32 shuttleX = snappedTrack.x + smoothT * keel::max(0.0f, snappedTrack.w - shuttleW);
            drawBarFill(Rect(shuttleX, snappedTrack.y, shuttleW, snappedTrack.h));
        }
    } else if (p.ratio > 0.001f) {
        if (p.vertical) {
            const keel::f32 fillH = p.ratio * snappedTrack.h;
            if (fillH > 0.5f) {
                drawBarFill(Rect(snappedTrack.x, snappedTrack.Bottom() - fillH, snappedTrack.w, fillH));
            }
        } else {
            const keel::f32 fillW = p.ratio * snappedTrack.w;
            if (fillW > 0.5f) {
                drawBarFill(Rect(snappedTrack.x, snappedTrack.y, fillW, snappedTrack.h));
            }
        }
    }
}

void DefaultStylePainter::DrawSwitch(
    ICanvas& canvas,
    const UiTheme& theme,
    const SwitchPaintParams& p
) const {
    if (theme.chrome.checkControl == CheckControlStyle::Glyph) {
        detail::terminal::DrawSwitch(canvas, theme, p);
        return;
    }
    const PixelGrid pg = PixelGrid::From(canvas);
    const bool isBevel = (theme.chrome.frame == FrameTreatment::Bevel3D);
    const bool sharp = isBevel || (p.themeRadius <= 0.01f);
    const PixelGrid::SnappedPxRect trackPx = pg.SnapRectPx(p.trackRect);
    const Rect snappedTrack = isBevel ? pg.PxRectToLogical(trackPx) : p.trackRect;

    if (isBevel) {
        canvas.DrawRect(snappedTrack, p.trackFill);
        DrawBevelFrame(canvas, snappedTrack, theme.bevel, /*sunken=*/true, /*thin=*/false);
        if (p.focused && !p.disabled) {
            canvas.DrawRoundRect(snappedTrack, 0.0f, Color::Transparent(), theme.palette.focusRing, pg.UnitStepDp());
        }
    } else if (p.checked && theme.fillStyle == FillStyle::Gradient && !p.disabled) {
        const Gradient trackGrad = theme.DeriveAccentGradient(p.trackFill, 90.0f);
        canvas.DrawGradientRoundRect(snappedTrack, sharp ? 0.0f : (snappedTrack.h * 0.5f), trackGrad, p.trackStroke, pg.StrokeDp(p.strokeWidth));
    } else {
        canvas.DrawRoundRect(snappedTrack, sharp ? 0.0f : (snappedTrack.h * 0.5f), p.trackFill, p.trackStroke, pg.StrokeDp(p.strokeWidth));
    }

    if (isBevel) {
        const keel::i32 padPx = pg.UnitStepPx() * 2;
        const keel::i32 knobHPx = keel::max(pg.UnitStepPx() * 6, trackPx.Height() - padPx * 2);
        const keel::i32 knobWPx = keel::max(pg.StrokePx(10.0f), pg.StrokePx(p.knobDiameter));
        const keel::i32 ky0 = trackPx.y0 + (trackPx.Height() - knobHPx) / 2;
        const keel::i32 kx0 = p.checked ? (trackPx.x1 - knobWPx - padPx) : (trackPx.x0 + padPx);
        const Rect knobRect = pg.PxRectToLogical(kx0, ky0, kx0 + knobWPx, ky0 + knobHPx);
        const Color bevelKnobBg = p.disabled ? theme.palette.surface.WithAlphaF(theme.disabledOpacity) : theme.palette.surface;
        canvas.DrawRect(knobRect, bevelKnobBg);
        DrawBevelFrame(canvas, knobRect, theme.bevel, /*sunken=*/false, /*thin=*/false);
    } else {
        const keel::f32 knobH = p.knobDiameter;
        const keel::f32 knobW = p.knobDiameter;
        const keel::f32 knobY = snappedTrack.y + (snappedTrack.h - knobH) * 0.5f;
        const keel::f32 knobX = p.checked
            ? (snappedTrack.x + snappedTrack.w - knobW - p.knobPadding)
            : (snappedTrack.x + p.knobPadding);
        const Rect knobRect(knobX, knobY, knobW, knobH);
        canvas.DrawRoundRect(knobRect, sharp ? 0.0f : (knobH * 0.5f), p.knobFill);
    }
}

void DefaultStylePainter::DrawCheckbox(
    ICanvas& canvas,
    const UiTheme& theme,
    const CheckboxPaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    if (theme.chrome.checkControl == CheckControlStyle::Glyph) {
        detail::terminal::DrawCheckbox(canvas, theme, p);
        return;
    }

    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect sr = pg.SnapRect(p.rect);
    Color effMarkCol = p.markColor;

    if (theme.chrome.checkControl == CheckControlStyle::SunkenInk) {
        const auto& pal = theme.palette;
        const Color bevelFill = (p.disabled || p.pressed) ? pal.surface : pal.inputBackground;
        canvas.DrawRect(sr, bevelFill);
        DrawBevelFrame(canvas, sr, theme.bevel, /*sunken=*/true, /*thin=*/false);
        if (p.focused && !p.disabled) {
            canvas.DrawRoundRect(sr, 0.0f, Color::Transparent(), pal.focusRing, pg.UnitStepDp());
        }
        effMarkCol = p.disabled ? pal.textDisabled : ResolveContrastInk(bevelFill, pal.textPrimary, theme.bevel);
    } else {
        canvas.DrawRoundRect(sr, p.cornerRadius, p.fill, p.stroke, pg.StrokeDp(p.strokeWidth));
    }

    const keel::f32 markStroke = (p.markStrokeWidth > 0.0f)
        ? p.markStrokeWidth
        : keel::max(1.5f, p.rect.w * 0.115f);
    if (p.state == CheckState::Checked) {
        const Vec2 p1(p.rect.x + p.rect.w * 0.22f, p.rect.y + p.rect.h * 0.52f);
        const Vec2 p2(p.rect.x + p.rect.w * 0.42f, p.rect.y + p.rect.h * 0.74f);
        const Vec2 p3(p.rect.x + p.rect.w * 0.78f, p.rect.y + p.rect.h * 0.26f);
        canvas.DrawLine(p1, p2, effMarkCol, markStroke);
        canvas.DrawLine(p2, p3, effMarkCol, markStroke);
    } else if (p.state == CheckState::Indeterminate) {
        const Vec2 p1(p.rect.x + p.rect.w * 0.25f, p.rect.y + p.rect.h * 0.50f);
        const Vec2 p2(p.rect.x + p.rect.w * 0.75f, p.rect.y + p.rect.h * 0.50f);
        canvas.DrawLine(p1, p2, effMarkCol, markStroke);
    }
}

void DefaultStylePainter::DrawRadio(
    ICanvas& canvas,
    const UiTheme& theme,
    const RadioPaintParams& p
) const {
    if (p.radius <= 0.0f) return;
    if (theme.chrome.checkControl == CheckControlStyle::Glyph) {
        detail::terminal::DrawRadio(canvas, theme, p);
        return;
    }

    auto circleRect = [](Vec2 c, keel::f32 rad) noexcept -> Rect {
        return Rect(c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f);
    };
    Color effDotCol = p.dotColor;

    if (theme.chrome.checkControl == CheckControlStyle::SunkenInk) {
        const auto& pal = theme.palette;
        const Color bevelFill = (p.disabled || p.pressed) ? pal.surface : pal.inputBackground;
        canvas.DrawRoundRect(circleRect(p.center, p.radius), p.radius, theme.bevel.shadowInner, theme.bevel.highlightOuter, 1.0f);
        const keel::f32 innerR = keel::max(1.0f, p.radius - 1.0f);
        canvas.DrawRoundRect(circleRect(Vec2(p.center.x + 0.5f, p.center.y + 0.5f), innerR), innerR, bevelFill, theme.bevel.shadowOuter, 1.0f);
        if (p.focused && !p.disabled) {
            const keel::f32 focusR = p.radius + 1.5f;
            canvas.DrawRoundRect(circleRect(p.center, focusR), focusR, Color::Transparent(), pal.focusRing, 1.0f);
        }
        effDotCol = p.disabled ? pal.textDisabled : ResolveContrastInk(bevelFill, pal.textPrimary, theme.bevel);
    } else {
        canvas.DrawRoundRect(circleRect(p.center, p.radius), p.radius, p.fill, p.stroke, p.strokeWidth);
    }

    if (p.checked) {
        const keel::f32 diam = p.radius * 2.0f;
        const keel::f32 snappedGap = keel::round((diam * 0.56f) * 2.0f) * 0.5f;
        const keel::f32 dotDia = keel::max(4.0f, diam - snappedGap);
        const Rect dotRect(p.center.x - dotDia * 0.5f, p.center.y - dotDia * 0.5f, dotDia, dotDia);
        canvas.DrawRoundRect(dotRect, dotDia * 0.5f, effDotCol);
    }
}

void DefaultStylePainter::DrawBadge(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect rect,
    Color bg,
    Color border,
    keel::f32 borderWidth,
    keel::f32 fallbackRadius
) const {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;

    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const Rect bevelRect = PixelGrid::From(canvas).SnapRect(rect);
        if (bg.a > 0u) {
            canvas.DrawRect(bevelRect, bg);
        }
        DrawBevelFrame(canvas, bevelRect, theme.bevel, /*sunken=*/true, /*thin=*/true);
        return;
    }

    keel::f32 r = fallbackRadius;
    if (theme.chrome.badgeShape == BadgeShape::Sharp) {
        r = 0.0f;
    } else if (theme.chrome.badgeShape == BadgeShape::Rounded) {
        r = keel::min(fallbackRadius, 4.0f);
    }
    if (theme.fillStyle == FillStyle::Gradient && bg.a >= 180u && EstimateColorChroma(bg) >= 0.22f) {
        const Gradient badgeGrad = theme.DeriveAccentGradient(bg, 135.0f);
        canvas.DrawGradientRoundRect(rect, r, badgeGrad, border, borderWidth);
    } else {
        canvas.DrawRoundRect(rect, r, bg, border, borderWidth);
    }
}

} // namespace guikit
