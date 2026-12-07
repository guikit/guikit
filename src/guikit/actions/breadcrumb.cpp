#include "guikit/actions/breadcrumb.hpp"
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
struct BreadcrumbData {
    BreadcrumbOptions opts{};
    keel::ArrayRef<BreadcrumbItem> items{};
    keel::usize activeIndex{0};
    bool popupOpen{false};
    keel::i32 hoveredToken{-1};
    keel::i32 pressedToken{-1};
};
} // namespace detail
using detail::BreadcrumbData;

namespace {

struct BreadcrumbPersistentState {
    keel::i32 highlightedPopupRow{-1};
    keel::f32 popupScrollY{0.0f};
};

struct BreadcrumbToken {
    keel::usize itemIndex{0};
    bool isEllipsis{false};
};

ControlSpec EffectiveBreadcrumbControl(const BreadcrumbOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const SelectMetrics& sm = theme.GetSelect(size);
    return Control::FromOptions(
        opts,
        SizeMode::Fit,
        SizeMode::Fit,
        ElementLayout::Stacked,
        sm.labelGap,
        sm.descGap,
        sm.paddingX
    );
}

void BuildBreadcrumbTokens(
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbOptions& opts,
    keel::SmallArray<BreadcrumbToken, 16>& outTokens
) {
    outTokens.clear();
    if (items.empty()) return;

    const bool shouldCollapse = (opts.maxVisibleItems >= 2) &&
                                (items.size() > keel::as<keel::usize>(opts.maxVisibleItems));

    if (!shouldCollapse) {
        outTokens.reserve(items.size());
        for (keel::usize i = 0; i < items.size(); ++i) {
            outTokens.push_back(BreadcrumbToken{.itemIndex = i, .isEllipsis = false});
        }
        return;
    }

    const keel::usize trailingCount = keel::as<keel::usize>(opts.maxVisibleItems - 1);
    outTokens.reserve(1 + 1 + trailingCount);
    outTokens.push_back(BreadcrumbToken{.itemIndex = 0, .isEllipsis = false});
    outTokens.push_back(BreadcrumbToken{.itemIndex = 1, .isEllipsis = true});

    const keel::usize startTrailing = items.size() - trailingCount;
    for (keel::usize i = startTrailing; i < items.size(); ++i) {
        outTokens.push_back(BreadcrumbToken{.itemIndex = i, .isEllipsis = false});
    }
}

keel::f32 MeasureTokenNaturalWidth(
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbToken& token,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
    const keel::f32 padX = keel::max(6.0f, cm.paddingX * 0.65f);

    if (token.isEllipsis) {
        const keel::f32 dotsW = TextUtil::MeasureWidth("...", fontSize, canvas);
        return keel::max(26.0f, dotsW + padX * 1.8f);
    }

    if (token.itemIndex >= items.size()) {
        return padX * 2.0f;
    }

    const BreadcrumbItem& item = items[token.itemIndex];
    const keel::f32 iconGap = 5.0f;
    const keel::f32 badgeGap = 5.0f;
    const keel::f32 badgeFontSize = fontSize * 0.82f;

    keel::f32 contentW = 0.0f;
    if (item.icon.IsValid()) {
        contentW += cm.iconSize;
    }
    if (!item.text.empty()) {
        if (contentW > 0.0f) contentW += iconGap;
        contentW += TextUtil::MeasureWidth(item.text, fontSize, canvas);
    }
    if (!item.badge.empty()) {
        if (contentW > 0.0f) contentW += badgeGap;
        contentW += TextUtil::MeasureWidth(item.badge, badgeFontSize, canvas) + 10.0f;
    }

    return keel::max(cm.defaultHeight * 0.75f, contentW + padX * 2.0f);
}

keel::f32 MeasureSeparatorSlotWidth(UiSize size, const UiTheme& theme) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    return keel::max(14.0f, cm.iconSize * 1.05f);
}

Vec2 MeasureBreadcrumbNaturalBox(
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    keel::SmallArray<BreadcrumbToken, 16> tokens;
    BuildBreadcrumbTokens(items, opts, tokens);

    const keel::f32 sepW = MeasureSeparatorSlotWidth(size, theme);
    keel::f32 totalW = 0.0f;
    for (keel::usize i = 0; i < tokens.size(); ++i) {
        if (i > 0) {
            totalW += sepW;
        }
        totalW += MeasureTokenNaturalWidth(items, tokens[i], size, canvas, theme);
    }

    if (opts.width.IsFixed()) {
        totalW = opts.width.Dp();
    }

    const keel::f32 boxH = opts.height.IsFixed()
        ? opts.height.Dp()
        : cm.defaultHeight;

    return {keel::max(24.0f, totalW), boxH};
}

void ComputeBreadcrumbLayout(
    Rect innerRect,
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::SmallArray<BreadcrumbToken, 16>& outTokens,
    keel::SmallArray<Rect, 16>& outTokenRects,
    keel::SmallArray<Rect, 16>& outSepRects
) {
    BuildBreadcrumbTokens(items, opts, outTokens);
    outTokenRects.clear();
    outSepRects.clear();
    if (outTokens.empty()) return;

    outTokenRects.reserve(outTokens.size());
    outSepRects.reserve(outTokens.size() > 1 ? outTokens.size() - 1 : 0);

    const keel::f32 sepW = MeasureSeparatorSlotWidth(size, theme);
    keel::SmallArray<keel::f32, 16> widths(outTokens.size(), 0.0f);
    keel::f32 totalW = 0.0f;
    for (keel::usize i = 0; i < outTokens.size(); ++i) {
        if (i > 0) totalW += sepW;
        widths[i] = MeasureTokenNaturalWidth(items, outTokens[i], size, canvas, theme);
        totalW += widths[i];
    }

    // Responsive auto-collapse when available innerRect width is narrower than natural trail width
    bool hasEllipsis = false;
    for (const BreadcrumbToken& t : outTokens) {
        if (t.isEllipsis) {
            hasEllipsis = true;
            break;
        }
    }
    if (!hasEllipsis && outTokens.size() >= 3 && innerRect.w > 1.0f && totalW > innerRect.w + 0.5f) {
        BreadcrumbOptions collapsedOpts = opts;
        for (keel::u32 maxVis = keel::as<keel::u32>(outTokens.size() - 1); maxVis >= 2; --maxVis) {
            collapsedOpts.maxVisibleItems = maxVis;
            BuildBreadcrumbTokens(items, collapsedOpts, outTokens);
            widths.assign(outTokens.size(), 0.0f);
            totalW = 0.0f;
            for (keel::usize i = 0; i < outTokens.size(); ++i) {
                if (i > 0) totalW += sepW;
                widths[i] = MeasureTokenNaturalWidth(items, outTokens[i], size, canvas, theme);
                totalW += widths[i];
            }
            if (totalW <= innerRect.w + 0.5f) {
                break;
            }
        }
    }

    keel::f32 effSepW = sepW;
    if (innerRect.w > 1.0f && totalW > innerRect.w + 0.5f && !outTokens.empty()) {
        const keel::f32 totalSepW = (outTokens.size() > 1) ? (keel::as<keel::f32>(outTokens.size() - 1) * sepW) : 0.0f;
        const keel::f32 sumTokW = keel::max(1.0f, totalW - totalSepW);
        if (innerRect.w > totalSepW + keel::as<keel::f32>(outTokens.size()) * 18.0f) {
            const keel::f32 availTokW = innerRect.w - totalSepW;
            const keel::f32 ratio = availTokW / sumTokW;
            for (keel::f32& w : widths) {
                w *= ratio;
            }
        } else {
            const keel::f32 ratio = innerRect.w / keel::max(1.0f, totalW);
            effSepW *= ratio;
            for (keel::f32& w : widths) {
                w *= ratio;
            }
        }
        totalW = innerRect.w;
    }

    keel::f32 curX = innerRect.x;
    for (keel::usize i = 0; i < outTokens.size(); ++i) {
        if (i > 0) {
            outSepRects.emplace_back(curX, innerRect.y, effSepW, innerRect.h);
            curX += effSepW;
        }
        outTokenRects.emplace_back(curX, innerRect.y, widths[i], innerRect.h);
        curX += widths[i];
    }
}

void DrawSeparatorGlyph(
    ICanvas& canvas,
    Rect sepRect,
    BreadcrumbSeparator separator,
    UiSize size,
    const UiTheme& theme,
    Color color
) {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
    const keel::f32 iconSz = keel::round(cm.iconSize * 0.78f);
    const Vec2 center = sepRect.Center();

    switch (separator) {
        case BreadcrumbSeparator::Chevron: {
            const Rect iconR(center.x - iconSz * 0.5f, center.y - iconSz * 0.5f, iconSz, iconSz);
            Icon::ChevronRight().Draw(canvas, iconR, color);
            break;
        }
        case BreadcrumbSeparator::Arrow: {
            const Rect iconR(center.x - iconSz * 0.5f, center.y - iconSz * 0.5f, iconSz, iconSz);
            Icon::ArrowRight().Draw(canvas, iconR, color);
            break;
        }
        case BreadcrumbSeparator::Slash: {
            canvas.DrawTextBox("/", sepRect, fontSize, color, 0.5f, 0.5f);
            break;
        }
        case BreadcrumbSeparator::Dot: {
            const keel::f32 r = 2.2f;
            canvas.DrawRoundRect(Rect(center.x - r, center.y - r, r * 2.0f, r * 2.0f), r, color);
            break;
        }
    }
}

void RenderBreadcrumbPopup(
    ICanvas& canvas,
    Rect popupRect,
    keel::ArrayRef<BreadcrumbItem> collapsedItems,
    keel::i32 activeRow,
    keel::i32 hoveredRow,
    const BreadcrumbOptions& opts,
    UiSize size,
    const UiTheme& theme,
    keel::f32 scrollY
) {
    if (popupRect.w <= 0.0f || popupRect.h <= 0.0f || collapsedItems.empty()) {
        return;
    }

    const SelectMetrics& sm = theme.GetSelect(size);
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const auto& pal = theme.palette;

    // Elevated dropdown card routed through IStylePainter
    theme.Painter().DrawSurface(canvas, theme, SurfacePaintParams{
        .rect = popupRect,
        .role = SurfaceRole::Popup,
        .radius = sm.cornerRadius,
        .bg = pal.surfaceElevated,
        .border = pal.border,
        .borderWidth = 1.0f,
        .elevation = Elevation::Md
    });

    const keel::f32 viewportH = keel::max(0.0f, popupRect.h - 8.0f);
    const keel::f32 totalContentH = keel::as<keel::f32>(collapsedItems.size()) * sm.itemHeight;
    const keel::f32 maxScrollY = keel::max(0.0f, totalContentH - viewportH);
    const keel::f32 clampedScrollY = keel::clamp(scrollY, 0.0f, maxScrollY);
    const keel::f32 itemW = keel::max(0.0f, popupRect.w - 8.0f);
    const Rect itemsClipRect(popupRect.x + 1.0f, popupRect.y + 4.0f, keel::max(0.0f, popupRect.w - 2.0f), viewportH);

    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
    const keel::f32 badgeFontSize = fontSize * 0.82f;
    const keel::f32 iconGap = 6.0f;
    const keel::f32 badgeGap = 8.0f;

    canvas.PushClip(itemsClipRect);

    for (keel::usize i = 0; i < collapsedItems.size(); ++i) {
        const BreadcrumbItem& item = collapsedItems[i];
        const Rect itemRect(
            popupRect.x + 4.0f,
            popupRect.y + 4.0f + keel::as<keel::f32>(i) * sm.itemHeight - clampedScrollY,
            itemW,
            sm.itemHeight
        );
        if (itemRect.Bottom() <= itemsClipRect.y || itemRect.y >= itemsClipRect.Bottom()) {
            continue;
        }

        const bool isSelected = (keel::as<keel::i32>(i) == activeRow);
        const bool isHovered = (keel::as<keel::i32>(i) == hoveredRow);
        const Color baseAccent = (opts.variant != UiVariant::Default)
            ? theme.GetSemanticAccent(opts.variant)
            : pal.accent;
        const Color accentColor = opts.color.HasAny()
            ? theme.ResolveColor(opts.color, isHovered, false, false, baseAccent)
            : baseAccent;

        const bool solidHighlight = theme.Painter().DrawSelectionHighlight(canvas, theme, SelectionPaintParams{
            .rect = itemRect,
            .radius = 4.0f,
            .hovered = isHovered,
            .selected = isSelected
        });

        const Color fgColor = solidHighlight
            ? pal.accentText
            : (isSelected ? accentColor : (isHovered ? pal.textPrimary : pal.textSecondary));

        keel::f32 leftX = itemRect.x + sm.paddingX;
        keel::f32 rightX = itemRect.Right() - sm.paddingX;
        const keel::f32 centerY = itemRect.y + itemRect.h * 0.5f;

        if (isSelected) {
            const keel::f32 checkSz = cm.iconSize;
            rightX -= checkSz;
            const Rect checkRect(rightX, centerY - checkSz * 0.5f, checkSz, checkSz);
            Icon::Check().Draw(canvas, checkRect, solidHighlight ? pal.accentText : accentColor);
            rightX -= 6.0f;
        }

        if (!item.badge.empty()) {
            const keel::f32 badgeW = TextUtil::MeasureWidth(item.badge, badgeFontSize, &canvas) + 10.0f;
            const keel::f32 badgeH = badgeFontSize + 5.0f;
            rightX -= badgeW;
            const Rect badgeR(rightX, centerY - badgeH * 0.5f, badgeW, badgeH);
            const Color badgeBg = isSelected ? accentColor.WithAlphaF(0.25f) : pal.surfaceHover;
            const Color badgeFg = solidHighlight ? pal.accentText : (item.badge.color.HasAny()
                ? theme.ResolveTextColor(item.badge, UiVariant::Secondary, false, isHovered, isSelected)
                : (isSelected ? accentColor : pal.textSecondary));
            theme.Painter().DrawBadge(canvas, theme, badgeR, badgeBg, Color::Transparent(), 0.0f, 4.0f);
            canvas.DrawTextBox(item.badge.text, badgeR, badgeFontSize, badgeFg, 0.5f, 0.5f);
            rightX -= badgeGap;
        }

        if (item.icon.IsValid()) {
            const Rect iconR(leftX, centerY - cm.iconSize * 0.5f, cm.iconSize, cm.iconSize);
            item.icon.Draw(canvas, iconR, solidHighlight ? pal.accentText : (isSelected ? accentColor : fgColor));
            leftX += cm.iconSize + iconGap;
        }

        if (!item.text.empty() && rightX > leftX) {
            const Rect textR(leftX, itemRect.y, rightX - leftX, itemRect.h);
            const Color lblFg = solidHighlight ? pal.accentText : (item.text.color.HasAny()
                ? theme.ResolveTextColor(item.text, UiVariant::Default, false, isHovered, isSelected)
                : (isSelected ? accentColor : pal.textPrimary));
            canvas.DrawTextBox(item.text.text, textR, fontSize, lblFg, 0.0f, 0.5f);
        }
    }

    canvas.PopClip();
}

} // namespace

Vec2 detail::Breadcrumb::Measure(
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) {
    const Vec2 boxDims = MeasureBreadcrumbNaturalBox(items, opts, size, canvas, theme);
    const ControlSpec ctrl = EffectiveBreadcrumbControl(opts, size, theme);
    return Control::Measure(boxDims, ctrl, theme);
}

Response detail::Breadcrumb::Run(
    Context& ctx,
    keel::usize& activeIndex,
    keel::ArrayRef<keel::StringRef> items,
    const BreadcrumbOptions& opts,
    keel::SourceLocation loc
) {
    BreadcrumbItem* richItems = ctx.GetArena().create_array<BreadcrumbItem>(items.size());
    for (keel::usize i = 0; i < items.size(); ++i) {
        richItems[i].text = ctx.String(items[i]);
    }
    return Run(ctx, activeIndex, keel::ArrayRef<BreadcrumbItem>(richItems, items.size()), opts, loc);
}

Response detail::Breadcrumb::Run(
    Context& ctx,
    keel::i32& activeIndex,
    keel::ArrayRef<keel::StringRef> items,
    const BreadcrumbOptions& opts,
    keel::SourceLocation loc
) {
    keel::usize idx = (activeIndex >= 0) ? keel::as<keel::usize>(activeIndex) : 0;
    Response res = Run(ctx, idx, items, opts, loc);
    if (res.changed) {
        activeIndex = keel::as<keel::i32>(idx);
    }
    return res;
}

Response detail::Breadcrumb::Run(
    Context& ctx,
    keel::i32& activeIndex,
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbOptions& opts,
    keel::SourceLocation loc
) {
    keel::usize idx = (activeIndex >= 0) ? keel::as<keel::usize>(activeIndex) : 0;
    Response res = Run(ctx, idx, items, opts, loc);
    if (res.changed) {
        activeIndex = keel::as<keel::i32>(idx);
    }
    return res;
}

Response detail::Breadcrumb::Run(
    Context& ctx,
    keel::usize& activeIndex,
    keel::ArrayRef<BreadcrumbItem> items,
    const BreadcrumbOptions& opts,
    keel::SourceLocation loc
) {
    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiTheme theme = ctx.GetTheme();
    ICanvas* canvas = ctx.GetCanvas();

    auto& state = ctx.GetOrCreatePersistentState<BreadcrumbPersistentState>(id);
    const bool wasOpen = ctx.IsPopupOpen(id);

    BreadcrumbOptions optsCopy = opts;

    ctx.RegisterFocusable(id, effectiveDisabled);
    Response res = ctx.Interact(id);

    keel::usize currIndex = items.empty() ? 0 : keel::min(activeIndex, items.size() - 1);

    const Rect prevBounds = ctx.GetPrevFrameBounds(id);
    const Rect innerBounds = prevBounds;

    keel::SmallArray<BreadcrumbToken, 16> tokens;
    keel::SmallArray<Rect, 16> tokenRects;
    keel::SmallArray<Rect, 16> sepRects;
    ComputeBreadcrumbLayout(innerBounds, items, optsCopy, activeSize, canvas, theme, tokens, tokenRects, sepRects);

    keel::i32 ellipsisTokenIdx = -1;
    keel::SmallArray<keel::usize, 16> collapsedIndices;
    for (keel::usize i = 0; i < tokens.size(); ++i) {
        if (tokens[i].isEllipsis) {
            ellipsisTokenIdx = keel::as<keel::i32>(i);
            const keel::usize startCollapsed = (i > 0) ? (tokens[i - 1].itemIndex + 1) : 0;
            const keel::usize endCollapsed = (i + 1 < tokens.size()) ? tokens[i + 1].itemIndex : items.size();
            for (keel::usize idx = startCollapsed; idx < endCollapsed && idx < items.size(); ++idx) {
                collapsedIndices.push_back(idx);
            }
            break;
        }
    }

    keel::i32 hoveredToken = -1;
    keel::i32 pressedToken = -1;
    bool isOpen = wasOpen;
    bool wantOpen = false;
    bool wantClose = false;

    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
        if (wasOpen) {
            wantClose = true;
        }
    } else {
        if (wasOpen && (ellipsisTokenIdx < 0 || collapsedIndices.empty())) {
            wantClose = true;
        }

        const Vec2 mouse = ctx.GetMousePos();
        if (res.hovered || res.pressed || res.clicked) {
            for (keel::usize i = 0; i < tokenRects.size(); ++i) {
                if (tokenRects[i].Contains(mouse)) {
                    hoveredToken = keel::as<keel::i32>(i);
                    if (res.pressed) {
                        pressedToken = keel::as<keel::i32>(i);
                    }
                    break;
                }
            }
        }

        if (res.clicked) {
            ctx.RequestFocus(id);
            if (hoveredToken >= 0 && keel::as<keel::usize>(hoveredToken) < tokens.size()) {
                const BreadcrumbToken& tok = tokens[keel::as<keel::usize>(hoveredToken)];
                if (tok.isEllipsis) {
                    if (wasOpen) {
                        wantClose = true;
                    } else if (!collapsedIndices.empty()) {
                        wantOpen = true;
                    }
                    ctx.RequestRepaint(3);
                } else if (tok.itemIndex < items.size()) {
                    if (wasOpen) {
                        wantClose = true;
                    }
                    if (currIndex != tok.itemIndex) {
                        currIndex = tok.itemIndex;
                        activeIndex = currIndex;
                        res.changed = true;
                    }
                    ctx.RequestRepaint(3);
                }
            } else if (wasOpen) {
                wantClose = true;
            }
        }
    }

    if (wantClose) {
        ctx.ClosePopup();
        isOpen = false;
        state.highlightedPopupRow = -1;
    } else if (wantOpen && !collapsedIndices.empty()) {
        isOpen = true;
        state.popupScrollY = 0.0f;
        state.highlightedPopupRow = 0;
        for (keel::usize r = 0; r < collapsedIndices.size(); ++r) {
            if (collapsedIndices[r] == currIndex) {
                state.highlightedPopupRow = keel::as<keel::i32>(r);
                break;
            }
        }
    }

    const SelectMetrics& sm = theme.GetSelect(activeSize);
    const ComponentMetrics& cm = theme.GetMetrics(activeSize);
    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, activeSize);
    const keel::f32 badgeFontSize = fontSize * 0.82f;
    const keel::f32 iconGap = 6.0f;
    const keel::f32 badgeGap = 8.0f;

    if (isOpen && !collapsedIndices.empty()) {
        keel::f32 maxRowW = 140.0f;
        for (keel::usize origIdx : collapsedIndices) {
            const BreadcrumbItem& item = items[origIdx];
            keel::f32 w = sm.paddingX * 2.0f;
            if (item.icon.IsValid()) {
                w += cm.iconSize + iconGap;
            }
            if (!item.text.empty()) {
                w += TextUtil::MeasureWidth(item.text, fontSize, canvas);
            }
            if (!item.badge.empty()) {
                w += badgeGap + TextUtil::MeasureWidth(item.badge, badgeFontSize, canvas) + 10.0f;
            }
            if (origIdx == currIndex) {
                w += cm.iconSize + 8.0f;
            }
            maxRowW = keel::max(maxRowW, w);
        }

        const keel::f32 popupW = maxRowW + 8.0f;
        const keel::usize visibleRows = keel::min<keel::usize>(collapsedIndices.size(), 8);
        keel::f32 popupH = keel::as<keel::f32>(visibleRows) * sm.itemHeight + 8.0f;
        const Rect anchorRect = (ellipsisTokenIdx >= 0 && keel::as<keel::usize>(ellipsisTokenIdx) < tokenRects.size())
            ? tokenRects[keel::as<keel::usize>(ellipsisTokenIdx)]
            : prevBounds;
        keel::f32 popupX = anchorRect.x;
        keel::f32 popupY = anchorRect.Bottom() + 4.0f;

        const Rect vp = ctx.GetPopupViewportRect();
        if (vp.h > 0.0f) {
            const keel::f32 availDown = vp.Bottom() - popupY - 6.0f;
            const keel::f32 availUp = anchorRect.y - 4.0f - (vp.y + 6.0f);
            if (popupY + popupH > vp.Bottom() - 6.0f && availUp > availDown) {
                popupY = keel::max(vp.y + 6.0f, anchorRect.y - 4.0f - popupH);
                popupH = keel::clamp(anchorRect.y - 4.0f - popupY, keel::min(sm.itemHeight + 8.0f, vp.h - 8.0f), popupH);
            } else if (popupY + popupH > vp.Bottom() - 6.0f) {
                popupH = keel::max(keel::min(sm.itemHeight + 8.0f, vp.h - 8.0f), availDown);
                popupY = keel::clamp(popupY, vp.y + 4.0f, keel::max(vp.y + 4.0f, vp.Bottom() - popupH - 4.0f));
            }
        }
        if (vp.w > 0.0f) {
            popupX = keel::clamp(popupX, vp.x + 4.0f, keel::max(vp.x + 4.0f, vp.Right() - popupW - 4.0f));
        }

        ctx.OpenPopup(id, Rect(popupX, popupY, popupW, popupH));
    } else if (isOpen) {
        ctx.ClosePopup();
        isOpen = false;
    }

    keel::i32 hoveredPopupRow = -1;
    if (isOpen && wasOpen && !effectiveDisabled && !collapsedIndices.empty()) {
        auto hitScope = ctx.ScopedOverlayHitCheck(id);
        const Rect popupRect = ctx.GetOpenPopupRect();
        const Vec2 mouse = ctx.GetMousePos();
        const keel::f32 viewportH = keel::max(0.0f, popupRect.h - 8.0f);
        const keel::f32 totalContentH = keel::as<keel::f32>(collapsedIndices.size()) * sm.itemHeight;
        const keel::f32 maxScrollY = keel::max(0.0f, totalContentH - viewportH);
        state.popupScrollY = keel::clamp(state.popupScrollY, 0.0f, maxScrollY);

        if (maxScrollY > 0.5f && popupRect.Contains(mouse)) {
            const Vec2 wheel = ctx.GetMouseWheel();
            if (wheel.y != 0.0f || wheel.x != 0.0f) {
                const ScrollbarMetrics& sbm = theme.GetScrollbar(activeSize);
                state.popupScrollY = keel::clamp(state.popupScrollY - wheel.y * sbm.scrollStep, 0.0f, maxScrollY);
                ctx.ConsumeMouseWheel();
            }
        }

        const keel::f32 itemW = keel::max(0.0f, popupRect.w - 8.0f);
        const Rect itemsViewport(popupRect.x + 4.0f, popupRect.y + 4.0f, itemW, viewportH);
        if (itemsViewport.Contains(mouse)) {
            for (keel::usize r = 0; r < collapsedIndices.size(); ++r) {
                const Rect itemRect(
                    popupRect.x + 4.0f,
                    popupRect.y + 4.0f + keel::as<keel::f32>(r) * sm.itemHeight - state.popupScrollY,
                    itemW,
                    sm.itemHeight
                );
                if (itemRect.Bottom() <= itemsViewport.y || itemRect.y >= itemsViewport.Bottom()) {
                    continue;
                }
                if (itemRect.Contains(mouse)) {
                    hoveredPopupRow = keel::as<keel::i32>(r);
                    state.highlightedPopupRow = hoveredPopupRow;
                    if (ctx.IsMouseReleased()) {
                        const keel::usize chosenIdx = collapsedIndices[r];
                        if (currIndex != chosenIdx) {
                            currIndex = chosenIdx;
                            activeIndex = currIndex;
                            res.changed = true;
                        }
                        ctx.RequestFocus(id);
                        ctx.ClosePopup();
                        isOpen = false;
                        ctx.ConsumeMouseClick();
                        ctx.RequestRepaint(3);
                        break;
                    }
                }
            }
        }

        if (isOpen) {
            if (ctx.ConsumeAction(KeyAction::Cancel)) {
                ctx.ClosePopup();
                isOpen = false;
                ctx.RequestFocus(id);
            } else if (ctx.ConsumeAction(KeyAction::Confirm) || ctx.ConsumeKey(Key::Space)) {
                if (state.highlightedPopupRow >= 0 &&
                    keel::as<keel::usize>(state.highlightedPopupRow) < collapsedIndices.size()) {
                    const keel::usize chosenIdx = collapsedIndices[keel::as<keel::usize>(state.highlightedPopupRow)];
                    if (currIndex != chosenIdx) {
                        currIndex = chosenIdx;
                        activeIndex = currIndex;
                        res.changed = true;
                    }
                }
                ctx.ClosePopup();
                isOpen = false;
                ctx.RequestFocus(id);
                ctx.RequestRepaint(3);
            } else if (ctx.ConsumeKey(Key::Down)) {
                const keel::i32 nextRow = keel::clamp(
                    state.highlightedPopupRow + 1,
                    0,
                    keel::as<keel::i32>(collapsedIndices.size()) - 1
                );
                state.highlightedPopupRow = nextRow;
            } else if (ctx.ConsumeKey(Key::Up)) {
                const keel::i32 prevRow = keel::clamp(
                    (state.highlightedPopupRow <= 0) ? 0 : (state.highlightedPopupRow - 1),
                    0,
                    keel::as<keel::i32>(collapsedIndices.size()) - 1
                );
                state.highlightedPopupRow = prevRow;
            }
        }
    } else if (!effectiveDisabled && ctx.IsFocused(id) && !items.empty()) {
        // Keyboard navigation along the trail when dropdown is closed
        if (ctx.ConsumeKey(Key::Right) || ctx.ConsumeKey(Key::Down)) {
            if (currIndex + 1 < items.size()) {
                ++currIndex;
                activeIndex = currIndex;
                res.changed = true;
            }
        } else if (ctx.ConsumeKey(Key::Left) || ctx.ConsumeKey(Key::Up)) {
            if (currIndex > 0) {
                --currIndex;
                activeIndex = currIndex;
                res.changed = true;
            }
        } else if (ctx.ConsumeKey(Key::Home)) {
            if (currIndex != 0) {
                currIndex = 0;
                activeIndex = 0;
                res.changed = true;
            }
        } else if (ctx.ConsumeKey(Key::End)) {
            if (currIndex != items.size() - 1) {
                currIndex = items.size() - 1;
                activeIndex = currIndex;
                res.changed = true;
            }
        }
    }

    if (res.hovered && !isOpen && !optsCopy.tooltip.empty()) {
        ctx.SetTooltip(optsCopy.tooltip, prevBounds);
    }

    const ControlSpec ctrl = EffectiveBreadcrumbControl(optsCopy, activeSize, theme);

    Node* node = ctx.CreateNode(NodeType::Breadcrumb, id);

    optsCopy.tooltip = ctx.AllocText(optsCopy.tooltip);
    BreadcrumbItem* arenaItems = ctx.GetArena().create_array<BreadcrumbItem>(items.size());
    keel::u64 itemsHash = 0;
    for (keel::usize i = 0; i < items.size(); ++i) {
        arenaItems[i] = items[i];
        arenaItems[i].text = ctx.AllocText(items[i].text);
        arenaItems[i].badge = ctx.AllocText(items[i].badge);
        if (!arenaItems[i].icon.GetPath().empty()) {
            arenaItems[i].icon = arenaItems[i].icon.WithPath(ctx.AllocString(arenaItems[i].icon.GetPath()));
        }
        keel::hash_append(itemsHash,
            arenaItems[i].text,
            arenaItems[i].icon,
            arenaItems[i].badge
        );
    }

    if (isOpen && !collapsedIndices.empty()) {
        const Rect currentPopupRect = ctx.GetOpenPopupRect();
        const keel::f32 popupScrollY = state.popupScrollY;
        const keel::i32 effectiveHoveredRow = (hoveredPopupRow >= 0) ? hoveredPopupRow : state.highlightedPopupRow;
        keel::i32 activePopupRow = -1;
        BreadcrumbItem* popupItems = ctx.GetArena().create_array<BreadcrumbItem>(collapsedIndices.size());
        for (keel::usize r = 0; r < collapsedIndices.size(); ++r) {
            const keel::usize origIdx = collapsedIndices[r];
            if (origIdx == currIndex) {
                activePopupRow = keel::as<keel::i32>(r);
            }
            popupItems[r] = arenaItems[origIdx];
        }

        ctx.SetOpenPopupVisualHash(keel::hash_args(
            currentPopupRect.x,
            currentPopupRect.y,
            currentPopupRect.w,
            currentPopupRect.h,
            activePopupRow,
            effectiveHoveredRow,
            popupScrollY,
            collapsedIndices.size(),
            itemsHash
        ));

        BreadcrumbOptions popupOpts = optsCopy;
        const keel::ArrayRef<BreadcrumbItem> constPopupItems(popupItems, collapsedIndices.size());
        ctx.RegisterOverlay([currentPopupRect, constPopupItems, activePopupRow, effectiveHoveredRow, popupOpts, activeSize, theme, popupScrollY](ICanvas& c) {
            RenderBreadcrumbPopup(
                c,
                currentPopupRect,
                constPopupItems,
                activePopupRow,
                effectiveHoveredRow,
                popupOpts,
                activeSize,
                theme,
                popupScrollY
            );
        });
    }

    auto* data = ctx.AllocPayload<BreadcrumbData>();
    data->opts = optsCopy;
    data->items = keel::ArrayRef<BreadcrumbItem>(arenaItems, items.size());
    data->activeIndex = currIndex;
    data->popupOpen = isOpen;
    data->hoveredToken = hoveredToken;
    data->pressedToken = pressedToken;

    node->SetPayload(data);
    node->visualHash = keel::hash_args(
        itemsHash,
        currIndex,
        isOpen,
        hoveredToken,
        pressedToken,
        keel::as<keel::u8>(optsCopy.separator),
        optsCopy.maxVisibleItems,
        optsCopy.width,
        optsCopy.height,
        optsCopy.minWidth.value_or(0.0f),
        optsCopy.maxWidth.value_or(0.0f),
        optsCopy.minHeight.value_or(0.0f),
        optsCopy.maxHeight.value_or(0.0f),
        keel::as<keel::u8>(optsCopy.variant),
        optsCopy.color
    );

    node->measureFn = [](const Node* n, keel::f32 /*availableWidth*/, ICanvas* c, const UiTheme& t) noexcept -> Vec2 {
        const auto* d = n->As<BreadcrumbData>();
        if (!d) return {0.0f, 0.0f};
        return detail::Breadcrumb::Measure(d->items, d->opts, n->uiSize, c, t);
    };
    node->renderFn = &detail::Breadcrumb::Render;
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->active = res.pressed;
    node->focused = ctx.IsFocusVisible(id);

    Control::SetupNode(ctx, node, ctrl);


    return res;
}

void detail::Breadcrumb::Render(
    const Node* node,
    ICanvas& canvas,
    const UiTheme& theme
) {
    if (!node) return;
    const auto* d = node->As<BreadcrumbData>();
    if (!d) return;

    const Rect bounds = node->computedRect;
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) return;

    const UiSize size = node->uiSize;
    const bool disabled = node->disabled;
    const bool focused = node->focused;
    const ComponentMetrics& cm = theme.GetMetrics(size);
    const auto& pal = theme.palette;

    const Rect innerRect = bounds;

    if (d->items.empty()) return;

    keel::SmallArray<BreadcrumbToken, 16> tokens;
    keel::SmallArray<Rect, 16> tokenRects;
    keel::SmallArray<Rect, 16> sepRects;
    ComputeBreadcrumbLayout(innerRect, d->items, d->opts, size, &canvas, theme, tokens, tokenRects, sepRects);

    canvas.PushClip(bounds);

    // 1. Render separators between tokens
    const Color sepColor = disabled ? pal.textDisabled : pal.textMuted;
    for (const Rect& sr : sepRects) {
        DrawSeparatorGlyph(canvas, sr, d->opts.separator, size, theme, sepColor);
    }

    // 2. Render tokens (items & interactive "..." dropdown trigger pill)
    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
    const keel::f32 badgeFontSize = fontSize * 0.82f;
    const keel::f32 pillRadius = keel::max(4.0f, cm.cornerRadius * 0.85f);
    const keel::f32 pillInsetY = keel::max(2.0f, innerRect.h * 0.10f);

    for (keel::usize i = 0; i < tokens.size(); ++i) {
        const BreadcrumbToken& tok = tokens[i];
        const Rect tr = tokenRects[i];
        const Rect pillRect(tr.x, tr.y + pillInsetY, tr.w, keel::max(0.0f, tr.h - pillInsetY * 2.0f));

        const bool isHovered = !disabled && (d->hoveredToken == keel::as<keel::i32>(i));
        const bool isPressed = !disabled && (d->pressedToken == keel::as<keel::i32>(i));
        const bool isActiveItem = !tok.isEllipsis && (tok.itemIndex == d->activeIndex);

        const bool hasAccentOverride = d->opts.color.HasAny() || (d->opts.variant != UiVariant::Default);
        const Color baseAccent = (d->opts.variant != UiVariant::Default)
            ? theme.GetSemanticAccent(d->opts.variant)
            : pal.accent;
        const Color accentColor = d->opts.color.HasAny()
            ? theme.ResolveColor(d->opts.color, isHovered, isPressed, disabled, baseAccent)
            : baseAccent;

        if (tok.isEllipsis) {
            const bool isOpenTrigger = d->popupOpen && !disabled;
            const Color pillBg = isOpenTrigger
                ? accentColor.WithAlphaF(0.20f)
                : (isPressed ? pal.surfaceActive : (isHovered ? pal.surfaceHover : pal.surfaceHover.WithAlphaF(0.55f)));
            const Color pillBorder = isOpenTrigger
                ? accentColor.WithAlphaF(0.65f)
                : (isHovered ? pal.borderHover : pal.borderSubtle);
            theme.Painter().DrawFrame(canvas, theme, FrameKind::ToolbarButton, FramePaintParams{
                .rect = pillRect,
                .radius = pillRadius,
                .bg = pillBg,
                .border = pillBorder,
                .borderWidth = 1.0f,
                .hovered = isHovered,
                .pressed = isPressed,
                .active = isOpenTrigger,
                .disabled = disabled,
                .accent = accentColor
            });

            const Color dotsCol = disabled
                ? pal.textDisabled
                : (isOpenTrigger ? accentColor : (isHovered ? pal.textPrimary : pal.textSecondary));
            theme.Painter().DrawControlText(canvas, theme, "...", pillRect, fontSize, dotsCol, disabled, 0.5f, 0.5f);
            continue;
        }

        if (tok.itemIndex >= d->items.size()) continue;
        const BreadcrumbItem& item = d->items[tok.itemIndex];

        // Pill background for active or hovered breadcrumb item
        if (isActiveItem) {
            const Color activeFill = hasAccentOverride
                ? accentColor.WithAlphaF(disabled ? 0.10f : (isHovered ? 0.24f : 0.16f))
                : pal.accent.WithAlphaF(disabled ? 0.10f : (isHovered ? 0.22f : 0.14f));
            const Color activeStroke = (focused && !disabled)
                ? pal.focusRing
                : accentColor.WithAlphaF(disabled ? 0.20f : 0.45f);
            theme.Painter().DrawFrame(canvas, theme, FrameKind::ToolbarButton, FramePaintParams{
                .rect = pillRect,
                .radius = pillRadius,
                .bg = activeFill,
                .border = activeStroke,
                .borderWidth = 1.0f,
                .hovered = isHovered,
                .pressed = isPressed,
                .active = true,
                .focused = focused && !disabled,
                .disabled = disabled,
                .accent = accentColor
            });
        } else if (isHovered || isPressed) {
            const Color hovFill = isPressed ? pal.surfaceActive : pal.surfaceHover;
            theme.Painter().DrawFrame(canvas, theme, FrameKind::ToolbarButton, FramePaintParams{
                .rect = pillRect,
                .radius = pillRadius,
                .bg = hovFill,
                .hovered = isHovered,
                .pressed = isPressed,
                .disabled = disabled,
                .accent = accentColor
            });
        }

        Color fgColor = disabled
            ? pal.textDisabled
            : (isActiveItem
                ? (hasAccentOverride ? accentColor : pal.textPrimary)
                : (isHovered ? pal.textPrimary : pal.textSecondary));

        const keel::f32 iconGap = 5.0f;
        const keel::f32 badgeGap = 5.0f;
        const keel::f32 padX = keel::min(keel::max(4.0f, cm.paddingX * 0.55f), tr.w * 0.14f);
        const keel::f32 availW = keel::max(0.0f, tr.w - padX * 2.0f);

        const bool hasIcon = item.icon.IsValid() && (availW >= cm.iconSize * 0.85f);
        keel::f32 badgeW = 0.0f;
        if (!item.badge.empty()) {
            badgeW = TextUtil::MeasureWidth(item.badge, badgeFontSize, &canvas) + 10.0f;
        }
        const bool showBadge = !item.badge.empty() &&
            (availW >= (hasIcon ? cm.iconSize + iconGap : 0.0f) + badgeW + (!item.text.empty() ? fontSize * 1.8f + badgeGap : 0.0f));

        const keel::f32 fixedW = (hasIcon ? cm.iconSize : 0.0f) + (showBadge ? badgeW + badgeGap : 0.0f);
        const keel::f32 availLabelW = keel::max(0.0f, availW - fixedW - ((hasIcon && !item.text.empty()) ? iconGap : 0.0f));
        const bool showLabel = !item.text.empty() && (!hasIcon || availLabelW >= fontSize * 1.1f);

        keel::StringRef displayLabel{};
        keel::FixedString<256> truncatedLabel;
        keel::f32 labelW = 0.0f;
        if (showLabel) {
            displayLabel = item.text.text;
            labelW = TextUtil::MeasureWidth(item.text, fontSize, &canvas);
            if (labelW > availLabelW + 0.5f && availLabelW > 0.0f) {
                truncatedLabel = TextUtil::TruncateWithEllipsis(displayLabel, availLabelW, fontSize, &canvas);
                displayLabel = truncatedLabel.as_ref();
                labelW = keel::min(availLabelW, canvas.MeasureText(displayLabel, fontSize).x);
            }
        }

        keel::f32 contentW = 0.0f;
        if (hasIcon) {
            contentW += cm.iconSize;
        }
        if (showLabel) {
            if (contentW > 0.0f) contentW += iconGap;
            contentW += labelW;
        }
        if (showBadge) {
            if (contentW > 0.0f) contentW += badgeGap;
            contentW += badgeW;
        }

        keel::f32 curX = tr.x + keel::max(padX, (tr.w - contentW) * 0.5f);
        const keel::f32 centerY = tr.y + tr.h * 0.5f;

        if (hasIcon) {
            const Rect iconR(curX, centerY - cm.iconSize * 0.5f, cm.iconSize, cm.iconSize);
            item.icon.Draw(canvas, iconR, isActiveItem ? accentColor : fgColor);
            curX += cm.iconSize + (showLabel ? iconGap : 0.0f);
        }

        if (showLabel) {
            const Rect textR(curX, tr.y, labelW + 2.0f, tr.h);
            const Color effLblFg = item.text.color.HasAny()
                ? theme.ResolveTextColor(item.text, UiVariant::Default, disabled, isHovered, isActiveItem)
                : fgColor;
            theme.Painter().DrawControlText(canvas, theme, displayLabel, textR, fontSize, effLblFg, disabled, 0.0f, 0.5f);
            curX += labelW;
        }

        if (showBadge) {
            if (hasIcon || showLabel) curX += badgeGap;
            const keel::f32 badgeH = badgeFontSize + 5.0f;
            const Rect badgeR(curX, centerY - badgeH * 0.5f, badgeW, badgeH);
            const Color badgeBg = isActiveItem ? accentColor.WithAlphaF(0.25f) : pal.surfaceHover;
            const Color badgeFg = item.badge.color.HasAny()
                ? theme.ResolveTextColor(item.badge, UiVariant::Secondary, disabled, isHovered, isActiveItem)
                : (isActiveItem ? accentColor : pal.textSecondary);
            theme.Painter().DrawBadge(canvas, theme, badgeR, badgeBg, Color::Transparent(), 0.0f, 4.0f);
            canvas.DrawTextBox(item.badge.text, badgeR, badgeFontSize, badgeFg, 0.5f, 0.5f);
        }
    }

    canvas.PopClip();
}

} // namespace guikit
