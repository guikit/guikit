#include "guikit/views/data_grid.hpp"

#include "guikit/display/canvas_widget.hpp"
#include "guikit/display/empty_state.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/overlays/popover.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/bits.h"
#include "keel/format.h"
#include "keel/hash.h"
#include "keel/math.h"
#include "keel/memory.h"

namespace guikit {

namespace {

[[nodiscard]] keel::f32 AlignmentToFactor(Alignment align) noexcept {
    switch (align) {
        case Alignment::Center: return 0.5f;
        case Alignment::End:    return 1.0f;
        case Alignment::Start:
        default:                return 0.0f;
    }
}

[[nodiscard]] ScrollbarGeometry ComputeNormalizedScrollbar(
    Rect viewport,
    keel::f64 totalUnits,
    keel::f64 visibleUnits,
    keel::f64 scrollUnits,
    bool isHorizontal,
    const ScrollbarMetrics& metrics,
    const ScrollbarStyleTokens& style,
    keel::f32 cornerReserve
) noexcept {
    if (totalUnits <= visibleUnits + 0.01) {
        return {};
    }
    const keel::f32 viewLen = isHorizontal ? viewport.w : viewport.h;
    if (viewLen <= 0.0f) {
        return {};
    }
    const keel::f64 maxScrollUnits = keel::max(0.0, totalUnits - visibleUnits);
    const keel::f64 ratio = (maxScrollUnits > 0.0)
        ? keel::clamp(scrollUnits / maxScrollUnits, 0.0, 1.0)
        : 0.0;
    const keel::f64 rawScale = totalUnits / keel::max(1.0, visibleUnits);
    const keel::f64 cappedScale = keel::min(rawScale, 16384.0);
    const keel::f32 contentLen = keel::max(
        viewLen + 1.0f,
        keel::as<keel::f32>(keel::as<keel::f64>(viewLen) * cappedScale)
    );
    const keel::f32 scrollPx = keel::as<keel::f32>(
        ratio * keel::as<keel::f64>(keel::max(0.0f, contentLen - viewLen))
    );
    return Scrollbar::ComputeAxis(
        viewport,
        contentLen,
        scrollPx,
        isHorizontal,
        metrics,
        style,
        cornerReserve
    );
}

[[nodiscard]] keel::StringRef CopyStrToArena(keel::Arena& arena, keel::StringRef src) {
    if (src.empty()) {
        return {};
    }
    char* dst = static_cast<char*>(arena.alloc(src.size(), 1u));
    if (dst == nullptr) {
        return src;
    }
    keel::mem_copy(dst, src.data(), src.size());
    return keel::StringRef(dst, src.size());
}

struct DataGridDrawColInfo {
    keel::f32 width = 92.0f;
    keel::StringRef title{};
    keel::StringRef subtitle{};
    bool accentHighlight = false;
    Alignment titleAlign = Alignment::End;
};

struct DataGridDrawRowInfo {
    keel::StringRef label{};
    bool customName = false;
};

struct DataGridDrawSnapshot {
    keel::u64 totalRows = 0u;
    keel::u64 totalCols = 0u;
    keel::f32 rowH = 24.0f;
    keel::f32 colHdrH = 26.0f;
    keel::f32 gutterW = 54.0f;
    keel::f32 sbGutter = 0.0f;
    keel::f32 defaultColWidth = 92.0f;
    keel::f64 scrollRow = 0.0;
    keel::f64 scrollCol = 0.0;
    keel::f64 estVisCols = 1.0;
    keel::f64 totalColWidthKnown = 0.0;
    bool hasCustomColWidths = false;
    bool totalColWidthComplete = false;
    bool needV = false;
    bool needH = false;
    bool resizingCol = false;
    keel::u64 resizeColIdx = 0u;
    bool twoLineColHeader = false;
    bool renderOuterBorder = true;
    bool drawOuterFrame = true;
    keel::f32 frameInset = 0.0f;
    bool zebraStripes = true;
    keel::StringRef cornerText{};
    keel::StringRef emptyText{};

    bool hasSelection = false;
    keel::u64 selAnchorRow = 0u;
    keel::u64 selAnchorCol = 0u;
    keel::u64 selActiveRow = 0u;
    keel::u64 selActiveCol = 0u;

    keel::u64 firstRow = 0u;
    keel::u64 rowCountSnap = 0u;
    keel::f32 rowSubOff = 0.0f;
    keel::u64 firstCol = 0u;
    keel::u64 colCountSnap = 0u;
    keel::f32 colSubOff = 0.0f;

    DataGridDrawColInfo* cols = nullptr;
    DataGridDrawRowInfo* rows = nullptr;
    DataGridCellView* cells = nullptr;

    ScrollbarState vscroll{};
    ScrollbarState hscroll{};
};

void UpdateAxisScrollbar(
    Context& ui,
    Id ownerId,
    Rect viewport,
    keel::f64 totalUnits,
    keel::f64 visibleUnits,
    keel::f64& ioScrollUnits,
    keel::f64& ioDragStartUnits,
    ScrollbarState& ioState,
    bool isHorizontal,
    const ScrollbarMetrics& metrics,
    const ScrollbarStyleTokens& style,
    keel::f32 cornerReserve
) noexcept {
    const keel::f64 maxUnits = keel::max(0.0, totalUnits - visibleUnits);
    ioScrollUnits = keel::clamp(ioScrollUnits, 0.0, maxUnits);

    ScrollbarGeometry geom = ComputeNormalizedScrollbar(
        viewport, totalUnits, visibleUnits, ioScrollUnits, isHorizontal, metrics, style, cornerReserve
    );
    if (!geom.visible) {
        ioState.dragging = false;
        ioState.hovered = false;
        ioState.hoveredPart = ScrollbarPart::None;
        ioState.pressedPart = ScrollbarPart::None;
        return;
    }

    const Vec2 mouse = ui.GetMousePos();
    const keel::f32 mouseAxis = isHorizontal ? mouse.x : mouse.y;
    const bool overStart = geom.hasButtons && geom.startButtonRect.Contains(mouse);
    const bool overEnd = geom.hasButtons && geom.endButtonRect.Contains(mouse);
    const bool overThumb = !overStart && !overEnd && geom.hitThumbRect.Contains(mouse);
    const bool overTrack = geom.hitTrackRect.Contains(mouse);
    ioState.hovered = overStart || overEnd || overThumb || overTrack;

    if (overStart)      ioState.hoveredPart = ScrollbarPart::StartButton;
    else if (overEnd)   ioState.hoveredPart = ScrollbarPart::EndButton;
    else if (overThumb) ioState.hoveredPart = ScrollbarPart::Thumb;
    else if (overTrack) ioState.hoveredPart = ScrollbarPart::Track;
    else                ioState.hoveredPart = ScrollbarPart::None;

    const keel::f64 now = ui.GetCurrentTime();
    if (ioState.dragging) {
        if (ui.IsMouseDown()) {
            ioState.pressedPart = ScrollbarPart::Thumb;
            if (geom.travel > 0.5f) {
                const keel::f64 deltaPx = keel::as<keel::f64>(mouseAxis - ioState.dragStartMouse);
                const keel::f64 fracDelta = deltaPx / keel::as<keel::f64>(geom.travel);
                ioScrollUnits = keel::clamp(
                    ioDragStartUnits + fracDelta * maxUnits,
                    0.0,
                    maxUnits
                );
                ui.RequestRepaint(1);
            }
        } else {
            ioState.dragging = false;
            ioState.pressedPart = ScrollbarPart::None;
            if (ui.GetActiveId() == ownerId) ui.SetActiveId(Id::Null());
            ui.ConsumeMouseClick();
        }
        return;
    }

    if (ui.IsMouseClicked() && overTrack) {
        if (overStart) {
            ioScrollUnits = keel::max(0.0, ioScrollUnits - 1.0);
            ioState.pressedPart = ScrollbarPart::StartButton;
            ioState.nextRepeatSec = now + 0.30;
        } else if (overEnd) {
            ioScrollUnits = keel::min(maxUnits, ioScrollUnits + 1.0);
            ioState.pressedPart = ScrollbarPart::EndButton;
            ioState.nextRepeatSec = now + 0.30;
        } else if (overThumb) {
            ioState.dragging = true;
            ioState.pressedPart = ScrollbarPart::Thumb;
            ioState.dragStartMouse = mouseAxis;
            ioDragStartUnits = ioScrollUnits;
            ioState.dragStartScroll = keel::as<keel::f32>(ioScrollUnits);
            if (ownerId.IsValid()) ui.SetActiveId(ownerId);
        } else {
            const keel::f32 thumbStart = isHorizontal ? geom.thumbRect.x : geom.thumbRect.y;
            const keel::f32 thumbEnd = isHorizontal ? geom.thumbRect.Right() : geom.thumbRect.Bottom();
            const keel::f64 pageStep = keel::max(1.0, visibleUnits * 0.85);
            if (mouseAxis < thumbStart) {
                ioScrollUnits = keel::max(0.0, ioScrollUnits - pageStep);
            } else if (mouseAxis > thumbEnd) {
                ioScrollUnits = keel::min(maxUnits, ioScrollUnits + pageStep);
            }
        }
        ui.ConsumeMouseClick();
        ui.RequestRepaint(2);
    }
}

[[nodiscard]] keel::f32 ComputeInlineEditorWidth(
    Context& ui,
    keel::f32 cellW,
    keel::f32 minColWidth,
    keel::StringRef text
) noexcept {
    const keel::f32 minW = keel::max(cellW, minColWidth);
    const keel::f32 maxW = keel::max(minW, 340.0f);
    const InputFieldOptions measureOpts{
        .size = UiSize::Xs,
        .width = SizeMode::Fit,
        .minWidth = minW,
        .maxWidth = maxW
    };
    return detail::InputField::Measure(
        text,
        measureOpts,
        UiSize::Xs,
        ui.GetCanvas(),
        ui.GetTheme()
    ).x;
}

} // namespace

keel::f32 DataGrid::MeasureMonoCharPx(ICanvas* canvas, keel::f32 fallback) noexcept {
    if (canvas != nullptr) {
        const keel::f32 m = canvas->MeasureTextStyled("0", 12.0f, FontStyle::Monospace).x;
        if (m > 2.0f && m < 64.0f) {
            return m;
        }
    }
    return (fallback > 2.0f) ? fallback : 7.2f;
}

keel::f32 DataGrid::ComputeGutterWidth(
    ICanvas* canvas,
    keel::u64 totalRows,
    keel::StringRef cornerText
) noexcept {
    char rowBuf[32]{};
    const keel::StringRef rowStr = keel::format_buf(rowBuf, "{}", keel::max<keel::u64>(1u, totalRows));
    const keel::f32 forRows = 14.0f + TextUtil::MeasureStyledWidth(
        rowStr, 11.5f, canvas, FontStyle::Monospace
    );
    const keel::f32 forCorner = cornerText.empty()
        ? 0.0f
        : (14.0f + TextUtil::MeasureStyledWidth(cornerText, 10.5f, canvas, FontStyle::Monospace));
    return keel::max(54.0f, keel::ceil(keel::max(forRows, forCorner)));
}

void DataGrid::Reset() noexcept {
    m_scrollRow = 0.0;
    m_scrollCol = 0.0;
    m_hasSelection = false;
    m_selAnchorRow = 0u;
    m_selAnchorCol = 0u;
    m_selActiveRow = 0u;
    m_selActiveCol = 0u;
    m_draggingSelection = false;
    CancelCellEdit();
    m_editBuf.clear();
    m_editInitial.clear();
    ResetColumnState(false);
    m_vscroll = {};
    m_hscroll = {};
    m_vscrollDragStart = 0.0;
    m_hscrollDragStart = 0.0;
    m_contextHeaderCol.reset();
}

void DataGrid::ResetColumnState(bool keepAutoFitFlag) noexcept {
    m_colWidths.clear();
    if (!keepAutoFitFlag) {
        m_autoFitColumns = false;
    }
    ClearAutoFitCache();
    m_resizingCol = false;
}

void DataGrid::ClearAutoFitCache() noexcept {
    m_autoColWidths.clear();
    m_autoFittedSumPx = 0.0;
    m_autoDefaultColPx = 0.0f;
    m_autoFitEpochHash = 0u;
    m_autoFitViewHash = 0u;
}

void DataGrid::ClampSelection(keel::u64 totalRows, keel::u64 totalCols) noexcept {
    if (totalRows > 0u && totalCols > 0u) {
        if (!m_hasSelection) {
            m_hasSelection = true;
            m_selAnchorRow = 0u;
            m_selAnchorCol = 0u;
            m_selActiveRow = 0u;
            m_selActiveCol = 0u;
        } else {
            m_selAnchorRow = keel::min(m_selAnchorRow, totalRows - 1u);
            m_selAnchorCol = keel::min(m_selAnchorCol, totalCols - 1u);
            m_selActiveRow = keel::min(m_selActiveRow, totalRows - 1u);
            m_selActiveCol = keel::min(m_selActiveCol, totalCols - 1u);
        }
    } else {
        m_hasSelection = false;
        CancelCellEdit();
    }
}

void DataGrid::SetSelection(
    keel::u64 anchorRow,
    keel::u64 anchorCol,
    keel::u64 activeRow,
    keel::u64 activeCol
) noexcept {
    m_hasSelection = true;
    m_selAnchorRow = anchorRow;
    m_selAnchorCol = anchorCol;
    m_selActiveRow = activeRow;
    m_selActiveCol = activeCol;
}

void DataGrid::ClearSelection() noexcept {
    m_hasSelection = false;
    m_draggingSelection = false;
    m_contextHeaderCol.reset();
}

void DataGrid::BeginCellEdit(keel::u64 row, keel::u64 col, keel::StringRef initialText) {
    m_editRow = row;
    m_editCol = col;
    m_editBuf = keel::String::from(initialText);
    m_editInitial = m_editBuf.clone();
    m_editingCell = true;
    m_focusEditNext = true;
    m_editWasFocused = false;
    ++m_editSessionId;
}

void DataGrid::CancelCellEdit() noexcept {
    m_editingCell = false;
    m_focusEditNext = false;
    m_editWasFocused = false;
}

void DataGrid::SetAutoFitColumns(bool enabled) noexcept {
    m_autoFitColumns = enabled;
    if (!enabled) {
        ClearAutoFitCache();
    }
}

void DataGrid::ResetColumnWidths() noexcept {
    m_autoFitColumns = false;
    m_colWidths.clear();
    ClearAutoFitCache();
    m_resizingCol = false;
}

keel::f32 DataGrid::EffectiveDefaultColWidth(keel::f32 fallbackDefaultWidth) const noexcept {
    if (m_autoFitColumns && m_autoDefaultColPx > 0.0f) {
        return m_autoDefaultColPx;
    }
    return (fallbackDefaultWidth > 4.0f) ? fallbackDefaultWidth : 92.0f;
}

keel::f32 DataGrid::GetColWidth(keel::u64 col, keel::f32 fallbackDefaultWidth) const noexcept {
    if (const keel::f32* manual = m_colWidths.get(col)) {
        return *manual;
    }
    if (m_autoFitColumns) {
        if (const keel::f32* fitted = m_autoColWidths.get(col)) {
            return *fitted;
        }
    }
    return EffectiveDefaultColWidth(fallbackDefaultWidth);
}

keel::f32 DataGrid::ColumnWidthFor(keel::u64 col, keel::f32 fallbackDefaultWidth) const noexcept {
    return GetColWidth(col, fallbackDefaultWidth);
}

void DataGrid::ComputeColumnRangeX(
    keel::u64 totalCols,
    keel::f32 availW,
    keel::f32 fallbackDefaultWidth,
    keel::u64& outFirstCol,
    keel::u64& outLastCol,
    keel::f32& outFirstColOffsetPx
) const noexcept {
    if (totalCols == 0u || availW <= 1.0f) {
        outFirstCol = 0u;
        outLastCol = 0u;
        outFirstColOffsetPx = 0.0f;
        return;
    }
    const keel::u64 baseCol = keel::min<keel::u64>(
        keel::as<keel::u64>(keel::max(0.0, m_scrollCol)),
        totalCols - 1u
    );
    const keel::f64 frac = keel::clamp(m_scrollCol - keel::as<keel::f64>(baseCol), 0.0, 0.9999);
    const keel::f32 firstW = GetColWidth(baseCol, fallbackDefaultWidth);
    outFirstCol = baseCol;
    outFirstColOffsetPx = -keel::as<keel::f32>(frac) * firstW;

    keel::f32 x = outFirstColOffsetPx;
    keel::u64 c = baseCol;
    while (c < totalCols && x < availW) {
        x += GetColWidth(c, fallbackDefaultWidth);
        ++c;
    }
    outLastCol = (c > baseCol) ? (c - 1u) : baseCol;
}

void DataGrid::EstimateHorizontalViewport(
    keel::u64 totalCols,
    keel::f32 availW,
    keel::f32 fallbackDefaultWidth,
    bool& outNeedH,
    keel::f64& outVisCols
) const noexcept {
    const keel::f32 defW = EffectiveDefaultColWidth(fallbackDefaultWidth);
    if (totalCols == 0u || availW <= 1.0f) {
        outNeedH = false;
        outVisCols = 1.0;
        return;
    }
    if (m_colWidths.empty() && (!m_autoFitColumns || m_autoColWidths.empty())) {
        outVisCols = keel::max(1.0, keel::as<keel::f64>(availW / defW));
        outNeedH = (keel::as<keel::f64>(totalCols) * keel::as<keel::f64>(defW)) >
                   (keel::as<keel::f64>(availW) + 0.5);
        return;
    }
    keel::f64 totalW = 0.0;
    bool overflows = false;
    for (keel::u64 c = 0u; c < totalCols; ++c) {
        totalW += keel::as<keel::f64>(GetColWidth(c, fallbackDefaultWidth));
        if (totalW > keel::as<keel::f64>(availW) + 0.5) {
            overflows = true;
            break;
        }
    }
    outNeedH = overflows;

    keel::u64 firstCol = 0u;
    keel::u64 lastCol = 0u;
    keel::f32 firstOff = 0.0f;
    ComputeColumnRangeX(totalCols, availW, fallbackDefaultWidth, firstCol, lastCol, firstOff);
    keel::f64 spanW = 0.0;
    keel::u64 spanN = 0u;
    for (keel::u64 c = firstCol; c <= lastCol && c < totalCols; ++c) {
        spanW += keel::as<keel::f64>(GetColWidth(c, fallbackDefaultWidth));
        ++spanN;
    }
    const keel::f64 avgW = (spanN > 0u && spanW > 1.0)
        ? (spanW / keel::as<keel::f64>(spanN))
        : keel::as<keel::f64>(defW);
    outVisCols = keel::max(1.0, keel::as<keel::f64>(availW) / avgW);
}

bool DataGrid::FindColAtX(
    keel::f32 localX,
    keel::u64 firstCol,
    keel::u64 totalCols,
    keel::f32 firstColOffsetPx,
    keel::f32 fallbackDefaultWidth,
    keel::u64& outCol,
    keel::f32& outColLeft,
    keel::f32& outColRight
) const noexcept {
    keel::f32 x = firstColOffsetPx;
    for (keel::u64 c = firstCol; c < totalCols; ++c) {
        const keel::f32 w = GetColWidth(c, fallbackDefaultWidth);
        if (localX >= x && localX < x + w) {
            outCol = c;
            outColLeft = x;
            outColRight = x + w;
            return true;
        }
        x += w;
        if (x > 32768.0f) break;
    }
    return false;
}

DataGrid::ViewportLayout DataGrid::ResolveViewportLayout(
    const Rect& bounds,
    keel::u64 totalRows,
    keel::u64 totalCols,
    keel::f32 rowH,
    keel::f32 colHdrH,
    keel::f32 gutterW,
    keel::f32 defaultColWidth,
    const ScrollbarMetrics& sm
) const noexcept {
    ViewportLayout out{};
    out.sbGutter = keel::max(sm.gutter, sm.trackWidth + sm.margin * 2.0f);
    const keel::f32 fullBodyH = keel::max(1.0f, bounds.h - colHdrH);

    // Pass 1: check vertical overflow against full body height, then horizontal overflow
    out.needV = (totalRows > 0u) &&
        (keel::as<keel::f64>(totalRows) * keel::as<keel::f64>(rowH) > keel::as<keel::f64>(fullBodyH) + 0.5);
    keel::f32 availW = keel::max(1.0f, bounds.w - gutterW - (out.needV ? out.sbGutter : 0.0f));
    EstimateHorizontalViewport(totalCols, availW, defaultColWidth, out.needH, out.estVisCols);

    // Pass 2: if horizontal scrollbar reduced usable height enough to trigger vertical scroll, re-resolve once
    if (out.needH && !out.needV && totalRows > 0u) {
        const keel::f32 reducedBodyH = keel::max(1.0f, fullBodyH - out.sbGutter);
        if (keel::as<keel::f64>(totalRows) * keel::as<keel::f64>(rowH) > keel::as<keel::f64>(reducedBodyH) + 0.5) {
            out.needV = true;
            availW = keel::max(1.0f, bounds.w - gutterW - out.sbGutter);
            EstimateHorizontalViewport(totalCols, availW, defaultColWidth, out.needH, out.estVisCols);
        }
    }

    const keel::f32 bodyH = keel::max(1.0f, fullBodyH - (out.needH ? out.sbGutter : 0.0f));
    out.bodyRect = Rect{bounds.x + gutterW, bounds.y + colHdrH, availW, bodyH};
    out.visRowsExact = keel::max(1.0, keel::as<keel::f64>(bodyH / keel::max(1.0f, rowH)));
    return out;
}

bool DataGrid::ComputeCellScreenRect(
    const DataGridOptions& opts,
    keel::f32 gutterW,
    keel::f32 frameInset,
    const ScrollbarMetrics& sm,
    keel::u64 row,
    keel::u64 col,
    Rect& outRect
) const noexcept {
    const Rect b = m_lastGridBounds.Inset(frameInset);
    const keel::f32 rowH = opts.rowHeight;
    const keel::f32 colHdrH = opts.colHeaderHeight;
    if (b.w <= gutterW + 4.0f || b.h <= colHdrH + 4.0f || opts.rowCount == 0u || opts.colCount == 0u) {
        return false;
    }
    const ViewportLayout vl = ResolveViewportLayout(
        b, opts.rowCount, opts.colCount, rowH, colHdrH, gutterW, opts.defaultColWidth, sm
    );
    const Rect bodyRect = vl.bodyRect;

    const keel::f64 baseRowF = keel::floor(keel::clamp(m_scrollRow, 0.0, keel::as<keel::f64>(opts.rowCount - 1u)));
    const keel::u64 firstRow = keel::as<keel::u64>(baseRowF);
    const keel::f32 rowSubOff = -keel::as<keel::f32>(m_scrollRow - baseRowF) * rowH;

    keel::u64 firstCol = 0u;
    keel::u64 lastCol = 0u;
    keel::f32 colSubOff = 0.0f;
    ComputeColumnRangeX(opts.colCount, bodyRect.w, opts.defaultColWidth, firstCol, lastCol, colSubOff);

    if (row < firstRow || col < firstCol || col > lastCol) {
        return false;
    }
    const keel::f32 cellY = bodyRect.y + rowSubOff + keel::as<keel::f32>(row - firstRow) * rowH;
    if (cellY + rowH < bodyRect.y || cellY > bodyRect.Bottom()) {
        return false;
    }

    keel::f32 cellX = bodyRect.x + colSubOff;
    for (keel::u64 c = firstCol; c < col; ++c) {
        cellX += GetColWidth(c, opts.defaultColWidth);
    }
    const keel::f32 cellW = GetColWidth(col, opts.defaultColWidth);
    outRect = Rect{cellX, cellY, cellW, rowH};
    return true;
}

bool DataGrid::MeasureColumnFitPx(
    ICanvas* canvas,
    const DataGridOptions& opts,
    keel::u64 col,
    keel::u64 firstRow,
    keel::u64 scanEndRow,
    keel::Arena& scratch,
    keel::f32& outPx
) const {
    if (opts.measureColumnContent) {
        keel::f32 customPx = 0.0f;
        if (!opts.measureColumnContent(col, firstRow, scanEndRow, canvas, scratch, customPx)) {
            return false;
        }
        outPx = keel::clamp(keel::ceil(customPx), opts.minAutoFitColWidth, opts.maxColWidth);
        return true;
    }

    constexpr keel::f32 kGridCellPadTotal = 16.0f;
    scratch.reset();
    keel::f32 bestW = 0.0f;
    if (opts.formatColHeader) {
        const DataGridColHeader hdr = opts.formatColHeader(col, scratch);
        if (opts.twoLineColHeader) {
            const keel::f32 nameW = TextUtil::MeasureStyledWidth(hdr.title, 11.5f, canvas, FontStyle::Bold) + kGridCellPadTotal;
            const keel::f32 subW = hdr.subtitle.empty()
                ? 0.0f
                : (TextUtil::MeasureStyledWidth(hdr.subtitle, 10.0f, canvas, FontStyle::Regular) + kGridCellPadTotal);
            bestW = keel::max(nameW, subW);
        } else {
            bestW = TextUtil::MeasureStyledWidth(hdr.title, 11.5f, canvas, FontStyle::Bold) + kGridCellPadTotal;
        }
    } else {
        const keel::StringRef hdrLbl = keel::format_arena(scratch, "{}", col + 1u);
        bestW = TextUtil::MeasureStyledWidth(hdrLbl, 11.5f, canvas, FontStyle::Bold) + kGridCellPadTotal;
    }

    bool measuredAnyCell = opts.twoLineColHeader;
    if (opts.queryCell) {
        for (keel::u64 r = firstRow; r < scanEndRow; ++r) {
            scratch.reset();
            const DataGridCellView cell = opts.queryCell(r, col, scratch);
            if (!cell.loaded) {
                continue;
            }
            measuredAnyCell = true;
            if (!cell.text.empty()) {
                const keel::f32 cw = TextUtil::MeasureStyledWidth(cell.text, 12.0f, canvas, cell.fontStyle) + kGridCellPadTotal;
                bestW = keel::max(bestW, cw);
            }
        }
    }
    if (!measuredAnyCell) {
        return false;
    }
    outPx = keel::clamp(keel::ceil(bestW), opts.minAutoFitColWidth, opts.maxColWidth);
    return true;
}

void DataGrid::SyncAutoFitColumns(
    ICanvas* canvas,
    const UiTheme& theme,
    const DataGridOptions& opts,
    bool forceNow
) {
    if (!m_autoFitColumns || opts.rowCount == 0u || opts.colCount == 0u) {
        return;
    }

    const keel::f32 monoPx = MeasureMonoCharPx(canvas);
    const keel::f32 rowH = opts.rowHeight;
    const keel::f32 colHdrH = opts.colHeaderHeight;
    const keel::f32 gutterW = (opts.gutterWidth > 0.0f)
        ? opts.gutterWidth
        : ComputeGutterWidth(canvas, opts.rowCount, opts.cornerText);
    const ScrollbarMetrics sm = theme.GetScrollbar(UiSize::Sm);
    const keel::f32 sbGutter = keel::max(sm.gutter, sm.trackWidth + sm.margin * 2.0f);
    const keel::f32 availH = (m_lastGridBounds.h > colHdrH + 4.0f)
        ? (m_lastGridBounds.h - colHdrH)
        : 400.0f;
    const keel::f64 estVisRows = keel::max(1.0, keel::as<keel::f64>(availH / rowH));
    const bool needV = opts.rowCount > keel::as<keel::u64>(estVisRows);
    const keel::f32 availW = (m_lastGridBounds.w > gutterW + 4.0f)
        ? keel::max(1.0f, m_lastGridBounds.w - gutterW - (needV ? sbGutter : 0.0f))
        : 800.0f;

    const keel::f64 baseRowF = keel::floor(keel::clamp(
        m_scrollRow, 0.0, keel::as<keel::f64>(opts.rowCount - 1u)
    ));
    const keel::u64 firstRow = keel::as<keel::u64>(baseRowF);
    const keel::u64 maxVisRows = keel::as<keel::u64>(keel::ceil(availH / rowH)) + 2u;
    const keel::u64 scanEndRow = keel::min(opts.rowCount, firstRow + keel::min<keel::u64>(maxVisRows, 128u));

    const keel::u64 epochHash = keel::hash_u64(keel::hash_args(
        opts.contentEpochHash,
        opts.rowCount,
        opts.colCount,
        opts.twoLineColHeader,
        keel::bit_cast<keel::u32>(monoPx)
    ));
    if (epochHash != m_autoFitEpochHash) {
        m_autoColWidths.clear();
        m_autoFittedSumPx = 0.0;
        m_autoDefaultColPx = 0.0f;
        m_autoFitEpochHash = epochHash;
        m_autoFitViewHash = 0u;
    }

    const keel::u64 baseCol = keel::min<keel::u64>(
        keel::as<keel::u64>(keel::max(0.0, m_scrollCol)),
        opts.colCount - 1u
    );
    const keel::f64 frac = keel::clamp(m_scrollCol - keel::as<keel::f64>(baseCol), 0.0, 0.9999);
    const keel::u64 scrollColQ = keel::as<keel::u64>(
        keel::max(0.0, keel::floor(m_scrollCol * 8.0))
    );
    const keel::u64 viewHash = keel::hash_u64(keel::hash_args(
        epochHash,
        opts.completedDataToken,
        firstRow,
        scanEndRow,
        scrollColQ,
        keel::bit_cast<keel::u32>(availW),
        keel::bit_cast<keel::u32>(availH)
    ));
    if (!forceNow && viewHash == m_autoFitViewHash) {
        return;
    }

    keel::Arena scratch(8192u);
    auto fitOneCol = [&](keel::u64 c) {
        keel::f32 fitted = 0.0f;
        if (!MeasureColumnFitPx(canvas, opts, c, firstRow, scanEndRow, scratch, fitted)) {
            return;
        }
        if (const keel::f32* prev = m_autoColWidths.get(c)) {
            const keel::f32 nextW = keel::max(*prev, fitted);
            m_autoFittedSumPx += keel::as<keel::f64>(nextW - *prev);
            m_autoColWidths.put(c, nextW);
        } else {
            m_autoFittedSumPx += keel::as<keel::f64>(fitted);
            m_autoColWidths.put(c, fitted);
        }
        m_autoDefaultColPx = keel::clamp(
            keel::ceil(keel::as<keel::f32>(
                m_autoFittedSumPx / keel::as<keel::f64>(m_autoColWidths.size())
            )),
            opts.minAutoFitColWidth,
            opts.maxColWidth
        );
    };

    // Greedy forward horizon scan so revealed columns shrink immediately.
    keel::f32 accumX = 0.0f;
    keel::u64 scanned = 0u;
    for (keel::u64 c = baseCol; c < opts.colCount && scanned < 256u; ++c, ++scanned) {
        fitOneCol(c);
        const keel::f32 cw = GetColWidth(c, opts.defaultColWidth);
        if (c == baseCol) {
            accumX = -keel::as<keel::f32>(frac) * cw;
        }
        const bool wasBeyond = (accumX >= availW);
        accumX += cw;
        if (wasBeyond) {
            break;
        }
    }

    bool needH = false;
    keel::f64 estVisCols = 1.0;
    EstimateHorizontalViewport(opts.colCount, availW, opts.defaultColWidth, needH, estVisCols);
    keel::f64 maxC = needH ? keel::max(0.0, keel::as<keel::f64>(opts.colCount) - estVisCols) : 0.0;
    if (m_scrollCol > maxC) {
        m_scrollCol = maxC;
        const keel::u64 newBase = keel::min<keel::u64>(
            keel::as<keel::u64>(keel::max(0.0, m_scrollCol)),
            opts.colCount - 1u
        );
        if (newBase < baseCol) {
            const keel::u64 backfillStart = (baseCol - newBase > 256u) ? (baseCol - 256u) : newBase;
            for (keel::u64 c = backfillStart; c < baseCol; ++c) {
                fitOneCol(c);
            }
            EstimateHorizontalViewport(opts.colCount, availW, opts.defaultColWidth, needH, estVisCols);
            maxC = needH ? keel::max(0.0, keel::as<keel::f64>(opts.colCount) - estVisCols) : 0.0;
            if (m_scrollCol > maxC) {
                m_scrollCol = maxC;
            }
        }
    }

    const keel::u64 finalScrollQ = keel::as<keel::u64>(
        keel::max(0.0, keel::floor(m_scrollCol * 8.0))
    );
    m_autoFitViewHash = keel::hash_u64(keel::hash_args(
        epochHash,
        opts.completedDataToken,
        firstRow,
        scanEndRow,
        finalScrollQ,
        keel::bit_cast<keel::u32>(availW),
        keel::bit_cast<keel::u32>(availH)
    ));
}

void DataGrid::AutoFitVisibleColumns(Context& ui, const DataGridOptions& opts) {
    m_colWidths.clear();
    ClearAutoFitCache();
    m_autoFitColumns = true;
    SyncAutoFitColumns(ui.GetCanvas(), ui.GetTheme(), opts, true);
    ui.RequestRepaint(2);
}

void DataGrid::ToggleAutoFitColumns(Context& ui, const DataGridOptions& opts) {
    if (m_autoFitColumns) {
        ResetColumnWidths();
        ui.RequestRepaint(2);
    } else {
        AutoFitVisibleColumns(ui, opts);
    }
}

void DataGrid::AutoFitSingleColumn(Context& ui, const DataGridOptions& opts, keel::u64 col) {
    if (opts.rowCount == 0u || col >= opts.colCount) {
        return;
    }
    ICanvas* canvas = ui.GetCanvas();
    const keel::f32 rowH = opts.rowHeight;
    const keel::f32 colHdrH = opts.colHeaderHeight;
    const keel::f32 availH = (m_lastGridBounds.h > colHdrH + 4.0f)
        ? (m_lastGridBounds.h - colHdrH)
        : 400.0f;
    const keel::f64 baseRowF = keel::floor(keel::clamp(
        m_scrollRow, 0.0, keel::as<keel::f64>(opts.rowCount - 1u)
    ));
    const keel::u64 firstRow = keel::as<keel::u64>(baseRowF);
    const keel::u64 maxVisRows = keel::as<keel::u64>(keel::ceil(availH / rowH)) + 2u;
    const keel::u64 scanEndRow = keel::min(opts.rowCount, firstRow + keel::min<keel::u64>(maxVisRows, 128u));

    keel::Arena scratch(8192u);
    keel::f32 fitted = 0.0f;
    if (MeasureColumnFitPx(canvas, opts, col, firstRow, scanEndRow, scratch, fitted)) {
        m_colWidths.put(col, fitted);
        m_resizingCol = false;
        ui.RequestRepaint(2);
    }
}

DataGridResult DataGrid::Render(Context& ui, const DataGridOptions& opts) {
    DataGridResult result{};
    const keel::u64 totalRows = opts.rowCount;
    const keel::u64 totalCols = opts.colCount;
    const keel::f32 rowH = (opts.rowHeight > 8.0f) ? opts.rowHeight : 24.0f;
    const keel::f32 colHdrH = (opts.colHeaderHeight > 8.0f) ? opts.colHeaderHeight : 26.0f;

    ClampSelection(totalRows, totalCols);

    const UiTheme& themePre = ui.GetTheme();
    const ChromeMetrics chromePre = themePre.Painter().GetChromeMetrics(themePre);
    const bool drawOuterFrame = opts.renderOuterBorder || chromePre.recessedRegions;
    const keel::f32 frameInset = drawOuterFrame
        ? themePre.Painter().GetSurfaceFrameInset(themePre, SurfaceRole::Sunken, 1.0f, false)
        : 0.0f;
    const Rect preInnerBounds = m_lastGridBounds.Inset(frameInset);
    const ScrollbarMetrics sbMetrics = themePre.GetScrollbar(UiSize::Sm);
    const ScrollbarStyleTokens sbStyle = themePre.scrollbarStyle;
    const keel::f32 sbGutter = keel::max(sbMetrics.gutter, sbMetrics.trackWidth + sbMetrics.margin * 2.0f);
    const keel::f32 gutterW = (opts.gutterWidth > 0.0f)
        ? opts.gutterWidth
        : ComputeGutterWidth(ui.GetCanvas(), totalRows, opts.cornerText);

    if (m_autoFitColumns) {
        SyncAutoFitColumns(ui.GetCanvas(), themePre, opts, false);
    }

    if (totalRows > 0u && totalCols > 0u && preInnerBounds.w > gutterW + 4.0f && preInnerBounds.h > colHdrH + 4.0f) {
        const ViewportLayout preVl = ResolveViewportLayout(
            preInnerBounds, totalRows, totalCols, rowH, colHdrH, gutterW, opts.defaultColWidth, sbMetrics
        );
        const keel::f64 baseRowF = keel::floor(keel::clamp(m_scrollRow, 0.0, keel::as<keel::f64>(totalRows - 1u)));
        const keel::u64 firstRow = keel::as<keel::u64>(baseRowF);
        const keel::u64 lastRow = keel::min(
            totalRows - 1u,
            firstRow + keel::as<keel::u64>(keel::ceil(preVl.bodyRect.h / rowH)) + 1u
        );
        keel::u64 firstCol = 0u;
        keel::u64 lastCol = 0u;
        keel::f32 colOff = 0.0f;
        ComputeColumnRangeX(totalCols, preVl.bodyRect.w, opts.defaultColWidth, firstCol, lastCol, colOff);
        keel::unused(colOff);
        if (opts.onVisibleRange) {
            opts.onVisibleRange(firstRow, lastRow, firstCol, lastCol);
        }
    }

    const keel::u64 contentHash = keel::hash_u64(keel::hash_args(
        opts.contentEpochHash,
        opts.completedDataToken,
        totalRows,
        totalCols,
        m_autoFitColumns,
        drawOuterFrame,
        frameInset,
        themePre.palette.inputBackground,
        themePre.palette.accent
    ));

    // Build a frame-arena snapshot so CanvasWidget's EndFrame draw callback never dereferences
    // caller-local `opts` or `FunctionRef` targets after `DataGrid::Render` returns.
    keel::Arena& frameArena = ui.GetArena();
    DataGridDrawSnapshot* snap = frameArena.create<DataGridDrawSnapshot>();
    snap->totalRows = totalRows;
    snap->totalCols = totalCols;
    snap->rowH = rowH;
    snap->colHdrH = colHdrH;
    snap->gutterW = gutterW;
    snap->sbGutter = sbGutter;
    snap->defaultColWidth = EffectiveDefaultColWidth(opts.defaultColWidth);
    snap->hasCustomColWidths = !m_colWidths.empty() || (m_autoFitColumns && !m_autoColWidths.empty());
    snap->resizingCol = m_resizingCol;
    snap->resizeColIdx = m_resizeColIdx;
    snap->scrollRow = m_scrollRow;
    snap->scrollCol = m_scrollCol;
    snap->twoLineColHeader = opts.twoLineColHeader;
    snap->renderOuterBorder = opts.renderOuterBorder;
    snap->drawOuterFrame = drawOuterFrame;
    snap->frameInset = frameInset;
    snap->zebraStripes = opts.zebraStripes;
    snap->cornerText = CopyStrToArena(frameArena, opts.cornerText);
    snap->emptyText = CopyStrToArena(frameArena, opts.emptyText);
    snap->hasSelection = m_hasSelection;
    snap->selAnchorRow = m_selAnchorRow;
    snap->selAnchorCol = m_selAnchorCol;
    snap->selActiveRow = m_selActiveRow;
    snap->selActiveCol = m_selActiveCol;
    snap->vscroll = m_vscroll;
    snap->hscroll = m_hscroll;

    if (totalRows > 0u && totalCols > 0u) {
        const Vec2 vp = ui.GetViewportSize();
        const keel::f32 estGridW = (m_lastGridBounds.w > gutterW + 4.0f) ? m_lastGridBounds.w : keel::max(320.0f, vp.x);
        const keel::f32 estGridH = (m_lastGridBounds.h > colHdrH + 4.0f) ? m_lastGridBounds.h : keel::max(220.0f, vp.y);
        const Rect estBounds{0.0f, 0.0f, estGridW, estGridH};
        const ViewportLayout estVl = ResolveViewportLayout(
            estBounds, totalRows, totalCols, rowH, colHdrH, gutterW, opts.defaultColWidth, sbMetrics
        );
        const keel::f32 bodyW = estVl.bodyRect.w;
        const keel::f32 bodyH = estVl.bodyRect.h;
        snap->needV = estVl.needV;
        snap->needH = estVl.needH;
        snap->estVisCols = estVl.estVisCols;

        if (snap->hasCustomColWidths) {
            const keel::f64 scanLimit = keel::as<keel::f64>(estGridW + sbGutter + 1024.0f);
            keel::f64 sumW = 0.0;
            bool complete = true;
            for (keel::u64 c = 0u; c < totalCols; ++c) {
                sumW += keel::as<keel::f64>(GetColWidth(c, opts.defaultColWidth));
                if (sumW > scanLimit) {
                    complete = false;
                    break;
                }
            }
            snap->totalColWidthKnown = sumW;
            snap->totalColWidthComplete = complete;
        }

        const keel::f64 baseRowF = keel::floor(keel::clamp(m_scrollRow, 0.0, keel::as<keel::f64>(totalRows - 1u)));
        const keel::u64 firstRow = keel::as<keel::u64>(baseRowF);
        const keel::u64 maxVisRows = keel::as<keel::u64>(keel::ceil(bodyH / rowH)) + 4u;
        const keel::u64 endRow = keel::min(totalRows, firstRow + maxVisRows);
        const keel::u64 rowSnapN = endRow - firstRow;
        snap->firstRow = firstRow;
        snap->rowCountSnap = rowSnapN;
        snap->rowSubOff = -keel::as<keel::f32>(m_scrollRow - baseRowF) * rowH;

        keel::u64 firstCol = 0u;
        keel::u64 lastCol = 0u;
        keel::f32 colSubOff = 0.0f;
        ComputeColumnRangeX(totalCols, bodyW + 256.0f, opts.defaultColWidth, firstCol, lastCol, colSubOff);
        const keel::u64 colSnapN = (lastCol >= firstCol) ? (lastCol - firstCol + 1u) : 0u;
        snap->firstCol = firstCol;
        snap->colCountSnap = colSnapN;
        snap->colSubOff = colSubOff;

        if (colSnapN > 0u) {
            snap->cols = frameArena.alloc_array<DataGridDrawColInfo>(keel::as<keel::usize>(colSnapN));
            keel::Arena scratch(4096u);
            for (keel::u64 ci = 0u; ci < colSnapN; ++ci) {
                const keel::u64 c = firstCol + ci;
                DataGridDrawColInfo info{};
                info.width = GetColWidth(c, opts.defaultColWidth);
                scratch.reset();
                if (opts.formatColHeader) {
                    const DataGridColHeader hdr = opts.formatColHeader(c, scratch);
                    info.title = CopyStrToArena(frameArena, hdr.title);
                    info.subtitle = CopyStrToArena(frameArena, hdr.subtitle);
                    info.accentHighlight = hdr.accentHighlight;
                    info.titleAlign = hdr.titleAlign;
                } else {
                    info.title = keel::format_arena(frameArena, "{}", c + 1u);
                }
                snap->cols[ci] = info;
            }
        }
        if (rowSnapN > 0u) {
            snap->rows = frameArena.alloc_array<DataGridDrawRowInfo>(keel::as<keel::usize>(rowSnapN));
            keel::Arena scratch(4096u);
            for (keel::u64 ri = 0u; ri < rowSnapN; ++ri) {
                const keel::u64 r = firstRow + ri;
                DataGridDrawRowInfo info{};
                scratch.reset();
                if (opts.formatRowHeader) {
                    const DataGridRowHeader rh = opts.formatRowHeader(r, firstCol, scratch);
                    info.label = CopyStrToArena(frameArena, rh.label);
                    info.customName = rh.customName;
                }
                if (info.label.empty()) {
                    info.label = keel::format_arena(frameArena, "{}", r + 1u);
                    info.customName = false;
                }
                snap->rows[ri] = info;
            }
        }
        if (rowSnapN > 0u && colSnapN > 0u) {
            const keel::usize cellTotal = keel::as<keel::usize>(rowSnapN * colSnapN);
            snap->cells = frameArena.alloc_array<DataGridCellView>(cellTotal);
            keel::Arena scratch(4096u);
            for (keel::u64 ri = 0u; ri < rowSnapN; ++ri) {
                const keel::u64 r = firstRow + ri;
                for (keel::u64 ci = 0u; ci < colSnapN; ++ci) {
                    const keel::u64 c = firstCol + ci;
                    DataGridCellView cv{};
                    scratch.reset();
                    if (opts.queryCell) {
                        cv = opts.queryCell(r, c, scratch);
                        cv.text = CopyStrToArena(frameArena, cv.text);
                    }
                    snap->cells[keel::as<keel::usize>(ri * colSnapN + ci)] = cv;
                }
            }
        }
    }

    const Response gridRes = CanvasWidget(
        ui,
        {
            .intrinsicSize = {320.0f, 220.0f},
            .focusable = !m_editingCell,
            .clip = true,
            .contentHash = contentHash,
            .alwaysDirty = true,
            .width = opts.width,
            .height = opts.height
        },
        [snap](
            ICanvas& canvas,
            Rect bounds,
            const Response& state,
            const UiTheme& theme
        ) {
            keel::unused(state);
            const ThemePalette& pal = theme.palette;
            const Rect innerBounds = bounds.Inset(snap->frameInset);
            auto paintOuterFrame = [&]() {
                if (snap->drawOuterFrame) {
                    theme.Painter().DrawSurfaceFrame(canvas, theme, SurfacePaintParams{
                        .rect = bounds,
                        .role = SurfaceRole::Sunken,
                        .radius = (snap->frameInset > 1.5f) ? 0.0f : theme.GetRadius(UiSize::Sm),
                        .border = pal.borderSubtle,
                        .borderWidth = 1.0f
                    });
                }
            };
            canvas.DrawRect(bounds, pal.inputBackground);

            if (snap->totalRows == 0u || snap->totalCols == 0u) {
                detail::EmptyState::Paint(canvas, innerBounds, theme, UiText(snap->emptyText), false);
                paintOuterFrame();
                return;
            }
            if (snap->rowCountSnap == 0u || snap->colCountSnap == 0u) {
                paintOuterFrame();
                return;
            }

            const ScrollbarMetrics sm = theme.GetScrollbar(UiSize::Sm);
            const ScrollbarStyleTokens ss = theme.scrollbarStyle;
            const keel::f32 sbGutter = keel::max(sm.gutter, sm.trackWidth + sm.margin * 2.0f);
            const keel::f32 rowH = snap->rowH;
            const keel::f32 colHdrH = snap->colHdrH;
            const keel::f32 gutterW = snap->gutterW;

            // Two-pass vertical/horizontal scrollbar resolution against actual `innerBounds`
            const keel::f32 fullBodyH = keel::max(1.0f, innerBounds.h - colHdrH);
            auto checkNeedH = [&](keel::f32 availW) noexcept -> bool {
                if (snap->totalCols == 0u || availW <= 1.0f) {
                    return false;
                }
                if (!snap->hasCustomColWidths) {
                    return (keel::as<keel::f64>(snap->totalCols) * keel::as<keel::f64>(snap->defaultColWidth)) >
                           (keel::as<keel::f64>(availW) + 0.5);
                }
                if (!snap->totalColWidthComplete && snap->totalColWidthKnown <= keel::as<keel::f64>(availW) + 0.5) {
                    return snap->needH;
                }
                return snap->totalColWidthKnown > (keel::as<keel::f64>(availW) + 0.5);
            };
            bool needVNow = (snap->totalRows > 0u) &&
                (keel::as<keel::f64>(snap->totalRows) * keel::as<keel::f64>(rowH) > keel::as<keel::f64>(fullBodyH) + 0.5);
            keel::f32 availWNow = keel::max(1.0f, innerBounds.w - gutterW - (needVNow ? sbGutter : 0.0f));
            bool needHNow = checkNeedH(availWNow);
            if (needHNow && !needVNow && snap->totalRows > 0u) {
                const keel::f32 reducedBodyH = keel::max(1.0f, fullBodyH - sbGutter);
                if (keel::as<keel::f64>(snap->totalRows) * keel::as<keel::f64>(rowH) > keel::as<keel::f64>(reducedBodyH) + 0.5) {
                    needVNow = true;
                    availWNow = keel::max(1.0f, innerBounds.w - gutterW - sbGutter);
                    needHNow = checkNeedH(availWNow);
                }
            }
            const Rect bodyRect{
                innerBounds.x + gutterW,
                innerBounds.y + colHdrH,
                availWNow,
                keel::max(1.0f, fullBodyH - (needHNow ? sbGutter : 0.0f))
            };

            const keel::u64 selR0 = snap->hasSelection ? keel::min(snap->selAnchorRow, snap->selActiveRow) : 0u;
            const keel::u64 selR1 = snap->hasSelection ? keel::max(snap->selAnchorRow, snap->selActiveRow) : 0u;
            const keel::u64 selC0 = snap->hasSelection ? keel::min(snap->selAnchorCol, snap->selActiveCol) : 0u;
            const keel::u64 selC1 = snap->hasSelection ? keel::max(snap->selAnchorCol, snap->selActiveCol) : 0u;
            const bool multiSel = snap->hasSelection && (selR1 > selR0 || selC1 > selC0);

            const Color gridLine = pal.borderSubtle;
            const Color baseSurf = pal.inputBackground.WithAlpha(255u);
            const Color stripeBg = baseSurf.IsDarkSurface()
                ? ((baseSurf.RelativeLuminance() < 0.008f) ? baseSurf.Lighten(0.03f) : baseSurf.Lighten(0.02f))
                : baseSurf.Darken(0.024f);
            const Color headerBg = (theme.mode == ThemeMode::Light) ? pal.surface : pal.surfaceElevated;
            const bool isBevel3D = (theme.Painter().GetChromeMetrics(theme).frameBevelInset > 0.0f);
            const Color selFill = pal.accent.WithAlpha(44u);
            const Color activeCellBg = pal.accent.WithAlpha(24u);

            const PixelGrid pg = PixelGrid::From(canvas);
            const keel::f32 halfStepDp = pg.UnitStepDp() * 0.5f;

            canvas.PushClip(bodyRect);
            // Pass 1: Fills, zebra stripes, and cell text/skeletons only (no grid lines or active outline).
            keel::Optional<Rect> activeCellRect;
            keel::f32 maxDrawnRowBot = bodyRect.y;
            for (keel::u64 ri = 0u; ri < snap->rowCountSnap; ++ri) {
                const keel::f32 y = bodyRect.y + snap->rowSubOff + keel::as<keel::f32>(ri) * rowH;
                if (y >= bodyRect.Bottom()) {
                    break;
                }
                const keel::u64 r = snap->firstRow + ri;
                const keel::f32 yTop = pg.SnapEdgeY(y);
                const keel::f32 yBot = pg.SnapEdgeY(y + rowH);
                const keel::f32 rowSnapH = keel::max(0.0f, yBot - yTop);
                maxDrawnRowBot = keel::max(maxDrawnRowBot, yBot);
                if (snap->zebraStripes && (r % 2u == 1u) && rowSnapH > 0.0f) {
                    canvas.DrawRect(Rect{bodyRect.x, yTop, bodyRect.w, rowSnapH}, stripeBg);
                }

                keel::f32 x = bodyRect.x + snap->colSubOff;
                for (keel::u64 ci = 0u; ci < snap->colCountSnap && x < bodyRect.Right(); ++ci) {
                    const keel::u64 c = snap->firstCol + ci;
                    const DataGridDrawColInfo& colHdr = snap->cols[ci];
                    const DataGridCellView& cell = snap->cells[keel::as<keel::usize>(ri * snap->colCountSnap + ci)];
                    const keel::f32 xLeft = pg.SnapEdgeX(x);
                    const keel::f32 xRight = pg.SnapEdgeX(x + colHdr.width);
                    const Rect cellRect{xLeft, yTop, keel::max(0.0f, xRight - xLeft), rowSnapH};

                    if (cell.bgColor.a > 0u) {
                        canvas.DrawRect(cellRect, cell.bgColor);
                    }

                    const bool inSel = snap->hasSelection && r >= selR0 && r <= selR1 && c >= selC0 && c <= selC1;
                    const bool isActive = snap->hasSelection && r == snap->selActiveRow && c == snap->selActiveCol;
                    if (inSel && multiSel) {
                        canvas.DrawRect(cellRect, selFill);
                    } else if (isActive) {
                        canvas.DrawRect(cellRect, activeCellBg);
                    }
                    if (isActive) {
                        activeCellRect = cellRect;
                    }

                    if (cell.loaded) {
                        if (!cell.text.empty()) {
                            const Rect textBox{
                                x + 6.0f,
                                yTop,
                                keel::max(2.0f, colHdr.width - 12.0f),
                                rowSnapH
                            };
                            const Color txtCol = (cell.textColor.a > 0u) ? cell.textColor : pal.textPrimary;
                            canvas.DrawTextBox(
                                cell.text,
                                textBox,
                                12.0f,
                                txtCol,
                                AlignmentToFactor(cell.align),
                                0.5f,
                                cell.fontStyle
                            );
                        }
                    } else {
                        canvas.DrawRect(
                            {x + 8.0f, yTop + 8.0f, keel::max(4.0f, colHdr.width - 16.0f), 8.0f},
                            pal.borderSubtle.WithAlpha(80u)
                        );
                    }
                    x += colHdr.width;
                }
            }

            // Pass 2: Pixel-snapped horizontal & vertical grid lines and active cell outline on top of all fills.
            for (keel::u64 ri = 0u; ri < snap->rowCountSnap; ++ri) {
                const keel::f32 y = bodyRect.y + snap->rowSubOff + keel::as<keel::f32>(ri) * rowH;
                if (y >= bodyRect.Bottom()) {
                    break;
                }
                const keel::f32 yBot = pg.SnapEdgeY(y + rowH);
                const keel::f32 lineY = yBot - halfStepDp;
                pg.DrawAlignedLine(canvas, Vec2(bodyRect.x, lineY), Vec2(bodyRect.Right(), lineY), gridLine, 1.0f);
            }
            const keel::f32 vLineBot = keel::min(bodyRect.Bottom(), maxDrawnRowBot);
            if (vLineBot > bodyRect.y) {
                keel::f32 x = bodyRect.x + snap->colSubOff;
                for (keel::u64 ci = 0u; ci < snap->colCountSnap && x < bodyRect.Right(); ++ci) {
                    const DataGridDrawColInfo& colHdr = snap->cols[ci];
                    const keel::f32 xRight = pg.SnapEdgeX(x + colHdr.width);
                    const keel::f32 lineX = xRight - halfStepDp;
                    const Color vlineCol = colHdr.accentHighlight ? pal.accent.WithAlpha(88u) : gridLine;
                    pg.DrawAlignedLine(canvas, Vec2(lineX, bodyRect.y), Vec2(lineX, vLineBot), vlineCol, 1.0f);
                    x += colHdr.width;
                }
            }
            if (activeCellRect.has_value() && activeCellRect->w > 1.0f && activeCellRect->h > 1.0f) {
                canvas.DrawRoundRect(
                    {activeCellRect->x + 0.5f, activeCellRect->y + 0.5f, activeCellRect->w - 1.0f, activeCellRect->h - 1.0f},
                    2.0f,
                    Color::Transparent(),
                    pal.accent,
                    1.5f
                );
            }
            canvas.PopClip();

            // Sticky Column Headers (+ seamless trailing filler / top-right cap above vertical scrollbar)
            const PixelGrid& pgHdr = pg;
            const Rect fullColHdrRect{bodyRect.x, innerBounds.y, keel::max(0.0f, innerBounds.Right() - bodyRect.x), colHdrH};
            const Rect colHdrRect{bodyRect.x, innerBounds.y, bodyRect.w, colHdrH};
            canvas.DrawRect(fullColHdrRect, headerBg);
            canvas.PushClip(colHdrRect);
            keel::f32 lastHdrEndX = bodyRect.x;
            {
                keel::f32 x = bodyRect.x + snap->colSubOff;
                for (keel::u64 ci = 0u; ci < snap->colCountSnap && x < bodyRect.Right(); ++ci) {
                    const keel::u64 c = snap->firstCol + ci;
                    const DataGridDrawColInfo& hdr = snap->cols[ci];
                    const Rect hdrCell{x, innerBounds.y, hdr.width, colHdrH};
                    const bool colSel = snap->hasSelection && c >= selC0 && c <= selC1;
                    const bool divActive = snap->resizingCol && (c == snap->resizeColIdx);
                    theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                        .rect = hdrCell,
                        .hovered = false,
                        .pressed = false,
                        .sorted = colSel,
                        .sortable = false,
                        .dividerActive = divActive,
                        .showRightDivider = true,
                        .isFrozenSeam = false
                    });
                    if (colSel && isBevel3D) {
                        canvas.DrawRect(hdrCell.Inset(1.0f), pal.accent.WithAlpha(34u));
                    } else if (!colSel && hdr.accentHighlight) {
                        canvas.DrawRect(hdrCell.Inset(isBevel3D ? 1.0f : 0.0f), pal.accent.WithAlpha(22u));
                    }
                    if (snap->twoLineColHeader) {
                        const Rect titleBox{
                            hdrCell.x + 6.0f,
                            hdrCell.y + 2.0f,
                            keel::max(2.0f, hdrCell.w - 12.0f),
                            18.0f
                        };
                        const Rect subBox{
                            hdrCell.x + 6.0f,
                            hdrCell.y + 20.0f,
                            keel::max(2.0f, hdrCell.w - 12.0f),
                            15.0f
                        };
                        canvas.DrawTextBox(
                            hdr.title,
                            titleBox,
                            11.5f,
                            (colSel || hdr.accentHighlight) ? pal.accent : pal.textPrimary,
                            0.0f,
                            0.5f,
                            FontStyle::Bold
                        );
                        if (!hdr.subtitle.empty()) {
                            canvas.DrawTextBox(
                                hdr.subtitle,
                                subBox,
                                10.0f,
                                pal.textMuted,
                                0.0f,
                                0.5f,
                                FontStyle::Regular
                            );
                        }
                    } else {
                        canvas.DrawTextBox(
                            hdr.title,
                            {hdrCell.x + 4.0f, hdrCell.y, keel::max(2.0f, hdrCell.w - 10.0f), hdrCell.h},
                            11.5f,
                            colSel ? pal.accent : (isBevel3D ? pal.textPrimary : pal.textSecondary),
                            AlignmentToFactor(hdr.titleAlign),
                            0.5f,
                            colSel ? FontStyle::Bold : FontStyle::Monospace
                        );
                    }
                    x += hdr.width;
                }
                lastHdrEndX = x;
            }
            canvas.PopClip();

            // Seamless trailing column header filler (extending over vertical scrollbar cap when columns end early)
            // or stationary top-right cap above vertical scrollbar when columns fill/overflow `bodyRect.Right()`.
            if (lastHdrEndX < bodyRect.Right() - 0.5f) {
                const keel::f32 fillStartX = keel::max(bodyRect.x, lastHdrEndX);
                theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                    .rect = Rect{fillStartX, innerBounds.y, keel::max(0.0f, innerBounds.Right() - fillStartX), colHdrH},
                    .hovered = false,
                    .pressed = false,
                    .sorted = false,
                    .sortable = false,
                    .dividerActive = false,
                    .showRightDivider = false,
                    .isFrozenSeam = false
                });
            } else if (innerBounds.Right() > bodyRect.Right() + 0.5f) {
                theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                    .rect = Rect{bodyRect.Right(), innerBounds.y, innerBounds.Right() - bodyRect.Right(), colHdrH},
                    .hovered = false,
                    .pressed = false,
                    .sorted = false,
                    .sortable = false,
                    .dividerActive = false,
                    .showRightDivider = false,
                    .isFrozenSeam = false
                });
            }

            // Bottom separator line across the entire header width (including top-right scrollbar cap)
            const keel::f32 hdrBotY = colHdrRect.Bottom() - pgHdr.UnitStepDp() * 0.5f;
            pgHdr.DrawAlignedLine(
                canvas,
                Vec2(innerBounds.x, hdrBotY),
                Vec2(innerBounds.Right(), hdrBotY),
                pal.border,
                1.0f
            );

            // Sticky Row Headers (+ bottom-left cap when horizontal scrollbar is active)
            const Rect fullRowHdrRect{innerBounds.x, bodyRect.y, gutterW, keel::max(0.0f, innerBounds.Bottom() - bodyRect.y)};
            const Rect rowHdrRect{innerBounds.x, bodyRect.y, gutterW, bodyRect.h};
            canvas.DrawRect(fullRowHdrRect, headerBg);
            canvas.PushClip(rowHdrRect);
            keel::f32 lastRowHdrEndY = bodyRect.y;
            {
                keel::f32 lastDrawnBotY = bodyRect.y;
                for (keel::u64 ri = 0u; ri < snap->rowCountSnap; ++ri) {
                    const keel::f32 ry = bodyRect.y + snap->rowSubOff + keel::as<keel::f32>(ri) * rowH;
                    if (ry >= bodyRect.Bottom()) {
                        break;
                    }
                    const keel::u64 r = snap->firstRow + ri;
                    const DataGridDrawRowInfo& rh = snap->rows[ri];
                    const keel::f32 yTop = pg.SnapEdgeY(ry);
                    const keel::f32 yBot = pg.SnapEdgeY(ry + rowH);
                    const Rect hdrCell{innerBounds.x, yTop, gutterW, keel::max(0.0f, yBot - yTop)};
                    lastDrawnBotY = yBot;
                    const bool rowSel = snap->hasSelection && r >= selR0 && r <= selR1;
                    if (isBevel3D) {
                        const Rect sr = pgHdr.SnapRect(hdrCell);
                        canvas.DrawRect(sr, headerBg);
                        DefaultStylePainter::DrawBevelFrame(canvas, sr, theme.bevel, false, false);
                        if (rowSel) {
                            canvas.DrawRect(sr.Inset(1.0f), pal.accent.WithAlpha(34u));
                        }
                    } else if (rowSel) {
                        canvas.DrawRect(hdrCell, pal.accent.WithAlpha(34u));
                    }
                    canvas.DrawTextBox(
                        rh.label,
                        rh.customName
                            ? Rect{hdrCell.x + 6.0f, hdrCell.y, keel::max(2.0f, hdrCell.w - 12.0f), hdrCell.h}
                            : Rect{hdrCell.x, hdrCell.y, hdrCell.w - 6.0f, hdrCell.h},
                        11.5f,
                        rowSel ? pal.accent : (isBevel3D ? pal.textPrimary : pal.textMuted),
                        rh.customName ? 0.0f : 1.0f,
                        0.5f,
                        rowSel ? FontStyle::Bold : (rh.customName ? FontStyle::Regular : FontStyle::Monospace)
                    );
                }
                if (!isBevel3D) {
                    // Pass 2: draw row-header horizontal dividers after all selection fills.
                    for (keel::u64 ri = 0u; ri < snap->rowCountSnap; ++ri) {
                        const keel::f32 ry = bodyRect.y + snap->rowSubOff + keel::as<keel::f32>(ri) * rowH;
                        if (ry >= bodyRect.Bottom()) {
                            break;
                        }
                        const keel::f32 yBot = pg.SnapEdgeY(ry + rowH);
                        const keel::f32 lineY = yBot - halfStepDp;
                        pg.DrawAlignedLine(canvas, Vec2(innerBounds.x, lineY), Vec2(rowHdrRect.Right(), lineY), gridLine, 1.0f);
                    }
                }
                lastRowHdrEndY = lastDrawnBotY;
                if (isBevel3D && lastRowHdrEndY < bodyRect.Bottom() - 0.5f) {
                    const Rect fillR = pgHdr.SnapRect(Rect{
                        innerBounds.x,
                        lastRowHdrEndY,
                        gutterW,
                        bodyRect.Bottom() - lastRowHdrEndY
                    });
                    canvas.DrawRect(fillR, headerBg);
                    DefaultStylePainter::DrawBevelFrame(canvas, fillR, theme.bevel, false, false);
                }
            }
            canvas.PopClip();

            // Bottom-left cap below row headers when horizontal scrollbar is visible
            if (innerBounds.Bottom() > bodyRect.Bottom() + 0.5f) {
                const Rect botLeftCap{innerBounds.x, bodyRect.Bottom(), gutterW, innerBounds.Bottom() - bodyRect.Bottom()};
                if (isBevel3D) {
                    const Rect sr = pgHdr.SnapRect(botLeftCap);
                    canvas.DrawRect(sr, headerBg);
                    DefaultStylePainter::DrawBevelFrame(canvas, sr, theme.bevel, false, false);
                } else {
                    canvas.DrawRect(botLeftCap, headerBg);
                    pgHdr.DrawAlignedLine(
                        canvas,
                        Vec2(botLeftCap.x, botLeftCap.y + pgHdr.UnitStepDp() * 0.5f),
                        Vec2(botLeftCap.Right(), botLeftCap.y + pgHdr.UnitStepDp() * 0.5f),
                        pal.border,
                        1.0f
                    );
                }
            }

            // Right edge line of row-header gutter spanning full height (including bottom-left cap)
            const keel::f32 gutterEdgeX = rowHdrRect.Right() - pgHdr.UnitStepDp() * 0.5f;
            pgHdr.DrawAlignedLine(
                canvas,
                Vec2(gutterEdgeX, innerBounds.y),
                Vec2(gutterEdgeX, innerBounds.Bottom()),
                pal.border,
                1.0f
            );

            // Top-Left Corner
            const Rect cornerBox{innerBounds.x, innerBounds.y, gutterW, colHdrH};
            theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
                .rect = cornerBox,
                .hovered = false,
                .pressed = false,
                .sorted = false,
                .sortable = false,
                .dividerActive = false,
                .showRightDivider = true,
                .isFrozenSeam = true
            });
            if (!snap->cornerText.empty()) {
                canvas.DrawTextBox(
                    snap->cornerText,
                    cornerBox,
                    10.5f,
                    isBevel3D ? pal.textSecondary : pal.textMuted,
                    0.5f,
                    0.5f,
                    FontStyle::Monospace
                );
            }
            pgHdr.DrawAlignedLine(
                canvas,
                Vec2(innerBounds.x, hdrBotY),
                Vec2(innerBounds.x + gutterW, hdrBotY),
                pal.border,
                1.0f
            );

            // Scrollbars (`vVp` and `hVp` are already trimmed to `bodyRect`, so `cornerReserve = 0.0f`)
            if (needVNow) {
                const Rect vVp{innerBounds.x, bodyRect.y, innerBounds.w, bodyRect.h};
                const ScrollbarGeometry vg = ComputeNormalizedScrollbar(
                    vVp,
                    keel::as<keel::f64>(snap->totalRows),
                    keel::as<keel::f64>(bodyRect.h / rowH),
                    snap->scrollRow,
                    false,
                    sm,
                    ss,
                    0.0f
                );
                Scrollbar::DrawAxis(
                    canvas, vg, false, snap->vscroll.hovered, snap->vscroll.dragging,
                    snap->vscroll.hoveredPart, snap->vscroll.pressedPart, sm, theme, pal.accent
                );
            }
            if (needHNow) {
                const Rect hVp{bodyRect.x, innerBounds.y, bodyRect.w, innerBounds.h};
                const ScrollbarGeometry hg = ComputeNormalizedScrollbar(
                    hVp,
                    keel::as<keel::f64>(snap->totalCols),
                    snap->estVisCols,
                    snap->scrollCol,
                    true,
                    sm,
                    ss,
                    0.0f
                );
                Scrollbar::DrawAxis(
                    canvas, hg, true, snap->hscroll.hovered, snap->hscroll.dragging,
                    snap->hscroll.hoveredPart, snap->hscroll.pressedPart, sm, theme, pal.accent
                );
            }
            if (needVNow && needHNow) {
                const Rect sbCornerRect(
                    innerBounds.Right() - sm.trackWidth - sm.margin,
                    innerBounds.Bottom() - sm.trackWidth - sm.margin,
                    sm.trackWidth,
                    sm.trackWidth
                );
                theme.Painter().DrawScrollbarCorner(canvas, theme, sbCornerRect);
            }

            paintOuterFrame();
        }
    );

    const Rect b = gridRes.rect;
    m_lastGridBounds = b;
    m_lastGridId = gridRes.id;
    const Rect ib = b.Inset(frameInset);

    if (ib.w > gutterW + 4.0f && ib.h > colHdrH + 4.0f && totalRows > 0u && totalCols > 0u) {
        const ViewportLayout vl = ResolveViewportLayout(
            ib, totalRows, totalCols, rowH, colHdrH, gutterW, opts.defaultColWidth, sbMetrics
        );
        const bool needV = vl.needV;
        const bool needH = vl.needH;
        const keel::f64 estVisCols = vl.estVisCols;
        const Rect bodyRect = vl.bodyRect;
        const keel::f64 visRowsExact = vl.visRowsExact;

        if (needV) {
            UpdateAxisScrollbar(
                ui, gridRes.id, {ib.x, bodyRect.y, ib.w, bodyRect.h},
                keel::as<keel::f64>(totalRows), visRowsExact,
                m_scrollRow, m_vscrollDragStart, m_vscroll, false, sbMetrics, sbStyle, 0.0f
            );
        } else {
            m_scrollRow = 0.0;
        }
        if (needH) {
            UpdateAxisScrollbar(
                ui, gridRes.id, {bodyRect.x, ib.y, bodyRect.w, ib.h},
                keel::as<keel::f64>(totalCols), estVisCols,
                m_scrollCol, m_hscrollDragStart, m_hscroll, true, sbMetrics, sbStyle, 0.0f
            );
        } else {
            m_scrollCol = 0.0;
        }

        const Vec2 mouse = ui.GetMousePos();
        const bool mouseInWidget = ib.Contains(mouse) && !ui.IsMouseOccluded(gridRes.id, mouse);

        if (mouseInWidget && !m_editingCell) {
            const Vec2 wheel = ui.GetMouseWheel();
            if (wheel.y != 0.0f || wheel.x != 0.0f) {
                const KeyModifiers mods = ui.GetKeyModifiers();
                if (mods.shift || wheel.x != 0.0f) {
                    const keel::f64 dx = keel::as<keel::f64>(wheel.x != 0.0f ? wheel.x : wheel.y);
                    const keel::f64 maxC = keel::max(0.0, keel::as<keel::f64>(totalCols) - estVisCols);
                    m_scrollCol = keel::clamp(m_scrollCol - dx * 2.0, 0.0, maxC);
                }
                if (!mods.shift && wheel.y != 0.0f) {
                    const keel::f64 maxR = keel::max(0.0, keel::as<keel::f64>(totalRows) - visRowsExact);
                    m_scrollRow = keel::clamp(m_scrollRow - keel::as<keel::f64>(wheel.y) * 3.0, 0.0, maxR);
                }
                ui.ConsumeMouseWheel();
                ui.RequestRepaint(2);
            }
        }

        keel::u64 firstCol = 0u;
        keel::u64 lastCol = 0u;
        keel::f32 colSubOff = 0.0f;
        ComputeColumnRangeX(totalCols, bodyRect.w, opts.defaultColWidth, firstCol, lastCol, colSubOff);
        keel::unused(lastCol);

        const keel::u64 firstRow = keel::min<keel::u64>(
            keel::as<keel::u64>(keel::max(0.0, keel::floor(m_scrollRow))),
            totalRows - 1u
        );
        const keel::f32 rowSubOff = -keel::as<keel::f32>(m_scrollRow - keel::floor(m_scrollRow)) * rowH;

        if (m_resizingCol) {
            if (ui.IsMouseDoubleClicked()) {
                m_resizingCol = false;
            } else if (ui.IsMouseDown()) {
                const keel::f32 deltaX = mouse.x - m_resizeStartMouseX;
                if (keel::abs(deltaX) > 0.5f || m_colWidths.get(m_resizeColIdx) != nullptr) {
                    const keel::f32 newW = keel::clamp(
                        m_resizeStartWidth + deltaX,
                        opts.minColWidth,
                        opts.maxColWidth
                    );
                    m_colWidths.put(m_resizeColIdx, newW);
                }
                ui.SetCursor(CursorType::ResizeEW);
                ui.RequestRepaint(1);
            } else {
                m_resizingCol = false;
            }
        }

        const Rect colHdrRect{bodyRect.x, ib.y, bodyRect.w, colHdrH};
        const Rect rowHdrRect{ib.x, bodyRect.y, gutterW, bodyRect.h};
        const Rect cornerRect{ib.x, ib.y, gutterW, colHdrH};

        if (!m_vscroll.dragging && !m_hscroll.dragging && !m_resizingCol && !m_editingCell && mouseInWidget) {
            if (colHdrRect.Contains(mouse)) {
                keel::u64 hitC = 0u;
                keel::f32 cl = 0.0f;
                keel::f32 cr = 0.0f;
                if (FindColAtX(mouse.x - bodyRect.x, firstCol, totalCols, colSubOff, opts.defaultColWidth, hitC, cl, cr)) {
                    const keel::f32 absLeft = bodyRect.x + cl;
                    const keel::f32 absRight = bodyRect.x + cr;
                    const bool nearRight = keel::abs(mouse.x - absRight) <= 4.0f;
                    const bool nearLeft = (hitC > firstCol) && (absLeft >= bodyRect.x) &&
                                          (keel::abs(mouse.x - absLeft) <= 4.0f);
                    if (nearRight || nearLeft) {
                        const keel::u64 borderCol = nearRight ? hitC : (hitC - 1u);
                        ui.SetCursor(CursorType::ResizeEW);
                        if (ui.IsMouseDoubleClicked()) {
                            AutoFitSingleColumn(ui, opts, borderCol);
                            ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                            ui.ConsumeMouseClick();
                        } else if (ui.IsMouseClicked()) {
                            m_resizingCol = true;
                            m_resizeColIdx = borderCol;
                            m_resizeStartMouseX = mouse.x;
                            m_resizeStartWidth = GetColWidth(borderCol, opts.defaultColWidth);
                            ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                            ui.ConsumeMouseClick();
                        }
                    } else if (ui.IsMouseDoubleClicked() && opts.onHeaderDoubleClick) {
                        ui.ConsumeMouseClick();
                        opts.onHeaderDoubleClick(hitC);
                    } else if (ui.IsMouseClicked()) {
                        SetSelection(0u, hitC, totalRows - 1u, hitC);
                        ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                    } else if (opts.allowHeaderContextSelection && ui.IsRightMouseClicked()) {
                        m_contextHeaderCol = hitC;
                        SetSelection(0u, hitC, totalRows - 1u, hitC);
                        ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                    }
                }
            } else if (rowHdrRect.Contains(mouse) && ui.IsMouseClicked()) {
                const keel::f32 relY = mouse.y - (bodyRect.y + rowSubOff);
                if (relY >= 0.0f) {
                    const keel::u64 hitR = keel::min<keel::u64>(
                        totalRows - 1u,
                        firstRow + keel::as<keel::u64>(relY / rowH)
                    );
                    SetSelection(hitR, 0u, hitR, totalCols - 1u);
                    ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                }
            } else if (cornerRect.Contains(mouse) && ui.IsMouseClicked()) {
                SetSelection(0u, 0u, totalRows - 1u, totalCols - 1u);
                ui.RequestFocus(gridRes.id, FocusReason::Pointer);
            } else if (bodyRect.Contains(mouse)) {
                const keel::f32 relY = mouse.y - (bodyRect.y + rowSubOff);
                keel::u64 hitC = 0u;
                keel::f32 cl = 0.0f;
                keel::f32 cr = 0.0f;
                const bool gotCol = FindColAtX(mouse.x - bodyRect.x, firstCol, totalCols, colSubOff, opts.defaultColWidth, hitC, cl, cr);
                if (relY >= 0.0f && gotCol) {
                    const keel::u64 hitR = keel::min<keel::u64>(
                        totalRows - 1u,
                        firstRow + keel::as<keel::u64>(relY / rowH)
                    );
                    if (ui.IsMouseDoubleClicked()) {
                        SetSelection(hitR, hitC, hitR, hitC);
                        m_draggingSelection = false;
                        ui.ConsumeMouseClick();
                        ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                        if (opts.onActivateCell) {
                            opts.onActivateCell(hitR, hitC);
                        }
                    } else if (ui.IsMouseClicked()) {
                        const bool shift = ui.GetKeyModifiers().shift;
                        if (!shift || !m_hasSelection) {
                            m_selAnchorRow = hitR;
                            m_selAnchorCol = hitC;
                        }
                        m_selActiveRow = hitR;
                        m_selActiveCol = hitC;
                        m_hasSelection = true;
                        m_draggingSelection = true;
                        if (opts.onSelectionInteracted) {
                            opts.onSelectionInteracted();
                        }
                        ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                    } else if (ui.IsRightMouseClicked()) {
                        m_contextHeaderCol.reset();
                        const keel::u64 r0 = keel::min(m_selAnchorRow, m_selActiveRow);
                        const keel::u64 r1 = keel::max(m_selAnchorRow, m_selActiveRow);
                        const keel::u64 c0 = keel::min(m_selAnchorCol, m_selActiveCol);
                        const keel::u64 c1 = keel::max(m_selAnchorCol, m_selActiveCol);
                        const bool inside = m_hasSelection && hitR >= r0 && hitR <= r1 && hitC >= c0 && hitC <= c1;
                        if (!inside) {
                            SetSelection(hitR, hitC, hitR, hitC);
                        }
                        ui.RequestFocus(gridRes.id, FocusReason::Pointer);
                    }
                }
            }
        }

        if (m_draggingSelection) {
            if (ui.IsMouseDown()) {
                const keel::f32 relY = keel::max(0.0f, mouse.y - (bodyRect.y + rowSubOff));
                const keel::u64 hitR = keel::min<keel::u64>(
                    totalRows - 1u,
                    firstRow + keel::as<keel::u64>(relY / rowH)
                );
                keel::u64 hitC = m_selActiveCol;
                keel::f32 cl = 0.0f;
                keel::f32 cr = 0.0f;
                if (FindColAtX(keel::clamp(mouse.x - bodyRect.x, 0.0f, bodyRect.w - 1.0f),
                               firstCol, totalCols, colSubOff, opts.defaultColWidth, hitC, cl, cr)) {
                    m_selActiveRow = hitR;
                    m_selActiveCol = hitC;
                }
            } else {
                m_draggingSelection = false;
            }
        }

        const bool hasKeyFocus = !opts.requireFocusForKeys || ui.IsFocused(gridRes.id);
        const bool allowGridKeys = hasKeyFocus && !m_editingCell && !ui.WantsTextInput() && !ui.GetOpenPopupId().IsValid();
        if (allowGridKeys) {
            const bool shift = ui.GetKeyModifiers().shift;
            auto moveActive = [&](keel::u64 nr, keel::u64 nc) {
                m_hasSelection = true;
                m_selActiveRow = nr;
                m_selActiveCol = nc;
                if (!shift) {
                    m_selAnchorRow = nr;
                    m_selAnchorCol = nc;
                }
                if (keel::as<keel::f64>(nr) < m_scrollRow) {
                    m_scrollRow = keel::as<keel::f64>(nr);
                } else if (keel::as<keel::f64>(nr + 1u) > m_scrollRow + visRowsExact) {
                    m_scrollRow = keel::max(0.0, keel::as<keel::f64>(nr + 1u) - visRowsExact);
                }
                if (keel::as<keel::f64>(nc) < m_scrollCol) {
                    m_scrollCol = keel::as<keel::f64>(nc);
                } else if (keel::as<keel::f64>(nc + 1u) > m_scrollCol + estVisCols) {
                    m_scrollCol = keel::max(0.0, keel::as<keel::f64>(nc + 1u) - estVisCols);
                }
                ui.RequestRepaint(2);
            };

            const keel::u64 curR = m_hasSelection ? m_selActiveRow : 0u;
            const keel::u64 curC = m_hasSelection ? m_selActiveCol : 0u;

            if (ui.ConsumeKey(Key::Up)) {
                moveActive((curR > 0u) ? (curR - 1u) : 0u, curC);
            } else if (ui.ConsumeKey(Key::Down)) {
                moveActive(keel::min(totalRows - 1u, curR + 1u), curC);
            } else if (ui.ConsumeKey(Key::Left)) {
                moveActive(curR, (curC > 0u) ? (curC - 1u) : 0u);
            } else if (ui.ConsumeKey(Key::Right)) {
                moveActive(curR, keel::min(totalCols - 1u, curC + 1u));
            } else if (ui.ConsumeKey(Key::PageUp)) {
                const keel::u64 step = keel::max<keel::u64>(1u, keel::as<keel::u64>(visRowsExact));
                moveActive((curR > step) ? (curR - step) : 0u, curC);
            } else if (ui.ConsumeKey(Key::PageDown)) {
                const keel::u64 step = keel::max<keel::u64>(1u, keel::as<keel::u64>(visRowsExact));
                moveActive(keel::min(totalRows - 1u, curR + step), curC);
            } else if (ui.ConsumeKey(Key::Home)) {
                moveActive(curR, 0u);
            } else if (ui.ConsumeKey(Key::End)) {
                moveActive(curR, totalCols - 1u);
            } else if (ui.ConsumeKey(Key::F2) || ui.ConsumeKey(Key::Enter)) {
                if (m_hasSelection && opts.onActivateCell) {
                    opts.onActivateCell(curR, curC);
                }
            } else if (opts.onCopyRequested && ui.ConsumeAction(KeyAction::Copy)) {
                opts.onCopyRequested();
            }
        }
    }

    // Inline cell editor overlay (Popover pinned directly over cell)
    Rect cellRect{};
    if (m_editingCell &&
        (opts.readOnly ||
         !ComputeCellScreenRect(opts, gutterW, frameInset, sbMetrics, m_editRow, m_editCol, cellRect))) {
        CancelCellEdit();
    }

    const keel::f32 edW = m_editingCell
        ? ComputeInlineEditorWidth(ui, cellRect.w, opts.minColWidth, m_editBuf.as_ref())
        : 0.0f;
    const Rect anchor{cellRect.x, cellRect.y, edW, cellRect.h};
    bool commitNow = false;
    bool cancelNow = false;

    {
        auto pop = Popover(ui, m_editingCell, {
            .anchorRect = anchor,
            .placement = PopoverPlacement::Overlay,
            .offset = 0.0f,
            .closeOnClickOutside = true,
            .closeOnEscape = false
        });
        if (pop) {
            auto editScope = ui.IdScope(m_editSessionId);
            Response edRes = InputField(ui, m_editBuf, {
                .selectAllOnFocus = true,
                .size = UiSize::Xs,
                .width = edW,
                .height = rowH,
                .status = UiVariant::Primary
            });
            if (m_focusEditNext) {
                m_focusEditNext = false;
                edRes.Focus();
                ui.RequestRepaint(2);
            }
            if (edRes.submitted) {
                commitNow = true;
            } else if (ui.ConsumeKey(Key::Escape)) {
                cancelNow = true;
            } else if (m_editWasFocused && !edRes.focused) {
                if (m_editBuf != m_editInitial) {
                    commitNow = true;
                } else {
                    cancelNow = true;
                }
            }
            if (edRes.focused) {
                m_editWasFocused = true;
            }
        } else if (pop.closedByUser) {
            if (m_editBuf != m_editInitial) {
                commitNow = true;
            } else {
                cancelNow = true;
            }
        }
    }

    if (commitNow) {
        if (opts.onCommitCellEdit) {
            opts.onCommitCellEdit(m_editRow, m_editCol, m_editBuf.as_ref());
        }
        CancelCellEdit();
        ui.RequestFocus(gridRes.id, FocusReason::Programmatic);
    } else if (cancelNow) {
        CancelCellEdit();
        ui.RequestFocus(gridRes.id, FocusReason::Programmatic);
    }

    result.response = gridRes;
    result.contextHeaderCol = m_contextHeaderCol;
    return result;
}

} // namespace guikit
