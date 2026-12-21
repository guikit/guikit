#include "style_painter_common.hpp"
#include "style_painter_terminal.hpp"

#include "guikit/graphics/icon.hpp"

// Navigation chrome (TabBar, MenuBar, SelectionHighlight), Scrollbars, SplitSash, PanelToggle,
// TableHeaderCell, and TreeExpander for `DefaultStylePainter`.

namespace guikit {

namespace detail::painter {

void DrawScrollbarArrowGlyph(
    ICanvas& canvas,
    Rect btnRect,
    bool horizontal,
    bool isStart,
    ScrollbarArrowStyle style,
    Color color,
    keel::f32 shift
) {
    if (style == ScrollbarArrowStyle::None || color.a == 0u) return;
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect sp = pg.SnapRectPx(btnRect);
    const keel::i32 wPx = sp.Width();
    const keel::i32 hPx = sp.Height();
    if (wPx < 3 || hPx < 3) return;

    const keel::i32 shiftPx = (shift > 0.0f)
        ? pg.StrokePx(shift)
        : ((shift < 0.0f) ? -pg.StrokePx(-shift) : 0);
    const keel::f32 shiftDp = pg.PxToDp(shiftPx);
    const keel::f32 cx = pg.PxToLogicalX(sp.x0) + pg.PxToDp(wPx) * 0.5f + shiftDp;
    const keel::f32 cy = pg.PxToLogicalY(sp.y0) + pg.PxToDp(hPx) * 0.5f + shiftDp;
    const keel::f32 dim = keel::min(btnRect.w, btnRect.h);
    const keel::f32 dir = isStart ? -1.0f : 1.0f;

    if (style == ScrollbarArrowStyle::Triangle) {
        const keel::i32 minDimPx = keel::min(wPx, hPx);
        const keel::i32 alongSpan = horizontal ? wPx : hPx;
        const keel::i32 along0 = horizontal ? sp.x0 : sp.y0;
        const keel::i32 crossSpan = horizontal ? hPx : wPx;
        const keel::i32 cross0 = horizontal ? sp.y0 : sp.x0;

        const keel::i32 triHPx = keel::clamp(
            keel::round_i32(keel::as<keel::f32>(minDimPx) * 0.25f),
            3,
            keel::max(3, alongSpan - 4)
        );
        const keel::i32 padAlongPx = (alongSpan - triHPx) / 2;
        const keel::i32 tipPx = isStart
            ? (along0 + padAlongPx + shiftPx)
            : (along0 + alongSpan - padAlongPx + shiftPx);
        const keel::i32 basePx = isStart ? (tipPx + triHPx) : (tipPx - triHPx);

        const keel::f32 midCrossPx =
            keel::as<keel::f32>(cross0) + keel::as<keel::f32>(crossSpan) * 0.5f + keel::as<keel::f32>(shiftPx);
        const keel::f32 maxHalfCrossPx = keel::max(1.5f, keel::as<keel::f32>(crossSpan) * 0.5f - 2.0f);
        const keel::f32 rawLeftPx = keel::round(midCrossPx - keel::as<keel::f32>(triHPx) * 0.85f);
        const keel::f32 halfBasePx = keel::clamp(midCrossPx - rawLeftPx, 1.5f, maxHalfCrossPx);
        const keel::f32 halfBaseDp = halfBasePx * pg.invScale;

        VectorPath tri;
        if (horizontal) {
            const keel::f32 tipX = pg.PxToLogicalX(tipPx);
            const keel::f32 baseX = pg.PxToLogicalX(basePx);
            tri.MoveTo({tipX, cy});
            tri.LineTo({baseX, cy - halfBaseDp});
            tri.LineTo({baseX, cy + halfBaseDp});
        } else {
            const keel::f32 tipY = pg.PxToLogicalY(tipPx);
            const keel::f32 baseY = pg.PxToLogicalY(basePx);
            tri.MoveTo({cx, tipY});
            tri.LineTo({cx - halfBaseDp, baseY});
            tri.LineTo({cx + halfBaseDp, baseY});
        }
        tri.Close();
        PathPaint pp{};
        pp.fillColor = color;
        pp.renderFill = true;
        pp.renderStroke = false;
        canvas.DrawPath(tri, pp);
    } else if (style == ScrollbarArrowStyle::Chevron) {
        const keel::f32 halfW = keel::clamp(dim * 0.22f, 2.5f, 4.5f);
        const keel::f32 depth = keel::clamp(dim * 0.14f, 1.8f, 3.2f);
        const keel::f32 strokeW = keel::clamp(dim * 0.10f, 1.3f, 2.0f);
        if (horizontal) {
            const Vec2 tip(cx + dir * depth, cy);
            canvas.DrawLine(Vec2(cx - dir * depth, cy - halfW), tip, color, strokeW);
            canvas.DrawLine(Vec2(cx - dir * depth, cy + halfW), tip, color, strokeW);
        } else {
            const Vec2 tip(cx, cy + dir * depth);
            canvas.DrawLine(Vec2(cx - halfW, cy - dir * depth), tip, color, strokeW);
            canvas.DrawLine(Vec2(cx + halfW, cy - dir * depth), tip, color, strokeW);
        }
    }
}

} // namespace detail::painter

namespace {

using detail::painter::DrawScrollbarArrowGlyph;
using detail::painter::ResolveContrastInk;

[[nodiscard]] Color ResolveScrollbarTrackBg(
    const UiTheme& theme,
    ScrollbarChromeStyle chromeStyle
) noexcept {
    const auto& pal = theme.palette;
    if (chromeStyle == ScrollbarChromeStyle::ClassicBevel) {
        const Color classicTrack = (theme.mode == ThemeMode::Dark)
            ? Color::Lerp(pal.background, pal.surface, 0.35f)
            : Color::Lerp(pal.surface, theme.bevel.highlightInner, 0.55f);
        return (Color::ContrastRatio(classicTrack, pal.surface) >= 1.08f)
            ? classicTrack
            : pal.controlTrack;
    }
    return pal.controlTrack;
}

[[nodiscard]] Color ResolveFramedScrollbarBorder(
    const ThemePalette& pal,
    Color trackBg
) noexcept {
    return (Color::ContrastRatio(pal.border, trackBg) >= 1.25f)
        ? pal.border
        : pal.borderHover;
}

[[nodiscard]] keel::f32 ResolveFramedScrollbarLineWidth(const UiTheme& theme) noexcept {
    return keel::max(1.0f, 1.5f * keel::max(theme.borderScale, 0.5f));
}

[[nodiscard]] Rect SnapThumbRectConstantSpan(
    const PixelGrid& pg,
    Rect trackRect,
    Rect thumbR,
    bool horizontal
) noexcept {
    const PixelGrid::SnappedPxRect crossSp = pg.SnapRectPx(thumbR);
    const PixelGrid::SnappedPxRect trackSp = pg.SnapRectPx(trackRect);
    if (horizontal) {
        const keel::i32 trackSpan = keel::max(1, trackSp.Width());
        const keel::i32 spanPx = keel::clamp(pg.StrokePx(thumbR.w), 1, trackSpan);
        const keel::i32 startPx = (trackSp.Width() > 0)
            ? keel::clamp(pg.SnapXToPx(thumbR.x), trackSp.x0, trackSp.x1 - spanPx)
            : pg.SnapXToPx(thumbR.x);
        return pg.PxRectToLogical(startPx, crossSp.y0, startPx + spanPx, crossSp.y1);
    }
    const keel::i32 trackSpan = keel::max(1, trackSp.Height());
    const keel::i32 spanPx = keel::clamp(pg.StrokePx(thumbR.h), 1, trackSpan);
    const keel::i32 startPx = (trackSp.Height() > 0)
        ? keel::clamp(pg.SnapYToPx(thumbR.y), trackSp.y0, trackSp.y1 - spanPx)
        : pg.SnapYToPx(thumbR.y);
    return pg.PxRectToLogical(crossSp.x0, startPx, crossSp.x1, startPx + spanPx);
}

} // namespace

void DefaultStylePainter::DrawTabBarBaseline(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect barRect
) const {
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect bp = pg.SnapRectPx(barRect);
    const keel::i32 step = pg.UnitStepPx();
    if (bp.Width() <= 0 || bp.Height() <= 0) return;

    if (theme.chrome.tabChrome == TabBarChrome::Bracket) {
        detail::terminal::DrawTabBarBaseline(canvas, theme, barRect);
        return;
    }
    if (theme.chrome.tabChrome == TabBarChrome::Classic3D) {
        canvas.DrawRect(pg.PxRectToLogical(bp.x0, bp.y1 - step, bp.x1, bp.y1), theme.bevel.highlightOuter);
        return;
    }
    const keel::f32 stepDp = pg.PxToDp(step);
    const keel::f32 sepY = pg.PxToLogicalY(bp.y1) - stepDp * 0.5f;
    canvas.DrawLine(
        Vec2(pg.PxToLogicalX(bp.x0), sepY),
        Vec2(pg.PxToLogicalX(bp.x1), sepY),
        theme.palette.borderSubtle,
        stepDp
    );
}

keel::f32 DefaultStylePainter::DrawTabChrome(
    ICanvas& canvas,
    const UiTheme& theme,
    const TabPaintParams& p
) const {
    if (theme.chrome.tabChrome == TabBarChrome::Bracket) {
        return detail::terminal::DrawTabChrome(canvas, theme, p);
    }
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect bp = pg.SnapRectPx(p.bounds);
    const keel::i32 step = pg.UnitStepPx();
    const keel::f32 stepDp = pg.PxToDp(step);

    if (theme.chrome.tabChrome == TabBarChrome::Classic3D && p.style != TabChromeStyle::Folder) {
        const BevelPalette& bc = theme.bevel;
        const keel::i32 s2 = step * 2;
        const keel::i32 topOffPx = p.active ? 0 : keel::max(step * 3, pg.StrokePx(3.0f));
        const keel::i32 x0 = bp.x0;
        const keel::i32 y0 = bp.y0 + topOffPx;
        const keel::i32 x1 = bp.x1;
        const keel::i32 y1 = bp.y1;
        const keel::i32 wPx = x1 - x0;
        const keel::i32 hPx = keel::max(step * 4, y1 - y0);
        if (wPx < step * 4) return p.active ? -0.5f : 1.5f;
        const keel::i32 effY0 = y1 - hPx;

        const Color tabBg = p.active
            ? pal.surface
            : ((p.hovered && !p.disabled) ? pal.surfaceHover : pal.background);

        if (wPx > step * 4 && hPx > s2) {
            canvas.DrawRect(pg.PxRectToLogical(x0 + s2, effY0, x1 - s2, effY0 + step), tabBg);
            canvas.DrawRect(pg.PxRectToLogical(x0 + step, effY0 + step, x1 - step, effY0 + s2), tabBg);
            canvas.DrawRect(pg.PxRectToLogical(x0, effY0 + s2, x1, y1), tabBg);
        } else {
            canvas.DrawRect(pg.PxRectToLogical(x0, effY0, x1, y1), tabBg);
        }

        // Top & left raised bevel with 2-step chamfered top-left corner
        canvas.DrawRect(pg.PxRectToLogical(x0 + s2, effY0, x1 - s2, effY0 + step), bc.highlightOuter);
        canvas.DrawRect(pg.PxRectToLogical(x0 + step, effY0 + step, x0 + s2, effY0 + s2), bc.highlightOuter);
        canvas.DrawRect(pg.PxRectToLogical(x0, effY0 + s2, x0 + step, y1), bc.highlightOuter);

        canvas.DrawRect(pg.PxRectToLogical(x0 + s2, effY0 + step, x1 - s2, effY0 + s2), bc.highlightInner);
        canvas.DrawRect(pg.PxRectToLogical(x0 + step, effY0 + s2, x0 + s2, y1), bc.highlightInner);

        // Right raised bevel with 2-step chamfered top-right corner
        canvas.DrawRect(pg.PxRectToLogical(x1 - s2, effY0 + step, x1 - step, effY0 + s2), bc.shadowOuter);
        canvas.DrawRect(pg.PxRectToLogical(x1 - step, effY0 + s2, x1, y1), bc.shadowOuter);
        canvas.DrawRect(pg.PxRectToLogical(x1 - s2, effY0 + s2, x1 - step, y1), bc.shadowInner);

        if (p.active) {
            canvas.DrawRect(pg.PxRectToLogical(x0 + s2, y1 - step, x1 - s2, y1), tabBg);
        } else if (p.showSeparator) {
            canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), bc.highlightOuter);
        }

        if (p.focused && !p.disabled && wPx > step * 8 && hPx > step * 8) {
            canvas.DrawRoundRect(
                pg.PxRectToLogical(x0 + step * 3, effY0 + step * 3, x1 - step * 3, y1 - s2),
                0.0f, Color::Transparent(), pal.focusRing, stepDp
            );
        }
        return p.active ? -0.5f : 1.5f;
    }

    // Modern TabBar chrome
    const Rect snappedBounds = pg.PxRectToLogical(bp);
    const keel::f32 baseSepY = pg.PxToLogicalY(bp.y1) - stepDp * 0.5f;
    if (p.style == TabChromeStyle::Underline) {
        if (p.showSeparator) {
            canvas.DrawLine(Vec2(snappedBounds.x, baseSepY), Vec2(snappedBounds.Right(), baseSepY), pal.borderSubtle, stepDp);
        }
        if (p.hovered && !p.active && !p.disabled) {
            const Rect hoverR(snappedBounds.x, snappedBounds.y + 4.0f, snappedBounds.w, snappedBounds.h - 8.0f);
            canvas.DrawRoundRect(hoverR, p.radius, pal.surfaceHover);
        }
        if (p.active) {
            const keel::f32 lineH = 3.0f;
            const keel::f32 linePad = 2.0f;
            const Rect lineR(snappedBounds.x + linePad, snappedBounds.Bottom() - lineH, keel::max(0.0f, snappedBounds.w - linePad * 2.0f), lineH);
            canvas.DrawRoundRect(lineR, p.radius > 0.01f ? 1.5f : 0.0f, p.accentColor);
        }
        if (p.focused && !p.disabled) {
            const keel::f32 bottomInset = p.active ? 6.0f : 4.0f;
            canvas.DrawRoundRect(Rect(snappedBounds.x + 1.0f, snappedBounds.y + 2.0f, keel::max(0.0f, snappedBounds.w - 2.0f), keel::max(0.0f, snappedBounds.h - bottomInset)), p.radius, Color::Transparent(), pal.focusRing, pg.StrokeDp(1.5f));
        }
    } else if (p.style == TabChromeStyle::Card) {
        const Rect cardR = pg.SnapRect(Rect(snappedBounds.x, snappedBounds.y + 2.0f, snappedBounds.w, snappedBounds.h + p.radius));
        if (p.active) {
            canvas.DrawRoundRect(cardR, p.radius, pal.surface, pal.border, stepDp);
            canvas.DrawRect(pg.PxRectToLogical(bp.x0 + step, bp.y1 - step * 2, bp.x1 - step, bp.y1), pal.surface);
            canvas.DrawRoundRect(Rect(cardR.x + stepDp, cardR.y, keel::max(0.0f, cardR.w - stepDp * 2.0f), 2.5f), p.radius > 0.01f ? 1.0f : 0.0f, p.accentColor);
        } else {
            if (p.showSeparator) {
                canvas.DrawLine(Vec2(snappedBounds.x, baseSepY), Vec2(snappedBounds.Right(), baseSepY), pal.borderSubtle, stepDp);
            }
            if (p.hovered && !p.disabled) {
                canvas.DrawRoundRect(cardR, p.radius, pal.surfaceHover, pal.borderSubtle, stepDp);
            }
        }
        if (p.focused && !p.disabled) {
            const Rect focusCardR(cardR.x + 0.75f, cardR.y + 0.75f, keel::max(0.0f, cardR.w - 1.5f), cardR.h);
            canvas.DrawRoundRect(focusCardR, keel::max(0.0f, p.radius - 0.5f), Color::Transparent(), pal.focusRing, pg.StrokeDp(1.5f));
        }
    } else if (p.style == TabChromeStyle::Folder) {
        const keel::f32 slope = keel::min(6.0f, snappedBounds.w * 0.14f);
        const keel::f32 topY = snappedBounds.y + (p.active ? 1.5f : 4.0f);
        const keel::f32 botY = snappedBounds.Bottom();
        VectorPath folderPath;
        folderPath.MoveTo({snappedBounds.x, botY});
        folderPath.LineTo({snappedBounds.x + slope, topY});
        folderPath.LineTo({snappedBounds.Right() - slope, topY});
        folderPath.LineTo({snappedBounds.Right(), botY});
        folderPath.Close();

        if (p.active || (p.hovered && !p.disabled)) {
            PathPaint pp{};
            pp.fillColor = p.active ? pal.surfaceElevated : pal.surfaceHover;
            pp.renderFill = true;
            pp.strokeColor = p.active ? pal.border : pal.borderSubtle;
            pp.strokeWidthPx = stepDp;
            pp.renderStroke = true;
            canvas.DrawPath(folderPath, pp);
        }
        if (p.active) {
            canvas.DrawRect(pg.PxRectToLogical(bp.x0 + step, bp.y1 - step * 2, bp.x1 - step, bp.y1), pal.surfaceElevated);
            canvas.DrawLine(Vec2(snappedBounds.x + slope, topY + 0.5f), Vec2(snappedBounds.Right() - slope, topY + 0.5f), p.accentColor, pg.StrokeDp(2.0f));
        } else if (p.showSeparator) {
            canvas.DrawLine(Vec2(snappedBounds.x, baseSepY), Vec2(snappedBounds.Right(), baseSepY), pal.borderSubtle, stepDp);
        }
        if (p.focused && !p.disabled) {
            VectorPath focusPath;
            focusPath.MoveTo({p.bounds.x + 0.75f, botY});
            focusPath.LineTo({p.bounds.x + slope, topY + 0.75f});
            focusPath.LineTo({p.bounds.Right() - slope, topY + 0.75f});
            focusPath.LineTo({p.bounds.Right() - 0.75f, botY});
            PathPaint fp{};
            fp.renderFill = false;
            fp.strokeColor = pal.focusRing;
            fp.strokeWidthPx = 1.5f;
            fp.renderStroke = true;
            canvas.DrawPath(focusPath, fp);
        }
    } else {
        // Pill
        const Color focusBorder = (p.focused && !p.disabled) ? pal.focusRing : Color::Transparent();
        const keel::f32 focusBorderW = (p.focused && !p.disabled) ? 1.5f : 0.0f;
        if (p.active) {
            const bool isGradPill = (theme.fillStyle == FillStyle::Gradient) && !p.disabled;
            if (theme.chrome.frame == FrameTreatment::Glass) {
                GlassParams gp{};
                if (isGradPill) {
                    const Gradient g = theme.DeriveAccentGradient(p.pillActiveColor, 135.0f);
                    gp.tint = g.stops[0].color.WithAlphaF(0.76f);
                    gp.tintEnd = g.stops[1].color.WithAlphaF(0.76f);
                    gp.tintAngleDeg = 135.0f;
                } else {
                    gp.tint = p.pillActiveColor.WithAlphaF(0.76f);
                }
                gp.blurRadius = 10.0f;
                gp.frost = 0.65f;
                gp.refraction = 0.35f;
                gp.dispersion = 0.18f;
                gp.rimLight = 0.58f;
                gp.saturation = 1.24f;
                gp.borderWidth = (focusBorderW > 0.0f) ? focusBorderW : 1.0f;
                gp.borderColor = (focusBorderW > 0.0f)
                    ? focusBorder
                    : theme.bevel.highlightOuter.WithAlphaF(theme.mode == ThemeMode::Dark ? 0.35f : 0.55f);
                gp.rimColor = theme.bevel.highlightOuter;
                canvas.DrawGlassRect(p.bounds, p.radius, gp);
            } else if (isGradPill) {
                const Gradient g = theme.DeriveAccentGradient(p.pillActiveColor, 135.0f);
                canvas.DrawGradientRoundRect(p.bounds, p.radius, g, focusBorder, focusBorderW);
            } else {
                canvas.DrawRoundRect(p.bounds, p.radius, p.pillActiveColor, focusBorder, focusBorderW);
            }
        } else if (p.hovered && !p.disabled) {
            canvas.DrawRoundRect(p.bounds, p.radius, pal.surfaceHover, focusBorder, focusBorderW);
        } else if (p.focused && !p.disabled) {
            canvas.DrawRoundRect(p.bounds, p.radius, Color::Transparent(), focusBorder, focusBorderW);
        }
    }
    return 0.0f;
}

MenuBarTriggerResult DefaultStylePainter::DrawMenuBarTrigger(
    ICanvas& canvas,
    const UiTheme& theme,
    const MenuBarTriggerPaintParams& p
) const {
    const auto& pal = theme.palette;
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        return detail::terminal::DrawMenuBarTrigger(canvas, theme, p);
    }

    MenuBarTriggerResult res{
        .textColor = pal.textPrimary,
        .textShift = Vec2{0.0f, 0.0f}
    };
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        res.textColor = p.disabled ? pal.textPrimary.WithAlphaF(theme.disabledOpacity) : pal.textPrimary;
        if (!p.disabled && p.open) {
            canvas.DrawRect(p.rect, pal.accent);
            DrawBevelFrame(canvas, p.rect, theme.bevel, /*sunken=*/true, /*thin=*/true);
            res.textColor = pal.accentText;
            res.textShift = Vec2{1.0f, 1.0f};
        } else if (!p.disabled && p.hovered) {
            DrawBevelFrame(canvas, p.rect, theme.bevel, /*sunken=*/false, /*thin=*/true);
        }
        return res;
    }

    const bool isDark = (theme.mode == ThemeMode::Dark);
    Color bg = Color::Transparent();
    if (p.disabled) {
        res.textColor = res.textColor.WithAlphaF(theme.disabledOpacity);
    } else if (p.open) {
        bg = theme.ResolveHighlightFill(isDark ? pal.surfaceActive : pal.accent.WithAlphaF(0.14f), pal.surfaceElevated);
        res.textColor = pal.accent;
    } else if (p.hovered) {
        bg = theme.ResolveHighlightFill(pal.surfaceHover, pal.surfaceElevated);
    }

    if (bg.a > 0u) {
        if (p.radius > 0.0f) {
            canvas.DrawRoundRect(p.rect, p.radius, bg);
        } else {
            canvas.DrawRect(p.rect, bg);
        }
    }
    return res;
}

bool DefaultStylePainter::DrawSelectionHighlight(
    ICanvas& canvas,
    const UiTheme& theme,
    const SelectionPaintParams& p
) const {
    if (p.disabled) return false;
    const auto& pal = theme.palette;
    const SelectionHighlightStyle selStyle = theme.chrome.selection;

    if (selStyle == SelectionHighlightStyle::SolidAccent) {
        if (p.hovered || p.selected) {
            canvas.DrawRect(p.rect, p.isDanger ? p.dangerColor : pal.accent);
            return true;
        }
        return false;
    }

    const bool isDark = (theme.mode == ThemeMode::Dark);
    const Color effHost = (p.hostBg.a == 0u) ? pal.surfaceElevated : p.hostBg;
    if (p.hovered) {
        const Color rawHovBg = p.isDanger
            ? p.dangerColor.WithAlphaF(isDark ? 0.22f : 0.14f)
            : ((selStyle == SelectionHighlightStyle::Tonal && p.selected && !p.subExpanded)
                ? pal.accent.WithAlphaF(isDark ? 0.24f : 0.18f)
                : ((p.subExpanded || p.selected) ? pal.surfaceActive : pal.surfaceHover));
        const Color hovBg = theme.ResolveHighlightFill(rawHovBg, effHost, 12);
        if (p.radius > 0.0f) {
            canvas.DrawRoundRect(p.rect, p.radius, hovBg, Color::Transparent(), 0.0f);
        } else {
            canvas.DrawRect(p.rect, hovBg);
        }
    } else if (p.selected) {
        const Color rawSelBg = p.isDanger
            ? p.dangerColor.WithAlphaF(isDark ? 0.16f : 0.10f)
            : ((selStyle == SelectionHighlightStyle::Tonal)
                ? pal.accent.WithAlphaF(isDark ? 0.16f : 0.12f)
                : pal.surfaceHover);
        const Color selBg = theme.ResolveHighlightFill(rawSelBg, effHost, 8);
        if (p.radius > 0.0f) {
            canvas.DrawRoundRect(p.rect, p.radius, selBg, Color::Transparent(), 0.0f);
        } else {
            canvas.DrawRect(p.rect, selBg);
        }
    }
    if (selStyle == SelectionHighlightStyle::LeftAccentBar && (p.selected || p.hovered) && p.rect.h > 8.0f) {
        const keel::f32 barH = keel::max(8.0f, p.rect.h * 0.52f);
        const Rect barR(p.rect.x + 1.0f, p.rect.y + (p.rect.h - barH) * 0.5f, 3.0f, barH);
        const Color barCol = p.isDanger ? p.dangerColor : pal.accent;
        canvas.DrawRoundRect(barR, 1.5f, p.selected ? barCol : barCol.WithAlphaF(0.65f));
    }
    return false;
}

void DefaultStylePainter::DrawScrollbar(
    ICanvas& canvas,
    const UiTheme& theme,
    const ScrollbarPaintParams& p
) const {
    if (p.trackRect.w <= 0.0f || p.trackRect.h <= 0.0f) return;

    if (theme.scrollbarStyle.chrome == ScrollbarChromeStyle::Shaded) {
        detail::terminal::DrawScrollbar(canvas, theme, p);
        return;
    }

    const auto& pal = theme.palette;
    const ScrollbarStyleTokens& sb = theme.scrollbarStyle;
    const bool isFramed = (sb.chrome == ScrollbarChromeStyle::Framed);
    const bool hasHostOverride = (p.hostBg.a > 0u);
    const Color effHost = hasHostOverride ? p.hostBg.WithAlpha(255u) : pal.surface.WithAlpha(255u);
    const bool hostDark = effHost.RelativeLuminance() < 0.25f;
    const bool shellDark = pal.surface.RelativeLuminance() < 0.25f;
    const bool crossPolarity = hasHostOverride && (hostDark != shellDark);
    const Color rawAccent = (p.accentColor.a > 0u) ? p.accentColor : pal.accent;
    const Color accent = hasHostOverride ? theme.EnsureReadableAccent(rawAccent, effHost, 3.0f) : rawAccent;
    const Color trackBg = (crossPolarity && sb.chrome != ScrollbarChromeStyle::ClassicBevel)
        ? (hostDark ? effHost.Lighten(0.08f) : effHost.Darken(0.07f))
        : ResolveScrollbarTrackBg(theme, sb.chrome);
    const Color railBorder = isFramed ? ResolveFramedScrollbarBorder(pal, trackBg) : Color::Transparent();
    const keel::f32 framedLineW = isFramed ? ResolveFramedScrollbarLineWidth(theme) : 0.0f;

    // 1. Track background
    const bool drawTrack = sb.alwaysShowTrack || p.hovered || p.dragging || (sb.chrome != ScrollbarChromeStyle::Modern);
    if (drawTrack) {
        if (sb.chrome == ScrollbarChromeStyle::Modern) {
            canvas.DrawRoundRect(p.trackRect, p.cornerRadius, trackBg, Color::Transparent(), 0.0f);
        } else if (sb.chrome == ScrollbarChromeStyle::Flat) {
            canvas.DrawRect(p.trackRect, trackBg);
        } else if (sb.chrome == ScrollbarChromeStyle::ClassicBevel) {
            const Rect snappedTrack = PixelGrid::From(canvas).SnapRect(p.trackRect);
            canvas.DrawRect(snappedTrack, trackBg);
            const Color edgeTint = theme.bevel.shadowInner.WithAlphaF(0.20f);
            if (p.horizontal) {
                canvas.DrawRect(Rect(snappedTrack.x, snappedTrack.y, snappedTrack.w, PixelGrid::From(canvas).UnitStepDp()), edgeTint);
            } else {
                canvas.DrawRect(Rect(snappedTrack.x, snappedTrack.y, PixelGrid::From(canvas).UnitStepDp(), snappedTrack.h), edgeTint);
            }
        } else {
            // ScrollbarChromeStyle::Framed (Brutalist): solid rail + content-side bold divider
            canvas.DrawRect(p.trackRect, trackBg);
            if (p.horizontal) {
                canvas.DrawRect(Rect(p.trackRect.x, p.trackRect.y, p.trackRect.w, framedLineW), railBorder);
            } else {
                canvas.DrawRect(Rect(p.trackRect.x, p.trackRect.y, framedLineW, p.trackRect.h), railBorder);
            }
        }
    }

    // 2. Thumb knob
    if (p.thumbRect.w > 0.0f && p.thumbRect.h > 0.0f) {
        const keel::f32 inset = keel::max(0.0f, sb.thumbInset);
        Rect thumbR = p.thumbRect;
        if (isFramed) {
            if (p.horizontal && thumbR.h > framedLineW + 2.0f) {
                thumbR.y += framedLineW;
                thumbR.h -= framedLineW;
            } else if (!p.horizontal && thumbR.w > framedLineW + 2.0f) {
                thumbR.x += framedLineW;
                thumbR.w -= framedLineW;
            }
        }
        if (inset > 0.0f) {
            if (p.horizontal && thumbR.h > inset * 2.0f + 2.0f) {
                thumbR.y += inset;
                thumbR.h -= inset * 2.0f;
            } else if (!p.horizontal && thumbR.w > inset * 2.0f + 2.0f) {
                thumbR.x += inset;
                thumbR.w -= inset * 2.0f;
            }
        }

        const PixelGrid pgThumb = PixelGrid::From(canvas);
        const Rect snappedThumb = SnapThumbRectConstantSpan(pgThumb, p.trackRect, thumbR, p.horizontal);
        const bool thumbHot = p.thumbHovered || (p.hovered && !p.startHovered && !p.endHovered);
        if (sb.chrome == ScrollbarChromeStyle::ClassicBevel) {
            const Color thumbCol = p.dragging
                ? pal.surfaceActive.WithAlpha(255u)
                : (thumbHot ? pal.surfaceHover.WithAlpha(255u) : pal.surface);
            canvas.DrawRect(snappedThumb, thumbCol);
            DrawBevelFrame(canvas, snappedThumb, theme.bevel, /*sunken=*/false, /*thin=*/false);
        } else {
            const Color rawThumb = p.dragging
                ? accent
                : (thumbHot ? pal.textSecondary : pal.textMuted);
            const Color thumbRefBg = drawTrack ? trackBg : effHost;
            const Color thumbCol = hasHostOverride
                ? theme.EnsureReadableAccent(rawThumb, thumbRefBg, thumbHot ? 3.0f : 2.2f)
                : rawThumb;
            if (sb.chrome == ScrollbarChromeStyle::Modern) {
                canvas.DrawRoundRect(snappedThumb, p.cornerRadius, thumbCol, Color::Transparent(), 0.0f);
            } else if (sb.chrome == ScrollbarChromeStyle::Flat) {
                canvas.DrawRect(snappedThumb, thumbCol);
            } else {
                const Color thumbBorder = (Color::ContrastRatio(pal.borderHover, thumbCol) >= 1.35f)
                    ? pal.borderHover
                    : Color::BestTextColor(thumbCol, pal.textPrimary, pal.background);
                canvas.DrawRoundRect(snappedThumb, 0.0f, thumbCol, thumbBorder, keel::min(framedLineW, 1.5f));
            }
        }
    }

    // 3. Optional stepper arrow buttons (Start = Up/Left, End = Down/Right)
    if (p.hasButtons) {
        auto drawBtn = [&](Rect r, bool isStart, bool hov, bool press) {
            if (r.w <= 1.0f || r.h <= 1.0f) return;
            const Color btnBg = (sb.chrome == ScrollbarChromeStyle::Flat)
                ? (press ? accent : (hov ? pal.controlTrackHover : trackBg))
                : (press ? pal.surfaceActive.WithAlpha(255u) : (hov ? pal.surfaceHover.WithAlpha(255u) : pal.surface));
            const Color arrowCol = Color::BestTextColor(btnBg, pal.textPrimary, pal.accentText);

            Rect glyphRect = r;
            if (sb.chrome == ScrollbarChromeStyle::ClassicBevel) {
                const Rect snappedBtn = PixelGrid::From(canvas).SnapRect(r);
                glyphRect = snappedBtn;
                canvas.DrawRect(snappedBtn, btnBg);
                DrawBevelFrame(canvas, snappedBtn, theme.bevel, /*sunken=*/press, /*thin=*/false);
            } else if (isFramed) {
                canvas.DrawRect(r, btnBg);
                if (p.horizontal) {
                    canvas.DrawRect(Rect(r.x, r.y, r.w, framedLineW), railBorder);
                    const keel::f32 seamX = isStart ? (r.Right() - framedLineW) : r.x;
                    canvas.DrawRect(Rect(seamX, r.y, framedLineW, r.h), railBorder);
                    if (r.h > framedLineW + 2.0f) {
                        glyphRect.y += framedLineW;
                        glyphRect.h -= framedLineW;
                    }
                } else {
                    canvas.DrawRect(Rect(r.x, r.y, framedLineW, r.h), railBorder);
                    const keel::f32 seamY = isStart ? (r.Bottom() - framedLineW) : r.y;
                    canvas.DrawRect(Rect(r.x, seamY, r.w, framedLineW), railBorder);
                    if (r.w > framedLineW + 2.0f) {
                        glyphRect.x += framedLineW;
                        glyphRect.w -= framedLineW;
                    }
                }
            } else {
                canvas.DrawRect(r, btnBg);
            }

            const keel::f32 shift = (press && sb.chrome != ScrollbarChromeStyle::Flat)
                ? theme.chrome.buttonPressOffset
                : 0.0f;
            DrawScrollbarArrowGlyph(canvas, glyphRect, p.horizontal, isStart, sb.arrowStyle, arrowCol, shift);
        };

        drawBtn(p.startButtonRect, true, p.startHovered, p.startPressed);
        drawBtn(p.endButtonRect, false, p.endHovered, p.endPressed);
    }
}

void DefaultStylePainter::DrawScrollbarCorner(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect cornerRect
) const {
    if (cornerRect.w <= 0.0f || cornerRect.h <= 0.0f) return;
    const ScrollbarStyleTokens& sb = theme.scrollbarStyle;
    if (!sb.showCornerBox) return;

    if (sb.chrome == ScrollbarChromeStyle::Shaded) {
        detail::terminal::DrawScrollbarCorner(canvas, theme, cornerRect);
        return;
    }
    const auto& pal = theme.palette;
    if (sb.chrome == ScrollbarChromeStyle::ClassicBevel) {
        canvas.DrawRect(PixelGrid::From(canvas).SnapRect(cornerRect), pal.surface);
        return;
    }

    const Color trackBg = ResolveScrollbarTrackBg(theme, sb.chrome);
    canvas.DrawRect(cornerRect, trackBg);
    if (sb.chrome == ScrollbarChromeStyle::Framed) {
        const Color railBorder = ResolveFramedScrollbarBorder(pal, trackBg);
        const keel::f32 framedLineW = ResolveFramedScrollbarLineWidth(theme);
        canvas.DrawRect(Rect(cornerRect.x, cornerRect.y, cornerRect.w, framedLineW), railBorder);
        canvas.DrawRect(Rect(cornerRect.x, cornerRect.y, framedLineW, cornerRect.h), railBorder);
    }
}

void DefaultStylePainter::DrawSplitSash(
    ICanvas& canvas,
    const UiTheme& theme,
    const SplitSashPaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawSplitSash(canvas, theme, p);
        return;
    }

    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect sp = pg.SnapRectPx(p.rect);
    const Rect snappedSash = pg.PxRectToLogical(sp);
    const keel::i32 step = pg.UnitStepPx();

    const auto& pal = theme.palette;
    const bool active = !p.disabled && (p.hovered || p.dragging);
    const keel::f32 thick = p.verticalBar ? snappedSash.w : snappedSash.h;
    const keel::f32 span = p.verticalBar ? snappedSash.h : snappedSash.w;

    // 1. Classic 3D (Bevel3D / Etched3D): raised 3D splitter bar + embossed 3D grip dots
    if (theme.chrome.frame == FrameTreatment::Bevel3D || theme.chrome.divider == DividerStyle::Etched3D) {
        const Color baseBg = p.disabled
            ? pal.surface
            : (p.dragging ? pal.surfaceActive : (p.hovered ? pal.surfaceHover : pal.surface));
        canvas.DrawRect(snappedSash, baseBg);

        if (thick < 4.0f) {
            if (p.verticalBar) {
                const keel::f32 x = pg.PxToLogicalX((sp.x0 + sp.x1) / 2 - step);
                DrawBevelDividerV(canvas, x, snappedSash.y, snappedSash.Bottom(), theme.bevel);
            } else {
                const keel::f32 y = pg.PxToLogicalY((sp.y0 + sp.y1) / 2 - step);
                DrawBevelDividerH(canvas, snappedSash.x, snappedSash.Right(), y, theme.bevel);
            }
        } else {
            const bool thinBevel = (thick < 8.0f);
            DrawBevelFrame(canvas, snappedSash, theme.bevel, /*sunken=*/(p.dragging && !p.disabled), thinBevel);

            if (p.showGrip && span >= 24.0f) {
                const keel::i32 cxPx = sp.x0 + sp.Width() / 2;
                const keel::i32 cyPx = sp.y0 + sp.Height() / 2;
                const keel::i32 pitchPx = keel::max(step * 4, pg.StrokePx(4.0f));
                const Color dotShadow = p.disabled
                    ? theme.bevel.shadowInner.WithAlphaF(theme.disabledOpacity)
                    : theme.bevel.shadowInner;
                const Color dotHi = p.disabled
                    ? theme.bevel.highlightOuter.WithAlphaF(theme.disabledOpacity)
                    : theme.bevel.highlightOuter;

                for (keel::i32 i = -2; i <= 2; ++i) {
                    const keel::i32 offPx = i * pitchPx;
                    if (p.verticalBar) {
                        const keel::i32 dy = cyPx + offPx;
                        canvas.DrawRect(pg.PxRectToLogical(cxPx - step, dy - step, cxPx, dy), dotShadow);
                        canvas.DrawRect(pg.PxRectToLogical(cxPx, dy, cxPx + step, dy + step), dotHi);
                    } else {
                        const keel::i32 dx = cxPx + offPx;
                        canvas.DrawRect(pg.PxRectToLogical(dx - step, cyPx - step, dx, cyPx), dotShadow);
                        canvas.DrawRect(pg.PxRectToLogical(dx, cyPx, dx + step, cyPx + step), dotHi);
                    }
                }
            }
        }
        return;
    }

    // 2. Brutalist (HardShadow / Bold) & Modern / Fluent: shared exact-center track, divider, and grip
    const bool isBrutalist =
        (theme.chrome.frame == FrameTreatment::HardShadow || theme.chrome.divider == DividerStyle::Bold);
    const Color accentCol = pal.accent;
    const Vec2 center = p.rect.Center();

    const Color trackBg = active
        ? accentCol.WithAlphaF(isBrutalist ? (p.dragging ? 0.30f : 0.20f) : (p.dragging ? 0.32f : 0.25f))
        : (isBrutalist ? pal.surface : pal.surfaceHover.WithAlphaF(0.35f));
    canvas.DrawRect(p.rect, trackBg);

    const keel::f32 lineT = isBrutalist ? keel::min(2.0f, thick) : pg.PxToDp(step);
    const Color lineCol = active
        ? (isBrutalist ? accentCol : accentCol.WithAlphaF(0.85f))
        : (isBrutalist ? pal.border : pal.borderSubtle);
    const Rect lineRect = p.verticalBar
        ? Rect(center.x - lineT * 0.5f, p.rect.y, lineT, p.rect.h)
        : Rect(p.rect.x, center.y - lineT * 0.5f, p.rect.w, lineT);
    canvas.DrawRect(lineRect, lineCol);

    if (p.showGrip) {
        const keel::f32 gripT = isBrutalist
            ? ((thick >= 4.0f) ? 4.0f : lineT)
            : ((thick >= 3.0f) ? 3.0f : thick);
        const keel::f32 gripLen = 24.0f;
        const keel::f32 gripW = p.verticalBar ? gripT : gripLen;
        const keel::f32 gripH = p.verticalBar ? gripLen : gripT;
        if (p.rect.w >= (p.verticalBar ? keel::min(2.0f, gripW) : gripW) &&
            p.rect.h >= (p.verticalBar ? gripH : keel::min(2.0f, gripH)) &&
            thick >= (isBrutalist ? gripT : 2.0f)) {
            const Rect gripRect(center.x - gripW * 0.5f, center.y - gripH * 0.5f, gripW, gripH);
            const Color gripCol = active
                ? accentCol
                : (isBrutalist ? pal.textPrimary : pal.textMuted.WithAlphaF(0.65f));
            if (isBrutalist) {
                canvas.DrawRect(gripRect, gripCol);
            } else {
                canvas.DrawRoundRect(gripRect, keel::min(gripW, gripH) * 0.5f, gripCol, Color::Transparent(), 0.0f);
            }
        }
    }
}

void DefaultStylePainter::DrawPanelToggle(
    ICanvas& canvas,
    const UiTheme& theme,
    const PanelTogglePaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;

    const auto& pal = theme.palette;
    const bool isBevel = (theme.chrome.frame == FrameTreatment::Bevel3D);
    const bool isBrutal = (theme.chrome.frame == FrameTreatment::HardShadow);
    const keel::f32 s = keel::max(0.5f, p.scale);
    const keel::f32 alphaMul = (isBevel || isBrutal || p.highlighted) ? 1.0f : 0.80f;

    const Color baseBg = isBevel
        ? (p.pressed ? pal.surfaceActive : (p.hovered ? pal.surfaceHover : pal.surface))
        : (p.pressed ? pal.surfaceActive : (p.hovered ? pal.surfaceHover : pal.surfaceElevated));
    const Color bg = baseBg.WithAlphaF(alphaMul);
    const Color border = ((p.hovered || p.pressed) ? pal.accent : pal.border).WithAlphaF(alphaMul);
    const keel::f32 radius = (isBevel || isBrutal)
        ? 0.0f
        : keel::min(5.0f * s, theme.GetRadius(UiSize::Sm));

    DrawFrame(canvas, theme, FrameKind::Button, FramePaintParams{
        .rect = p.rect,
        .radius = radius,
        .explicitRadius = false,
        .bg = bg,
        .border = border,
        .borderWidth = 1.0f * s,
        .hovered = p.hovered,
        .pressed = p.pressed,
        .accent = pal.accent
    });

    const bool horizontal = (p.direction == PanelToggleDirection::Left || p.direction == PanelToggleDirection::Right);
    const bool isStart = (p.direction == PanelToggleDirection::Up || p.direction == PanelToggleDirection::Left);
    const ScrollbarArrowStyle arrowStyle = (isBevel || theme.scrollbarStyle.arrowStyle == ScrollbarArrowStyle::Triangle)
        ? ScrollbarArrowStyle::Triangle
        : ScrollbarArrowStyle::Chevron;
    const Color arrowCol = isBevel
        ? pal.textPrimary
        : ((p.hovered || p.pressed) ? pal.accent : pal.textSecondary).WithAlphaF(alphaMul);
    const keel::f32 shift = GetButtonContentOffset(theme, p.pressed, false, false);
    const Rect glyphRect = isBevel ? PixelGrid::From(canvas).SnapRect(p.rect) : p.rect;
    DrawScrollbarArrowGlyph(canvas, glyphRect, horizontal, isStart, arrowStyle, arrowCol, shift);
}

void DefaultStylePainter::DrawTableHeaderCell(
    ICanvas& canvas,
    const UiTheme& theme,
    const TableHeaderCellPaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;
    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawTableHeaderCell(canvas, theme, p);
        return;
    }
    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect sr = pg.SnapRect(p.rect);

    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const Color faceCol = p.pressed ? pal.surfaceActive : pal.surface;
        canvas.DrawRect(sr, faceCol);
        DrawBevelFrame(canvas, sr, theme.bevel, p.pressed, false);
        if (p.dividerActive && p.showRightDivider) {
            const keel::i32 divPx = pg.StrokePx(2.0f);
            const keel::f32 divX = pg.SnapLineCenterX(sr.Right() - pg.PxToDp(divPx) * 0.5f, divPx);
            canvas.DrawLine(Vec2(divX, sr.y), Vec2(divX, sr.Bottom()), pal.accent, pg.PxToDp(divPx));
        }
        return;
    }

    const bool isBold =
        (theme.chrome.frame == FrameTreatment::HardShadow || theme.chrome.divider == DividerStyle::Bold);
    const Color headerSurface = (theme.mode == ThemeMode::Light) ? pal.surface : pal.surfaceElevated;
    const Color fillCol = p.hovered
        ? pal.surfaceHover
        : (p.sorted ? pal.accent.WithAlpha(isBold ? 28 : 20) : headerSurface);
    canvas.DrawRect(sr, fillCol);

    if (p.showRightDivider) {
        const Color divCol = p.dividerActive
            ? pal.accent
            : (p.isFrozenSeam ? pal.borderHover : pal.border);
        const keel::i32 divPx = pg.StrokePx(p.dividerActive ? 2.0f : (isBold ? 1.5f : 1.0f));
        const keel::f32 divThick = pg.PxToDp(divPx);
        const keel::f32 divX = pg.SnapLineCenterX(sr.Right() - divThick * 0.5f, divPx);
        const keel::f32 padY = (p.isFrozenSeam || isBold) ? 0.0f : 4.0f;
        canvas.DrawLine(
            Vec2(divX, sr.y + padY),
            Vec2(divX, sr.Bottom() - padY),
            divCol,
            divThick
        );
    }
}

void DefaultStylePainter::DrawTreeExpander(
    ICanvas& canvas,
    const UiTheme& theme,
    const TreeExpanderPaintParams& p
) const {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;

    if (theme.chrome.frame == FrameTreatment::BoxLine) {
        detail::terminal::DrawTreeExpander(canvas, theme, p);
        return;
    }
    if (theme.chrome.frame == FrameTreatment::Bevel3D) {
        const auto& pal = theme.palette;
        const PixelGrid pg = PixelGrid::From(canvas);
        const keel::i32 step = pg.UnitStepPx();
        const keel::i32 minPx = keel::as<keel::i32>(keel::floor(keel::min(p.rect.w, p.rect.h) * pg.toPx.scale));
        // Authentic Windows 98 SysTreeView32 odd-sized pixel-snapped [+] / [-] expander box
        keel::i32 boxPx = keel::clamp(keel::as<keel::i32>(keel::floor(keel::as<keel::f32>(minPx) * 0.78f)), step * 9, step * 11);
        if ((boxPx & 1) != (step & 1)) {
            boxPx -= 1;
        }
        boxPx = keel::max(boxPx, step * 5);

        const keel::i32 cxPx = pg.SnapXToPx(p.rect.Center().x);
        const keel::i32 cyPx = pg.SnapYToPx(p.rect.Center().y);
        const keel::i32 x0 = cxPx - (boxPx / 2);
        const keel::i32 y0 = cyPx - (boxPx / 2);
        const keel::i32 x1 = x0 + boxPx;
        const keel::i32 y1 = y0 + boxPx;

        const Color fillCol = p.disabled ? pal.surface : pal.inputBackground;
        const Color borderCol = p.disabled
            ? pal.borderSubtle
            : (p.hovered ? Color::Lerp(pal.border, pal.textPrimary, 0.35f) : pal.border);
        const Color inkCol = p.disabled
            ? pal.textDisabled
            : ResolveContrastInk(fillCol, pal.textPrimary, theme.bevel);

        canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1, y1), fillCol);
        canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1, y0 + step), borderCol);
        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), borderCol);
        canvas.DrawRect(pg.PxRectToLogical(x0, y0, x0 + step, y1), borderCol);
        canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), borderCol);

        const keel::i32 margin = step * 2;
        const keel::i32 barSpan = keel::max(step * 3, boxPx - margin * 2);
        const keel::i32 barX0 = x0 + (boxPx - barSpan) / 2;
        const keel::i32 barY0 = y0 + (boxPx - step) / 2;
        canvas.DrawRect(pg.PxRectToLogical(barX0, barY0, barX0 + barSpan, barY0 + step), inkCol);
        if (!p.expanded) {
            const keel::i32 vBarX0 = x0 + (boxPx - step) / 2;
            const keel::i32 vBarY0 = y0 + (boxPx - barSpan) / 2;
            canvas.DrawRect(pg.PxRectToLogical(vBarX0, vBarY0, vBarX0 + step, vBarY0 + barSpan), inkCol);
        }
        return;
    }

    const Icon chev = p.expanded ? Icon::ChevronDown() : Icon::ChevronRight();
    chev.Draw(canvas, p.rect, p.fallbackColor);
}

} // namespace guikit
