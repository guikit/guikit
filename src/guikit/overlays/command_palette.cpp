#include "guikit/overlays/command_palette.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/overlays/modal.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/hash.h"
#include "keel/math.h"
#include "keel/small_array.h"
#include "keel/static_array.h"
#include "keel/string.h"

namespace guikit {

namespace {

struct CommandPalettePersistState {
    keel::String query{};
    keel::i32 highlightedPos{0};
    keel::f32 scrollOffset{0.0f};
    Vec2 lastMousePos{-10000.0f, -10000.0f};
    bool wasOpen{false};
    bool pendingInputFocus{false};
    bool syncInputBuffer{false};
    bool prevEscHovered{false};
    Id lastSearchInputId{Id::Null()};
    ScrollbarState scrollbar{};
};

struct FilteredCommandEntry {
    keel::i32 origIndex{0};
    keel::usize labelMatchPos{keel::kInvalidIndex};
    keel::usize labelMatchLen{0};
};

struct DrawRowItem {
    keel::StringRef label;
    keel::StringRef category;
    keel::StringRef description;
    keel::StringRef shortcut;
    Icon icon;
    bool disabled{false};
    bool highlighted{false};
    keel::usize matchPos{keel::kInvalidIndex};
    keel::usize matchLen{0};
    Rect rowRect{};
};

struct PaletteLayout {
    Rect backdropRect{};
    Rect cardRect{};
    Rect searchRect{};
    Rect listRect{};
    Rect listClipRect{};
    Rect sbViewport{};
    Rect footerRect{};
    Rect escRect{};
    Rect clearRect{};

    keel::f32 searchFont{14.0f};
    keel::f32 labelFont{13.0f};
    keel::f32 descFont{12.0f};
    keel::f32 badgeFont{11.0f};

    keel::f32 rowH{36.0f};
    keel::f32 listPadY{4.0f};
    keel::f32 rowInsetX{6.0f};
    keel::f32 rowPadX{10.0f};
    keel::f32 rowRightPad{16.0f};
    keel::f32 rowRadius{0.0f};
    keel::f32 icSz{16.0f};
    keel::f32 catPillH{18.0f};
    keel::f32 keyPillH{20.0f};
    keel::f32 maxCatPillW{0.0f};

    keel::f32 searchIconPad{12.0f};
    keel::f32 searchIconGap{10.0f};
    keel::f32 textRightEdgeEmpty{0.0f};
    keel::f32 divInset{1.0f};
    keel::f32 footerDivY{0.0f};
    keel::f32 footerPadX{12.0f};

    keel::u32 maxVis{9u};
    bool recessed{false};
    bool showFooter{true};
};

keel::SmallArray<FilteredCommandEntry, 64> FilterItems(
    keel::ArrayRef<CommandPaletteItem> items,
    keel::StringRef query
) {
    keel::SmallArray<FilteredCommandEntry, 64> result;
    result.reserve(items.size());

    for (keel::usize i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        if (query.empty()) {
            result.push_back(FilteredCommandEntry{
                .origIndex = keel::as<keel::i32>(i),
                .labelMatchPos = keel::kInvalidIndex,
                .labelMatchLen = 0
            });
            continue;
        }

        const keel::StringRef labelSv = it.text.text;
        const keel::StringRef catSv = it.category;
        const keel::StringRef descSv = it.description;

        keel::usize labelPos = 0;
        keel::usize labelLen = 0;
        if (TextUtil::FindCaseInsensitive(labelSv, query, labelPos, labelLen)) {
            result.push_back(FilteredCommandEntry{
                .origIndex = keel::as<keel::i32>(i),
                .labelMatchPos = labelPos,
                .labelMatchLen = labelLen
            });
            continue;
        }

        if (TextUtil::FindCaseInsensitive(catSv, query) != keel::kInvalidIndex ||
            TextUtil::FindCaseInsensitive(descSv, query) != keel::kInvalidIndex) {
            result.push_back(FilteredCommandEntry{
                .origIndex = keel::as<keel::i32>(i),
                .labelMatchPos = keel::kInvalidIndex,
                .labelMatchLen = 0
            });
        }
    }
    return result;
}

PaletteLayout ComputePaletteLayout(
    const UiTheme& theme,
    const Keymap& keymap,
    const CommandPaletteOptions& opts,
    Rect backdropRect,
    keel::ArrayRef<CommandPaletteItem> items,
    keel::i32 filteredCount,
    ICanvas* measureCanvas,
    const ScrollbarMetrics& sbm
) {
    PaletteLayout l{};
    l.backdropRect = backdropRect;
    l.showFooter = opts.showFooterHints;

    const UiSize activeSize = opts.size;
    const ComponentMetrics& cm = theme.GetMetrics(activeSize);
    const InputFieldMetrics& im = theme.GetInputField(activeSize);
    const SelectMetrics& sm = theme.GetSelect(activeSize);
    const ChromeMetrics chrome = theme.Painter().GetChromeMetrics(theme);

    l.recessed = chrome.recessedRegions;
    const keel::f32 bevelIn = chrome.frameBevelInset;
    const keel::f32 popupIn = theme.Painter().GetSurfaceFrameInset(theme, SurfaceRole::Popup, 1.0f);
    const keel::f32 outerPad = l.recessed ? (bevelIn + 6.0f) : ((popupIn > 1.0f) ? popupIn : 0.0f);
    const keel::f32 wellIn = l.recessed ? bevelIn : 0.0f;
    const keel::f32 sectionGap = l.recessed ? 6.0f : 1.0f;

    l.searchFont = theme.ResolveFontSize(UiText{}, TextRole::BodyMedium, activeSize);
    l.labelFont  = theme.ResolveFontSize(UiText{}, TextRole::LabelLarge, activeSize);
    l.descFont   = theme.ResolveFontSize(UiText{}, TextRole::BodySmall, activeSize);
    l.badgeFont  = theme.ResolveFontSize(UiText{}, TextRole::LabelSmall, activeSize);

    const keel::f32 searchH = l.recessed
        ? keel::round(keel::max(im.defaultHeight + 2.0f, l.searchFont * 2.1f))
        : keel::round(keel::max(im.defaultHeight + 10.0f, l.searchFont * 2.8f));
    l.rowH     = keel::round(keel::max(sm.itemHeight + 8.0f, l.labelFont * 2.5f));
    l.listPadY = l.recessed
        ? (wellIn + 2.0f)
        : keel::round(keel::max(4.0f, cm.paddingY * 0.75f));
    const keel::f32 footerH = opts.showFooterHints
        ? keel::round(keel::max(cm.defaultHeight * 0.82f, l.badgeFont * 2.5f))
        : 0.0f;

    l.rowInsetX   = l.recessed ? wellIn : 6.0f;
    l.rowPadX     = keel::round(im.paddingX);
    l.rowRightPad = l.recessed ? 10.0f : 16.0f;
    l.rowRadius   = l.recessed ? 0.0f : theme.ResolveRadius(keel::kNullOpt, UiSize::Md);
    l.icSz        = keel::round(cm.iconSize);
    l.catPillH    = keel::round(keel::max(16.0f, l.badgeFont + 7.0f));
    l.keyPillH    = keel::round(keel::max(18.0f, l.badgeFont + 9.0f));

    // Measure uniform tabular category column width across all items (prevents jagged label alignment)
    for (const auto& it : items) {
        if (!it.category.empty()) {
            const keel::f32 cw = TextUtil::MeasureWidth(it.category, l.badgeFont, measureCanvas);
            l.maxCatPillW = keel::max(l.maxCatPillW, keel::ceil(cw + 12.0f));
        }
    }

    const keel::f32 escW = keel::round(keel::max(
        l.recessed ? 40.0f : 32.0f,
        TextUtil::MeasureWidth("ESC", l.badgeFont, measureCanvas) + 14.0f
    ));
    const keel::f32 escH = l.recessed ? searchH : l.keyPillH;
    const keel::f32 clearSz = keel::round(keel::max(20.0f, l.icSz + 6.0f));

    // Measure natural content width so auto-sizing fits icon + category + label + description + shortcut
    keel::f32 maxNaturalW = outerPad * 2.0f + l.rowPadX * 2.0f + l.icSz + 10.0f
        + TextUtil::MeasureWidth(opts.placeholder, l.searchFont, measureCanvas)
        + clearSz + escW + 36.0f;

    for (const auto& it : items) {
        keel::f32 rowW = outerPad * 2.0f + l.rowInsetX * 2.0f + l.rowPadX + 10.0f + l.icSz + 10.0f;
        if (l.maxCatPillW > 0.0f) {
            rowW += l.maxCatPillW + 10.0f;
        }
        rowW += TextUtil::MeasureWidth(it.text, l.labelFont, measureCanvas);
        if (!it.description.empty()) {
            rowW += 12.0f + TextUtil::MeasureWidth(it.description, l.descFont, measureCanvas);
        }
        if (!it.shortcut.empty()) {
            const keel::f32 sw = TextUtil::MeasureWidth(it.shortcut, l.badgeFont, measureCanvas);
            rowW += 12.0f + keel::ceil(sw + 12.0f);
        } else {
            const KeyChord effChord = (it.action != KeyAction::None)
                ? keymap.GetBinding(it.action).primary
                : it.chord;
            if (effChord.IsValid()) {
                const auto badge = effChord.Format();
                const keel::f32 sw = TextUtil::MeasureWidth(badge.as_ref(), l.badgeFont, measureCanvas);
                rowW += 12.0f + keel::ceil(sw + 12.0f);
            }
        }
        rowW += 22.0f; // right breathing room + scrollbar gutter reserve
        maxNaturalW = keel::max(maxNaturalW, rowW);
    }

    const keel::f32 minW = keel::max(260.0f, opts.minWidth);
    const keel::f32 maxW = keel::max(minW, opts.maxWidth);
    const keel::f32 targetW = (opts.width.has_value() && *opts.width > 0.0f)
        ? keel::max(260.0f, *opts.width)
        : keel::clamp(keel::ceil(maxNaturalW), minW, maxW);
    const keel::f32 cardW = keel::round(keel::min(keel::max(200.0f, backdropRect.w - 24.0f), targetW));

    l.maxVis = keel::max<keel::u32>(1u, opts.maxVisibleItems);
    const keel::u32 visRows = (filteredCount > 0)
        ? keel::min<keel::u32>(keel::as<keel::u32>(filteredCount), l.maxVis)
        : 1u;
    const keel::f32 listViewportH = (filteredCount > 0)
        ? (keel::as<keel::f32>(visRows) * l.rowH + l.listPadY * 2.0f)
        : keel::round(l.rowH * 1.6f);

    const keel::f32 footerDivH = l.recessed ? 2.0f : 1.0f;
    const keel::f32 cardH = l.recessed
        ? (outerPad + searchH + sectionGap + listViewportH
           + (opts.showFooterHints ? (sectionGap + footerDivH + footerH + bevelIn) : outerPad))
        : (searchH + 1.0f + listViewportH + (opts.showFooterHints ? (1.0f + footerH) : 0.0f));

    const keel::f32 cardX = keel::round(backdropRect.x + (backdropRect.w - cardW) * 0.5f);
    const keel::f32 cardY = keel::round(backdropRect.y + keel::max(20.0f, backdropRect.h * 0.14f));
    l.cardRect = Rect(cardX, cardY, cardW, cardH);

    const keel::f32 contentX = cardX + outerPad;
    const keel::f32 contentW = keel::max(40.0f, cardW - outerPad * 2.0f);

    if (l.recessed) {
        l.searchRect = Rect(contentX, cardY + outerPad, keel::max(40.0f, contentW - escW - 6.0f), searchH);
        l.escRect = Rect(contentX + contentW - escW, l.searchRect.y, escW, escH);
        l.clearRect = Rect(
            l.searchRect.Right() - wellIn - 4.0f - clearSz,
            keel::round(l.searchRect.y + (l.searchRect.h - clearSz) * 0.5f),
            clearSz,
            clearSz
        );
        l.listRect = Rect(contentX, l.searchRect.Bottom() + sectionGap, contentW, listViewportH);
        l.listClipRect = Rect(
            l.listRect.x + wellIn,
            l.listRect.y + wellIn,
            keel::max(0.0f, l.listRect.w - wellIn * 2.0f),
            keel::max(0.0f, l.listRect.h - wellIn * 2.0f)
        );
        l.sbViewport = l.listClipRect;
        l.footerDivY = l.listRect.Bottom() + sectionGap;
        l.footerRect = Rect(cardX + bevelIn, l.footerDivY + footerDivH, keel::max(0.0f, cardW - bevelIn * 2.0f), footerH);
        l.searchIconPad = wellIn + 6.0f;
        l.searchIconGap = 8.0f;
        l.textRightEdgeEmpty = l.searchRect.Right() - wellIn - 6.0f;
        l.divInset = bevelIn;
        l.footerPadX = 6.0f;
    } else {
        l.searchRect = Rect(cardX, cardY, cardW, searchH);
        l.escRect = Rect(
            l.searchRect.Right() - l.rowPadX - escW,
            keel::round(l.searchRect.y + (l.searchRect.h - escH) * 0.5f),
            escW,
            escH
        );
        l.clearRect = Rect(
            l.escRect.x - 6.0f - clearSz,
            keel::round(l.searchRect.y + (l.searchRect.h - clearSz) * 0.5f),
            clearSz,
            clearSz
        );
        l.listRect = Rect(cardX, l.searchRect.Bottom() + sectionGap, cardW, listViewportH);
        l.listClipRect = l.listRect;
        l.sbViewport = Rect(
            l.listRect.x,
            l.listRect.y + l.listPadY - sbm.margin,
            l.listRect.w,
            keel::max(0.0f, l.listRect.h - (l.listPadY - sbm.margin) * 2.0f)
        );
        l.footerDivY = l.listRect.Bottom();
        l.footerRect = Rect(cardX, l.footerDivY + footerDivH, cardW, footerH);
        l.searchIconPad = l.rowPadX + 2.0f;
        l.searchIconGap = 10.0f;
        l.textRightEdgeEmpty = l.escRect.x - 8.0f;
        l.divInset = 1.0f;
        l.footerPadX = l.rowPadX + 2.0f;
    }

    return l;
}

void DrawKeycap(
    ICanvas& c,
    const UiTheme& theme,
    Rect rect,
    keel::StringRef text,
    keel::f32 fontSize,
    Color bg,
    Color preferredFg,
    keel::f32 radius,
    bool hovered = false,
    bool disabled = false,
    bool ensureContrast = true
) {
    const auto& pal = theme.palette;
    theme.Painter().DrawFrame(c, theme, FrameKind::Keycap, FramePaintParams{
        .rect = rect,
        .radius = radius,
        .bg = bg,
        .border = pal.borderSubtle,
        .borderWidth = 1.0f,
        .hovered = hovered,
        .disabled = disabled
    });
    const Color fg = disabled
        ? pal.textDisabled
        : (ensureContrast ? theme.EnsureReadableInk(preferredFg, bg) : preferredFg);
    c.DrawTextBox(text, rect, fontSize, fg, 0.5f, 0.5f);
}

void OffsetPaletteLayout(PaletteLayout& l, Vec2 delta) noexcept {
    if (keel::abs(delta.x) < 0.01f && keel::abs(delta.y) < 0.01f) {
        return;
    }
    auto shift = [&](Rect& r) noexcept {
        if (r.w > 0.0f || r.h > 0.0f) {
            r.x += delta.x;
            r.y += delta.y;
        }
    };
    shift(l.cardRect);
    shift(l.searchRect);
    shift(l.listRect);
    shift(l.listClipRect);
    shift(l.sbViewport);
    shift(l.footerRect);
    shift(l.escRect);
    shift(l.clearRect);
    l.textRightEdgeEmpty += delta.x;
    l.footerDivY += delta.y;
}

void DrawSearchChrome(
    ICanvas& c,
    const UiTheme& theme,
    const PaletteLayout& l,
    bool escPillHovered
) {
    const auto& pal = theme.palette;

    // [ESC] button / keycap on the right of search bar (the search text box itself is a real child InputField)
    if (l.recessed) {
        const Color escBg = escPillHovered ? pal.surfaceHover : pal.surface;
        theme.Painter().DrawFrame(c, theme, FrameKind::Button, FramePaintParams{
            .rect = l.escRect,
            .bg = escBg,
            .border = pal.border,
            .borderWidth = 1.0f,
            .hovered = escPillHovered
        });
        c.DrawTextBox("ESC", l.escRect, l.badgeFont, theme.EnsureReadableInk(pal.textPrimary, escBg), 0.5f, 0.5f);
    } else {
        const Color keycapBg = escPillHovered ? pal.surfaceActive : pal.surfaceHover;
        DrawKeycap(c, theme, l.escRect, "ESC", l.badgeFont, keycapBg, pal.textMuted, 4.0f, escPillHovered, false, false);
        theme.Painter().DrawDivider(
            c, theme,
            Vec2(l.cardRect.x + 2.0f, l.searchRect.Bottom()),
            Vec2(l.cardRect.Right() - 2.0f, l.searchRect.Bottom()),
            pal.borderSubtle, 1.0f
        );
    }
}

void DrawCommandList(
    ICanvas& c,
    const UiTheme& theme,
    const PaletteLayout& l,
    keel::ArrayRef<DrawRowItem> drawRows,
    keel::usize totalFiltered,
    const ScrollbarGeometry& sbGeom,
    const ScrollbarState& sbState,
    const ScrollbarMetrics& sbm,
    const UiStrings& strs
) {
    const auto& pal = theme.palette;
    const Color primaryCol = theme.GetSemanticAccent(UiVariant::Primary);

    const SurfacePaintParams listWellParams{
        .rect = l.listRect,
        .role = SurfaceRole::Sunken,
        .bg = pal.inputBackground,
        .border = pal.inputBorder,
        .borderWidth = 1.0f
    };
    if (l.recessed) {
        theme.Painter().DrawSurfaceBg(c, theme, listWellParams);
    }

    c.PushClip(l.listClipRect);

    if (totalFiltered == 0) {
        c.DrawTextBox(strs.noMatchingCommands, l.listClipRect, l.labelFont, pal.textMuted, 0.5f, 0.5f);
    } else {
        for (const auto& row : drawRows) {
            const Rect& rr = row.rowRect;

            const bool solidAccent = theme.Painter().DrawSelectionHighlight(c, theme, SelectionPaintParams{
                .rect = rr,
                .radius = l.rowRadius,
                .hovered = row.highlighted,
                .selected = row.highlighted,
                .disabled = row.disabled
            });
            if (!solidAccent && row.highlighted && !row.disabled) {
                c.DrawRect(
                    Rect(rr.x + 1.0f, keel::round(rr.y + 4.0f), 2.5f, keel::max(4.0f, rr.h - 8.0f)),
                    primaryCol
                );
            }

            const Color fg = row.disabled ? pal.textDisabled : (solidAccent ? pal.accentText : pal.textPrimary);
            const Color mutedFg = row.disabled ? pal.textDisabled : (solidAccent ? pal.accentText.WithAlphaF(0.85f) : pal.textMuted);

            keel::f32 curX = rr.x + l.rowPadX;
            keel::f32 rightEdge = rr.Right() - l.rowRightPad;

            // Right-aligned [shortcut] keycap badge
            if (!row.shortcut.empty()) {
                const keel::f32 sw = c.MeasureText(row.shortcut, l.badgeFont).x;
                const keel::f32 pillW = keel::round(sw + 12.0f);
                const Rect pillRect(
                    rightEdge - pillW,
                    keel::round(rr.y + (rr.h - l.keyPillH) * 0.5f),
                    pillW,
                    l.keyPillH
                );
                const Color pillBg = l.recessed
                    ? pal.surface
                    : (row.highlighted ? pal.surfaceActive.WithAlphaF(0.85f) : pal.surfaceHover.WithAlphaF(0.75f));
                const Color preferredFg = l.recessed ? pal.textPrimary : pal.textSecondary;
                DrawKeycap(c, theme, pillRect, row.shortcut, l.badgeFont, pillBg, preferredFg, 4.0f, false, row.disabled);
                rightEdge = pillRect.x - 10.0f;
            }

            // Leading icon
            const Rect icRect(curX, keel::round(rr.y + (rr.h - l.icSz) * 0.5f), l.icSz, l.icSz);
            if (row.icon.IsValid()) {
                const Color icCol = row.disabled
                    ? pal.textDisabled
                    : (solidAccent ? fg : (row.highlighted ? primaryCol : mutedFg));
                row.icon.Draw(c, icRect, icCol);
            } else {
                Icon::ChevronRight().Draw(c, icRect, mutedFg.WithAlphaF(0.6f));
            }
            curX += l.icSz + 10.0f;

            // Tabular [category] column prefix (uniform width so all labels align vertically)
            if (l.maxCatPillW > 0.0f) {
                const keel::f32 catColW = keel::min(l.maxCatPillW, keel::max(36.0f, (rightEdge - curX) * 0.30f));
                if (!row.category.empty()) {
                    const Rect catRect(curX, keel::round(rr.y + (rr.h - l.catPillH) * 0.5f), catColW, l.catPillH);
                    const Color catBg = solidAccent
                        ? (l.recessed ? pal.surface : fg.WithAlphaF(0.20f))
                        : primaryCol.WithAlphaF(row.highlighted ? 0.22f : 0.12f);
                    const Color catFg = row.disabled
                        ? pal.textDisabled
                        : (solidAccent
                            ? (l.recessed ? theme.EnsureReadableInk(primaryCol, catBg) : fg)
                            : primaryCol);
                    theme.Painter().DrawBadge(c, theme, catRect, catBg, Color::Transparent(), 0.0f, 4.0f);
                    const auto truncCat = TextUtil::TruncateWithEllipsis(
                        row.category,
                        keel::max(0.0f, catColW - 8.0f),
                        l.badgeFont,
                        &c
                    );
                    c.DrawTextBox(truncCat, catRect, l.badgeFont, catFg, 0.5f, 0.5f);
                }
                curX += catColW + 10.0f;
            }

            // Label with matched substring highlight and graceful ellipsis fallback
            const keel::f32 availTextW = keel::max(0.0f, rightEdge - curX);
            if (availTextW > 4.0f) {
                const keel::f32 fullLabelW = c.MeasureText(row.label, l.labelFont).x;
                const Color matchFill = solidAccent ? pal.accentText.WithAlphaF(0.24f) : primaryCol.WithAlphaF(0.32f);
                const Color matchBorder = solidAccent ? pal.accentText.WithAlphaF(0.55f) : primaryCol.WithAlphaF(0.55f);

                TextUtil::DrawHighlightedTextBox(
                    c,
                    row.label,
                    Rect(curX, rr.y, availTextW, rr.h),
                    l.labelFont,
                    fg,
                    row.matchPos,
                    row.matchLen,
                    matchFill,
                    matchBorder,
                    3.0f,
                    0.5f
                );

                curX += keel::min(fullLabelW, availTextW) + 12.0f;

                if (!row.description.empty() && rightEdge - curX > 24.0f) {
                    const auto truncDesc = TextUtil::TruncateWithEllipsis(
                        row.description,
                        rightEdge - curX,
                        l.descFont,
                        &c
                    );
                    if (!truncDesc.empty()) {
                        c.DrawTextBox(truncDesc, Rect(curX, rr.y, rightEdge - curX, rr.h), l.descFont, mutedFg, 0.0f, 0.5f);
                    }
                }
            }
        }

        Scrollbar::DrawVertical(c, sbGeom, sbState, sbm, theme, primaryCol);
    }

    c.PopClip();

    if (l.recessed) {
        theme.Painter().DrawSurfaceFrame(c, theme, listWellParams);
    }
}

void DrawFooter(
    ICanvas& c,
    const UiTheme& theme,
    const PaletteLayout& l,
    keel::usize totalFiltered,
    const UiStrings& strs
) {
    if (!l.showFooter || l.footerRect.h <= 0.0f) {
        return;
    }

    const auto& pal = theme.palette;
    theme.Painter().DrawDivider(
        c, theme,
        Vec2(l.cardRect.x + l.divInset, l.footerDivY),
        Vec2(l.cardRect.Right() - l.divInset, l.footerDivY),
        pal.borderSubtle, 1.0f
    );

    const Rect footerInner(
        l.footerRect.x + l.footerPadX,
        l.footerRect.y,
        keel::max(0.0f, l.footerRect.w - l.footerPadX * 2.0f),
        l.footerRect.h
    );

    char countBuf[48]{};
    const keel::StringRef countLabel = (totalFiltered == 1)
        ? keel::StringRef("1 command")
        : keel::format_buf(countBuf, "{} commands", totalFiltered);
    const keel::f32 countW = c.MeasureText(countLabel, l.badgeFont).x;
    c.DrawTextBox(countLabel, footerInner, l.badgeFont, pal.textMuted, 1.0f, 0.5f);

    struct FooterHint {
        keel::StringRef key;
        keel::StringRef action;
    };
    const keel::StaticArray<FooterHint, 3> kHints = {{
        {"↑↓",    strs.commandNavigate},
        {"Enter", strs.commandExecute},
        {"Esc",   strs.commandClose}
    }};

    keel::f32 hintX = footerInner.x;
    const keel::f32 maxHintRight = footerInner.Right() - countW - 12.0f;
    const keel::f32 kcapH = keel::round(keel::max(16.0f, l.badgeFont + 5.0f));
    const keel::f32 kcapY = keel::round(l.footerRect.y + (l.footerRect.h - kcapH) * 0.5f);
    const Color kcapBg = l.recessed ? pal.surface : pal.surfaceHover;
    const Color kcapFg = l.recessed ? pal.textPrimary : pal.textSecondary;

    for (const auto& h : kHints) {
        const keel::f32 kw = c.MeasureText(h.key, l.badgeFont).x;
        const keel::f32 kcapW = keel::round(kw + 10.0f);
        const keel::f32 aw = c.MeasureText(h.action, l.badgeFont).x;
        const keel::f32 groupW = kcapW + 5.0f + aw;
        if (hintX + groupW > maxHintRight) {
            break;
        }
        DrawKeycap(c, theme, Rect(hintX, kcapY, kcapW, kcapH), h.key, l.badgeFont, kcapBg, kcapFg, 3.5f, false, false, false);
        c.DrawTextBox(h.action, Rect(hintX + kcapW + 5.0f, l.footerRect.y, aw + 4.0f, l.footerRect.h), l.badgeFont, pal.textMuted, 0.0f, 0.5f);
        hintX += groupW + 14.0f;
    }
}

struct CommandPaletteCardPayload {
    PaletteLayout layout{};
    keel::ArrayRef<DrawRowItem> drawRows{};
    keel::usize totalFiltered{0};
    ScrollbarGeometry sbGeom{};
    ScrollbarMetrics sbm{};
    ScrollbarState sbState{};
    bool escPillHovered{false};
    StateColor bgOpt{};
    Border borderOpt{};
    UiStrings strs{};
};

void RenderCommandPaletteCard(const Node* node, ICanvas& c, const UiTheme& theme) {
    if (!node) return;
    const auto* p = node->As<CommandPaletteCardPayload>();
    if (!p) return;

    PaletteLayout l = p->layout;
    const Vec2 delta{
        node->computedRect.x - l.cardRect.x,
        node->computedRect.y - l.cardRect.y
    };
    OffsetPaletteLayout(l, delta);
    ScrollbarGeometry sbGeom = p->sbGeom;
    if (keel::abs(delta.x) >= 0.01f || keel::abs(delta.y) >= 0.01f) {
        sbGeom.barRect.x += delta.x;
        sbGeom.barRect.y += delta.y;
        sbGeom.trackRect.x += delta.x;
        sbGeom.trackRect.y += delta.y;
        sbGeom.hitTrackRect.x += delta.x;
        sbGeom.hitTrackRect.y += delta.y;
        sbGeom.thumbRect.x += delta.x;
        sbGeom.thumbRect.y += delta.y;
        sbGeom.hitThumbRect.x += delta.x;
        sbGeom.hitThumbRect.y += delta.y;
        sbGeom.startButtonRect.x += delta.x;
        sbGeom.startButtonRect.y += delta.y;
        sbGeom.endButtonRect.x += delta.x;
        sbGeom.endButtonRect.y += delta.y;
    }

    const auto& pal = theme.palette;
    const keel::f32 radius = theme.ResolveRadius(p->borderOpt.radius, UiSize::Lg);
    const keel::f32 borderW = (p->borderOpt.width > 0.0f) ? p->borderOpt.width : 1.0f;
    const Color defaultSurface = l.recessed ? pal.surface : pal.surfaceElevated.WithAlpha(252u);
    const Color surfaceBg = p->bgOpt.HasAny()
        ? theme.ResolveColor(p->bgOpt, false, false, false, defaultSurface)
        : defaultSurface;
    const Color borderCol = p->borderOpt.color.HasAny()
        ? theme.ResolveColor(p->borderOpt.color, false, false, false, pal.border)
        : pal.border;

    theme.Painter().DrawSurface(c, theme, SurfacePaintParams{
        .rect = l.cardRect,
        .role = SurfaceRole::Popup,
        .radius = radius,
        .explicitRadius = p->borderOpt.radius.has_value(),
        .bg = surfaceBg,
        .border = borderCol,
        .borderWidth = borderW,
        .explicitBorder = p->borderOpt.HasExplicitStroke(),
        .elevation = Elevation::Lg,
        .shadowScale = 1.25f
    });

    DrawSearchChrome(c, theme, l, p->escPillHovered);
    DrawCommandList(c, theme, l, p->drawRows, p->totalFiltered, sbGeom, p->sbState, p->sbm, p->strs);
    DrawFooter(c, theme, l, p->totalFiltered, p->strs);
}

} // namespace

CommandPaletteResponse detail::CommandPalette::Run(
    Context& ctx,
    bool& isOpen,
    keel::ArrayRef<CommandPaletteItem> items,
    const CommandPaletteOptions& opts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    auto idScope = ctx.IdScope(id.value);
    auto& st = ctx.GetOrCreatePersistentState<CommandPalettePersistState>(id);

    CommandPaletteResponse res{};
    res.id = id;
    res.ctx = &ctx;

    if (!isOpen) {
        keel::discard(detail::Modal::Open(ctx, isOpen, {}, keel::CallSite::current()));
        if (st.wasOpen) {
            st.wasOpen = false;
            st.pendingInputFocus = false;
            st.syncInputBuffer = false;
            st.scrollbar = {};
            ctx.InvalidateAll();
        }
        if (ctx.ShouldProbeAccelerators()) {
            for (keel::usize i = 0; i < items.size(); ++i) {
                const auto& it = items[i];
                if (it.disabled || (it.action == KeyAction::None && !it.chord.IsValid())) {
                    continue;
                }
                const Id itemId{keel::hash_args(id.value, keel::as<keel::u64>(i), it.text.text)};
                if (ctx.ConsumeLatchedAccelerator(itemId)) {
                    res.clicked = true;
                    res.changed = true;
                    res.selectedIndex = keel::as<keel::i32>(i);
                    return res;
                }
                ctx.RegisterDeferredAccelerator(itemId, it.action, it.chord);
            }
        }
        return res;
    }

    const UiSize activeSize = opts.size;
    const UiTheme theme = ctx.GetTheme();

    const bool justOpened = !st.wasOpen;
    if (justOpened) {
        ctx.ClosePopup();
        st.query.clear();
        st.highlightedPos = 0;
        st.scrollOffset = 0.0f;
        st.scrollbar = {};
        st.lastMousePos = ctx.GetMousePos();
        st.wasOpen = true;
        st.pendingInputFocus = true;
        st.syncInputBuffer = true;
        ctx.InvalidateAll();
    }

    // 1. Compute initial backdrop & layout geometry from current query
    Rect backdropRect = ctx.GetPopupViewportRect();
    if (opts.confineToParent) {
        const Rect parentRect = ctx.GetParentPrevFrameBounds();
        if (parentRect.w > 10.0f && parentRect.h > 10.0f) {
            backdropRect = parentRect;
        }
    }

    ScrollbarMetrics sbm = theme.GetScrollbar(activeSize);
    CommandPaletteOptions effOpts = opts;
    if (effOpts.placeholder.empty() && effOpts.placeholder.variants.empty()) {
        effOpts.placeholder.text = ctx.GetStrings().commandPalettePlaceholder;
    }

    keel::SmallArray<FilteredCommandEntry, 64> filtered = FilterItems(items, st.query.as_ref());
    PaletteLayout layout = ComputePaletteLayout(
        theme, ctx.GetKeymap(), effOpts, backdropRect, items, keel::as<keel::i32>(filtered.size()), ctx.GetCanvas(), sbm
    );
    sbm.scrollStep = keel::max(sbm.scrollStep, layout.rowH * 1.25f);

    // 2. Open real scene-graph `NodeType::Modal` portal (`OverlayLayer::Portal` / `RenderModalsRecursive`)
    ModalOptions modalOpts{};
    modalOpts.backdropOpacity = opts.backdropOpacity;
    modalOpts.backdropColor = opts.backdropColor;
    modalOpts.closeOnBackdrop = false; // Handled atomically below against `layout.cardRect`
    modalOpts.closeOnEscape = false;   // Handled below after child `InputField` runs
    modalOpts.confineToParent = opts.confineToParent;
    modalOpts.padding = Padding(0.0f, keel::max(0.0f, layout.cardRect.y - backdropRect.y), 0.0f, 0.0f);
    modalOpts.align = Alignment::Center;
    modalOpts.verticalAlign = Alignment::Start;
    modalOpts.role = ModalRole::Window;

    auto modal = detail::Modal::Open(ctx, isOpen, modalOpts, keel::CallSite::current());
    if (!modal) {
        st.wasOpen = false;
        st.scrollbar = {};
        return res;
    }

    const bool deferKeysToPopup = ctx.GetOpenPopupId().IsValid() || (!justOpened && ctx.WasPopupDismissedThisFrame());

    // 3. Build card container node & real child `guikit::InputField` search box inside the Modal portal
    const Id cardId = ctx.MakeChildId(keel::CallSite::current());
    Node* cardNode = ctx.CreateNode(NodeType::Column, cardId);
    cardNode->direction = FlexDirection::Column;
    cardNode->widthMode = SizeMode::Fixed;
    cardNode->fixedWidth = layout.cardRect.w;
    cardNode->heightMode = SizeMode::Fixed;
    cardNode->fixedHeight = layout.cardRect.h;
    cardNode->align = Alignment::Start;
    cardNode->justify = Justify::Start;
    cardNode->padding = Padding(
        keel::max(0.0f, layout.searchRect.x - layout.cardRect.x),
        keel::max(0.0f, layout.searchRect.y - layout.cardRect.y),
        0.0f,
        0.0f
    );
    cardNode->gap = 0.0f;
    cardNode->clipChildren = false;
    cardNode->preservesFocusOnClick = 1u;
    cardNode->uiSize = activeSize;

    const keel::f32 inputBoxW = layout.recessed
        ? layout.searchRect.w
        : keel::max(60.0f, layout.escRect.x - 6.0f - layout.searchRect.x);

    Response searchRes{};
    ctx.PushContainer(cardNode);
    {
        constexpr keel::CallSite kSearchLoc = keel::CallSite::current();
        const Id searchInputId = ctx.PeekNextChildId(kSearchLoc);
        st.lastSearchInputId = searchInputId;

        if (st.pendingInputFocus || (!deferKeysToPopup && !ctx.IsFocused(searchInputId))) {
            ctx.RequestFocus(searchInputId, st.pendingInputFocus ? FocusReason::Keyboard : FocusReason::Pointer);
            st.pendingInputFocus = false;
        }
        if (st.syncInputBuffer) {
            st.syncInputBuffer = false;
            ctx.EnsureTextEdit(searchInputId, st.query.as_ref(), /*multiline=*/false, /*readOnly=*/false);
            ctx.SetTextEditBuffer(searchInputId, st.query.as_ref());
            ctx.SetTextEditCursor(searchInputId, st.query.size(), 0u);
        }

        const UiTheme& activeCardTheme = cardNode->GetTheme(theme);
        const Color primaryAccent = activeCardTheme.GetSemanticAccent(UiVariant::Primary);

        InputFieldOptions inOpts{};
        inOpts.placeholder = effOpts.placeholder;
        inOpts.prefix = UiAffix(Icon::Search()).WithColor(StateColor(primaryAccent));
        inOpts.valueFormat.size = TextSize::Px(layout.searchFont);
        inOpts.blurOnSubmit = false;
        inOpts.blurOnCancel = false;
        inOpts.showPlaceholderWhenFocused = true;
        inOpts.clearable = true;
        inOpts.size = activeSize;
        inOpts.width = AxisSize::Fixed(inputBoxW);
        inOpts.height = AxisSize::Fixed(layout.searchRect.h);
        if (!layout.recessed) {
            inOpts.style = FieldStyle::Borderless;
            inOpts.background = StateColor::None();
            inOpts.border = Border::None();
            inOpts.padding = Padding(layout.searchIconPad, 0.0f, 6.0f, 0.0f);
        }

        searchRes = guikit::InputField(ctx, st.query, inOpts, kSearchLoc);
    }
    ctx.FinishContainer(cardNode);

    if (searchRes.changed) {
        st.highlightedPos = 0;
        st.scrollOffset = 0.0f;
        filtered = FilterItems(items, st.query.as_ref());
        layout = ComputePaletteLayout(
            theme, ctx.GetKeymap(), effOpts, backdropRect, items, keel::as<keel::i32>(filtered.size()), ctx.GetCanvas(), sbm
        );
        sbm.scrollStep = keel::max(sbm.scrollStep, layout.rowH * 1.25f);
        cardNode->fixedWidth = layout.cardRect.w;
        cardNode->fixedHeight = layout.cardRect.h;
        if (Node* modalNode = modal.GetNode()) {
            modalNode->padding.top = keel::max(0.0f, layout.cardRect.y - backdropRect.y);
        }
        ctx.InvalidateAll();
    }

    const keel::i32 filteredCount = keel::as<keel::i32>(filtered.size());
    if (filteredCount == 0) {
        st.highlightedPos = -1;
        st.scrollOffset = 0.0f;
    } else {
        st.highlightedPos = keel::clamp(st.highlightedPos, 0, filteredCount - 1);
    }

    const keel::f32 totalListContentH = (filteredCount > 0) ? (keel::as<keel::f32>(filteredCount) * layout.rowH) : 0.0f;
    const keel::f32 innerListViewportH = keel::max(0.0f, layout.listRect.h - layout.listPadY * 2.0f);
    const keel::f32 maxScroll = keel::max(0.0f, totalListContentH - innerListViewportH);

    auto scrollHighlightedIntoView = [&]() {
        if (st.highlightedPos < 0 || filteredCount <= 0) return;
        const keel::f32 itemTop = keel::as<keel::f32>(st.highlightedPos) * layout.rowH;
        const keel::f32 itemBottom = itemTop + layout.rowH;
        if (itemTop < st.scrollOffset) {
            st.scrollOffset = itemTop;
        } else if (itemBottom > st.scrollOffset + innerListViewportH) {
            st.scrollOffset = itemBottom - innerListViewportH;
        }
        st.scrollOffset = keel::clamp(st.scrollOffset, 0.0f, maxScroll);
    };

    // 4. Keyboard list navigation & execution (`Up`/`Down`/`PageUp`/`PageDown`/`Enter`/`Escape` pass through single-line InputField)
    auto moveHighlight = [&](keel::i32 delta) {
        if (filteredCount <= 0) return;
        st.highlightedPos = keel::clamp(st.highlightedPos + delta, 0, filteredCount - 1);
        scrollHighlightedIntoView();
        ctx.InvalidateAll();
    };

    if (!deferKeysToPopup) {
        if (ctx.ConsumeAction(KeyAction::MoveDown)) {
            if (filteredCount > 0) {
                st.highlightedPos = (st.highlightedPos + 1) % filteredCount;
                scrollHighlightedIntoView();
                ctx.InvalidateAll();
            }
        } else if (ctx.ConsumeAction(KeyAction::MoveUp)) {
            if (filteredCount > 0) {
                st.highlightedPos = (st.highlightedPos - 1 + filteredCount) % filteredCount;
                scrollHighlightedIntoView();
                ctx.InvalidateAll();
            }
        } else if (ctx.ConsumeAction(KeyAction::MoveDocStart)) {
            moveHighlight(-filteredCount);
        } else if (ctx.ConsumeAction(KeyAction::MoveDocEnd)) {
            moveHighlight(filteredCount);
        } else if (ctx.ConsumeAction(KeyAction::MovePageUp)) {
            moveHighlight(-keel::as<keel::i32>(layout.maxVis));
        } else if (ctx.ConsumeAction(KeyAction::MovePageDown)) {
            moveHighlight(keel::as<keel::i32>(layout.maxVis));
        }

        if (opts.closeOnEscape && ctx.ConsumeAction(KeyAction::Cancel)) {
            modal.Close();
            st.wasOpen = false;
            st.scrollbar = {};
            return res;
        }

        if (searchRes.submitted || ctx.ConsumeAction(KeyAction::Confirm)) {
            if (st.highlightedPos >= 0 && st.highlightedPos < filteredCount) {
                const keel::i32 origIdx = filtered[st.highlightedPos].origIndex;
                if (origIdx >= 0 && keel::as<keel::usize>(origIdx) < items.size() && !items[keel::as<keel::usize>(origIdx)].disabled) {
                    res.selectedIndex = origIdx;
                    res.changed = true;
                    res.clicked = true;
                    modal.Close();
                    st.wasOpen = false;
                    st.scrollbar = {};
                    return res;
                }
            }
        }
    }

    // 5. Mouse wheel, interactive scrollbar & hit testing
    const Vec2 mouse = ctx.GetMousePos();
    const bool mouseMoved = (keel::abs(mouse.x - st.lastMousePos.x) > 0.5f || keel::abs(mouse.y - st.lastMousePos.y) > 0.5f);
    st.lastMousePos = mouse;

    ScrollbarGeometry sbGeom{};
    bool escPillHovered = false;
    bool mouseOccluded = false;
    const Rect inputHitRect(layout.searchRect.x, layout.searchRect.y, inputBoxW, layout.searchRect.h);

    {
        auto hitScope = ctx.ScopedOverlayHitCheck(cardId, OverlayLayer::Portal);
        mouseOccluded = deferKeysToPopup || ctx.IsOverlayOccluded(cardId, mouse, OverlayLayer::Portal);

        if (mouseOccluded) {
            sbGeom = Scrollbar::ComputeVertical(
                layout.sbViewport,
                totalListContentH,
                st.scrollOffset,
                sbm,
                theme.scrollbarStyle
            );
        } else {
            sbGeom = Scrollbar::UpdateVertical(
                ctx,
                cardId,
                layout.sbViewport,
                totalListContentH,
                st.scrollOffset,
                st.scrollbar,
                sbm,
                backdropRect
            );
            escPillHovered = opts.closeOnEscape && layout.escRect.Contains(mouse);
        }
        if (escPillHovered != st.prevEscHovered) {
            st.prevEscHovered = escPillHovered;
            ctx.InvalidateAll();
        }

        keel::i32 hoveredFilteredPos = -1;
        if (!mouseOccluded && filteredCount > 0 && layout.listClipRect.Contains(mouse) && !st.scrollbar.hovered && !st.scrollbar.dragging) {
            const keel::f32 relY = (mouse.y - (layout.listRect.y + layout.listPadY)) + st.scrollOffset;
            if (relY >= 0.0f) {
                const keel::i32 idx = keel::as<keel::i32>(relY / layout.rowH);
                if (idx >= 0 && idx < filteredCount) {
                    hoveredFilteredPos = idx;
                    if (mouseMoved && st.highlightedPos != idx) {
                        st.highlightedPos = idx;
                        ctx.InvalidateAll();
                    }
                }
            }
        }

        if (!mouseOccluded && ctx.IsMouseClicked()) {
            if (layout.cardRect.Contains(mouse)) {
                if (escPillHovered) {
                    modal.Close();
                    st.wasOpen = false;
                    st.scrollbar = {};
                    ctx.ConsumeMouseClick();
                    return res;
                }
                if (hoveredFilteredPos >= 0 && hoveredFilteredPos < keel::as<keel::i32>(filtered.size())) {
                    const keel::i32 origIdx = filtered[hoveredFilteredPos].origIndex;
                    if (origIdx >= 0 && keel::as<keel::usize>(origIdx) < items.size() && !items[keel::as<keel::usize>(origIdx)].disabled) {
                        res.selectedIndex = origIdx;
                        res.changed = true;
                        res.clicked = true;
                        modal.Close();
                        st.wasOpen = false;
                        st.scrollbar = {};
                        ctx.ConsumeMouseClick();
                        return res;
                    }
                    ctx.ConsumeMouseClick();
                } else if (!inputHitRect.Contains(mouse)) {
                    ctx.ConsumeMouseClick();
                }
            } else if (!justOpened && opts.closeOnBackdropClick && backdropRect.Contains(mouse) && !st.scrollbar.dragging) {
                modal.Close();
                st.wasOpen = false;
                st.scrollbar = {};
                ctx.ConsumeMouseClick();
                return res;
            }
        }
    }

    res.rect = layout.cardRect;
    res.hovered = !mouseOccluded && layout.cardRect.Contains(mouse);

    // 6. Snapshot visible rows into frame arena for `cardNode->renderFn`
    const keel::f32 sbRightReserve = sbGeom.visible ? (sbGeom.trackRect.w + sbm.margin) : 0.0f;
    DrawRowItem* arenaRows = ctx.GetArena().create_array<DrawRowItem>(filtered.size());
    keel::usize drawRowCount = 0;
    keel::u64 rowsHash = keel::hash_args(filtered.size(), st.highlightedPos, st.scrollOffset, sbGeom.visible);
    for (keel::usize i = 0; i < filtered.size(); ++i) {
        const auto& fe = filtered[i];
        const auto& src = items[keel::as<keel::usize>(fe.origIndex)];
        const keel::f32 rowY = layout.listRect.y + layout.listPadY + keel::as<keel::f32>(i) * layout.rowH - st.scrollOffset;
        if (rowY + layout.rowH < layout.listRect.y || rowY > layout.listRect.Bottom()) {
            continue;
        }
        const keel::StringRef effShortcut = !src.shortcut.empty()
            ? ctx.AllocString(src.shortcut)
            : (src.action != KeyAction::None
                ? ctx.ActionShortcut(src.action)
                : ctx.ChordShortcut(src.chord));
        const bool isHl = (keel::as<keel::i32>(i) == st.highlightedPos);
        rowsHash = keel::hash_args(rowsHash, src.text.text, src.category, src.description, effShortcut, src.disabled, isHl, fe.labelMatchPos, fe.labelMatchLen);
        arenaRows[drawRowCount++] = DrawRowItem{
            .label = ctx.AllocString(src.text.text),
            .category = ctx.AllocString(src.category),
            .description = ctx.AllocString(src.description),
            .shortcut = effShortcut,
            .icon = ctx.AllocIcon(src.icon),
            .disabled = src.disabled,
            .highlighted = isHl,
            .matchPos = fe.labelMatchPos,
            .matchLen = fe.labelMatchLen,
            .rowRect = Rect(
                layout.listRect.x + layout.rowInsetX,
                keel::round(rowY),
                layout.listRect.w - layout.rowInsetX * 2.0f - sbRightReserve,
                layout.rowH
            )
        };
    }

    UiStrings strs = ctx.GetStrings();
    strs.noMatchingCommands = ctx.AllocString(strs.noMatchingCommands);
    strs.commandNavigate = ctx.AllocString(strs.commandNavigate);
    strs.commandExecute = ctx.AllocString(strs.commandExecute);
    strs.commandClose = ctx.AllocString(strs.commandClose);

    auto* cardPayload = ctx.AllocPayload<CommandPaletteCardPayload>(CommandPaletteCardPayload{
        .layout = layout,
        .drawRows = keel::ArrayRef<DrawRowItem>(arenaRows, drawRowCount),
        .totalFiltered = filtered.size(),
        .sbGeom = sbGeom,
        .sbm = sbm,
        .sbState = st.scrollbar,
        .escPillHovered = escPillHovered,
        .bgOpt = opts.background,
        .borderOpt = opts.border,
        .strs = strs
    });
    cardNode->SetPayload(cardPayload);
    cardNode->renderFn = &RenderCommandPaletteCard;
    cardNode->visualHash = keel::hash_args(
        rowsHash,
        layout.cardRect.x,
        layout.cardRect.y,
        layout.cardRect.w,
        layout.cardRect.h,
        escPillHovered,
        st.scrollbar.hovered,
        st.scrollbar.dragging,
        opts.background,
        opts.border,
        opts.showFooterHints
    );

    return res;
}

} // namespace guikit
