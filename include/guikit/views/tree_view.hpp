#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sinks.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/tokens.hpp"
#include "guikit/views/table.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;
namespace detail {
struct Node;
struct TreeViewPayload;
struct TreeItemPayload;
} // namespace detail

using TreeColumn = TableColumn;

/// Visual style of hierarchy indentation guide lines in a TreeView.
enum class TreeGuides : keel::u8 {
    None = 0,   ///< Clean indentation without guide lines
    Vertical,   ///< Vertical indent guide lines along open branches
    Connected   ///< Vertical + horizontal L-shaped branch connectors to each child item
};

/// Visual highlight presentation for selected rows in a TreeView.
enum class TreeSelectionStyle : keel::u8 {
    Pill = 0,   ///< Rounded capsule highlight across the row
    Indicator   ///< Subtle tinted row background with a vertical accent bar on the left edge
};

/// Non-owning mutable UTF-8 string sink for `TreeViewOptions::filterText` (accepts `myKeelString`,
/// `mySmallString`, `myFixedString`, `myStdString`, `keel::StringSink`, or `{}` / `nullptr`).
class TreeFilterSink {
public:
    constexpr TreeFilterSink() noexcept = default;
    constexpr TreeFilterSink(decltype(nullptr)) noexcept {}
    constexpr TreeFilterSink(keel::StringSink sink) noexcept : m_sink(sink) {}
    constexpr TreeFilterSink(const TreeFilterSink&) noexcept = default;
    constexpr TreeFilterSink& operator=(const TreeFilterSink&) noexcept = default;

    template <keel::WritableString S>
        requires(!keel::IsConst<S> && !keel::IsSame<keel::Decay<S>, TreeFilterSink>)
    constexpr TreeFilterSink(S& str KEEL_LIFETIMEBOUND) noexcept : m_sink(str) {}

    template <keel::WritableString S>
        requires(!keel::IsReference<S> && !keel::IsSame<keel::Decay<S>, TreeFilterSink>)
    TreeFilterSink(S&&) = delete;

    [[nodiscard]] constexpr bool valid() const noexcept { return m_sink.valid(); }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return m_sink.valid(); }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return !m_sink.valid(); }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return m_sink.valid(); }
    [[nodiscard]] constexpr keel::StringRef as_ref() const noexcept { return m_sink.as_ref(); }
    void assign(keel::StringRef text) const { m_sink.assign(text); }
    [[nodiscard]] constexpr const keel::StringSink& sink() const noexcept { return m_sink; }

private:
    keel::StringSink m_sink{};
};

/// Configuration options for a TreeView hierarchical container.
struct TreeViewOptions {
    UiText title{};                                                 ///< Optional header title displayed in the top bar
    keel::ArrayRef<TableColumn> columns{};                          ///< Optional multi-column definitions (Col 0 = Hierarchy, Col 1..N-1 = trailing cells)
    bool stickyHeader{true};                                        ///< Render column header bar when columns are configured
    bool resizableColumns{true};                                    ///< Allow dragging column dividers in the header bar to resize
    bool gridLines{false};                                          ///< Draw vertical column & horizontal row grid lines
    TreeGuides guides{TreeGuides::Connected};                       ///< Hierarchy guide line style
    TreeSelectionStyle selectionStyle{TreeSelectionStyle::Indicator}; ///< Selection highlight style
    StateColor color{};                                             ///< Accent color override for selection, guides, and checkboxes (Default = theme accent)
    keel::Optional<keel::f32> indent{keel::kNullOpt};               ///< Per-level indentation in points (nullopt = derived from UiSize)
    keel::Optional<keel::f32> rowGap{2.0f};                         ///< Vertical gap between consecutive tree rows
    keel::Optional<keel::f32> rowHeight{keel::kNullOpt};            ///< Explicit row height in dp for deterministic virtualization (nullopt = auto-measured)
    keel::Optional<Padding> padding{keel::kNullOpt};                ///< Internal viewport padding around tree items
    bool striped{false};                                            ///< Alternating subtle row background shading
    bool expandOnSelect{false};                                     ///< Clicking anywhere on a branch row also toggles open/collapsed state
    bool searchable{false};                                         ///< Show built-in search/filter bar at the top
    UiText searchPlaceholder{};                                     ///< Placeholder text for the search input (empty = `UiStrings::treeFilterPlaceholder`)
    TreeFilterSink filterText{};                                    ///< Optional bound external filter query string
    bool showToolbar{false};                                        ///< Show Expand All / Collapse All buttons in the header bar
    ValueSink<keel::i32> selectedIndex{};                           ///< Optional bound 0-based index of the primary selected item (-1 = none)
    ValueSink<Id> selectedId{};                                     ///< Optional bound Id of the primary selected item
    bool multiSelect{false};                                        ///< Enable Ctrl+Click toggle, Shift+Click range & Ctrl+A multi-selection
    IndexListSink selectedIndices{};                                ///< Optional bound list of selected visible traversal indices when `multiSelect = true`
    ValueSink<keel::i32> sortColumn{};                              ///< Optional bound sorted column index (-1 = none)
    ValueSink<TableSortDirection> sortDirection{};                  ///< Optional bound sort direction (`Ascending`, `Descending`, `None`)
    bool allowUnsorted{false};                                      ///< Cycle sortable column headers through 3 steps (`Ascending -> Descending -> None`)
    bool virtualize{true};                                          ///< Cull off-screen rows into O(1) virtual spacers when scrolling large trees
    VisibilityPolicy scrollbar{VisibilityPolicy::Auto};             ///< Scrollbar visibility policy
    bool disabled{false};                                           ///< Disable the entire TreeView and all nested items
    UiSize size{UiSize::Md};                                        ///< Tree row/header sizing token
    AxisSize width{};                                               ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or fixed `dp`)
    AxisSize height{SizeMode::Stretch};                             ///< Vertical sizing policy (`Stretch` in flex parent, `Fit` items, or fixed `dp`)
    StateColor background{};                                        ///< Panel background color (Default = surface, None = transparent)
    Border border{.width = 1.0f};                                   ///< Outer frame border stroke & corner radius
};

/// Configuration options for an individual TreeItem (branch or leaf) inside a TreeView or container.
struct TreeItemOptions {
    UiText text{};                                  ///< Primary item title text
    UiText description{};                           ///< Optional secondary subtitle below text
    UiText detail{};                                ///< Optional inline metadata text on the right side of the row
    UiText badge{};                                 ///< Optional trailing pill badge / counter
    Icon icon{};                                    ///< Optional leading icon (used when collapsed or leaf)
    Icon openIcon{};                                ///< Optional leading icon when expanded (falls back to icon if invalid)
    StateColor color{};                             ///< Optional per-item accent color override
    bool defaultOpen{true};                         ///< Initial open state for branch nodes when managed by Context
    bool selected{false};                           ///< Explicit selection state override
    ValueSink<bool> checked{};                      ///< Optional bound boolean checkbox state (renders interactive checkbox when bound)
    bool indeterminate{false};                      ///< Renders checkbox in indeterminate [-] tri-state
    bool forceBranch{false};                        ///< Forces rendering the expand/collapse chevron even if no child TreeItems are emitted
    keel::Optional<keel::f32> controlWidth{keel::kNullOpt}; ///< Optional explicit width in points for embedded trailing control slot
    UiText tooltip{};                               ///< Optional floating tooltip on hover
    bool disabled{false};                           ///< Disable this item and its children
    UiSize size{UiSize::None};                      ///< Item row size (None = inherit from parent TreeItem / TreeView, fallback Md)
    StateColor background{};                        ///< Optional custom row background override
    Border border{};                                ///< Optional custom row border override
};

class TreeItemScope;

/// RAII scope returned by `guikit::TreeView(...)`.
class [[nodiscard]] TreeViewScope : public ContainerScope {
public:
    TreeViewScope() noexcept : ContainerScope(nullptr, nullptr) {}
    TreeViewScope(Context* ctx, detail::Node* scrollNode, detail::TreeViewPayload* payload) noexcept
        : ContainerScope(ctx, scrollNode), m_payload(payload) {}

    ~TreeViewScope() noexcept;

    TreeViewScope(const TreeViewScope&) = delete;
    TreeViewScope& operator=(const TreeViewScope&) = delete;

    TreeViewScope(TreeViewScope&& other) noexcept
        : ContainerScope(keel::move(other)), m_payload(other.m_payload) {
        other.m_payload = nullptr;
    }

    TreeViewScope& operator=(TreeViewScope&& other) noexcept {
        if (this != &other) {
            Finalize();
            ContainerScope::operator=(keel::move(other));
            m_payload = other.m_payload;
            other.m_payload = nullptr;
        }
        return *this;
    }

    /// Emits a collapsible branch node (`operator bool()` is `true` strictly when expanded — true `O(0)` subtree culling).
    [[nodiscard]] TreeItemScope Item(
        TreeItemOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
    template <typename TextT>
        requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions> && !keel::IsSame<keel::RemoveCvRef<TextT>, bool>)
    [[nodiscard]] TreeItemScope Item(
        TextT&& label,
        TreeItemOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
    [[nodiscard]] TreeItemScope Item(
        bool& open,
        TreeItemOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
    template <typename TextT>
        requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions>)
    [[nodiscard]] TreeItemScope Item(
        bool& open,
        TextT&& label,
        TreeItemOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Emits a leaf node without an expander (`operator bool()` is `true` when the row is inside the virtualized viewport).
    [[nodiscard]] TreeItemScope Leaf(
        TreeItemOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
    template <typename TextT>
        requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions>)
    [[nodiscard]] TreeItemScope Leaf(
        TextT&& label,
        TreeItemOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Imperatively expands all branch items inside this TreeView.
    void ExpandAll() noexcept;

    /// Imperatively collapses all branch items inside this TreeView.
    void CollapseAll() noexcept;

    /// Returns the active search/filter text for this TreeView.
    [[nodiscard]] keel::StringRef GetFilterText() const noexcept;

    /// Returns the number of visible TreeItems emitted so far in this TreeView during the current frame.
    [[nodiscard]] keel::i32 VisibleItemCount() const noexcept;

    /// First visible row index in the virtualized scroll viewport (inclusive).
    [[nodiscard]] keel::usize FirstVisibleRow() const noexcept;

    /// One-past-last visible row index in the virtualized scroll viewport (exclusive).
    [[nodiscard]] keel::usize EndVisibleRow() const noexcept;

    /// Returns true on the frame a sortable column header was clicked.
    [[nodiscard]] bool SortChanged() const noexcept;
    [[nodiscard]] keel::i32 SortedColumn() const noexcept;
    [[nodiscard]] TableSortDirection SortDirection() const noexcept;

    /// Returns true on the frame selection changed via click or keyboard.
    [[nodiscard]] bool SelectionChanged() const noexcept;
    [[nodiscard]] keel::i32 GetSelectedIndex() const noexcept;
    [[nodiscard]] Id GetSelectedId() const noexcept;
    [[nodiscard]] bool IsIndexSelected(keel::usize index) const noexcept;
    [[nodiscard]] keel::ArrayRef<keel::usize> SelectedIndices() const noexcept;
    void ClearSelection() noexcept;

    /// Returns the outer layout node ID of this TreeView.
    [[nodiscard]] Id GetId() const noexcept;
    /// Returns the outer previous-frame layout bounds of this TreeView (including toolbar and sticky header).
    [[nodiscard]] Rect GetBounds() const noexcept;
    [[nodiscard]] bool IsHovered() const noexcept;
    [[nodiscard]] Response GetResponse() const noexcept;
    [[nodiscard]] ResponseArrowProxy operator->() const noexcept {
        return ResponseArrowProxy{GetResponse()};
    }

private:
    void Finalize() noexcept;
    detail::TreeViewPayload* m_payload{nullptr};
};

/// RAII scope returned by `tree.Item(...)`, `tree.Leaf(...)`, `guikit::TreeItem(...)`, and `guikit::TreeLeaf(...)`.
/// - For **branches** (`tree.Item` / `TreeItem`), `operator bool()` is `true` **strictly when expanded** (`O(0)` subtree culling);
///   use `item.RowCells()` to emit multi-column cells (`Col 1..N-1`) or trailing controls on the branch's own row even when collapsed.
/// - For **leaves** (`tree.Leaf` / `TreeLeaf`), `operator bool()` is `true` when the leaf row is inside the virtualized viewport.
class [[nodiscard]] TreeItemScope : public ContainerScope {
public:
    Response response{};
    bool open{true};
    bool toggled{false};
    bool selected{false};
    bool checkChanged{false};

    TreeItemScope() noexcept : ContainerScope(nullptr, nullptr), m_active(false) {}
    TreeItemScope(
        Context* scopeCtx,
        detail::Node* containerNode,
        Context* rowCtx,
        detail::Node* rowNode,
        detail::TreeItemPayload* payload,
        Response res,
        bool isOpen,
        bool wasToggled,
        bool isSelected,
        bool wasCheckChanged,
        bool activeScope
    ) noexcept
        : ContainerScope(scopeCtx, containerNode)
        , response(res)
        , open(isOpen)
        , toggled(wasToggled)
        , selected(isSelected)
        , checkChanged(wasCheckChanged)
        , m_rowCtx(rowCtx)
        , m_rowNode(rowNode)
        , m_payload(payload)
        , m_active(activeScope) {}

    ~TreeItemScope() noexcept;

    TreeItemScope(const TreeItemScope&) = delete;
    TreeItemScope& operator=(const TreeItemScope&) = delete;

    TreeItemScope(TreeItemScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , response(other.response)
        , open(other.open)
        , toggled(other.toggled)
        , selected(other.selected)
        , checkChanged(other.checkChanged)
        , m_rowCtx(other.m_rowCtx)
        , m_rowNode(other.m_rowNode)
        , m_payload(other.m_payload)
        , m_active(other.m_active) {
        other.m_rowCtx = nullptr;
        other.m_rowNode = nullptr;
        other.m_payload = nullptr;
        other.m_active = false;
    }

    TreeItemScope& operator=(TreeItemScope&& other) noexcept {
        if (this != &other) {
            Finalize();
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            open = other.open;
            toggled = other.toggled;
            selected = other.selected;
            checkChanged = other.checkChanged;
            m_rowCtx = other.m_rowCtx;
            m_rowNode = other.m_rowNode;
            m_payload = other.m_payload;
            m_active = other.m_active;
            other.m_rowCtx = nullptr;
            other.m_rowNode = nullptr;
            other.m_payload = nullptr;
            other.m_active = false;
        }
        return *this;
    }

    /// For branches: `true` strictly when expanded (`open == true` or active search filter).
    /// For leaves: `true` when the leaf row is inside the virtualized viewport.
    [[nodiscard]] explicit constexpr operator bool() const noexcept {
        return m_active && m_node != nullptr;
    }

    [[nodiscard]] constexpr bool IsOpen() const noexcept { return open; }
    [[nodiscard]] constexpr bool IsSelected() const noexcept { return selected; }
    [[nodiscard]] constexpr bool IsRowVisible() const noexcept { return m_rowNode != nullptr; }
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

    /// Opens a scope targeting this item's own row (`Col 1..N-1` cells or trailing controls),
    /// active whenever the row itself is visible in the viewport — even when a branch is collapsed!
    [[nodiscard]] ContainerScope RowCells() noexcept;

    /// Callback convenience wrapper around `RowCells()` (`item.RowCells([&]{ ... });`).
    template <typename Fn>
        requires requires(Fn&& fn) { fn(); }
    void RowCells(Fn&& fn) {
        if (auto cells = RowCells()) {
            fn();
        }
    }

    /// Opens a multi-widget cell container for the next column (`Col 1`, `Col 2`, ...) on this TreeItem row.
    [[nodiscard]] ContainerScope Cell(
        const TableCellOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

private:
    void Finalize() noexcept;
    Context* m_rowCtx{nullptr};
    detail::Node* m_rowNode{nullptr};
    detail::TreeItemPayload* m_payload{nullptr};
    bool m_active{false};
};

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions> && !keel::IsSame<keel::RemoveCvRef<TextT>, bool>)
inline TreeItemScope TreeViewScope::Item(
    TextT&& label,
    TreeItemOptions opts,
    keel::SourceLocation loc
) {
    opts.text = UiText(keel::forward<TextT>(label));
    return Item(keel::move(opts), loc);
}

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions>)
inline TreeItemScope TreeViewScope::Item(
    bool& open,
    TextT&& label,
    TreeItemOptions opts,
    keel::SourceLocation loc
) {
    opts.text = UiText(keel::forward<TextT>(label));
    return Item(open, keel::move(opts), loc);
}

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions>)
inline TreeItemScope TreeViewScope::Leaf(
    TextT&& label,
    TreeItemOptions opts,
    keel::SourceLocation loc
) {
    opts.text = UiText(keel::forward<TextT>(label));
    return Leaf(keel::move(opts), loc);
}

/// Autonomous immediate-mode TreeView and TreeItem implementation.
namespace detail {

class TreeView {
public:
    [[nodiscard]] static TreeViewScope Open(
        Context& ctx,
        const TreeViewOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    [[nodiscard]] static TreeItemScope OpenItem(
        Context& ctx,
        bool* externalOpen,
        const TreeItemOptions& opts = {},
        bool isLeaf = false,
        bool explicitBranch = false,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    [[nodiscard]] static Vec2 MeasureRow(
        const Node* rowNode,
        keel::f32 availableWidth,
        ICanvas* canvas,
        const UiTheme& theme
    ) noexcept;

    static void ArrangeRow(
        Node* rowNode,
        const Rect& availableRect,
        const UiTheme& theme
    ) noexcept;

    static void RenderRow(
        const Node* rowNode,
        ICanvas& canvas,
        const UiTheme& theme
    ) noexcept;

    static void RenderHeader(
        const Node* headerNode,
        ICanvas& canvas,
        const UiTheme& theme
    ) noexcept;

    static void RenderOverlay(
        const Node* outerNode,
        ICanvas& canvas,
        const UiTheme& theme
    ) noexcept;

    static void RenderBranchGuides(
        const Node* branchNode,
        ICanvas& canvas,
        const UiTheme& theme
    ) noexcept;
};

} // namespace detail

[[nodiscard]] inline TreeViewScope TreeView(
    Context& ui,
    TreeViewOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::TreeView::Open(ui, opts, loc);
}

[[nodiscard]] inline TreeViewScope TreeView(
    Context& ui,
    keel::ArrayRef<TableColumn> columns,
    TreeViewOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.columns = columns;
    return guikit::TreeView(ui, keel::move(opts), loc);
}

[[nodiscard]] inline TreeItemScope TreeItem(
    Context& ui,
    TreeItemOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::TreeView::OpenItem(ui, nullptr, opts, /*isLeaf=*/false, /*explicitBranch=*/false, loc);
}

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions> && !keel::IsSame<keel::RemoveCvRef<TextT>, bool>)
[[nodiscard]] inline TreeItemScope TreeItem(
    Context& ui,
    TextT&& text,
    TreeItemOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.text = UiText(keel::forward<TextT>(text));
    return detail::TreeView::OpenItem(ui, nullptr, opts, /*isLeaf=*/false, /*explicitBranch=*/false, loc);
}

[[nodiscard]] inline TreeItemScope TreeItem(
    Context& ui,
    bool& open,
    TreeItemOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::TreeView::OpenItem(ui, &open, opts, /*isLeaf=*/false, /*explicitBranch=*/true, loc);
}

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions>)
[[nodiscard]] inline TreeItemScope TreeItem(
    Context& ui,
    bool& open,
    TextT&& text,
    TreeItemOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.text = UiText(keel::forward<TextT>(text));
    return detail::TreeView::OpenItem(ui, &open, opts, /*isLeaf=*/false, /*explicitBranch=*/true, loc);
}

[[nodiscard]] inline TreeItemScope TreeLeaf(
    Context& ui,
    TreeItemOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::TreeView::OpenItem(ui, nullptr, opts, /*isLeaf=*/true, /*explicitBranch=*/false, loc);
}

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, TreeItemOptions>)
[[nodiscard]] inline TreeItemScope TreeLeaf(
    Context& ui,
    TextT&& text,
    TreeItemOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.text = UiText(keel::forward<TextT>(text));
    return detail::TreeView::OpenItem(ui, nullptr, opts, /*isLeaf=*/true, /*explicitBranch=*/false, loc);
}

} // namespace guikit
