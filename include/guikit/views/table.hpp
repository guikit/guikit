#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/sink.h"

namespace guikit {

class Context;
class ICanvas;
namespace detail {
struct Node;
struct TableData;
} // namespace detail

/// Sort direction for a sortable table column.
enum class TableSortDirection : keel::u8 {
    None = 0,
    Ascending,
    Descending
};

/// Specification for a single column in a Table / DataGrid.
struct TableColumn {
    UiText title{};                         ///< Header caption text
    Icon icon{};                            ///< Optional leading icon in column header
    keel::f32 width{0.0f};                      ///< Initial fixed width in points (0.0f = proportional flex column)
    keel::f32 flex{1.0f};                       ///< Proportional flex weight when width <= 0.0f
    keel::f32 minWidth{52.0f};                  ///< Minimum column width in points (enforced during resize and layout)
    keel::f32 maxWidth{0.0f};                   ///< Optional maximum column width in points (0.0f = unlimited)
    Alignment align{Alignment::Start};              ///< Horizontal alignment for header and cells in this column
    bool sortable{false};                   ///< Whether clicking the column header cycles sort direction
    bool resizable{true};                   ///< Whether the right border of this column can be dragged to resize
};

/// Per-cell alignment override when using `table.Cell(...)`.
struct TableCellOptions {
    keel::Optional<Alignment> align{keel::kNullOpt}; ///< Override horizontal alignment (nullopt = inherit from TableColumn)
};

/// Per-row visual & interaction options.
struct TableRowOptions {
    keel::Optional<UiVariant> tint{keel::kNullOpt}; ///< Optional subtle row background tint (Success/Warning/Danger/Info/Primary)
    bool highlighted{false};                        ///< Force hover-style row highlight (e.g. while a row context menu is open)
    bool disabled{false};                           ///< Suppresses row selection and dims cell contents
};

/// Configuration options for the Table / DataGrid container.
struct TableOptions {
    // --- Virtualization & Row Metrics ---
    keel::usize totalRows{0};                                ///< Total row count (0 = auto-count; >0 enables O(1) virtualized scrolling)
    keel::Optional<keel::f32> rowHeight{keel::kNullOpt};    ///< Row height in points (nullopt = derived from UiSize)
    keel::Optional<keel::f32> headerHeight{keel::kNullOpt}; ///< Sticky header height in points (nullopt = derived from UiSize)

    // --- Selection & Sorting Bindings ---
    bool selectable{true};                                    ///< Enable persistent click/keyboard row selection (when false, rows only highlight on hover/highlighted and do not claim keyboard focus)
    keel::ValueSink<keel::i32> selectedRow{};                       ///< Optional bound index of active/primary selected row (-1 = none)
    bool multiSelect{false};                                  ///< Enable Ctrl+Click toggle, Shift+Click range, Shift+Up/Down & Ctrl+A selection
    keel::IndexListSink selectedRows{};                             ///< Optional bound list of selected row indices when `multiSelect = true`
    keel::ValueSink<keel::i32> sortColumn{};                        ///< Optional bound index of sorted column (-1 = none)
    keel::ValueSink<TableSortDirection> sortDirection{};            ///< Optional bound sort direction (Ascending / Descending / None)
    bool allowUnsorted{false};                                ///< Cycle header clicks through 3 steps (`Ascending -> Descending -> None`) instead of 2 steps

    // --- Appearance & Features ---
    bool stickyHeader{true};                            ///< Pin column header bar at top of viewport
    keel::u32 frozenColumns{0};                         ///< Number of leftmost data columns pinned during horizontal scroll (also pins `#`)
    bool striped{true};                                 ///< Alternating zebra row background shading
    bool gridLines{true};                               ///< Draw vertical column & horizontal row grid lines
    bool hoverableRows{true};                           ///< Highlight row under mouse cursor
    bool resizableColumns{true};                        ///< Allow dragging column dividers in header to resize
    bool reorderableColumns{false};                     ///< Allow dragging column headers horizontally to reorder columns
    bool showRowNumbers{false};                         ///< Prepend an automatic '#' row index column on the left
    bool showFooter{false};                             ///< Show bottom summary footer bar (visible row range, total rows, footerText)
    UiText footerText{};                                ///< Optional right-aligned summary text in footer bar
    UiText emptyText{};                                 ///< Optional centered placeholder text rendered when `totalRows == 0`
    VisibilityPolicy scrollbar{VisibilityPolicy::Auto};

    // --- State, Geometry & Visuals ---
    UiText tooltip{};                                   ///< Optional tooltip when hovering header
    bool disabled{false};
    UiSize size{UiSize::Md};                            ///< Row/header height & typography preset
    AxisSize width{};                                   ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or fixed `dp`)
    AxisSize height{SizeMode::Stretch};                 ///< Vertical sizing policy (`Stretch` in flex parent, `Fit` rows, or fixed `dp`)
    StateColor background{};
    Border border{.width = 1.0f};
};

class TableScope;

/// RAII scope representing a single visible row inside a Table.
class [[nodiscard]] TableRowScope {
public:
    TableRowScope() noexcept = default;
    TableRowScope(
        TableScope* table,
        Context* ctx,
        keel::usize rowIndex,
        bool visible,
        bool selected,
        bool hovered,
        bool clicked,
        bool doubleClicked,
        bool prevDisabled
    ) noexcept
        : m_table(table)
        , m_ctx(ctx)
        , m_rowIndex(rowIndex)
        , m_visible(visible)
        , m_selected(selected)
        , m_hovered(hovered)
        , m_clicked(clicked)
        , m_doubleClicked(doubleClicked)
        , m_prevDisabled(prevDisabled) {}

    ~TableRowScope() noexcept;

    TableRowScope(const TableRowScope&) = delete;
    TableRowScope& operator=(const TableRowScope&) = delete;

    TableRowScope(TableRowScope&& other) noexcept
        : m_table(other.m_table)
        , m_ctx(other.m_ctx)
        , m_rowIndex(other.m_rowIndex)
        , m_visible(other.m_visible)
        , m_selected(other.m_selected)
        , m_hovered(other.m_hovered)
        , m_clicked(other.m_clicked)
        , m_doubleClicked(other.m_doubleClicked)
        , m_prevDisabled(other.m_prevDisabled) {
        other.m_table = nullptr;
        other.m_ctx = nullptr;
        other.m_visible = false;
    }

    TableRowScope& operator=(TableRowScope&& other) noexcept;

    [[nodiscard]] explicit operator bool() const noexcept { return m_visible; }
    [[nodiscard]] keel::usize RowIndex() const noexcept { return m_rowIndex; }
    [[nodiscard]] keel::usize Index() const noexcept { return m_rowIndex; }
    [[nodiscard]] bool Selected() const noexcept { return m_selected; }
    [[nodiscard]] bool Hovered() const noexcept { return m_hovered; }
    [[nodiscard]] bool Clicked() const noexcept { return m_clicked; }
    [[nodiscard]] bool DoubleClicked() const noexcept { return m_doubleClicked; }
    [[nodiscard]] Rect GetBounds() const noexcept;
    [[nodiscard]] Response GetResponse() const noexcept;
    [[nodiscard]] ContainerScope::ResponseArrowProxy operator->() const noexcept {
        return ContainerScope::ResponseArrowProxy{GetResponse()};
    }

private:
    void EndIfNeeded() noexcept;
    TableScope* m_table{nullptr};
    Context* m_ctx{nullptr};
    keel::usize m_rowIndex{0};
    bool m_visible{false};
    bool m_selected{false};
    bool m_hovered{false};
    bool m_clicked{false};
    bool m_doubleClicked{false};
    bool m_prevDisabled{false};
};

/// RAII scope returned by `guikit::Table(...)` providing row virtualization and cell emission methods.
class [[nodiscard]] TableScope {
public:
    TableScope() noexcept = default;
    TableScope(Context* ctx, detail::Node* tableNode, detail::TableData* data) noexcept;
    ~TableScope() noexcept;

    TableScope(const TableScope&) = delete;
    TableScope& operator=(const TableScope&) = delete;

    TableScope(TableScope&& other) noexcept
        : m_ctx(other.m_ctx)
        , m_node(other.m_node)
        , m_data(other.m_data)
        , m_nextAutoRow(other.m_nextAutoRow)
        , m_nextVisibleRow(other.m_nextVisibleRow) {
        other.m_ctx = nullptr;
        other.m_node = nullptr;
        other.m_data = nullptr;
    }

    TableScope& operator=(TableScope&& other) noexcept;

    [[nodiscard]] explicit operator bool() const noexcept { return m_node != nullptr; }
    [[nodiscard]] detail::Node* GetNode() const noexcept { return m_node; }
    [[nodiscard]] Response GetResponse() const noexcept;
    [[nodiscard]] ContainerScope::ResponseArrowProxy operator->() const noexcept {
        return ContainerScope::ResponseArrowProxy{GetResponse()};
    }

    /// First visible row index in the virtualized scroll viewport (inclusive).
    [[nodiscard]] keel::usize FirstVisibleRow() const noexcept;

    /// One-past-last visible row index in the virtualized scroll viewport (exclusive).
    [[nodiscard]] keel::usize EndVisibleRow() const noexcept;

    /// First visible scrollable column index in the horizontal scroll viewport (inclusive).
    [[nodiscard]] keel::usize FirstVisibleColumn() const noexcept;

    /// One-past-last visible scrollable column index in the horizontal scroll viewport (exclusive).
    [[nodiscard]] keel::usize EndVisibleColumn() const noexcept;

    /// Number of left-pinned frozen data columns currently active (clamped to `ColumnCount()`).
    [[nodiscard]] keel::usize FrozenColumnCount() const noexcept;

    /// Total number of columns in this table.
    [[nodiscard]] keel::usize ColumnCount() const noexcept;

    /// Visual-to-logical column order (`ColumnOrder()[visualSlot] == logicalColumnIndex`).
    [[nodiscard]] keel::ArrayRef<keel::usize> ColumnOrder() const noexcept;

    /// Returns true on the frame the user finished dragging a column header to a new position.
    [[nodiscard]] bool ColumnOrderChanged() const noexcept;

    /// Resets interactive column order back to `[0, 1, ..., ColumnCount() - 1]`.
    void ResetColumnOrder() noexcept;

    /// Returns true on the frame the user clicked a sortable column header.
    [[nodiscard]] bool SortChanged() const noexcept;

    /// Active sorted column index (-1 if none).
    [[nodiscard]] keel::i32 SortedColumn() const noexcept;

    /// Active sort direction (None / Ascending / Descending).
    [[nodiscard]] TableSortDirection SortDirection() const noexcept;

    /// Returns true on the frame the selected row(s) changed via click or keyboard navigation.
    [[nodiscard]] bool SelectionChanged() const noexcept;

    /// Currently active/primary selected row index (-1 if none).
    [[nodiscard]] keel::i32 SelectedRow() const noexcept;

    /// Returns true if `rowIndex` is currently selected (supports both single and multi-select).
    [[nodiscard]] bool IsRowSelected(keel::usize rowIndex) const noexcept;

    /// Total number of currently selected rows (0 or 1 in single-select; 0..totalRows in multi-select).
    [[nodiscard]] keel::usize SelectedRowCount() const noexcept;

    /// Sorted ascending view of all currently selected row indices (empty if none).
    [[nodiscard]] keel::ArrayRef<keel::usize> SelectedRows() const noexcept;

    /// Clears all selected rows and resets the active selection anchor.
    void ClearSelection() noexcept;

    /// Row index currently hovered by the mouse cursor (-1 if none).
    [[nodiscard]] keel::i32 HoveredRow() const noexcept;

    /// Forces hover-style highlight on `rowIndex` for the current frame (e.g. while a right-click context menu is open on that row).
    void HighlightRow(keel::usize rowIndex) noexcept;

    /// Row index clicked this frame (-1 if none).
    [[nodiscard]] keel::i32 ClickedRow() const noexcept;

    /// Row index double-clicked this frame (-1 if none).
    [[nodiscard]] keel::i32 DoubleClickedRow() const noexcept;

    /// Begins a table row at explicit `rowIndex`. Returns false if row is outside the visible virtualized range.
    [[nodiscard]] TableRowScope Row(keel::usize rowIndex, const TableRowOptions& opts = {});

    /// Begins the next sequential row (for small static tables without explicit row index loop).
    [[nodiscard]] TableRowScope Row(const TableRowOptions& opts = {}) {
        return Row(m_nextAutoRow++, opts);
    }

    /// Ergonomic O(1) virtualized row iterator (`while (auto row = tbl.NextRow()) { ... }`):
    /// starts directly at `FirstVisibleRow()` and yields only visible rows up to `min(EndVisibleRow(), totalRows)`.
    [[nodiscard]] TableRowScope NextRow(const TableRowOptions& opts = {});

    /// Opens an explicit multi-widget container cell (`NodeType::Cell`) in the current column of the active row.
    /// Note: Single widgets (`guikit::Text`, `guikit::Checkbox`, `guikit::ProgressBar`, `guikit::Button`, etc.)
    /// placed directly inside `if (auto row = table.Row(r))` automatically occupy sequential columns without needing `table.Cell()`.
    [[nodiscard]] ContainerScope Cell(const TableCellOptions& opts = {});

    /// Opens a cell bound to an explicit column index `colIndex` in the active row.
    /// Enables O(1) horizontal column virtualization: emit only frozen columns `0..FrozenColumnCount()`
    /// and visible scrollable columns `FirstVisibleColumn()..EndVisibleColumn()`.
    [[nodiscard]] ContainerScope CellAt(keel::usize colIndex, const TableCellOptions& opts = {});

    /// Lightweight zero-Node text cell rendered directly by `Table` in the next sequential column of the active row.
    void TextCell(UiText text, const TableCellOptions& opts = {});

    /// Lightweight zero-Node text cell rendered directly by `Table` at explicit logical `colIndex` in the active row.
    void TextCellAt(keel::usize colIndex, UiText text, const TableCellOptions& opts = {});

    /// Programmatically scrolls the table viewport so `rowIndex` is visible.
    void ScrollToRow(keel::usize rowIndex);

private:
    friend class TableRowScope;
    void EndActiveRow() noexcept;
    void EndTableIfNeeded() noexcept;

    Context* m_ctx{nullptr};
    detail::Node* m_node{nullptr};
    detail::TableData* m_data{nullptr};
    keel::usize m_nextAutoRow{0};
    keel::usize m_nextVisibleRow{keel::kInvalidIndex};
};

/// High-performance virtualized Table / DataGrid container with sticky headers, sorting, and column resizing.
namespace detail {

class Table {
public:
    [[nodiscard]] static TableScope Open(
        Context& ctx,
        keel::ArrayRef<TableColumn> columns,
        const TableOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    [[nodiscard]] static Vec2 Measure(
        const Node* node,
        keel::f32 availableWidth,
        ICanvas* canvas,
        const UiTheme& theme
    );

    static void Arrange(
        Node* node,
        const Rect& availableRect,
        const UiTheme& theme
    );

    [[nodiscard]] static Rect GetBodyClipRect(
        const Node* node,
        const UiTheme& theme
    );

    static void Update(
        Context& ctx,
        Node* node
    );

    static void RenderBody(
        const Node* node,
        ICanvas& canvas,
        const UiTheme& theme
    );

    static void RenderChromeAndScrollbars(
        const Node* node,
        ICanvas& canvas,
        const UiTheme& theme
    );
};

} // namespace detail

/// Bundle of external selection, sort, and column-order state bindable directly to `guikit::Table(ui, state, columns, opts)`.
struct TableViewState {
    keel::i32 selectedRow{-1};
    keel::Array<keel::usize> selectedRows{};
    keel::i32 sortColumn{-1};
    TableSortDirection sortDirection{TableSortDirection::None};
    keel::Array<keel::usize> columnOrder{};
};

[[nodiscard]] inline TableScope Table(
    Context& ui,
    keel::ArrayRef<TableColumn> columns,
    const TableOptions& opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Table::Open(ui, columns, opts, loc);
}

[[nodiscard]] inline TableScope Table(
    Context& ui,
    TableViewState& state,
    keel::ArrayRef<TableColumn> columns,
    TableOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    if (opts.selectable) {
        if (!opts.selectedRow.valid()) opts.selectedRow = state.selectedRow;
        if (!opts.selectedRows.valid()) opts.selectedRows = state.selectedRows;
    } else {
        state.selectedRow = -1;
        state.selectedRows.clear();
    }
    if (!opts.sortColumn.valid()) opts.sortColumn = state.sortColumn;
    if (!opts.sortDirection.valid()) opts.sortDirection = state.sortDirection;
    return detail::Table::Open(ui, columns, opts, loc);
}

[[nodiscard]] inline TableScope Table(
    Context& ui,
    keel::ArrayRef<TableColumn> columns,
    TableViewState& state,
    TableOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return Table(ui, state, columns, opts, loc);
}

} // namespace guikit
