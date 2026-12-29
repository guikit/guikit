#include "guikit/actions/segmented.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/context.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/math.h"
#include "keel/small_array.h"

namespace guikit {

namespace detail {
struct SegmentedData {
    SegmentedOptions opts{};
    keel::ArrayRef<SegmentedItem> items{};
    keel::usize selectedIndex{keel::Limits<keel::usize>::kMax};
    keel::u32 selectedMask{0};
    bool multiSelect{false};
    bool hasCompactItems{false};
    bool useCompact{false};
    keel::f32 expandedWidth{0.0f};
    keel::f32 compactWidth{0.0f};
    keel::i32 hoveredSegment{-1};
    keel::i32 pressedSegment{-1};
};
} // namespace detail
using detail::SegmentedData;

namespace {

void ApplySegmentedCompactTier(Node* child, detail::CompactTier tier, const UiTheme&) noexcept {
    if (!child) return;
    auto* d = child->As<SegmentedData>();
    if (!d || !d->hasCompactItems) return;
    child->collapsedHidden = 0u;
    d->useCompact = (tier >= detail::CompactTier::CompactLabels);
    const keel::f32 targetW = d->useCompact ? d->compactWidth : d->expandedWidth;
    if (targetW > 0.0f) {
        child->intrinsicSize.x = targetW;
    }
}

constexpr PanelHooks kSegmentedCompactHooks{
    .applyCompactTier = &ApplySegmentedCompactTier
};

ControlSpec EffectiveSegmentedControl(const SegmentedOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const SelectMetrics& sm = theme.GetSelect(size);
    return Control::FromOptions(
        opts,
        SizeMode::Stretch,
        SizeMode::Fit,
        ElementLayout::Stacked,
        sm.labelGap,
        sm.descGap,
        sm.paddingX
    );
}

struct SegmentedBadgeDims {
    keel::f32 width{0.0f};
    keel::f32 height{0.0f};
    keel::f32 fontSize{10.0f};
    keel::f32 gap{0.0f};
};

SegmentedBadgeDims MeasureSegmentedBadge(
    const UiText& badge,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (!badge.HasContentOrReserve()) {
        return {};
    }
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const keel::f32 fontSize = theme.ResolveFontSize(badge, cm.badgeFontSize);
    const keel::f32 textW = TextUtil::MeasureWidth(badge, fontSize, canvas);
    const keel::f32 padX = 5.0f;
    return SegmentedBadgeDims{
        .width = textW + padX * 2.0f,
        .height = fontSize + 4.0f,
        .fontSize = fontSize,
        .gap = 5.0f
    };
}

[[nodiscard]] const UiText& ResolveSegmentItemText(const SegmentedItem& item, bool useCompact) noexcept {
    return (useCompact && !item.compactText.empty()) ? item.compactText : item.text;
}

keel::f32 MeasureSegmentNaturalWidth(
    const SegmentedItem& item,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    bool useCompact = false
) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const UiText& effText = ResolveSegmentItemText(item, useCompact);
    const keel::f32 fontSize = theme.ResolveFontSize(effText, TextRole::LabelMedium, size);
    const keel::f32 textW = effText.HasContentOrReserve()
        ? TextUtil::MeasureUiTextWidth(effText, fontSize, canvas)
        : 0.0f;
    const SegmentedBadgeDims badge = MeasureSegmentedBadge(item.badge, size, canvas, theme);
    const bool hasIcon = item.icon.IsValid();
    const bool hasText = (textW > 0.0f);
    const bool hasBadge = (badge.width > 0.0f);
    const keel::f32 padX = keel::max(8.0f, cm.paddingX * 0.78f);
    const keel::f32 iconGap = 6.0f;
    const keel::f32 badgeExtra = hasBadge ? (badge.width + ((hasText || hasIcon) ? badge.gap : 0.0f)) : 0.0f;

    if (hasIcon && hasText) {
        if (item.iconPlacement == Placement::Top || item.iconPlacement == Placement::Bottom) {
            return keel::max(textW + (hasBadge ? badge.gap + badge.width : 0.0f), cm.iconSize) + padX * 2.0f;
        }
        return textW + cm.iconSize + iconGap + badgeExtra + padX * 2.0f;
    }
    if (hasIcon) {
        return cm.iconSize + badgeExtra + padX * 1.6f;
    }
    return textW + badgeExtra + padX * 2.0f;
}

struct SegmentedRowSpan {
    keel::usize start{0};
    keel::usize count{0};
};

struct SegmentedGridInfo {
    keel::usize cols{1};
    keel::usize rowCount{1};
    keel::SmallArray<SegmentedRowSpan, 8> rows{};
};

void ResolveSegmentedRows(
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    UiSize size,
    keel::f32 innerAvailW,
    ICanvas* canvas,
    const UiTheme& theme,
    SegmentedGridInfo& out
) {
    out.rows.clear();
    if (items.empty()) {
        out.cols = 0;
        out.rowCount = 0;
        return;
    }

    const keel::usize n = items.size();
    if (opts.columns > 0u) {
        const keel::usize cols = keel::min<keel::usize>(opts.columns, n);
        out.cols = cols;
        for (keel::usize s = 0; s < n; s += cols) {
            out.rows.push_back(SegmentedRowSpan{s, keel::min(cols, n - s)});
        }
        out.rowCount = out.rows.size();
        return;
    }

    if (opts.wrap && innerAvailW > 0.0f && n > 1u) {
        if (opts.equalWidth) {
            keel::f32 maxSegW = 28.0f;
            for (const SegmentedItem& it : items) {
                maxSegW = keel::max(maxSegW, MeasureSegmentNaturalWidth(it, size, canvas, theme));
            }
            const keel::usize fitCols = keel::clamp<keel::usize>(
                keel::as<keel::usize>(keel::max(1.0f, keel::floor(innerAvailW / keel::max(1.0f, maxSegW)))),
                1u,
                n
            );
            out.cols = fitCols;
            for (keel::usize s = 0; s < n; s += fitCols) {
                out.rows.push_back(SegmentedRowSpan{s, keel::min(fitCols, n - s)});
            }
            out.rowCount = out.rows.size();
            return;
        }

        keel::usize rowStart = 0;
        keel::f32 rowW = 0.0f;
        keel::usize maxCols = 1;
        for (keel::usize i = 0; i < n; ++i) {
            const keel::f32 sw = keel::max(28.0f, MeasureSegmentNaturalWidth(items[i], size, canvas, theme));
            if (i > rowStart && rowW + sw > innerAvailW + 0.5f) {
                const keel::usize cnt = i - rowStart;
                out.rows.push_back(SegmentedRowSpan{rowStart, cnt});
                maxCols = keel::max(maxCols, cnt);
                rowStart = i;
                rowW = sw;
            } else {
                rowW += sw;
            }
        }
        const keel::usize lastCnt = n - rowStart;
        out.rows.push_back(SegmentedRowSpan{rowStart, lastCnt});
        maxCols = keel::max(maxCols, lastCnt);
        out.cols = maxCols;
        out.rowCount = out.rows.size();
        return;
    }

    out.cols = n;
    out.rowCount = 1;
    out.rows.push_back(SegmentedRowSpan{0, n});
}

Vec2 MeasureSegmentedBox(
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 availableWidth = 0.0f,
    bool useCompact = false
) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const keel::f32 inset = (theme.SizeFactor(size) < 0.90f) ? 2.0f : 3.0f;

    bool hasStackedIconText = false;
    keel::f32 maxSegW = 28.0f;
    keel::SmallArray<keel::f32, 16> segWidths;
    segWidths.reserve(items.size());
    for (const SegmentedItem& it : items) {
        const keel::f32 sw = MeasureSegmentNaturalWidth(it, size, canvas, theme, useCompact);
        segWidths.push_back(sw);
        maxSegW = keel::max(maxSegW, sw);
        const UiText& effText = ResolveSegmentItemText(it, useCompact);
        if (it.icon.IsValid() && effText.HasContentOrReserve() &&
            (it.iconPlacement == Placement::Top || it.iconPlacement == Placement::Bottom)) {
            hasStackedIconText = true;
        }
    }

    keel::f32 effAvailW = availableWidth;
    if (opts.width.IsFixed()) {
        effAvailW = opts.width.Dp();
    } else if (opts.maxWidth.has_value() && *opts.maxWidth > 0.0f) {
        effAvailW = (effAvailW > 0.0f) ? keel::min(effAvailW, *opts.maxWidth) : *opts.maxWidth;
    }
    const keel::f32 innerAvailW = (effAvailW > inset * 2.0f) ? (effAvailW - inset * 2.0f) : 0.0f;

    SegmentedGridInfo grid;
    ResolveSegmentedRows(items, opts, size, innerAvailW, canvas, theme, grid);
    const keel::usize effCols = keel::max<keel::usize>(1u, grid.cols);
    const keel::usize effRows = keel::max<keel::usize>(1u, grid.rowCount);

    keel::f32 maxRowSumW = 0.0f;
    for (const SegmentedRowSpan& rs : grid.rows) {
        keel::f32 rowW = 0.0f;
        for (keel::usize k = 0; k < rs.count; ++k) {
            rowW += segWidths[rs.start + k];
        }
        maxRowSumW = keel::max(maxRowSumW, rowW);
    }

    keel::f32 totalW = opts.equalWidth
        ? (maxSegW * keel::as<keel::f32>(effCols) + inset * 2.0f)
        : (keel::max(maxSegW, maxRowSumW) + inset * 2.0f);

    if (opts.minWidth.has_value()) {
        totalW = keel::max(*opts.minWidth, totalW);
    }
    if (opts.maxWidth.has_value() && *opts.maxWidth > 0.0f) {
        totalW = keel::min(*opts.maxWidth, totalW);
    }
    if (opts.width.IsFixed()) {
        totalW = opts.width.Dp();
    }

    keel::f32 defaultRowH = cm.defaultHeight;
    if (hasStackedIconText) {
        const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
        defaultRowH = keel::max(defaultRowH, cm.iconSize + fontSize + 14.0f);
    }
    const keel::f32 singleInnerH = keel::max(1.0f, defaultRowH - inset * 2.0f);
    const keel::f32 rowGap = (effRows > 1u) ? inset : 0.0f;
    const keel::f32 defaultH = inset * 2.0f
        + singleInnerH * keel::as<keel::f32>(effRows)
        + rowGap * keel::as<keel::f32>(effRows - 1u);

    keel::f32 boxH = opts.height.IsFixed() ? opts.height.Dp() : defaultH;
    if (!opts.height.IsFixed()) {
        if (opts.minHeight.has_value() && *opts.minHeight > 0.0f) {
            boxH = keel::max(*opts.minHeight, boxH);
        }
        if (opts.maxHeight.has_value() && *opts.maxHeight > 0.0f) {
            boxH = keel::min(*opts.maxHeight, boxH);
        }
    }
    return {totalW, boxH};
}

[[nodiscard]] bool ShouldUseCompactSegmentLabels(
    Rect trackRect,
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (trackRect.w <= 0.0f || opts.columns > 0u || opts.wrap) {
        return false;
    }
    bool anyCompact = false;
    for (const SegmentedItem& it : items) {
        if (!it.compactText.empty()) {
            anyCompact = true;
            break;
        }
    }
    if (!anyCompact) {
        return false;
    }
    const keel::f32 fullW = MeasureSegmentedBox(items, opts, size, canvas, theme, 0.0f, false).x;
    const keel::f32 compW = MeasureSegmentedBox(items, opts, size, canvas, theme, 0.0f, true).x;
    return (compW + 0.5f < fullW) && (trackRect.w <= compW + (fullW - compW) * 0.5f);
}

void ComputeSegmentRects(
    Rect trackRect,
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::SmallArray<Rect, 16>& outRects,
    SegmentedGridInfo* outGrid = nullptr,
    bool* outUseCompact = nullptr
) {
    const bool useCompact = ShouldUseCompactSegmentLabels(trackRect, items, opts, size, canvas, theme);
    if (outUseCompact) {
        *outUseCompact = useCompact;
    }
    outRects.clear();
    if (items.empty()) {
        if (outGrid) {
            outGrid->cols = 0;
            outGrid->rowCount = 0;
            outGrid->rows.clear();
        }
        return;
    }
    outRects.reserve(items.size());

    const keel::f32 inset = (theme.SizeFactor(size) < 0.90f) ? 2.0f : 3.0f;
    const Rect inner = trackRect.Inset(inset);
    SegmentedGridInfo localGrid;
    SegmentedGridInfo& grid = outGrid ? *outGrid : localGrid;
    ResolveSegmentedRows(items, opts, size, inner.w, canvas, theme, grid);

    if (inner.w <= 0.0f || inner.h <= 0.0f || grid.rowCount == 0u) {
        for (keel::usize i = 0; i < items.size(); ++i) {
            outRects.emplace_back(trackRect.x, trackRect.y, 0.0f, 0.0f);
        }
        return;
    }

    const keel::usize rowCount = grid.rowCount;
    const keel::f32 rowGap = (rowCount > 1u) ? inset : 0.0f;
    const keel::f32 cellH = keel::max(0.0f, (inner.h - rowGap * keel::as<keel::f32>(rowCount - 1u)) / keel::as<keel::f32>(rowCount));

    for (keel::usize r = 0; r < rowCount; ++r) {
        const SegmentedRowSpan& rs = grid.rows[r];
        const keel::f32 rowY = inner.y + keel::as<keel::f32>(r) * (cellH + rowGap);
        const keel::f32 rowH = (r + 1u == rowCount) ? keel::max(0.0f, inner.Bottom() - rowY) : cellH;

        if (opts.equalWidth || rs.count == 1u) {
            const keel::usize denom = (opts.columns > 0u || (opts.wrap && opts.equalWidth && rowCount > 1u))
                ? keel::max<keel::usize>(1u, grid.cols)
                : keel::max<keel::usize>(1u, rs.count);
            const keel::f32 segW = inner.w / keel::as<keel::f32>(denom);
            for (keel::usize c = 0; c < rs.count; ++c) {
                const keel::f32 x = inner.x + keel::as<keel::f32>(c) * segW;
                const keel::f32 w = (c + 1u == denom) ? keel::max(0.0f, inner.Right() - x) : segW;
                outRects.emplace_back(x, rowY, w, rowH);
            }
        } else {
            keel::SmallArray<keel::f32, 16> natW(rs.count, 1.0f);
            keel::f32 sumNat = 0.0f;
            for (keel::usize c = 0; c < rs.count; ++c) {
                natW[c] = keel::max(1.0f, MeasureSegmentNaturalWidth(items[rs.start + c], size, canvas, theme, useCompact));
                sumNat += natW[c];
            }
            keel::f32 curX = inner.x;
            for (keel::usize c = 0; c < rs.count; ++c) {
                const keel::f32 w = (c + 1u == rs.count)
                    ? keel::max(0.0f, inner.Right() - curX)
                    : (inner.w * (natW[c] / keel::max(1.0f, sumNat)));
                outRects.emplace_back(curX, rowY, w, rowH);
                curX += w;
            }
        }
    }
}

} // namespace

Vec2 detail::Segmented::Measure(
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 availableWidth
) {
    const Vec2 boxDims = MeasureSegmentedBox(items, opts, size, canvas, theme, availableWidth);
    const ControlSpec ctrl = EffectiveSegmentedControl(opts, size, theme);
    return Control::Measure(boxDims, ctrl, theme);
}

Vec2 detail::Segmented::Measure(
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    UiSize size,
    ICanvas* canvas,
    keel::f32 availableWidth
) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(items, opts, size, canvas, defaultTheme, availableWidth);
}

Response detail::Segmented::Run(
    Context& ctx,
    keel::usize* selectedIndex,
    keel::i32* selectedIntIndex,
    keel::u32* selectedMask,
    keel::ArrayRef<keel::StringRef> items,
    const SegmentedOptions& opts,
    keel::CallSite loc
) {
    keel::SmallArray<SegmentedItem, 16> richItems;
    richItems.reserve(items.size());
    for (keel::StringRef sv : items) {
        richItems.push_back(SegmentedItem{.text = sv});
    }
    return Run(ctx, selectedIndex, selectedIntIndex, selectedMask, richItems.as_ref(), opts, loc);
}

Response detail::Segmented::Run(
    Context& ctx,
    keel::usize* selectedIndex,
    keel::i32* selectedIntIndex,
    keel::u32* selectedMask,
    keel::ArrayRef<SegmentedItem> items,
    const SegmentedOptions& opts,
    keel::CallSite loc
) {

    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiTheme theme = ctx.GetTheme();
    ICanvas* canvas = ctx.GetCanvas();

    SegmentedOptions optsCopy = opts;
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }

    ctx.RegisterFocusable(id, effectiveDisabled);
    Response res = ctx.Interact(id);

    const bool multiSelect = (selectedMask != nullptr);
    keel::usize currIndex = keel::usize(-1);
    keel::u32 currMask = 0;

    if (multiSelect) {
        currMask = *selectedMask;
    } else if (selectedIndex != nullptr) {
        if (*selectedIndex < items.size()) currIndex = *selectedIndex;
    } else if (selectedIntIndex != nullptr) {
        if (*selectedIntIndex >= 0 && keel::as<keel::usize>(*selectedIntIndex) < items.size()) {
            currIndex = keel::as<keel::usize>(*selectedIntIndex);
        }
    }

    auto applySingleSelection = [&](keel::usize newIdx) {
        if (newIdx < items.size() && !items[newIdx].disabled && currIndex != newIdx) {
            currIndex = newIdx;
            if (selectedIndex != nullptr) *selectedIndex = newIdx;
            if (selectedIntIndex != nullptr) *selectedIntIndex = keel::as<keel::i32>(newIdx);
            res.changed = true;
        }
    };

    if (!effectiveDisabled && !multiSelect && !items.empty()) {
        keel::i32 autoIdx = (currIndex < items.size()) ? keel::as<keel::i32>(currIndex) : 0;
        if (ctx.ConsumeAutomationInt(id, autoIdx, 0, keel::as<keel::i32>(items.size() - 1u))) {
            applySingleSelection(keel::as<keel::usize>(autoIdx));
        } else {
            keel::String autoOpt;
            if (ctx.ConsumeAutomationText(id, autoOpt)) {
                for (keel::usize k = 0u; k < items.size(); ++k) {
                    if (items[k].text.text == autoOpt.as_ref()) {
                        applySingleSelection(k);
                        break;
                    }
                }
            }
        }
    }
    if (!multiSelect) {
        ctx.RecordAutomationInt(id, (currIndex < items.size()) ? keel::as<keel::i64>(currIndex) : -1, 0,
                                items.empty() ? 0 : keel::as<keel::i64>(items.size() - 1u));
        if (currIndex < items.size() && !items[currIndex].text.empty()) {
            ctx.RecordAutomationLabel(id, items[currIndex].text.text);
        }
    }

    auto toggleMaskBit = [&](keel::usize bitIdx) {
        if (bitIdx < items.size() && bitIdx < 32 && !items[bitIdx].disabled) {
            currMask ^= (1u << keel::as<keel::u32>(bitIdx));
            if (selectedMask != nullptr) *selectedMask = currMask;
            res.changed = true;
        }
    };

    const Rect prevBounds = ctx.GetPrevFrameBounds(id);
    keel::SmallArray<Rect, 16> segRects;
    SegmentedGridInfo prevGrid;
    ComputeSegmentRects(prevBounds, items, optsCopy, activeSize, canvas, theme, segRects, &prevGrid);

    keel::i32 hoveredSegment = -1;
    keel::i32 pressedSegment = -1;

    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
    } else {
        const Vec2 mouse = ctx.GetMousePos();
        if (res.hovered || res.pressed || res.clicked) {
            for (keel::usize i = 0; i < segRects.size(); ++i) {
                if (segRects[i].Contains(mouse)) {
                    if (!items[i].disabled) {
                        hoveredSegment = keel::as<keel::i32>(i);
                        if (res.pressed) {
                            pressedSegment = keel::as<keel::i32>(i);
                        }
                    }
                    break;
                }
            }
        }

        if (res.clicked) {
            ctx.RequestFocus(id);
            if (hoveredSegment >= 0) {
                if (multiSelect) {
                    toggleMaskBit(keel::as<keel::usize>(hoveredSegment));
                } else {
                    applySingleSelection(keel::as<keel::usize>(hoveredSegment));
                }
            }
        }

        // Keyboard navigation when focused in single-select mode (supports 2D multi-row grids)
        if (ctx.IsFocused(id) && !multiSelect && !items.empty()) {
            const bool isMultiRow = (prevGrid.rowCount > 1u);
            const keel::usize stepCols = (isMultiRow && prevGrid.cols > 0u) ? prevGrid.cols : 1u;
            const bool goRight = ctx.ConsumeKey(Key::Right);
            const bool goDown  = ctx.ConsumeKey(Key::Down);
            const bool goLeft  = ctx.ConsumeKey(Key::Left);
            const bool goUp    = ctx.ConsumeKey(Key::Up);

            if (goDown && isMultiRow) {
                if (currIndex == keel::usize(-1)) {
                    for (keel::usize i = 0; i < items.size(); ++i) {
                        if (!items[i].disabled) { applySingleSelection(i); break; }
                    }
                } else {
                    for (keel::usize next = currIndex + stepCols; next < items.size(); next += stepCols) {
                        if (!items[next].disabled) { applySingleSelection(next); break; }
                    }
                }
            } else if (goUp && isMultiRow) {
                if (currIndex != keel::usize(-1) && currIndex >= stepCols) {
                    keel::usize prev = currIndex;
                    while (prev >= stepCols) {
                        prev -= stepCols;
                        if (!items[prev].disabled) { applySingleSelection(prev); break; }
                    }
                }
            } else if (goRight || goDown) {
                const keel::usize start = (currIndex == keel::usize(-1)) ? 0 : (currIndex + 1);
                for (keel::usize i = start; i < items.size(); ++i) {
                    if (!items[i].disabled) {
                        applySingleSelection(i);
                        break;
                    }
                }
            } else if (goLeft || goUp) {
                if (currIndex != keel::usize(-1) && currIndex > 0) {
                    for (keel::usize k = currIndex; k > 0; --k) {
                        if (!items[k - 1].disabled) {
                            applySingleSelection(k - 1);
                            break;
                        }
                    }
                }
            } else if (ctx.ConsumeKey(Key::Home)) {
                for (keel::usize i = 0; i < items.size(); ++i) {
                    if (!items[i].disabled) {
                        applySingleSelection(i);
                        break;
                    }
                }
            } else if (ctx.ConsumeKey(Key::End)) {
                for (keel::usize k = items.size(); k > 0; --k) {
                    if (!items[k - 1].disabled) {
                        applySingleSelection(k - 1);
                        break;
                    }
                }
            }
        }
    }

    if (res.hovered) {
        if (hoveredSegment >= 0) {
            const keel::usize hIdx = keel::as<keel::usize>(hoveredSegment);
            const Rect hRect = segRects[hIdx];
            if (!items[hIdx].tooltip.empty()) {
                ctx.SetTooltip(items[hIdx].tooltip, hRect);
            } else if (!items[hIdx].text.empty()) {
                const keel::f32 natW = MeasureSegmentNaturalWidth(items[hIdx], activeSize, nullptr, theme);
                if (hRect.w + 1.0f < natW) {
                    ctx.SetTooltip(items[hIdx].text, hRect);
                } else if (!optsCopy.tooltip.empty()) {
                    ctx.SetTooltip(optsCopy.tooltip, prevBounds);
                }
            } else if (!optsCopy.tooltip.empty()) {
                ctx.SetTooltip(optsCopy.tooltip, prevBounds);
            }
        } else if (!optsCopy.tooltip.empty()) {
            ctx.SetTooltip(optsCopy.tooltip, prevBounds);
        }
    }

    Node* node = ctx.CreateNode(NodeType::Segmented, id);

    optsCopy.tooltip = ctx.AllocText(optsCopy.tooltip);
    SegmentedItem* arenaItems = ctx.GetArena().create_array<SegmentedItem>(items.size());
    keel::u64 itemsHash = 0;
    bool hasCompactItems = false;
    for (keel::usize i = 0; i < items.size(); ++i) {
        arenaItems[i] = items[i];
        arenaItems[i].text = ctx.AllocText(items[i].text);
        arenaItems[i].compactText = ctx.AllocText(items[i].compactText);
        if (!arenaItems[i].compactText.empty()) {
            hasCompactItems = true;
        }
        arenaItems[i].tooltip = ctx.AllocText(items[i].tooltip);
        arenaItems[i].badge = ctx.AllocText(items[i].badge);
        arenaItems[i].icon = ctx.AllocIcon(items[i].icon);
        keel::hash_append(itemsHash,
            arenaItems[i].text,
            arenaItems[i].compactText,
            arenaItems[i].badge,
            arenaItems[i].icon,
            keel::as<keel::u8>(arenaItems[i].iconPlacement),
            arenaItems[i].disabled
        );
    }

    auto* data = ctx.AllocPayload<SegmentedData>();
    data->opts = optsCopy;
    data->items = keel::ArrayRef<SegmentedItem>(arenaItems, items.size());
    data->selectedIndex = currIndex;
    data->selectedMask = currMask;
    data->multiSelect = multiSelect;
    data->hasCompactItems = hasCompactItems;
    data->hoveredSegment = hoveredSegment;
    data->pressedSegment = pressedSegment;

    node->SetPayload(data);
    if (hasCompactItems && optsCopy.width.ResolveMode(SizeMode::Stretch) == SizeMode::Fit &&
        !optsCopy.width.IsFixed() && optsCopy.columns == 0u && !optsCopy.wrap) {
        node->panelHooks = &kSegmentedCompactHooks;
    }
    node->visualHash = keel::hash_args(
        itemsHash,
        currIndex,
        currMask,
        multiSelect,
        hoveredSegment,
        pressedSegment,
        optsCopy.width,
        optsCopy.height,
        optsCopy.minWidth.value_or(0.0f),
        optsCopy.maxWidth.value_or(0.0f),
        optsCopy.minHeight.value_or(0.0f),
        optsCopy.maxHeight.value_or(0.0f),
        keel::as<keel::u8>(optsCopy.variant),
        optsCopy.color,
        optsCopy.background,
        optsCopy.border,
        optsCopy.equalWidth,
        optsCopy.showDividers,
        optsCopy.columns,
        optsCopy.wrap
    );

    node->widthIndependentHeight = (optsCopy.columns == 0u && optsCopy.wrap) ? 0u : 1u;
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* c, const UiTheme& t) noexcept -> Vec2 {
        auto* d = const_cast<SegmentedData*>(n->As<SegmentedData>());
        if (!d) return {0.0f, 0.0f};
        d->useCompact = false;
        const Vec2 fullSz = detail::Segmented::Measure(d->items, d->opts, n->uiSize, c, t, availableWidth);
        d->expandedWidth = fullSz.x;
        d->compactWidth = fullSz.x;
        if (d->hasCompactItems && d->opts.columns == 0u && !d->opts.wrap && !d->opts.width.IsFixed()) {
            const ControlSpec ctrl = EffectiveSegmentedControl(d->opts, n->uiSize, t);
            const Vec2 compBox = MeasureSegmentedBox(d->items, d->opts, n->uiSize, c, t, availableWidth, true);
            d->compactWidth = Control::Measure(compBox, ctrl, t).x;
        }
        return fullSz;
    };
    node->renderFn = [](const Node* n, ICanvas& c, const UiTheme& t) noexcept {
        const auto* d = n->As<SegmentedData>();
        if (!d) return;
        detail::Segmented::Render(
            c,
            n->computedRect,
            d->items,
            d->selectedIndex,
            d->selectedMask,
            d->multiSelect,
            d->hoveredSegment,
            d->pressedSegment,
            d->opts,
            n->uiSize,
            n->disabled,
            t,
            n->focused
        );
    };
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->active = res.pressed;
    node->focused = ctx.IsFocusVisible(id);

    const ControlSpec ctrl = EffectiveSegmentedControl(optsCopy, activeSize, theme);
    Control::SetupNode(ctx, node, ctrl);

    return res;
}

void detail::Segmented::Render(
    ICanvas& canvas,
    Rect bounds,
    keel::ArrayRef<SegmentedItem> items,
    keel::usize selectedIndex,
    keel::u32 selectedMask,
    bool multiSelect,
    keel::i32 hoveredSegment,
    keel::i32 pressedSegment,
    const SegmentedOptions& opts,
    UiSize size,
    bool disabled,
    const UiTheme& theme,
    bool focused
) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) return;

    const ComponentMetrics& cm = theme.GetMetrics(size);
    const SelectMetrics& sm = theme.GetSelect(size);
    const auto& pal = theme.palette;
    const Rect trackRect = bounds;
    const keel::f32 inset = (theme.SizeFactor(size) < 0.90f) ? 2.0f : 3.0f;
    const keel::f32 trackRadius = opts.border.radius.has_value()
        ? *opts.border.radius
        : cm.cornerRadius;

    // 1. Render outer segmented track well
    const bool hasBg = opts.background.IsBackgroundEnabled(true);
    Color trackBg = hasBg ? pal.inputBackground : Color::Transparent();
    if (hasBg && opts.background.HasAny()) {
        if (!opts.background.IsSurface()) {
            trackBg = theme.ResolveColor(opts.background, hoveredSegment >= 0, pressedSegment >= 0, disabled, trackBg);
        } else if (opts.background.HasAlphaScale()) {
            trackBg = trackBg.ScaleAlpha(opts.background.alphaScale);
        }
    }
    const bool showTrackFocusRing = focused && !theme.Painter().GetChromeMetrics(theme).suppressFocusRing;
    Color trackBorder = showTrackFocusRing ? pal.focusRing : pal.inputBorder;
    if (opts.border.color.HasAny()) {
        trackBorder = theme.ResolveColor(opts.border.color, hoveredSegment >= 0, showTrackFocusRing, disabled, trackBorder);
    }
    keel::f32 trackStrokeW = (opts.border.width > 0.0f) ? opts.border.width : sm.strokeWidth;
    if (showTrackFocusRing && !disabled && trackStrokeW > 0.0f) trackStrokeW += 0.5f;
    if (disabled) {
        trackBg = trackBg.WithAlphaF(theme.disabledOpacity);
        trackBorder = trackBorder.WithAlphaF(theme.disabledOpacity);
    }
    theme.Painter().DrawSurface(canvas, theme, SurfacePaintParams{
        .rect = trackRect,
        .role = SurfaceRole::Sunken,
        .radius = trackRadius,
        .explicitRadius = opts.border.radius.has_value(),
        .bg = trackBg,
        .border = trackBorder,
        .borderWidth = trackStrokeW,
        .explicitBorder = opts.border.HasExplicitStroke()
    });

    if (items.empty()) return;

    keel::SmallArray<Rect, 16> segRects;
    SegmentedGridInfo grid;
    bool useCompactLabels = false;
    ComputeSegmentRects(trackRect, items, opts, size, &canvas, theme, segRects, &grid, &useCompactLabels);
    const keel::f32 pillRadius = keel::max(2.0f, trackRadius - inset);

    auto isSegmentSelected = [&](keel::usize idx) noexcept -> bool {
        if (multiSelect) {
            return idx < 32 && ((selectedMask & (1u << keel::as<keel::u32>(idx))) != 0u);
        }
        return idx == selectedIndex;
    };

    // 2. Render subtle dividers between adjacent unselected segments (intra-row vertical + inter-row horizontal)
    if (opts.showDividers && items.size() > 1) {
        const Color divCol = pal.borderSubtle.WithAlpha(disabled ? 55 : 120);
        for (keel::usize r = 0; r < grid.rowCount; ++r) {
            const SegmentedRowSpan& rs = grid.rows[r];
            for (keel::usize c = 0; c + 1u < rs.count; ++c) {
                const keel::usize i = rs.start + c;
                const bool curSel = isSegmentSelected(i);
                const bool nextSel = isSegmentSelected(i + 1u);
                const bool curHov = (hoveredSegment == keel::as<keel::i32>(i));
                const bool nextHov = (hoveredSegment == keel::as<keel::i32>(i + 1u));
                if (!curSel && !nextSel && !curHov && !nextHov) {
                    const Rect& sr = segRects[i];
                    const keel::f32 x = keel::round(sr.Right());
                    const keel::f32 padY = keel::max(4.0f, sr.h * 0.22f);
                    theme.Painter().DrawDivider(canvas, theme, {x, sr.y + padY}, {x, sr.Bottom() - padY}, divCol, 1.0f);
                }
            }
        }
        if (grid.rowCount > 1u) {
            for (keel::usize r = 0; r + 1u < grid.rowCount; ++r) {
                const SegmentedRowSpan& upper = grid.rows[r];
                const SegmentedRowSpan& lower = grid.rows[r + 1u];
                const keel::f32 y = keel::round(segRects[upper.start].Bottom() + inset * 0.5f);
                const keel::usize sharedCols = keel::min(upper.count, lower.count);
                for (keel::usize c = 0; c < sharedCols; ++c) {
                    const keel::usize uiIdx = upper.start + c;
                    const keel::usize liIdx = lower.start + c;
                    const bool upAct = isSegmentSelected(uiIdx) || (hoveredSegment == keel::as<keel::i32>(uiIdx));
                    const bool loAct = isSegmentSelected(liIdx) || (hoveredSegment == keel::as<keel::i32>(liIdx));
                    if (!upAct && !loAct) {
                        const Rect& ur = segRects[uiIdx];
                        const keel::f32 padX = keel::min(8.0f, ur.w * 0.12f);
                        theme.Painter().DrawDivider(canvas, theme, {ur.x + padX, y}, {ur.Right() - padX, y}, divCol, 1.0f);
                    }
                }
            }
        }
    }

    // 3. Render segments (active pill, hover highlight, icon, and text)
    for (keel::usize i = 0; i < items.size(); ++i) {
        const SegmentedItem& item = items[i];
        const Rect sr = segRects[i];
        if (sr.w <= 0.0f || sr.h <= 0.0f) continue;

        const bool segDisabled = disabled || item.disabled;
        const bool selected = isSegmentSelected(i);
        const bool hovered = !segDisabled && (hoveredSegment == keel::as<keel::i32>(i));
        const bool pressed = !segDisabled && (pressedSegment == keel::as<keel::i32>(i));

        Color fgColor = segDisabled ? pal.textMuted : (hovered ? pal.textPrimary : pal.textSecondary);
        Color refSurfaceBg = trackBg.a > 0u ? trackBg : pal.surface;

        if (selected) {
            Color pillFill{};
            Color pillStroke{0, 0, 0, 0};
            keel::f32 pillStrokeW = 0.0f;

            if (opts.color.HasAny()) {
                pillFill = theme.ResolveColor(opts.color, hovered, pressed, segDisabled, pal.accent);
                fgColor = segDisabled ? pal.textMuted : theme.ResolveOnFillInk(pillFill, Color::Transparent(), 4.5f, /*gradientFill=*/true);
            } else if (opts.variant != UiVariant::Default) {
                const Color semSeed = theme.GetSemanticAccent(opts.variant);
                pillFill = segDisabled
                    ? semSeed.WithAlphaF(theme.disabledOpacity)
                    : (pressed ? StateColor::DarkenColor(semSeed)
                               : (hovered ? StateColor::BrightenColor(semSeed) : semSeed));
                fgColor = segDisabled ? pal.textMuted : theme.ResolveOnFillInk(pillFill, Color::Transparent(), 4.5f, /*gradientFill=*/true);
            } else {
                const Color basePill = Color::Lerp(pal.surfaceHover, pal.accent, 0.24f);
                pillFill = segDisabled
                    ? pal.surface.WithAlphaF(theme.disabledOpacity)
                    : (pressed ? StateColor::DarkenColor(basePill)
                               : (hovered ? StateColor::BrightenColor(basePill) : basePill));
                pillStroke = segDisabled ? pal.borderSubtle : pal.accent.WithAlpha(165);
                pillStrokeW = 1.0f;
                fgColor = segDisabled ? pal.textMuted : pal.textPrimary;
            }
            refSurfaceBg = pillFill;
            theme.Painter().DrawFrame(canvas, theme, FrameKind::Button, FramePaintParams{
                .rect = sr,
                .radius = pillRadius,
                .explicitRadius = opts.border.radius.has_value(),
                .bg = pillFill,
                .border = pillStroke,
                .borderWidth = pillStrokeW,
                .hovered = hovered,
                .pressed = pressed,
                .active = false,
                .focused = focused && !segDisabled,
                .disabled = segDisabled,
                .accent = pal.accent
            });
        } else if (hovered || pressed) {
            const Color hovFill = pressed
                ? pal.surfaceActive.WithAlpha(160)
                : pal.surfaceHover.WithAlpha(115);
            theme.Painter().DrawFrame(canvas, theme, FrameKind::ToolbarButton, FramePaintParams{
                .rect = sr,
                .radius = pillRadius,
                .explicitRadius = opts.border.radius.has_value(),
                .bg = hovFill,
                .border = Color::Transparent(),
                .borderWidth = 0.0f,
                .hovered = hovered,
                .pressed = pressed,
                .active = false,
                .focused = false,
                .disabled = segDisabled,
                .accent = pal.accent
            });
        }

        // Draw icon and/or text inside segment rect (strictly clipped to segment bounds)
        canvas.PushClip(sr);
        const keel::f32 pressShift = theme.Painter().GetButtonContentOffset(theme, pressed, false, segDisabled);
        const Rect contentRect(sr.x + pressShift, sr.y + pressShift, sr.w, sr.h);

        const UiText& segText = ResolveSegmentItemText(item, useCompactLabels);
        const bool hasIcon = item.icon.IsValid();
        const bool hasText = !segText.empty();
        const SegmentedBadgeDims badgeDims = MeasureSegmentedBadge(item.badge, size, &canvas, theme);
        const bool hasBadge = !item.badge.empty() && (badgeDims.width > 0.0f);
        const keel::f32 fontSize = theme.ResolveFontSize(segText, TextRole::LabelMedium, size);
        const keel::f32 iconSz = keel::min(cm.iconSize, keel::max(8.0f, keel::min(sr.w, sr.h) - 4.0f));

        auto drawBadgeAt = [&](keel::f32 bx, keel::f32 cy) noexcept {
            const keel::f32 bh = keel::min(badgeDims.height, keel::max(10.0f, contentRect.h - 2.0f));
            const Rect badgeR(bx, cy - bh * 0.5f, badgeDims.width, bh);
            Color badgeBg = selected ? pal.accent.WithAlphaF(0.24f) : pal.surfaceHover;
            Color badgeTextCol = fgColor;
            Color badgeBorder = Color::Transparent();
            keel::f32 badgeBorderW = 0.0f;
            if (item.badge.color.HasAny()) {
                const Color resolved = theme.ResolveColor(item.badge.color, hovered, selected || pressed, segDisabled, pal.textPrimary);
                badgeBg = resolved.WithAlphaF(segDisabled ? 0.12f : 0.20f);
                badgeTextCol = segDisabled ? resolved.WithAlphaF(theme.disabledOpacity) : theme.EnsureReadableInk(resolved, refSurfaceBg);
                badgeBorder = resolved.WithAlphaF(segDisabled ? 0.25f : 0.45f);
                badgeBorderW = 1.0f;
            } else if (segDisabled) {
                badgeBg = badgeBg.WithAlphaF(theme.disabledOpacity);
                badgeTextCol = badgeTextCol.WithAlphaF(theme.disabledOpacity);
            }
            theme.Painter().DrawBadge(canvas, theme, badgeR, badgeBg, badgeBorder, badgeBorderW, bh * 0.5f);
            canvas.DrawTextBox(item.badge.text, badgeR, badgeDims.fontSize, badgeTextCol, 0.5f, 0.5f);
        };

        if (hasIcon && hasText) {
            if (item.iconPlacement == Placement::Top || item.iconPlacement == Placement::Bottom) {
                const keel::f32 padX = keel::min(3.0f, contentRect.w * 0.10f);
                const keel::f32 availW = keel::max(0.0f, contentRect.w - padX * 2.0f);
                const keel::f32 gapY = 2.0f;
                const keel::f32 totalH = iconSz + gapY + fontSize;
                if (availW < fontSize * 1.15f || contentRect.h < iconSz + fontSize * 0.85f) {
                    const Rect iconRect(contentRect.x + (contentRect.w - iconSz) * 0.5f, contentRect.y + (contentRect.h - iconSz) * 0.5f, iconSz, iconSz);
                    item.icon.Draw(canvas, iconRect, fgColor);
                } else {
                    const keel::f32 startY = contentRect.y + (contentRect.h - totalH) * 0.5f;
                    if (item.iconPlacement == Placement::Top) {
                        const Rect iconRect(contentRect.x + (contentRect.w - iconSz) * 0.5f, startY, iconSz, iconSz);
                        item.icon.Draw(canvas, iconRect, fgColor);
                        const Rect textRect(contentRect.x + padX, startY + iconSz + gapY, availW, fontSize + 2.0f);
                        theme.Painter().DrawControlText(canvas, theme, segText.text, textRect, fontSize, fgColor, segDisabled, 0.5f, 0.5f);
                    } else {
                        const Rect textRect(contentRect.x + padX, startY, availW, fontSize + 2.0f);
                        theme.Painter().DrawControlText(canvas, theme, segText.text, textRect, fontSize, fgColor, segDisabled, 0.5f, 0.5f);
                        const Rect iconRect(contentRect.x + (contentRect.w - iconSz) * 0.5f, startY + fontSize + gapY, iconSz, iconSz);
                        item.icon.Draw(canvas, iconRect, fgColor);
                    }
                }
            } else {
                const keel::f32 padX = keel::min(4.0f, contentRect.w * 0.12f);
                const keel::f32 gapX = keel::min(5.0f, keel::max(2.0f, contentRect.w * 0.08f));
                const keel::f32 availW = keel::max(0.0f, contentRect.w - padX * 2.0f);
                const bool showBadge = hasBadge && (availW >= iconSz + gapX + badgeDims.width + badgeDims.gap + fontSize * 1.45f);
                const keel::f32 badgeReserve = showBadge ? (badgeDims.gap + badgeDims.width) : 0.0f;
                const keel::f32 availTextW = availW - iconSz - gapX - badgeReserve;

                // When segment is too narrow to show meaningful text beside the icon, auto-collapse to centered icon
                if (availTextW < fontSize * 1.45f) {
                    const Rect iconRect(contentRect.x + (contentRect.w - iconSz) * 0.5f, contentRect.y + (contentRect.h - iconSz) * 0.5f, iconSz, iconSz);
                    item.icon.Draw(canvas, iconRect, fgColor);
                } else {
                    keel::FixedString<256> truncatedLabel;
                    keel::StringRef displayLabel = segText.text;
                    keel::f32 textW = canvas.MeasureText(displayLabel, fontSize).x;
                    if (textW > availTextW + kTextSubpixelTolerance) {
                        truncatedLabel = TextUtil::TruncateWithEllipsis(segText.text, availTextW, fontSize, &canvas);
                        displayLabel = truncatedLabel;
                        textW = keel::min(availTextW, canvas.MeasureText(displayLabel, fontSize).x);
                    }
                    const keel::f32 totalW = iconSz + gapX + textW + badgeReserve;
                    const keel::f32 startX = contentRect.x + keel::max(padX, (contentRect.w - totalW) * 0.5f);
                    const keel::f32 iconY = contentRect.y + (contentRect.h - iconSz) * 0.5f;
                    if (item.iconPlacement == Placement::Trailing) {
                        const Rect textRect(startX, contentRect.y, availTextW, contentRect.h);
                        theme.Painter().DrawControlText(canvas, theme, displayLabel, textRect, fontSize, fgColor, segDisabled, 0.0f, 0.5f);
                        const Rect iconRect(startX + textW + gapX, iconY, iconSz, iconSz);
                        item.icon.Draw(canvas, iconRect, fgColor);
                        if (showBadge) {
                            drawBadgeAt(startX + textW + gapX + iconSz + badgeDims.gap, contentRect.Center().y);
                        }
                    } else {
                        const Rect iconRect(startX, iconY, iconSz, iconSz);
                        item.icon.Draw(canvas, iconRect, fgColor);
                        const Rect textRect(startX + iconSz + gapX, contentRect.y, availTextW, contentRect.h);
                        theme.Painter().DrawControlText(canvas, theme, displayLabel, textRect, fontSize, fgColor, segDisabled, 0.0f, 0.5f);
                        if (showBadge) {
                            drawBadgeAt(startX + iconSz + gapX + textW + badgeDims.gap, contentRect.Center().y);
                        }
                    }
                }
            }
        } else if (hasIcon) {
            const keel::f32 padX = keel::min(4.0f, contentRect.w * 0.12f);
            const bool showBadge = hasBadge && (contentRect.w - padX * 2.0f >= iconSz + badgeDims.gap + badgeDims.width);
            if (showBadge) {
                const keel::f32 totalW = iconSz + badgeDims.gap + badgeDims.width;
                const keel::f32 startX = contentRect.x + (contentRect.w - totalW) * 0.5f;
                const Rect iconRect(startX, contentRect.y + (contentRect.h - iconSz) * 0.5f, iconSz, iconSz);
                item.icon.Draw(canvas, iconRect, fgColor);
                drawBadgeAt(startX + iconSz + badgeDims.gap, contentRect.Center().y);
            } else {
                const Rect iconRect(contentRect.x + (contentRect.w - iconSz) * 0.5f, contentRect.y + (contentRect.h - iconSz) * 0.5f, iconSz, iconSz);
                item.icon.Draw(canvas, iconRect, fgColor);
            }
        } else if (hasText) {
            const keel::f32 padX = keel::min(4.0f, contentRect.w * 0.12f);
            const keel::f32 availW = keel::max(0.0f, contentRect.w - padX * 2.0f);
            const bool showBadge = hasBadge && (availW >= badgeDims.width + badgeDims.gap + fontSize * 1.45f);
            if (showBadge) {
                const keel::f32 availTextW = keel::max(0.0f, availW - badgeDims.width - badgeDims.gap);
                keel::FixedString<256> truncatedLabel;
                keel::StringRef displayLabel = segText.text;
                keel::f32 textW = canvas.MeasureText(displayLabel, fontSize).x;
                if (textW > availTextW + kTextSubpixelTolerance) {
                    truncatedLabel = TextUtil::TruncateWithEllipsis(segText.text, availTextW, fontSize, &canvas);
                    displayLabel = truncatedLabel;
                    textW = keel::min(availTextW, canvas.MeasureText(displayLabel, fontSize).x);
                }
                const keel::f32 totalW = textW + badgeDims.gap + badgeDims.width;
                const keel::f32 startX = contentRect.x + keel::max(padX, (contentRect.w - totalW) * 0.5f);
                const Rect textRect(startX, contentRect.y, availTextW, contentRect.h);
                theme.Painter().DrawControlText(canvas, theme, displayLabel, textRect, fontSize, fgColor, segDisabled, 0.0f, 0.5f);
                drawBadgeAt(startX + textW + badgeDims.gap, contentRect.Center().y);
            } else {
                theme.Painter().DrawControlText(canvas, theme, segText.text, contentRect.Inset(padX, 0.0f), fontSize, fgColor, segDisabled, 0.5f, 0.5f);
            }
        } else if (hasBadge) {
            drawBadgeAt(contentRect.x + (contentRect.w - badgeDims.width) * 0.5f, contentRect.Center().y);
        }

        canvas.PopClip();
    }
}

} // namespace guikit
