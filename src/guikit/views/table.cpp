#include "guikit/views/table.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/display/empty_state.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/layout/element.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/engine/solver.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/math.h"

namespace guikit {

namespace {

struct TableRowRecord {
    keel::usize rowIndex{0};
    TableRowOptions opts{};
};

struct TableCellBinding {
    Node* child{nullptr};
    keel::usize rowIndex{0};
    keel::usize colIndex{0};
};

struct TableTextCellRecord {
    UiText text{};
    keel::usize rowIndex{0};
    keel::usize colIndex{0};
    TableCellOptions opts{};
    bool rowHighlighted{false};
    bool rowDisabled{false};
};

struct TableState {
    Vec2 scrollOffset{0.0f, 0.0f};
    bool draggingScrollbarV{false};
    bool draggingScrollbarH{false};
    keel::f32 dragStartOffsetV{0.0f};
    keel::f32 dragStartOffsetH{0.0f};
    Vec2 dragStartMouseV{0.0f, 0.0f};
    Vec2 dragStartMouseH{0.0f, 0.0f};
    keel::u8 pressedButtonV{0};
    keel::u8 pressedButtonH{0};
    keel::f64 nextRepeatSecV{0.0};
    keel::f64 nextRepeatSecH{0.0};

    keel::usize userColCount{0};
    keel::Array<keel::f32> userColWidths{};
    keel::Array<keel::u8> hasUserColWidth{};
    keel::Array<keel::usize> colOrder{};
    keel::i32 resizingCol{-1};
    keel::f32 resizeStartX{0.0f};
    keel::f32 resizeStartWidth{0.0f};

    keel::i32 headerPressSlot{-1};
    keel::f32 headerPressX{0.0f};
    keel::i32 draggingHeaderSlot{-1};
    keel::i32 dropTargetSlot{-1};

    keel::i32 selectedRow{-1};
    keel::i32 selectionAnchor{-1};
    keel::Array<keel::usize> selectedRows{};
    keel::i32 sortColumn{-1};
    TableSortDirection sortDirection{TableSortDirection::None};

    keel::f64 lastClickTime{-10.0};
    keel::i32 lastClickRow{-1};
    keel::f64 lastDividerClickTime{-10.0};
    keel::i32 lastDividerCol{-1};

    keel::usize prevTotalRows{0};
    keel::f32 lastViewportHeight{240.0f};
    Rect lastArrangedBounds{};

    // Persistent frame buffers (cleared each frame, zero heap allocation after warmup)
    keel::Array<TableRowRecord> visibleRows{};
    keel::Array<TableCellBinding> cellBindings{};
    keel::Array<TableTextCellRecord> textCells{};
};

keel::f32 ResolveDefaultRowHeight(UiSize size, const UiTheme& theme, keel::f32 density) noexcept {
    keel::f32 base = 28.0f;
    switch (size.GetPreset()) {
        case UiSize::Preset::Xs: base = 21.0f; break;
        case UiSize::Preset::Sm: base = 24.0f; break;
        case UiSize::Preset::Lg: base = 34.0f; break;
        case UiSize::Preset::Xl: base = 40.0f; break;
        case UiSize::Preset::Md:
        case UiSize::Preset::None:
            base = 28.0f;
            break;
        default:
            base = 28.0f * theme.SizeFactor(size);
            break;
    }
    return keel::max(18.0f, keel::round(base * density));
}

keel::f32 ResolveDefaultHeaderHeight(UiSize size, const UiTheme& theme, keel::f32 density) noexcept {
    keel::f32 base = 30.0f;
    switch (size.GetPreset()) {
        case UiSize::Preset::Xs: base = 22.0f; break;
        case UiSize::Preset::Sm: base = 26.0f; break;
        case UiSize::Preset::Lg: base = 36.0f; break;
        case UiSize::Preset::Xl: base = 42.0f; break;
        case UiSize::Preset::Md:
        case UiSize::Preset::None:
            base = 30.0f;
            break;
        default:
            base = 30.0f * theme.SizeFactor(size);
            break;
    }
    return keel::max(20.0f, keel::round(base * density));
}

keel::f32 ResolveDefaultFooterHeight(UiSize size, const UiTheme& theme, keel::f32 density) noexcept {
    keel::f32 base = 26.0f;
    switch (size.GetPreset()) {
        case UiSize::Preset::Xs: base = 22.0f; break;
        case UiSize::Preset::Sm: base = 24.0f; break;
        case UiSize::Preset::Lg: base = 30.0f; break;
        case UiSize::Preset::Xl: base = 34.0f; break;
        case UiSize::Preset::Md:
        case UiSize::Preset::None:
            base = 26.0f;
            break;
        default:
            base = 26.0f * theme.SizeFactor(size);
            break;
    }
    return keel::max(18.0f, keel::round(base * density));
}

keel::f32 ResolveTableFontSize(
    const UiText& text,
    TextRole defaultRole,
    UiSize widgetSize,
    const UiTheme& theme
) noexcept {
    return theme.ResolveFontSize(text, defaultRole, widgetSize.IsNone() ? UiSize::Md : widgetSize);
}

keel::f32 AlignToFactor(Alignment align) noexcept {
    switch (align) {
        case Alignment::Center: return 0.5f;
        case Alignment::End:    return 1.0f;
        default:            return 0.0f;
    }
}

} // namespace

using detail::ElementPayload;

namespace detail {
struct TableData {
    TableOptions opts{};
    TableState* state{nullptr};

    keel::usize columnCount{0};
    keel::usize frozenColCount{0};
    TableColumn* columns{nullptr};
    keel::f32* resolvedColX{nullptr};
    keel::f32* resolvedColW{nullptr};
    keel::f32* slotColX{nullptr};
    keel::f32* slotColW{nullptr};
    keel::usize* visSlotOf{nullptr};
    keel::f32 rowNumberColW{0.0f};
    keel::f32 frozenAreaW{0.0f};
    keel::f32 totalColumnsW{0.0f};
    keel::f32 scrollbarGutterW{0.0f};
    keel::f32 scrollbarGutterH{0.0f};

    keel::f32 rowHeight{32.0f};
    keel::f32 headerHeight{34.0f};
    keel::f32 footerHeight{0.0f};
    keel::f32 bevelInset{0.0f};

    keel::usize firstVisibleRow{0};
    keel::usize endVisibleRow{0};
    keel::usize firstVisibleCol{0};
    keel::usize endVisibleCol{0};
    keel::usize emittedRowCount{0};

    bool hasActiveRow{false};
    bool activeRowSelected{false};
    bool activeRowHighlighted{false};
    bool activeRowDisabled{false};
    keel::usize activeRowIndex{0};
    keel::usize activeColCursor{0};
    keel::usize activeRowBindingStart{0};
    Node* activeRowLastScannedChild{nullptr};
    Node* scrollPane{nullptr};
    Node* frozenPane{nullptr};
    const Zone* selectedTextZone{nullptr};
    mutable ICanvas* lastCanvas{nullptr};

    keel::i32 hoveredHeaderCol{-1};
    keel::i32 pressedHeaderCol{-1};
    keel::i32 hoveredDividerCol{-1};
    keel::i32 hoveredRow{-1};
    keel::i32 highlightedRow{-1};
    keel::i32 clickedRow{-1};
    keel::i32 doubleClickedRow{-1};
    bool sortChanged{false};
    bool selectionChanged{false};
    bool columnOrderChanged{false};
    keel::f32 dragHeaderMouseX{0.0f};

    Rect frameRect{};
    Rect innerFrameRect{};
    Rect headerRect{};
    Rect bodyViewportRect{};
    Rect footerRect{};
};
} // namespace detail
using detail::TableData;

namespace {

void ApplySelectedRowZone(Node* n, const Zone* selZone) noexcept {
    if (!n || !selZone) return;
    if (n->type == NodeType::Cell) {
        for (Node* gc = n->firstChild; gc != nullptr; gc = gc->nextSibling) {
            ApplySelectedRowZone(gc, selZone);
        }
        return;
    }
    if (n->type == NodeType::Text ||
        n->type == NodeType::Heading ||
        n->type == NodeType::Readout ||
        detail::Button::IsGhostNode(n)) {
        n->zone = selZone;
    }
}

void SyncActiveRowCells(Node* tableNode, TableData& data) noexcept {
    if (!tableNode || !data.state || !data.hasActiveRow) return;
    Node* cur = data.activeRowLastScannedChild
        ? data.activeRowLastScannedChild->nextSibling
        : tableNode->firstChild;
    while (cur != nullptr) {
        data.state->cellBindings.push_back(TableCellBinding{
            .child = cur,
            .rowIndex = data.activeRowIndex,
            .colIndex = data.activeColCursor++
        });
        data.activeRowLastScannedChild = cur;
        cur = cur->nextSibling;
    }
}

bool HasSelectedRow(const keel::Array<keel::usize>& rows, keel::usize target) noexcept {
    keel::usize lo = 0;
    keel::usize hi = rows.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (rows[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < rows.size() && rows[lo] == target;
}

void InsertSelectedRow(keel::Array<keel::usize>& rows, keel::usize target) {
    keel::usize lo = 0;
    keel::usize hi = rows.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (rows[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo < rows.size() && rows[lo] == target) return;
    rows.push_back(target);
    for (keel::usize i = rows.size() - 1; i > lo; --i) {
        rows[i] = rows[i - 1];
    }
    rows[lo] = target;
}

void RemoveSelectedRow(keel::Array<keel::usize>& rows, keel::usize target) noexcept {
    keel::usize lo = 0;
    keel::usize hi = rows.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (rows[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo >= rows.size() || rows[lo] != target) return;
    for (keel::usize i = lo + 1; i < rows.size(); ++i) {
        rows[i - 1] = rows[i];
    }
    rows.pop_back();
}

void SetSingleSelection(TableState& st, keel::usize row) {
    st.selectedRows.clear();
    st.selectedRows.push_back(row);
    st.selectedRow = keel::as<keel::i32>(row);
    st.selectionAnchor = st.selectedRow;
}

void SetRangeSelection(TableState& st, keel::usize a, keel::usize b, bool additive) {
    const keel::usize first = keel::min(a, b);
    const keel::usize last = keel::max(a, b);
    if (!additive) {
        st.selectedRows.clear();
        st.selectedRows.reserve(last - first + 1);
        for (keel::usize r = first; r <= last; ++r) {
            st.selectedRows.push_back(r);
        }
    } else {
        for (keel::usize r = first; r <= last; ++r) {
            InsertSelectedRow(st.selectedRows, r);
        }
    }
}

void SyncExternalSelectedRowsIn(TableState& st, const keel::IndexListSink& sink) {
    st.selectedRows.clear();
    const keel::ArrayRef<keel::usize> src = sink.as_ref();
    st.selectedRows.reserve(src.size());
    for (keel::usize i = 0; i < src.size(); ++i) {
        InsertSelectedRow(st.selectedRows, src[i]);
    }
}

void SyncExternalSelectedRowsOut(const TableState& st, const keel::IndexListSink& sink) {
    if (!sink.valid()) return;
    sink.clear();
    for (keel::usize i = 0; i < st.selectedRows.size(); ++i) {
        sink.push_back(st.selectedRows[i]);
    }
}

void UpdateVisibleColRange(TableData& data) noexcept {
    if (data.columnCount == 0 || !data.slotColX || !data.slotColW) {
        data.firstVisibleCol = 0;
        data.endVisibleCol = 0;
        return;
    }
    const keel::usize scrollStart = keel::min(data.frozenColCount, data.columnCount);
    if (scrollStart >= data.columnCount) {
        data.firstVisibleCol = scrollStart;
        data.endVisibleCol = scrollStart;
        return;
    }
    const keel::f32 scrollX = data.state ? data.state->scrollOffset.x : 0.0f;
    const keel::f32 viewLeft = data.frozenAreaW + scrollX;
    const keel::f32 viewRight = scrollX + keel::max(0.0f, data.bodyViewportRect.w);

    keel::usize lo = scrollStart;
    keel::usize hi = data.columnCount;
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (data.slotColX[mid] + data.slotColW[mid] <= viewLeft) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    data.firstVisibleCol = lo;

    keel::usize endLo = lo;
    keel::usize endHi = data.columnCount;
    while (endLo < endHi) {
        const keel::usize mid = endLo + (endHi - endLo) / 2;
        if (data.slotColX[mid] < viewRight) {
            endLo = mid + 1;
        } else {
            endHi = mid;
        }
    }
    data.endVisibleCol = endLo;
}

struct TableScrollLayout {
    bool showV{false};
    bool showH{false};
    keel::f32 gutterW{0.0f};
    keel::f32 gutterH{0.0f};
    keel::f32 visibleW{0.0f};
    keel::f32 visibleH{0.0f};
    keel::f32 contentW{0.0f};
    keel::f32 contentH{0.0f};
    keel::f32 maxScrollX{0.0f};
    keel::f32 maxScrollY{0.0f};
    keel::f32 cornerReserve{0.0f};
};

[[nodiscard]] keel::f32 ComputeRowNumberColWidth(
    const TableData& data,
    UiSize uiSize,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (!data.opts.showRowNumbers) {
        return 0.0f;
    }
    const keel::usize totalRows = (data.opts.totalRows > 0u) ? data.opts.totalRows : data.emittedRowCount;
    const keel::usize maxIdx = keel::max<keel::usize>(totalRows, 999u);
    char numBuf[24]{};
    const keel::StringRef numStr = keel::format_buf(numBuf, "%zu", maxIdx);
    const UiSize effSz = uiSize.IsNone() ? (data.opts.size.IsNone() ? UiSize::Md : data.opts.size) : uiSize;
    const keel::f32 bodyFs = theme.GetFontSize(TextRole::BodySmall, effSz) * 0.9f;
    return keel::max(36.0f, keel::ceil(TextUtil::MeasureWidth(numStr, bodyFs, canvas) + 16.0f));
}

void ResolveColumnWidths(TableData& data, keel::f32 viewportW, const UiTheme& theme) noexcept;

TableScrollLayout ResolveTableScrollLayout(
    const Node* node,
    TableData& data,
    keel::usize knownTotalRows,
    const UiTheme& theme
) noexcept {
    const VisibilityPolicy sbPol = (node && node->scroll) ? node->scroll->policy : data.opts.scrollbar;
    const ScrollbarMetrics& sm = theme.GetScrollbar(node ? node->uiSize : data.opts.size);
    const keel::f32 gutter = sm.trackWidth + sm.margin * 2.0f;
    const keel::f32 contentH = keel::as<keel::f32>(knownTotalRows) * data.rowHeight;

    // Pass 1: estimate vertical scrollbar, resolve column widths, then check horizontal scrollbar
    bool showV = (sbPol == VisibilityPolicy::Always) ||
        (sbPol == VisibilityPolicy::Auto && contentH > data.bodyViewportRect.h + 0.5f);
    keel::f32 gutterW = showV ? gutter : 0.0f;
    keel::f32 visibleW = keel::max(0.0f, data.bodyViewportRect.w - gutterW);
    ResolveColumnWidths(data, visibleW, theme);

    bool showH = (sbPol == VisibilityPolicy::Always) ||
        (sbPol == VisibilityPolicy::Auto && data.totalColumnsW > visibleW + 0.5f);
    keel::f32 gutterH = showH ? gutter : 0.0f;

    // Pass 2: if horizontal scrollbar reduced usable height enough to trigger vertical scroll, re-resolve once
    if (showH && !showV &&
        contentH > keel::max(0.0f, data.bodyViewportRect.h - gutterH) + 0.5f) {
        showV = true;
        gutterW = gutter;
        visibleW = keel::max(0.0f, data.bodyViewportRect.w - gutterW);
        ResolveColumnWidths(data, visibleW, theme);
    }

    const keel::f32 visibleH = keel::max(0.0f, data.bodyViewportRect.h - gutterH);
    data.scrollbarGutterW = gutterW;
    data.scrollbarGutterH = gutterH;

    return TableScrollLayout{
        .showV = showV,
        .showH = showH,
        .gutterW = gutterW,
        .gutterH = gutterH,
        .visibleW = visibleW,
        .visibleH = visibleH,
        .contentW = data.totalColumnsW,
        .contentH = contentH,
        .maxScrollX = keel::max(0.0f, data.totalColumnsW - visibleW),
        .maxScrollY = keel::max(0.0f, contentH - visibleH),
        .cornerReserve = (showV && showH) ? (sm.trackWidth + sm.margin) : 0.0f
    };
}

void ResolveColumnWidths(TableData& data, keel::f32 viewportW, const UiTheme& theme) noexcept {
    data.rowNumberColW = ComputeRowNumberColWidth(data, data.opts.size, data.lastCanvas, theme);
    if (data.columnCount == 0 || !data.columns || !data.resolvedColX || !data.resolvedColW || !data.slotColX || !data.slotColW || !data.visSlotOf) {
        data.totalColumnsW = data.rowNumberColW;
        UpdateVisibleColRange(data);
        return;
    }

    const keel::f32 availForCols = keel::max(0.0f, viewportW - data.rowNumberColW);

    keel::f32 fixedSum = 0.0f;
    keel::f32 flexSum = 0.0f;

    for (keel::usize i = 0; i < data.columnCount; ++i) {
        const auto& col = data.columns[i];
        const keel::f32 minW = keel::max(28.0f, col.minWidth);
        const keel::f32 maxW = (col.maxWidth > 0.0f) ? col.maxWidth : 100000.0f;

        if (data.state && i < data.state->hasUserColWidth.size() && data.state->hasUserColWidth[i] != 0u) {
            const keel::f32 w = keel::clamp(data.state->userColWidths[i], minW, maxW);
            data.resolvedColW[i] = w;
            fixedSum += w;
        } else if (col.width > 0.0f) {
            const keel::f32 w = keel::clamp(col.width, minW, maxW);
            data.resolvedColW[i] = w;
            fixedSum += w;
        } else {
            data.resolvedColW[i] = 0.0f;
            flexSum += keel::max(0.1f, col.flex);
        }
    }

    const keel::f32 remainingW = keel::max(0.0f, availForCols - fixedSum);
    keel::f32 curX = data.rowNumberColW;

    for (keel::usize s = 0; s < data.columnCount; ++s) {
        const keel::usize i = (data.state && s < data.state->colOrder.size() && data.state->colOrder[s] < data.columnCount)
            ? data.state->colOrder[s]
            : s;
        data.visSlotOf[i] = s;
        const auto& col = data.columns[i];
        const keel::f32 minW = keel::max(28.0f, col.minWidth);
        const keel::f32 maxW = (col.maxWidth > 0.0f) ? col.maxWidth : 100000.0f;

        if (data.resolvedColW[i] <= 0.0f) {
            const keel::f32 weight = keel::max(0.1f, col.flex);
            const keel::f32 flexShare = (flexSum > 0.0f) ? (remainingW * (weight / flexSum)) : minW;
            data.resolvedColW[i] = keel::clamp(keel::round(flexShare), minW, maxW);
        }

        // Stretch last visual column if auto-flex columns slightly undershoot viewport due to rounding
        const bool hasUserW = data.state && i < data.state->hasUserColWidth.size() && data.state->hasUserColWidth[i] != 0u;
        if (s + 1 == data.columnCount && flexSum > 0.0f && !hasUserW && curX + data.resolvedColW[i] < viewportW) {
            data.resolvedColW[i] = keel::min(maxW, viewportW - curX);
        }

        data.resolvedColX[i] = curX;
        data.slotColX[s] = curX;
        data.slotColW[s] = data.resolvedColW[i];
        curX += data.resolvedColW[i];
    }

    data.totalColumnsW = curX;
    data.frozenAreaW = (data.frozenColCount > 0 && data.frozenColCount <= data.columnCount)
        ? (data.slotColX[data.frozenColCount - 1] + data.slotColW[data.frozenColCount - 1])
        : 0.0f;
    UpdateVisibleColRange(data);
}

[[nodiscard]] bool HasOuterSunkenTableFrame(const TableOptions& opts, const UiTheme& theme) noexcept {
    if (opts.border.width > 0.0f) {
        return true;
    }
    return !opts.border.color.IsNone() && theme.Painter().GetChromeMetrics(theme).recessedRegions;
}

[[nodiscard]] keel::f32 EffectiveTableBorderWidth(const TableOptions& opts, const UiTheme& theme) noexcept {
    if (opts.border.width > 0.0f) {
        return opts.border.width;
    }
    return HasOuterSunkenTableFrame(opts, theme) ? 1.0f : 0.0f;
}

void ComputeTableRegions(
    const Node* node,
    TableData& data,
    const Rect& outerBounds,
    const UiTheme& theme
) noexcept {
    data.frameRect = outerBounds;
    const bool roundedOverride = data.opts.border.radius.has_value() && (*data.opts.border.radius > 0.01f);
    const keel::f32 effBw = EffectiveTableBorderWidth(data.opts, theme);
    const keel::f32 inset = (effBw > 0.0f)
        ? theme.Painter().GetSurfaceFrameInset(theme, SurfaceRole::Sunken, effBw, roundedOverride)
        : 0.0f;
    data.bevelInset = inset;
    data.innerFrameRect = (inset > 0.0f)
        ? Rect(
              outerBounds.x + inset,
              outerBounds.y + inset,
              keel::max(0.0f, outerBounds.w - inset * 2.0f),
              keel::max(0.0f, outerBounds.h - inset * 2.0f)
          )
        : outerBounds;

    const UiSize tableSize = node ? node->uiSize : data.opts.size;
    const keel::f32 density = (node && node->zone) ? node->zone->density : 1.0f;
    data.headerHeight = data.opts.stickyHeader
        ? (data.opts.headerHeight.has_value()
            ? *data.opts.headerHeight
            : ResolveDefaultHeaderHeight(tableSize, theme, density))
        : 0.0f;
    data.rowHeight = data.opts.rowHeight.has_value()
        ? keel::max(18.0f, *data.opts.rowHeight)
        : ResolveDefaultRowHeight(tableSize, theme, density);
    data.footerHeight = (data.opts.showFooter || !data.opts.footerText.empty())
        ? ResolveDefaultFooterHeight(tableSize, theme, density)
        : 0.0f;

    const keel::f32 headerH = keel::min(data.headerHeight, data.innerFrameRect.h);
    const keel::f32 footerH = keel::min(data.footerHeight, keel::max(0.0f, data.innerFrameRect.h - headerH));
    const keel::f32 bodyH = keel::max(0.0f, data.innerFrameRect.h - headerH - footerH);

    data.headerRect = Rect(data.innerFrameRect.x, data.innerFrameRect.y, data.innerFrameRect.w, headerH);
    data.bodyViewportRect = Rect(data.innerFrameRect.x, data.innerFrameRect.y + headerH, data.innerFrameRect.w, bodyH);
    data.footerRect = Rect(data.innerFrameRect.x, data.innerFrameRect.Bottom() - footerH, data.innerFrameRect.w, footerH);
}

void UpdateVisibleRowRange(TableData& data) noexcept {
    if (!data.state) return;
    const keel::f32 viewH = keel::max(data.rowHeight, data.state->lastViewportHeight);
    const keel::usize rawFirst = (data.rowHeight > 0.0f)
        ? keel::as<keel::usize>(keel::max(0.0f, keel::floor(data.state->scrollOffset.y / data.rowHeight)))
        : 0;
    const keel::usize visibleCount = (data.rowHeight > 0.0f)
        ? (keel::as<keel::usize>(keel::ceil(viewH / data.rowHeight)) + 2)
        : 32;

    data.firstVisibleRow = (rawFirst > 0) ? (rawFirst - 1) : 0;
    if (data.opts.totalRows > 0) {
        data.firstVisibleRow = keel::min(data.firstVisibleRow, data.opts.totalRows);
        data.endVisibleRow = keel::min(data.opts.totalRows, data.firstVisibleRow + visibleCount);
    } else {
        data.endVisibleRow = data.firstVisibleRow + visibleCount;
    }
}

} // namespace

// ============================================================================
// TableRowScope & TableScope
// ============================================================================

void TableRowScope::EndIfNeeded() noexcept {
    if (m_table && m_visible) {
        m_table->EndActiveRow();
    }
    if (m_ctx && m_visible) {
        m_ctx->PopRowDisabled(m_prevDisabled);
        m_ctx->PopId();
    }
    m_table = nullptr;
    m_ctx = nullptr;
    m_visible = false;
}

TableRowScope::~TableRowScope() noexcept {
    EndIfNeeded();
}

TableRowScope& TableRowScope::operator=(TableRowScope&& other) noexcept {
    if (this != &other) {
        EndIfNeeded();
        m_table = other.m_table;
        m_ctx = other.m_ctx;
        m_rowIndex = other.m_rowIndex;
        m_visible = other.m_visible;
        m_selected = other.m_selected;
        m_hovered = other.m_hovered;
        m_clicked = other.m_clicked;
        m_doubleClicked = other.m_doubleClicked;
        m_prevDisabled = other.m_prevDisabled;
        other.m_table = nullptr;
        other.m_ctx = nullptr;
        other.m_visible = false;
    }
    return *this;
}

Rect TableRowScope::GetBounds() const noexcept {
    if (!m_visible || !m_table || !m_table->m_data || !m_table->m_data->state) return {};
    const TableData& d = *m_table->m_data;
    const keel::f32 rowY = d.bodyViewportRect.y + keel::as<keel::f32>(m_rowIndex) * d.rowHeight - d.state->scrollOffset.y;
    const keel::f32 rowW = keel::max(0.0f, d.bodyViewportRect.w - d.scrollbarGutterW);
    return Rect(d.bodyViewportRect.x, rowY, rowW, d.rowHeight);
}

Response TableRowScope::GetResponse() const noexcept {
    constexpr keel::u64 kTableRowSeed = keel::hash_args("guikit::Table::Row");
    Response res{};
    if (!m_visible || !m_ctx || !m_table || !m_table->m_node) return res;
    res.id = Id(keel::hash_args(m_table->m_node->id.value, kTableRowSeed, m_rowIndex));
    res.ctx = m_ctx;
    res.rect = GetBounds();
    res.hovered = m_hovered;
    res.clicked = m_clicked;
    res.doubleClicked = m_doubleClicked;
    res.rightClicked = m_hovered && m_ctx->IsRightMouseClicked();
    res.pressed = m_hovered && m_ctx->IsMouseDown();
    return res;
}

TableScope::TableScope(Context* ctx, Node* tableNode, TableData* data) noexcept
    : m_ctx(ctx)
    , m_node(tableNode)
    , m_data(data) {}

TableScope::~TableScope() noexcept {
    EndTableIfNeeded();
}

TableScope& TableScope::operator=(TableScope&& other) noexcept {
    if (this != &other) {
        EndTableIfNeeded();
        m_ctx = other.m_ctx;
        m_node = other.m_node;
        m_data = other.m_data;
        m_nextAutoRow = other.m_nextAutoRow;
        m_nextVisibleRow = other.m_nextVisibleRow;
        other.m_ctx = nullptr;
        other.m_node = nullptr;
        other.m_data = nullptr;
    }
    return *this;
}

void TableScope::EndTableIfNeeded() noexcept {
    if (!m_ctx || !m_node) return;

    if (m_data) {
        if (m_data->hasActiveRow) {
            EndActiveRow();
        }
        const keel::usize totalRows = (m_data->opts.totalRows > 0)
            ? m_data->opts.totalRows
            : m_data->emittedRowCount;
        if (m_data->state) {
            m_data->state->prevTotalRows = totalRows;
        }
        if (m_node->scroll) {
            m_node->scroll->contentSize = Vec2(
                m_data->totalColumnsW,
                keel::as<keel::f32>(totalRows) * m_data->rowHeight
            );
        }

        // Compute comprehensive visualHash from scroll offsets, column geometry,
        // visible rows, and bound cell children so dirty-tracking always
        // repaints the entire Table coherently.
        keel::u64 h = m_node->visualHash;
        if (m_data->state) {
            const ScrollData* sd = m_node->scroll;
            keel::hash_append(h,
                m_data->state->scrollOffset.x,
                m_data->state->scrollOffset.y,
                m_data->state->resizingCol,
                m_data->state->draggingScrollbarV,
                m_data->state->draggingScrollbarH,
                sd ? sd->hoveredY : false,
                sd ? sd->activeY : false,
                sd ? sd->hoveredX : false,
                sd ? sd->activeX : false,
                m_data->state->selectedRow,
                m_data->state->selectedRows.size(),
                m_data->state->sortColumn,
                keel::as<keel::u8>(m_data->state->sortDirection),
                m_data->hoveredRow,
                m_data->highlightedRow,
                m_data->opts.selectable,
                m_data->hoveredHeaderCol,
                m_data->pressedHeaderCol,
                m_data->hoveredDividerCol,
                m_data->firstVisibleRow,
                m_data->endVisibleRow,
                m_data->firstVisibleCol,
                m_data->endVisibleCol,
                m_data->frozenColCount,
                m_data->state->draggingHeaderSlot,
                m_data->state->dropTargetSlot,
                m_data->dragHeaderMouseX,
                m_data->state->visibleRows.size(),
                m_data->state->textCells.size()
            );
            for (keel::usize i = 0; i < m_data->state->colOrder.size(); ++i) {
                keel::hash_append(h, m_data->state->colOrder[i]);
            }
            for (const auto& tc : m_data->state->textCells) {
                keel::hash_append(h,
                    tc.rowIndex,
                    tc.colIndex,
                    tc.text,
                    tc.rowHighlighted,
                    tc.rowDisabled,
                    tc.opts.align.has_value(),
                    keel::as<keel::u8>(tc.opts.align.value_or(Alignment::Start))
                );
            }
            for (keel::usize i = 0; i < m_data->state->selectedRows.size(); ++i) {
                keel::hash_append(h, m_data->state->selectedRows[i]);
            }
            for (keel::usize i = 0; i < m_data->columnCount; ++i) {
                keel::hash_append(h, m_data->resolvedColX[i], m_data->resolvedColW[i]);
            }
            for (const auto& rowRec : m_data->state->visibleRows) {
                keel::hash_append(h,
                    rowRec.rowIndex,
                    rowRec.opts.highlighted,
                    rowRec.opts.disabled,
                    rowRec.opts.tint.has_value(),
                    keel::as<keel::u8>(rowRec.opts.tint.value_or(UiVariant::Default))
                );
            }
            for (const auto& binding : m_data->state->cellBindings) {
                const Node* c = binding.child;
                if (!c) continue;
                keel::hash_append(h,
                    c->id.value,
                    c->visualHash,
                    c->hovered,
                    c->pressed,
                    c->checked,
                    binding.rowIndex,
                    binding.colIndex
                );
                for (const Node* gc = c->firstChild; gc != nullptr; gc = gc->nextSibling) {
                    keel::hash_append(h,
                        gc->id.value,
                        gc->visualHash,
                        gc->hovered,
                        gc->pressed,
                        gc->checked
                    );
                }
            }
        }
        m_node->visualHash = h;

        // When frozenColumns > 0, partition bound cell children into two sibling clip panes:
        // scrollPane (rendered first, clipped to [frozenW .. right]) and frozenPane (rendered on top,
        // clipped to [0 .. frozenW]) so horizontally scrolled widgets never bleed over pinned columns.
        if (m_data->frozenColCount > 0 && m_data->state && !m_data->state->cellBindings.empty()) {
            m_node->firstChild = nullptr;
            m_node->lastChild = nullptr;
            m_node->childCount = 0;

            constexpr keel::u64 kScrollPaneSeed = keel::hash_args("guikit::Table::ScrollPane");
            constexpr keel::u64 kFrozenPaneSeed = keel::hash_args("guikit::Table::FrozenPane");
            const Id scrollPaneId(keel::hash_args(m_node->id.value, kScrollPaneSeed));
            const Id frozenPaneId(keel::hash_args(m_node->id.value, kFrozenPaneSeed));
            Node* scrollPane = m_ctx->CreateNode(NodeType::Box, scrollPaneId, m_node->disabled);
            Node* frozenPane = m_ctx->CreateNode(NodeType::Box, frozenPaneId, m_node->disabled);
            scrollPane->clipChildren = true;
            frozenPane->clipChildren = true;
            scrollPane->renderFn = nullptr;
            frozenPane->renderFn = nullptr;

            auto appendChild = [](Node* parent, Node* child) noexcept {
                child->parent = parent;
                child->nextSibling = nullptr;
                if (!parent->firstChild) {
                    parent->firstChild = child;
                    parent->lastChild = child;
                } else {
                    parent->lastChild->nextSibling = child;
                    parent->lastChild = child;
                }
                ++parent->childCount;
            };

            for (const auto& binding : m_data->state->cellBindings) {
                Node* child = binding.child;
                if (!child) continue;
                const keel::usize vSlot = (m_data->visSlotOf && binding.colIndex < m_data->columnCount)
                    ? m_data->visSlotOf[binding.colIndex]
                    : binding.colIndex;
                if (vSlot < m_data->frozenColCount) {
                    appendChild(frozenPane, child);
                } else {
                    appendChild(scrollPane, child);
                }
            }

            m_data->scrollPane = scrollPane;
            m_data->frozenPane = frozenPane;
        }
    }

    m_ctx->PopContainer(m_node);
    m_ctx = nullptr;
    m_node = nullptr;
    m_data = nullptr;
}

Response TableScope::GetResponse() const noexcept {
    Response res{};
    if (!m_ctx || !m_node) return res;
    res.id = m_node->id;
    res.ctx = m_ctx;
    res.rect = m_ctx->GetPrevFrameBounds(m_node->id);
    if (m_node->disabled || res.rect.w <= 0.0f || res.rect.h <= 0.0f) return res;
    res.hovered = m_ctx->IsRectHovered(m_node->id, res.rect);
    if (res.hovered) {
        const bool childActive = m_ctx->GetActiveId().IsValid() && m_ctx->GetActiveId() != m_node->id;
        res.clicked = !childActive && m_ctx->IsMouseClicked();
        res.doubleClicked = !childActive && m_ctx->IsMouseDoubleClicked();
        res.rightClicked = m_ctx->IsRightMouseClicked();
        res.pressed = !childActive && m_ctx->IsMouseDown();
    }
    return res;
}

keel::usize TableScope::FirstVisibleRow() const noexcept {
    return m_data ? m_data->firstVisibleRow : 0;
}

keel::usize TableScope::EndVisibleRow() const noexcept {
    return m_data ? m_data->endVisibleRow : 0;
}

keel::usize TableScope::FirstVisibleColumn() const noexcept {
    return m_data ? m_data->firstVisibleCol : 0;
}

keel::usize TableScope::EndVisibleColumn() const noexcept {
    return m_data ? m_data->endVisibleCol : 0;
}

keel::usize TableScope::FrozenColumnCount() const noexcept {
    return m_data ? m_data->frozenColCount : 0;
}

keel::usize TableScope::ColumnCount() const noexcept {
    return m_data ? m_data->columnCount : 0;
}

keel::ArrayRef<keel::usize> TableScope::ColumnOrder() const noexcept {
    if (!m_data || !m_data->state || m_data->state->colOrder.empty()) return {};
    return keel::ArrayRef<keel::usize>(m_data->state->colOrder.data(), m_data->state->colOrder.size());
}

bool TableScope::ColumnOrderChanged() const noexcept {
    return m_data ? m_data->columnOrderChanged : false;
}

void TableScope::ResetColumnOrder() noexcept {
    if (!m_data || !m_data->state) return;
    for (keel::usize i = 0; i < m_data->state->colOrder.size(); ++i) {
        m_data->state->colOrder[i] = i;
    }
    m_data->columnOrderChanged = true;
    if (m_ctx) {
        m_ctx->InvalidateRect(m_data->frameRect);
        m_ctx->RequestRepaint(2);
    }
}

bool TableScope::SortChanged() const noexcept {
    return m_data ? m_data->sortChanged : false;
}

keel::i32 TableScope::SortedColumn() const noexcept {
    return (m_data && m_data->state) ? m_data->state->sortColumn : -1;
}

TableSortDirection TableScope::SortDirection() const noexcept {
    return (m_data && m_data->state) ? m_data->state->sortDirection : TableSortDirection::None;
}

bool TableScope::SelectionChanged() const noexcept {
    return m_data ? m_data->selectionChanged : false;
}

keel::i32 TableScope::SelectedRow() const noexcept {
    return (m_data && m_data->state) ? m_data->state->selectedRow : -1;
}

bool TableScope::IsRowSelected(keel::usize rowIndex) const noexcept {
    if (!m_data || !m_data->state) return false;
    return HasSelectedRow(m_data->state->selectedRows, rowIndex);
}

keel::usize TableScope::SelectedRowCount() const noexcept {
    return (m_data && m_data->state) ? m_data->state->selectedRows.size() : 0;
}

keel::ArrayRef<keel::usize> TableScope::SelectedRows() const noexcept {
    if (!m_data || !m_data->state || m_data->state->selectedRows.empty()) return {};
    return keel::ArrayRef<keel::usize>(m_data->state->selectedRows.data(), m_data->state->selectedRows.size());
}

void TableScope::ClearSelection() noexcept {
    if (!m_data || !m_data->state) return;
    if (m_data->state->selectedRow < 0 && m_data->state->selectedRows.empty()) return;
    m_data->state->selectedRow = -1;
    m_data->state->selectionAnchor = -1;
    m_data->state->selectedRows.clear();
    m_data->selectionChanged = true;
    if (m_data->opts.selectedRow) {
        *m_data->opts.selectedRow = -1;
    }
    SyncExternalSelectedRowsOut(*m_data->state, m_data->opts.selectedRows);
    if (m_ctx) {
        m_ctx->InvalidateRect(m_data->frameRect);
    }
}

keel::i32 TableScope::HoveredRow() const noexcept {
    return m_data ? m_data->hoveredRow : -1;
}

void TableScope::HighlightRow(keel::usize rowIndex) noexcept {
    if (m_data) {
        m_data->highlightedRow = keel::as<keel::i32>(rowIndex);
    }
}

keel::i32 TableScope::ClickedRow() const noexcept {
    return m_data ? m_data->clickedRow : -1;
}

keel::i32 TableScope::DoubleClickedRow() const noexcept {
    return m_data ? m_data->doubleClickedRow : -1;
}

TableRowScope TableScope::Row(keel::usize rowIndex, const TableRowOptions& opts) {
    if (!m_ctx || !m_data || !m_data->state) {
        return TableRowScope{};
    }
    if (m_data->hasActiveRow) {
        EndActiveRow();
    }

    m_data->emittedRowCount = keel::max(m_data->emittedRowCount, rowIndex + 1);

    // Virtualization culling: skip rows outside [firstVisibleRow, endVisibleRow)
    if (rowIndex < m_data->firstVisibleRow || rowIndex >= m_data->endVisibleRow) {
        return TableRowScope{};
    }

    m_data->hasActiveRow = true;
    m_data->activeRowIndex = rowIndex;
    m_data->activeColCursor = 0;
    m_data->activeRowBindingStart = m_data->state->cellBindings.size();
    m_data->activeRowLastScannedChild = m_node ? m_node->lastChild : nullptr;

    m_data->state->visibleRows.push_back(TableRowRecord{
        .rowIndex = rowIndex,
        .opts = opts
    });

    const keel::i32 iRow = keel::as<keel::i32>(rowIndex);
    const bool selected = m_data->opts.selectable && HasSelectedRow(m_data->state->selectedRows, rowIndex);
    const bool hovered = ((m_data->hoveredRow == iRow) || opts.highlighted || (m_data->highlightedRow == iRow)) && !opts.disabled;
    const bool clicked = (m_data->clickedRow == iRow) && !opts.disabled;
    const bool dblClicked = (m_data->doubleClickedRow == iRow) && !opts.disabled;

    m_data->activeRowSelected = selected;
    m_data->activeRowHighlighted = opts.highlighted;
    m_data->activeRowDisabled = opts.disabled;

    m_ctx->PushId(keel::as<keel::u64>(rowIndex));
    const bool prevDisabled = m_ctx->PushRowDisabled(opts.disabled);

    constexpr keel::u64 kTableRowSeed = keel::hash_args("guikit::Table::Row");
    const Id rowId(keel::hash_args(m_node ? m_node->id.value : keel::u64(0), kTableRowSeed, rowIndex));
    const keel::f32 rowY = m_data->bodyViewportRect.y + keel::as<keel::f32>(rowIndex) * m_data->rowHeight - m_data->state->scrollOffset.y;
    const keel::f32 rowW = keel::max(0.0f, m_data->bodyViewportRect.w - m_data->scrollbarGutterW);
    m_ctx->SetLastItem(rowId, Rect(m_data->bodyViewportRect.x, rowY, rowW, m_data->rowHeight));

    return TableRowScope(this, m_ctx, rowIndex, true, selected, hovered, clicked, dblClicked, prevDisabled);
}

TableRowScope TableScope::NextRow(const TableRowOptions& opts) {
    if (!m_ctx || !m_data || !m_data->state) {
        return TableRowScope{};
    }
    const keel::usize limit = keel::min(m_data->endVisibleRow, m_data->opts.totalRows);
    if (m_nextVisibleRow == keel::kInvalidIndex) {
        m_nextVisibleRow = keel::min(m_data->firstVisibleRow, limit);
    }
    if (m_nextVisibleRow >= limit) {
        return TableRowScope{};
    }
    return Row(m_nextVisibleRow++, opts);
}

void TableScope::EndActiveRow() noexcept {
    if (!m_data || !m_data->hasActiveRow) return;
    SyncActiveRowCells(m_node, *m_data);
    if (m_data->activeRowSelected && !m_data->activeRowDisabled && m_data->selectedTextZone && m_data->state) {
        for (keel::usize i = m_data->activeRowBindingStart; i < m_data->state->cellBindings.size(); ++i) {
            ApplySelectedRowZone(m_data->state->cellBindings[i].child, m_data->selectedTextZone);
        }
    }
    m_data->hasActiveRow = false;
}

ContainerScope TableScope::Cell(const TableCellOptions& opts) {
    if (!m_ctx || !m_node || !m_data || !m_data->state || !m_data->hasActiveRow) {
        return ContainerScope(nullptr, nullptr);
    }
    SyncActiveRowCells(m_node, *m_data);
    return CellAt(m_data->activeColCursor, opts);
}

ContainerScope TableScope::CellAt(keel::usize colIndex, const TableCellOptions& opts) {
    if (!m_ctx || !m_node || !m_data || !m_data->state || !m_data->hasActiveRow) {
        return ContainerScope(nullptr, nullptr);
    }
    SyncActiveRowCells(m_node, *m_data);
    if (colIndex >= m_data->columnCount) {
        return ContainerScope(nullptr, nullptr);
    }

    const Id cellId(keel::hash_args(m_node->id.value, m_data->activeRowIndex, colIndex));
    Node* cellNode = m_ctx->CreateNode(NodeType::Cell, cellId);
    cellNode->direction = FlexDirection::Row;
    cellNode->align = Alignment::Center;
    const Alignment effectiveAlign = opts.align.value_or(m_data->columns[colIndex].align);
    cellNode->justify = (effectiveAlign == Alignment::Center)
        ? Justify::Center
        : ((effectiveAlign == Alignment::End) ? Justify::End : Justify::Start);
    const keel::f32 cellDensity = m_ctx->GetDensity();
    cellNode->padding = Padding::Symmetric(6.0f * cellDensity, 2.0f * cellDensity);
    cellNode->gap = 4.0f * cellDensity;
    cellNode->clipChildren = true;

    m_data->state->cellBindings.push_back(TableCellBinding{
        .child = cellNode,
        .rowIndex = m_data->activeRowIndex,
        .colIndex = colIndex
    });
    m_data->activeColCursor = colIndex + 1;
    m_data->activeRowLastScannedChild = cellNode;

    m_ctx->PushContainer(cellNode);
    return ContainerScope(m_ctx, cellNode);
}

void TableScope::TextCell(UiText text, const TableCellOptions& opts) {
    if (!m_ctx || !m_node || !m_data || !m_data->state || !m_data->hasActiveRow) return;
    SyncActiveRowCells(m_node, *m_data);
    TextCellAt(m_data->activeColCursor, keel::move(text), opts);
}

void TableScope::TextCellAt(keel::usize colIndex, UiText text, const TableCellOptions& opts) {
    if (!m_ctx || !m_node || !m_data || !m_data->state || !m_data->hasActiveRow) return;
    SyncActiveRowCells(m_node, *m_data);
    if (colIndex >= m_data->columnCount) return;

    m_data->state->textCells.push_back(TableTextCellRecord{
        .text = m_ctx->AllocText(text),
        .rowIndex = m_data->activeRowIndex,
        .colIndex = colIndex,
        .opts = opts,
        .rowHighlighted = m_data->activeRowHighlighted,
        .rowDisabled = m_data->activeRowDisabled
    });
    m_data->activeColCursor = colIndex + 1;
}

void TableScope::ScrollToRow(keel::usize rowIndex) {
    if (!m_data || !m_data->state) return;
    const keel::f32 rowTop = keel::as<keel::f32>(rowIndex) * m_data->rowHeight;
    const keel::f32 rowBottom = rowTop + m_data->rowHeight;
    const keel::f32 viewH = keel::max(m_data->rowHeight, m_data->state->lastViewportHeight - m_data->scrollbarGutterH);
    if (rowTop < m_data->state->scrollOffset.y) {
        m_data->state->scrollOffset.y = rowTop;
    } else if (rowBottom > m_data->state->scrollOffset.y + viewH) {
        m_data->state->scrollOffset.y = keel::max(0.0f, rowBottom - viewH);
    }
    const keel::usize knownTotalRows = (m_data->opts.totalRows > 0)
        ? m_data->opts.totalRows
        : m_data->state->prevTotalRows;
    if (knownTotalRows > 0) {
        const keel::f32 maxScrollY = keel::max(0.0f, keel::as<keel::f32>(knownTotalRows) * m_data->rowHeight - viewH);
        m_data->state->scrollOffset.y = keel::clamp(m_data->state->scrollOffset.y, 0.0f, maxScrollY);
    }
    UpdateVisibleRowRange(*m_data);
    if (m_node && m_node->scroll) {
        m_node->scroll->offset = m_data->state->scrollOffset;
    }
    if (m_ctx) {
        if (m_data->frameRect.w > 0.0f && m_data->frameRect.h > 0.0f) {
            m_ctx->InvalidateRect(m_data->frameRect);
        } else {
            m_ctx->InvalidateAll();
        }
        m_ctx->RequestRepaint(2);
    }
}

// ============================================================================
// Table::Open
// ============================================================================

TableScope detail::Table::Open(
    Context& ctx,
    keel::ArrayRef<TableColumn> columns,
    const TableOptions& opts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const TableOptions& optsCopy = opts;

    Node* node = ctx.CreateNode(NodeType::Table, id, optsCopy.disabled);
    const UiTheme& theme = node->GetTheme(ctx.GetTheme());
    const bool activeDisabled = node->disabled;
    node->direction = FlexDirection::Column;
    node->clipChildren = true;
    node->scroll = ctx.AllocPayload<ScrollData>();
    node->scroll->orientation = Orientation::Both;
    node->scroll->policy = optsCopy.scrollbar;
    node->scroll->solverManaged = false;
    node->uiSize = activeSize;
    node->SetCellTextTypography(TextRole::BodySmall, activeSize);

    node->widthMode = Control::ResolveWidthMode(ctx, optsCopy.width, SizeMode::Stretch);
    if (optsCopy.width.IsFixed()) {
        node->widthMode = SizeMode::Fixed;
        node->fixedWidth = optsCopy.width.Dp();
    }

    node->heightMode = Control::ResolveHeightMode(optsCopy.height, SizeMode::Stretch);
    if (optsCopy.height.IsFixed()) {
        node->fixedHeight = optsCopy.height.Dp();
    }
    node->flexGrow = Control::ResolveFlexGrow(node->parent, optsCopy.width, optsCopy.height, 1.0f);

    auto& state = ctx.GetOrCreatePersistentState<TableState>(id);
    state.visibleRows.clear();
    state.cellBindings.clear();
    state.textCells.clear();

    const keel::usize colCount = columns.size();
    if (state.userColCount != colCount || state.colOrder.size() != colCount) {
        state.userColCount = colCount;
        state.userColWidths.clear();
        state.hasUserColWidth.clear();
        state.colOrder.clear();
        state.userColWidths.reserve(colCount);
        state.hasUserColWidth.reserve(colCount);
        state.colOrder.reserve(colCount);
        for (keel::usize i = 0; i < colCount; ++i) {
            state.userColWidths.push_back(0.0f);
            state.hasUserColWidth.push_back(0u);
            state.colOrder.push_back(i);
        }
        state.resizingCol = -1;
        state.headerPressSlot = -1;
        state.draggingHeaderSlot = -1;
        state.dropTargetSlot = -1;
    }

    // Sync external bindings into persistent state
    if (!optsCopy.selectable) {
        state.selectedRow = -1;
        state.selectionAnchor = -1;
        state.selectedRows.clear();
    } else if (optsCopy.multiSelect) {
        if (optsCopy.selectedRows.valid()) {
            SyncExternalSelectedRowsIn(state, optsCopy.selectedRows);
            if (optsCopy.selectedRow) {
                state.selectedRow = *optsCopy.selectedRow;
            } else if (state.selectedRow >= 0 &&
                       !HasSelectedRow(state.selectedRows, keel::as<keel::usize>(state.selectedRow))) {
                state.selectedRow = state.selectedRows.empty()
                    ? -1
                    : keel::as<keel::i32>(state.selectedRows[state.selectedRows.size() - 1]);
            }
        } else if (optsCopy.selectedRow && *optsCopy.selectedRow != state.selectedRow) {
            if (*optsCopy.selectedRow >= 0) {
                SetSingleSelection(state, keel::as<keel::usize>(*optsCopy.selectedRow));
            } else {
                state.selectedRow = -1;
                state.selectionAnchor = -1;
                state.selectedRows.clear();
            }
        }
    } else {
        if (optsCopy.selectedRow) {
            state.selectedRow = *optsCopy.selectedRow;
        }
        state.selectedRows.clear();
        if (state.selectedRow >= 0) {
            state.selectedRows.push_back(keel::as<keel::usize>(state.selectedRow));
            state.selectionAnchor = state.selectedRow;
        } else {
            state.selectionAnchor = -1;
        }
    }
    if (optsCopy.sortColumn) {
        state.sortColumn = *optsCopy.sortColumn;
    }
    if (optsCopy.sortDirection) {
        state.sortDirection = *optsCopy.sortDirection;
    }

    auto* data = ctx.AllocPayload<TableData>();
    data->opts = optsCopy;
    data->opts.tooltip = ctx.AllocText(optsCopy.tooltip);
    data->opts.footerText = ctx.AllocText(optsCopy.footerText);
    data->opts.emptyText = ctx.AllocText(optsCopy.emptyText);
    data->state = &state;
    if (theme.Painter().GetChromeMetrics(theme).solidSelectionHighlight) {
        auto* selTheme = ctx.AllocPayload<UiTheme>(theme);
        selTheme->palette.textPrimary = theme.palette.accentText;
        selTheme->palette.textSecondary = theme.palette.accentText.WithAlphaF(0.85f);
        selTheme->palette.textMuted = theme.palette.accentText.WithAlphaF(0.70f);
        auto* selZone = ctx.AllocPayload<Zone>(*node->zone);
        selZone->theme = selTheme;
        data->selectedTextZone = selZone;
    }

    data->columnCount = colCount;
    data->frozenColCount = keel::min<keel::usize>(optsCopy.frozenColumns, colCount);
    if (colCount > 0) {
        auto& arena = ctx.GetArena();
        data->columns = arena.alloc_array<TableColumn>(colCount);
        data->resolvedColX = arena.alloc_array<keel::f32>(colCount);
        data->resolvedColW = arena.alloc_array<keel::f32>(colCount);
        data->slotColX = arena.alloc_array<keel::f32>(colCount);
        data->slotColW = arena.alloc_array<keel::f32>(colCount);
        data->visSlotOf = arena.alloc_array<keel::usize>(colCount);
        for (keel::usize i = 0; i < colCount; ++i) {
            data->columns[i] = columns[i];
            data->columns[i].title = ctx.AllocText(columns[i].title);
            data->columns[i].icon = ctx.AllocIcon(columns[i].icon);
            data->resolvedColX[i] = 0.0f;
            data->resolvedColW[i] = 0.0f;
            data->slotColX[i] = 0.0f;
            data->slotColW[i] = 0.0f;
            data->visSlotOf[i] = i;
        }
    }

    // Compute regions from previous frame bounds (or parent bounds on first frame)
    // so header/scrollbar hit-testing and row virtualization run BEFORE emitting rows!
    Rect prevBounds = (state.lastArrangedBounds.w > 0.0f && state.lastArrangedBounds.h > 0.0f)
        ? state.lastArrangedBounds
        : ctx.GetPrevFrameBounds(id);
    if (prevBounds.w <= 0.0f || prevBounds.h <= 0.0f) {
        prevBounds = ctx.GetParentPrevFrameBounds();
    }
    const Rect estBounds = (prevBounds.w > 0.0f && prevBounds.h > 0.0f)
        ? prevBounds
        : Rect(
              0.0f,
              0.0f,
              optsCopy.width.IsFixed() ? optsCopy.width.Dp() : 640.0f,
              optsCopy.height.IsFixed() ? optsCopy.height.Dp() : 320.0f
          );

    ComputeTableRegions(node, *data, estBounds, theme);

    if (data->bodyViewportRect.h > 0.0f) {
        state.lastViewportHeight = data->bodyViewportRect.h;
    }

    const keel::usize knownTotalRows = (optsCopy.totalRows > 0) ? optsCopy.totalRows : state.prevTotalRows;
    const TableScrollLayout sl = ResolveTableScrollLayout(node, *data, knownTotalRows, theme);
    const keel::f32 visibleColsW = sl.visibleW;
    const keel::f32 visibleRowsH = sl.visibleH;
    const keel::f32 estContentH = sl.contentH;
    const keel::f32 maxScrollY = sl.maxScrollY;
    const keel::f32 maxScrollX = sl.maxScrollX;

    // Handle scrollbars, mouse wheel, column resize, header sort, and row selection BEFORE virtualization!
    if (prevBounds.w > 0.0f && prevBounds.h > 0.0f && !activeDisabled) {
        const Vec2 mousePos = ctx.GetMousePos();
        const bool mouseClicked = ctx.IsMouseClicked();
        const bool mouseDown = ctx.IsMouseDown();
        const Vec2 prevScroll = state.scrollOffset;

        // 0. Interactive vertical & horizontal scrollbars (evaluated first so virtualization uses updated scrollOffset!)
        const ScrollbarMetrics& sm = theme.GetScrollbar(activeSize);
        const keel::f32 cornerReserve = sl.cornerReserve;

        constexpr keel::u64 kTableVScrollSeed = keel::hash_args("guikit::Table::VScroll");
        constexpr keel::u64 kTableHScrollSeed = keel::hash_args("guikit::Table::HScroll");
        bool hovV = false, actV = false;
        keel::u8 hovPartV = 0u;
        const Id vScrollId(keel::hash_args(id.value, kTableVScrollSeed));
        if (state.resizingCol < 0) {
            detail::ScrollArea::UpdateAxisScrollbar(
                ctx,
                vScrollId,
                data->bodyViewportRect,
                estContentH + sl.gutterH,
                state.scrollOffset.y,
                state.draggingScrollbarV,
                state.dragStartOffsetV,
                state.dragStartMouseV,
                hovV,
                actV,
                false,
                activeSize,
                theme,
                cornerReserve,
                &hovPartV,
                &state.pressedButtonV,
                &state.nextRepeatSecV
            );
        }
        if (node->scroll) {
            node->scroll->hoveredY = hovV;
            node->scroll->activeY = actV;
            node->scroll->partHoveredY = hovPartV;
            node->scroll->partPressedY = state.draggingScrollbarV
                ? keel::to_underlying(ScrollbarPart::Thumb)
                : state.pressedButtonV;
        }

        bool hovH = false, actH = false;
        keel::u8 hovPartH = 0u;
        const Id hScrollId(keel::hash_args(id.value, kTableHScrollSeed));
        if (state.resizingCol < 0) {
            detail::ScrollArea::UpdateAxisScrollbar(
                ctx,
                hScrollId,
                data->bodyViewportRect,
                data->totalColumnsW + sl.gutterW,
                state.scrollOffset.x,
                state.draggingScrollbarH,
                state.dragStartOffsetH,
                state.dragStartMouseH,
                hovH,
                actH,
                true,
                activeSize,
                theme,
                cornerReserve,
                &hovPartH,
                &state.pressedButtonH,
                &state.nextRepeatSecH
            );
        }
        if (node->scroll) {
            node->scroll->hoveredX = hovH;
            node->scroll->activeX = actH;
            node->scroll->partHoveredX = hovPartH;
            node->scroll->partPressedX = state.draggingScrollbarH
                ? keel::to_underlying(ScrollbarPart::Thumb)
                : state.pressedButtonH;
        }

        const bool interactingScrollbar = state.draggingScrollbarV || state.draggingScrollbarH || hovV || hovH;
        const bool tableHovered = ctx.IsRectHovered(id, data->frameRect);

        // 1. Mouse wheel & inertial touch scrolling inside table frame
        if (tableHovered) {
            const Vec2 wheel = ctx.GetMouseWheel();
            if (wheel.x != 0.0f || wheel.y != 0.0f) {
                const Vec2 prevOffset = state.scrollOffset;
                if (ctx.GetKeyModifiers().shift && wheel.x == 0.0f) {
                    state.scrollOffset.x -= wheel.y * sm.scrollStep;
                } else {
                    state.scrollOffset.y -= wheel.y * sm.scrollStep;
                    state.scrollOffset.x -= wheel.x * sm.scrollStep;
                }
                state.scrollOffset.y = keel::clamp(state.scrollOffset.y, 0.0f, maxScrollY);
                state.scrollOffset.x = keel::clamp(state.scrollOffset.x, 0.0f, maxScrollX);
                if (keel::abs(state.scrollOffset.x - prevOffset.x) > 0.01f ||
                    keel::abs(state.scrollOffset.y - prevOffset.y) > 0.01f) {
                    ctx.ConsumeMouseWheel();
                }
            }
        }
        if (!interactingScrollbar) {
            keel::discard(InteractTouchScroll(
                ctx,
                id,
                data->frameRect,
                state.scrollOffset.x,
                state.scrollOffset.y,
                maxScrollX,
                maxScrollY,
                true,
                true
            ));
        }
        state.scrollOffset.y = keel::clamp(state.scrollOffset.y, 0.0f, maxScrollY);
        state.scrollOffset.x = keel::clamp(state.scrollOffset.x, 0.0f, maxScrollX);
        UpdateVisibleColRange(*data);

        // 2. Column resize drag or header sort click
        const keel::f32 gripHalfW = 6.0f;
        const Rect headerHitRect(
            data->headerRect.x - gripHalfW,
            data->headerRect.y,
            data->headerRect.w + gripHalfW * 2.0f,
            data->headerRect.h
        );

        auto cycleSortColumn = [&](keel::i32 logicalCol) {
            if (logicalCol < 0 || keel::as<keel::usize>(logicalCol) >= data->columnCount) return;
            if (!data->columns[keel::as<keel::usize>(logicalCol)].sortable) return;
            if (state.sortColumn == logicalCol) {
                if (state.sortDirection == TableSortDirection::Ascending) {
                    state.sortDirection = TableSortDirection::Descending;
                } else if (optsCopy.allowUnsorted && state.sortDirection == TableSortDirection::Descending) {
                    state.sortDirection = TableSortDirection::None;
                    state.sortColumn = -1;
                } else {
                    state.sortDirection = TableSortDirection::Ascending;
                }
            } else {
                state.sortColumn = logicalCol;
                state.sortDirection = TableSortDirection::Ascending;
            }
            data->sortChanged = true;
            if (optsCopy.sortColumn) *optsCopy.sortColumn = state.sortColumn;
            if (optsCopy.sortDirection) *optsCopy.sortDirection = state.sortDirection;
            ctx.InvalidateRect(data->frameRect);
            ctx.RequestRepaint(2);
        };

        // 2a. Active column header drag-reorder lifecycle (when reorderableColumns = true)
        if (state.headerPressSlot >= 0) {
            if (ctx.ConsumeAction(KeyAction::Cancel)) {
                state.headerPressSlot = -1;
                state.draggingHeaderSlot = -1;
                state.dropTargetSlot = -1;
                if (ctx.GetActiveId() == id) ctx.SetActiveId(Id::Null());
                ctx.InvalidateRect(data->frameRect);
                ctx.RequestRepaint(2);
            } else if (mouseDown && keel::as<keel::usize>(state.headerPressSlot) < data->columnCount) {
                data->dragHeaderMouseX = mousePos.x;
                if (state.draggingHeaderSlot < 0 && keel::abs(mousePos.x - state.headerPressX) >= 5.0f) {
                    state.draggingHeaderSlot = state.headerPressSlot;
                }
                if (state.draggingHeaderSlot >= 0) {
                    ctx.SetCursor(CursorType::Grabbing);
                    const keel::usize srcSlot = keel::as<keel::usize>(state.draggingHeaderSlot);
                    const bool srcFrozen = (srcSlot < data->frozenColCount);
                    const keel::usize minSlot = srcFrozen ? 0u : data->frozenColCount;
                    const keel::usize maxSlot = srcFrozen ? data->frozenColCount : data->columnCount;
                    keel::usize targetSlot = maxSlot;
                    for (keel::usize s = minSlot; s < maxSlot; ++s) {
                        const keel::f32 sx = data->headerRect.x + data->slotColX[s] - (srcFrozen ? 0.0f : state.scrollOffset.x);
                        const keel::f32 midX = sx + data->slotColW[s] * 0.5f;
                        if (mousePos.x < midX) {
                            targetSlot = s;
                            break;
                        }
                    }
                    state.dropTargetSlot = keel::as<keel::i32>(targetSlot);
                    ctx.InvalidateRect(data->frameRect);
                    ctx.RequestRepaint(2);
                } else {
                    const keel::usize pressedLogical = state.colOrder[keel::as<keel::usize>(state.headerPressSlot)];
                    if (data->columns[pressedLogical].sortable) {
                        data->pressedHeaderCol = keel::as<keel::i32>(pressedLogical);
                    }
                }
            } else {
                const keel::i32 releasedPressSlot = state.headerPressSlot;
                const keel::i32 releasedDragSlot = state.draggingHeaderSlot;
                const keel::i32 releasedDropSlot = state.dropTargetSlot;
                state.headerPressSlot = -1;
                state.draggingHeaderSlot = -1;
                state.dropTargetSlot = -1;
                if (ctx.GetActiveId() == id) {
                    ctx.SetActiveId(Id::Null());
                }

                if (releasedDragSlot >= 0 && releasedDropSlot >= 0 &&
                    keel::as<keel::usize>(releasedDragSlot) < data->columnCount) {
                    const keel::usize from = keel::as<keel::usize>(releasedDragSlot);
                    keel::usize to = keel::min<keel::usize>(keel::as<keel::usize>(releasedDropSlot), data->columnCount);
                    if (to > from) --to;
                    if (to != from && to < data->columnCount) {
                        const keel::usize movedCol = state.colOrder[from];
                        if (from < to) {
                            for (keel::usize k = from; k < to; ++k) {
                                state.colOrder[k] = state.colOrder[k + 1];
                            }
                        } else {
                            for (keel::usize k = from; k > to; --k) {
                                state.colOrder[k] = state.colOrder[k - 1];
                            }
                        }
                        state.colOrder[to] = movedCol;
                        ResolveColumnWidths(*data, visibleColsW, theme);
                        UpdateVisibleColRange(*data);
                        data->columnOrderChanged = true;
                    }
                } else if (keel::as<keel::usize>(releasedPressSlot) < data->columnCount &&
                           data->headerRect.Contains(mousePos)) {
                    cycleSortColumn(keel::as<keel::i32>(state.colOrder[keel::as<keel::usize>(releasedPressSlot)]));
                }
                ctx.InvalidateRect(data->frameRect);
                ctx.RequestRepaint(2);
            }
        }

        if (state.resizingCol >= 0) {
            ctx.SetCursor(CursorType::ResizeEW);
            if (mouseDown && keel::as<keel::usize>(state.resizingCol) < data->columnCount) {
                const keel::usize colIdx = keel::as<keel::usize>(state.resizingCol);
                const keel::f32 minW = keel::max(28.0f, data->columns[colIdx].minWidth);
                const keel::f32 maxW = (data->columns[colIdx].maxWidth > 0.0f)
                    ? data->columns[colIdx].maxWidth
                    : 100000.0f;
                const keel::f32 newW = keel::clamp(state.resizeStartWidth + (mousePos.x - state.resizeStartX), minW, maxW);
                state.userColWidths[colIdx] = newW;
                state.hasUserColWidth[colIdx] = 1u;
                ResolveColumnWidths(*data, visibleColsW, theme);
                const keel::f32 newMaxScrollX = keel::max(0.0f, data->totalColumnsW - visibleColsW);
                state.scrollOffset.x = keel::clamp(state.scrollOffset.x, 0.0f, newMaxScrollX);
                UpdateVisibleColRange(*data);
                ctx.InvalidateRect(data->frameRect);
                ctx.RequestRepaint(2);
            } else {
                state.resizingCol = -1;
                if (ctx.GetActiveId() == id) {
                    ctx.SetActiveId(Id::Null());
                }
                ctx.InvalidateRect(data->frameRect);
                ctx.RequestRepaint(2);
            }
        } else if (state.headerPressSlot < 0 && !interactingScrollbar && optsCopy.stickyHeader && headerHitRect.Contains(mousePos) && !ctx.IsMouseOccluded(id, mousePos)) {
            const keel::f32 frozenClipW = (data->frozenColCount > 0)
                ? keel::clamp(data->frozenAreaW, 0.0f, keel::max(0.0f, data->headerRect.w))
                : 0.0f;
            const keel::f32 frozenBoundaryX = data->headerRect.x + frozenClipW;

            // Check column divider grips first (frozen visual slots take priority over scrolled visual slots)
            if (optsCopy.resizableColumns) {
                keel::i32 hitDivCol = -1;
                if (frozenClipW > 0.0f && mousePos.x <= frozenBoundaryX + gripHalfW) {
                    for (keel::usize s = 0; s < data->frozenColCount; ++s) {
                        const keel::usize colIdx = state.colOrder[s];
                        if (!data->columns[colIdx].resizable) continue;
                        const keel::f32 divScreenX = data->headerRect.x + data->slotColX[s] + data->slotColW[s];
                        if (divScreenX <= frozenBoundaryX + gripHalfW && keel::abs(mousePos.x - divScreenX) <= gripHalfW) {
                            hitDivCol = keel::as<keel::i32>(colIdx);
                            break;
                        }
                    }
                }
                if (hitDivCol < 0 && mousePos.x > frozenBoundaryX) {
                    const keel::usize hitStart = (data->firstVisibleCol > data->frozenColCount)
                        ? (data->firstVisibleCol - 1)
                        : data->frozenColCount;
                    for (keel::usize s = hitStart; s < data->endVisibleCol; ++s) {
                        const keel::usize colIdx = state.colOrder[s];
                        if (!data->columns[colIdx].resizable) continue;
                        const keel::f32 divScreenX = data->headerRect.x + data->slotColX[s] + data->slotColW[s] - state.scrollOffset.x;
                        if (divScreenX > frozenBoundaryX && keel::abs(mousePos.x - divScreenX) <= gripHalfW) {
                            hitDivCol = keel::as<keel::i32>(colIdx);
                            break;
                        }
                    }
                }

                if (hitDivCol >= 0) {
                    const keel::usize colIdx = keel::as<keel::usize>(hitDivCol);
                    data->hoveredDividerCol = hitDivCol;
                    ctx.SetCursor(CursorType::ResizeEW);
                    if (mouseClicked) {
                        const keel::f64 now = (ctx.GetCurrentTime)();
                        if (state.lastDividerCol == hitDivCol && (now - state.lastDividerClickTime) <= Context::kDoubleClickThresholdSec) {
                            for (keel::usize k = 0; k < state.hasUserColWidth.size(); ++k) {
                                state.hasUserColWidth[k] = 0u;
                            }
                            state.resizingCol = -1;
                            ResolveColumnWidths(*data, visibleColsW, theme);
                            const keel::f32 newMaxScrollX = keel::max(0.0f, data->totalColumnsW - visibleColsW);
                            state.scrollOffset.x = keel::clamp(state.scrollOffset.x, 0.0f, newMaxScrollX);
                            UpdateVisibleColRange(*data);
                            ctx.InvalidateRect(data->frameRect);
                            ctx.RequestRepaint(2);
                        } else {
                            // Snapshot all current resolved column widths so flex columns to the left
                            // do not counter-shrink or shift the left border of column `colIdx` during drag!
                            for (keel::usize j = 0; j < data->columnCount; ++j) {
                                if (state.hasUserColWidth[j] == 0u) {
                                    state.userColWidths[j] = data->resolvedColW[j];
                                    state.hasUserColWidth[j] = 1u;
                                }
                            }
                            state.resizingCol = hitDivCol;
                            state.resizeStartX = mousePos.x;
                            state.resizeStartWidth = data->resolvedColW[colIdx];
                            ctx.SetActiveId(id);
                            ctx.InvalidateRect(data->frameRect);
                            ctx.RequestRepaint(2);
                        }
                        state.lastDividerClickTime = now;
                        state.lastDividerCol = hitDivCol;
                    }
                }
            }

            // If not hovering a resize divider, check column header hover, drag-reorder & click-to-sort
            if (data->hoveredDividerCol < 0 && data->headerRect.Contains(mousePos)) {
                keel::i32 hitVisSlot = -1;
                if (frozenClipW > 0.0f && mousePos.x <= frozenBoundaryX) {
                    for (keel::usize s = 0; s < data->frozenColCount; ++s) {
                        const keel::f32 colLeft = data->headerRect.x + data->slotColX[s];
                        const keel::f32 colRight = colLeft + data->slotColW[s];
                        if (mousePos.x >= colLeft && mousePos.x < colRight) {
                            hitVisSlot = keel::as<keel::i32>(s);
                            break;
                        }
                    }
                } else {
                    for (keel::usize s = data->firstVisibleCol; s < data->endVisibleCol; ++s) {
                        const keel::f32 colLeft = data->headerRect.x + data->slotColX[s] - state.scrollOffset.x;
                        const keel::f32 colRight = colLeft + data->slotColW[s];
                        if (mousePos.x >= colLeft && mousePos.x < colRight) {
                            hitVisSlot = keel::as<keel::i32>(s);
                            break;
                        }
                    }
                }

                if (hitVisSlot >= 0) {
                    const keel::usize colIdx = state.colOrder[keel::as<keel::usize>(hitVisSlot)];
                    const keel::i32 hitHdrCol = keel::as<keel::i32>(colIdx);
                    data->hoveredHeaderCol = hitHdrCol;
                    if (mouseDown && data->columns[colIdx].sortable) {
                        data->pressedHeaderCol = hitHdrCol;
                    }
                    if (mouseClicked) {
                        if (optsCopy.reorderableColumns && data->columnCount > 1) {
                            state.headerPressSlot = hitVisSlot;
                            state.headerPressX = mousePos.x;
                            state.draggingHeaderSlot = -1;
                            state.dropTargetSlot = -1;
                            ctx.SetActiveId(id);
                            ctx.InvalidateRect(data->frameRect);
                            ctx.RequestRepaint(2);
                        } else if (data->columns[colIdx].sortable) {
                            cycleSortColumn(hitHdrCol);
                        }
                    }
                }
            }
        }

        // 3. Body row hover & click selection (excluding scrollbar gutters)
        const Rect interactiveBodyRect(
            data->bodyViewportRect.x,
            data->bodyViewportRect.y,
            sl.visibleW,
            sl.visibleH
        );

        if (state.resizingCol < 0 && !interactingScrollbar && tableHovered && interactiveBodyRect.Contains(mousePos)) {
            const keel::f32 contentY = (mousePos.y - data->bodyViewportRect.y) + state.scrollOffset.y;
            if (contentY >= 0.0f && data->rowHeight > 0.0f) {
                const keel::usize hitRow = keel::as<keel::usize>(contentY / data->rowHeight);
                if (knownTotalRows > 0 && hitRow < knownTotalRows) {
                    const keel::i32 iHitRow = keel::as<keel::i32>(hitRow);
                    data->hoveredRow = iHitRow;
                    if (mouseClicked) {
                        data->clickedRow = iHitRow;
                        const keel::f64 now = (ctx.GetCurrentTime)();
                        const bool isDoubleClick = ctx.IsMouseDoubleClicked() ||
                            (state.lastClickRow == iHitRow && (now - state.lastClickTime) <= Context::kDoubleClickThresholdSec);
                        if (isDoubleClick) {
                            data->doubleClickedRow = iHitRow;
                            state.lastClickTime = -10.0;
                            state.lastClickRow = -1;
                        } else {
                            state.lastClickTime = now;
                            state.lastClickRow = iHitRow;
                        }

                        if (optsCopy.selectable) {
                            const KeyModifiers mods = ctx.GetKeyModifiers();
                            const bool ctrlOrCmd = mods.IsPrimary();
                            bool selMutated = false;

                            if (optsCopy.multiSelect) {
                                if (mods.shift && state.selectionAnchor >= 0) {
                                    SetRangeSelection(state, keel::as<keel::usize>(state.selectionAnchor), hitRow, ctrlOrCmd);
                                    state.selectedRow = iHitRow;
                                    selMutated = true;
                                } else if (ctrlOrCmd) {
                                    if (HasSelectedRow(state.selectedRows, hitRow)) {
                                        RemoveSelectedRow(state.selectedRows, hitRow);
                                        if (state.selectedRow == iHitRow) {
                                            state.selectedRow = state.selectedRows.empty()
                                                ? -1
                                                : keel::as<keel::i32>(state.selectedRows[state.selectedRows.size() - 1]);
                                        }
                                    } else {
                                        InsertSelectedRow(state.selectedRows, hitRow);
                                        state.selectedRow = iHitRow;
                                        state.selectionAnchor = iHitRow;
                                    }
                                    selMutated = true;
                                } else {
                                    const bool alreadyOnlyThis = (state.selectedRows.size() == 1 &&
                                        state.selectedRows[0] == hitRow &&
                                        state.selectedRow == iHitRow);
                                    if (!alreadyOnlyThis) {
                                        SetSingleSelection(state, hitRow);
                                        selMutated = true;
                                    }
                                }
                            } else {
                                if (state.selectedRow != iHitRow || state.selectedRows.size() != 1 || state.selectedRows[0] != hitRow) {
                                    SetSingleSelection(state, hitRow);
                                    selMutated = true;
                                }
                            }

                            if (selMutated) {
                                data->selectionChanged = true;
                                if (optsCopy.selectedRow) {
                                    *optsCopy.selectedRow = state.selectedRow;
                                }
                                SyncExternalSelectedRowsOut(state, optsCopy.selectedRows);
                                ctx.InvalidateRect(data->frameRect);
                            }
                            const Id focusedId = ctx.GetFocusedId();
                            const bool clickedFocusedChild = focusedId.IsValid() && focusedId != id &&
                                ctx.IsFocused(focusedId) &&
                                ctx.GetPrevFrameBounds(focusedId).Contains(mousePos);
                            if (!clickedFocusedChild) {
                                ctx.RequestFocus(id);
                            }
                        }
                    }
                }
            }
        }

        // 4. Keyboard navigation strictly when table owns focus and no child text editor is active
        if (optsCopy.selectable && ctx.IsFocused(id) && !ctx.WantsTextInput() && knownTotalRows > 0) {
            const keel::i32 maxRow = keel::as<keel::i32>(knownTotalRows) - 1;
            if (optsCopy.multiSelect && ctx.IsFocused(id) && ctx.ConsumeAction(KeyAction::SelectAll)) {
                SetRangeSelection(state, 0, knownTotalRows - 1, false);
                if (state.selectedRow < 0) state.selectedRow = 0;
                if (state.selectionAnchor < 0) state.selectionAnchor = 0;
                data->selectionChanged = true;
                if (optsCopy.selectedRow) {
                    *optsCopy.selectedRow = state.selectedRow;
                }
                SyncExternalSelectedRowsOut(state, optsCopy.selectedRows);
                ctx.InvalidateRect(data->frameRect);
                ctx.RequestRepaint(2);
            } else {
                keel::i32 nextSel = state.selectedRow;
                bool extendRange = false;
                bool moved = false;

                if (optsCopy.multiSelect && ctx.ConsumeAction(KeyAction::SelectDown)) {
                    nextSel = keel::clamp(nextSel + 1, 0, maxRow);
                    extendRange = true;
                    moved = true;
                } else if (optsCopy.multiSelect && ctx.ConsumeAction(KeyAction::SelectUp)) {
                    nextSel = keel::clamp((nextSel < 0 ? 0 : nextSel - 1), 0, maxRow);
                    extendRange = true;
                    moved = true;
                } else if (ctx.ConsumeAction(KeyAction::MoveDown)) {
                    nextSel = keel::clamp(nextSel + 1, 0, maxRow);
                    moved = true;
                } else if (ctx.ConsumeAction(KeyAction::MoveUp)) {
                    nextSel = keel::clamp((nextSel < 0 ? 0 : nextSel - 1), 0, maxRow);
                    moved = true;
                } else if (ctx.ConsumeAction(KeyAction::MoveLineStart) || ctx.ConsumeAction(KeyAction::MoveDocStart)) {
                    nextSel = 0;
                    moved = true;
                } else if (ctx.ConsumeAction(KeyAction::MoveLineEnd) || ctx.ConsumeAction(KeyAction::MoveDocEnd)) {
                    nextSel = maxRow;
                    moved = true;
                } else if (ctx.ConsumeAction(KeyAction::MovePageDown)) {
                    const keel::i32 pageStep = keel::max(1, keel::as<keel::i32>(state.lastViewportHeight / keel::max(1.0f, data->rowHeight)));
                    nextSel = keel::clamp((nextSel < 0 ? 0 : nextSel) + pageStep, 0, maxRow);
                    moved = true;
                } else if (ctx.ConsumeAction(KeyAction::MovePageUp)) {
                    const keel::i32 pageStep = keel::max(1, keel::as<keel::i32>(state.lastViewportHeight / keel::max(1.0f, data->rowHeight)));
                    nextSel = keel::clamp((nextSel < 0 ? 0 : nextSel) - pageStep, 0, maxRow);
                    moved = true;
                }

                if (moved && nextSel >= 0 && (nextSel != state.selectedRow || (!extendRange && state.selectedRows.size() > 1))) {
                    if (extendRange) {
                        if (state.selectionAnchor < 0) {
                            state.selectionAnchor = (state.selectedRow >= 0) ? state.selectedRow : nextSel;
                        }
                        SetRangeSelection(state, keel::as<keel::usize>(state.selectionAnchor), keel::as<keel::usize>(nextSel), false);
                        state.selectedRow = nextSel;
                    } else {
                        SetSingleSelection(state, keel::as<keel::usize>(nextSel));
                    }
                    data->selectionChanged = true;
                    if (optsCopy.selectedRow) {
                        *optsCopy.selectedRow = state.selectedRow;
                    }
                    SyncExternalSelectedRowsOut(state, optsCopy.selectedRows);
                    // Keep newly selected row in view (above any horizontal scrollbar)
                    const keel::f32 rTop = keel::as<keel::f32>(nextSel) * data->rowHeight;
                    const keel::f32 rBot = rTop + data->rowHeight;
                    if (rTop < state.scrollOffset.y) {
                        state.scrollOffset.y = rTop;
                    } else if (rBot > state.scrollOffset.y + visibleRowsH) {
                        state.scrollOffset.y = keel::max(0.0f, rBot - visibleRowsH);
                    }
                    ctx.InvalidateRect(data->frameRect);
                    ctx.RequestRepaint(2);
                }
            }
        }

        if (keel::abs(state.scrollOffset.x - prevScroll.x) > 0.01f ||
            keel::abs(state.scrollOffset.y - prevScroll.y) > 0.01f) {
            ctx.InvalidateRect(data->frameRect);
            ctx.RequestRepaint(2);
        }
    }

    // Compute visible row range [firstVisibleRow, endVisibleRow) with 1 overscan row above/below
    UpdateVisibleRowRange(*data);
    const keel::usize visibleCount = (data->endVisibleRow >= data->firstVisibleRow)
        ? (data->endVisibleRow - data->firstVisibleRow)
        : 32;

    const keel::usize cap = keel::min<keel::usize>(visibleCount + 2, 128);
    state.visibleRows.reserve(cap);

    if (node->scroll) {
        node->scroll->offset = state.scrollOffset;
    }
    node->SetPayload(data);
    node->visualHash = keel::hash_args(
        optsCopy.striped,
        optsCopy.gridLines,
        optsCopy.background,
        optsCopy.border,
        optsCopy.width,
        optsCopy.height,
        optsCopy.stickyHeader,
        optsCopy.showRowNumbers,
        optsCopy.showFooter,
        optsCopy.footerText.text,
        optsCopy.emptyText.text,
        optsCopy.frozenColumns,
        optsCopy.selectable,
        optsCopy.multiSelect,
        data->rowHeight,
        data->headerHeight,
        data->footerHeight,
        data->columnCount,
        activeDisabled
    );
    static constexpr PanelHooks kTableHooks{
        .contentClip = &detail::Table::GetBodyClipRect,
        .update = &detail::Table::Update
    };
    node->measureFn = &detail::Table::Measure;
    node->arrangeFn = &detail::Table::Arrange;
    node->panelHooks = &kTableHooks;
    node->renderFn = &detail::Table::RenderBody;
    node->postRenderFn = &detail::Table::RenderChromeAndScrollbars;

    if (node->parent && node->parent->type == NodeType::Element) {
        Control::SetupNode(
            ctx,
            node,
            ControlSpec{
                .width = optsCopy.width,
                .height = optsCopy.height,
                .defaultWidthMode = SizeMode::Stretch,
                .defaultHeightMode = SizeMode::Stretch,
                .defaultLayout = ElementLayout::Top
            }
        );
    } else {
        ctx.AdaptChildToContainer(node);
        if (optsCopy.height.ResolveMode(SizeMode::Stretch) == SizeMode::Fit) {
            node->heightMode = SizeMode::Fit;
            if (!node->parent || node->parent->direction == FlexDirection::Column) {
                node->flexGrow = 0.0f;
            }
        }
    }

    ctx.FinishContainer(node);

    return TableScope(&ctx, node, data);
}

// ============================================================================
// Table::Measure & Table::Arrange & Table::GetBodyClipRect
// ============================================================================

Vec2 detail::Table::Measure(
    const Node* node,
    keel::f32 availableWidth,
    ICanvas* canvas,
    const UiTheme& theme
) {
    if (!node) return {200.0f, 160.0f};
    const auto* data = node->As<TableData>();
    if (!data) return {200.0f, 160.0f};
    data->lastCanvas = canvas;

    const keel::f32 density = node->zone ? node->zone->density : 1.0f;
    const keel::f32 headerH = data->opts.stickyHeader
        ? (data->opts.headerHeight.has_value()
            ? *data->opts.headerHeight
            : ResolveDefaultHeaderHeight(node->uiSize, theme, density))
        : 0.0f;
    const keel::f32 rowH = data->opts.rowHeight.has_value()
        ? keel::max(18.0f, *data->opts.rowHeight)
        : ResolveDefaultRowHeight(node->uiSize, theme, density);
    const keel::f32 footerH = (data->opts.showFooter || !data->opts.footerText.empty())
        ? ResolveDefaultFooterHeight(node->uiSize, theme, density)
        : 0.0f;

    const keel::usize totalRows = (data->opts.totalRows > 0)
        ? data->opts.totalRows
        : data->emittedRowCount;

    const SizeMode wMode = data->opts.width.ResolveMode(SizeMode::Stretch);
    keel::f32 measuredW = 200.0f;
    if (data->opts.width.IsFixed()) {
        measuredW = data->opts.width.Dp();
    } else if (wMode == SizeMode::Fit) {
        keel::f32 naturalW = ComputeRowNumberColWidth(*data, node->uiSize, canvas, theme);
        for (keel::usize i = 0; i < data->columnCount; ++i) {
            const keel::f32 colW = (data->columns[i].width > 0.0f)
                ? data->columns[i].width
                : keel::max(80.0f, data->columns[i].minWidth);
            naturalW += colW;
        }
        measuredW = naturalW + data->bevelInset * 2.0f;
    } else {
        // Stretch mode: Table is horizontally scrollable — never expand ancestor containers
        // to the total width of all columns.
        measuredW = (availableWidth > 0.0f) ? availableWidth : 200.0f;
    }

    const SizeMode hMode = data->opts.height.ResolveMode(SizeMode::Stretch);
    keel::f32 measuredH = 160.0f;
    if (data->opts.height.IsFixed()) {
        measuredH = data->opts.height.Dp();
    } else if (hMode == SizeMode::Fit) {
        const keel::usize fitRows = keel::clamp<keel::usize>(totalRows, 3, 12);
        measuredH = headerH + keel::as<keel::f32>(fitRows) * rowH + footerH + data->bevelInset * 2.0f;
    } else {
        // Stretch mode: Table is vertically scrollable — keep intrinsic minimum compact
        // so flexGrow fills the parent viewport without overflowing scroll containers.
        const keel::usize minRows = keel::min<keel::usize>(keel::max<keel::usize>(totalRows, 1), 3);
        measuredH = headerH + keel::as<keel::f32>(minRows) * rowH + footerH + data->bevelInset * 2.0f;
    }

    return {measuredW, measuredH};
}

void detail::Table::Arrange(
    Node* node,
    const Rect& availableRect,
    const UiTheme& theme
) {
    if (!node) return;
    node->computedRect = availableRect;
    auto* data = node->As<TableData>();
    if (!data || !data->state) return;

    ComputeTableRegions(node, *data, availableRect, theme);
    const keel::usize knownTotalRows = (data->opts.totalRows > 0)
        ? data->opts.totalRows
        : ((data->emittedRowCount > 0) ? data->emittedRowCount : data->state->prevTotalRows);
    keel::discard(ResolveTableScrollLayout(node, *data, knownTotalRows, theme));

    data->state->lastArrangedBounds = availableRect;
    if (data->bodyViewportRect.h > 0.0f) {
        data->state->lastViewportHeight = data->bodyViewportRect.h;
    }

    // Update frozen/scroll clip pane bounds when frozenColumns > 0
    const keel::f32 frozenClipW = (data->frozenColCount > 0)
        ? keel::clamp(data->frozenAreaW, 0.0f, keel::max(0.0f, data->bodyViewportRect.w))
        : 0.0f;
    if (data->scrollPane) {
        data->scrollPane->computedRect = Rect(
            data->bodyViewportRect.x + frozenClipW,
            data->bodyViewportRect.y,
            keel::max(0.0f, data->bodyViewportRect.w - frozenClipW),
            data->bodyViewportRect.h
        );
    }
    if (data->frozenPane) {
        data->frozenPane->computedRect = Rect(
            data->bodyViewportRect.x,
            data->bodyViewportRect.y,
            frozenClipW,
            data->bodyViewportRect.h
        );
    }

    // Position all bound cell children (both direct widgets and explicit NodeType::Cell containers)
    // inside the virtualized body viewport
    const Vec2 scrollOff = node->GetScrollOffset();
    for (const auto& binding : data->state->cellBindings) {
        Node* child = binding.child;
        if (!child) continue;
        const keel::usize colIdx = binding.colIndex;
        if (colIdx >= data->columnCount || !data->resolvedColX || !data->resolvedColW) {
            child->computedRect = Rect(0.0f, 0.0f, 0.0f, 0.0f);
            continue;
        }

        const keel::usize rowIndex = binding.rowIndex;
        const keel::usize vSlot = data->visSlotOf ? data->visSlotOf[colIdx] : colIdx;
        const bool isFrozen = (vSlot < data->frozenColCount);
        const keel::f32 cellX = data->bodyViewportRect.x + data->resolvedColX[colIdx] - (isFrozen ? 0.0f : scrollOff.x);
        const keel::f32 cellY = data->bodyViewportRect.y + keel::as<keel::f32>(rowIndex) * data->rowHeight - scrollOff.y;
        const keel::f32 cellW = data->resolvedColW[colIdx];
        const keel::f32 cellH = data->rowHeight;

        if (child->type == NodeType::Cell) {
            child->computedRect = Rect(cellX, cellY, cellW, cellH);

            // Arrange widgets inside the cell using standard horizontal flex layout
            const Padding pad = child->padding;
            const Rect inner(
                cellX + pad.left,
                cellY + pad.top,
                keel::max(0.0f, cellW - pad.Horizontal()),
                keel::max(0.0f, cellH - pad.Vertical())
            );

            keel::f32 totalChildrenW = 0.0f;
            keel::u32 numGrandChildren = 0;
            for (Node* gc = child->firstChild; gc != nullptr; gc = gc->nextSibling) {
                const UiTheme& gcTheme = gc->GetTheme(theme);
                Vec2 m{};
                if (gc->measureFn) {
                    m = gc->measureFn(gc, inner.w, data->lastCanvas, gcTheme);
                } else if (!gc->IsLeaf()) {
                    Solver::Measure(gc, data->lastCanvas, gcTheme);
                    m = gc->intrinsicSize;
                } else {
                    m = Vec2(gc->fixedWidth, gc->fixedHeight);
                }
                gc->intrinsicSize = m;
                const keel::f32 gcW = (gc->widthMode == SizeMode::Fixed && gc->fixedWidth > 0.0f)
                    ? gc->fixedWidth
                    : m.x;
                totalChildrenW += (gc->widthMode == SizeMode::Stretch) ? inner.w : gcW;
                ++numGrandChildren;
            }
            if (numGrandChildren > 1) {
                totalChildrenW += child->gap * keel::as<keel::f32>(numGrandChildren - 1);
            }

            keel::f32 curX = inner.x;
            if (child->justify == Justify::Center && totalChildrenW < inner.w) {
                curX += (inner.w - totalChildrenW) * 0.5f;
            } else if (child->justify == Justify::End && totalChildrenW < inner.w) {
                curX += (inner.w - totalChildrenW);
            }

            for (Node* gc = child->firstChild; gc != nullptr; gc = gc->nextSibling) {
                const UiTheme& gcTheme = gc->GetTheme(theme);
                const keel::f32 gcTargetW = (gc->widthMode == SizeMode::Fixed && gc->fixedWidth > 0.0f)
                    ? gc->fixedWidth
                    : gc->intrinsicSize.x;
                const keel::f32 w = (gc->widthMode == SizeMode::Stretch)
                    ? keel::max(0.0f, inner.Right() - curX)
                    : keel::min(gcTargetW, keel::max(0.0f, inner.Right() - curX));
                const keel::f32 gcTargetH = (gc->heightMode == SizeMode::Fixed && gc->fixedHeight > 0.0f)
                    ? gc->fixedHeight
                    : gc->intrinsicSize.y;
                const keel::f32 h = (gc->heightMode == SizeMode::Stretch)
                    ? inner.h
                    : keel::min(gcTargetH, inner.h);
                const keel::f32 y = inner.y + (inner.h - h) * 0.5f;
                gc->computedRect = Rect(curX, y, w, h);
                if (gc->arrangeFn) {
                    gc->arrangeFn(gc, gc->computedRect, gcTheme);
                } else if (!gc->IsLeaf()) {
                    Solver::Arrange(gc, gc->computedRect, gcTheme, data->lastCanvas);
                }
                curX += w + child->gap;
            }
        } else {
            // Direct widget cell (Text, Element, Checkbox, ProgressBar, Button, InputField, Select, etc.)
            const UiTheme& childTheme = child->GetTheme(theme);
            const bool isPlainOrBadgeElement = (child->type == NodeType::Element && child->firstChild == nullptr);
            const bool isTextOrBadge = (child->type == NodeType::Text) || isPlainOrBadgeElement;
            const keel::f32 padX = isTextOrBadge ? 8.0f : 6.0f;
            const keel::f32 padY = isTextOrBadge ? 0.0f : 2.0f;
            const Rect inner(
                cellX + padX,
                cellY + padY,
                keel::max(0.0f, cellW - padX * 2.0f),
                keel::max(0.0f, cellH - padY * 2.0f)
            );

            const Vec2 m = child->measureFn
                ? child->measureFn(child, inner.w, data->lastCanvas, childTheme)
                : Vec2(child->fixedWidth, child->fixedHeight);
            child->intrinsicSize = m;

            Alignment effAlign = data->columns[colIdx].align;
            if (child->type == NodeType::Text && child->align != Alignment::Start) {
                effAlign = child->align;
            } else if (isPlainOrBadgeElement) {
                if (const auto* ep = child->As<ElementPayload>(); ep && ep->opts.align != Alignment::Start) {
                    effAlign = ep->opts.align;
                }
            }

            keel::f32 w = m.x;
            if (isTextOrBadge) {
                w = keel::min(inner.w, m.x);
            } else if (child->widthMode == SizeMode::Fixed && child->fixedWidth > 0.0f) {
                w = keel::min(inner.w, child->fixedWidth);
            } else if (child->widthMode == SizeMode::Stretch) {
                w = inner.w;
            } else {
                w = keel::min(inner.w, m.x);
            }

            const keel::f32 targetH = (child->heightMode == SizeMode::Fixed && child->fixedHeight > 0.0f)
                ? child->fixedHeight
                : m.y;
            const keel::f32 h = (child->heightMode == SizeMode::Stretch)
                ? inner.h
                : keel::min(targetH, inner.h);
            const keel::f32 x = inner.x + (inner.w - w) * AlignToFactor(effAlign);
            const keel::f32 y = inner.y + (inner.h - h) * 0.5f;
            child->computedRect = Rect(x, y, w, h);
            if (child->arrangeFn) {
                child->arrangeFn(child, child->computedRect, childTheme);
            }
        }
    }
}

Rect detail::Table::GetBodyClipRect(
    const Node* node,
    const UiTheme& theme
) {
    if (!node) return {};
    const auto* data = node->As<TableData>();
    if (!data) return node->computedRect;
    if (data->bodyViewportRect.w > 0.0f || data->bodyViewportRect.h > 0.0f) {
        return data->bodyViewportRect;
    }
    TableData tmp = *data;
    ComputeTableRegions(node, tmp, node->computedRect, theme);
    return tmp.bodyViewportRect;
}

void detail::Table::Update(
    Context& ctx,
    Node* node
) {
    if (!node || node->disabled) return;
    auto* data = node->As<TableData>();
    if (!data || !data->state) return;

    const UiTheme& theme = node->GetTheme(ctx.GetTheme());
    ComputeTableRegions(node, *data, node->computedRect, theme);
    const keel::usize knownTotalRows = (data->opts.totalRows > 0)
        ? data->opts.totalRows
        : ((data->emittedRowCount > 0) ? data->emittedRowCount : data->state->prevTotalRows);
    const TableScrollLayout sl = ResolveTableScrollLayout(node, *data, knownTotalRows, theme);

    const Vec2 scrollOff = node->GetScrollOffset();
    data->state->scrollOffset.y = keel::clamp(data->state->scrollOffset.y, 0.0f, sl.maxScrollY);
    data->state->scrollOffset.x = keel::clamp(data->state->scrollOffset.x, 0.0f, sl.maxScrollX);

    if (keel::abs(data->state->scrollOffset.x - scrollOff.x) > 0.01f ||
        keel::abs(data->state->scrollOffset.y - scrollOff.y) > 0.01f) {
        if (node->scroll) {
            node->scroll->offset = data->state->scrollOffset;
        }
        detail::Table::Arrange(node, node->computedRect, theme);
        ctx.InvalidateRect(data->frameRect);
        ctx.RequestRepaint(2);
    }
}

// ============================================================================
// Table::RenderBody & Table::RenderChromeAndScrollbars
// ============================================================================

void detail::Table::RenderBody(
    const Node* node,
    ICanvas& canvas,
    const UiTheme& theme
) {
    if (!node) return;
    const auto* data = node->As<TableData>();
    if (!data || !data->state) return;

    const auto& pal = theme.palette;
    const keel::f32 radius = data->opts.border.radius.has_value()
        ? *data->opts.border.radius
        : theme.GetRadius(node->uiSize);
    const keel::f32 innerRadius = keel::max(0.0f, radius - data->bevelInset);
    const bool solidSelTheme = theme.Painter().GetChromeMetrics(theme).solidSelectionHighlight;

    // 1. Draw outer table surface background via active IStylePainter
    const bool hasOuterFrame = HasOuterSunkenTableFrame(data->opts, theme);
    const Color defaultBodyBg = pal.inputBackground;
    const Color tableBodyHostBg = data->opts.background.IsBackgroundEnabled(true)
        ? theme.ResolveColor(data->opts.background, false, false, node->disabled, defaultBodyBg)
        : defaultBodyBg;
    if (data->opts.background.IsBackgroundEnabled(true)) {
        if (tableBodyHostBg.a > 0) {
            theme.Painter().DrawSurfaceBg(canvas, theme, SurfacePaintParams{
                .rect = data->frameRect,
                .role = hasOuterFrame ? SurfaceRole::Sunken : SurfaceRole::None,
                .radius = radius,
                .explicitRadius = data->opts.border.radius.has_value(),
                .bg = tableBodyHostBg
            });
        }
    }

    // 2. Render virtualized rows & grid lines clipped to innerFrameRect + bodyViewportRect
    if (data->bodyViewportRect.w > 0.0f && data->bodyViewportRect.h > 0.0f) {
        const bool clipRounded = (innerRadius > 0.5f);
        if (clipRounded) {
            canvas.PushRoundedClip(data->innerFrameRect, innerRadius);
        }
        canvas.PushClip(data->bodyViewportRect);

        const keel::f32 bodyFontSize = ResolveTableFontSize(UiText{}, TextRole::BodySmall, node->uiSize, theme);
        const keel::f32 cellPadX = 8.0f;
        const keel::f32 frozenClipW = (data->frozenColCount > 0)
            ? keel::clamp(data->frozenAreaW, 0.0f, keel::max(0.0f, data->bodyViewportRect.w))
            : 0.0f;

        // Draw row backgrounds (selection/hover via IStylePainter, tint, zebra striping)
        const PixelGrid pg = PixelGrid::From(canvas);
        const keel::f32 halfStepDp = pg.UnitStepDp() * 0.5f;
        const Color baseSurf = tableBodyHostBg.WithAlpha(255u);
        const Color stripeBg = baseSurf.IsDarkSurface()
            ? ((baseSurf.RelativeLuminance() < 0.008f) ? baseSurf.Lighten(0.03f) : baseSurf.Lighten(0.02f))
            : baseSurf.Darken(0.024f);
        const Vec2 scrollOff = node->GetScrollOffset();
        const keel::f32 rowNumScrollX = (data->frozenColCount > 0) ? 0.0f : scrollOff.x;
        for (const auto& rowRec : data->state->visibleRows) {
            const keel::usize rIdx = rowRec.rowIndex;
            const keel::f32 rawRowY = data->bodyViewportRect.y + keel::as<keel::f32>(rIdx) * data->rowHeight - scrollOff.y;
            const keel::f32 yTop = pg.SnapEdgeY(rawRowY);
            const keel::f32 yBot = pg.SnapEdgeY(rawRowY + data->rowHeight);
            const Rect rowRect(data->bodyViewportRect.x, yTop, data->bodyViewportRect.w, keel::max(0.0f, yBot - yTop));

            if (!rowRect.Intersects(data->bodyViewportRect)) continue;

            const keel::i32 iRow = keel::as<keel::i32>(rIdx);
            const bool isSelected = data->opts.selectable && HasSelectedRow(data->state->selectedRows, rIdx);
            const bool isHovered = ((data->opts.hoverableRows && (data->hoveredRow == iRow)) ||
                                    rowRec.opts.highlighted ||
                                    (data->highlightedRow == iRow)) && !rowRec.opts.disabled;

            bool usedSolidSelection = false;
            const Color dangerBg = theme.GetSemanticAccent(UiVariant::Danger);
            if (isSelected) {
                usedSolidSelection = theme.Painter().DrawSelectionHighlight(canvas, theme, SelectionPaintParams{
                    .rect = rowRect,
                    .radius = 0.0f,
                    .hovered = isHovered,
                    .selected = true,
                    .disabled = rowRec.opts.disabled,
                    .dangerColor = dangerBg,
                    .hostBg = tableBodyHostBg
                });
            } else if (isHovered) {
                if (solidSelTheme) {
                    canvas.DrawRect(rowRect, theme.ResolveHighlightFill(pal.surfaceHover.WithAlphaF(0.65f), tableBodyHostBg, 10));
                } else {
                    keel::discard(theme.Painter().DrawSelectionHighlight(canvas, theme, SelectionPaintParams{
                        .rect = rowRect,
                        .radius = 0.0f,
                        .hovered = true,
                        .selected = false,
                        .disabled = rowRec.opts.disabled,
                        .dangerColor = dangerBg,
                        .hostBg = tableBodyHostBg
                    }));
                }
            } else if (rowRec.opts.tint.has_value()) {
                const Color tintCol = theme.GetSemanticAccent(*rowRec.opts.tint).WithAlpha(28);
                canvas.DrawRect(rowRect, tintCol);
            } else if (data->opts.striped && (rIdx % 2 == 1)) {
                canvas.DrawRect(rowRect, stripeBg);
            }

            // Optional automatic '#' row number cell (pinned when frozenColumns > 0)
            if (data->opts.showRowNumbers && data->rowNumberColW > 0.0f) {
                char numBuf[24]{};
                const keel::StringRef numStr = keel::format_buf(numBuf, "%zu", rIdx + 1);
                const Rect numRect(
                    data->bodyViewportRect.x - rowNumScrollX + cellPadX * 0.5f,
                    yTop,
                    keel::max(0.0f, data->rowNumberColW - cellPadX),
                    rowRect.h
                );
                canvas.DrawDefaultTextBox(
                    numStr,
                    numRect,
                    bodyFontSize * 0.9f,
                    usedSolidSelection ? pal.accentText : pal.textMuted,
                    1.0f,
                    0.5f
                );
            }
        }

        const keel::usize totalRows = (data->opts.totalRows > 0)
            ? data->opts.totalRows
            : data->emittedRowCount;

        // Pass 2: Draw pixel-aligned horizontal & vertical grid lines after all row fills/stripes
        if (data->opts.gridLines && totalRows > 0) {
            for (const auto& rowRec : data->state->visibleRows) {
                const keel::f32 rawRowY = data->bodyViewportRect.y + keel::as<keel::f32>(rowRec.rowIndex) * data->rowHeight - scrollOff.y;
                const keel::f32 yBot = pg.SnapEdgeY(rawRowY + data->rowHeight);
                if (yBot <= data->bodyViewportRect.y + 0.5f || yBot > data->bodyViewportRect.Bottom() + 0.5f) {
                    continue;
                }
                const keel::f32 lineY = yBot - halfStepDp;
                pg.DrawAlignedLine(
                    canvas,
                    Vec2(data->bodyViewportRect.x, lineY),
                    Vec2(data->bodyViewportRect.Right(), lineY),
                    pal.borderSubtle.WithAlpha(95),
                    1.0f
                );
            }
            if (data->opts.showRowNumbers && data->rowNumberColW > 0.0f) {
                const keel::f32 divX = data->bodyViewportRect.x + data->rowNumberColW - rowNumScrollX;
                if (divX >= data->bodyViewportRect.x && divX <= data->bodyViewportRect.Right()) {
                    const keel::f32 lineX = pg.SnapEdgeX(divX) - halfStepDp;
                    pg.DrawAlignedLine(
                        canvas,
                        Vec2(lineX, data->bodyViewportRect.y),
                        Vec2(lineX, data->bodyViewportRect.Bottom()),
                        pal.borderSubtle.WithAlpha(95),
                        1.0f
                    );
                }
            }
            for (keel::usize s = 0; s < data->frozenColCount; ++s) {
                const keel::f32 divX = data->bodyViewportRect.x + data->slotColX[s] + data->slotColW[s];
                if (divX >= data->bodyViewportRect.x && divX < data->bodyViewportRect.Right() - 0.5f) {
                    const keel::f32 lineX = pg.SnapEdgeX(divX) - halfStepDp;
                    pg.DrawAlignedLine(
                        canvas,
                        Vec2(lineX, data->bodyViewportRect.y),
                        Vec2(lineX, data->bodyViewportRect.Bottom()),
                        pal.borderSubtle.WithAlpha(95),
                        1.0f
                    );
                }
            }
            const keel::f32 scrollLeftBound = data->bodyViewportRect.x + frozenClipW + 0.5f;
            for (keel::usize s = data->firstVisibleCol; s < data->endVisibleCol; ++s) {
                const keel::f32 divX = data->bodyViewportRect.x + data->slotColX[s] + data->slotColW[s] - scrollOff.x;
                if (divX > scrollLeftBound && divX < data->bodyViewportRect.Right() - 0.5f) {
                    const keel::f32 lineX = pg.SnapEdgeX(divX) - halfStepDp;
                    pg.DrawAlignedLine(
                        canvas,
                        Vec2(lineX, data->bodyViewportRect.y),
                        Vec2(lineX, data->bodyViewportRect.Bottom()),
                        pal.borderSubtle.WithAlpha(85),
                        1.0f
                    );
                }
            }
        }

        // Render lightweight zero-Node `table.TextCell(...)` entries (scrollable first, then frozen on top)
        if (!data->state->textCells.empty() && data->resolvedColX && data->resolvedColW) {
            auto renderTextCellsPass = [&](bool renderFrozen) {
                for (const auto& tc : data->state->textCells) {
                    if (tc.colIndex >= data->columnCount || tc.text.empty()) continue;
                    const keel::usize vSlot = data->visSlotOf ? data->visSlotOf[tc.colIndex] : tc.colIndex;
                    const bool isFrozen = (vSlot < data->frozenColCount);
                    if (isFrozen != renderFrozen) continue;
                    if (!isFrozen && (vSlot < data->firstVisibleCol || vSlot >= data->endVisibleCol)) continue;

                    const keel::f32 colX = data->bodyViewportRect.x + data->resolvedColX[tc.colIndex] - (isFrozen ? 0.0f : scrollOff.x);
                    const keel::f32 colW = data->resolvedColW[tc.colIndex];
                    const keel::f32 rowY = data->bodyViewportRect.y + keel::as<keel::f32>(tc.rowIndex) * data->rowHeight - scrollOff.y;
                    const Rect textRect(
                        colX + cellPadX,
                        rowY,
                        keel::max(0.0f, colW - cellPadX * 2.0f),
                        data->rowHeight
                    );
                    if (textRect.w <= 2.0f || !textRect.Intersects(data->bodyViewportRect)) continue;

                    const keel::f32 fs = ResolveTableFontSize(tc.text, TextRole::BodySmall, node->uiSize, theme);
                    const bool rowSel = data->opts.selectable && HasSelectedRow(data->state->selectedRows, tc.rowIndex);
                    const bool rowHov = ((data->opts.hoverableRows && (data->hoveredRow == keel::as<keel::i32>(tc.rowIndex))) ||
                                         tc.rowHighlighted ||
                                         (data->highlightedRow == keel::as<keel::i32>(tc.rowIndex))) && !tc.rowDisabled;
                    const bool effDis = node->disabled || tc.rowDisabled;
                    const Color rawTxtCol = theme.ResolveTextColor(tc.text, UiVariant::Default, effDis, rowHov, rowSel);
                    Color txtCol = rawTxtCol;
                    if (solidSelTheme && rowSel) {
                        const bool autoDerivedSingle = tc.text.color.normal.has_value() &&
                            tc.text.color.active.has_value() &&
                            (*tc.text.color.active == StateColor::DarkenColor(*tc.text.color.normal));
                        if (!tc.text.color.active.has_value() || autoDerivedSingle ||
                            Color::ContrastRatio(rawTxtCol, pal.accent) < 4.5f) {
                            txtCol = effDis ? pal.accentText.WithAlphaF(theme.disabledOpacity) : pal.accentText;
                        }
                    }
                    const Alignment effAlign = tc.opts.align.value_or(data->columns[tc.colIndex].align);
                    const auto truncated = TextUtil::TruncateWithEllipsis(tc.text.text, textRect.w, fs, &canvas);
                    canvas.DrawDefaultTextBox(truncated, textRect, fs, txtCol, AlignToFactor(effAlign), 0.5f);
                }
            };

            if (frozenClipW > 0.0f) {
                canvas.PushClip(Rect(
                    data->bodyViewportRect.x + frozenClipW,
                    data->bodyViewportRect.y,
                    keel::max(0.0f, data->bodyViewportRect.w - frozenClipW),
                    data->bodyViewportRect.h
                ));
                renderTextCellsPass(false);
                canvas.PopClip();

                canvas.PushClip(Rect(
                    data->bodyViewportRect.x,
                    data->bodyViewportRect.y,
                    frozenClipW,
                    data->bodyViewportRect.h
                ));
                renderTextCellsPass(true);
                canvas.PopClip();
            } else {
                renderTextCellsPass(false);
            }
        }

        // Draw centered empty-state placeholder when dataset is empty
        if (totalRows == 0 && !data->opts.emptyText.empty()) {
            const Rect bodyArea(
                data->bodyViewportRect.x,
                data->bodyViewportRect.y,
                keel::max(0.0f, data->bodyViewportRect.w - data->scrollbarGutterW),
                keel::max(0.0f, data->bodyViewportRect.h - data->scrollbarGutterH)
            );
            detail::EmptyState::Paint(canvas, bodyArea, theme, data->opts.emptyText, node->disabled);
        }

        // Draw full-height vertical resize guide line when hovering or dragging a column divider
        const keel::i32 activeDivCol = (data->state->resizingCol >= 0)
            ? data->state->resizingCol
            : data->hoveredDividerCol;
        if (activeDivCol >= 0 && keel::as<keel::usize>(activeDivCol) < data->columnCount) {
            const keel::usize colIdx = keel::as<keel::usize>(activeDivCol);
            const keel::usize vSlot = data->visSlotOf ? data->visSlotOf[colIdx] : colIdx;
            const bool divFrozen = (vSlot < data->frozenColCount);
            const keel::f32 guideX = keel::clamp(
                keel::floor(data->bodyViewportRect.x + data->resolvedColX[colIdx] + data->resolvedColW[colIdx] - (divFrozen ? 0.0f : scrollOff.x)) + 0.5f,
                data->bodyViewportRect.x + 1.0f,
                data->bodyViewportRect.Right() - 1.5f
            );
            const Color guideCol = (data->state->resizingCol >= 0)
                ? pal.accent.WithAlpha(210)
                : pal.accent.WithAlpha(110);
            canvas.DrawLine(
                Vec2(guideX, data->bodyViewportRect.y),
                Vec2(guideX, data->bodyViewportRect.Bottom()),
                guideCol,
                (data->state->resizingCol >= 0) ? 1.5f : 1.0f
            );
        }

        canvas.PopClip();
        if (clipRounded) {
            canvas.PopClip();
        }
    }
}

void detail::Table::RenderChromeAndScrollbars(
    const Node* node,
    ICanvas& canvas,
    const UiTheme& theme
) {
    if (!node) return;
    const auto* data = node->As<TableData>();
    if (!data || !data->state) return;

    const auto& pal = theme.palette;
    const keel::f32 radius = data->opts.border.radius.has_value()
        ? *data->opts.border.radius
        : theme.GetRadius(node->uiSize);
    const keel::f32 innerRadius = keel::max(0.0f, radius - data->bevelInset);
    const keel::f32 cellPadX = 8.0f;

    const bool clipRounded = (innerRadius > 0.5f);
    if (clipRounded) {
        canvas.PushRoundedClip(data->innerFrameRect, innerRadius);
    }

    // 1. Render sticky column header bar (scrollable + frozen columns via IStylePainter::DrawTableHeaderCell)
    const Vec2 scrollOff = node->GetScrollOffset();
    const keel::f32 headerFrozenClipW = (data->frozenColCount > 0)
        ? keel::clamp(data->frozenAreaW, 0.0f, keel::max(0.0f, data->headerRect.w))
        : 0.0f;

    const Color barBg = (theme.mode == ThemeMode::Light) ? pal.surface : pal.surfaceElevated;
    if (data->opts.stickyHeader && data->headerRect.w > 0.0f && data->headerRect.h > 0.0f) {
        canvas.PushClip(data->headerRect);
        canvas.DrawRect(data->headerRect, barBg);

        const keel::f32 headerFontSize = ResolveTableFontSize(UiText{}, TextRole::LabelMedium, node->uiSize, theme);

        auto drawRowNumHeader = [&](keel::f32 x) {
            const Rect cellRect(x, data->headerRect.y, data->rowNumberColW, data->headerRect.h);
            if (!cellRect.Intersects(data->headerRect)) return;
            theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                .rect = cellRect,
                .hovered = false,
                .pressed = false,
                .sorted = false,
                .sortable = false,
                .dividerActive = false,
                .showRightDivider = true,
                .isFrozenSeam = false
            });
            const Rect numHdrRect(
                x + cellPadX * 0.5f,
                data->headerRect.y,
                keel::max(0.0f, data->rowNumberColW - cellPadX),
                data->headerRect.h
            );
            canvas.DrawDefaultTextBox("#", numHdrRect, headerFontSize, pal.textMuted, 1.0f, 0.5f);
        };

        auto drawHeaderCol = [&](keel::usize i, keel::f32 colX, bool isFrozenSeam) {
            const auto& col = data->columns[i];
            const keel::f32 colW = data->resolvedColW[i];
            const Rect colHdrRect(colX, data->headerRect.y, colW, data->headerRect.h);
            if (!colHdrRect.Intersects(data->headerRect)) return;

            const keel::i32 iCol = keel::as<keel::i32>(i);
            const bool isHovered = (data->hoveredHeaderCol == iCol) && col.sortable;
            const bool isPressed = (data->pressedHeaderCol == iCol) && col.sortable;
            const bool isSorted = (data->state->sortColumn == iCol) &&
                                  (data->state->sortDirection != TableSortDirection::None);
            const bool dividerActive = (data->state->resizingCol == iCol) ||
                                       (data->hoveredDividerCol == iCol);

            theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                .rect = colHdrRect,
                .hovered = isHovered,
                .pressed = isPressed,
                .sorted = isSorted,
                .sortable = col.sortable,
                .dividerActive = dividerActive,
                .showRightDivider = true,
                .isFrozenSeam = isFrozenSeam
            });

            const keel::f32 pressShift = theme.Painter().GetButtonContentOffset(theme, isPressed, false, node->disabled);
            const Vec2 pressOff(pressShift, pressShift);

            const keel::f32 sortArrowReserve = col.sortable ? 14.0f : 0.0f;
            Rect titleRect(
                colX + cellPadX + pressOff.x,
                data->headerRect.y + pressOff.y,
                keel::max(0.0f, colW - cellPadX * 2.0f - sortArrowReserve),
                data->headerRect.h
            );

            const Color titleCol = isSorted ? pal.accent : pal.textSecondary;
            const keel::f32 colFontSize = ResolveTableFontSize(col.title, TextRole::LabelMedium, node->uiSize, theme);
            if (col.icon.IsValid()) {
                const keel::f32 iconSz = keel::max(10.0f, keel::round(colFontSize * 1.15f));
                const Rect iconRect(
                    titleRect.x,
                    data->headerRect.y + (data->headerRect.h - iconSz) * 0.5f + pressOff.y,
                    iconSz,
                    iconSz
                );
                col.icon.Draw(canvas, iconRect, titleCol);
                titleRect.x += iconSz + 5.0f;
                titleRect.w = keel::max(0.0f, titleRect.w - (iconSz + 5.0f));
            }

            if (!col.title.empty() && titleRect.w > 2.0f) {
                const Color resolvedTitleCol = isSorted
                    ? titleCol
                    : theme.ResolveColor(col.title.color, isHovered, isPressed, node->disabled, titleCol);
                const auto truncated = TextUtil::TruncateWithEllipsis(
                    col.title.text,
                    titleRect.w,
                    colFontSize,
                    &canvas
                );
                canvas.DrawDefaultTextBox(
                    truncated,
                    titleRect,
                    colFontSize,
                    resolvedTitleCol,
                    AlignToFactor(col.align),
                    0.5f
                );
            }

            // Draw sort indicator chevron/triangle
            if (col.sortable) {
                const keel::f32 arrowCx = colX + colW - cellPadX - 4.0f + pressOff.x;
                const keel::f32 arrowCy = data->headerRect.Center().y + pressOff.y;
                const keel::f32 s = 3.5f;
                if (isSorted) {
                    if (data->state->sortDirection == TableSortDirection::Ascending) {
                        canvas.DrawLine(Vec2(arrowCx - s, arrowCy + s * 0.5f), Vec2(arrowCx, arrowCy - s * 0.6f), pal.accent, 1.6f);
                        canvas.DrawLine(Vec2(arrowCx, arrowCy - s * 0.6f), Vec2(arrowCx + s, arrowCy + s * 0.5f), pal.accent, 1.6f);
                    } else {
                        canvas.DrawLine(Vec2(arrowCx - s, arrowCy - s * 0.5f), Vec2(arrowCx, arrowCy + s * 0.6f), pal.accent, 1.6f);
                        canvas.DrawLine(Vec2(arrowCx, arrowCy + s * 0.6f), Vec2(arrowCx + s, arrowCy - s * 0.5f), pal.accent, 1.6f);
                    }
                } else if (isHovered) {
                    // Subtle dual-chevron hint on hover
                    const Color hintCol = pal.textMuted.WithAlpha(160);
                    canvas.DrawLine(Vec2(arrowCx - s * 0.8f, arrowCy - 1.5f), Vec2(arrowCx, arrowCy - s), hintCol, 1.2f);
                    canvas.DrawLine(Vec2(arrowCx, arrowCy - s), Vec2(arrowCx + s * 0.8f, arrowCy - 1.5f), hintCol, 1.2f);
                    canvas.DrawLine(Vec2(arrowCx - s * 0.8f, arrowCy + 1.5f), Vec2(arrowCx, arrowCy + s), hintCol, 1.2f);
                    canvas.DrawLine(Vec2(arrowCx, arrowCy + s), Vec2(arrowCx + s * 0.8f, arrowCy + 1.5f), hintCol, 1.2f);
                }
            }
        };

        // 1a. Scrollable header columns (clipped to [frozenClipW .. headerRect.Right()])
        const bool hasFrozenHdr = (headerFrozenClipW > 0.0f);
        if (hasFrozenHdr) {
            canvas.PushClip(Rect(
                data->headerRect.x + headerFrozenClipW,
                data->headerRect.y,
                keel::max(0.0f, data->headerRect.w - headerFrozenClipW),
                data->headerRect.h
            ));
        }

        if (!hasFrozenHdr && data->opts.showRowNumbers && data->rowNumberColW > 0.0f) {
            drawRowNumHeader(data->headerRect.x - scrollOff.x);
        }
        for (keel::usize s = data->firstVisibleCol; s < data->endVisibleCol; ++s) {
            const keel::usize colIdx = data->state->colOrder[s];
            drawHeaderCol(colIdx, data->headerRect.x + data->slotColX[s] - scrollOff.x, false);
        }
        const keel::f32 colsEndX = keel::max(
            data->headerRect.x + headerFrozenClipW,
            data->headerRect.x + data->totalColumnsW - scrollOff.x
        );
        if (colsEndX < data->headerRect.Right() - 0.5f) {
            theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                .rect = Rect(colsEndX, data->headerRect.y, data->headerRect.Right() - colsEndX, data->headerRect.h),
                .hovered = false,
                .pressed = false,
                .sorted = false,
                .sortable = false,
                .dividerActive = false,
                .showRightDivider = false,
                .isFrozenSeam = false
            });
        }

        if (hasFrozenHdr) {
            canvas.PopClip();

            // 1b. Frozen header columns pinned on the left
            canvas.PushClip(Rect(data->headerRect.x, data->headerRect.y, headerFrozenClipW, data->headerRect.h));
            if (data->opts.showRowNumbers && data->rowNumberColW > 0.0f) {
                drawRowNumHeader(data->headerRect.x);
            }
            for (keel::usize s = 0; s < data->frozenColCount; ++s) {
                const keel::usize colIdx = data->state->colOrder[s];
                drawHeaderCol(colIdx, data->headerRect.x + data->slotColX[s], (s + 1 == data->frozenColCount));
            }
            canvas.PopClip();
        }

        // Render column drag-reorder insertion indicator & translucent floating header preview
        if (data->state->draggingHeaderSlot >= 0 && keel::as<keel::usize>(data->state->draggingHeaderSlot) < data->columnCount) {
            const keel::usize srcSlot = keel::as<keel::usize>(data->state->draggingHeaderSlot);
            const keel::usize srcCol = data->state->colOrder[srcSlot];
            const bool srcFrozen = (srcSlot < data->frozenColCount);
            if (data->state->dropTargetSlot >= 0) {
                const keel::usize dstSlot = keel::as<keel::usize>(data->state->dropTargetSlot);
                keel::f32 insX = data->headerRect.x;
                if (dstSlot < data->columnCount) {
                    insX = data->headerRect.x + data->slotColX[dstSlot] - (srcFrozen ? 0.0f : scrollOff.x);
                } else if (data->columnCount > 0) {
                    const keel::usize last = data->columnCount - 1;
                    insX = data->headerRect.x + data->slotColX[last] + data->slotColW[last] - (srcFrozen ? 0.0f : scrollOff.x);
                }
                insX = keel::clamp(insX, data->headerRect.x + 1.0f, data->headerRect.Right() - 1.5f);
                canvas.DrawLine({insX, data->headerRect.y}, {insX, data->headerRect.Bottom()}, pal.accent, 2.5f);
            }
            const keel::f32 ghostW = keel::clamp(data->slotColW[srcSlot], 48.0f, 220.0f);
            const keel::f32 ghostX = keel::clamp(data->dragHeaderMouseX - ghostW * 0.5f, data->headerRect.x, keel::max(data->headerRect.x, data->headerRect.Right() - ghostW));
            const Rect ghostRect(ghostX, data->headerRect.y + 2.0f, ghostW, keel::max(4.0f, data->headerRect.h - 4.0f));
            canvas.DrawRoundRect(ghostRect, 4.0f, pal.surfaceElevated.WithAlpha(220), pal.accent, 1.0f);
            if (!data->columns[srcCol].title.empty()) {
                canvas.DrawTextBox(
                    data->columns[srcCol].title.text,
                    ghostRect.Inset(cellPadX, 0.0f),
                    headerFontSize,
                    pal.textPrimary,
                    0.5f,
                    0.5f
                );
            }
        }

        // Bottom separator line under sticky header
        const PixelGrid pgHdr = PixelGrid::From(canvas);
        const keel::f32 hdrBotY = data->headerRect.Bottom() - pgHdr.UnitStepDp() * 0.5f;
        pgHdr.DrawAlignedLine(
            canvas,
            Vec2(data->headerRect.x, hdrBotY),
            Vec2(data->headerRect.Right(), hdrBotY),
            pal.border,
            1.0f
        );
        canvas.PopClip();
    }

    // 1c. Frozen column vertical seam & subtle right drop shadow across header + body
    if (data->frozenColCount > 0) {
        const keel::f32 maxFrozenW = keel::max(0.0f, data->bodyViewportRect.w - data->scrollbarGutterW);
        const keel::f32 seamW = keel::clamp(data->frozenAreaW, 0.0f, maxFrozenW);
        if (seamW > 0.5f && seamW < maxFrozenW - 0.5f) {
            const PixelGrid pgSeam = PixelGrid::From(canvas);
            const keel::i32 seamStep = pgSeam.UnitStepPx();
            const keel::f32 seamStepDp = pgSeam.PxToDp(seamStep);
            const keel::f32 seamTop = (data->opts.stickyHeader && data->headerRect.h > 0.0f)
                ? data->headerRect.y
                : data->bodyViewportRect.y;
            const keel::f32 seamBottom = keel::max(seamTop, data->bodyViewportRect.Bottom() - data->scrollbarGutterH);
            const keel::f32 seamX = pgSeam.SnapLineCenterX(data->bodyViewportRect.x + seamW, seamStep);
            canvas.DrawLine(
                Vec2(seamX, seamTop),
                Vec2(seamX, seamBottom),
                pal.borderHover,
                seamStepDp
            );
            if (scrollOff.x > 0.5f && seamBottom > seamTop) {
                const keel::f32 shadowBaseX = seamX + seamStepDp * 0.5f;
                const keel::f32 shadowH = seamBottom - seamTop;
                const keel::f32 maxShadowW = keel::max(0.0f, data->bodyViewportRect.x + maxFrozenW - shadowBaseX);
                static constexpr keel::StaticArray<keel::u8, 4> kShadowAlphas = {42u, 26u, 14u, 6u};
                for (keel::usize s = 0; s < kShadowAlphas.size(); ++s) {
                    if (keel::as<keel::f32>(s) >= maxShadowW) break;
                    canvas.DrawRect(
                        Rect(shadowBaseX + keel::as<keel::f32>(s), seamTop, 1.0f, shadowH),
                        Color(0, 0, 0, kShadowAlphas[s])
                    );
                }
            }
        }
    }

    // 2. Render optional footer bar (showing visible rows / total rows + custom footerText)
    if (data->footerRect.w > 0.0f && data->footerRect.h > 0.0f) {
        const PixelGrid pgFtr = PixelGrid::From(canvas);
        canvas.PushClip(data->footerRect);
        canvas.DrawRect(data->footerRect, barBg);
        const keel::f32 topY = data->footerRect.y + pgFtr.UnitStepDp() * 0.5f;
        pgFtr.DrawAlignedLine(
            canvas,
            Vec2(data->footerRect.x, topY),
            Vec2(data->footerRect.Right(), topY),
            pal.borderSubtle,
            1.0f
        );

        const keel::f32 footerFontSize = ResolveTableFontSize(UiText{}, TextRole::LabelSmall, node->uiSize, theme);
        const keel::usize totalRows = (data->opts.totalRows > 0)
            ? data->opts.totalRows
            : data->emittedRowCount;

        char summaryBuf[96]{};
        keel::StringRef summaryStr{"0 rows"};
        if (totalRows > 0) {
            const keel::usize dispFirst = keel::min(totalRows, data->firstVisibleRow + 1);
            const keel::usize dispLast = keel::min(totalRows, data->endVisibleRow);
            const keel::usize selCount = data->state->selectedRows.size();
            if (selCount > 1) {
                summaryStr = keel::format_buf(
                    summaryBuf,
                    "Rows %zu..%zu of %zu  |  Selected: %zu rows",
                    dispFirst,
                    dispLast,
                    totalRows,
                    selCount
                );
            } else if (data->state->selectedRow >= 0) {
                summaryStr = keel::format_buf(
                    summaryBuf,
                    "Rows %zu..%zu of %zu  |  Selected: #%d",
                    dispFirst,
                    dispLast,
                    totalRows,
                    data->state->selectedRow + 1
                );
            } else {
                summaryStr = keel::format_buf(
                    summaryBuf,
                    "Rows %zu..%zu of %zu",
                    dispFirst,
                    dispLast,
                    totalRows
                );
            }
        }

        const Rect leftRect(
            data->footerRect.x + cellPadX,
            data->footerRect.y,
            keel::max(0.0f, data->footerRect.w * 0.6f - cellPadX),
            data->footerRect.h
        );
        canvas.DrawTextBox(summaryStr, leftRect, footerFontSize, pal.textMuted, 0.0f, 0.5f);

        if (!data->opts.footerText.empty()) {
            const Rect rightRect(
                data->footerRect.x + data->footerRect.w * 0.4f,
                data->footerRect.y,
                keel::max(0.0f, data->footerRect.w * 0.6f - cellPadX),
                data->footerRect.h
            );
            const keel::f32 customFooterFont = ResolveTableFontSize(data->opts.footerText, TextRole::LabelSmall, node->uiSize, theme);
            canvas.DrawTextBox(
                data->opts.footerText.text,
                rightRect,
                customFooterFont,
                theme.ResolveTextColor(data->opts.footerText, pal.textSecondary, node->disabled),
                1.0f,
                0.5f
            );
        }
        canvas.PopClip();
    }

    // 3. Render vertical & horizontal scrollbars on the body viewport
    const ScrollData* sd = node->scroll;
    const VisibilityPolicy sbPol = sd ? sd->policy : VisibilityPolicy::Auto;
    const Vec2 scrollContent = node->GetScrollContentSize();
    const keel::f32 visibleColsW = keel::max(0.0f, data->bodyViewportRect.w - data->scrollbarGutterW);
    const keel::f32 visibleRowsH = keel::max(0.0f, data->bodyViewportRect.h - data->scrollbarGutterH);
    const bool showV = (sbPol == VisibilityPolicy::Always) ||
        (sbPol == VisibilityPolicy::Auto &&
         scrollContent.y > visibleRowsH + 0.5f);
    const bool showH = (sbPol == VisibilityPolicy::Always) ||
        (sbPol == VisibilityPolicy::Auto &&
         scrollContent.x > visibleColsW + 0.5f);

    const ScrollbarMetrics& sm = theme.GetScrollbar(node->uiSize);
    const keel::f32 cornerReserve = (showV && showH) ? (sm.trackWidth + sm.margin) : 0.0f;

    if (showV) {
        detail::ScrollArea::RenderAxisScrollbar(
            canvas,
            data->bodyViewportRect,
            scrollContent.y + data->scrollbarGutterH,
            scrollOff.y,
            false,
            sd ? sd->hoveredY : false,
            sd ? sd->activeY : false,
            node->uiSize,
            theme,
            cornerReserve,
            sd ? sd->partHoveredY : 0u,
            sd ? sd->partPressedY : 0u
        );
    }
    if (showH) {
        detail::ScrollArea::RenderAxisScrollbar(
            canvas,
            data->bodyViewportRect,
            scrollContent.x + data->scrollbarGutterW,
            scrollOff.x,
            true,
            sd ? sd->hoveredX : false,
            sd ? sd->activeX : false,
            node->uiSize,
            theme,
            cornerReserve,
            sd ? sd->partHoveredX : 0u,
            sd ? sd->partPressedX : 0u
        );
    }
    if (showV && showH) {
        const Rect cornerRect(
            data->bodyViewportRect.Right() - sm.trackWidth - sm.margin,
            data->bodyViewportRect.Bottom() - sm.trackWidth - sm.margin,
            sm.trackWidth,
            sm.trackWidth
        );
        theme.Painter().DrawScrollbarCorner(canvas, theme, cornerRect);
    }

    if (clipRounded) {
        canvas.PopClip();
    }

    // 4. Outer surface frame / 3D sunken bevel via active IStylePainter
    const keel::f32 bw = EffectiveTableBorderWidth(data->opts, theme);
    if (bw > 0.0f) {
        const Color borderCol = (data->state->resizingCol >= 0)
            ? pal.accent
            : theme.ResolveColor(data->opts.border.color, false, false, node->disabled, pal.border);
        if (borderCol.a > 0) {
            theme.Painter().DrawSurfaceFrame(canvas, theme, SurfacePaintParams{
                .rect = data->frameRect,
                .role = SurfaceRole::Sunken,
                .radius = radius,
                .explicitRadius = data->opts.border.radius.has_value(),
                .border = borderCol,
                .borderWidth = bw,
                .explicitBorder = data->opts.border.HasExplicitStroke()
            });
        }
    }
}

} // namespace guikit
