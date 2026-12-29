#include "select_internal.hpp"
#include "guikit/engine/control.hpp"
#include "keel/utf8.h"

namespace guikit {

using detail::select_impl::SelectChipVisual;
using detail::select_impl::SelectData;

namespace detail::select_impl {

ControlSpec EffectiveSelectControl(const SelectOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const SelectMetrics& m = theme.GetSelect(size);
    return Control::FromOptions(
        opts,
        SizeMode::Stretch,
        SizeMode::Fit,
        ElementLayout::Stacked,
        m.labelGap,
        m.descGap,
        m.paddingX
    );
}

Vec2 MeasureSelectBox(const SelectOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const SelectMetrics& m = theme.GetSelect(size);
    const ControlSpec ctrl = EffectiveSelectControl(opts, size, theme);
    const bool hasExplicitDpW = ctrl.width.IsFixed();
    keel::f32 boxW = hasExplicitDpW ? ctrl.width.Dp() : m.defaultWidth;
    if (ctrl.minWidth.has_value()) {
        boxW = keel::max(*ctrl.minWidth, boxW);
    } else if (!hasExplicitDpW) {
        boxW = keel::max(m.minWidth, boxW);
    } else {
        boxW = keel::max(m.defaultHeight, boxW);
    }
    return {boxW, m.defaultHeight};
}

keel::usize SnapToUtf8CodepointBoundary(keel::StringRef text, keel::usize idx) noexcept {
    return keel::utf8_clamp_boundary(text, idx);
}

bool FindCaseInsensitiveSubstring(
    keel::StringRef haystack,
    keel::StringRef needle,
    keel::usize& outBytePos,
    keel::usize& outByteLen
) noexcept {
    return TextUtil::FindCaseInsensitive(haystack, needle, outBytePos, outByteLen);
}

bool ContainsCaseInsensitive(keel::StringRef haystack, keel::StringRef needle) noexcept {
    keel::usize pos = 0;
    keel::usize len = 0;
    return FindCaseInsensitiveSubstring(haystack, needle, pos, len);
}

bool MatchesSelectFilter(const SelectItem& item, keel::StringRef query) noexcept {
    if (query.empty()) {
        return true;
    }
    if (ContainsCaseInsensitive(item.text.text, query)) {
        return true;
    }
    if (!item.prefix.text.empty() && ContainsCaseInsensitive(item.prefix.text.text, query)) {
        return true;
    }
    if (!item.suffix.text.empty() && ContainsCaseInsensitive(item.suffix.text.text, query)) {
        return true;
    }
    return false;
}


SelectPopupLayout ResolveSelectPopupLayout(
    Rect popupRect,
    keel::f32 totalContentH,
    UiSize size,
    const UiTheme& theme
) noexcept {
    const SelectMetrics& m = theme.GetSelect(size);
    const ScrollbarMetrics& sm = theme.GetScrollbar(size);

    SelectPopupLayout layout{};
    layout.outerPadX = kSelectPopupOuterPadX;
    layout.outerPadY = kSelectPopupOuterPadY;
    layout.popInset = (theme.Painter().GetChromeMetrics(theme).frameBevelInset > 0.0f)
        ? 1.0f
        : theme.Painter().GetSurfaceFrameInset(theme, SurfaceRole::Popup, 1.0f);
    layout.viewportH = keel::max(0.0f, popupRect.h - layout.outerPadY * 2.0f);
    layout.maxScrollY = keel::max(0.0f, totalContentH - layout.viewportH);
    layout.hasScrollbar = (layout.maxScrollY > 0.5f);
    layout.rightPad = layout.hasScrollbar
        ? (keel::max(layout.outerPadX, layout.popInset + 1.0f) + sm.gutter)
        : layout.outerPadX;
    layout.innerPadX = keel::max(4.0f, m.paddingX - layout.outerPadX);
    layout.itemW = keel::max(0.0f, popupRect.w - layout.outerPadX - layout.rightPad);
    return layout;
}

Rect ComputeSelectPopupRect(
    Rect boxRect,
    keel::f32 fallbackW,
    keel::f32 maxPopupRowContentW,
    keel::f32 emptyTextW,
    bool showEmptyState,
    keel::usize rowCount,
    const SelectOptions& opts,
    UiSize size,
    const UiTheme& theme,
    Rect viewport
) noexcept {
    const SelectMetrics& m = theme.GetSelect(size);

    const keel::usize clampedRows = keel::max<keel::usize>(1, rowCount);
    const keel::usize visibleCount = (opts.maxVisibleItems.has_value() && *opts.maxVisibleItems > 0)
        ? keel::min(clampedRows, keel::as<keel::usize>(*opts.maxVisibleItems))
        : clampedRows;
    const keel::f32 totalContentH = keel::as<keel::f32>(clampedRows) * m.itemHeight;
    const keel::f32 contentH = keel::as<keel::f32>(visibleCount) * m.itemHeight + kSelectPopupOuterPadY * 2.0f;
    keel::f32 popupH = contentH;
    keel::f32 popupX = boxRect.x;
    keel::f32 popupY = boxRect.y + boxRect.h + 4.0f;

    if (viewport.h > 0.0f) {
        const keel::f32 availDown = viewport.Bottom() - popupY - 6.0f;
        const keel::f32 availUp = boxRect.y - 4.0f - (viewport.y + 6.0f);
        if (popupY + popupH > viewport.Bottom() - 6.0f && availUp > availDown) {
            popupY = keel::max(viewport.y + 6.0f, boxRect.y - 4.0f - popupH);
            popupH = keel::clamp(boxRect.y - 4.0f - popupY, keel::min(m.itemHeight + 8.0f, viewport.h - 8.0f), popupH);
        } else if (popupY + popupH > viewport.Bottom() - 6.0f) {
            popupH = keel::max(keel::min(m.itemHeight + 8.0f, viewport.h - 8.0f), availDown);
            popupY = keel::clamp(popupY, viewport.y + 4.0f, keel::max(viewport.y + 4.0f, viewport.Bottom() - popupH - 4.0f));
        }
    }

    const SelectPopupLayout layout = ResolveSelectPopupLayout(
        Rect(popupX, popupY, 0.0f, popupH),
        totalContentH,
        size,
        theme
    );

    keel::f32 naturalPopupW = 0.0f;
    if (maxPopupRowContentW > 0.0f) {
        naturalPopupW = layout.outerPadX + layout.innerPadX + maxPopupRowContentW + layout.innerPadX + layout.rightPad + 1.0f;
    }
    if (showEmptyState && emptyTextW > 0.0f) {
        const keel::f32 emptyPadX = layout.outerPadX + layout.innerPadX;
        naturalPopupW = keel::max(naturalPopupW, emptyTextW + emptyPadX * 2.0f + 1.0f);
    }

    const keel::f32 baseW = (boxRect.w > 0.0f) ? boxRect.w : fallbackW;
    keel::f32 popupW = keel::max(baseW, naturalPopupW);
    if (viewport.w > 8.0f) {
        popupW = keel::min(popupW, viewport.w - 8.0f);
    }
    if (viewport.w > 0.0f) {
        popupX = keel::clamp(popupX, viewport.x + 4.0f, keel::max(viewport.x + 4.0f, viewport.Right() - popupW - 4.0f));
    }
    return Rect(popupX, popupY, popupW, popupH);
}


SelectBoxRects ResolveSelectBoxRects(
    Rect bounds,
    const UiAffix& activePrefix,
    const UiAffix& activeSuffix,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    bool showClearBtn
) noexcept {
    const SelectMetrics& m = theme.GetSelect(size);
    const Rect boxRect = bounds;

    keel::f32 leftX = boxRect.x + m.paddingX;
    if (activePrefix.HasContentOrReserve()) {
        const keel::f32 pFont = theme.ResolveFontSize(activePrefix.text, TextRole::LabelMedium, size);
        const keel::f32 pW = TextUtil::MeasureAffixWidth(activePrefix, pFont, m.iconSize, 4.0f, canvas);
        leftX += pW + 6.0f;
    }

    const keel::f32 btnSize = m.iconSize + 4.0f;
    keel::f32 rightX = boxRect.x + boxRect.w - m.paddingX - m.iconSize;
    const Rect chevronRect(rightX - 2.0f, boxRect.y + (boxRect.h - btnSize) * 0.5f, btnSize, btnSize);
    rightX -= 6.0f;

    Rect clearRect{};
    if (showClearBtn) {
        rightX -= btnSize;
        clearRect = Rect(rightX, boxRect.y + (boxRect.h - btnSize) * 0.5f, btnSize, btnSize);
        rightX -= 4.0f;
    }

    if (activeSuffix.HasContentOrReserve()) {
        const keel::f32 sFont = theme.ResolveFontSize(activeSuffix.text, TextRole::LabelMedium, size);
        const keel::f32 sW = TextUtil::MeasureAffixWidth(activeSuffix, sFont, m.iconSize, 4.0f, canvas);
        rightX -= sW + 6.0f;
    }

    const keel::f32 availW = keel::max(0.0f, rightX - leftX);
    return SelectBoxRects{
        .boxRect = boxRect,
        .textRect = Rect(leftX, boxRect.y, availW, boxRect.h),
        .clearRect = clearRect,
        .chevronRect = chevronRect
    };
}

void ApplySelectCompactTier(Node* child, detail::CompactTier tier, const UiTheme&) noexcept {
    if (!child) return;
    auto* d = child->As<SelectData>();
    if (!d || d->compactWidth <= 0.0f || d->expandedWidth <= 0.0f) return;
    child->collapsedHidden = 0u;
    const bool compact = (tier >= detail::CompactTier::CompactLabels);
    d->displayText = compact ? d->compactDisplayText : d->fullDisplayText;
    d->naturalWidth = compact ? d->compactWidth : d->expandedWidth;
    child->text = d->displayText.empty() ? d->opts.placeholder.text : d->displayText.text;
    child->intrinsicSize.x = d->naturalWidth;
}

constexpr PanelHooks kSelectCompactHooks{
    .applyCompactTier = &ApplySelectCompactTier
};


} // namespace detail::select_impl

using namespace detail::select_impl;

Rect detail::Select::GetBoxRect(
    Rect bounds,
    const SelectOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) {
    const Vec2 boxDims = detail::Select::Measure(opts, size, canvas, theme, bounds.w);
    const keel::f32 alignFactor = (opts.align == Alignment::End) ? 1.0f : ((opts.align == Alignment::Center) ? 0.5f : 0.0f);
    keel::f32 ctrlW = keel::min(bounds.w, boxDims.x);
    if (opts.width.ResolveMode(SizeMode::Stretch) == SizeMode::Stretch) {
        ctrlW = bounds.w;
    }
    const keel::f32 ctrlX = bounds.x + (bounds.w - ctrlW) * alignFactor;
    const keel::f32 ctrlH = keel::min(boxDims.y, bounds.h);
    const keel::f32 ctrlY = bounds.y + (bounds.h - ctrlH) * 0.5f;
    return Rect(ctrlX, ctrlY, ctrlW, ctrlH);
}

Vec2 detail::Select::Measure(
    const SelectOptions& opts,
    UiSize size,
    ICanvas* /*canvas*/,
    const UiTheme& theme,
    keel::f32 /*availableWidth*/
) {
    const Vec2 boxDims = MeasureSelectBox(opts, size, theme);
    const ControlSpec ctrl = EffectiveSelectControl(opts, size, theme);
    return Control::Measure(boxDims, ctrl, theme);
}

Vec2 detail::Select::Measure(
    const SelectOptions& opts,
    UiSize size,
    ICanvas* canvas,
    keel::f32 availableWidth
) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(opts, size, canvas, defaultTheme, availableWidth);
}

Response detail::Select::Run(
    Context& ctx,
    keel::usize* selectedIndex,
    keel::i32* selectedIntIndex,
    keel::StringSink selectedString,
    keel::StringRef* selectedStringView,
    keel::ArrayRef<keel::StringRef> items,
    const SelectOptions& opts,
    keel::CallSite loc
) {
    keel::SmallArray<SelectItem, 32> richItems;
    richItems.reserve(items.size());
    for (keel::StringRef sv : items) {
        richItems.push_back(SelectItem{.text = sv});
    }
    return Run(ctx, selectedIndex, selectedIntIndex, selectedString, selectedStringView, richItems, opts, loc);
}

Response detail::Select::Run(
    Context& ctx,
    keel::usize* selectedIndex,
    keel::i32* selectedIntIndex,
    keel::StringSink selectedString,
    keel::StringRef* selectedStringView,
    keel::ArrayRef<SelectItem> items,
    const SelectOptions& opts,
    keel::CallSite loc
) {

    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const bool isEditable = opts.editable;
    const bool isSearchable = opts.searchable || isEditable;

    const bool wasOpen = ctx.IsPopupOpen(id);
    const bool wasFocused = ctx.IsFocused(id) && !effectiveDisabled;

    ctx.RegisterFocusable(id, effectiveDisabled);

    Response res = ctx.Interact(id);
    const bool mouseJustPressed = res.hovered && ctx.IsMouseClicked() && !effectiveDisabled;

    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
    } else {
        if (res.clicked || (isSearchable && mouseJustPressed)) {
            ctx.RequestFocus(id);
        }
    }

    // Determine currently selected index from pointers
    auto findMatchingIndex = [&](keel::StringRef sv) -> keel::usize {
        for (keel::usize i = 0; i < items.size(); ++i) {
            if (items[i].text.text == sv) {
                return i;
            }
        }
        return keel::usize(-1);
    };

    keel::usize currIndex = keel::usize(-1);
    if (selectedIndex != nullptr) {
        if (*selectedIndex < items.size()) currIndex = *selectedIndex;
    } else if (selectedIntIndex != nullptr) {
        if (*selectedIntIndex >= 0 && keel::as<keel::usize>(*selectedIntIndex) < items.size()) {
            currIndex = keel::as<keel::usize>(*selectedIntIndex);
        }
    } else if (selectedString.valid()) {
        currIndex = findMatchingIndex(selectedString.as_ref());
    } else if (selectedStringView != nullptr) {
        currIndex = findMatchingIndex(*selectedStringView);
    }
    auto applySelectIdx = [&](keel::usize newIdx) {
        if (newIdx >= items.size()) return;
        currIndex = newIdx;
        if (selectedIndex != nullptr) *selectedIndex = currIndex;
        if (selectedIntIndex != nullptr) *selectedIntIndex = keel::as<keel::i32>(currIndex);
        if (selectedString.valid()) selectedString.assign(items[currIndex].text.text);
        if (selectedStringView != nullptr) *selectedStringView = items[currIndex].text.text;
        res.changed = true;
    };
    if (!effectiveDisabled && !items.empty()) {
        keel::i32 autoIdx = (currIndex < items.size()) ? keel::as<keel::i32>(currIndex) : 0;
        if (ctx.ConsumeAutomationInt(id, autoIdx, 0, keel::as<keel::i32>(items.size() - 1u))) {
            applySelectIdx(keel::as<keel::usize>(autoIdx));
        } else {
            keel::String autoOpt;
            if (ctx.ConsumeAutomationText(id, autoOpt)) {
                const keel::usize matched = findMatchingIndex(autoOpt.as_ref());
                if (matched < items.size()) {
                    applySelectIdx(matched);
                }
            }
        }
    }
    ctx.RecordAutomationInt(id, (currIndex < items.size()) ? keel::as<keel::i64>(currIndex) : -1, 0,
                            items.empty() ? 0 : keel::as<keel::i64>(items.size() - 1u));
    if (currIndex < items.size() && !items[currIndex].text.empty()) {
        ctx.RecordAutomationLabel(id, items[currIndex].text.text);
    }

    const UiTheme theme = ctx.GetTheme();
    const SelectMetrics& m = theme.GetSelect(activeSize);
    const ScrollbarMetrics& sm = theme.GetScrollbar(activeSize);
    ICanvas* canvas = ctx.GetCanvas();

    const bool hasExplicitPlaceholder = opts.placeholder.HasContentOrReserve();
    SelectOptions optsCopy = opts;
    if (optsCopy.placeholder.empty() && optsCopy.placeholder.variants.empty()) {
        optsCopy.placeholder.text = ctx.GetStrings().selectPlaceholder;
    }
    if (optsCopy.emptyText.empty() && optsCopy.emptyText.variants.empty()) {
        optsCopy.emptyText.text = ctx.GetStrings().noMatchingItems;
    }
    const SizeMode effWidthMode = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = effWidthMode;
    }

    auto measureRowContentW = [&](const UiText& mainText, const UiAffix& pfx, const UiAffix& sfx) -> keel::f32 {
        const keel::f32 mainFont = theme.ResolveFontSize(mainText, TextRole::LabelMedium, activeSize);
        keel::f32 w = TextUtil::MeasureUiTextWidth(mainText, mainFont, canvas);
        if (pfx.HasContentOrReserve()) {
            const keel::f32 pFont = theme.ResolveFontSize(pfx.text, TextRole::LabelMedium, activeSize);
            w += TextUtil::MeasureAffixWidth(pfx, pFont, m.iconSize, 4.0f, canvas) + 6.0f;
        }
        if (sfx.HasContentOrReserve()) {
            const keel::f32 sFont = theme.ResolveFontSize(sfx.text, TextRole::LabelMedium, activeSize);
            w += TextUtil::MeasureAffixWidth(sfx, sFont, m.iconSize, 4.0f, canvas) + 6.0f;
        }
        return w;
    };

    keel::f32 maxRowW = 0.0f;
    keel::f32 compactMaxRowW = 0.0f;
    keel::f32 maxPopupItemW = 0.0f;
    bool hasCompactItems = false;
    for (const SelectItem& it : items) {
        const UiAffix& effPfx = it.prefix.HasContentOrReserve() ? it.prefix : optsCopy.prefix;
        const UiAffix& effSfx = it.suffix.HasContentOrReserve() ? it.suffix : optsCopy.suffix;
        maxRowW = keel::max(maxRowW, measureRowContentW(it.text, effPfx, effSfx));
        const UiText& compText = !it.compactText.empty() ? it.compactText : it.text;
        if (!it.compactText.empty()) {
            hasCompactItems = true;
        }
        compactMaxRowW = keel::max(compactMaxRowW, measureRowContentW(compText, effPfx, effSfx));
        // Also ensure popup row width (with item's own prefix & suffix) fits
        const keel::f32 popupRowW = measureRowContentW(it.text, it.prefix, it.suffix);
        maxRowW = keel::max(maxRowW, popupRowW);
        maxPopupItemW = keel::max(maxPopupItemW, popupRowW);
    }
    const keel::f32 maxPopupRowContentW = (maxPopupItemW > 0.0f)
        ? (maxPopupItemW + m.iconSize + kSelectPopupCheckGap)
        : 0.0f;
    const keel::f32 emptyTextW = isSearchable
        ? TextUtil::MeasureUiTextWidth(
            optsCopy.emptyText,
            theme.ResolveFontSize(optsCopy.emptyText, TextRole::LabelMedium, activeSize),
            canvas)
        : 0.0f;
    const bool canShowPlaceholder = hasExplicitPlaceholder ||
        items.empty() ||
        currIndex >= items.size() ||
        optsCopy.clearable ||
        optsCopy.editable ||
        optsCopy.searchable;
    if (canShowPlaceholder && optsCopy.placeholder.HasContentOrReserve()) {
        const keel::f32 phW = measureRowContentW(optsCopy.placeholder, optsCopy.prefix, optsCopy.suffix);
        maxRowW = keel::max(maxRowW, phW);
        compactMaxRowW = keel::max(compactMaxRowW, phW);
    }

    const bool exceedsVisibleItems = optsCopy.maxVisibleItems.has_value()
        && *optsCopy.maxVisibleItems > 0
        && items.size() > keel::as<keel::usize>(*optsCopy.maxVisibleItems);

    const keel::f32 clearExtraW = optsCopy.clearable ? (m.iconSize + 8.0f) : 0.0f;
    auto clampSelectIntrinsicW = [&](keel::f32 rowW) noexcept -> keel::f32 {
        keel::f32 w = rowW + m.paddingX * 2.0f + m.iconSize + 8.0f + clearExtraW + (exceedsVisibleItems ? sm.gutter : 0.0f);
        if (optsCopy.minWidth.has_value()) {
            w = keel::max(*optsCopy.minWidth, w);
        } else if (effWidthMode == SizeMode::Fit) {
            w = keel::max(m.defaultHeight, w);
        } else {
            w = keel::max(m.minWidth, w);
        }
        if (optsCopy.maxWidth.has_value() && *optsCopy.maxWidth > 0.0f) {
            w = keel::min(*optsCopy.maxWidth, w);
        }
        if (optsCopy.width.IsFixed()) {
            w = optsCopy.width.Dp();
        }
        return w;
    };
    const keel::f32 intrinsicW = clampSelectIntrinsicW(maxRowW);
    const keel::f32 compactIntrinsicW = hasCompactItems ? clampSelectIntrinsicW(compactMaxRowW) : intrinsicW;

    const ControlSpec ctrl = EffectiveSelectControl(optsCopy, activeSize, theme);
    const Rect prevBounds = ctx.GetPrevFrameBounds(id);
    Vec2 fallbackDims = detail::Select::Measure(optsCopy, activeSize, canvas, theme);
    if (effWidthMode == SizeMode::Fit && !optsCopy.width.IsFixed()) {
        fallbackDims.x = intrinsicW;
    }
    const Rect boxRect = (prevBounds.w > 0.0f && prevBounds.h > 0.0f)
        ? prevBounds
        : Rect({0.0f, 0.0f}, fallbackDims);

    struct SelectPopupState {
        keel::f32 scrollY{0.0f};
        bool draggingScrollbar{false};
        keel::f32 dragStartMouseY{0.0f};
        keel::f32 dragStartScrollY{0.0f};
        bool scrollbarHovered{false};
        bool scrollbarActive{false};
        keel::SmallString<64> filterText{};
        keel::f32 scrollX{0.0f};
        keel::f64 lastClickTime{-10.0};
        Vec2 lastClickPos{-1000.0f, -1000.0f};
        keel::i32 clickCount{0};
        bool draggingWord{false};
        bool draggingText{false};
        keel::usize wordDragStart{0};
        keel::usize wordDragEnd{0};
        bool actionBtnDown{false};
        bool filterActive{false};
        keel::i32 highlightedFilteredIdx{-1};
        bool highlightFromMouse{false};
        Vec2 lastPopupMousePos{-1e6f, -1e6f};
    };
    auto& popupState = ctx.GetOrCreateState<SelectPopupState>(id);
    if (popupState.actionBtnDown) {
        res.clicked = false;
    }
    if (!res.pressed && !mouseJustPressed) {
        popupState.actionBtnDown = false;
        popupState.draggingText = false;
    }

    // If popup was closed externally (e.g. Escape or outside click), reset transient search filter
    if (!wasOpen && !isEditable && !popupState.filterText.empty() && !ctx.HasActiveTextEdit(id)) {
        popupState.filterText.clear();
        popupState.scrollX = 0.0f;
        popupState.highlightedFilteredIdx = -1;
        popupState.highlightFromMouse = false;
    }

    UiAffix activePrefix = opts.prefix;
    UiAffix activeSuffix = opts.suffix;
    if (currIndex < items.size()) {
        if (items[currIndex].prefix.HasContentOrReserve()) activePrefix = items[currIndex].prefix;
        if (items[currIndex].suffix.HasContentOrReserve()) activeSuffix = items[currIndex].suffix;
    }

    auto hasValueToClear = [&]() -> bool {
        if (!opts.clearable || effectiveDisabled) return false;
        if (isEditable) {
            if (selectedString.valid() && !selectedString.empty()) return true;
            if (selectedStringView != nullptr && !selectedStringView->empty()) return true;
            return !popupState.filterText.empty();
        }
        if (wasOpen && opts.searchable && !popupState.filterText.empty()) return true;
        if (currIndex < items.size()) return true;
        if (selectedString.valid() && !selectedString.empty()) return true;
        if (selectedStringView != nullptr && !selectedStringView->empty()) return true;
        return false;
    };

    bool showClearBtn = hasValueToClear();
    SelectBoxRects rects = ResolveSelectBoxRects(boxRect, activePrefix, activeSuffix, activeSize, canvas, theme, showClearBtn);
    const Vec2 mousePos = ctx.GetMousePos();
    bool clearHovered = showClearBtn && res.hovered && rects.clearRect.Contains(mousePos);
    bool chevronHovered = res.hovered && rects.chevronRect.Contains(mousePos);

    if (mouseJustPressed && clearHovered) {
        popupState.actionBtnDown = true;
        popupState.scrollX = 0.0f;
        popupState.filterText.clear();
        popupState.filterActive = false;
        popupState.highlightedFilteredIdx = -1;
        popupState.highlightFromMouse = false;

        const bool hadSelection = (currIndex < items.size())
            || (selectedIndex != nullptr && *selectedIndex != keel::usize(-1))
            || (selectedIntIndex != nullptr && *selectedIntIndex != -1)
            || (selectedString.valid() && !selectedString.empty())
            || (selectedStringView != nullptr && !selectedStringView->empty());

        currIndex = keel::usize(-1);
        if (selectedIndex != nullptr) *selectedIndex = keel::usize(-1);
        if (selectedIntIndex != nullptr) *selectedIntIndex = -1;
        if (selectedString.valid()) selectedString.clear();
        if (selectedStringView != nullptr) *selectedStringView = keel::StringRef{};
        if (ctx.HasActiveTextEdit(id)) {
            ctx.SetTextEditBuffer(id, "");
        }
        activePrefix = opts.prefix;
        activeSuffix = opts.suffix;
        showClearBtn = false;
        clearHovered = false;
        rects = ResolveSelectBoxRects(boxRect, activePrefix, activeSuffix, activeSize, canvas, theme, showClearBtn);
        res.clicked = false;
        if (hadSelection) {
            res.changed = true;
        }
    }

    const bool isFocused = ctx.IsFocused(id) && !effectiveDisabled;
    res.focused = isFocused;

    keel::usize cursor = 0;
    keel::usize selAnchor = 0;
    bool editChanged = false;
    bool editSubmitted = false;
    bool isEditingText = false;
    keel::StringRef editDisplayText{};

    if (!effectiveDisabled && isSearchable) {
        const bool shouldRunTextEdit = isEditable
            ? (isFocused || ctx.HasActiveTextEdit(id))
            : (wasOpen || isFocused || ctx.HasActiveTextEdit(id));

        if (shouldRunTextEdit) {
            keel::StringRef initText = isEditable
                ? (selectedString.valid() ? selectedString.as_ref()
                   : (selectedStringView != nullptr ? *selectedStringView
                      : (currIndex < items.size() ? items[currIndex].text.text : popupState.filterText.as_ref())))
                : popupState.filterText.as_ref();

            keel::StringRef currentEditText = ctx.EnsureTextEdit(id, initText, /*multiline=*/false, /*readOnly=*/false);
            showClearBtn = opts.clearable && (!currentEditText.empty() || (!isEditable && currIndex < items.size()));
            rects = ResolveSelectBoxRects(boxRect, activePrefix, activeSuffix, activeSize, canvas, theme, showClearBtn);
            clearHovered = showClearBtn && res.hovered && rects.clearRect.Contains(mousePos);
            chevronHovered = res.hovered && rects.chevronRect.Contains(mousePos);

            const keel::f32 inputFont = theme.ResolveFontSize(optsCopy.placeholder, TextRole::LabelMedium, activeSize);
            const bool allowMouseCaretHit = isEditable || (wasOpen && !currentEditText.empty());

            const bool startMouseCaretDrag =
                mouseJustPressed && !popupState.actionBtnDown && !clearHovered && !chevronHovered && allowMouseCaretHit;
            if (startMouseCaretDrag) {
                popupState.draggingText = true;
            }

            if (startMouseCaretDrag || (res.pressed && popupState.draggingText)) {
                const keel::f32 localX = (mousePos.x - rects.textRect.x) + popupState.scrollX;
                keel::usize hitIdx = TextUtil::HitTestIndex(currentEditText, localX, inputFont, canvas);
                hitIdx = SnapToUtf8CodepointBoundary(currentEditText, hitIdx);

                if (startMouseCaretDrag) {
                    const keel::f64 now = ctx.GetCurrentTime();
                    const keel::f32 dist = (mousePos - popupState.lastClickPos).Length();
                    if (wasFocused && (now - popupState.lastClickTime) <= 0.35 && dist <= 6.0f) {
                        popupState.clickCount += 1;
                    } else {
                        popupState.clickCount = 1;
                    }
                    popupState.lastClickTime = now;
                    popupState.lastClickPos = mousePos;

                    if (popupState.clickCount == 1) {
                        popupState.draggingWord = false;
                        if (ctx.GetKeyModifiers().shift && wasFocused) {
                            const keel::usize anchor = ctx.GetTextEditAnchor(id);
                            ctx.SetTextEditCursor(id, hitIdx, anchor);
                        } else {
                            ctx.SetTextEditCursor(id, hitIdx, hitIdx);
                        }
                    } else if (popupState.clickCount == 2) {
                        keel::usize wStart = 0;
                        keel::usize wEnd = 0;
                        TextUtil::SelectWordAt(currentEditText, hitIdx, wStart, wEnd);
                        wStart = SnapToUtf8CodepointBoundary(currentEditText, wStart);
                        wEnd = SnapToUtf8CodepointBoundary(currentEditText, wEnd);
                        popupState.draggingWord = true;
                        popupState.wordDragStart = wStart;
                        popupState.wordDragEnd = wEnd;
                        ctx.SetTextEditCursor(id, wEnd, wStart);
                    } else {
                        popupState.draggingWord = false;
                        ctx.SetTextEditCursor(id, currentEditText.size(), 0);
                    }
                } else if (res.pressed) {
                    if (popupState.clickCount >= 3) {
                        ctx.SetTextEditCursor(id, currentEditText.size(), 0);
                    } else if (popupState.draggingWord) {
                        keel::usize wStart = 0;
                        keel::usize wEnd = 0;
                        TextUtil::SelectWordAt(currentEditText, hitIdx, wStart, wEnd);
                        wStart = SnapToUtf8CodepointBoundary(currentEditText, wStart);
                        wEnd = SnapToUtf8CodepointBoundary(currentEditText, wEnd);
                        if (hitIdx < popupState.wordDragStart) {
                            ctx.SetTextEditCursor(id, wStart, popupState.wordDragEnd);
                        } else {
                            ctx.SetTextEditCursor(id, wEnd, popupState.wordDragStart);
                        }
                    } else {
                        const keel::usize anchor = ctx.GetTextEditAnchor(id);
                        ctx.SetTextEditCursor(id, hitIdx, anchor);
                    }
                }
            }

            editDisplayText = ctx.GetOrStartTextEdit(
                id,
                initText,
                cursor,
                selAnchor,
                editChanged,
                editSubmitted,
                /*multiline=*/false,
                /*readOnly=*/false
            );

            if (editChanged || editSubmitted) {
                popupState.lastClickTime = -10.0;
                popupState.clickCount = 0;
            }

            if (isEditable) {
                isEditingText = isFocused || wasOpen;
                if (editChanged) {
                    if (selectedString.valid()) {
                        const keel::StringRef prevVal = ctx.AllocString(initText);
                        selectedString.assign(editDisplayText);
                        const keel::StringRef stored = selectedString.as_ref();
                        if (stored != editDisplayText) {
                            cursor = keel::min(cursor, stored.size());
                            selAnchor = keel::min(selAnchor, stored.size());
                            ctx.SetTextEditBuffer(id, stored);
                            ctx.SetTextEditCursor(id, cursor, selAnchor);
                            editDisplayText = stored;
                        }
                        res.changed = (editDisplayText != prevVal);
                    } else {
                        popupState.filterText.assign(editDisplayText);
                        res.changed = true;
                    }
                    currIndex = findMatchingIndex(editDisplayText);
                    if (selectedIndex != nullptr) *selectedIndex = currIndex;
                    if (selectedIntIndex != nullptr) *selectedIntIndex = (currIndex < items.size()) ? keel::as<keel::i32>(currIndex) : -1;
                    if (selectedStringView != nullptr) *selectedStringView = (currIndex < items.size()) ? items[currIndex].text.text : keel::StringRef{};
                    popupState.filterActive = true;
                    popupState.highlightedFilteredIdx = 0;
                    popupState.highlightFromMouse = false;
                }
            } else {
                popupState.filterText.assign(editDisplayText);
                if (editChanged) {
                    popupState.highlightedFilteredIdx = 0;
                    popupState.highlightFromMouse = false;
                }
            }
        }
    }

    bool isOpen = wasOpen;
    bool wantOpen = false;
    bool wantClose = false;
    bool openedByKeyboard = false;

    if (!effectiveDisabled) {
        if (!wasOpen) {
            if (res.clicked && !popupState.actionBtnDown) {
                wantOpen = true;
            } else if (isFocused) {
                if (!isSearchable) {
                    if (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter) || ctx.ConsumeKey(Key::Down)) {
                        wantOpen = true;
                        openedByKeyboard = true;
                        res.clicked = true;
                    }
                } else if (!isEditable) {
                    if (ctx.ConsumeKey(Key::Down) || (popupState.filterText.empty() && ctx.ConsumeKey(Key::Space))) {
                        wantOpen = true;
                        openedByKeyboard = true;
                        res.clicked = true;
                    } else if (editChanged && !popupState.filterText.empty()) {
                        wantOpen = true;
                    } else if (editSubmitted) {
                        wantOpen = true;
                        openedByKeyboard = true;
                        editSubmitted = false;
                        ctx.RequestFocus(id);
                    }
                } else {
                    if (ctx.ConsumeKey(Key::Down)) {
                        wantOpen = true;
                        openedByKeyboard = true;
                    } else if (editChanged) {
                        wantOpen = true;
                    } else if (editSubmitted) {
                        res.submitted = true;
                    }
                }
            }
        } else {
            // Popup was already open
            if (res.clicked && !popupState.actionBtnDown) {
                if (!isSearchable) {
                    wantClose = true;
                } else if (!isEditable) {
                    if (chevronHovered || popupState.filterText.empty()) {
                        wantClose = true;
                    }
                } else {
                    if (chevronHovered) {
                        wantClose = true;
                    }
                }
            } else if (isSearchable && editChanged) {
                isOpen = true;
            }
        }
    }

    if (wantClose) {
        ctx.ClosePopup();
        isOpen = false;
        popupState.draggingScrollbar = false;
        popupState.scrollbarHovered = false;
        popupState.scrollbarActive = false;
        popupState.filterActive = false;
        popupState.highlightedFilteredIdx = -1;
        popupState.highlightFromMouse = false;
        if (opts.searchable && !isEditable) {
            popupState.filterText.clear();
            popupState.scrollX = 0.0f;
            ctx.SetTextEditBuffer(id, "");
        }
    } else if (wantOpen && (!items.empty() || isSearchable)) {
        isOpen = true;
        ctx.RequestFocus(id);
        popupState.draggingScrollbar = false;
        popupState.scrollbarHovered = false;
        popupState.scrollbarActive = false;
        popupState.lastPopupMousePos = mousePos;
        popupState.highlightFromMouse = false;
        if (opts.searchable && !isEditable) {
            if (!editChanged) {
                popupState.filterText.clear();
                popupState.scrollX = 0.0f;
                ctx.SetTextEditBuffer(id, "");
                editDisplayText = "";
                cursor = 0;
                selAnchor = 0;
            }
            popupState.highlightedFilteredIdx = editChanged ? 0 : -1;
        } else if (isEditable) {
            if (!editChanged) {
                keel::StringRef curVal = selectedString.valid() ? selectedString.as_ref() : editDisplayText;
                popupState.filterActive = (currIndex == keel::usize(-1) && !curVal.empty());
                ctx.EnsureTextEdit(id, curVal, /*multiline=*/false, /*readOnly=*/false);
            }
            popupState.highlightedFilteredIdx = editChanged ? 0 : -1;
        }
    }

    if (opts.searchable && !isEditable) {
        isEditingText = isOpen;
    } else if (isEditable) {
        isEditingText = ctx.IsFocused(id) || isOpen;
    }

    if (!effectiveDisabled) {
        const bool splitTextAndChevron = isEditable || (isSearchable && isEditingText);
        if (res.pressed && popupState.draggingText) {
            ctx.SetCursor(CursorType::Text);
        } else if (res.hovered && splitTextAndChevron) {
            ctx.SetCursor((clearHovered || chevronHovered) ? CursorType::Pointer : CursorType::Text);
        }
    }

    // Build filtered item indices
    keel::StringRef activeQuery{};
    if (isOpen && isSearchable) {
        if (isEditable) {
            if (popupState.filterActive) {
                activeQuery = selectedString.valid() ? selectedString.as_ref() : editDisplayText;
            }
        } else {
            activeQuery = popupState.filterText.as_ref();
        }
    }

    keel::SmallArray<keel::usize, 64> filteredIndices;
    filteredIndices.reserve(items.size());
    keel::i32 currFilteredPos = -1;
    for (keel::usize i = 0; i < items.size(); ++i) {
        if (MatchesSelectFilter(items[i], activeQuery)) {
            if (i == currIndex) {
                currFilteredPos = keel::as<keel::i32>(filteredIndices.size());
            }
            filteredIndices.push_back(i);
        }
    }

    if (isOpen && isSearchable) {
        const bool hasHighlight = popupState.highlightedFilteredIdx >= 0;
        const bool outOfBounds = hasHighlight &&
            popupState.highlightedFilteredIdx >= keel::as<keel::i32>(filteredIndices.size());
        const bool pointsDisabled = hasHighlight && !outOfBounds &&
            items[filteredIndices[keel::as<keel::usize>(popupState.highlightedFilteredIdx)]].disabled;
        const bool needsAutoInit = !hasHighlight && (openedByKeyboard || editChanged || !activeQuery.empty());
        if (outOfBounds || pointsDisabled || needsAutoInit) {
            if (openedByKeyboard && currFilteredPos >= 0) {
                popupState.highlightedFilteredIdx = currFilteredPos;
                popupState.highlightFromMouse = false;
            } else if ((!activeQuery.empty() || openedByKeyboard || editChanged) && !filteredIndices.empty()) {
                popupState.highlightedFilteredIdx = -1;
                for (keel::usize fi = 0; fi < filteredIndices.size(); ++fi) {
                    if (!items[filteredIndices[fi]].disabled) {
                        popupState.highlightedFilteredIdx = keel::as<keel::i32>(fi);
                        break;
                    }
                }
                popupState.highlightFromMouse = false;
            } else {
                popupState.highlightedFilteredIdx = -1;
                popupState.highlightFromMouse = false;
            }
        }
    }

    const keel::usize effectiveRowCount = filteredIndices.empty()
        ? (isSearchable ? 1 : 0)
        : filteredIndices.size();
    const keel::f32 totalContentH = keel::as<keel::f32>(effectiveRowCount) * m.itemHeight;

    auto scrollItemIntoView = [&](keel::usize filteredPos, keel::f32 viewportH, keel::f32 maxScrollY) {
        if (filteredPos >= filteredIndices.size() || maxScrollY <= 0.0f || viewportH <= 0.0f) {
            return;
        }
        const keel::f32 itemTop = keel::as<keel::f32>(filteredPos) * m.itemHeight;
        const keel::f32 itemBottom = itemTop + m.itemHeight;
        if (itemTop < popupState.scrollY) {
            popupState.scrollY = itemTop;
        } else if (itemBottom > popupState.scrollY + viewportH) {
            popupState.scrollY = itemBottom - viewportH;
        }
        popupState.scrollY = keel::clamp(popupState.scrollY, 0.0f, maxScrollY);
    };

    auto computePopupRect = [&](keel::usize rowCount) -> Rect {
        return ComputeSelectPopupRect(
            boxRect,
            intrinsicW,
            maxPopupRowContentW,
            emptyTextW,
            filteredIndices.empty() && isSearchable,
            rowCount,
            opts,
            activeSize,
            theme,
            ctx.GetPopupViewportRect()
        );
    };

    if (isOpen && effectiveRowCount > 0) {
        const Rect popupRect = computePopupRect(effectiveRowCount);
        ctx.OpenPopup(id, popupRect);
        if (!wasOpen) {
            const keel::f32 viewportH = keel::max(0.0f, popupRect.h - 8.0f);
            const keel::f32 maxScrollY = keel::max(0.0f, totalContentH - viewportH);
            popupState.scrollY = keel::clamp(popupState.scrollY, 0.0f, maxScrollY);
            if (currFilteredPos >= 0) {
                scrollItemIntoView(keel::as<keel::usize>(currFilteredPos), viewportH, maxScrollY);
            } else {
                popupState.scrollY = 0.0f;
            }
        }
    } else if (isOpen && effectiveRowCount == 0) {
        ctx.ClosePopup();
        isOpen = false;
    }

    auto applySelection = [&](keel::usize newIdx) {
        if (newIdx >= items.size()) return;
        const bool strDiffers = (selectedString.valid() && selectedString.as_ref() != items[newIdx].text.text) ||
                                (selectedStringView != nullptr && *selectedStringView != items[newIdx].text.text);
        if (currIndex != newIdx || strDiffers) {
            res.changed = true;
            currIndex = newIdx;
            if (selectedIndex != nullptr) *selectedIndex = newIdx;
            if (selectedIntIndex != nullptr) *selectedIntIndex = keel::as<keel::i32>(newIdx);
            if (selectedString.valid()) selectedString.assign(items[newIdx].text.text);
            if (selectedStringView != nullptr) *selectedStringView = items[newIdx].text.text;
        }
        if (isEditable && selectedString.valid()) {
            editDisplayText = selectedString.as_ref();
            ctx.SetTextEditBuffer(id, editDisplayText);
            cursor = editDisplayText.size();
            selAnchor = cursor;
            popupState.filterActive = false;
        } else if (opts.searchable) {
            popupState.filterText.clear();
            editDisplayText = "";
            ctx.SetTextEditBuffer(id, "");
            cursor = 0;
            selAnchor = 0;
        }
    };

    // Process open popup interaction, scrolling, and keyboard navigation
    keel::i32 hoveredItem = -1;
    if (isOpen && wasOpen && !effectiveDisabled) {
        auto hitScope = ctx.ScopedOverlayHitCheck(id);
        const Rect popupRect = ctx.GetOpenPopupRect();
        const Vec2 mouse = ctx.GetMousePos();
        const SelectPopupLayout popupLayout = ResolveSelectPopupLayout(popupRect, totalContentH, activeSize, theme);
        const keel::f32 viewportH = popupLayout.viewportH;
        const keel::f32 maxScrollY = popupLayout.maxScrollY;
        const bool hasScrollbar = popupLayout.hasScrollbar;

        popupState.scrollY = keel::clamp(popupState.scrollY, 0.0f, maxScrollY);

        // 1. Mouse wheel scrolling inside popup
        if (hasScrollbar && popupRect.Contains(mouse)) {
            const Vec2 wheel = ctx.GetMouseWheel();
            if (wheel.y != 0.0f || wheel.x != 0.0f) {
                popupState.scrollY = keel::clamp(popupState.scrollY - wheel.y * sm.scrollStep, 0.0f, maxScrollY);
                ctx.ConsumeMouseWheel();
            }
        }

        // 2. Scrollbar stepper buttons, thumb drag & track page-jump interaction
        popupState.scrollbarHovered = false;
        if (hasScrollbar && popupRect.h > 10.0f) {
            const keel::f32 popInset = popupLayout.popInset;
            const Rect sbViewport(
                popupRect.x + popInset,
                popupRect.y + popInset,
                keel::max(0.0f, popupRect.w - popInset * 2.0f),
                keel::max(0.0f, popupRect.h - popInset * 2.0f)
            );
            const ScrollbarGeometry sbGeom = Scrollbar::ComputeAxis(
                sbViewport,
                sbViewport.h + maxScrollY,
                popupState.scrollY,
                false,
                sm,
                theme.scrollbarStyle
            );
            const bool overStart = sbGeom.hasButtons && sbGeom.startButtonRect.Contains(mouse);
            const bool overEnd   = sbGeom.hasButtons && sbGeom.endButtonRect.Contains(mouse);
            const bool overThumb = !overStart && !overEnd && sbGeom.hitThumbRect.Contains(mouse);
            const bool overTrack = sbGeom.hitTrackRect.Contains(mouse);
            popupState.scrollbarHovered = overStart || overEnd || overThumb || overTrack;

            if (ctx.IsMouseClicked() && popupState.scrollbarHovered) {
                if (overStart) {
                    popupState.scrollY = keel::max(0.0f, popupState.scrollY - sm.scrollStep);
                } else if (overEnd) {
                    popupState.scrollY = keel::min(maxScrollY, popupState.scrollY + sm.scrollStep);
                } else if (overThumb) {
                    popupState.draggingScrollbar = true;
                    popupState.dragStartMouseY = mouse.y;
                    popupState.dragStartScrollY = popupState.scrollY;
                    ctx.SetActiveId(id);
                } else {
                    if (mouse.y < sbGeom.thumbRect.y) {
                        popupState.scrollY = keel::max(0.0f, popupState.scrollY - viewportH * 0.8f);
                    } else if (mouse.y > sbGeom.thumbRect.Bottom()) {
                        popupState.scrollY = keel::min(maxScrollY, popupState.scrollY + viewportH * 0.8f);
                    }
                }
                ctx.ConsumeMouseClick();
            }

            if (popupState.draggingScrollbar) {
                if (ctx.IsMouseDown()) {
                    if (sbGeom.travel > 0.0f) {
                        const keel::f32 deltaY = mouse.y - popupState.dragStartMouseY;
                        popupState.scrollY = keel::clamp(
                            popupState.dragStartScrollY + (deltaY / sbGeom.travel) * maxScrollY,
                            0.0f,
                            maxScrollY
                        );
                    }
                } else {
                    popupState.draggingScrollbar = false;
                    if (ctx.GetActiveId() == id) {
                        ctx.SetActiveId(Id::Null());
                    }
                    ctx.ConsumeMouseClick();
                }
            }
        } else {
            popupState.draggingScrollbar = false;
        }
        popupState.scrollbarActive = popupState.draggingScrollbar;

        // 3. Check hover and click on dropdown items (suppressed when dragging or hovering scrollbar)
        const keel::f32 itemW = popupLayout.itemW;
        const Rect itemsViewport(popupRect.x + popupLayout.outerPadX, popupRect.y + popupLayout.outerPadY, itemW, viewportH);
        const bool mouseMoved = (mouse != popupState.lastPopupMousePos);
        popupState.lastPopupMousePos = mouse;

        if (!popupState.draggingScrollbar && !popupState.scrollbarHovered && itemsViewport.Contains(mouse)) {
            for (keel::usize fi = 0; fi < filteredIndices.size(); ++fi) {
                const keel::usize origIdx = filteredIndices[fi];
                const Rect itemRect(
                    popupRect.x + popupLayout.outerPadX,
                    popupRect.y + popupLayout.outerPadY + keel::as<keel::f32>(fi) * m.itemHeight - popupState.scrollY,
                    itemW,
                    m.itemHeight
                );
                if (itemRect.Bottom() <= itemsViewport.y || itemRect.y >= itemsViewport.Bottom()) {
                    continue;
                }
                if (itemRect.Contains(mouse)) {
                    if (!items[origIdx].disabled) {
                        if (!isSearchable || mouseMoved || popupState.highlightFromMouse || popupState.highlightedFilteredIdx < 0) {
                            hoveredItem = keel::as<keel::i32>(fi);
                            popupState.highlightedFilteredIdx = hoveredItem;
                            popupState.highlightFromMouse = true;
                        }
                    }
                    if (ctx.IsMouseReleased()) {
                        if (!items[origIdx].disabled) {
                            applySelection(origIdx);
                            ctx.RequestFocus(id);
                            ctx.ClosePopup();
                            isOpen = false;
                        }
                        ctx.ConsumeMouseClick();
                        break;
                    }
                }
            }
        }
        if (hoveredItem < 0 && popupState.highlightFromMouse &&
            (mouseMoved || !itemsViewport.Contains(mouse) || popupState.scrollbarHovered || popupState.draggingScrollbar)) {
            popupState.highlightedFilteredIdx = -1;
            popupState.highlightFromMouse = false;
        }

        // 4. Keyboard navigation when popup is open (skipping disabled items + auto scroll-into-view)
        if (isOpen) {
            if (ctx.ConsumeAction(KeyAction::Cancel)) {
                ctx.ClosePopup();
                isOpen = false;
                popupState.draggingScrollbar = false;
                popupState.filterActive = false;
                popupState.highlightedFilteredIdx = -1;
                popupState.highlightFromMouse = false;
                if (opts.searchable && !isEditable) {
                    popupState.filterText.clear();
                    ctx.SetTextEditBuffer(id, "");
                }
                ctx.RequestFocus(id);
            } else if (editSubmitted || ctx.ConsumeAction(KeyAction::Confirm)) {
                if (isSearchable &&
                    popupState.highlightedFilteredIdx >= 0 &&
                    popupState.highlightedFilteredIdx < keel::as<keel::i32>(filteredIndices.size())) {
                    const keel::usize chosen = filteredIndices[keel::as<keel::usize>(popupState.highlightedFilteredIdx)];
                    if (!items[chosen].disabled) {
                        applySelection(chosen);
                    }
                }
                res.submitted = true;
                ctx.ClosePopup();
                isOpen = false;
                popupState.draggingScrollbar = false;
                popupState.highlightedFilteredIdx = -1;
                popupState.highlightFromMouse = false;
                ctx.RequestFocus(id);
            } else if (ctx.ConsumeKey(Key::Down)) {
                if (!filteredIndices.empty()) {
                    if (!isSearchable) {
                        const keel::usize startFi = (currFilteredPos < 0) ? 0 : keel::as<keel::usize>(currFilteredPos + 1);
                        for (keel::usize fi = startFi; fi < filteredIndices.size(); ++fi) {
                            const keel::usize origIdx = filteredIndices[fi];
                            if (!items[origIdx].disabled) {
                                applySelection(origIdx);
                                scrollItemIntoView(fi, viewportH, maxScrollY);
                                break;
                            }
                        }
                    } else {
                        const keel::i32 anchorFi = (popupState.highlightedFilteredIdx >= 0)
                            ? popupState.highlightedFilteredIdx
                            : currFilteredPos;
                        const keel::usize startFi = (anchorFi < 0)
                            ? 0
                            : keel::as<keel::usize>(anchorFi + 1);
                        for (keel::usize fi = startFi; fi < filteredIndices.size(); ++fi) {
                            if (!items[filteredIndices[fi]].disabled) {
                                popupState.highlightedFilteredIdx = keel::as<keel::i32>(fi);
                                popupState.highlightFromMouse = false;
                                scrollItemIntoView(fi, viewportH, maxScrollY);
                                break;
                            }
                        }
                    }
                }
            } else if (ctx.ConsumeKey(Key::Up)) {
                if (!filteredIndices.empty()) {
                    if (!isSearchable) {
                        if (currFilteredPos > 0) {
                            for (keel::usize fi = keel::as<keel::usize>(currFilteredPos); fi > 0; --fi) {
                                const keel::usize candidateFi = fi - 1;
                                const keel::usize origIdx = filteredIndices[candidateFi];
                                if (!items[origIdx].disabled) {
                                    applySelection(origIdx);
                                    scrollItemIntoView(candidateFi, viewportH, maxScrollY);
                                    break;
                                }
                            }
                        }
                    } else {
                        const keel::i32 anchorFi = (popupState.highlightedFilteredIdx >= 0)
                            ? popupState.highlightedFilteredIdx
                            : currFilteredPos;
                        if (anchorFi > 0) {
                            for (keel::usize fi = keel::as<keel::usize>(anchorFi); fi > 0; --fi) {
                                const keel::usize candidateFi = fi - 1;
                                if (!items[filteredIndices[candidateFi]].disabled) {
                                    popupState.highlightedFilteredIdx = keel::as<keel::i32>(candidateFi);
                                    popupState.highlightFromMouse = false;
                                    scrollItemIntoView(candidateFi, viewportH, maxScrollY);
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
    } else if (!isOpen) {
        popupState.draggingScrollbar = false;
        popupState.scrollbarHovered = false;
        popupState.scrollbarActive = false;
    }

    // Recompute active affixes and display text after selection/edit updates
    activePrefix = opts.prefix;
    activeSuffix = opts.suffix;
    if (currIndex < items.size()) {
        if (items[currIndex].prefix.HasContentOrReserve()) {
            activePrefix = items[currIndex].prefix;
        }
        if (items[currIndex].suffix.HasContentOrReserve()) {
            activeSuffix = items[currIndex].suffix;
        }
    }

    UiText currentDisplayText{};
    if (isEditingText) {
        if (isEditable) {
            if (selectedString.valid()) {
                currentDisplayText = selectedString.as_ref();
            } else if (!editDisplayText.empty()) {
                currentDisplayText = editDisplayText;
            }
        } else {
            currentDisplayText = popupState.filterText.as_ref();
        }
    } else {
        if (currIndex < items.size()) {
            currentDisplayText = items[currIndex].text;
        } else if (selectedString.valid() && !selectedString.empty()) {
            currentDisplayText = selectedString.as_ref();
        } else if (selectedStringView != nullptr && !selectedStringView->empty()) {
            currentDisplayText = *selectedStringView;
        } else {
            currentDisplayText = optsCopy.placeholder;
        }
    }

    showClearBtn = hasValueToClear();
    rects = ResolveSelectBoxRects(boxRect, activePrefix, activeSuffix, activeSize, canvas, theme, showClearBtn);
    clearHovered = showClearBtn && res.hovered && rects.clearRect.Contains(mousePos);
    chevronHovered = res.hovered && rects.chevronRect.Contains(mousePos);

    if (isEditingText && rects.textRect.w > 0.0f) {
        const keel::f32 inputFont = theme.ResolveFontSize(currentDisplayText, TextRole::LabelMedium, activeSize);
        const keel::StringRef measureText = currentDisplayText.text;
        const keel::usize safeCursor = keel::min(cursor, measureText.size());
        const keel::f32 cursorX = TextUtil::MeasureWidth(measureText.substr(0, safeCursor), inputFont, canvas);
        const keel::f32 fullTextW = TextUtil::MeasureWidth(measureText, inputFont, canvas);
        const keel::f32 visibleW = keel::max(0.0f, rects.textRect.w - 2.0f);

        if (cursorX < popupState.scrollX) {
            popupState.scrollX = cursorX;
        } else if (cursorX > popupState.scrollX + visibleW) {
            popupState.scrollX = cursorX - visibleW;
        }
        const keel::f32 maxScroll = keel::max(0.0f, fullTextW - visibleW);
        popupState.scrollX = keel::clamp(popupState.scrollX, 0.0f, maxScroll);
    } else {
        popupState.scrollX = 0.0f;
    }

    // Register overlay render callback if popup is open
    if (isOpen) {
        const Rect currentPopupRect = ctx.GetOpenPopupRect();
        const keel::f32 popupScrollY = popupState.scrollY;
        const bool sbHovered = popupState.scrollbarHovered;
        const bool sbActive = popupState.scrollbarActive;
        const keel::i32 effectiveHoveredIdx = (hoveredItem >= 0)
            ? hoveredItem
            : (isSearchable ? popupState.highlightedFilteredIdx : -1);

        keel::usize filteredSelectedIndex = keel::usize(-1);
        SelectItem* arenaPopupItems = ctx.GetArena().create_array<SelectItem>(filteredIndices.size());
        for (keel::usize fi = 0; fi < filteredIndices.size(); ++fi) {
            const keel::usize origIdx = filteredIndices[fi];
            if (origIdx == currIndex) {
                filteredSelectedIndex = fi;
            }
            SelectItem copy = items[origIdx];
            copy.text = ctx.AllocText(copy.text);
            copy.prefix = ctx.AllocAffix(copy.prefix);
            copy.suffix = ctx.AllocAffix(copy.suffix);
            arenaPopupItems[fi] = copy;
        }
        const keel::ArrayRef<SelectItem> popupItemsSpan(arenaPopupItems, filteredIndices.size());

        const keel::StringRef highlightQueryStr = ctx.AllocString(activeQuery);
        ctx.SetOpenPopupVisualHash(keel::hash_args(
            currentPopupRect.x,
            currentPopupRect.y,
            currentPopupRect.w,
            currentPopupRect.h,
            filteredSelectedIndex,
            effectiveHoveredIdx,
            popupScrollY,
            sbHovered,
            sbActive,
            popupItemsSpan.size(),
            keel::hash_args(highlightQueryStr)
        ));

        SelectOptions popupOpts = optsCopy;
        popupOpts.emptyText = ctx.AllocText(optsCopy.emptyText);

        ctx.RegisterOverlay([currentPopupRect, popupItemsSpan, filteredSelectedIndex, effectiveHoveredIdx, popupOpts, activeSize, theme, popupScrollY, sbHovered, sbActive, highlightQueryStr](ICanvas& canvas) {
            detail::Select::RenderPopup(
                canvas,
                currentPopupRect,
                popupItemsSpan,
                filteredSelectedIndex,
                effectiveHoveredIdx,
                popupOpts,
                activeSize,
                theme,
                popupScrollY,
                sbHovered,
                sbActive,
                highlightQueryStr
            );
        });
    }

    if (res.hovered && !isOpen) {
        if (!opts.tooltip.empty()) {
            ctx.SetTooltip(opts.tooltip, prevBounds);
        } else if (hasCompactItems && currIndex < items.size() && !items[currIndex].compactText.empty() &&
                   prevBounds.w > 0.0f && prevBounds.w + 0.5f < intrinsicW) {
            ctx.SetTooltip(items[currIndex].text, prevBounds);
        }
    }

    Node* node = ctx.CreateNode(NodeType::Select, id);
    UiText ghostPlaceholder = optsCopy.placeholder;
    if (opts.searchable && !isEditable && isOpen && currentDisplayText.empty() && currIndex < items.size()) {
        ghostPlaceholder = items[currIndex].text;
    }

    optsCopy.placeholder = ctx.AllocText(ghostPlaceholder);
    optsCopy.emptyText = ctx.AllocText(optsCopy.emptyText);
    optsCopy.tooltip = ctx.AllocText(optsCopy.tooltip);
    optsCopy.prefix = ctx.AllocAffix(activePrefix);
    optsCopy.suffix = ctx.AllocAffix(activeSuffix);

    const keel::usize selStart = keel::min(cursor, selAnchor);
    const keel::usize selEnd = keel::max(cursor, selAnchor);
    const bool finalFocused = isOpen || ctx.IsFocused(id);

    auto* data = ctx.AllocPayload<SelectData>();
    data->opts = optsCopy;
    data->displayText = ctx.AllocText(currentDisplayText);
    data->fullDisplayText = data->displayText;
    const UiText& compactCandidate = (!isEditingText && currIndex < items.size() && !items[currIndex].compactText.empty())
        ? items[currIndex].compactText
        : currentDisplayText;
    data->compactDisplayText = ctx.AllocText(compactCandidate);
    data->isEditing = isEditingText;
    data->cursor = cursor;
    data->selStart = selStart;
    data->selEnd = selEnd;
    data->scrollX = popupState.scrollX;
    data->cursorVisible = isEditingText && finalFocused && !effectiveDisabled && ctx.IsCursorVisible(optsCopy.cursorMode);
    data->cursorWidth = ctx.GetCursorConfig().width;
    data->naturalWidth = (effWidthMode == SizeMode::Fit && !optsCopy.width.IsFixed())
        ? intrinsicW
        : 0.0f;
    if (hasCompactItems && effWidthMode == SizeMode::Fit && !optsCopy.width.IsFixed() && !isSearchable) {
        data->expandedWidth = intrinsicW;
        data->compactWidth = compactIntrinsicW;
        node->panelHooks = &kSelectCompactHooks;
    }
    data->showClearBtn = showClearBtn;
    data->clearHovered = clearHovered;
    data->chevronHovered = chevronHovered;

    node->text = data->displayText.empty() ? optsCopy.placeholder.text : data->displayText.text;
    node->SetPayload(data);
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(optsCopy.align),
        optsCopy.width,
        optsCopy.height,
        optsCopy.minWidth.value_or(0.0f),
        optsCopy.maxWidth.value_or(0.0f),
        optsCopy.minHeight.value_or(0.0f),
        optsCopy.maxHeight.value_or(0.0f),
        optsCopy.searchable,
        optsCopy.editable,
        optsCopy.clearable,
        data->displayText,
        data->isEditing,
        data->cursor,
        data->selStart,
        data->selEnd,
        data->scrollX,
        data->showClearBtn,
        data->clearHovered,
        data->chevronHovered,
        optsCopy.placeholder,
        optsCopy.prefix,
        optsCopy.suffix,
        keel::as<keel::u8>(optsCopy.style),
        keel::as<keel::u8>(optsCopy.status),
        optsCopy.background,
        optsCopy.border
    );
    node->widthIndependentHeight = 1u;
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        auto* d = const_cast<SelectData*>(n->As<SelectData>());
        if (d && d->expandedWidth > 0.0f) {
            d->displayText = d->fullDisplayText;
            d->naturalWidth = d->expandedWidth;
        }
        if (d && d->naturalWidth > 0.0f && !d->opts.width.IsFixed()) {
            const SelectMetrics& m = theme.GetSelect(n->uiSize);
            const ControlSpec ctrl = detail::select_impl::EffectiveSelectControl(d->opts, n->uiSize, theme);
            return Control::Measure({d->naturalWidth, m.defaultHeight}, ctrl, theme);
        }
        return detail::Select::Measure(d ? d->opts : SelectOptions{}, n->uiSize, canvas, theme, availableWidth);
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
        const auto* d = n->As<SelectData>();
        detail::Select::Render(
            canvas,
            n->computedRect,
            d ? d->displayText : UiText{},
            d ? d->opts : SelectOptions{},
            n->uiSize,
            n->hovered,
            n->active,
            n->disabled,
            theme,
            n->focused,
            d ? d->isEditing : false,
            d ? d->cursor : 0,
            d ? d->cursorVisible : false,
            d ? d->cursorWidth : 1.5f,
            d ? d->selStart : 0,
            d ? d->selEnd : 0,
            d ? d->scrollX : 0.0f,
            d ? d->showClearBtn : false,
            d ? d->clearHovered : false,
            d ? d->chevronHovered : false
        );
    };
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->active = isOpen;
    node->focused = isOpen || isEditingText || ctx.IsFocusVisible(id);
    res.focused = finalFocused;

    Control::SetupNode(ctx, node, ctrl);

    return res;
}

void detail::Select::Render(
    ICanvas& canvas,
    Rect bounds,
    UiText currentText,
    const SelectOptions& opts,
    UiSize size,
    bool hovered,
    bool open,
    bool disabled,
    const UiTheme& theme,
    bool focused,
    bool isEditing,
    keel::usize cursor,
    bool cursorVisible,
    keel::f32 cursorWidth,
    keel::usize selStart,
    keel::usize selEnd,
    keel::f32 scrollX,
    bool showClearBtn,
    bool clearHovered,
    bool chevronHovered
) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) {
        return;
    }

    const SelectMetrics& m = theme.GetSelect(size);
    const Rect boxRect = bounds;
    const auto& pal = theme.palette;

    Color placeholderCol = theme.ResolveTextColor(opts.placeholder, UiVariant::Secondary, disabled);
    Color chevronCol = open ? FieldFrame::ResolveAccent(theme, opts.status, disabled) : ((chevronHovered && !disabled) ? pal.textPrimary : pal.textSecondary);
    Color unitCol = disabled ? pal.textSecondary.WithAlphaF(theme.disabledOpacity) : pal.textSecondary;
    if (disabled) {
        chevronCol = chevronCol.WithAlphaF(theme.disabledOpacity);
    }

    FieldFrame::Draw(canvas, theme, FieldFrameParams{
        .rect = boxRect,
        .style = opts.style,
        .status = opts.status,
        .background = opts.background,
        .border = opts.border,
        .defaultRadius = m.cornerRadius,
        .defaultStrokeWidth = m.strokeWidth,
        .hovered = hovered,
        .focused = focused,
        .active = open,
        .disabled = disabled
    });

    // Left elements (prefix icon and/or text)
    keel::f32 leftX = boxRect.x + m.paddingX;
    if (opts.prefix.HasContentOrReserve()) {
        const keel::f32 pFont = theme.ResolveFontSize(opts.prefix.text, TextRole::LabelMedium, size);
        const Color pTextCol = theme.ResolveTextColor(opts.prefix.text, UiVariant::Secondary, disabled, hovered, open || focused);
        const Color pIconCol = opts.prefix.text.color.HasAny() ? pTextCol : chevronCol;
        const keel::f32 pW = TextUtil::MeasureAffixWidth(opts.prefix, pFont, m.iconSize, 4.0f, &canvas);
        TextUtil::DrawAffix(canvas, opts.prefix, Rect(leftX, boxRect.y, pW, boxRect.h), pFont, m.iconSize, pTextCol, pIconCol, 4.0f);
        leftX += pW + 6.0f;
    }

    // Right elements (chevron trigger button + optional clear button + optional suffix)
    const keel::f32 btnSize = m.iconSize + 4.0f;
    const Icon chevron = open ? Icon::ChevronUp() : Icon::ChevronDown();
    keel::f32 rightX = FieldFrame::DrawTrigger(
        canvas, theme, boxRect, chevron,
        m.paddingX, m.iconSize, m.cornerRadius, opts.border.radius.has_value(),
        chevronHovered, false, open, disabled, (opts.searchable || opts.editable), chevronCol
    );

    if (showClearBtn) {
        rightX -= btnSize;
        const Rect clearBtnRect(rightX, boxRect.y + (boxRect.h - btnSize) * 0.5f, btnSize, btnSize);
        if (clearHovered && !disabled) {
            canvas.DrawRoundRect(clearBtnRect, 4.0f, pal.surfaceHover, Color::Transparent(), 0.0f);
        }
        const keel::f32 clearIconSz = keel::max(8.0f, m.iconSize - 2.0f);
        const Rect icRect(
            rightX + (btnSize - clearIconSz) * 0.5f,
            boxRect.y + (boxRect.h - clearIconSz) * 0.5f,
            clearIconSz,
            clearIconSz
        );
        const Color icCol = (clearHovered && !disabled) ? pal.textPrimary : unitCol;
        Icon::Close().Draw(canvas, icRect, icCol);
        rightX -= 4.0f;
    }

    if (opts.suffix.HasContentOrReserve()) {
        const keel::f32 sFont = theme.ResolveFontSize(opts.suffix.text, TextRole::LabelMedium, size);
        const Color sTextCol = theme.ResolveTextColor(opts.suffix.text, UiVariant::Muted, disabled, hovered, open || focused);
        const Color sIconCol = opts.suffix.text.color.HasAny() ? sTextCol : unitCol;
        const keel::f32 sW = TextUtil::MeasureAffixWidth(opts.suffix, sFont, m.iconSize, 4.0f, &canvas);
        rightX -= sW;
        TextUtil::DrawAffix(canvas, opts.suffix, Rect(rightX, boxRect.y, sW, boxRect.h), sFont, m.iconSize, sTextCol, sIconCol, 4.0f);
        rightX -= 6.0f;
    }

    // Center display text / placeholder / editable input
    const keel::f32 availW = keel::max(0.0f, rightX - leftX);
    const Rect textRect(leftX, boxRect.y, availW, boxRect.h);
    canvas.PushClip(textRect);

    if (isEditing) {
        const keel::StringRef displayText = currentText.text;
        const keel::f32 inputFont = theme.ResolveFontSize(currentText, TextRole::LabelMedium, size);
        const Color textCol = currentText.color.HasAny()
            ? theme.ResolveTextColor(currentText, UiVariant::Default, disabled, hovered, open || focused)
            : (disabled ? pal.textPrimary.WithAlphaF(theme.disabledOpacity) : pal.textPrimary);

        if (!disabled && selStart != selEnd && !displayText.empty()) {
            const keel::usize s0 = keel::min(keel::min(selStart, selEnd), displayText.size());
            const keel::usize s1 = keel::min(keel::max(selStart, selEnd), displayText.size());
            if (s1 > s0) {
                const keel::f32 x0 = textRect.x - scrollX + canvas.MeasureText(displayText.substr(0, s0), inputFont).x;
                const keel::f32 x1 = textRect.x - scrollX + canvas.MeasureText(displayText.substr(0, s1), inputFont).x;
                const keel::f32 selH = inputFont * 1.25f;
                const keel::f32 selY = boxRect.y + (boxRect.h - selH) * 0.5f;
                const Rect selRect(x0, selY, keel::max(1.0f, x1 - x0), selH);
                canvas.DrawRoundRect(selRect, 2.0f, pal.accent.WithAlpha(88), Color::Transparent(), 0.0f);
            }
        }

        if (displayText.empty() && !opts.placeholder.empty()) {
            const keel::f32 phFont = !opts.placeholder.size.IsAuto()
                ? theme.ResolveFontSize(opts.placeholder, TextRole::LabelMedium, size)
                : inputFont;
            canvas.DrawTextBox(opts.placeholder.text, textRect, phFont, placeholderCol, 0.0f, 0.5f);
        } else if (!displayText.empty()) {
            const keel::f32 fullW = keel::max(textRect.w, canvas.MeasureText(displayText, inputFont).x + 8.0f);
            const Rect scrolledRect(textRect.x - scrollX, textRect.y, fullW, textRect.h);
            canvas.DrawTextBox(displayText, scrolledRect, inputFont, textCol, 0.0f, 0.5f);
        }

        if (!disabled && cursorVisible) {
            const keel::usize safeCursor = keel::min(cursor, displayText.size());
            const keel::StringRef sub = displayText.substr(0, safeCursor);
            const keel::f32 subW = canvas.MeasureText(sub, inputFont).x;
            const keel::f32 caretX = textRect.x - scrollX + subW;
            const keel::f32 caretH = inputFont * 1.15f;
            const keel::f32 caretY = boxRect.y + (boxRect.h - caretH) * 0.5f;
            canvas.DrawLine({caretX, caretY}, {caretX, caretY + caretH}, pal.caret, cursorWidth);
        }
    } else {
        const bool isPlaceholder = currentText.empty() || (!currentText.color.HasAny() && currentText.text == opts.placeholder.text);
        const keel::f32 selFont = theme.ResolveFontSize(currentText, TextRole::LabelMedium, size);
        const Color mainCol = isPlaceholder
            ? placeholderCol
            : theme.ResolveTextColor(currentText, UiVariant::Default, disabled, hovered, open || focused);
        const keel::f32 alignX = (opts.align == Alignment::End) ? 1.0f : ((opts.align == Alignment::Center) ? 0.5f : 0.0f);
        TextUtil::DrawUiText(canvas, currentText, textRect, selFont, boxRect.h, mainCol, alignX, 0.5f, theme);
    }

    canvas.PopClip();
}

void detail::Select::RenderPopup(
    ICanvas& canvas,
    Rect popupRect,
    keel::ArrayRef<keel::StringRef> items,
    keel::usize selectedIndex,
    keel::i32 hoveredIndex,
    const SelectOptions& opts,
    UiSize size,
    const UiTheme& theme,
    keel::f32 scrollY,
    bool scrollbarHovered,
    bool scrollbarActive,
    keel::StringRef highlightQuery
) {
    keel::SmallArray<SelectItem, 32> richItems;
    richItems.reserve(items.size());
    for (keel::StringRef sv : items) {
        richItems.push_back(SelectItem{.text = sv});
    }
    RenderPopup(canvas, popupRect, richItems, selectedIndex, hoveredIndex, opts, size, theme, scrollY, scrollbarHovered, scrollbarActive, highlightQuery);
}

void detail::Select::RenderPopup(
    ICanvas& canvas,
    Rect popupRect,
    keel::ArrayRef<SelectItem> items,
    keel::usize selectedIndex,
    keel::i32 hoveredIndex,
    const SelectOptions& opts,
    UiSize size,
    const UiTheme& theme,
    keel::f32 scrollY,
    bool scrollbarHovered,
    bool scrollbarActive,
    keel::StringRef highlightQuery
) {
    const bool isSearchable = opts.searchable || opts.editable;
    if (popupRect.w <= 0.0f || popupRect.h <= 0.0f || (items.empty() && !isSearchable)) {
        return;
    }

    const SelectMetrics& m = theme.GetSelect(size);
    const ScrollbarMetrics& sm = theme.GetScrollbar(size);
    const auto& pal = theme.palette;

    // Dropdown container styling via active style painter
    theme.Painter().DrawDropdownSurface(canvas, theme, popupRect, m.cornerRadius);

    const keel::f32 totalContentH = keel::as<keel::f32>(items.size()) * m.itemHeight;
    const SelectPopupLayout layout = ResolveSelectPopupLayout(popupRect, totalContentH, size, theme);

    if (items.empty()) {
        const keel::f32 emptyPadX = layout.outerPadX + layout.innerPadX;
        const Rect emptyRect(
            popupRect.x + emptyPadX,
            popupRect.y + layout.outerPadY,
            keel::max(0.0f, popupRect.w - emptyPadX * 2.0f),
            keel::max(0.0f, popupRect.h - layout.outerPadY * 2.0f)
        );
        canvas.PushClip(emptyRect);
        const UiText emptyTxt = opts.emptyText.empty() ? UiText{"No matching items"} : opts.emptyText;
        const keel::f32 emptyFont = theme.ResolveFontSize(emptyTxt, TextRole::LabelMedium, size);
        const Color emptyCol = theme.ResolveTextColor(emptyTxt, UiVariant::Muted, false);
        TextUtil::DrawUiText(canvas, emptyTxt, emptyRect, emptyFont, emptyRect.h, emptyCol, 0.0f, 0.5f, theme);
        canvas.PopClip();
        return;
    }

    const keel::f32 popInset = layout.popInset;
    const keel::f32 viewportH = layout.viewportH;
    const keel::f32 maxScrollY = layout.maxScrollY;
    const bool hasScrollbar = layout.hasScrollbar;
    const keel::f32 clampedScrollY = keel::clamp(scrollY, 0.0f, maxScrollY);
    const keel::f32 itemW = layout.itemW;
    const Rect itemsClipRect(
        popupRect.x + popInset,
        popupRect.y + layout.outerPadY,
        keel::max(0.0f, popupRect.w - popInset * 2.0f),
        viewportH
    );

    canvas.PushClip(itemsClipRect);

    for (keel::usize i = 0; i < items.size(); ++i) {
        const SelectItem& item = items[i];
        const Rect itemRect(
            popupRect.x + layout.outerPadX,
            popupRect.y + layout.outerPadY + keel::as<keel::f32>(i) * m.itemHeight - clampedScrollY,
            itemW,
            m.itemHeight
        );

        // Cull items completely outside the visible scroll viewport
        if (itemRect.Bottom() <= itemsClipRect.y || itemRect.y >= itemsClipRect.Bottom()) {
            continue;
        }

        const bool itemDisabled = item.disabled;
        const bool isSelected = (i == selectedIndex);
        const bool isHovered = (keel::as<keel::i32>(i) == hoveredIndex) && !itemDisabled;
        const bool accentHighlight = theme.Painter().DrawSelectionHighlight(canvas, theme, SelectionPaintParams{
            .rect = itemRect,
            .radius = keel::min(4.0f, m.cornerRadius),
            .hovered = isHovered,
            .selected = isSelected,
            .disabled = itemDisabled
        });

        // Colors for item text and checkmark
        Color itemTextCol = accentHighlight
            ? pal.accentText
            : (item.text.color.HasAny()
                ? theme.ResolveTextColor(item.text, UiVariant::Default, itemDisabled, isHovered, isSelected)
                : (isSelected ? (itemDisabled ? pal.accent.WithAlphaF(theme.disabledOpacity) : pal.accent)
                              : (itemDisabled ? pal.textPrimary.WithAlphaF(theme.disabledOpacity) : pal.textPrimary)));

        // Right side: checkmark (if selected) + item suffix
        keel::f32 textRightX = itemRect.x + itemRect.w - layout.innerPadX;
        if (isSelected) {
            const keel::f32 checkX = textRightX - m.iconSize;
            const keel::f32 checkY = itemRect.y + (itemRect.h - m.iconSize) * 0.5f;
            const Rect checkRect(checkX, checkY, m.iconSize, m.iconSize);
            Icon::Check().Draw(canvas, checkRect, itemTextCol);
            textRightX = checkX - kSelectPopupCheckGap;
        }

        if (item.suffix.HasContentOrReserve()) {
            const keel::f32 sFont = theme.ResolveFontSize(item.suffix.text, TextRole::LabelMedium, size);
            const Color sTextCol = accentHighlight
                ? pal.accentText.WithAlphaF(0.85f)
                : theme.ResolveTextColor(item.suffix.text, UiVariant::Muted, itemDisabled);
            const keel::f32 sW = TextUtil::MeasureAffixWidth(item.suffix, sFont, m.iconSize, 4.0f, &canvas);
            textRightX -= sW;
            TextUtil::DrawAffix(canvas, item.suffix, Rect(textRightX, itemRect.y, sW, itemRect.h), sFont, m.iconSize, sTextCol, sTextCol, 4.0f);
            textRightX -= 6.0f;
        }

        // Left side: item prefix + main text
        keel::f32 textLeftX = itemRect.x + layout.innerPadX;
        if (item.prefix.HasContentOrReserve()) {
            const keel::f32 pFont = theme.ResolveFontSize(item.prefix.text, TextRole::LabelMedium, size);
            const Color pTextCol = accentHighlight
                ? pal.accentText
                : theme.ResolveTextColor(item.prefix.text, UiVariant::Secondary, itemDisabled);
            const keel::f32 pW = TextUtil::MeasureAffixWidth(item.prefix, pFont, m.iconSize, 4.0f, &canvas);
            TextUtil::DrawAffix(canvas, item.prefix, Rect(textLeftX, itemRect.y, pW, itemRect.h), pFont, m.iconSize, pTextCol, pTextCol, 4.0f);
            textLeftX += pW + 6.0f;
        }

        const keel::f32 selFont = theme.ResolveFontSize(item.text, TextRole::LabelMedium, size);
        const Rect itemTextRect(textLeftX, itemRect.y, keel::max(0.0f, textRightX - textLeftX), itemRect.h);

        // Highlight matched substring when search query is active
        if (!highlightQuery.empty() && !item.text.empty()) {
            keel::usize matchPos = 0;
            keel::usize matchLen = 0;
            if (TextUtil::FindCaseInsensitive(item.text.text, highlightQuery, matchPos, matchLen) && matchLen > 0) {
                TextUtil::DrawHighlightedTextBox(
                    canvas,
                    item.text.text,
                    itemTextRect,
                    selFont,
                    itemTextCol,
                    matchPos,
                    matchLen,
                    pal.accent.WithAlpha(68),
                    Color::Transparent(),
                    2.0f,
                    0.5f
                );
                continue;
            }
        }

        TextUtil::DrawUiText(canvas, item.text, itemTextRect, selFont, itemRect.h, itemTextCol, 0.0f, 0.5f, theme);
    }

    canvas.PopClip();

    // Render vertical scrollbar when items exceed visible popup height
    if (hasScrollbar && popupRect.h > 10.0f) {
        const Rect sbViewport(
            popupRect.x + popInset,
            popupRect.y + popInset,
            keel::max(0.0f, popupRect.w - popInset * 2.0f),
            keel::max(0.0f, popupRect.h - popInset * 2.0f)
        );
        canvas.PushClip(sbViewport);
        const ScrollbarGeometry sbGeom = Scrollbar::ComputeAxis(
            sbViewport,
            sbViewport.h + maxScrollY,
            clampedScrollY,
            false,
            sm,
            theme.scrollbarStyle
        );
        if (sbGeom.visible) {
            Scrollbar::DrawAxis(
                canvas,
                sbGeom,
                false,
                scrollbarHovered,
                scrollbarActive,
                scrollbarHovered ? ScrollbarPart::Thumb : ScrollbarPart::None,
                scrollbarActive ? ScrollbarPart::Thumb : ScrollbarPart::None,
                sm,
                theme
            );
        }
        canvas.PopClip();
    }
}


} // namespace guikit
