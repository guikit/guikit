#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/font_style.hpp"
#include "keel/arena.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/hash_map.h"
#include "keel/optional.h"
#include "keel/string.h"

namespace guikit {

/// Header metadata for a single column in `DataGrid`.
struct DataGridColHeader {
    keel::StringRef title{};
    keel::StringRef subtitle{};
    bool accentHighlight = false;
    Alignment titleAlign = Alignment::End;
};

/// Header metadata for a single row in `DataGrid`.
struct DataGridRowHeader {
    keel::StringRef label{};
    bool customName = false;
};

/// Rendered cell payload returned by `DataGridOptions::queryCell`.
struct DataGridCellView {
    bool loaded = true;
    keel::StringRef text{};
    Alignment align = Alignment::End;
    Color bgColor = Color::Transparent();
    Color textColor = Color::Transparent();
    FontStyle fontStyle = FontStyle::Monospace;
};

/// Configuration options and data provider callbacks for `DataGrid`.
struct DataGridOptions {
    keel::u64 rowCount = 0u;
    keel::u64 colCount = 0u;
    keel::f32 rowHeight = 24.0f;
    keel::f32 colHeaderHeight = 26.0f;
    bool twoLineColHeader = false;
    keel::f32 minColWidth = 44.0f;
    keel::f32 maxColWidth = 480.0f;
    keel::f32 minAutoFitColWidth = 56.0f;
    keel::f32 defaultColWidth = 92.0f;
    keel::f32 gutterWidth = 0.0f;
    keel::StringRef cornerText{};
    keel::StringRef emptyText{"No data"};
    bool renderOuterBorder = true;
    bool zebraStripes = true;
    bool readOnly = false;
    bool allowHeaderContextSelection = false;
    bool requireFocusForKeys = true;
    keel::u64 contentEpochHash = 0u;
    keel::u64 completedDataToken = 0u;
    AxisSize width = SizeMode::Stretch;
    AxisSize height = SizeMode::Stretch;

    keel::Function<void(
        keel::u64 firstRow,
        keel::u64 lastRow,
        keel::u64 firstCol,
        keel::u64 lastCol
    )> onVisibleRange{};
    keel::Function<DataGridColHeader(keel::u64 col, keel::Arena& arena)> formatColHeader{};
    keel::Function<DataGridRowHeader(keel::u64 row, keel::u64 firstVisibleCol, keel::Arena& arena)> formatRowHeader{};
    keel::Function<DataGridCellView(keel::u64 row, keel::u64 col, keel::Arena& arena)> queryCell{};
    keel::Function<bool(
        keel::u64 col,
        keel::u64 firstRow,
        keel::u64 scanEndRow,
        ICanvas* canvas,
        keel::Arena& scratch,
        keel::f32& outBestWidthPx
    )> measureColumnContent{};
    keel::Function<void(keel::u64 col)> onHeaderDoubleClick{};
    keel::Function<void(keel::u64 row, keel::u64 col)> onActivateCell{};
    keel::Function<void(keel::u64 editRow, keel::u64 editCol, keel::StringRef newText)> onCommitCellEdit{};
    keel::Function<void()> onSelectionInteracted{};
    keel::Function<void()> onCopyRequested{};
};

/// Result returned by `DataGrid::Render`.
struct DataGridResult {
    Response response{};
    keel::Optional<keel::u64> contextHeaderCol{};
};

/// Reusable 2D virtualized data grid (`O(visible cells)` per frame) with sticky row/column headers,
/// per-column manual resize, border double-click auto-fit, reactive viewport Auto-Fit,
/// rectangular cell selection, keyboard navigation, and inline `Popover` cell editing.
class DataGrid {
public:
    void Reset() noexcept;
    void ResetColumnState(bool keepAutoFitFlag = false) noexcept;
    void ClampSelection(keel::u64 totalRows, keel::u64 totalCols) noexcept;

    DataGridResult Render(Context& ui, const DataGridOptions& opts);

    void BeginCellEdit(keel::u64 row, keel::u64 col, keel::StringRef initialText);
    void CancelCellEdit() noexcept;
    [[nodiscard]] bool IsEditingCell() const noexcept { return m_editingCell; }
    [[nodiscard]] keel::u64 EditRow() const noexcept { return m_editRow; }
    [[nodiscard]] keel::u64 EditCol() const noexcept { return m_editCol; }

    void AutoFitVisibleColumns(Context& ui, const DataGridOptions& opts);
    void ToggleAutoFitColumns(Context& ui, const DataGridOptions& opts);
    void AutoFitSingleColumn(Context& ui, const DataGridOptions& opts, keel::u64 col);
    void ResetColumnWidths() noexcept;
    [[nodiscard]] bool AutoFitColumns() const noexcept { return m_autoFitColumns; }
    void SetAutoFitColumns(bool enabled) noexcept;

    [[nodiscard]] keel::f32 ColumnWidthFor(keel::u64 col, keel::f32 fallbackDefaultWidth) const noexcept;

    [[nodiscard]] keel::f64 ScrollRow() const noexcept { return m_scrollRow; }
    void SetScrollRow(keel::f64 row) noexcept { m_scrollRow = row; }

    [[nodiscard]] keel::f64 ScrollCol() const noexcept { return m_scrollCol; }
    void SetScrollCol(keel::f64 col) noexcept { m_scrollCol = col; }

    [[nodiscard]] bool HasSelection() const noexcept { return m_hasSelection; }
    [[nodiscard]] keel::u64 AnchorRow() const noexcept { return m_selAnchorRow; }
    [[nodiscard]] keel::u64 AnchorCol() const noexcept { return m_selAnchorCol; }
    [[nodiscard]] keel::u64 ActiveRow() const noexcept { return m_selActiveRow; }
    [[nodiscard]] keel::u64 ActiveCol() const noexcept { return m_selActiveCol; }
    void SetSelection(
        keel::u64 anchorRow,
        keel::u64 anchorCol,
        keel::u64 activeRow,
        keel::u64 activeCol
    ) noexcept;
    void ClearSelection() noexcept;

    [[nodiscard]] keel::Optional<keel::u64> ContextHeaderCol() const noexcept { return m_contextHeaderCol; }
    [[nodiscard]] Rect LastGridBounds() const noexcept { return m_lastGridBounds; }
    [[nodiscard]] Id LastGridId() const noexcept { return m_lastGridId; }

    [[nodiscard]] static keel::f32 ComputeGutterWidth(
        ICanvas* canvas,
        keel::u64 totalRows,
        keel::StringRef cornerText
    ) noexcept;
    [[nodiscard]] static keel::f32 MeasureMonoCharPx(
        ICanvas* canvas,
        keel::f32 fallback = 7.2f
    ) noexcept;

private:
    struct ViewportLayout {
        Rect bodyRect{};
        keel::f32 sbGutter = 0.0f;
        keel::f64 visRowsExact = 1.0;
        keel::f64 estVisCols = 1.0;
        bool needV = false;
        bool needH = false;
    };

    [[nodiscard]] ViewportLayout ResolveViewportLayout(
        const Rect& bounds,
        keel::u64 totalRows,
        keel::u64 totalCols,
        keel::f32 rowH,
        keel::f32 colHdrH,
        keel::f32 gutterW,
        keel::f32 defaultColWidth,
        const ScrollbarMetrics& sm
    ) const noexcept;
    [[nodiscard]] keel::f32 EffectiveDefaultColWidth(keel::f32 fallbackDefaultWidth) const noexcept;
    [[nodiscard]] keel::f32 GetColWidth(keel::u64 col, keel::f32 fallbackDefaultWidth) const noexcept;
    void ClearAutoFitCache() noexcept;
    void ComputeColumnRangeX(
        keel::u64 totalCols,
        keel::f32 availW,
        keel::f32 fallbackDefaultWidth,
        keel::u64& outFirstCol,
        keel::u64& outLastCol,
        keel::f32& outFirstColOffsetPx
    ) const noexcept;
    void EstimateHorizontalViewport(
        keel::u64 totalCols,
        keel::f32 availW,
        keel::f32 fallbackDefaultWidth,
        bool& outNeedH,
        keel::f64& outVisCols
    ) const noexcept;
    [[nodiscard]] bool FindColAtX(
        keel::f32 localX,
        keel::u64 firstCol,
        keel::u64 totalCols,
        keel::f32 firstColOffsetPx,
        keel::f32 fallbackDefaultWidth,
        keel::u64& outCol,
        keel::f32& outColLeft,
        keel::f32& outColRight
    ) const noexcept;
    [[nodiscard]] bool ComputeCellScreenRect(
        const DataGridOptions& opts,
        keel::f32 gutterW,
        keel::f32 frameInset,
        const ScrollbarMetrics& sm,
        keel::u64 row,
        keel::u64 col,
        Rect& outRect
    ) const noexcept;
    void SyncAutoFitColumns(
        ICanvas* canvas,
        const UiTheme& theme,
        const DataGridOptions& opts,
        bool forceNow
    );
    [[nodiscard]] bool MeasureColumnFitPx(
        ICanvas* canvas,
        const DataGridOptions& opts,
        keel::u64 col,
        keel::u64 firstRow,
        keel::u64 scanEndRow,
        keel::Arena& scratch,
        keel::f32& outPx
    ) const;

    keel::f64 m_scrollRow = 0.0;
    keel::f64 m_scrollCol = 0.0;

    bool m_hasSelection = false;
    keel::u64 m_selAnchorRow = 0u;
    keel::u64 m_selAnchorCol = 0u;
    keel::u64 m_selActiveRow = 0u;
    keel::u64 m_selActiveCol = 0u;
    bool m_draggingSelection = false;

    bool m_editingCell = false;
    bool m_focusEditNext = false;
    bool m_editWasFocused = false;
    keel::u64 m_editSessionId = 0u;
    keel::u64 m_editRow = 0u;
    keel::u64 m_editCol = 0u;
    keel::String m_editBuf{};
    keel::String m_editInitial{};

    keel::HashMap<keel::u64, keel::f32> m_colWidths{};
    keel::HashMap<keel::u64, keel::f32> m_autoColWidths{};
    bool m_autoFitColumns = false;
    keel::f64 m_autoFittedSumPx = 0.0;
    keel::f32 m_autoDefaultColPx = 0.0f;
    keel::u64 m_autoFitEpochHash = 0u;
    keel::u64 m_autoFitViewHash = 0u;
    bool m_resizingCol = false;
    keel::u64 m_resizeColIdx = 0u;
    keel::f32 m_resizeStartMouseX = 0.0f;
    keel::f32 m_resizeStartWidth = 92.0f;

    ScrollbarState m_vscroll{};
    ScrollbarState m_hscroll{};
    keel::f64 m_vscrollDragStart = 0.0;
    keel::f64 m_hscrollDragStart = 0.0;
    Rect m_lastGridBounds{};
    Id m_lastGridId{Id::Null()};
    keel::Optional<keel::u64> m_contextHeaderCol{};
};

} // namespace guikit
