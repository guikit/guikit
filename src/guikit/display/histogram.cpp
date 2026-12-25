#include "guikit/display/histogram.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/graphics/draw_list.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/static_array.h"
#include "keel/string.h"

namespace guikit {

namespace {

enum class HistDragMode : keel::u8 {
    None = 0,
    DragLow,
    DragHigh,
    DragLevel
};

struct HistogramInternalState {
    HistDragMode dragMode{HistDragMode::None};
    keel::f32 grabMouseX{0.0f};
    keel::f32 grabLow{0.0f};
    keel::f32 grabHigh{0.0f};
    keel::f32 grabLevel{0.0f};
    keel::f32 grabWindow{1.0f};
    keel::f64 lastClickTimeSec{-10.0};
    Vec2 lastClickPos{0.0f, 0.0f};
};

struct HistogramGeometry {
    Rect outerRect{};
    Rect headerRect{};
    Rect plotRect{};
    Rect colorbarRect{};
    keel::StaticArray<Rect, 4> pillRects{};
    bool hasHeader{false};
    bool hasPills{false};
    bool hasColorbar{false};
};

[[nodiscard]] HistogramGeometry ComputeHistogramGeometry(
    const Rect& box,
    const HistogramData& data,
    const HistogramOptions& opts,
    keel::f32 scale
) noexcept {
    HistogramGeometry g{};
    g.outerRect = box;
    const keel::f32 pad = 6.0f * scale;
    g.hasPills = (data.channelCount >= 3) && opts.showChannelPills;
    g.hasHeader = g.hasPills || opts.showRangeReadout;
    g.hasColorbar = opts.showColorbar && (box.h >= 64.0f * scale);

    const keel::f32 headerH = g.hasHeader ? (20.0f * scale) : 0.0f;
    const keel::f32 colorbarH = g.hasColorbar ? (8.0f * scale) : 0.0f;
    const keel::f32 colorbarGap = g.hasColorbar ? (4.0f * scale) : 0.0f;

    if (g.hasHeader) {
        g.headerRect = Rect(box.x + pad, box.y + 4.0f * scale, keel::max(0.0f, box.w - pad * 2.0f), headerH);
        if (g.hasPills) {
            const keel::f32 pillW = 28.0f * scale;
            const keel::f32 pillGap = 3.0f * scale;
            const keel::f32 totalPillsW = pillW * 4.0f + pillGap * 3.0f;
            keel::f32 px = g.headerRect.Right() - totalPillsW;
            const keel::f32 py = g.headerRect.y + 1.0f * scale;
            const keel::f32 ph = keel::max(12.0f, g.headerRect.h - 2.0f * scale);
            for (keel::usize i = 0; i < 4; ++i) {
                g.pillRects[i] = Rect(px, py, pillW, ph);
                px += pillW + pillGap;
            }
        }
    }

    const keel::f32 plotTop = box.y + (g.hasHeader ? (4.0f * scale + headerH + 2.0f * scale) : pad);
    const keel::f32 plotBottom = box.Bottom() - pad - colorbarH - colorbarGap;
    g.plotRect = Rect(
        box.x + pad,
        plotTop,
        keel::max(16.0f, box.w - pad * 2.0f),
        keel::max(16.0f, plotBottom - plotTop)
    );

    if (g.hasColorbar) {
        g.colorbarRect = Rect(
            g.plotRect.x,
            g.plotRect.Bottom() + colorbarGap,
            g.plotRect.w,
            colorbarH
        );
    }
    return g;
}

[[nodiscard]] keel::f32 ScaleBinValue(keel::u32 count, keel::u32 maxCount, HistogramScaleMode mode) noexcept {
    if (count == 0 || maxCount == 0) {
        return 0.0f;
    }
    switch (mode) {
        case HistogramScaleMode::Sqrt:
            return keel::sqrt(keel::as<keel::f32>(count)) / keel::sqrt(keel::as<keel::f32>(maxCount));
        case HistogramScaleMode::Logarithmic:
            return keel::log1p(keel::as<keel::f32>(count)) / keel::log1p(keel::as<keel::f32>(maxCount));
        case HistogramScaleMode::Linear:
            return keel::as<keel::f32>(count) / keel::as<keel::f32>(maxCount);
    }
    return 0.0f;
}

[[nodiscard]] keel::u32 MaxBinOf(keel::ArrayRef<keel::u32> bins) noexcept {
    keel::u32 m = 1;
    for (keel::u32 v : bins) {
        if (v > m) m = v;
    }
    return m;
}

keel::StringRef FormatHistValue(
    char* buf,
    keel::usize bufSize,
    keel::f32 v,
    keel::f32 span,
    const NumberFormat& nf = {}
) noexcept {
    keel::StringRef res{};
    if (span >= 50.0f) {
        res = keel::format_buf(keel::MutStringRef(buf, bufSize), "%.0f", v);
    } else if (span >= 2.0f) {
        res = keel::format_buf(keel::MutStringRef(buf, bufSize), "%.1f", v);
        ApplyNumberFormatInPlace(buf, res.size(), nf);
    } else {
        res = keel::format_buf(keel::MutStringRef(buf, bufSize), "%.3f", v);
        ApplyNumberFormatInPlace(buf, res.size(), nf);
    }
    return res;
}

[[nodiscard]] Color GetChannelAccentColor(HistogramChannel ch, const UiTheme& th, Color surfaceRef) noexcept {
    switch (ch) {
        case HistogramChannel::Master:
            return th.EnsureReadableAccent(th.palette.accent.WithAlpha(240u), surfaceRef, 3.0f);
        case HistogramChannel::Red:
            return Color(248, 82, 82, 240);
        case HistogramChannel::Green:
            return Color(52, 211, 102, 240);
        case HistogramChannel::Blue:
            return Color(76, 154, 255, 240);
    }
    return th.EnsureReadableAccent(th.palette.accent.WithAlpha(240u), surfaceRef, 3.0f);
}

void DrawChannelDistribution(
    ICanvas& c,
    const Rect& plotRect,
    keel::ArrayRef<keel::u32> bins,
    keel::u32 maxCount,
    HistogramScaleMode scaleMode,
    Color fillCol,
    Color strokeCol
) noexcept {
    if (bins.empty() || plotRect.w <= 2.0f || plotRect.h <= 2.0f) {
        return;
    }
    const keel::usize n = bins.size();
    const keel::f32 barW = plotRect.w / keel::as<keel::f32>(n);
    const keel::f32 usableH = keel::max(2.0f, plotRect.h - 3.0f);

    Vec2 prevTop{};
    bool hasPrev = false;
    for (keel::usize i = 0; i < n; ++i) {
        const keel::f32 normH = keel::clamp(ScaleBinValue(bins[i], maxCount, scaleMode), 0.0f, 1.0f);
        const keel::f32 bh = normH * usableH;
        const keel::f32 bx = plotRect.x + keel::as<keel::f32>(i) * barW;
        const keel::f32 by = plotRect.Bottom() - bh;
        if (bh >= 0.5f && fillCol.a > 0) {
            c.DrawRect(Rect(bx, by, keel::max(1.0f, barW + 0.35f), bh), fillCol);
        }
        const Vec2 curTop{bx + barW * 0.5f, by};
        if (hasPrev && strokeCol.a > 0) {
            c.DrawLine(prevTop, curTop, strokeCol, 1.25f);
        }
        prevTop = curTop;
        hasPrev = true;
    }
}

void DrawTransferCurveLine(
    ICanvas& c,
    const Rect& plotRect,
    keel::f32 minVal,
    keel::f32 maxVal,
    const ChannelTransferParams& tp,
    Color curveColor,
    keel::f32 strokeWidth
) noexcept {
    const keel::f32 domainSpan = keel::max(1e-5f, maxVal - minVal);
    const keel::f32 xlo = plotRect.x + keel::clamp((tp.Low() - minVal) / domainSpan, 0.0f, 1.0f) * plotRect.w;
    const keel::f32 xhi = plotRect.x + keel::clamp((tp.High() - minVal) / domainSpan, 0.0f, 1.0f) * plotRect.w;

    constexpr keel::i32 kSegments = 24;
    Vec2 prevPt{};
    for (keel::i32 i = 0; i <= kSegments; ++i) {
        const keel::f32 u = keel::as<keel::f32>(i) / keel::as<keel::f32>(kSegments);
        const keel::f32 val = tp.Low() + u * tp.window;
        const keel::f32 outY = tp.Evaluate(val);
        const keel::f32 sx = keel::clamp(xlo + u * (xhi - xlo), plotRect.x, plotRect.Right());
        const keel::f32 sy = plotRect.Bottom() - outY * plotRect.h;
        const Vec2 pt{sx, sy};
        if (i > 0) {
            c.DrawLine(prevPt, pt, curveColor, strokeWidth);
        }
        prevPt = pt;
    }
}

struct HistogramPayload {
    HistogramData data{};
    ChannelTransferParams transfer{};
    HistogramOptions opts{};
    HistogramResponse resp{};
    HistogramInternalState* state{nullptr};
    NumberFormat numberFormat{};
    keel::u64 binsFp{0};
};

constexpr keel::f32 kDefaultHistogramHeightDp = 136.0f;
constexpr keel::f32 kDefaultHistogramMinHeightDp = 96.0f;

[[nodiscard]] constexpr keel::f32 ResolveEffectiveMinHeightDp(const HistogramOptions& opts) noexcept {
    const keel::f32 minH = opts.minHeight.value_or(kDefaultHistogramMinHeightDp);
    if (opts.height.IsStretch()) {
        return minH;
    }
    if (opts.height.IsFixed()) {
        return keel::max(minH, opts.height.Dp());
    }
    return keel::max(minH, kDefaultHistogramHeightDp);
}

} // namespace

Vec2 detail::Histogram::Measure(
    const HistogramData& /*data*/,
    const HistogramOptions& opts,
    UiSize /*size*/,
    ICanvas* /*canvas*/,
    const UiTheme& /*theme*/,
    keel::f32 availableWidth
) noexcept {
    keel::f32 w = 240.0f;
    if (opts.width.IsFixed()) {
        w = opts.width.Dp();
    } else if (opts.width.ResolveMode(SizeMode::Stretch) == SizeMode::Stretch && availableWidth > 0.0f) {
        w = availableWidth;
    }
    const keel::f32 h = ResolveEffectiveMinHeightDp(opts);
    return {w, h};
}

HistogramResponse detail::Histogram::Run(
    Context& ctx,
    const HistogramData& data,
    ChannelTransferParams& transfer,
    const HistogramOptions& opts,
    keel::CallSite loc
) {

    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    constexpr keel::f32 scale = 1.0f;

    HistogramOptions optsCopy = opts;

    auto& st = ctx.GetOrCreatePersistentState<HistogramInternalState>(id);
    Response baseRes = ctx.Interact(id);

    HistogramResponse res{};
    static_cast<Response&>(res) = baseRes;
    res.activeChannel = optsCopy.activeChannel;

    const Rect ctrlRect = baseRes.rect;
    const HistogramGeometry geom = ComputeHistogramGeometry(ctrlRect, data, optsCopy, scale);

    const keel::f32 minVal = data.minValue;
    const keel::f32 maxVal = keel::max(minVal + 1e-4f, data.maxValue);
    const keel::f32 domainSpan = maxVal - minVal;

    const Vec2 mouse = ctx.GetMousePos();
    const KeyModifiers mods = ctx.GetKeyModifiers();

    // 1. Check interactive channel pills [RGB | R | G | B]
    bool clickedPill = false;
    if (!effectiveDisabled && geom.hasPills && baseRes.hovered && ctx.IsMouseClicked()) {
        for (keel::usize i = 0; i < 4; ++i) {
            if (geom.pillRects[i].Contains(mouse)) {
                const auto targetCh = keel::from_underlying<HistogramChannel>(i);
                if (targetCh != res.activeChannel) {
                    res.activeChannel = targetCh;
                    res.channelChanged = true;
                    res.changed = true;
                }
                clickedPill = true;
                ctx.SetActiveId(Id::Null());
                break;
            }
        }
    }

    // 2. Interactive W/L handle & band dragging on plotRect
    if (!effectiveDisabled && optsCopy.interactive && !clickedPill && geom.plotRect.w > 8.0f) {
        const keel::f32 xlo = geom.plotRect.x + keel::clamp((transfer.Low() - minVal) / domainSpan, 0.0f, 1.0f) * geom.plotRect.w;
        const keel::f32 xhi = geom.plotRect.x + keel::clamp((transfer.High() - minVal) / domainSpan, 0.0f, 1.0f) * geom.plotRect.w;
        const keel::f32 grabRadius = 7.0f * scale;

        const Rect expandedPlot(
            geom.plotRect.x - grabRadius,
            geom.plotRect.y - 4.0f * scale,
            geom.plotRect.w + grabRadius * 2.0f,
            geom.plotRect.h + 8.0f * scale
        );
        const bool inPlotOrBar = expandedPlot.Contains(mouse);

        if (baseRes.hovered && inPlotOrBar && ctx.IsMouseClicked()) {
            const keel::f64 nowSec = ctx.GetCurrentTime();
            const keel::f32 clickDist = keel::hypot(mouse.x - st.lastClickPos.x, mouse.y - st.lastClickPos.y);
            if (baseRes.doubleClicked || ((nowSec - st.lastClickTimeSec) < 0.35 && clickDist < 8.0f * scale)) {
                // Double-click resets active channel window/level to full data range
                transfer.SetLowHigh(minVal, maxVal);
                res.windowLevelChanged = true;
                res.changed = true;
                st.dragMode = HistDragMode::None;
                st.lastClickTimeSec = -10.0;
            } else {
                st.lastClickTimeSec = nowSec;
                st.lastClickPos = mouse;

                const keel::f32 distLo = keel::abs(mouse.x - xlo);
                const keel::f32 distHi = keel::abs(mouse.x - xhi);
                if (distLo <= grabRadius && distLo <= distHi) {
                    st.dragMode = HistDragMode::DragLow;
                } else if (distHi <= grabRadius) {
                    st.dragMode = HistDragMode::DragHigh;
                } else {
                    st.dragMode = HistDragMode::DragLevel;
                }
                st.grabMouseX = mouse.x;
                st.grabLow = transfer.Low();
                st.grabHigh = transfer.High();
                st.grabLevel = transfer.level;
                st.grabWindow = transfer.window;
            }
        }

        if (st.dragMode != HistDragMode::None) {
            if (ctx.IsMouseDown()) {
                ctx.SetActiveId(id);
                const keel::f32 fineFactor = mods.shift ? 0.2f : 1.0f;
                const keel::f32 dxNorm = ((mouse.x - st.grabMouseX) / keel::max(1.0f, geom.plotRect.w)) * fineFactor;
                const keel::f32 dVal = dxNorm * domainSpan;
                const keel::f32 minWin = keel::max(1e-4f, domainSpan * 0.002f);

                if (st.dragMode == HistDragMode::DragLow) {
                    const keel::f32 newLo = keel::clamp(st.grabLow + dVal, minVal, st.grabHigh - minWin);
                    transfer.SetLowHigh(newLo, st.grabHigh, minWin);
                } else if (st.dragMode == HistDragMode::DragHigh) {
                    const keel::f32 newHi = keel::clamp(st.grabHigh + dVal, st.grabLow + minWin, maxVal);
                    transfer.SetLowHigh(st.grabLow, newHi, minWin);
                } else if (st.dragMode == HistDragMode::DragLevel) {
                    const keel::f32 newLevel = keel::clamp(st.grabLevel + dVal, minVal, maxVal);
                    transfer.level = newLevel;
                    transfer.window = keel::max(minWin, st.grabWindow);
                }
                res.windowLevelChanged = true;
                res.changed = true;
                res.pressed = true;
            } else {
                st.dragMode = HistDragMode::None;
                if (ctx.GetActiveId() == id) {
                    ctx.SetActiveId(Id::Null());
                }
            }
        }
    } else if (!ctx.IsMouseDown()) {
        st.dragMode = HistDragMode::None;
        if (ctx.GetActiveId() == id) {
            ctx.SetActiveId(Id::Null());
        }
    }

    // 3. Hover telemetry
    if (baseRes.hovered && geom.plotRect.Contains(mouse)) {
        const keel::f32 u = keel::clamp((mouse.x - geom.plotRect.x) / keel::max(1.0f, geom.plotRect.w), 0.0f, 1.0f);
        res.hoveredValue = minVal + u * domainSpan;
        keel::ArrayRef<keel::u32> activeBins = data.binsLum;
        if (data.channelCount >= 3) {
            if (res.activeChannel == HistogramChannel::Red && !data.binsR.empty()) activeBins = data.binsR;
            else if (res.activeChannel == HistogramChannel::Green && !data.binsG.empty()) activeBins = data.binsG;
            else if (res.activeChannel == HistogramChannel::Blue && !data.binsB.empty()) activeBins = data.binsB;
        }
        if (!activeBins.empty()) {
            const keel::usize idx = keel::min(activeBins.size() - 1, keel::as<keel::usize>(u * keel::as<keel::f32>(activeBins.size())));
            res.hoveredBin = keel::as<keel::i32>(idx);
            res.hoveredCount = activeBins[idx];
        }
    }

    res.window = transfer.window;
    res.level = transfer.level;
    res.lowValue = transfer.Low();
    res.highValue = transfer.High();

    if (baseRes.hovered && !optsCopy.tooltip.empty()) {
        ctx.SetTooltip(optsCopy.tooltip, baseRes.rect);
    }

    // Create Node & Payload
    Node* node = ctx.CreateNode(NodeType::Histogram, id);
    auto* payload = ctx.AllocPayload<HistogramPayload>();
    payload->data = data;
    payload->transfer = transfer;
    payload->opts = optsCopy;
    payload->opts.tooltip = ctx.AllocText(optsCopy.tooltip);
    payload->opts.activeChannel = res.activeChannel;
    payload->resp = res;
    payload->state = &st;
    payload->numberFormat = ctx.GetLocale().number;
    node->SetPayload(payload);

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = baseRes.hovered;
    node->active = res.pressed;
    node->focused = baseRes.focused;

    const keel::f32 effectiveMinHDp = ResolveEffectiveMinHeightDp(optsCopy);
    ControlSpec ctrlSpec{};
    ctrlSpec.width = optsCopy.width;
    ctrlSpec.defaultWidthMode = SizeMode::Stretch;
    if (optsCopy.height.IsFixed()) {
        ctrlSpec.height = effectiveMinHDp;
    } else if (optsCopy.height.IsStretch()) {
        ctrlSpec.height = optsCopy.height;
    } else {
        ctrlSpec.height = SizeMode::Fit;
    }
    ctrlSpec.minHeight = effectiveMinHDp;
    Control::SetupNode(ctx, node, ctrlSpec);

    // Visual hash for damage tracking (full bin scan guarantees exact invalidation)
    keel::u64 binsFp = keel::hash_args(data.channelCount, data.binsLum.size());
    auto mixBins = [&](keel::ArrayRef<keel::u32> b) {
        keel::hash_append(binsFp, b.size());
        for (keel::u32 v : b) {
            keel::hash_append(binsFp, v);
        }
    };
    mixBins(data.binsLum);
    if (data.channelCount >= 3) {
        mixBins(data.binsR);
        mixBins(data.binsG);
        mixBins(data.binsB);
    }
    payload->binsFp = binsFp;

    node->visualHash = keel::hash_args(
        node->type,
        binsFp,
        data.channelCount,
        data.minValue,
        data.maxValue,
        transfer.window,
        transfer.level,
        transfer.gamma,
        transfer.invert,
        keel::as<keel::u8>(optsCopy.scaleMode),
        keel::as<keel::u8>(res.activeChannel),
        keel::as<keel::u8>(optsCopy.colormap),
        optsCopy.showColorbar,
        optsCopy.showTransferCurve,
        optsCopy.showChannelPills,
        optsCopy.showRangeReadout,
        optsCopy.background,
        optsCopy.border,
        res.hoveredBin,
        keel::as<keel::u8>(st.dragMode),
        activeSize,
        effectiveDisabled,
        keel::as<keel::u8>(payload->numberFormat.decimalSeparator)
    );

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* c, const UiTheme& th) noexcept -> Vec2 {
        const auto* p = n->As<HistogramPayload>();
        if (!p) return {0.0f, 0.0f};
        HistogramOptions effOpts = p->opts;
        if (n->widthMode == SizeMode::Stretch && !effOpts.width.IsFixed()) {
            effOpts.width = SizeMode::Stretch;
        }
        return detail::Histogram::Measure(p->data, effOpts, n->uiSize, c, th, availableWidth);
    };

    node->renderFn = [](const Node* n, ICanvas& c, const UiTheme& th) noexcept {
        const auto* p = n->As<HistogramPayload>();
        if (!p) return;

        const HistogramData& d = p->data;
        const ChannelTransferParams& tp = p->transfer;
        const HistogramOptions& o = p->opts;
        const HistogramResponse& resp = p->resp;
        constexpr keel::f32 scale = 1.0f;

        const Rect box = n->computedRect;
        if (box.w <= 8.0f || box.h <= 8.0f) return;

        const keel::f32 rad = o.border.radius.has_value() ? *o.border.radius : th.GetRadius(n->uiSize);
        const Color defaultBgSurface = th.palette.surface.WithAlpha(255u);
        const Color bgSurface = th.ResolveColor(o.background, n->hovered, n->active, n->disabled, defaultBgSurface);
        const Color plotBg    = th.palette.inputBackground.WithAlpha(255u);
        const bool isDark     = plotBg.IsDarkSurface();
        const Color borderCol = th.ResolveColor(o.border.color, n->hovered, n->active, n->disabled, th.palette.borderSubtle);
        const keel::f32 borderW   = (o.border.width > 0.0f) ? o.border.width : 1.0f;
        const Color gridCol   = th.palette.borderSubtle.WithAlpha(isDark ? 90u : 120u);

        const PixelGrid pg = PixelGrid::From(c);
        c.DrawRoundRect(pg.SnapRect(box), rad, bgSurface, borderCol, pg.StrokeDp(borderW));

        const HistogramGeometry g = ComputeHistogramGeometry(box, d, o, scale);
        const keel::f32 minVal = d.minValue;
        const keel::f32 maxVal = keel::max(minVal + 1e-4f, d.maxValue);
        const keel::f32 domainSpan = maxVal - minVal;
        const keel::f32 smallFs = th.GetFontSize(TextRole::LabelSmall) * 0.86f;

        // 1. Header bar: Range Readout & Multi-Channel Pills [RGB | R | G | B]
        if (g.hasHeader) {
            if (o.showRangeReadout) {
                char loBuf[24]{};
                char hiBuf[24]{};
                const keel::StringRef loStr = FormatHistValue(loBuf, sizeof(loBuf), tp.Low(), domainSpan, p->numberFormat);
                const keel::StringRef hiStr = FormatHistValue(hiBuf, sizeof(hiBuf), tp.High(), domainSpan, p->numberFormat);
                char rangeBuf[64]{};
                const keel::StringRef rangeStr = keel::format_buf(rangeBuf, "[%s .. %s]", loStr, hiStr);
                const keel::f32 maxLabelW = g.hasPills
                    ? keel::max(20.0f, g.pillRects[0].x - g.headerRect.x - 4.0f * scale)
                    : g.headerRect.w;
                c.DrawTextBox(
                    rangeStr,
                    Rect(g.headerRect.x, g.headerRect.y, maxLabelW, g.headerRect.h),
                    smallFs,
                    th.palette.textSecondary,
                    0.0f,
                    0.5f
                );
            }

            if (g.hasPills) {
                static constexpr keel::StaticArray<keel::StringRef, 4> kPillLabels = {"RGB", "R", "G", "B"};
                for (keel::usize i = 0; i < 4; ++i) {
                    const auto ch = keel::from_underlying<HistogramChannel>(i);
                    const bool isSelected = (o.activeChannel == ch);
                    const Color chAccent = GetChannelAccentColor(ch, th, bgSurface);
                    const Color pillFill = isSelected
                        ? chAccent.WithAlpha(isDark ? 65 : 45)
                        : th.palette.surfaceElevated.WithAlpha(215u);
                    const Color pillStroke = isSelected ? chAccent : borderCol;
                    const Color pillText = isSelected
                        ? th.EnsureReadableInk(chAccent.WithAlpha(255u), pillFill)
                        : th.palette.textMuted;

                    const Rect snappedPill = pg.SnapRect(g.pillRects[i]);
                    c.DrawRoundRect(snappedPill, 3.5f * scale, pillFill, pillStroke, pg.UnitStepDp());
                    c.DrawTextBox(kPillLabels[i], snappedPill, smallFs * 0.92f, pillText, 0.5f, 0.5f);
                }
            }
        }

        // 2. Main Histogram Plot Area (cache static grid + distribution bars on GPU retained FBO)
        const Rect pr = pg.SnapRect(g.plotRect);
        const Color activeAccent = GetChannelAccentColor(o.activeChannel, th, plotBg);

        auto drawStaticPlot = [&](ICanvas& sink, const Rect& plotBox) noexcept {
            const PixelGrid lpg = PixelGrid::From(sink);
            sink.DrawRoundRect(plotBox, 3.0f * scale, plotBg, borderCol, lpg.UnitStepDp());
            sink.PushClip(plotBox.Inset(lpg.UnitStepDp()));

            // Subtle 25%, 50%, 75% grid lines
            for (keel::i32 k = 1; k <= 3; ++k) {
                const keel::f32 u = keel::as<keel::f32>(k) * 0.25f;
                const keel::f32 gx = plotBox.x + u * plotBox.w;
                const keel::f32 gy = plotBox.y + u * plotBox.h;
                lpg.DrawAlignedLine(sink, {gx, plotBox.y}, {gx, plotBox.Bottom()}, gridCol, 1.0f);
                lpg.DrawAlignedLine(sink, {plotBox.x, gy}, {plotBox.Right(), gy}, gridCol, 1.0f);
            }

            // Render Single-Channel or Multi-Channel Bins
            if (d.channelCount < 3) {
                const keel::u32 maxB = MaxBinOf(d.binsLum);
                const Color barFill = activeAccent.WithAlpha(165u);
                const Color barStroke = activeAccent.WithAlpha(235u);
                DrawChannelDistribution(sink, plotBox, d.binsLum, maxB, o.scaleMode, barFill, barStroke);
            } else {
                const keel::u32 maxAll = keel::max(
                    keel::max(MaxBinOf(d.binsLum), MaxBinOf(d.binsR)),
                    keel::max(MaxBinOf(d.binsG), MaxBinOf(d.binsB))
                );

                if (o.activeChannel == HistogramChannel::Master) {
                    DrawChannelDistribution(sink, plotBox, d.binsR, maxAll, o.scaleMode, Color(239, 68, 68, 70),  Color(248, 113, 113, 210));
                    DrawChannelDistribution(sink, plotBox, d.binsG, maxAll, o.scaleMode, Color(34, 197, 94, 70),  Color(74, 222, 128, 210));
                    DrawChannelDistribution(sink, plotBox, d.binsB, maxAll, o.scaleMode, Color(59, 130, 246, 70), Color(96, 165, 250, 210));
                    if (!d.binsLum.empty()) {
                        DrawChannelDistribution(sink, plotBox, d.binsLum, maxAll, o.scaleMode, Color::Transparent(),
                                                th.palette.textPrimary.WithAlpha(190u));
                    }
                } else {
                    // Draw non-selected channels dimmed in background, active channel highlighted in foreground
                    if (o.activeChannel != HistogramChannel::Red) {
                        DrawChannelDistribution(sink, plotBox, d.binsR, maxAll, o.scaleMode, Color(239, 68, 68, 22), Color(239, 68, 68, 55));
                    }
                    if (o.activeChannel != HistogramChannel::Green) {
                        DrawChannelDistribution(sink, plotBox, d.binsG, maxAll, o.scaleMode, Color(34, 197, 94, 22), Color(34, 197, 94, 55));
                    }
                    if (o.activeChannel != HistogramChannel::Blue) {
                        DrawChannelDistribution(sink, plotBox, d.binsB, maxAll, o.scaleMode, Color(59, 130, 246, 22), Color(59, 130, 246, 55));
                    }

                    if (o.activeChannel == HistogramChannel::Red) {
                        DrawChannelDistribution(sink, plotBox, d.binsR, MaxBinOf(d.binsR), o.scaleMode, Color(239, 68, 68, 135), Color(252, 129, 129, 245));
                    } else if (o.activeChannel == HistogramChannel::Green) {
                        DrawChannelDistribution(sink, plotBox, d.binsG, MaxBinOf(d.binsG), o.scaleMode, Color(34, 197, 94, 135), Color(74, 222, 128, 245));
                    } else if (o.activeChannel == HistogramChannel::Blue) {
                        DrawChannelDistribution(sink, plotBox, d.binsB, MaxBinOf(d.binsB), o.scaleMode, Color(59, 130, 246, 135), Color(118, 185, 255, 245));
                    }
                }
            }
            sink.PopClip();
        };

        auto* gpuLayer = (!c.UsesCpuFramebuffer()) ? c.QueryRetainedLayerCanvas() : nullptr;
        bool staticPlotDrawn = false;
        if (gpuLayer != nullptr && pr.w > 4.0f && pr.h > 4.0f) {
            const keel::u64 histLayerKey = keel::hash_args(keel::StringRef("Histogram.Bins"), n->id.value);
            const keel::u64 histStateHash = keel::hash_args(
                p->binsFp,
                d.channelCount,
                keel::as<keel::u8>(o.scaleMode),
                keel::as<keel::u8>(o.activeChannel),
                pr.w,
                pr.h,
                c.GetScale(),
                plotBg.ToUint32(),
                borderCol.ToUint32(),
                gridCol.ToUint32(),
                activeAccent.ToUint32(),
                th.palette.textPrimary.ToUint32()
            );
            staticPlotDrawn = gpuLayer->DrawCachedLayer(histLayerKey, histStateHash, pr);
            if (!staticPlotDrawn) {
                DrawList localList;
                localList.Reset();
                DrawListRecorder rec(localList, &c);
                rec.Begin(keel::max(1u, keel::round_u32(pr.w)), keel::max(1u, keel::round_u32(pr.h)), c.GetScale());
                drawStaticPlot(rec, Rect(0.0f, 0.0f, pr.w, pr.h));
                if (gpuLayer->BakeCachedLayer(histLayerKey, histStateHash, {pr.w, pr.h}, localList)) {
                    staticPlotDrawn = gpuLayer->DrawCachedLayer(histLayerKey, histStateHash, pr);
                }
            }
        }
        if (!staticPlotDrawn) {
            drawStaticPlot(c, pr);
        }

        c.PushClip(pr.Inset(pg.UnitStepDp()));

        // 3. Window / Level [xlo .. xhi] Overlay Band, Transfer Curve & Grab Handles
        const keel::f32 xlo = pr.x + keel::clamp((tp.Low() - minVal) / domainSpan, 0.0f, 1.0f) * pr.w;
        const keel::f32 xhi = pr.x + keel::clamp((tp.High() - minVal) / domainSpan, 0.0f, 1.0f) * pr.w;
        const keel::f32 xmid = 0.5f * (xlo + xhi);

        if (xhi > xlo) {
            c.DrawRect(Rect(xlo, pr.y, xhi - xlo, pr.h), activeAccent.WithAlpha(isDark ? 38 : 28));
        }

        // Center level dashed/subtle vertical marker
        c.DrawLine({xmid, pr.y}, {xmid, pr.Bottom()}, activeAccent.WithAlpha(95), 1.0f);

        // Transfer curve(s)
        if (o.showTransferCurve) {
            if (d.channelCount >= 3 && o.activeChannel == HistogramChannel::Master && o.multiChannelParams.has_value()) {
                const auto& mcp = *o.multiChannelParams;
                DrawTransferCurveLine(c, pr, minVal, maxVal, mcp[1], Color(248, 113, 113, 145), 1.15f);
                DrawTransferCurveLine(c, pr, minVal, maxVal, mcp[2], Color(74, 222, 128, 145), 1.15f);
                DrawTransferCurveLine(c, pr, minVal, maxVal, mcp[3], Color(96, 165, 250, 145), 1.15f);
            }
            const Color curveCol = isDark ? th.palette.textPrimary.WithAlpha(215u) : activeAccent.WithAlpha(220u);
            DrawTransferCurveLine(c, pr, minVal, maxVal, tp, curveCol, 1.5f);
        }

        // Left & Right boundary lines + triangular grab handles
        const Color lineCol = activeAccent;
        c.DrawLine({xlo, pr.y}, {xlo, pr.Bottom()}, lineCol, 2.0f);
        c.DrawLine({xhi, pr.y}, {xhi, pr.Bottom()}, lineCol, 2.0f);

        const keel::f32 triW = 5.0f * scale;
        const keel::f32 triH = 7.0f * scale;
        c.DrawTriangle({xlo - triW, pr.y}, {xlo + triW, pr.y}, {xlo, pr.y + triH}, lineCol);
        c.DrawTriangle({xhi - triW, pr.y}, {xhi + triW, pr.y}, {xhi, pr.y + triH}, lineCol);

        c.PopClip();

        // 4. Bottom Colorbar / Channel Gradient Strip
        if (g.hasColorbar) {
            if (d.channelCount < 3 || o.activeChannel == HistogramChannel::Master) {
                DrawColormapBar(c, g.colorbarRect, o.colormap, false, tp.invert, 2.0f * scale, borderCol);
            } else {
                keel::StaticArray<keel::u32, 256> chLut{};
                for (keel::usize i = 0; i < 256; ++i) {
                    const keel::u8 v = keel::as<keel::u8>(tp.invert ? (255 - i) : i);
                    if (o.activeChannel == HistogramChannel::Red) {
                        chLut[i] = PackAbgr(Color(v, keel::as<keel::u8>(v / 8), keel::as<keel::u8>(v / 8), 255));
                    } else if (o.activeChannel == HistogramChannel::Green) {
                        chLut[i] = PackAbgr(Color(keel::as<keel::u8>(v / 8), v, keel::as<keel::u8>(v / 8), 255));
                    } else {
                        chLut[i] = PackAbgr(Color(keel::as<keel::u8>(v / 8), keel::as<keel::u8>(v / 6), v, 255));
                    }
                }
                const Rect snappedCb = pg.SnapRect(g.colorbarRect);
                const keel::u64 chLutKey = keel::hash_args(
                    keel::StringRef("GuiKit.HistChLut"),
                    keel::as<keel::u8>(o.activeChannel),
                    tp.invert
                );
                c.DrawCachedPixels(chLutKey, 1u, {chLut, 256, 1}, snappedCb, 2.0f * scale, 255);
                c.DrawRoundRect(snappedCb, 2.0f * scale, Color::Transparent(), borderCol, pg.UnitStepDp());
            }
        }

        // 5. Hovered bin readout pill
        if (resp.hoveredBin >= 0 && pr.w > 80.0f) {
            char hovBuf[48]{};
            char valBuf[24]{};
            const keel::StringRef valStr = FormatHistValue(valBuf, sizeof(valBuf), resp.hoveredValue, domainSpan, p->numberFormat);
            const keel::StringRef hovStr = keel::format_buf(hovBuf, "v:%s (%u)", valStr, resp.hoveredCount);
            const Vec2 tw = c.MeasureText(hovStr, smallFs * 0.88f);
            const Rect badgeR = pg.SnapRect(Rect(
                pr.Right() - tw.x - 10.0f * scale,
                pr.y + 4.0f * scale,
                tw.x + 6.0f * scale,
                14.0f * scale
            ));
            c.DrawRoundRect(badgeR, 3.0f * scale, th.palette.surfaceElevated.WithAlpha(232u), borderCol, pg.UnitStepDp());
            c.DrawTextBox(hovStr, badgeR, smallFs * 0.88f, th.palette.textPrimary, 0.5f, 0.5f);
        }
    };

    return res;
}

} // namespace guikit
