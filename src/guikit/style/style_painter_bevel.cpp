#include "style_painter_common.hpp"

namespace guikit {

namespace detail::painter {

void DrawCustomBevelFrame(
    ICanvas& canvas,
    Rect r,
    Color baseColor,
    const BevelPalette& refBevel,
    keel::f32 borderWidth,
    bool sunken,
    bool etched
) {
    if (borderWidth <= 0.0f || baseColor.a == 0u) {
        return;
    }
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
    const keel::i32 step = pg.UnitStepPx();
    const keel::i32 wPx = s.Width();
    const keel::i32 hPx = s.Height();
    if (wPx < step * 3 || hPx < step * 3) {
        return;
    }
    const BevelPalette tinted = DeriveBevelPalette(baseColor, refBevel);
    const keel::i32 x0 = s.x0;
    const keel::i32 y0 = s.y0;
    const keel::i32 x1 = s.x1;
    const keel::i32 y1 = s.y1;

    if (etched) {
        if (borderWidth < 1.0f) {
            DefaultStylePainter::DrawBevelFrame(canvas, pg.PxRectToLogical(s), tinted, /*sunken=*/true, /*thin=*/true);
            return;
        }
        if (wPx < step * 4 || hPx < step * 4) {
            return;
        }
        const keel::i32 maxGPx = keel::max(step, (keel::min(wPx, hPx) / 2) - step);
        const keel::i32 gPx = keel::min(keel::max(step, pg.StrokePx(borderWidth)), maxGPx);

        // Groove of exact integer thickness gPx in baseColor, paired with crisp step-px theme highlight edge
        canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1 - step, y0 + gPx), baseColor);
        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step - gPx, x1 - step, y1 - step), baseColor);
        if (hPx - step > gPx * 2) {
            canvas.DrawRect(pg.PxRectToLogical(x0, y0 + gPx, x0 + gPx, y1 - step - gPx), baseColor);
            canvas.DrawRect(pg.PxRectToLogical(x1 - step - gPx, y0 + gPx, x1 - step, y1 - step - gPx), baseColor);
        }

        canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), tinted.highlightOuter);
        canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), tinted.highlightOuter);
        if (wPx > gPx * 2 + step && hPx > gPx * 2 + step) {
            canvas.DrawRect(pg.PxRectToLogical(x0 + gPx, y0 + gPx, x1 - gPx - step, y0 + gPx + step), tinted.highlightOuter);
            canvas.DrawRect(pg.PxRectToLogical(x0 + gPx, y0 + gPx, x0 + gPx + step, y1 - gPx - step), tinted.highlightOuter);
        }
        return;
    }

    const keel::f32 bwDp = keel::max(1.0f, keel::round(borderWidth));
    if (bwDp <= 1.5f) {
        DefaultStylePainter::DrawBevelFrame(canvas, pg.PxRectToLogical(s), tinted, sunken, /*thin=*/borderWidth < 1.0f);
        return;
    }

    // Thick 3D raised/sunken frame (bwDp >= 2): solid base body of exact integer thickness + crisp step-px light/shadow edges
    const keel::i32 bwPx = keel::max(step * 2, pg.StrokePx(borderWidth));
    const keel::i32 effBw = keel::min(bwPx, keel::min(wPx, hPx) / 2);
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1, y0 + effBw), baseColor);
    canvas.DrawRect(pg.PxRectToLogical(x0, y1 - effBw, x1, y1), baseColor);
    if (hPx > effBw * 2) {
        canvas.DrawRect(pg.PxRectToLogical(x0, y0 + effBw, x0 + effBw, y1 - effBw), baseColor);
        canvas.DrawRect(pg.PxRectToLogical(x1 - effBw, y0 + effBw, x1, y1 - effBw), baseColor);
    }

    const Color tlOuter = sunken ? tinted.shadowOuter    : tinted.highlightOuter;
    const Color brOuter = sunken ? tinted.highlightOuter : tinted.shadowOuter;
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1 - step, y0 + step), tlOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x0 + step, y1 - step), tlOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), brOuter);
    canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), brOuter);

    if (wPx > effBw * 2 + step && hPx > effBw * 2 + step) {
        const keel::i32 inOff = effBw - step;
        const Color tlInner = sunken ? tinted.shadowInner    : tinted.highlightInner;
        const Color brInner = sunken ? tinted.highlightInner : tinted.shadowInner;
        canvas.DrawRect(pg.PxRectToLogical(x0 + inOff, y0 + inOff, x1 - inOff - step, y0 + effBw), tlInner);
        canvas.DrawRect(pg.PxRectToLogical(x0 + inOff, y0 + inOff, x0 + effBw, y1 - inOff - step), tlInner);
        canvas.DrawRect(pg.PxRectToLogical(x0 + inOff, y1 - effBw, x1 - inOff, y1 - inOff), brInner);
        canvas.DrawRect(pg.PxRectToLogical(x1 - effBw, y0 + inOff, x1 - inOff, y1 - inOff), brInner);
    }
}

} // namespace detail::painter

// ==============================================================================
// Reusable 3D Bevel Primitives (Windows 98 EDGE_RAISED / EDGE_SUNKEN / EDGE_ETCHED)
// ==============================================================================

void DefaultStylePainter::DrawBevelFrame(
    ICanvas& canvas,
    Rect r,
    const BevelPalette& c,
    bool sunken,
    bool thin
) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
    const keel::i32 step = pg.UnitStepPx();
    const keel::i32 wPx = s.Width();
    const keel::i32 hPx = s.Height();
    if (wPx < step * 3 || hPx < step * 3) return;

    const keel::i32 x0 = s.x0;
    const keel::i32 y0 = s.y0;
    const keel::i32 x1 = s.x1;
    const keel::i32 y1 = s.y1;

    const Color tlOuter = sunken ? c.shadowInner    : c.highlightOuter;
    const Color brOuter = sunken ? c.highlightOuter : c.shadowOuter;

    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1 - step, y0 + step), tlOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x0 + step, y1 - step), tlOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), brOuter);
    canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), brOuter);

    if (thin || wPx < step * 5 || hPx < step * 5) {
        return;
    }

    const Color tlInner = sunken ? c.shadowOuter    : c.highlightInner;
    const Color brInner = sunken ? c.highlightInner : c.shadowInner;
    const keel::i32 s2 = step * 2;
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y0 + step, x1 - s2, y0 + s2), tlInner);
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y0 + step, x0 + s2, y1 - s2), tlInner);
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y1 - s2, x1 - step, y1 - step), brInner);
    canvas.DrawRect(pg.PxRectToLogical(x1 - s2, y0 + step, x1 - step, y1 - step), brInner);
}

void DefaultStylePainter::DrawBevelWindowFrame(
    ICanvas& canvas,
    Rect r,
    Color faceColor,
    const BevelPalette& c
) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect outerPx = pg.SnapRectPx(r);
    const PixelGrid::SnappedPxRect innerPx = pg.SnapRectPx(r.Inset(4.0f));
    const keel::i32 step = pg.UnitStepPx();
    const keel::i32 s2 = step * 2;
    if (outerPx.Width() < step * 5 || outerPx.Height() < step * 5) return;

    const keel::i32 x0 = outerPx.x0;
    const keel::i32 y0 = outerPx.y0;
    const keel::i32 x1 = outerPx.x1;
    const keel::i32 y1 = outerPx.y1;

    // 1. Solid inner face rim between outer edge and inner client rect (all 4 sides)
    if (faceColor.a > 0u) {
        const keel::i32 ix0 = keel::clamp(innerPx.x0, x0, x1);
        const keel::i32 iy0 = keel::clamp(innerPx.y0, y0, y1);
        const keel::i32 ix1 = keel::clamp(innerPx.x1, ix0, x1);
        const keel::i32 iy1 = keel::clamp(innerPx.y1, iy0, y1);
        if (iy0 > y0) canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1, iy0), faceColor);
        if (y1 > iy1) canvas.DrawRect(pg.PxRectToLogical(x0, iy1, x1, y1), faceColor);
        if (ix0 > x0 && iy1 > iy0) canvas.DrawRect(pg.PxRectToLogical(x0, iy0, ix0, iy1), faceColor);
        if (x1 > ix1 && iy1 > iy0) canvas.DrawRect(pg.PxRectToLogical(ix1, iy0, x1, iy1), faceColor);
    }

    // 2. Step 0 (outermost): Win98 WS_THICKFRAME outer top-left #DFDFDF, outer bottom-right #000000
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1 - step, y0 + step), c.highlightInner);
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x0 + step, y1 - step), c.highlightInner);
    canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), c.shadowOuter);
    canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), c.shadowOuter);

    // 3. Step 1: Win98 WS_THICKFRAME inner top-left #FFFFFF, inner bottom-right #808080
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y0 + step, x1 - s2, y0 + s2), c.highlightOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y0 + step, x0 + s2, y1 - s2), c.highlightOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y1 - s2, x1 - step, y1 - step), c.shadowInner);
    canvas.DrawRect(pg.PxRectToLogical(x1 - s2, y0 + step, x1 - step, y1 - step), c.shadowInner);
}

void DefaultStylePainter::DrawBevelEtchedFrame(
    ICanvas& canvas,
    Rect r,
    const BevelPalette& c
) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect s = pg.SnapRectPx(r);
    const keel::i32 step = pg.UnitStepPx();
    if (s.Width() < step * 4 || s.Height() < step * 4) return;

    const keel::i32 x0 = s.x0;
    const keel::i32 y0 = s.y0;
    const keel::i32 x1 = s.x1;
    const keel::i32 y1 = s.y1;
    const keel::i32 s2 = step * 2;

    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y0 + step, x1 - step, y0 + s2), c.highlightOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y0 + step, x0 + s2, y1 - step), c.highlightOuter);
    canvas.DrawRect(pg.PxRectToLogical(x0, y1 - step, x1, y1), c.highlightOuter);
    canvas.DrawRect(pg.PxRectToLogical(x1 - step, y0, x1, y1), c.highlightOuter);

    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x1 - step, y0 + step), c.shadowInner);
    canvas.DrawRect(pg.PxRectToLogical(x0, y0, x0 + step, y1 - step), c.shadowInner);
    canvas.DrawRect(pg.PxRectToLogical(x0 + step, y1 - s2, x1 - step, y1 - step), c.shadowInner);
    canvas.DrawRect(pg.PxRectToLogical(x1 - s2, y0 + step, x1 - step, y1 - step), c.shadowInner);
}

void DefaultStylePainter::DrawBevelDividerH(
    ICanvas& canvas,
    keel::f32 x0,
    keel::f32 x1,
    keel::f32 y,
    const BevelPalette& c
) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::i32 px0 = pg.SnapXToPx(x0);
    const keel::i32 px1 = pg.SnapXToPx(x1);
    if (px1 <= px0) return;
    const keel::i32 py = pg.SnapYToPx(y);
    const keel::i32 step = pg.UnitStepPx();
    canvas.DrawRect(pg.PxRectToLogical(px0, py, px1, py + step), c.shadowInner);
    canvas.DrawRect(pg.PxRectToLogical(px0, py + step, px1, py + step * 2), c.highlightOuter);
}

void DefaultStylePainter::DrawBevelDividerV(
    ICanvas& canvas,
    keel::f32 x,
    keel::f32 y0,
    keel::f32 y1,
    const BevelPalette& c
) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::i32 py0 = pg.SnapYToPx(y0);
    const keel::i32 py1 = pg.SnapYToPx(y1);
    if (py1 <= py0) return;
    const keel::i32 px = pg.SnapXToPx(x);
    const keel::i32 step = pg.UnitStepPx();
    canvas.DrawRect(pg.PxRectToLogical(px, py0, px + step, py1), c.shadowInner);
    canvas.DrawRect(pg.PxRectToLogical(px + step, py0, px + step * 2, py1), c.highlightOuter);
}

void DefaultStylePainter::DrawBevelSliderThumb(
    ICanvas& canvas,
    Vec2 center,
    keel::f32 thumbSize,
    bool vertical,
    Color fill,
    const BevelPalette& c,
    Color focusRing,
    bool focused
) {
    // Smooth vector 5-vertex pentagonal pointer scaled cleanly from thumbSize (0 staircase pixels at any DPI).
    const keel::f32 w = keel::round(keel::max(9.0f, thumbSize * 0.82f));
    const keel::f32 hw = w * 0.5f;
    const keel::f32 tipH = keel::round(keel::max(3.5f, w * 0.45f));
    const keel::f32 bodyH = keel::round(keel::max(9.0f, thumbSize * 1.04f));
    const keel::f32 totalH = bodyH + tipH;
    const keel::f32 halfTotal = totalH * 0.5f;
    const keel::f32 yTop = -halfTotal;
    const keel::f32 yShoulder = yTop + bodyH;
    const keel::f32 yTip = halfTotal;

    const keel::f32 diagLen = keel::sqrt(hw * hw + tipH * tipH);
    const keel::f32 tipInsetPerDp = diagLen / hw;
    const keel::f32 shoulderShiftPerDp = (diagLen - tipH) / hw;

    auto mapPt = [&](keel::f32 along, keel::f32 cross) noexcept -> Vec2 {
        return vertical
            ? Vec2(center.x + cross, center.y + along)
            : Vec2(center.x + along, center.y + cross);
    };

    auto insetVerts = [&](keel::f32 d, Vec2 (&out)[5]) noexcept {
        const keel::f32 ihw = keel::max(0.5f, hw - d);
        const keel::f32 iyTop = yTop + d;
        const keel::f32 iyShoulder = yShoulder - d * shoulderShiftPerDp;
        const keel::f32 iyTip = yTip - d * tipInsetPerDp;
        out[0] = mapPt(-ihw, iyTop);
        out[1] = mapPt(+ihw, iyTop);
        out[2] = mapPt(+ihw, iyShoulder);
        out[3] = mapPt(0.0f, iyTip);
        out[4] = mapPt(-ihw, iyShoulder);
    };

    // 1. Filled smooth vector pentagon
    Vec2 polyV[5];
    insetVerts(0.0f, polyV);
    VectorPath poly;
    poly.MoveTo(polyV[0]);
    for (keel::i32 i = 1; i < 5; ++i) {
        poly.LineTo(polyV[i]);
    }
    poly.Close();
    PathPaint fillPaint{};
    fillPaint.fillColor = fill;
    fillPaint.renderFill = true;
    fillPaint.renderStroke = false;
    canvas.DrawPath(poly, fillPaint);

    // 2. Smooth 2-layer 3D bevel along all 5 edges (lit: 0-1, 0-4, 4-3; shadow: 1-2, 2-3)
    const keel::f32 strokeW = 1.0f;
    if (hw >= 3.0f) {
        Vec2 inV[5];
        insetVerts(1.5f, inV);
        canvas.DrawLine(inV[0], inV[1], c.highlightInner, strokeW);
        canvas.DrawLine(inV[0], inV[4], c.highlightInner, strokeW);
        canvas.DrawLine(inV[4], inV[3], c.highlightInner, strokeW);
        canvas.DrawLine(inV[1], inV[2], c.shadowInner, strokeW);
        canvas.DrawLine(inV[2], inV[3], c.shadowInner, strokeW);
    }

    Vec2 outV[5];
    insetVerts(0.5f, outV);
    canvas.DrawLine(outV[0], outV[1], c.highlightOuter, strokeW);
    canvas.DrawLine(outV[0], outV[4], c.highlightOuter, strokeW);
    canvas.DrawLine(outV[4], outV[3], c.highlightOuter, strokeW);
    canvas.DrawLine(outV[1], outV[2], c.shadowOuter, strokeW);
    canvas.DrawLine(outV[2], outV[3], c.shadowOuter, strokeW);

    if (focused && hw >= 3.5f && bodyH >= 6.0f) {
        const Rect fRect = vertical
            ? Rect(center.x + yTop + 2.5f, center.y - hw + 2.5f, bodyH - 3.5f, w - 5.0f)
            : Rect(center.x - hw + 2.5f, center.y + yTop + 2.5f, w - 5.0f, bodyH - 3.5f);
        canvas.DrawRoundRect(fRect, 0.0f, Color::Transparent(), focusRing, 1.0f);
    }
}

void DefaultStylePainter::DrawBevelResizeGrip(
    ICanvas& canvas,
    Rect r,
    const BevelPalette& c
) {
    const PixelGrid pg = PixelGrid::From(canvas);
    const PixelGrid::SnappedPxRect sp = pg.SnapRectPx(r);
    const keel::i32 step = pg.UnitStepPx();
    if (sp.Width() < step * 5 || sp.Height() < step * 5) return;

    const keel::i32 x1 = sp.x1 - step;
    const keel::i32 y1 = sp.y1 - step;
    const keel::f32 halfStepDp = pg.PxToDp(step) * 0.5f;
    const keel::f32 stroke = pg.StrokeDp(1.0f);
    const keel::i32 minSpanPx = keel::min(sp.Width(), sp.Height());

    auto drawDiag = [&](keel::i32 px0, keel::i32 py0, keel::i32 px1, keel::i32 py1, Color col) noexcept {
        canvas.DrawLine(
            Vec2(pg.PxToLogicalX(px0) + halfStepDp, pg.PxToLogicalY(py0) + halfStepDp),
            Vec2(pg.PxToLogicalX(px1) + halfStepDp, pg.PxToLogicalY(py1) + halfStepDp),
            col,
            stroke
        );
    };

    for (keel::i32 k = 0; k < 3; ++k) {
        const keel::i32 d = (3 + k * 4) * step;
        if (d > minSpanPx) break;
        drawDiag(x1 - d, y1, x1, y1 - d, c.highlightOuter);
        drawDiag(x1 - d + step, y1, x1, y1 - d + step, c.shadowInner);
        if (d > step * 2) {
            drawDiag(x1 - d + step * 2, y1, x1, y1 - d + step * 2, c.shadowInner);
        }
    }
}

} // namespace guikit
