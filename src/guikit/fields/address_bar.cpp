#include "guikit/fields/address_bar.hpp"

#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/fields/select.hpp"
#include "guikit/style/field_frame.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/hash.h"
#include "keel/math.h"
#include "keel/small_array.h"
#include "keel/utf8.h"

namespace guikit {

namespace {

enum class AddressBarPopupMode : keel::u8 {
    None = 0u,
    History = 1u,
    SegmentChildren = 2u,
    Overflow = 3u,
    Completion = 4u
};

enum class SlotKind : keel::u8 {
    Ellipsis = 0u,
    Segment = 1u,
    Chevron = 2u
};

struct AddressBarSlot {
    SlotKind kind{SlotKind::Segment};
    keel::usize segmentIndex{0u};
    Rect rect{};
};

struct AddressBarPersistState {
    bool editing{false};
    keel::f32 editScrollX{0.0f};
    AddressBarPopupMode popupMode{AddressBarPopupMode::None};
    keel::usize popupSegmentIdx{0u};
    keel::Array<AddressBarEntry> cachedChildren{};
    keel::f32 popupScrollY{0.0f};
    keel::i32 highlightedRow{-1};
    bool draggingScrollbar{false};
    keel::f32 dragStartMouseY{0.0f};
    keel::f32 dragStartScrollY{0.0f};
    bool scrollbarHovered{false};
    bool scrollbarActive{false};
    keel::f64 lastClickTime{-10.0};
    Vec2 lastClickPos{};
    keel::i32 clickCount{0};
    bool draggingWord{false};
    keel::usize wordDragStart{0u};
    keel::usize wordDragEnd{0u};
    keel::String lastCompletedQuery{};
    keel::u64 lastCompletionRevision{0u};
    bool completionDismissed{false};
    bool completionInitialized{false};
};

struct AddressBarLayout {
    Rect boxRect{};
    Rect leadingIconRect{};
    Rect historyBtnRect{};
    Rect innerRect{};
    keel::usize hiddenStart{0u};
    keel::usize firstVisibleSegment{0u};
    keel::SmallArray<AddressBarSlot, 32> slots{};
};

struct AddressBarNodeData {
    AddressBarOptions opts{};
    UiSize activeSize{UiSize::Md};
    keel::ArrayRef<AddressBarSegment> segments{};
    keel::StringRef editText{};
    bool editing{false};
    bool hasHistory{false};
    bool hasChildrenCb{false};
    bool historyHovered{false};
    bool historyOpen{false};
    keel::i32 hoveredSlot{-1};
    keel::i32 openChevronSlot{-1};
    keel::usize cursor{0u};
    keel::usize selAnchor{0u};
    bool cursorVisible{false};
    keel::f32 cursorWidth{1.5f};
    keel::f32 editScrollX{0.0f};
};

ControlSpec EffectiveAddressBarControl(
    const AddressBarOptions& opts,
    UiSize size,
    const UiTheme& theme
) noexcept {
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

keel::f32 MeasureSegmentWidth(
    const AddressBarSegment& seg,
    keel::f32 fontSize,
    keel::f32 iconSize,
    keel::f32 padX,
    FontStyle style,
    ICanvas* canvas
) noexcept {
    keel::f32 w = padX * 2.0f;
    if (seg.icon.IsValid()) {
        w += iconSize;
        if (!seg.text.empty()) {
            w += 4.0f;
        }
    }
    if (!seg.text.empty()) {
        const keel::f32 textW = (canvas != nullptr)
            ? canvas->MeasureTextStyled(seg.text.text, fontSize, style).x
            : TextUtil::MeasureWidth(seg.text, fontSize, nullptr);
        w += textW + 2.0f;
    }
    return keel::max(18.0f, w);
}

AddressBarLayout ComputeAddressBarLayout(
    Rect bounds,
    keel::ArrayRef<AddressBarSegment> segments,
    const AddressBarOptions& opts,
    UiSize size,
    bool hasHistory,
    bool editing,
    ICanvas* canvas,
    const UiTheme& theme
) {
    AddressBarLayout lay{};
    lay.boxRect = bounds;

    const SelectMetrics& m = theme.GetSelect(size);
    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
    const keel::f32 iconSz = m.iconSize;
    const keel::f32 segPadX = keel::max(4.0f, m.paddingX * 0.5f);
    const keel::f32 sepW = keel::max(14.0f, iconSz * 1.05f);
    const keel::f32 itemH = keel::max(16.0f, bounds.h - 4.0f);
    const keel::f32 itemY = bounds.y + (bounds.h - itemH) * 0.5f;

    keel::f32 leftX = bounds.x + m.paddingX;
    if (opts.leadingIcon.IsValid()) {
        const keel::f32 iconOptY = fontSize * 0.10f;
        lay.leadingIconRect = Rect(leftX, bounds.y + (bounds.h - iconSz) * 0.5f + iconOptY, iconSz, iconSz);
        leftX += iconSz + 6.0f;
    }

    keel::f32 rightX = bounds.x + bounds.w - m.paddingX;
    if (hasHistory) {
        const keel::f32 btnW = iconSz + 8.0f;
        const keel::f32 btnX = bounds.x + bounds.w - m.paddingX * 0.5f - btnW;
        lay.historyBtnRect = Rect(btnX, itemY, btnW, itemH);
        rightX = btnX - 4.0f;
    }

    lay.innerRect = Rect(leftX, bounds.y, keel::max(0.0f, rightX - leftX), bounds.h);
    if (editing || segments.empty() || lay.innerRect.w <= 4.0f) {
        return lay;
    }

    const keel::usize n = segments.size();
    keel::SmallArray<keel::f32, 16> segWidths;
    segWidths.reserve(n);
    for (keel::usize i = 0u; i < n; ++i) {
        const FontStyle segStyle = (i + 1u == n) ? FontStyle::Bold : FontStyle::Regular;
        segWidths.push_back(MeasureSegmentWidth(segments[i], fontSize, iconSz, segPadX, segStyle, canvas));
    }

    const keel::f32 trailingSepW = opts.showTrailingSeparator ? sepW : 0.0f;
    keel::f32 fullW = trailingSepW;
    for (keel::usize i = 0u; i < n; ++i) {
        if (i > 0u) fullW += sepW;
        fullW += segWidths[i];
    }

    keel::usize hiddenStart = 0u;
    keel::usize firstVis = 0u;
    const keel::f32 ellipsisW = keel::max(22.0f, TextUtil::MeasureWidth("...", fontSize, canvas) + segPadX * 2.0f);
    if (fullW > lay.innerRect.w && n > 1u) {
        const bool canPinRoot = (n > 2u) && segments[0u].openChildrenOnClick &&
            (segWidths[0u] + sepW + ellipsisW + sepW + trailingSepW + 24.0f < lay.innerRect.w);
        if (canPinRoot) {
            hiddenStart = 1u;
            keel::f32 used = segWidths[0u] + sepW + ellipsisW + sepW + trailingSepW + segWidths[n - 1u];
            firstVis = n - 1u;
            while (firstVis > 2u) {
                const keel::f32 nextW = segWidths[firstVis - 1u] + sepW;
                if (used + nextW > lay.innerRect.w) {
                    break;
                }
                used += nextW;
                --firstVis;
            }
        } else {
            // Keep as many trailing segments as fit alongside leading `... >`
            keel::f32 used = ellipsisW + sepW + trailingSepW + segWidths[n - 1u];
            firstVis = n - 1u;
            while (firstVis > 1u) {
                const keel::f32 nextW = segWidths[firstVis - 1u] + sepW;
                if (used + nextW > lay.innerRect.w) {
                    break;
                }
                used += nextW;
                --firstVis;
            }
        }
    }
    lay.hiddenStart = hiddenStart;
    lay.firstVisibleSegment = firstVis;

    keel::f32 x = lay.innerRect.x;
    const keel::f32 maxX = lay.innerRect.Right();

    if (hiddenStart > 0u) {
        const keel::f32 rw = keel::min(segWidths[0u], keel::max(0.0f, maxX - x));
        lay.slots.push_back(AddressBarSlot{SlotKind::Segment, 0u, Rect(x, itemY, rw, itemH)});
        x += rw;
        if (x + sepW <= maxX) {
            lay.slots.push_back(AddressBarSlot{SlotKind::Chevron, 0u, Rect(x, itemY, sepW, itemH)});
            x += sepW;
        }
    }

    if (firstVis > hiddenStart) {
        const keel::f32 w = keel::min(ellipsisW, keel::max(0.0f, maxX - x));
        lay.slots.push_back(AddressBarSlot{SlotKind::Ellipsis, hiddenStart, Rect(x, itemY, w, itemH)});
        x += w;
        if (x + sepW <= maxX) {
            lay.slots.push_back(AddressBarSlot{SlotKind::Chevron, firstVis - 1u, Rect(x, itemY, sepW, itemH)});
            x += sepW;
        }
    }

    for (keel::usize i = firstVis; i < n; ++i) {
        if (x >= maxX) {
            break;
        }
        const keel::f32 avail = maxX - x;
        const keel::f32 w = keel::min(segWidths[i], avail);
        lay.slots.push_back(AddressBarSlot{SlotKind::Segment, i, Rect(x, itemY, w, itemH)});
        x += w;

        const bool wantSep = (i + 1u < n) || opts.showTrailingSeparator;
        if (wantSep && x + sepW <= maxX) {
            lay.slots.push_back(AddressBarSlot{SlotKind::Chevron, i, Rect(x, itemY, sepW, itemH)});
            x += sepW;
        }
    }

    return lay;
}

[[nodiscard]] keel::usize CountEnabledOverflowSegments(
    keel::ArrayRef<AddressBarSegment> segments,
    keel::usize hiddenStart,
    keel::usize firstVisible
) noexcept {
    keel::usize count = 0u;
    const keel::usize end = keel::min(firstVisible, segments.size());
    for (keel::usize i = hiddenStart; i < end; ++i) {
        if (!segments[i].disabled) {
            ++count;
        }
    }
    return count;
}

[[nodiscard]] keel::usize MapEnabledOverflowIndex(
    keel::ArrayRef<AddressBarSegment> segments,
    keel::usize hiddenStart,
    keel::usize firstVisible,
    keel::usize rowIdx
) noexcept {
    keel::usize seen = 0u;
    const keel::usize end = keel::min(firstVisible, segments.size());
    for (keel::usize i = hiddenStart; i < end; ++i) {
        if (segments[i].disabled) {
            continue;
        }
        if (seen == rowIdx) {
            return i;
        }
        ++seen;
    }
    return segments.size();
}

[[nodiscard]] bool IsAddressBarSlotInteractive(
    const AddressBarSlot& slot,
    keel::ArrayRef<AddressBarSegment> segments,
    const AddressBarLayout& lay,
    bool hasChildrenCb
) noexcept {
    switch (slot.kind) {
        case SlotKind::Segment:
            return slot.segmentIndex < segments.size() && !segments[slot.segmentIndex].disabled;
        case SlotKind::Chevron:
            return hasChildrenCb && slot.segmentIndex < segments.size() && !segments[slot.segmentIndex].disabled;
        case SlotKind::Ellipsis:
            return CountEnabledOverflowSegments(segments, lay.hiddenStart, lay.firstVisibleSegment) > 0u;
    }
    return false;
}

void DrawSeparatorGlyph(
    ICanvas& canvas,
    Rect r,
    BreadcrumbSeparator style,
    bool openDown,
    Color col,
    keel::f32 iconSize,
    keel::f32 fontSize
) {
    // Align vector separator glyphs to the optical midline of adjacent segment text
    // (slightly below geometric center because baseline + x-height sit below cap center).
    const keel::f32 optY = fontSize * 0.12f;
    const keel::f32 gsz = iconSize * 0.72f;
    if (openDown) {
        Icon::ChevronDown().Draw(
            canvas,
            Rect(r.x + (r.w - gsz) * 0.5f, r.y + (r.h - gsz) * 0.5f + optY, gsz, gsz),
            col
        );
        return;
    }
    switch (style) {
        case BreadcrumbSeparator::Chevron:
            Icon::ChevronRight().Draw(
                canvas,
                Rect(r.x + (r.w - gsz) * 0.5f, r.y + (r.h - gsz) * 0.5f + optY, gsz, gsz),
                col
            );
            break;
        case BreadcrumbSeparator::Arrow:
            Icon::ArrowRight().Draw(
                canvas,
                Rect(r.x + (r.w - gsz) * 0.5f, r.y + (r.h - gsz) * 0.5f + optY, gsz, gsz),
                col
            );
            break;
        case BreadcrumbSeparator::Slash:
            canvas.DrawTextBox("/", r, fontSize * 0.9f, col, 0.5f, 0.5f, FontStyle::Regular);
            break;
        case BreadcrumbSeparator::Dot:
            canvas.DrawTextBox("\xE2\x80\xA2", r, fontSize * 0.85f, col, 0.5f, 0.5f, FontStyle::Regular);
            break;
    }
}

void RenderAddressBarNode(const Node* node, ICanvas& canvas, const UiTheme& theme) {
    const auto* data = node->As<AddressBarNodeData>();
    if (!data) {
        return;
    }

    const Rect bounds = node->computedRect;
    const UiSize size = data->activeSize;
    const SelectMetrics& m = theme.GetSelect(size);
    const ThemePalette& pal = theme.palette;
    const bool disabled = data->opts.disabled;
    const bool focused = node->focused || data->editing || data->historyOpen || (data->openChevronSlot >= 0);

    FieldFrame::Draw(canvas, theme, FieldFrameParams{
        .rect = bounds,
        .style = data->opts.style,
        .status = data->opts.status,
        .background = data->opts.background,
        .border = data->opts.border,
        .defaultRadius = m.cornerRadius,
        .hovered = node->hovered,
        .focused = focused,
        .active = data->historyOpen || (data->openChevronSlot >= 0),
        .disabled = disabled
    });

    const AddressBarLayout lay = ComputeAddressBarLayout(
        bounds,
        data->segments,
        data->opts,
        size,
        data->hasHistory,
        data->editing,
        &canvas,
        theme
    );

    const Color baseInk = disabled ? pal.textMuted : pal.textPrimary;
    const Color mutedInk = pal.textMuted;

    if (data->opts.leadingIcon.IsValid() && lay.leadingIconRect.w > 0.0f) {
        data->opts.leadingIcon.Draw(canvas, lay.leadingIconRect, disabled ? pal.textMuted : pal.textSecondary);
    }

    const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, size);
    const keel::f32 pillR = keel::max(2.0f, m.cornerRadius - 1.5f);

    if (lay.innerRect.w > 1.0f) {
        canvas.PushClip(lay.innerRect);
        if (data->editing) {
            const keel::StringRef display = data->editText;
            const keel::f32 textX = lay.innerRect.x - data->editScrollX;
            const keel::f32 textY = lay.innerRect.y + (lay.innerRect.h - fontSize) * 0.5f;

            if (!display.empty()) {
                const keel::usize selStart = keel::min(data->cursor, data->selAnchor);
                const keel::usize selEnd = keel::max(data->cursor, data->selAnchor);
                if (selEnd > selStart && selEnd <= display.size()) {
                    const keel::f32 x0 = textX + TextUtil::MeasureWidth(display.substr(0u, selStart), fontSize, &canvas);
                    const keel::f32 x1 = textX + TextUtil::MeasureWidth(display.substr(0u, selEnd), fontSize, &canvas);
                    const keel::f32 selH = keel::min(lay.innerRect.h - 4.0f, fontSize * 1.35f);
                    const keel::f32 selY = lay.innerRect.y + (lay.innerRect.h - selH) * 0.5f;
                    canvas.DrawRoundRect(
                        Rect(x0, selY, keel::max(2.0f, x1 - x0), selH),
                        2.0f,
                        pal.accent.WithAlpha(88u)
                    );
                }
                canvas.DrawTextBox(
                    display,
                    Rect(textX, lay.innerRect.y, keel::max(lay.innerRect.w + data->editScrollX + 32.0f, 16.0f), lay.innerRect.h),
                    fontSize,
                    baseInk,
                    0.0f,
                    0.5f,
                    FontStyle::Regular
                );
            } else if (!data->opts.placeholder.empty()) {
                canvas.DrawTextBox(
                    data->opts.placeholder.text,
                    lay.innerRect,
                    fontSize,
                    mutedInk,
                    0.0f,
                    0.5f,
                    FontStyle::Regular
                );
            }

            if (data->cursorVisible) {
                const keel::usize safeCur = keel::min(data->cursor, display.size());
                const keel::f32 curX = textX + TextUtil::MeasureWidth(display.substr(0u, safeCur), fontSize, &canvas);
                const keel::f32 curH = keel::min(lay.innerRect.h - 6.0f, fontSize * 1.25f);
                const keel::f32 curY = lay.innerRect.y + (lay.innerRect.h - curH) * 0.5f;
                canvas.DrawLine(
                    Vec2(curX, curY),
                    Vec2(curX, curY + curH),
                    pal.accent,
                    data->cursorWidth
                );
                keel::unused(textY);
            }
        } else {
            const keel::f32 segPadX = keel::max(4.0f, m.paddingX * 0.5f);
            for (keel::usize si = 0u; si < lay.slots.size(); ++si) {
                const AddressBarSlot& slot = lay.slots[si];
                const bool isHov = !disabled && (keel::as<keel::i32>(si) == data->hoveredSlot);
                const bool isOpenChev = (keel::as<keel::i32>(si) == data->openChevronSlot);

                if (slot.kind == SlotKind::Ellipsis) {
                    if (isHov || isOpenChev) {
                        canvas.DrawRoundRect(
                            slot.rect,
                            pillR,
                            isOpenChev ? pal.accent.WithAlpha(36u) : pal.surfaceHover
                        );
                    }
                    canvas.DrawTextBox("...", slot.rect, fontSize, isHov ? baseInk : mutedInk, 0.5f, 0.5f, FontStyle::Regular);
                } else if (slot.kind == SlotKind::Segment) {
                    const AddressBarSegment& seg = data->segments[slot.segmentIndex];
                    const bool segDisabled = disabled || seg.disabled;
                    const bool isLast = (slot.segmentIndex + 1u == data->segments.size());
                    if (isHov && !segDisabled) {
                        canvas.DrawRoundRect(slot.rect, pillR, pal.surfaceHover);
                    }
                    keel::f32 tx = slot.rect.x + segPadX;
                    if (seg.icon.IsValid()) {
                        const keel::f32 isz = m.iconSize * 0.9f;
                        const keel::f32 iconOptY = fontSize * 0.10f;
                        seg.icon.Draw(
                            canvas,
                            Rect(tx, slot.rect.y + (slot.rect.h - isz) * 0.5f + iconOptY, isz, isz),
                            segDisabled ? pal.textMuted : (isHov || isLast ? baseInk : pal.textSecondary)
                        );
                        tx += isz + 4.0f;
                    }
                    const Rect textBox(tx, slot.rect.y, keel::max(0.0f, slot.rect.Right() - tx - segPadX), slot.rect.h);
                    const Color txtCol = segDisabled
                        ? pal.textMuted
                        : (isHov || isLast ? pal.textPrimary : pal.textSecondary);
                    canvas.DrawTextBox(
                        seg.text.text,
                        textBox,
                        fontSize,
                        txtCol,
                        0.0f,
                        0.5f,
                        (isLast && !seg.disabled) ? FontStyle::Bold : FontStyle::Regular
                    );
                } else {
                    const bool segDisabled = disabled ||
                        (slot.segmentIndex < data->segments.size() && data->segments[slot.segmentIndex].disabled);
                    const bool interactiveChev = data->hasChildrenCb && !segDisabled;
                    if (interactiveChev && (isHov || isOpenChev)) {
                        canvas.DrawRoundRect(
                            slot.rect,
                            pillR,
                            isOpenChev ? pal.accent.WithAlpha(36u) : pal.surfaceHover
                        );
                    }
                    const Color chevCol = isOpenChev
                        ? pal.accent
                        : (interactiveChev && isHov ? baseInk : mutedInk);
                    DrawSeparatorGlyph(canvas, slot.rect, data->opts.separator, isOpenChev, chevCol, m.iconSize, fontSize);
                }
            }
        }
        canvas.PopClip();
    }

    if (data->hasHistory && lay.historyBtnRect.w > 0.0f) {
        if (!disabled && (data->historyHovered || data->historyOpen)) {
            canvas.DrawRoundRect(
                lay.historyBtnRect,
                pillR,
                data->historyOpen ? pal.accent.WithAlpha(36u) : pal.surfaceHover
            );
        }
        const keel::f32 gsz = m.iconSize * 0.85f;
        const keel::f32 optY = fontSize * 0.10f;
        const Rect iconR(
            lay.historyBtnRect.x + (lay.historyBtnRect.w - gsz) * 0.5f,
            lay.historyBtnRect.y + (lay.historyBtnRect.h - gsz) * 0.5f + optY,
            gsz,
            gsz
        );
        const Color chevCol = disabled ? pal.textMuted : (data->historyOpen ? pal.accent : pal.textSecondary);
        if (data->historyOpen) {
            Icon::ChevronUp().Draw(canvas, iconR, chevCol);
        } else {
            Icon::ChevronDown().Draw(canvas, iconR, chevCol);
        }
    }
}

Rect ComputePopupRect(
    const Context& ctx,
    Rect anchorRect,
    keel::f32 minPopupW,
    keel::f32 maxPopupW,
    keel::usize itemCount,
    keel::u32 maxVisibleItems,
    const SelectMetrics& m
) noexcept {
    const keel::usize effItems = keel::max<keel::usize>(1u, itemCount);
    const keel::usize visRows = keel::min<keel::usize>(effItems, keel::max<keel::u32>(1u, maxVisibleItems));
    const keel::f32 popupW = keel::clamp(minPopupW, 120.0f, keel::max(120.0f, maxPopupW));
    keel::f32 popupH = keel::as<keel::f32>(visRows) * m.itemHeight + 8.0f;

    keel::f32 popupX = anchorRect.x;
    keel::f32 popupY = anchorRect.Bottom() + 3.0f;
    const Rect vp = ctx.GetPopupViewportRect();
    if (vp.h > 0.0f) {
        const keel::f32 availDown = vp.Bottom() - popupY - 6.0f;
        const keel::f32 availUp = anchorRect.y - 3.0f - (vp.y + 6.0f);
        if (popupY + popupH > vp.Bottom() - 6.0f && availUp > availDown) {
            popupH = keel::min(popupH, keel::max(m.itemHeight + 8.0f, availUp));
            popupY = keel::max(vp.y + 6.0f, anchorRect.y - 3.0f - popupH);
        } else if (popupY + popupH > vp.Bottom() - 6.0f) {
            popupH = keel::max(keel::min(m.itemHeight + 8.0f, vp.h - 8.0f), availDown);
            popupY = keel::clamp(popupY, vp.y + 4.0f, keel::max(vp.y + 4.0f, vp.Bottom() - popupH - 4.0f));
        }
    }
    if (vp.w > 0.0f) {
        popupX = keel::clamp(popupX, vp.x + 4.0f, keel::max(vp.x + 4.0f, vp.Right() - popupW - 4.0f));
    }
    return Rect(popupX, popupY, popupW, popupH);
}

} // namespace

Vec2 detail::AddressBar::Measure(
    const AddressBarOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) {
    keel::unused(canvas);
    const SelectMetrics& m = theme.GetSelect(size);
    const ControlSpec ctrl = EffectiveAddressBarControl(opts, size, theme);
    const bool hasExplicitW = ctrl.width.IsFixed();
    keel::f32 w = hasExplicitW ? ctrl.width.Dp() : m.defaultWidth;
    if (ctrl.minWidth.has_value()) {
        w = keel::max(*ctrl.minWidth, w);
    } else if (!hasExplicitW) {
        w = keel::max(m.minWidth, w);
    }
    return Vec2(w, m.defaultHeight);
}

AddressBarResult detail::AddressBar::Run(
    Context& ctx,
    keel::StringSink text,
    keel::ArrayRef<AddressBarSegment> segments,
    keel::ArrayRef<AddressBarHistoryItem> history,
    const AddressBarCallbacks& callbacks,
    const AddressBarOptions& opts,
    keel::CallSite loc
) {
    AddressBarResult out{};
    const UiTheme& theme = ctx.GetTheme();
    const UiSize activeSize = opts.size;
    const SelectMetrics& m = theme.GetSelect(activeSize);
    const ScrollbarMetrics& sbm = theme.GetScrollbar(activeSize);
    ICanvas* canvas = ctx.GetCanvas();

    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const bool hasHistory = !history.empty();
    const bool hasChildrenCb = static_cast<bool>(callbacks.onChildren);
    const bool hasCompleteCb = static_cast<bool>(callbacks.onComplete);
    const keel::StringRef currentText = text.valid() ? text.as_ref() : keel::StringRef{};

    const Id id = ctx.MakeChildId(loc);
    AddressBarPersistState& state = ctx.GetOrCreateState<AddressBarPersistState>(id);

    const Rect prevBounds = ctx.GetPrevFrameBounds(id);
    const Vec2 mousePos = ctx.GetMousePos();
    const bool wasOpen = ctx.IsPopupOpen(id);
    if (!wasOpen && state.popupMode != AddressBarPopupMode::None) {
        if (state.popupMode == AddressBarPopupMode::Completion && state.editing) {
            state.completionDismissed = true;
        }
        state.popupMode = AddressBarPopupMode::None;
        state.cachedChildren.clear();
        state.draggingScrollbar = false;
        state.scrollbarHovered = false;
        state.scrollbarActive = false;
        state.highlightedRow = -1;
    }

    ctx.RegisterFocusable(id, effectiveDisabled);
    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
    }
    out.response = res;
    const bool isFocused = ctx.IsFocused(id) && !effectiveDisabled;

    const AddressBarLayout prevLay = ComputeAddressBarLayout(
        prevBounds,
        segments,
        opts,
        activeSize,
        hasHistory,
        state.editing,
        canvas,
        theme
    );

    // ── 1. Handle open popup interaction (History / SegmentChildren / Overflow) ──
    bool isOpen = wasOpen;
    keel::i32 hoveredPopupRow = -1;

    auto closePopup = [&]() {
        ctx.ClosePopup();
        isOpen = false;
        state.popupMode = AddressBarPopupMode::None;
        state.cachedChildren.clear();
        state.draggingScrollbar = false;
        state.scrollbarHovered = false;
        state.scrollbarActive = false;
        state.highlightedRow = -1;
    };

    auto getActivePopupCount = [&]() noexcept -> keel::usize {
        switch (state.popupMode) {
            case AddressBarPopupMode::History:
                return history.size();
            case AddressBarPopupMode::SegmentChildren:
            case AddressBarPopupMode::Completion:
                return state.cachedChildren.size();
            case AddressBarPopupMode::Overflow:
                return CountEnabledOverflowSegments(segments, prevLay.hiddenStart, prevLay.firstVisibleSegment);
            case AddressBarPopupMode::None:
                return 0u;
        }
        return 0u;
    };

    auto commitPopupSelection = [&](keel::usize rowIdx) {
        if (state.popupMode == AddressBarPopupMode::History) {
            if (rowIdx < history.size()) {
                if (text.valid()) {
                    text.assign(history[rowIdx].text.text);
                }
                out.selectedHistory = rowIdx;
                out.response.changed = true;
            }
        } else if (state.popupMode == AddressBarPopupMode::SegmentChildren) {
            if (rowIdx < state.cachedChildren.size()) {
                const AddressBarEntry& e = state.cachedChildren[rowIdx];
                out.childSegment = state.popupSegmentIdx;
                out.selectedChildText = ctx.AllocString(e.text.as_ref());
                out.selectedChildValue = ctx.AllocString(e.value.empty() ? e.text.as_ref() : e.value.as_ref());
                out.response.changed = true;
            }
        } else if (state.popupMode == AddressBarPopupMode::Completion) {
            if (rowIdx < state.cachedChildren.size()) {
                const AddressBarEntry& e = state.cachedChildren[rowIdx];
                const keel::StringRef chosen = e.value.empty() ? e.text.as_ref() : e.value.as_ref();
                if (text.valid()) {
                    text.assign(chosen);
                }
                state.editing = false;
                state.editScrollX = 0.0f;
                state.completionDismissed = false;
                state.completionInitialized = false;
                out.submittedText = true;
                out.response.submitted = true;
                out.response.changed = true;
            }
        } else if (state.popupMode == AddressBarPopupMode::Overflow) {
            const keel::usize segIdx = MapEnabledOverflowIndex(
                segments, prevLay.hiddenStart, prevLay.firstVisibleSegment, rowIdx
            );
            if (segIdx < segments.size()) {
                out.clickedSegment = segIdx;
                out.response.changed = true;
            }
        }
        closePopup();
        ctx.RequestRepaint(2);
    };

    if (isOpen && wasOpen && !effectiveDisabled) {
        auto hitScope = ctx.ScopedOverlayHitCheck(id);
        const Rect popupRect = ctx.GetOpenPopupRect();
        const keel::usize itemCount = getActivePopupCount();
        const keel::f32 viewportH = keel::max(0.0f, popupRect.h - 8.0f);
        const keel::f32 totalContentH = keel::as<keel::f32>(itemCount) * m.itemHeight;
        const keel::f32 maxScrollY = keel::max(0.0f, totalContentH - viewportH);
        const bool hasScrollbar = (maxScrollY > 0.5f);
        state.popupScrollY = keel::clamp(state.popupScrollY, 0.0f, maxScrollY);

        auto scrollRowIntoView = [&](keel::usize rowIdx) {
            const keel::f32 rowTop = keel::as<keel::f32>(rowIdx) * m.itemHeight;
            const keel::f32 rowBot = rowTop + m.itemHeight;
            if (rowTop < state.popupScrollY) {
                state.popupScrollY = rowTop;
            } else if (rowBot > state.popupScrollY + viewportH) {
                state.popupScrollY = keel::clamp(rowBot - viewportH, 0.0f, maxScrollY);
            }
        };

        if (hasScrollbar && popupRect.Contains(mousePos)) {
            const Vec2 wheel = ctx.GetMouseWheel();
            if (wheel.y != 0.0f || wheel.x != 0.0f) {
                state.popupScrollY = keel::clamp(state.popupScrollY - wheel.y * sbm.scrollStep, 0.0f, maxScrollY);
                ctx.ConsumeMouseWheel();
            }
        }

        state.scrollbarHovered = false;
        if (hasScrollbar && popupRect.h > 10.0f) {
            const Rect sbViewport(popupRect.x + 1.0f, popupRect.y + 1.0f, keel::max(0.0f, popupRect.w - 2.0f), keel::max(0.0f, popupRect.h - 2.0f));
            const ScrollbarGeometry sbGeom = Scrollbar::ComputeAxis(
                sbViewport, sbViewport.h + maxScrollY, state.popupScrollY, false, sbm, theme.scrollbarStyle
            );
            const bool overStart = sbGeom.hasButtons && sbGeom.startButtonRect.Contains(mousePos);
            const bool overEnd = sbGeom.hasButtons && sbGeom.endButtonRect.Contains(mousePos);
            const bool overThumb = !overStart && !overEnd && sbGeom.hitThumbRect.Contains(mousePos);
            const bool overTrack = sbGeom.hitTrackRect.Contains(mousePos);
            state.scrollbarHovered = overStart || overEnd || overThumb || overTrack;

            if (ctx.IsMouseClicked() && state.scrollbarHovered) {
                if (overStart) {
                    state.popupScrollY = keel::max(0.0f, state.popupScrollY - sbm.scrollStep);
                } else if (overEnd) {
                    state.popupScrollY = keel::min(maxScrollY, state.popupScrollY + sbm.scrollStep);
                } else if (overThumb) {
                    state.draggingScrollbar = true;
                    state.dragStartMouseY = mousePos.y;
                    state.dragStartScrollY = state.popupScrollY;
                    ctx.SetActiveId(id);
                } else if (mousePos.y < sbGeom.thumbRect.y) {
                    state.popupScrollY = keel::max(0.0f, state.popupScrollY - viewportH * 0.8f);
                } else if (mousePos.y > sbGeom.thumbRect.Bottom()) {
                    state.popupScrollY = keel::min(maxScrollY, state.popupScrollY + viewportH * 0.8f);
                }
                ctx.ConsumeMouseClick();
            }
            if (state.draggingScrollbar) {
                if (ctx.IsMouseDown()) {
                    state.scrollbarActive = true;
                    if (sbGeom.travel > 0.5f) {
                        const keel::f32 dy = mousePos.y - state.dragStartMouseY;
                        state.popupScrollY = keel::clamp(
                            state.dragStartScrollY + (dy / sbGeom.travel) * maxScrollY,
                            0.0f,
                            maxScrollY
                        );
                    }
                } else {
                    state.draggingScrollbar = false;
                    state.scrollbarActive = false;
                }
            }
        }

        const keel::f32 sbReserve = hasScrollbar ? (sbm.trackWidth + sbm.margin * 2.0f + 2.0f) : 0.0f;
        const Rect itemsViewport(popupRect.x + 4.0f, popupRect.y + 4.0f, keel::max(0.0f, popupRect.w - 8.0f - sbReserve), viewportH);
        if (!state.draggingScrollbar && itemsViewport.Contains(mousePos) && itemCount > 0u) {
            for (keel::usize r = 0u; r < itemCount; ++r) {
                const Rect rowR(
                    itemsViewport.x,
                    itemsViewport.y + keel::as<keel::f32>(r) * m.itemHeight - state.popupScrollY,
                    itemsViewport.w,
                    m.itemHeight
                );
                if (rowR.Bottom() <= itemsViewport.y || rowR.y >= itemsViewport.Bottom()) {
                    continue;
                }
                if (rowR.Contains(mousePos)) {
                    hoveredPopupRow = keel::as<keel::i32>(r);
                    if (state.popupMode != AddressBarPopupMode::Completion) {
                        state.highlightedRow = hoveredPopupRow;
                    }
                    if (ctx.IsMouseReleased()) {
                        ctx.ConsumeMouseClick();
                        commitPopupSelection(r);
                        break;
                    }
                }
            }
        }

        if (isOpen) {
            const bool isCompletionPopup = (state.popupMode == AddressBarPopupMode::Completion);
            if (ctx.ConsumeAction(KeyAction::Cancel)) {
                if (isCompletionPopup) {
                    state.completionDismissed = true;
                }
                closePopup();
                ctx.RequestRepaint(2);
            } else if (!isCompletionPopup && ctx.ConsumeAction(KeyAction::Confirm) && itemCount > 0u) {
                const keel::usize chosen = (state.highlightedRow >= 0 && keel::as<keel::usize>(state.highlightedRow) < itemCount)
                    ? keel::as<keel::usize>(state.highlightedRow)
                    : 0u;
                commitPopupSelection(chosen);
            } else if (ctx.ConsumeKey(Key::Down) && itemCount > 0u) {
                const keel::i32 nxt = (state.highlightedRow < 0)
                    ? 0
                    : keel::min(state.highlightedRow + 1, keel::as<keel::i32>(itemCount - 1u));
                state.highlightedRow = nxt;
                scrollRowIntoView(keel::as<keel::usize>(nxt));
                ctx.RequestRepaint(2);
            } else if (ctx.ConsumeKey(Key::Up) && itemCount > 0u) {
                const keel::i32 prv = (state.highlightedRow <= 0) ? 0 : (state.highlightedRow - 1);
                state.highlightedRow = prv;
                scrollRowIntoView(keel::as<keel::usize>(prv));
                ctx.RequestRepaint(2);
            } else if (!isCompletionPopup && ctx.ConsumeKey(Key::Home) && itemCount > 0u) {
                state.highlightedRow = 0;
                scrollRowIntoView(0u);
            } else if (!isCompletionPopup && ctx.ConsumeKey(Key::End) && itemCount > 0u) {
                state.highlightedRow = keel::as<keel::i32>(itemCount - 1u);
                scrollRowIntoView(itemCount - 1u);
            }
        }
    }

    // ── 2. Field Clicks (History button, Breadcrumb segments/chevrons, or Enter Edit Mode) ──
    bool justEnteredEdit = false;
    bool historyHovered = false;
    keel::i32 hoveredSlot = -1;

    if (!effectiveDisabled && res.hovered && prevBounds.w > 0.0f && prevBounds.h > 0.0f) {
        historyHovered = hasHistory && prevLay.historyBtnRect.Contains(mousePos);
        if (!historyHovered && !state.editing) {
            for (keel::usize si = 0u; si < prevLay.slots.size(); ++si) {
                if (prevLay.slots[si].rect.Contains(mousePos)) {
                    if (IsAddressBarSlotInteractive(prevLay.slots[si], segments, prevLay, hasChildrenCb)) {
                        hoveredSlot = keel::as<keel::i32>(si);
                    }
                    break;
                }
            }
        }
    }

    if (!effectiveDisabled && res.clicked) {
        if (hasHistory && prevLay.historyBtnRect.Contains(mousePos)) {
            if (state.editing) {
                state.editing = false;
            }
            if (isOpen && state.popupMode == AddressBarPopupMode::History) {
                closePopup();
            } else {
                state.popupMode = AddressBarPopupMode::History;
                state.cachedChildren.clear();
                state.popupScrollY = 0.0f;
                state.highlightedRow = -1;
                for (keel::usize hi = 0u; hi < history.size(); ++hi) {
                    if (history[hi].text.text == currentText) {
                        state.highlightedRow = keel::as<keel::i32>(hi);
                        break;
                    }
                }
                const Rect pr = ComputePopupRect(
                    ctx, prevBounds, prevBounds.w, prevBounds.w,
                    history.size(), opts.maxVisiblePopupItems, m
                );
                ctx.OpenPopup(id, pr);
                isOpen = true;
                ctx.RequestFocus(id, FocusReason::Pointer);
            }
            ctx.RequestRepaint(2);
        } else if (!state.editing) {
            auto openSegmentChildren = [&](keel::usize segIdx, Rect anchorRect) {
                if (isOpen && state.popupMode == AddressBarPopupMode::SegmentChildren &&
                    state.popupSegmentIdx == segIdx) {
                    closePopup();
                } else {
                    state.popupMode = AddressBarPopupMode::SegmentChildren;
                    state.popupSegmentIdx = segIdx;
                    state.cachedChildren.clear();
                    callbacks.onChildren(segIdx, state.cachedChildren);
                    state.popupScrollY = 0.0f;
                    state.highlightedRow = -1;
                    keel::f32 maxW = 160.0f;
                    const keel::f32 fsz = theme.GetFontSize(TextRole::LabelMedium, activeSize);
                    const keel::f32 sfxFsz = theme.GetFontSize(TextRole::LabelSmall, activeSize);
                    for (keel::usize ci = 0u; ci < state.cachedChildren.size(); ++ci) {
                        if (state.cachedChildren[ci].active) {
                            state.highlightedRow = keel::as<keel::i32>(ci);
                        }
                        keel::f32 rowW = TextUtil::MeasureWidth(state.cachedChildren[ci].text.as_ref(), fsz, canvas) +
                                         m.paddingX * 2.0f + m.iconSize + 28.0f;
                        if (!state.cachedChildren[ci].suffix.empty()) {
                            rowW += TextUtil::MeasureWidth(state.cachedChildren[ci].suffix.as_ref(), sfxFsz, canvas) + 18.0f;
                        }
                        maxW = keel::max(maxW, rowW);
                    }
                    const Rect pr = ComputePopupRect(
                        ctx, anchorRect, maxW, 420.0f,
                        state.cachedChildren.size(), opts.maxVisiblePopupItems, m
                    );
                    if (state.highlightedRow >= 0 && state.cachedChildren.size() > opts.maxVisiblePopupItems) {
                        const keel::f32 visH = keel::max(1.0f, pr.h - 8.0f);
                        const keel::f32 totalH = keel::as<keel::f32>(state.cachedChildren.size()) * m.itemHeight;
                        const keel::f32 maxSc = keel::max(0.0f, totalH - visH);
                        const keel::f32 targetY = keel::as<keel::f32>(state.highlightedRow) * m.itemHeight - visH * 0.5f + m.itemHeight * 0.5f;
                        state.popupScrollY = keel::clamp(targetY, 0.0f, maxSc);
                    }
                    ctx.OpenPopup(id, pr);
                    isOpen = true;
                    ctx.RequestFocus(id, FocusReason::Pointer);
                }
                ctx.RequestRepaint(2);
            };

            bool handledSlot = false;
            for (keel::usize si = 0u; si < prevLay.slots.size(); ++si) {
                const AddressBarSlot& slot = prevLay.slots[si];
                if (!slot.rect.Contains(mousePos)) {
                    continue;
                }
                handledSlot = true;
                if (slot.kind == SlotKind::Segment) {
                    if (slot.segmentIndex >= segments.size() || segments[slot.segmentIndex].disabled) {
                        if (isOpen) {
                            closePopup();
                            ctx.RequestRepaint(2);
                        }
                    } else if (segments[slot.segmentIndex].openChildrenOnClick && hasChildrenCb) {
                        openSegmentChildren(slot.segmentIndex, slot.rect);
                    } else {
                        if (isOpen) closePopup();
                        out.clickedSegment = slot.segmentIndex;
                        out.response.changed = true;
                        ctx.RequestRepaint(2);
                    }
                } else if (slot.kind == SlotKind::Ellipsis) {
                    const keel::usize hiddenCount = CountEnabledOverflowSegments(
                        segments, prevLay.hiddenStart, prevLay.firstVisibleSegment
                    );
                    if (isOpen && state.popupMode == AddressBarPopupMode::Overflow) {
                        closePopup();
                    } else if (hiddenCount > 0u) {
                        state.popupMode = AddressBarPopupMode::Overflow;
                        state.cachedChildren.clear();
                        state.popupScrollY = 0.0f;
                        state.highlightedRow = 0;
                        keel::f32 maxW = 150.0f;
                        const keel::f32 fsz = theme.GetFontSize(TextRole::LabelMedium, activeSize);
                        const keel::usize endOi = keel::min(prevLay.firstVisibleSegment, segments.size());
                        for (keel::usize oi = prevLay.hiddenStart; oi < endOi; ++oi) {
                            if (segments[oi].disabled) {
                                continue;
                            }
                            maxW = keel::max(maxW, TextUtil::MeasureWidth(segments[oi].text, fsz, canvas) + m.paddingX * 2.0f + m.iconSize + 24.0f);
                        }
                        const Rect pr = ComputePopupRect(
                            ctx, slot.rect, maxW, 340.0f,
                            hiddenCount, opts.maxVisiblePopupItems, m
                        );
                        ctx.OpenPopup(id, pr);
                        isOpen = true;
                        ctx.RequestFocus(id, FocusReason::Pointer);
                    } else if (isOpen) {
                        closePopup();
                    }
                    ctx.RequestRepaint(2);
                } else if (slot.kind == SlotKind::Chevron) {
                    const bool segDisabled = slot.segmentIndex >= segments.size() || segments[slot.segmentIndex].disabled;
                    if (segDisabled) {
                        if (isOpen) {
                            closePopup();
                            ctx.RequestRepaint(2);
                        }
                    } else if (hasChildrenCb) {
                        openSegmentChildren(slot.segmentIndex, slot.rect);
                    } else if (opts.editable) {
                        handledSlot = false;
                    }
                }
                break;
            }

            if (!handledSlot && opts.editable) {
                if (isOpen) closePopup();
                state.editing = true;
                state.editScrollX = 0.0f;
                state.completionDismissed = false;
                state.completionInitialized = false;
                state.lastCompletedQuery = keel::String::from(currentText);
                state.lastCompletionRevision = opts.completionRevision;
                justEnteredEdit = true;
                ctx.RequestFocus(id, FocusReason::Pointer);
                keel::discard(ctx.EnsureTextEdit(id, currentText, /*multiline=*/false, /*readOnly=*/false));
                ctx.SetTextEditBuffer(id, currentText);
                ctx.SetTextEditCursor(id, currentText.size(), 0u);
                ctx.RequestRepaint(2);
            }
        }
    }

    // ── 3. Inline Text Edit Mode Processing ──────────────────────────────────
    keel::StringRef editDisplayText = currentText;
    keel::usize cursor = 0u;
    keel::usize selAnchor = 0u;

    if (state.editing) {
        const bool hasActiveEdit = ctx.HasActiveTextEdit(id);
        if (effectiveDisabled || (!isFocused && !hasActiveEdit && !justEnteredEdit)) {
            state.editing = false;
            state.editScrollX = 0.0f;
            state.completionDismissed = false;
            state.completionInitialized = false;
            if (isOpen && state.popupMode == AddressBarPopupMode::Completion) {
                closePopup();
            }
            ctx.RequestRepaint(2);
        } else {
            const keel::f32 fontSize = theme.GetFontSize(TextRole::LabelMedium, activeSize);
            const keel::StringRef curBuf = ctx.EnsureTextEdit(id, currentText, /*multiline=*/false, /*readOnly=*/false);

            if (!justEnteredEdit && prevLay.innerRect.w > 1.0f &&
                !prevLay.historyBtnRect.Contains(mousePos) &&
                (res.pressed || ctx.IsMouseClicked()) && prevBounds.Contains(mousePos)) {
                const keel::f32 localX = mousePos.x - (prevLay.innerRect.x - state.editScrollX);
                const keel::usize hitIdx = keel::utf8_clamp_boundary(
                    curBuf,
                    TextUtil::HitTestIndex(curBuf, localX, fontSize, canvas)
                );
                if (ctx.IsMouseClicked()) {
                    const keel::f64 now = ctx.GetCurrentTime();
                    const bool multi = (now - state.lastClickTime < 0.4) &&
                                       (keel::abs(mousePos.x - state.lastClickPos.x) < 6.0f) &&
                                       (keel::abs(mousePos.y - state.lastClickPos.y) < 6.0f);
                    state.clickCount = multi ? (state.clickCount + 1) : 1;
                    state.lastClickTime = now;
                    state.lastClickPos = mousePos;
                    if (state.clickCount == 1) {
                        state.draggingWord = false;
                        const keel::usize anc = ctx.GetKeyModifiers().shift ? ctx.GetTextEditAnchor(id) : hitIdx;
                        ctx.SetTextEditCursor(id, hitIdx, anc);
                    } else if (state.clickCount == 2) {
                        keel::usize ws = 0u;
                        keel::usize we = 0u;
                        TextUtil::SelectWordAt(curBuf, hitIdx, ws, we);
                        state.draggingWord = true;
                        state.wordDragStart = keel::utf8_clamp_boundary(curBuf, ws);
                        state.wordDragEnd = keel::utf8_clamp_boundary(curBuf, we);
                        ctx.SetTextEditCursor(id, state.wordDragEnd, state.wordDragStart);
                    } else {
                        state.draggingWord = false;
                        ctx.SetTextEditCursor(id, curBuf.size(), 0u);
                    }
                } else if (res.pressed) {
                    if (state.clickCount >= 3) {
                        ctx.SetTextEditCursor(id, curBuf.size(), 0u);
                    } else if (state.draggingWord) {
                        keel::usize ws = 0u;
                        keel::usize we = 0u;
                        TextUtil::SelectWordAt(curBuf, hitIdx, ws, we);
                        ws = keel::utf8_clamp_boundary(curBuf, ws);
                        we = keel::utf8_clamp_boundary(curBuf, we);
                        if (hitIdx < state.wordDragStart) {
                            ctx.SetTextEditCursor(id, ws, state.wordDragEnd);
                        } else {
                            ctx.SetTextEditCursor(id, we, state.wordDragStart);
                        }
                    } else {
                        ctx.SetTextEditCursor(id, hitIdx, ctx.GetTextEditAnchor(id));
                    }
                }
            }

            bool editChanged = false;
            bool editSubmitted = false;
            editDisplayText = ctx.GetOrStartTextEdit(
                id,
                currentText,
                cursor,
                selAnchor,
                editChanged,
                editSubmitted,
                /*multiline=*/false,
                /*readOnly=*/false
            );

            auto refreshCompletions = [&](keel::StringRef query) {
                state.lastCompletedQuery = keel::String::from(query);
                state.lastCompletionRevision = opts.completionRevision;
                state.completionInitialized = true;
                state.cachedChildren.clear();
                callbacks.onComplete(query, state.cachedChildren);
                if (!state.cachedChildren.empty() && prevBounds.w > 1.0f) {
                    state.popupMode = AddressBarPopupMode::Completion;
                    state.popupScrollY = 0.0f;
                    state.highlightedRow = -1;
                    const Rect pr = ComputePopupRect(
                        ctx, prevBounds, prevBounds.w, keel::max(prevBounds.w, 420.0f),
                        state.cachedChildren.size(), opts.maxVisiblePopupItems, m
                    );
                    ctx.OpenPopup(id, pr);
                    isOpen = true;
                } else if (isOpen && state.popupMode == AddressBarPopupMode::Completion) {
                    closePopup();
                }
                ctx.RequestRepaint(2);
            };

            if (ctx.ConsumeAction(KeyAction::Cancel)) {
                state.editing = false;
                state.editScrollX = 0.0f;
                state.completionDismissed = false;
                state.completionInitialized = false;
                if (isOpen && state.popupMode == AddressBarPopupMode::Completion) {
                    closePopup();
                }
                ctx.SetTextEditBuffer(id, currentText);
                ctx.RequestRepaint(2);
            } else if (editSubmitted) {
                keel::String chosenCopy;
                keel::StringRef finalVal = editDisplayText;
                if (isOpen &&
                    state.popupMode == AddressBarPopupMode::Completion &&
                    state.highlightedRow >= 0 &&
                    keel::as<keel::usize>(state.highlightedRow) < state.cachedChildren.size()) {
                    const AddressBarEntry& ce = state.cachedChildren[keel::as<keel::usize>(state.highlightedRow)];
                    chosenCopy = ce.value.empty() ? ce.text.clone() : ce.value.clone();
                    finalVal = chosenCopy.as_ref();
                }
                if (text.valid()) {
                    text.assign(finalVal);
                }
                if (isOpen && state.popupMode == AddressBarPopupMode::Completion) {
                    closePopup();
                }
                state.editing = false;
                state.editScrollX = 0.0f;
                state.completionDismissed = false;
                state.completionInitialized = false;
                out.submittedText = true;
                out.response.submitted = true;
                out.response.changed = true;
                ctx.RequestRepaint(2);
            } else if (!isFocused && !justEnteredEdit) {
                if (isOpen && state.popupMode == AddressBarPopupMode::Completion) {
                    closePopup();
                }
                state.editing = false;
                state.editScrollX = 0.0f;
                state.completionDismissed = false;
                state.completionInitialized = false;
                ctx.RequestRepaint(2);
            } else {
                // Handle Tab completion & manual trigger (Ctrl+Space / Down) & live/async refresh
                if (hasCompleteCb && !justEnteredEdit) {
                    bool appliedTab = false;
                    if (isOpen &&
                        state.popupMode == AddressBarPopupMode::Completion &&
                        !state.cachedChildren.empty() &&
                        ctx.ConsumeKey(Key::Tab)) {
                        const keel::usize pickIdx =
                            (state.highlightedRow >= 0 &&
                             keel::as<keel::usize>(state.highlightedRow) < state.cachedChildren.size())
                            ? keel::as<keel::usize>(state.highlightedRow)
                            : 0u;
                        const AddressBarEntry& ce = state.cachedChildren[pickIdx];
                        keel::String nextBuf = !ce.tabValue.empty()
                            ? ce.tabValue.clone()
                            : (ce.value.empty() ? ce.text.clone() : ce.value.clone());
                        ctx.SetTextEditBuffer(id, nextBuf.as_ref());
                        ctx.SetTextEditCursor(id, nextBuf.size(), nextBuf.size());
                        cursor = nextBuf.size();
                        selAnchor = nextBuf.size();
                        editDisplayText = ctx.AllocString(nextBuf.as_ref());
                        state.completionDismissed = false;
                        refreshCompletions(nextBuf.as_ref());
                        appliedTab = true;
                    }

                    if (!appliedTab) {
                        const KeyModifiers mods = ctx.GetKeyModifiers();
                        const bool manualTrigger =
                            ((mods.ctrl || mods.super) && ctx.ConsumeKey(Key::Space)) ||
                            (!isOpen && ctx.ConsumeKey(Key::Down));
                        const bool queryChanged = (editDisplayText != state.lastCompletedQuery.as_ref());
                        const bool revChanged = (opts.completionRevision != state.lastCompletionRevision);

                        if (manualTrigger) {
                            state.completionDismissed = false;
                            refreshCompletions(editDisplayText);
                        } else if (queryChanged) {
                            state.completionDismissed = false;
                            refreshCompletions(editDisplayText);
                        } else if (revChanged && !state.completionDismissed && state.completionInitialized) {
                            refreshCompletions(editDisplayText);
                        }
                    }
                }

                if (prevLay.innerRect.w > 2.0f) {
                    const keel::usize safeCur = keel::min(cursor, editDisplayText.size());
                    const keel::f32 curX = TextUtil::MeasureWidth(editDisplayText.substr(0u, safeCur), fontSize, canvas);
                    const keel::f32 fullW = TextUtil::MeasureWidth(editDisplayText, fontSize, canvas);
                    const keel::f32 visW = keel::max(1.0f, prevLay.innerRect.w - 4.0f);
                    if (curX < state.editScrollX) {
                        state.editScrollX = curX;
                    } else if (curX > state.editScrollX + visW) {
                        state.editScrollX = curX - visW;
                    }
                    state.editScrollX = keel::clamp(state.editScrollX, 0.0f, keel::max(0.0f, fullW - visW));
                }
            }
        }
    }

    // ── 4. Register Overlay Render Callback for Open Popup (Reuses Select::RenderPopup) ──
    keel::i32 openChevronSlot = -1;
    if (isOpen && state.popupMode != AddressBarPopupMode::None) {
        if (state.popupMode == AddressBarPopupMode::SegmentChildren) {
            for (keel::usize si = 0u; si < prevLay.slots.size(); ++si) {
                if (prevLay.slots[si].kind == SlotKind::Chevron &&
                    prevLay.slots[si].segmentIndex == state.popupSegmentIdx) {
                    openChevronSlot = keel::as<keel::i32>(si);
                    break;
                }
            }
        } else if (state.popupMode == AddressBarPopupMode::Overflow) {
            for (keel::usize si = 0u; si < prevLay.slots.size(); ++si) {
                if (prevLay.slots[si].kind == SlotKind::Ellipsis) {
                    openChevronSlot = keel::as<keel::i32>(si);
                    break;
                }
            }
        }

        const keel::usize itemCount = getActivePopupCount();
        SelectItem* popupItems = (itemCount > 0u)
            ? ctx.GetArena().create_array<SelectItem>(itemCount)
            : nullptr;
        keel::usize selectedIdx = keel::usize(-1);

        if (state.popupMode == AddressBarPopupMode::History) {
            for (keel::usize i = 0u; i < itemCount; ++i) {
                SelectItem si{};
                si.text = ctx.AllocText(history[i].text);
                if (history[i].icon.IsValid()) {
                    si.prefix.icon = history[i].icon;
                }
                if (history[i].text.text == currentText) {
                    selectedIdx = i;
                }
                popupItems[i] = si;
            }
        } else if (state.popupMode == AddressBarPopupMode::SegmentChildren ||
                   state.popupMode == AddressBarPopupMode::Completion) {
            for (keel::usize i = 0u; i < itemCount; ++i) {
                SelectItem si{};
                si.text = ctx.AllocString(state.cachedChildren[i].text.as_ref());
                if (!state.cachedChildren[i].suffix.empty()) {
                    si.suffix = {ctx.AllocString(state.cachedChildren[i].suffix.as_ref()), UiVariant::Muted};
                }
                if (state.cachedChildren[i].icon.IsValid()) {
                    si.prefix.icon = state.cachedChildren[i].icon;
                }
                if (state.popupMode == AddressBarPopupMode::SegmentChildren && state.cachedChildren[i].active) {
                    selectedIdx = i;
                }
                popupItems[i] = si;
            }
        } else if (state.popupMode == AddressBarPopupMode::Overflow) {
            for (keel::usize i = 0u; i < itemCount; ++i) {
                const keel::usize segIdx = MapEnabledOverflowIndex(
                    segments, prevLay.hiddenStart, prevLay.firstVisibleSegment, i
                );
                SelectItem si{};
                if (segIdx < segments.size()) {
                    si.text = ctx.AllocText(segments[segIdx].text);
                    if (segments[segIdx].icon.IsValid()) {
                        si.prefix.icon = segments[segIdx].icon;
                    }
                }
                popupItems[i] = si;
            }
        }

        const Rect popupRect = ctx.GetOpenPopupRect();
        const keel::ArrayRef<SelectItem> itemsSpan(popupItems, itemCount);
        const keel::i32 effHover = (hoveredPopupRow >= 0) ? hoveredPopupRow : state.highlightedRow;
        const keel::f32 popScrollY = state.popupScrollY;
        const bool sbHov = state.scrollbarHovered;
        const bool sbAct = state.scrollbarActive;

        SelectOptions popOpts{};
        popOpts.size = activeSize;
        popOpts.emptyText = opts.emptyChildrenText.empty()
            ? UiText("Empty")
            : ctx.AllocText(opts.emptyChildrenText);

        keel::u64 itemsHash = itemCount;
        for (keel::usize i = 0u; i < itemCount; ++i) {
            itemsHash = keel::hash_args(itemsHash, itemsSpan[i].text.text, itemsSpan[i].suffix.text);
        }
        ctx.SetOpenPopupVisualHash(keel::hash_args(
            popupRect.x, popupRect.y, popupRect.w, popupRect.h,
            selectedIdx, effHover, popScrollY, sbHov, sbAct, itemsHash,
            keel::to_underlying(state.popupMode), state.popupSegmentIdx
        ));

        ctx.RegisterOverlay([popupRect, itemsSpan, selectedIdx, effHover, popOpts, activeSize, theme, popScrollY, sbHov, sbAct](ICanvas& c) {
            detail::Select::RenderPopup(
                c,
                popupRect,
                itemsSpan,
                selectedIdx,
                effHover,
                popOpts,
                activeSize,
                theme,
                popScrollY,
                sbHov,
                sbAct,
                keel::StringRef{}
            );
        });
    }

    // ── 5. Cursor & Tooltip ──────────────────────────────────────────────────
    if (!effectiveDisabled && state.editing && opts.editable) {
        const bool draggingEditText = res.pressed && !justEnteredEdit &&
                                      (!hasHistory || !prevLay.historyBtnRect.Contains(state.lastClickPos));
        const bool overOpenPopup = isOpen && ctx.IsPointInOpenPopup(mousePos);
        if (draggingEditText) {
            ctx.SetCursor(CursorType::Text);
        } else if (res.hovered && !overOpenPopup) {
            ctx.SetCursor(historyHovered ? CursorType::Pointer : CursorType::Text);
        }
    }

    if (!effectiveDisabled && res.hovered && !isOpen && !state.editing) {
        if (historyHovered) {
            ctx.SetTooltip("History", prevLay.historyBtnRect);
        } else if (hoveredSlot >= 0 && keel::as<keel::usize>(hoveredSlot) < prevLay.slots.size()) {
            const AddressBarSlot& s = prevLay.slots[keel::as<keel::usize>(hoveredSlot)];
            if (s.kind == SlotKind::Segment && !segments[s.segmentIndex].tooltip.empty()) {
                ctx.SetTooltip(segments[s.segmentIndex].tooltip, s.rect);
            } else if (!opts.tooltip.empty()) {
                ctx.SetTooltip(opts.tooltip, prevBounds);
            }
        } else if (!opts.tooltip.empty()) {
            ctx.SetTooltip(opts.tooltip, prevBounds);
        }
    }

    // ── 6. Build Layout Node ─────────────────────────────────────────────────
    AddressBarSegment* arenaSegs = segments.empty()
        ? nullptr
        : ctx.GetArena().create_array<AddressBarSegment>(segments.size());
    for (keel::usize i = 0u; i < segments.size(); ++i) {
        arenaSegs[i] = AddressBarSegment{
            .text = ctx.AllocText(segments[i].text),
            .icon = segments[i].icon,
            .tooltip = ctx.AllocText(segments[i].tooltip),
            .openChildrenOnClick = segments[i].openChildrenOnClick,
            .disabled = segments[i].disabled
        };
    }

    auto* nodeData = ctx.AllocPayload<AddressBarNodeData>();
    nodeData->opts = opts;
    nodeData->opts.placeholder = ctx.AllocText(opts.placeholder);
    nodeData->opts.emptyChildrenText = ctx.AllocText(opts.emptyChildrenText);
    nodeData->opts.tooltip = ctx.AllocText(opts.tooltip);
    nodeData->activeSize = activeSize;
    nodeData->segments = keel::ArrayRef<AddressBarSegment>(arenaSegs, segments.size());
    nodeData->editText = ctx.AllocString(editDisplayText);
    nodeData->editing = state.editing;
    nodeData->hasHistory = hasHistory;
    nodeData->hasChildrenCb = hasChildrenCb;
    nodeData->historyHovered = historyHovered;
    nodeData->historyOpen = isOpen && (state.popupMode == AddressBarPopupMode::History);
    nodeData->hoveredSlot = hoveredSlot;
    nodeData->openChevronSlot = openChevronSlot;
    nodeData->cursor = cursor;
    nodeData->selAnchor = selAnchor;
    nodeData->cursorVisible = state.editing && isFocused && !effectiveDisabled && ctx.IsCursorVisible();
    nodeData->cursorWidth = ctx.GetCursorConfig().width;
    nodeData->editScrollX = state.editScrollX;

    const ControlSpec ctrl = EffectiveAddressBarControl(opts, activeSize, theme);
    Node* node = ctx.CreateNode(NodeType::AddressBar, id);
    node->SetPayload(nodeData);
    node->widthIndependentHeight = 1u;
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* c, const UiTheme& t) noexcept -> Vec2 {
        keel::unused(availableWidth);
        const auto* d = n->As<AddressBarNodeData>();
        const AddressBarOptions fallback{};
        const AddressBarOptions& o = d ? d->opts : fallback;
        const ControlSpec spec = EffectiveAddressBarControl(o, n->uiSize, t);
        return Control::Measure(detail::AddressBar::Measure(o, n->uiSize, c, t), spec, t);
    };
    node->renderFn = RenderAddressBarNode;
    node->uiSize = activeSize;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = isFocused;
    node->disabled = effectiveDisabled;

    keel::u64 segHash = segments.size();
    for (keel::usize i = 0u; i < segments.size(); ++i) {
        segHash = keel::hash_args(
            segHash,
            segments[i].text.text,
            segments[i].openChildrenOnClick,
            segments[i].disabled
        );
    }
    node->visualHash = keel::hash_args(
        segHash,
        nodeData->editText,
        nodeData->editing,
        nodeData->hasHistory,
        nodeData->historyHovered,
        nodeData->historyOpen,
        nodeData->hoveredSlot,
        nodeData->openChevronSlot,
        nodeData->cursor,
        nodeData->selAnchor,
        nodeData->cursorVisible,
        nodeData->editScrollX,
        opts.showTrailingSeparator,
        opts.editable,
        keel::to_underlying(opts.separator),
        keel::to_underlying(opts.style),
        keel::to_underlying(opts.status),
        keel::to_underlying(opts.leadingIcon.GetId()),
        node->hovered,
        node->focused,
        node->disabled
    );
    Control::SetupNode(ctx, node, ctrl);

    out.isEditing = state.editing;
    return out;
}

} // namespace guikit
