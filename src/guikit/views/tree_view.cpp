#include "guikit/views/tree_view.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/surfaces/box.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/display/empty_state.hpp"
#include "guikit/display/text.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/layout/element.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/engine/solver.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "guikit/controls/checkbox.hpp"
#include "keel/arena.h"
#include "keel/core.h"
#include "keel/hash.h"
#include "keel/math.h"

namespace guikit {

using detail::ElementPayload;
using detail::ScrollState;

constexpr Id kVirtualSpacerId{keel::hash_args("guikit::TreeView::VirtualSpacer")};

namespace detail {

struct TreeItemState {
    bool open{true};
    bool hasChildItems{false};
    keel::u32 seenBulkToggleGen{0};
    Rect chevronRect{};
    Rect checkboxRect{};
    Rect controlsRect{};
    bool suppressClickAfterDoubleClick{false};
};

struct TreeSelectedNavRecord {
    Id idOuter{Id::Null()};
    Id idRow{Id::Null()};
    keel::i32 index{-1};
    keel::i32 parentIndex{-1};
    bool isBranch{false};
    bool isOpen{false};
    bool defaultOpen{true};
    bool hasCheckBinding{false};
};

struct TreeViewState {
    keel::SmallString<128> filterText{};
    Id selectedId{Id::Null()};
    keel::i32 selectedIndex{-1};
    keel::i32 selectionAnchor{-1};
    keel::Array<keel::usize> selectedIndices{};
    keel::i32 sortColumn{-1};
    TableSortDirection sortDirection{TableSortDirection::None};

    keel::u32 bulkToggleGen{0};
    bool bulkToggleOpen{true};
    keel::i32 prevTotalVisible{0};
    keel::f32 measuredRowHeight{0.0f};
    keel::f32 lastViewportHeight{320.0f};
    TreeSelectedNavRecord selNav{};
    Id pendingOpenId{Id::Null()};
    bool pendingOpenValue{false};
    Id pendingCheckToggleId{Id::Null()};
    Id firstRowId{Id::Null()};
    Id lastRowId{Id::Null()};

    keel::usize userColCount{0};
    keel::SmallArray<keel::f32, 16> userColWidths{};
    keel::SmallArray<keel::u8, 16> hasUserColWidth{};
    keel::i32 resizingCol{-1};
    keel::f32 resizeStartX{0.0f};
    keel::f32 resizeStartWidth{0.0f};
    keel::f64 lastDividerClickTime{-10.0};
    keel::i32 lastDividerCol{-1};
    Rect lastHeaderRect{};
    keel::f32 lastColOriginX{0.0f};
    keel::f32 lastColTotalW{0.0f};
};

struct TreeViewPayload {
    Context* ctx{nullptr};
    Node* outerNode{nullptr};
    Node* headerNode{nullptr};
    Node* scrollNode{nullptr};
    TreeViewState* state{nullptr};
    TreeViewOptions opts{};
    keel::StringRef activeFilter{};
    keel::i32 visibleItemCount{0};

    keel::usize firstVisibleRow{0};
    keel::usize endVisibleRow{64};
    keel::f32 estRowHeight{28.0f};
    bool virtualizeActive{false};
    bool sortChanged{false};
    bool selectionChanged{false};

    TreeSelectedNavRecord currSelNav{};
    Id currFirstRowId{Id::Null()};
    Id currLastRowId{Id::Null()};

    keel::usize columnCount{0};
    TableColumn* columns{nullptr};
    keel::f32* resolvedColX{nullptr};
    keel::f32* resolvedColW{nullptr};
    keel::i32 hoveredHeaderCol{-1};
    keel::i32 pressedHeaderCol{-1};
    keel::i32 hoveredDividerCol{-1};
    keel::f32 resolvedColOriginX{0.0f};
    keel::f32 resolvedColTotalW{0.0f};
};

struct TreeCellPayload {
    TableCellOptions opts{};
    Alignment resolvedAlign{Alignment::Start};
};

struct TreeItemPayload {
    Context* ctx{nullptr};
    Node* branchNode{nullptr};
    Node* rowNode{nullptr};
    TreeViewPayload* tree{nullptr};
    TreeItemPayload* parentItem{nullptr};
    TreeItemState* state{nullptr};
    TreeItemOptions opts{};
    Id idOuter{Id::Null()};
    Id idRow{Id::Null()};
    keel::u16 depth{0};
    keel::i32 visibleRowIndex{0};
    bool open{true};
    bool effectiveOpen{true};
    bool selected{false};
    bool isLeaf{false};
    bool explicitBranch{false};
    bool hasChildItems{false};
    bool ancestorMatched{false};
    bool matchesFilter{true};
    mutable ICanvas* lastCanvas{nullptr};
};

} // namespace detail

using detail::TreeItemState;
using detail::TreeSelectedNavRecord;
using detail::TreeViewState;
using detail::TreeViewPayload;
using detail::TreeCellPayload;
using detail::TreeItemPayload;

namespace {

bool HasSelectedTreeIdx(const keel::Array<keel::usize>& indices, keel::usize target) noexcept {
    keel::usize lo = 0;
    keel::usize hi = indices.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (indices[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < indices.size() && indices[lo] == target;
}

void InsertSelectedTreeIdx(keel::Array<keel::usize>& indices, keel::usize target) {
    keel::usize lo = 0;
    keel::usize hi = indices.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (indices[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo < indices.size() && indices[lo] == target) return;
    indices.push_back(target);
    for (keel::usize i = indices.size() - 1; i > lo; --i) {
        indices[i] = indices[i - 1];
    }
    indices[lo] = target;
}

void RemoveSelectedTreeIdx(keel::Array<keel::usize>& indices, keel::usize target) noexcept {
    keel::usize lo = 0;
    keel::usize hi = indices.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2;
        if (indices[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo >= indices.size() || indices[lo] != target) return;
    for (keel::usize i = lo + 1; i < indices.size(); ++i) {
        indices[i - 1] = indices[i];
    }
    indices.pop_back();
}

void SetSingleTreeSel(TreeViewState& st, keel::usize rowIdx, Id rowOuterId) {
    st.selectedIndices.clear();
    st.selectedIndices.push_back(rowIdx);
    st.selectedIndex = keel::as<keel::i32>(rowIdx);
    st.selectionAnchor = st.selectedIndex;
    st.selectedId = rowOuterId;
}

void SetRangeTreeSel(TreeViewState& st, keel::usize a, keel::usize b, bool additive) {
    const keel::usize first = keel::min(a, b);
    const keel::usize last = keel::max(a, b);
    if (!additive) {
        st.selectedIndices.clear();
        st.selectedIndices.reserve(last - first + 1);
        for (keel::usize r = first; r <= last; ++r) {
            st.selectedIndices.push_back(r);
        }
    } else {
        for (keel::usize r = first; r <= last; ++r) {
            InsertSelectedTreeIdx(st.selectedIndices, r);
        }
    }
}

void SyncExternalTreeSelIn(TreeViewState& st, const keel::IndexListSink& sink) {
    st.selectedIndices.clear();
    const keel::ArrayRef<keel::usize> src = sink.as_ref();
    st.selectedIndices.reserve(src.size());
    for (keel::usize i = 0; i < src.size(); ++i) {
        InsertSelectedTreeIdx(st.selectedIndices, src[i]);
    }
}

void SyncExternalTreeSelOut(const TreeViewState& st, const keel::IndexListSink& sink) {
    if (!sink.valid()) return;
    sink.clear();
    for (keel::usize i = 0; i < st.selectedIndices.size(); ++i) {
        sink.push_back(st.selectedIndices[i]);
    }
}

void AppendVirtualSpacerRow(Context& ctx, Node* targetParent, keel::f32 rowH, keel::f32 gap) {
    if (!targetParent || rowH <= 0.0f) return;
    if (targetParent->lastChild && targetParent->lastChild->id == kVirtualSpacerId) {
        targetParent->lastChild->fixedHeight += gap + rowH;
        return;
    }
    Node* sp = ctx.AllocPayload<Node>();
    sp->type = NodeType::Box;
    sp->id = kVirtualSpacerId;
    sp->zone = ctx.GetZone();
    sp->widthMode = SizeMode::Stretch;
    sp->heightMode = SizeMode::Fixed;
    sp->fixedHeight = rowH;
    sp->backgroundColor = Color::Transparent();
    sp->borderColor = Color::Transparent();
    targetParent->AddChild(sp);
}

bool ContainsIgnoreCase(keel::StringRef haystack, keel::StringRef needle) noexcept {
    if (needle.empty()) return true;
    return TextUtil::FindCaseInsensitive(haystack, needle) != keel::kInvalidIndex;
}

keel::f32 AlignToFactor(Alignment align) noexcept {
    switch (align) {
        case Alignment::Center: return 0.5f;
        case Alignment::End:    return 1.0f;
        default:                return 0.0f;
    }
}

keel::f32 ResolveTreeHeaderHeight(UiSize size, const UiTheme& theme) noexcept {
    switch (size.GetPreset()) {
        case UiSize::Preset::Xs: return 22.0f;
        case UiSize::Preset::Sm: return 26.0f;
        case UiSize::Preset::Lg: return 36.0f;
        case UiSize::Preset::Xl: return 42.0f;
        case UiSize::Preset::Md:
        case UiSize::Preset::None:
            return 30.0f;
        default:
            return 30.0f * theme.SizeFactor(size);
    }
}

void ResolveTreeColumns(TreeViewPayload& tree, keel::f32 totalW, const UiTheme& /*theme*/) noexcept {
    if (tree.columnCount == 0 || !tree.columns || !tree.resolvedColX || !tree.resolvedColW) return;
    const keel::f32 scale = 1.0f;
    const keel::f32 availW = keel::max(0.0f, totalW);

    keel::f32 fixedSum = 0.0f;
    keel::f32 flexSum = 0.0f;

    for (keel::usize i = 0; i < tree.columnCount; ++i) {
        const auto& col = tree.columns[i];
        const keel::f32 minW = keel::max(36.0f * scale, col.minWidth * scale);
        const keel::f32 maxW = (col.maxWidth > 0.0f) ? (col.maxWidth * scale) : 100000.0f;

        if (tree.state && i < tree.state->hasUserColWidth.size() && tree.state->hasUserColWidth[i] != 0u) {
            const keel::f32 w = keel::clamp(tree.state->userColWidths[i] * scale, minW, maxW);
            tree.resolvedColW[i] = w;
            fixedSum += w;
        } else if (col.width > 0.0f) {
            const keel::f32 w = keel::clamp(col.width * scale, minW, maxW);
            tree.resolvedColW[i] = w;
            fixedSum += w;
        } else {
            tree.resolvedColW[i] = 0.0f;
            flexSum += keel::max(0.1f, col.flex);
        }
    }

    const keel::f32 remainingW = keel::max(0.0f, availW - fixedSum);
    keel::f32 curX = 0.0f;

    for (keel::usize i = 0; i < tree.columnCount; ++i) {
        const auto& col = tree.columns[i];
        const keel::f32 minW = keel::max(36.0f * scale, col.minWidth * scale);
        const keel::f32 maxW = (col.maxWidth > 0.0f) ? (col.maxWidth * scale) : 100000.0f;

        if (tree.resolvedColW[i] <= 0.0f) {
            const keel::f32 weight = keel::max(0.1f, col.flex);
            const keel::f32 flexShare = (flexSum > 0.0f) ? (remainingW * (weight / flexSum)) : minW;
            tree.resolvedColW[i] = keel::clamp(keel::round(flexShare), minW, maxW);
        }

        if (i + 1 == tree.columnCount && flexSum > 0.0f &&
            !(tree.state && i < tree.state->hasUserColWidth.size() && tree.state->hasUserColWidth[i] != 0u) &&
            curX + tree.resolvedColW[i] < availW) {
            tree.resolvedColW[i] = keel::min(maxW, availW - curX);
        }

        tree.resolvedColX[i] = curX;
        curX += tree.resolvedColW[i];
    }
}

keel::f32 ResolveIndentStep(const TreeViewPayload* tree, UiSize size, const UiTheme& theme) noexcept {
    if (tree && tree->opts.indent.has_value()) {
        return keel::max(8.0f, *tree->opts.indent);
    }
    const ComponentMetrics& cm = theme.GetMetrics(size);
    return keel::max(14.0f, keel::round(cm.defaultHeight * 0.50f));
}

struct RowMetrics {
    keel::f32 padX{8.0f};
    keel::f32 padY{4.0f};
    keel::f32 gap{6.0f};
    keel::f32 indentStep{18.0f};
    keel::f32 indentWidth{0.0f};
    keel::f32 chevronSlotW{14.0f};
    keel::f32 chevronSize{11.0f};
    keel::f32 checkboxSize{15.0f};
    keel::f32 iconSize{15.0f};
    keel::f32 labelFont{13.0f};
    keel::f32 descFont{11.0f};
    keel::f32 detailFont{12.0f};
    keel::f32 badgeFont{11.0f};
    keel::f32 minRowH{28.0f};
};

RowMetrics ComputeRowMetrics(
    const TreeItemPayload& p,
    UiSize size,
    const UiTheme& theme
) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);

    RowMetrics rm{};
    rm.labelFont = theme.ResolveFontSize(p.opts.text, TextRole::LabelMedium, size);
    rm.descFont = theme.ResolveFontSize(p.opts.description, TextRole::LabelSmall, size);
    rm.detailFont = theme.ResolveFontSize(p.opts.detail, TextRole::LabelMedium, size);
    rm.badgeFont = theme.ResolveFontSize(p.opts.badge, TextRole::LabelSmall, size);
    rm.padX = keel::max(6.0f, keel::round(cm.paddingX * 0.65f));
    rm.padY = keel::max(2.0f, keel::round(cm.paddingY * 0.55f));
    rm.gap = keel::max(4.0f, keel::round(cm.itemGap * 0.85f));
    rm.indentStep = ResolveIndentStep(p.tree, size, theme);
    rm.indentWidth = keel::as<keel::f32>(p.depth) * rm.indentStep;
    rm.chevronSize = keel::max(9.0f, keel::round(rm.labelFont * 0.85f));
    rm.chevronSlotW = keel::max(13.0f, rm.chevronSize + 3.0f);
    rm.checkboxSize = keel::max(12.0f, keel::round(cm.defaultHeight * 0.48f));
    rm.iconSize = keel::max(12.0f, keel::round(rm.labelFont * 1.12f));
    rm.minRowH = keel::max(18.0f, keel::round(cm.defaultHeight * 0.85f));
    return rm;
}

Vec2 MeasureEmbeddedChild(
    const Node* child,
    keel::f32 availRowWidth,
    bool singleChildInRow,
    keel::Optional<keel::f32> rowControlWidth,
    const RowMetrics& rm,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (!child || child->isSpacer) return {0.0f, 0.0f};
    const UiTheme& childTheme = child->GetTheme(theme);

    // Container cell (e.g., item.Cell() or ui.Row()) containing multiple grandchildren
    if (child->firstChild != nullptr &&
        (child->type == NodeType::Cell || child->type == NodeType::Row ||
         child->type == NodeType::Column || child->type == NodeType::Box)) {
        keel::f32 sumW = 0.0f;
        keel::f32 maxH = 0.0f;
        keel::u32 gcCount = 0;
        const keel::f32 gap = (child->gap > 0.0f) ? child->gap : rm.gap;
        for (const Node* gc = child->firstChild; gc != nullptr; gc = gc->nextSibling) {
            const Vec2 gm = MeasureEmbeddedChild(gc, availRowWidth, false, keel::kNullOpt, rm, canvas, childTheme);
            if (child->direction == FlexDirection::Column) {
                sumW = keel::max(sumW, gm.x);
                maxH += gm.y;
            } else {
                sumW += gm.x;
                maxH = keel::max(maxH, gm.y);
            }
            ++gcCount;
        }
        if (gcCount > 1) {
            if (child->direction == FlexDirection::Column) {
                maxH += keel::as<keel::f32>(gcCount - 1) * gap;
            } else {
                sumW += keel::as<keel::f32>(gcCount - 1) * gap;
            }
        }
        return {sumW + child->padding.Horizontal(), maxH + child->padding.Vertical()};
    }

    Vec2 intr = child->measureFn
        ? child->measureFn(child, 0.0f, canvas, childTheme)
        : child->intrinsicSize;
    if (child->widthMode == SizeMode::Fixed && child->fixedWidth > 0.0f) {
        intr.x = child->fixedWidth;
    }
    if (child->heightMode == SizeMode::Fixed && child->fixedHeight > 0.0f) {
        intr.y = child->fixedHeight;
    }

    const bool isPlainOrBadgeElement = (child->type == NodeType::Element && child->firstChild == nullptr);
    keel::f32 cw = intr.x;
    if (rowControlWidth.has_value() && *rowControlWidth > 0.0f && singleChildInRow) {
        cw = *rowControlWidth;
    } else if (child->widthMode == SizeMode::Fixed && child->fixedWidth > 0.0f) {
        cw = child->fixedWidth;
    } else if (child->widthMode == SizeMode::Stretch && !isPlainOrBadgeElement) {
        cw = keel::max(intr.x, 130.0f);
        if (availRowWidth > 0.0f) {
            cw = keel::min(cw, availRowWidth * 0.42f);
        }
    }
    return {cw, intr.y};
}

Vec2 MeasureControlsSlot(
    const Node* rowNode,
    const TreeItemPayload& p,
    keel::f32 availRowWidth,
    keel::f32 /*leftContentWidth*/,
    const RowMetrics& rm,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (!rowNode || !rowNode->firstChild) {
        return {0.0f, 0.0f};
    }

    keel::f32 totalW = 0.0f;
    keel::f32 maxH = 0.0f;
    keel::u32 count = 0;
    const bool singleChild = (rowNode->childCount == 1);

    for (const Node* child = rowNode->firstChild; child != nullptr; child = child->nextSibling) {
        const Vec2 cm = MeasureEmbeddedChild(child, availRowWidth, singleChild, p.opts.controlWidth, rm, canvas, theme);
        totalW += cm.x;
        maxH = keel::max(maxH, cm.y);
        ++count;
    }

    if (count > 1) {
        totalW += keel::as<keel::f32>(count - 1) * rm.gap;
    }
    return {totalW, maxH};
}

TreeViewPayload* FindEnclosingTreeView(Context& ctx) noexcept {
    for (Node* curr = ctx.GetCurrentContainer(); curr != nullptr; curr = curr->parent) {
        if (curr->type == NodeType::ScrollArea && curr->parent && curr->parent->type == NodeType::TreeView) {
            return curr->parent->As<TreeViewPayload>();
        }
        if (curr->type == NodeType::TreeView) {
            return curr->As<TreeViewPayload>();
        }
    }
    return nullptr;
}

} // namespace

TreeViewScope::~TreeViewScope() noexcept {
    Finalize();
}

void TreeViewScope::Finalize() noexcept {
    if (!m_payload || !m_ctx) {
        return;
    }
    TreeViewPayload* p = m_payload;
    m_payload = nullptr;

    if (p->visibleItemCount == 0 && m_node) {
        if (!p->activeFilter.empty()) {
            keel::discard(guikit::EmptyState(*m_ctx, m_ctx->GetStrings().noMatchingItems, {.size = p->opts.size}));
        } else if (!p->opts.emptyText.empty()) {
            keel::discard(guikit::EmptyState(*m_ctx, p->opts.emptyText, {.size = p->opts.size}));
        }
    }

    if (p->state) {
        if (p->opts.selectedIndex && !p->selectionChanged) {
            *p->opts.selectedIndex = p->state->selectedIndex;
        }
        p->state->prevTotalVisible = p->visibleItemCount;
        p->state->selNav = p->currSelNav;
        p->state->pendingOpenId = Id::Null();
        p->state->pendingCheckToggleId = Id::Null();
        p->state->firstRowId = p->currFirstRowId;
        p->state->lastRowId = p->currLastRowId;
        if (p->scrollNode && p->scrollNode->computedRect.h > 0.0f) {
            p->state->lastViewportHeight = p->scrollNode->computedRect.h;
        }
    }
}

TreeItemScope TreeViewScope::Item(TreeItemOptions opts, keel::CallSite loc) {
    if (!m_ctx) return TreeItemScope{};
    return detail::TreeView::OpenItem(*m_ctx, nullptr, opts, /*isLeaf=*/false, /*explicitBranch=*/true, loc);
}

TreeItemScope TreeViewScope::Item(bool& open, TreeItemOptions opts, keel::CallSite loc) {
    if (!m_ctx) return TreeItemScope{};
    return detail::TreeView::OpenItem(*m_ctx, &open, opts, /*isLeaf=*/false, /*explicitBranch=*/true, loc);
}

TreeItemScope TreeViewScope::Leaf(TreeItemOptions opts, keel::CallSite loc) {
    if (!m_ctx) return TreeItemScope{};
    return detail::TreeView::OpenItem(*m_ctx, nullptr, opts, /*isLeaf=*/true, /*explicitBranch=*/false, loc);
}

void TreeViewScope::ExpandAll() noexcept {
    if (m_payload && m_payload->state) {
        m_payload->state->bulkToggleGen++;
        m_payload->state->bulkToggleOpen = true;
        if (m_ctx) m_ctx->InvalidateAll();
    }
}

void TreeViewScope::CollapseAll() noexcept {
    if (m_payload && m_payload->state) {
        m_payload->state->bulkToggleGen++;
        m_payload->state->bulkToggleOpen = false;
        if (m_ctx) m_ctx->InvalidateAll();
    }
}

keel::StringRef TreeViewScope::GetFilterText() const noexcept {
    return m_payload ? m_payload->activeFilter : keel::StringRef{};
}

keel::i32 TreeViewScope::VisibleItemCount() const noexcept {
    return m_payload ? m_payload->visibleItemCount : 0;
}

keel::usize TreeViewScope::FirstVisibleRow() const noexcept {
    return m_payload ? m_payload->firstVisibleRow : 0u;
}

keel::usize TreeViewScope::EndVisibleRow() const noexcept {
    return m_payload ? m_payload->endVisibleRow : 0u;
}

bool TreeViewScope::SortChanged() const noexcept {
    return m_payload ? m_payload->sortChanged : false;
}

keel::i32 TreeViewScope::SortedColumn() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->sortColumn : -1;
}

TableSortDirection TreeViewScope::SortDirection() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->sortDirection : TableSortDirection::None;
}

bool TreeViewScope::SelectionChanged() const noexcept {
    return m_payload ? m_payload->selectionChanged : false;
}

keel::i32 TreeViewScope::GetSelectedIndex() const noexcept {
    if (!m_payload) return -1;
    if (m_payload->opts.selectedIndex) return *m_payload->opts.selectedIndex;
    return m_payload->state ? m_payload->state->selectedIndex : -1;
}

Id TreeViewScope::GetSelectedId() const noexcept {
    if (!m_payload) return Id::Null();
    if (m_payload->opts.selectedId) return *m_payload->opts.selectedId;
    return m_payload->state ? m_payload->state->selectedId : Id::Null();
}

bool TreeViewScope::IsIndexSelected(keel::usize index) const noexcept {
    if (!m_payload || !m_payload->state) return false;
    return HasSelectedTreeIdx(m_payload->state->selectedIndices, index);
}

keel::ArrayRef<keel::usize> TreeViewScope::SelectedIndices() const noexcept {
    if (!m_payload || !m_payload->state || m_payload->state->selectedIndices.empty()) return {};
    return keel::ArrayRef<keel::usize>(m_payload->state->selectedIndices.data(), m_payload->state->selectedIndices.size());
}

void TreeViewScope::ClearSelection() noexcept {
    if (!m_payload || !m_payload->state) return;
    m_payload->state->selectedIndex = -1;
    m_payload->state->selectionAnchor = -1;
    m_payload->state->selectedId = Id::Null();
    m_payload->state->selectedIndices.clear();
    m_payload->selectionChanged = true;
    if (m_payload->opts.selectedIndex) *m_payload->opts.selectedIndex = -1;
    if (m_payload->opts.selectedId) *m_payload->opts.selectedId = Id::Null();
    SyncExternalTreeSelOut(*m_payload->state, m_payload->opts.selectedIndices);
    if (m_ctx) m_ctx->InvalidateAll();
}

Id TreeViewScope::GetId() const noexcept {
    if (m_payload && m_payload->outerNode) return m_payload->outerNode->id;
    return ContainerScope::GetId();
}

Rect TreeViewScope::GetBounds() const noexcept {
    if (m_ctx && m_payload && m_payload->outerNode) {
        return m_ctx->GetPrevFrameBounds(m_payload->outerNode->id);
    }
    return ContainerScope::GetBounds();
}

bool TreeViewScope::IsHovered() const noexcept {
    Node* outer = (m_payload && m_payload->outerNode) ? m_payload->outerNode : m_node;
    if (!m_ctx || !outer || outer->disabled) return false;
    const Rect bounds = GetBounds();
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) return false;
    return m_ctx->IsRectHovered(outer->id, bounds);
}

Response TreeViewScope::GetResponse() const noexcept {
    Response res{};
    Node* outer = (m_payload && m_payload->outerNode) ? m_payload->outerNode : m_node;
    if (!m_ctx || !outer) return res;
    res.id = outer->id;
    res.ctx = m_ctx;
    res.rect = GetBounds();
    if (outer->disabled || res.rect.w <= 0.0f || res.rect.h <= 0.0f) {
        return res;
    }
    res.hovered = m_ctx->IsRectHovered(outer->id, res.rect);
    if (res.hovered) {
        const bool childActive = m_ctx->GetActiveId().IsValid() && m_ctx->GetActiveId() != outer->id;
        res.clicked = !childActive && m_ctx->IsMouseClicked();
        res.doubleClicked = !childActive && m_ctx->IsMouseDoubleClicked();
        res.rightClicked = m_ctx->IsRightMouseClicked();
        res.pressed = !childActive && m_ctx->IsMouseDown();
    }
    return res;
}

TreeItemScope::~TreeItemScope() noexcept {
    Finalize();
}

ContainerScope TreeItemScope::RowCells() noexcept {
    if (!m_rowCtx || !m_rowNode) {
        return ContainerScope(nullptr, nullptr);
    }
    m_rowCtx->PushContainer(m_rowNode);
    return ContainerScope(m_rowCtx, m_rowNode);
}

ContainerScope TreeItemScope::Cell(
    const TableCellOptions& opts,
    keel::CallSite loc
) {
    if (!m_rowCtx || !m_rowNode) {
        return ContainerScope(nullptr, nullptr);
    }
    m_rowCtx->PushContainer(m_rowNode);
    const Id cellId = m_rowCtx->MakeChildId(loc);
    const UiSize activeSize = m_rowNode->uiSize;
    const UiTheme& theme = m_rowCtx->GetTheme();
    const ComponentMetrics& cm = theme.GetMetrics(activeSize);

    Node* cellNode = m_rowCtx->CreateNode(NodeType::Cell, cellId);
    cellNode->direction = FlexDirection::Row;
    cellNode->gap = keel::max(4.0f, keel::round(cm.itemGap * 0.85f)) * cellNode->GetDensity();
    cellNode->align = Alignment::Center;
    cellNode->widthMode = SizeMode::Fit;
    cellNode->heightMode = SizeMode::Fit;
    cellNode->uiSize = activeSize;

    auto* cp = m_rowCtx->AllocPayload<TreeCellPayload>();
    cp->opts = opts;
    cellNode->SetPayload(cp);

    m_rowCtx->PopContainer(m_rowNode);
    m_rowCtx->PushContainer(cellNode);
    return ContainerScope(m_rowCtx, cellNode);
}

void TreeItemScope::Finalize() noexcept {
    if (!m_payload) {
        return;
    }
    TreeItemPayload* p = m_payload;
    m_payload = nullptr;

    if (p->rowNode) {
        const bool isBranchNow = !p->isLeaf && (p->hasChildItems || p->opts.forceBranch || p->explicitBranch || !p->opts.defaultOpen);
        keel::u64 h = keel::hash_args(p->rowNode->visualHash, isBranchNow);
        for (const Node* ch = p->rowNode->firstChild; ch != nullptr; ch = ch->nextSibling) {
            keel::hash_append(h, ch->id.value, ch->visualHash, ch->hovered, ch->pressed, ch->checked);
            for (const Node* gc = ch->firstChild; gc != nullptr; gc = gc->nextSibling) {
                keel::hash_append(h, gc->id.value, gc->visualHash, gc->hovered, gc->pressed, gc->checked);
            }
        }
        p->rowNode->visualHash = h;
    }

    if (p->tree && p->visibleRowIndex == p->tree->currSelNav.index) {
        p->tree->currSelNav.isBranch = !p->isLeaf && (p->hasChildItems || p->opts.forceBranch || p->explicitBranch || !p->opts.defaultOpen);
    }

    const bool filterActive = (p->tree != nullptr && !p->tree->activeFilter.empty());
    if (filterActive && !p->matchesFilter && p->rowNode) {
        const keel::StringRef q = p->tree->activeFilter;
        auto nodeMatches = [&](const Node* n) noexcept -> bool {
            if (!n) return false;
            if (!n->text.empty() && ContainsIgnoreCase(n->text, q)) return true;
            if (n->type == NodeType::Element) {
                if (const auto* ep = n->As<ElementPayload>()) {
                    if (ContainsIgnoreCase(ep->opts.label.text, q) ||
                        ContainsIgnoreCase(ep->opts.description.text, q) ||
                        ContainsIgnoreCase(ep->opts.badge.text, q)) {
                        return true;
                    }
                }
            }
            return false;
        };
        for (const Node* ch = p->rowNode->firstChild; ch != nullptr && !p->matchesFilter; ch = ch->nextSibling) {
            if (nodeMatches(ch)) {
                p->matchesFilter = true;
            } else if (ch->type == NodeType::Cell || ch->type == NodeType::Row ||
                       ch->type == NodeType::Column || ch->type == NodeType::Box) {
                for (const Node* gc = ch->firstChild; gc != nullptr; gc = gc->nextSibling) {
                    if (nodeMatches(gc)) {
                        p->matchesFilter = true;
                        break;
                    }
                }
            }
        }
        if (p->matchesFilter) {
            for (TreeItemPayload* anc = p->parentItem; anc != nullptr; anc = anc->parentItem) {
                anc->matchesFilter = true;
            }
        }
    }

    if (filterActive && !p->matchesFilter) {
        if (p->branchNode && p->branchNode->parent) {
            p->branchNode->parent->RemoveChild(p->branchNode);
        }
        p->tree->visibleItemCount = p->visibleRowIndex;
    }
}

TreeViewScope detail::TreeView::Open(
    Context& ctx,
    const TreeViewOptions& opts,
    keel::CallSite loc
) {
    const Id idTree = ctx.MakeChildId(loc);
    const Id idScroll = Id{keel::hash_args(idTree, 0x72EE'5C80'0001ULL)};

    const UiSize activeSize = !opts.size.IsNone() ? opts.size : UiSize::Md;
    Node* outerNode = ctx.CreateNode(NodeType::TreeView, idTree, opts.disabled);
    const UiTheme& theme = outerNode->GetTheme(ctx.GetTheme());
    const auto& pal = theme.palette;
    const keel::f32 density = outerNode->GetDensity();
    const bool activeDisabled = outerNode->disabled;

    ctx.RegisterFocusable(idTree, activeDisabled);

    TreeViewState& st = ctx.GetOrCreatePersistentState<TreeViewState>(idTree);
    auto& scrollState = ctx.GetOrCreatePersistentState<ScrollState>(idScroll);

    bool externalSelIdxChanged = false;
    if (opts.multiSelect) {
        if (opts.selectedIndices.valid()) {
            SyncExternalTreeSelIn(st, opts.selectedIndices);
            if (opts.selectedIndex) {
                if (*opts.selectedIndex != st.selectedIndex) {
                    externalSelIdxChanged = true;
                }
                st.selectedIndex = *opts.selectedIndex;
            }
            if (opts.selectedId) {
                st.selectedId = *opts.selectedId;
            } else if (externalSelIdxChanged) {
                st.selectedId = Id::Null();
            }
        } else if (opts.selectedIndex && *opts.selectedIndex != st.selectedIndex) {
            externalSelIdxChanged = true;
            if (*opts.selectedIndex >= 0) {
                SetSingleTreeSel(st, keel::as<keel::usize>(*opts.selectedIndex), opts.selectedId ? *opts.selectedId : Id::Null());
            } else {
                st.selectedIndex = -1;
                st.selectedId = Id::Null();
                st.selectionAnchor = -1;
                st.selectedIndices.clear();
            }
        }
    } else {
        if (opts.selectedIndex != nullptr && *opts.selectedIndex != st.selectedIndex) {
            externalSelIdxChanged = true;
            st.selectedIndex = *opts.selectedIndex;
            if (opts.selectedId == nullptr) {
                st.selectedId = Id::Null();
            }
        }
        if (opts.selectedId != nullptr) {
            st.selectedId = *opts.selectedId;
        }
        st.selectedIndices.clear();
        if (st.selectedIndex >= 0) {
            st.selectedIndices.push_back(keel::as<keel::usize>(st.selectedIndex));
            st.selectionAnchor = st.selectedIndex;
        } else {
            st.selectionAnchor = -1;
        }
    }
    if (opts.sortColumn) {
        st.sortColumn = *opts.sortColumn;
    }
    if (opts.sortDirection) {
        st.sortDirection = *opts.sortDirection;
    }

    const ComponentMetrics& cmBase = theme.GetMetrics(activeSize);
    const keel::f32 defaultRowH = keel::max(18.0f, keel::round(cmBase.defaultHeight * 0.85f));
    const keel::f32 effRowH = opts.rowHeight.has_value()
        ? keel::max(18.0f, *opts.rowHeight)
        : ((st.measuredRowHeight > 0.0f) ? st.measuredRowHeight : defaultRowH);
    const keel::f32 effRowGap = (opts.gridLines && (!opts.rowGap.has_value() || *opts.rowGap == 2.0f))
        ? 0.0f
        : ((opts.rowGap.has_value() ? *opts.rowGap : 2.0f) * density);
    const keel::f32 rowStep = keel::max(1.0f, effRowH + effRowGap);
    const keel::f32 prevScrollViewH = keel::max(effRowH, st.lastViewportHeight);

    auto scrollRowIntoView = [&](keel::i32 visIdx) {
        const keel::f32 topPad = opts.padding.has_value()
            ? theme.ResolvePadding(*opts.padding, activeSize, density).top
            : ((opts.columns.size() > 0) ? (opts.gridLines ? 0.0f : 4.0f * density) : 6.0f * density);
        const keel::f32 rTop = topPad + keel::as<keel::f32>(visIdx) * rowStep;
        const keel::f32 rBot = rTop + effRowH;
        if (rTop < scrollState.offset.y) {
            scrollState.offset.y = keel::max(0.0f, rTop - topPad);
        } else if (rBot > scrollState.offset.y + prevScrollViewH) {
            scrollState.offset.y = keel::max(0.0f, rBot - prevScrollViewH);
        }
    };

    if ((externalSelIdxChanged || opts.scrollToSelected) && st.selectedIndex >= 0) {
        scrollRowIntoView(st.selectedIndex);
        ctx.InvalidateAll();
        ctx.RequestRepaint(2);
    }

    // Handle keyboard navigation across all visible tree items (O(1) even for 50,000+ virtualized rows!)
    const Rect prevTreeBounds = ctx.GetPrevFrameBounds(idTree);
    const bool treeHovered = prevTreeBounds.w > 0.0f && ctx.IsRectHovered(idTree, prevTreeBounds);
    const bool selRowFocused = st.selNav.idRow.IsValid() && ctx.IsFocused(st.selNav.idRow);
    const bool anyRowFocused = ctx.IsFocused(idTree) || selRowFocused;
    const bool anyRowFocusVisible = ctx.IsFocusVisible(idTree) || (st.selNav.idRow.IsValid() && ctx.IsFocusVisible(st.selNav.idRow));
    const keel::i32 currentVisIdx = (st.selNav.index >= 0) ? st.selNav.index : st.selectedIndex;

    bool keySelectionChanged = false;
    if (!activeDisabled && anyRowFocused && !ctx.WantsTextInput() && st.prevTotalVisible > 0) {
        auto selectVisibleAt = [&](keel::i32 visIdx, bool extendRange) {
            visIdx = keel::clamp(visIdx, 0, st.prevTotalVisible - 1);
            if (opts.multiSelect && extendRange && st.selectionAnchor >= 0) {
                SetRangeTreeSel(st, keel::as<keel::usize>(st.selectionAnchor), keel::as<keel::usize>(visIdx), false);
                st.selectedIndex = visIdx;
                st.selectedId = Id::Null();
            } else {
                SetSingleTreeSel(st, keel::as<keel::usize>(visIdx), Id::Null());
            }
            if (opts.selectedIndex) *opts.selectedIndex = visIdx;
            SyncExternalTreeSelOut(st, opts.selectedIndices);
            scrollRowIntoView(visIdx);
            ctx.RequestFocus(idTree, FocusReason::Keyboard);
            ctx.InvalidateAll();
            ctx.RequestRepaint(2);
            keySelectionChanged = true;
        };

        auto setBranchOpen = [&](const TreeSelectedNavRecord& entry, bool newOpen) {
            if (entry.idOuter.IsValid()) {
                st.pendingOpenId = entry.idOuter;
                st.pendingOpenValue = newOpen;
                ctx.GetOrCreatePersistentState<TreeItemState>(entry.idOuter, TreeItemState{.open = entry.defaultOpen}).open = newOpen;
            }
            ctx.InvalidateAll();
            ctx.RequestRepaint(2);
        };

        const keel::i32 pageRows = keel::max(1, keel::as<keel::i32>(prevScrollViewH / rowStep) - 1);
        if (opts.multiSelect && ctx.ConsumeAction(KeyAction::SelectAll)) {
            SetRangeTreeSel(st, 0u, keel::as<keel::usize>(st.prevTotalVisible - 1), false);
            if (st.selectedIndex < 0) st.selectedIndex = 0;
            if (st.selectionAnchor < 0) st.selectionAnchor = 0;
            if (opts.selectedIndex) *opts.selectedIndex = st.selectedIndex;
            SyncExternalTreeSelOut(st, opts.selectedIndices);
            ctx.InvalidateAll();
            keySelectionChanged = true;
        } else if (ctx.ConsumeAction(KeyAction::MoveDown)) {
            selectVisibleAt((currentVisIdx < 0) ? 0 : (currentVisIdx + 1), false);
        } else if (ctx.ConsumeAction(KeyAction::MoveUp)) {
            selectVisibleAt((currentVisIdx <= 0) ? 0 : (currentVisIdx - 1), false);
        } else if (opts.multiSelect && ctx.ConsumeAction(KeyAction::SelectDown)) {
            selectVisibleAt((currentVisIdx < 0) ? 0 : (currentVisIdx + 1), true);
        } else if (opts.multiSelect && ctx.ConsumeAction(KeyAction::SelectUp)) {
            selectVisibleAt((currentVisIdx <= 0) ? 0 : (currentVisIdx - 1), true);
        } else if (ctx.ConsumeAction(KeyAction::MovePageDown)) {
            selectVisibleAt((currentVisIdx < 0) ? 0 : (currentVisIdx + pageRows), false);
        } else if (ctx.ConsumeAction(KeyAction::MovePageUp)) {
            selectVisibleAt((currentVisIdx <= 0) ? 0 : (currentVisIdx - pageRows), false);
        } else if (ctx.ConsumeAction(KeyAction::MoveLineStart) || ctx.ConsumeAction(KeyAction::MoveDocStart)) {
            selectVisibleAt(0, false);
        } else if (ctx.ConsumeAction(KeyAction::MoveLineEnd) || ctx.ConsumeAction(KeyAction::MoveDocEnd)) {
            selectVisibleAt(st.prevTotalVisible - 1, false);
        } else if (currentVisIdx >= 0 && st.selNav.index == currentVisIdx) {
            const auto& cur = st.selNav;
            if (ctx.ConsumeAction(KeyAction::MoveRight)) {
                if (cur.isBranch && !cur.isOpen) {
                    setBranchOpen(cur, true);
                } else if (cur.isBranch && cur.isOpen && (currentVisIdx + 1) < st.prevTotalVisible) {
                    selectVisibleAt(currentVisIdx + 1, false);
                }
            } else if (ctx.ConsumeAction(KeyAction::MoveLeft)) {
                if (cur.isBranch && cur.isOpen) {
                    setBranchOpen(cur, false);
                } else if (cur.parentIndex >= 0) {
                    selectVisibleAt(cur.parentIndex, false);
                }
            } else if (ctx.ConsumeAction(KeyAction::Confirm)) {
                if (cur.isBranch) {
                    setBranchOpen(cur, !cur.isOpen);
                }
            } else if (ctx.ConsumeKey(Key::Space)) {
                if (cur.hasCheckBinding && cur.idOuter.IsValid()) {
                    st.pendingCheckToggleId = cur.idOuter;
                    ctx.InvalidateAll();
                    ctx.RequestRepaint(2);
                } else if (cur.isBranch) {
                    setBranchOpen(cur, !cur.isOpen);
                }
            }
        }
    }

    outerNode->direction = FlexDirection::Column;
    outerNode->gap = 0.0f;
    outerNode->uiSize = activeSize;

    outerNode->widthMode = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    if (opts.width.IsFixed()) {
        outerNode->widthMode = SizeMode::Fixed;
        outerNode->fixedWidth = opts.width.Dp();
    }

    if (opts.height.IsFixed()) {
        outerNode->heightMode = SizeMode::Fixed;
        outerNode->fixedHeight = opts.height.Dp();
    } else if (opts.height.ResolveMode(SizeMode::Stretch) == SizeMode::Fit) {
        outerNode->heightMode = SizeMode::Fit;
    } else if (outerNode->parent &&
               (outerNode->parent->heightMode == SizeMode::Stretch || outerNode->parent->heightMode == SizeMode::Fixed)) {
        outerNode->heightMode = SizeMode::Stretch;
    } else {
        outerNode->heightMode = SizeMode::Fit;
    }

    if (outerNode->parent && outerNode->parent->type == NodeType::Element) {
        Control::SetupNode(
            ctx,
            outerNode,
            ControlSpec{
                .width = opts.width,
                .height = opts.height.IsFixed() ? opts.height : (opts.height.HasCustomStretchWeight() ? opts.height : AxisSize(outerNode->heightMode)),
                .defaultWidthMode = SizeMode::Stretch,
                .defaultHeightMode = SizeMode::Stretch,
                .defaultLayout = ElementLayout::Top
            }
        );
    } else {
        outerNode->flexGrow = Control::ResolveFlexGrow(outerNode->parent, opts.width, opts.height, 1.0f);
    }

    const ChromeMetrics chromeM = theme.Painter().GetChromeMetrics(theme);
    outerNode->SetSurfaceRole((opts.border.width > 0.0f) ? SurfaceRole::Sunken : SurfaceRole::None);
    outerNode->cornerRadius = opts.border.radius.has_value()
        ? *opts.border.radius
        : theme.GetRadius(activeSize);
    outerNode->borderWidth = (opts.border.width > 0.0f) ? opts.border.width : 0.0f;
    outerNode->explicitBorder = opts.border.HasExplicitStroke() ? 1 : 0;
    if (outerNode->borderWidth > 0.0f) {
        const bool showTreeFocusRing = anyRowFocusVisible && !theme.Painter().GetChromeMetrics(theme).suppressFocusRing;
        outerNode->borderColor = theme.ResolveColor(
            opts.border.color,
            treeHovered,
            showTreeFocusRing,
            activeDisabled,
            pal.borderSubtle,
            pal.borderHover,
            pal.focusRing,
            pal.borderSubtle.WithAlphaF(theme.disabledOpacity)
        );
    }
    const bool isSunken = (opts.border.width > 0.0f);
    const Color defaultBg = isSunken ? pal.inputBackground : pal.surface;
    if (opts.background.IsNone()) {
        outerNode->backgroundColor = Color::Transparent();
    } else if (!opts.background.HasAny() || opts.background.IsSurface()) {
        outerNode->backgroundColor = opts.background.IsSurface()
            ? defaultBg.ScaleAlpha(opts.background.alphaScale)
            : defaultBg;
    } else {
        outerNode->backgroundColor = theme.ResolveColor(
            opts.background,
            treeHovered,
            anyRowFocusVisible,
            activeDisabled,
            defaultBg,
            pal.surfaceHover,
            pal.surfaceActive,
            defaultBg.WithAlphaF(theme.disabledOpacity)
        );
    }

    auto* payload = ctx.AllocPayload<TreeViewPayload>();
    payload->ctx = &ctx;
    payload->outerNode = outerNode;
    payload->state = &st;
    payload->opts = opts;
    payload->opts.title = ctx.AllocText(opts.title);
    payload->selectionChanged = keySelectionChanged;
    payload->estRowHeight = effRowH;

    const keel::usize colCount = opts.columns.size();
    payload->columnCount = colCount;
    if (colCount > 0) {
        auto& arena = ctx.GetArena();
        payload->columns = arena.alloc_array<TableColumn>(colCount);
        payload->resolvedColX = arena.alloc_array<keel::f32>(colCount);
        payload->resolvedColW = arena.alloc_array<keel::f32>(colCount);
        for (keel::usize i = 0; i < colCount; ++i) {
            payload->columns[i] = opts.columns[i];
            payload->columns[i].title = ctx.AllocText(opts.columns[i].title);
            payload->columns[i].icon = ctx.AllocIcon(opts.columns[i].icon);
            payload->resolvedColX[i] = 0.0f;
            payload->resolvedColW[i] = 0.0f;
        }
    }
    if (st.userColCount != colCount) {
        st.userColCount = colCount;
        st.userColWidths.resize(colCount, 0.0f);
        st.hasUserColWidth.resize(colCount, 0u);
        for (keel::usize i = 0; i < colCount; ++i) {
            st.userColWidths[i] = 0.0f;
            st.hasUserColWidth[i] = 0u;
        }
        st.resizingCol = -1;
    }

    // Handle column divider resize, double-click reset, and sortable header click
    if (colCount > 0 && opts.stickyHeader && !activeDisabled &&
        st.lastHeaderRect.w > 0.0f && st.lastHeaderRect.h > 0.0f) {
        constexpr keel::f32 scale = 1.0f;
        const keel::f32 gripHalfW = 6.0f;
        const keel::f32 prevOriginX = (st.lastColTotalW > 0.0f) ? st.lastColOriginX : st.lastHeaderRect.x;
        const keel::f32 prevTotalW = (st.lastColTotalW > 0.0f) ? st.lastColTotalW : st.lastHeaderRect.w;
        ResolveTreeColumns(*payload, prevTotalW, theme);

        const Vec2 mousePos = ctx.GetMousePos();
        const bool mouseDown = ctx.IsMouseDown();
        const bool mouseClicked = ctx.IsMouseClicked();
        const Rect headerHitRect(
            st.lastHeaderRect.x - gripHalfW,
            st.lastHeaderRect.y,
            st.lastHeaderRect.w + gripHalfW * 2.0f,
            st.lastHeaderRect.h
        );

        if (st.resizingCol >= 0) {
            ctx.SetCursor(CursorType::ResizeEW);
            if (mouseDown && keel::as<keel::usize>(st.resizingCol) < colCount) {
                const keel::usize colIdx = keel::as<keel::usize>(st.resizingCol);
                const keel::f32 minW = keel::max(36.0f * scale, payload->columns[colIdx].minWidth * scale);
                const keel::f32 maxW = (payload->columns[colIdx].maxWidth > 0.0f)
                    ? (payload->columns[colIdx].maxWidth * scale)
                    : 100000.0f;
                const keel::f32 newW = keel::clamp(st.resizeStartWidth + (mousePos.x - st.resizeStartX), minW, maxW);
                st.userColWidths[colIdx] = newW / scale;
                st.hasUserColWidth[colIdx] = 1u;
                ResolveTreeColumns(*payload, prevTotalW, theme);
                ctx.InvalidateAll();
            } else {
                st.resizingCol = -1;
                if (ctx.GetActiveId() == idTree) {
                    ctx.SetActiveId(Id::Null());
                }
                ctx.InvalidateAll();
            }
        } else if (headerHitRect.Contains(mousePos) && !ctx.IsMouseOccluded(idTree, mousePos)) {
            const keel::f32 localX = mousePos.x - prevOriginX;
            if (opts.resizableColumns) {
                for (keel::usize i = 0; i + 1 < colCount; ++i) {
                    if (!payload->columns[i].resizable) continue;
                    const keel::f32 divX = payload->resolvedColX[i] + payload->resolvedColW[i];
                    if (keel::abs(localX - divX) <= gripHalfW) {
                        payload->hoveredDividerCol = keel::as<keel::i32>(i);
                        ctx.SetCursor(CursorType::ResizeEW);
                        if (mouseClicked) {
                            const keel::f64 now = (ctx.GetCurrentTime)();
                            if (st.lastDividerCol == keel::as<keel::i32>(i) && (now - st.lastDividerClickTime) <= 0.35) {
                                for (keel::usize k = 0; k < st.hasUserColWidth.size(); ++k) {
                                    st.hasUserColWidth[k] = 0u;
                                }
                                st.resizingCol = -1;
                                ResolveTreeColumns(*payload, prevTotalW, theme);
                            } else {
                                for (keel::usize j = 0; j <= i; ++j) {
                                    if (st.hasUserColWidth[j] == 0u) {
                                        st.userColWidths[j] = payload->resolvedColW[j] / scale;
                                        st.hasUserColWidth[j] = 1u;
                                    }
                                }
                                st.resizingCol = keel::as<keel::i32>(i);
                                st.resizeStartX = mousePos.x;
                                st.resizeStartWidth = payload->resolvedColW[i];
                                ctx.SetActiveId(idTree);
                            }
                            st.lastDividerClickTime = now;
                            st.lastDividerCol = keel::as<keel::i32>(i);
                            ctx.InvalidateAll();
                        }
                        break;
                    }
                }
            }

            if (payload->hoveredDividerCol < 0 && st.lastHeaderRect.Contains(mousePos)) {
                for (keel::usize i = 0; i < colCount; ++i) {
                    const keel::f32 cLeft = payload->resolvedColX[i];
                    const keel::f32 cRight = cLeft + payload->resolvedColW[i];
                    if (localX >= cLeft && localX < cRight) {
                        const keel::i32 hitCol = keel::as<keel::i32>(i);
                        payload->hoveredHeaderCol = hitCol;
                        if (mouseDown && payload->columns[i].sortable) {
                            payload->pressedHeaderCol = hitCol;
                        }
                        if (mouseClicked && payload->columns[i].sortable) {
                            if (st.sortColumn == hitCol) {
                                if (st.sortDirection == TableSortDirection::Ascending) {
                                    st.sortDirection = TableSortDirection::Descending;
                                } else if (opts.allowUnsorted && st.sortDirection == TableSortDirection::Descending) {
                                    st.sortDirection = TableSortDirection::None;
                                    st.sortColumn = -1;
                                } else {
                                    st.sortDirection = TableSortDirection::Ascending;
                                }
                            } else {
                                st.sortColumn = hitCol;
                                st.sortDirection = TableSortDirection::Ascending;
                            }
                            payload->sortChanged = true;
                            if (opts.sortColumn) *opts.sortColumn = st.sortColumn;
                            if (opts.sortDirection) *opts.sortDirection = st.sortDirection;
                            ctx.InvalidateAll();
                            ctx.RequestRepaint(2);
                        }
                        break;
                    }
                }
            }
        }
    }

    outerNode->SetPayload(payload);
    outerNode->postRenderFn = &detail::TreeView::RenderOverlay;

    ctx.FinishContainer(outerNode);

    if (!opts.title.empty() || opts.searchable || opts.showToolbar) {
        const ComponentMetrics& cm = theme.GetMetrics(activeSize);
        const keel::f32 barPad = keel::max(4.0f, keel::round(cm.paddingY * 0.85f));
        const keel::f32 barGap = keel::max(4.0f, keel::round(cm.itemGap * 0.85f));
        if (auto bar = guikit::Row(ctx, {
            .gap = barGap,
            .padding = Padding(barPad, barPad, barPad, barPad),
            .align = Alignment::Center
        })) {
            if (isSunken && bar.GetNode()) {
                bar.GetNode()->backgroundColor = (theme.mode == ThemeMode::Light) ? pal.surface : pal.surfaceElevated;
            }
            if (!opts.title.empty()) {
                guikit::Text(ctx, opts.title, {
                    .role = TextRole::LabelSmall,
                    .variant = chromeM.recessedRegions ? UiVariant::Default : UiVariant::Secondary
                });
                if (!opts.searchable) {
                    guikit::Spacer(ctx);
                }
            }
            if (opts.searchable) {
                if (opts.filterText.valid()) {
                    st.filterText.assign(opts.filterText.as_ref());
                }
                const UiText searchPh = opts.searchPlaceholder.empty()
                    ? UiText{ctx.GetStrings().treeFilterPlaceholder}
                    : opts.searchPlaceholder;
                InputFieldOptions searchOpts;
                searchOpts.placeholder = searchPh;
                searchOpts.prefix = Icon::Search();
                searchOpts.clearable = true;
                searchOpts.blurOnCancel = st.filterText.empty();
                searchOpts.disabled = activeDisabled;
                searchOpts.size = activeSize;
                searchOpts.width = SizeMode::Stretch;
                const Response searchRes = guikit::InputField(ctx, st.filterText, searchOpts);
                if (searchRes.changed) {
                    if (opts.filterText.valid()) {
                        opts.filterText.assign(st.filterText.as_ref());
                    }
                    ctx.InvalidateAll();
                }
                if (searchRes.focused && !st.filterText.empty() && ctx.ConsumeKey(Key::Escape)) {
                    st.filterText.clear();
                    if (opts.filterText.valid()) {
                        opts.filterText.assign("");
                    }
                    ctx.SetTextEditBuffer(searchRes.id, "");
                    ctx.SetTextEditCursor(searchRes.id, 0u, 0u);
                    ctx.InvalidateAll();
                    ctx.RequestRepaint(2);
                }
            } else if (opts.title.empty()) {
                guikit::Spacer(ctx);
            }

            if (opts.showToolbar) {
                const UiStrings& strs = ctx.GetStrings();
                if (guikit::Button(ctx, {
                    .text = strs.expandAll,
                    .icon = Icon::ChevronDown(),
                    .tooltip = strs.expandAllTooltip,
                    .disabled = activeDisabled,
                    .size = activeSize,
                    .width = SizeMode::Fit,
                    .style = ButtonStyle::Ghost
                })) {
                    st.bulkToggleGen++;
                    st.bulkToggleOpen = true;
                    ctx.InvalidateAll();
                }
                if (guikit::Button(ctx, {
                    .text = strs.collapseAll,
                    .icon = Icon::ChevronRight(),
                    .tooltip = strs.collapseAllTooltip,
                    .disabled = activeDisabled,
                    .size = activeSize,
                    .width = SizeMode::Fit,
                    .style = ButtonStyle::Ghost
                })) {
                    st.bulkToggleGen++;
                    st.bulkToggleOpen = false;
                    ctx.InvalidateAll();
                }
            }
        }
        if (auto sep = guikit::Box(ctx, {
            .width = SizeMode::Stretch,
            .height = 1.0f,
            .background = {chromeM.recessedRegions ? pal.border : pal.borderSubtle}
        })) {}
    }

    if (colCount > 0 && opts.stickyHeader) {
        const Id idHeader = Id{keel::hash_args(idTree, 0x72EE'4EAD'0001ULL)};
        Node* headerNode = ctx.CreateNode(NodeType::Box, idHeader);
        headerNode->widthMode = SizeMode::Stretch;
        headerNode->heightMode = SizeMode::Fixed;
        headerNode->fixedHeight = ResolveTreeHeaderHeight(activeSize, theme);
        headerNode->uiSize = activeSize;
        headerNode->disabled = activeDisabled;
        headerNode->SetPayload(payload);
        headerNode->renderFn = &detail::TreeView::RenderHeader;
        keel::u64 hHash = keel::hash_args(
            colCount,
            st.resizingCol,
            payload->hoveredDividerCol,
            payload->hoveredHeaderCol,
            payload->pressedHeaderCol,
            st.sortColumn,
            keel::as<keel::u8>(st.sortDirection),
            activeDisabled
        );
        for (keel::usize i = 0; i < colCount; ++i) {
            keel::hash_append(hHash, payload->columns[i].title, st.userColWidths[i], st.hasUserColWidth[i]);
        }
        headerNode->visualHash = hHash;
        payload->headerNode = headerNode;
    }

    keel::StringRef activeQuery = opts.filterText.valid() ? opts.filterText.as_ref() : st.filterText.as_ref();
    while (!activeQuery.empty() && (activeQuery.front() == ' ' || activeQuery.front() == '\t' || activeQuery.front() == '\r' || activeQuery.front() == '\n')) {
        activeQuery = activeQuery.substr(1u);
    }
    while (!activeQuery.empty() && (activeQuery.back() == ' ' || activeQuery.back() == '\t' || activeQuery.back() == '\r' || activeQuery.back() == '\n')) {
        activeQuery = activeQuery.substr(0u, activeQuery.size() - 1u);
    }
    payload->activeFilter = ctx.AllocString(activeQuery);

    Node* scrollNode = ctx.CreateNode(NodeType::ScrollArea, idScroll);
    ctx.PopContainer(outerNode);
    if (opts.height.ResolveMode(SizeMode::Stretch) == SizeMode::Fit) {
        outerNode->heightMode = SizeMode::Fit;
        if (!outerNode->parent || outerNode->parent->direction == FlexDirection::Column) {
            outerNode->flexGrow = 0.0f;
        }
    }

    scrollNode->direction = FlexDirection::Column;
    scrollNode->clipChildren = true;
    scrollNode->widthMode = SizeMode::Stretch;
    scrollNode->heightMode = (outerNode->heightMode == SizeMode::Fit) ? SizeMode::Fit : SizeMode::Stretch;
    scrollNode->flexGrow = 1.0f;
    scrollNode->gap = effRowGap;
    if (opts.padding.has_value()) {
        scrollNode->padding = theme.ResolvePadding(*opts.padding, activeSize, density);
    } else if (colCount > 0) {
        scrollNode->padding = opts.gridLines
            ? Padding::All(0.0f)
            : Padding(4.0f * density, 0.0f, 4.0f * density, 0.0f);
    } else {
        scrollNode->padding = Padding::All(6.0f * density);
    }
    scrollNode->scroll = ctx.AllocPayload<ScrollData>();
    scrollNode->scroll->orientation = Orientation::Vertical;
    scrollNode->scroll->policy = opts.scrollbar;
    scrollNode->scroll->solverManaged = true;
    if (ctx.GetKeyboardOcclusionHeight() > 0.0f) {
        scrollNode->scroll->imeUnoccludedBottomY =
            keel::max(0.0f, ctx.GetLogicalViewport().y - ctx.GetKeyboardOcclusionHeight());
    }
    scrollNode->uiSize = activeSize;
    scrollNode->disabled = activeDisabled;
    scrollNode->panelHooks = detail::ScrollArea::Hooks();

    scrollNode->scroll->offset = scrollState.offset;
    scrollNode->scroll->contentSize = scrollState.contentSize;
    payload->scrollNode = scrollNode;

    // Compute visible virtualized row window [firstVisibleRow .. endVisibleRow)
    const Rect prevScrollBounds = ctx.GetPrevFrameBounds(idScroll);
    const keel::f32 curViewH = (prevScrollBounds.h > 0.0f)
        ? prevScrollBounds.h
        : ((opts.height.IsFixed() && opts.height.Dp() > 0.0f) ? opts.height.Dp() : st.lastViewportHeight);
    if (prevScrollBounds.h > 0.0f) {
        st.lastViewportHeight = prevScrollBounds.h;
    }
    payload->virtualizeActive = opts.virtualize && payload->activeFilter.empty() && (outerNode->heightMode != SizeMode::Fit);
    if (payload->virtualizeActive) {
        const keel::f32 effScrollY = keel::max(0.0f, scrollState.offset.y - scrollNode->padding.top);
        const keel::usize rawFirst = keel::as<keel::usize>(keel::floor(effScrollY / rowStep));
        constexpr keel::usize kOverscan = 6u;
        payload->firstVisibleRow = (rawFirst > kOverscan) ? (rawFirst - kOverscan) : 0u;
        const keel::usize windowRows = keel::as<keel::usize>(keel::ceil(keel::max(rowStep, curViewH) / rowStep)) + kOverscan * 2u + 2u;
        payload->endVisibleRow = payload->firstVisibleRow + windowRows;
    } else {
        payload->firstVisibleRow = 0u;
        payload->endVisibleRow = keel::Limits<keel::usize>::kMax;
    }

    ctx.PushContainer(scrollNode);

    return TreeViewScope(&ctx, scrollNode, payload);
}

TreeItemScope detail::TreeView::OpenItem(
    Context& ctx,
    bool* externalOpen,
    const TreeItemOptions& opts,
    bool isLeaf,
    bool explicitBranch,
    keel::CallSite loc
) {
    Node* currContainer = ctx.GetCurrentContainer();
    Node* parentItemOrBranch = (currContainer && (currContainer->type == NodeType::TreeItem || currContainer->type == NodeType::TreeBranch))
        ? currContainer
        : nullptr;
    auto* parentPayload = parentItemOrBranch ? parentItemOrBranch->As<TreeItemPayload>() : nullptr;
    TreeViewPayload* treePayload = parentPayload ? parentPayload->tree : FindEnclosingTreeView(ctx);

    if (parentPayload) {
        parentPayload->hasChildItems = true;
        if (parentPayload->state) {
            parentPayload->state->hasChildItems = true;
        }
        if (!parentPayload->effectiveOpen) {
            return TreeItemScope{};
        }
    }

    Node* targetParent = parentPayload
        ? parentPayload->branchNode
        : currContainer;
    const Id parentId = parentPayload ? parentPayload->idOuter : (targetParent ? targetParent->id : Id::Null());
    const Id idOuter = ctx.MakeChildIdForParent(parentId, loc);
    const Id idRow = Id{keel::hash_args(idOuter, 0x72EE'17E0'0001ULL)};

    const UiSize activeSize = !opts.size.IsNone()
        ? opts.size
        : ((parentPayload != nullptr && parentPayload->branchNode != nullptr && !parentPayload->branchNode->uiSize.IsNone())
            ? parentPayload->branchNode->uiSize
            : ((treePayload != nullptr && !treePayload->opts.size.IsNone())
                ? treePayload->opts.size
                : UiSize::Md));
    const bool activeDisabled = opts.disabled || ctx.IsDisabled();
    const bool filterActive = (treePayload != nullptr && !treePayload->activeFilter.empty());
    const keel::i32 itemTraversalIndex = treePayload ? treePayload->visibleItemCount : 0;
    const keel::usize uRowIdx = keel::as<keel::usize>(keel::max(0, itemTraversalIndex));
    const bool inViewport = !treePayload || !treePayload->virtualizeActive ||
                            (uRowIdx >= treePayload->firstVisibleRow && uRowIdx < treePayload->endVisibleRow);

    bool pendingKeyOpenApplied = false;
    bool pendingKeyCheckApplied = false;
    if (treePayload && treePayload->state) {
        if (treePayload->state->pendingOpenId.IsValid() && treePayload->state->pendingOpenId == idOuter) {
            const bool targetOpen = treePayload->state->pendingOpenValue;
            treePayload->state->pendingOpenId = Id::Null();
            if (!isLeaf && !activeDisabled) {
                if (externalOpen) {
                    *externalOpen = targetOpen;
                }
                ctx.GetOrCreatePersistentState<TreeItemState>(idOuter, TreeItemState{.open = opts.defaultOpen}).open = targetOpen;
                pendingKeyOpenApplied = true;
            }
        }
        if (treePayload->state->pendingCheckToggleId.IsValid() && treePayload->state->pendingCheckToggleId == idOuter) {
            treePayload->state->pendingCheckToggleId = Id::Null();
            if (!activeDisabled && opts.checked != nullptr) {
                *opts.checked = !(*opts.checked);
                pendingKeyCheckApplied = true;
            }
        }
    }

    // Fast O(1) virtualized culling path for off-screen leaves (zero StateStore & zero TreeItem Node allocation!)
    if (!inViewport && isLeaf && !filterActive) {
        treePayload->visibleItemCount++;
        const keel::f32 gap = treePayload->scrollNode ? treePayload->scrollNode->gap : 2.0f;
        AppendVirtualSpacerRow(ctx, targetParent, treePayload->estRowHeight, gap);

        bool isSel = opts.selected;
        if (treePayload->state) {
            if (treePayload->opts.multiSelect) {
                isSel = isSel || HasSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx);
            }
            if (treePayload->state->selectedId.IsValid() && treePayload->state->selectedId == idOuter) {
                isSel = true;
                treePayload->state->selectedIndex = itemTraversalIndex;
            } else if (!treePayload->state->selectedId.IsValid() && treePayload->state->selectedIndex == itemTraversalIndex) {
                isSel = true;
                treePayload->state->selectedId = idOuter;
                if (treePayload->opts.selectedId) *treePayload->opts.selectedId = idOuter;
            }
            if (isSel && itemTraversalIndex == treePayload->state->selectedIndex) {
                treePayload->currSelNav = TreeSelectedNavRecord{
                    .idOuter = idOuter,
                    .idRow = idRow,
                    .index = itemTraversalIndex,
                    .parentIndex = parentPayload ? parentPayload->visibleRowIndex : -1,
                    .isBranch = false,
                    .isOpen = false,
                    .defaultOpen = false,
                    .hasCheckBinding = (opts.checked != nullptr)
                };
            }
        }
        Response culledRes{};
        culledRes.id = idRow;
        culledRes.ctx = &ctx;
        culledRes.changed = pendingKeyCheckApplied;
        return TreeItemScope(nullptr, nullptr, nullptr, nullptr, nullptr, culledRes, false, false, isSel, pendingKeyCheckApplied, false);
    }

    TreeItemState& st = ctx.GetOrCreatePersistentState<TreeItemState>(idOuter, TreeItemState{.open = opts.defaultOpen});
    if (!isLeaf && treePayload && treePayload->state && st.seenBulkToggleGen != treePayload->state->bulkToggleGen) {
        st.seenBulkToggleGen = treePayload->state->bulkToggleGen;
        st.open = treePayload->state->bulkToggleOpen;
        if (externalOpen) {
            *externalOpen = st.open;
        }
    }

    bool isOpen = isLeaf ? false : ((externalOpen != nullptr) ? *externalOpen : st.open);
    const bool isBranch = !isLeaf && (st.hasChildItems || opts.forceBranch || explicitBranch || !opts.defaultOpen);
    const bool effectiveOpen = isLeaf ? false : (filterActive ? true : isOpen);

    // Fast O(1) virtualized culling path for off-screen COLLAPSED branches
    if (!inViewport && !effectiveOpen && !filterActive) {
        treePayload->visibleItemCount++;
        const keel::f32 gap = treePayload->scrollNode ? treePayload->scrollNode->gap : 2.0f;
        AppendVirtualSpacerRow(ctx, targetParent, treePayload->estRowHeight, gap);

        bool isSel = opts.selected;
        if (treePayload->state) {
            if (treePayload->opts.multiSelect) {
                isSel = isSel || HasSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx);
            }
            if (treePayload->state->selectedId.IsValid() && treePayload->state->selectedId == idOuter) {
                isSel = true;
                treePayload->state->selectedIndex = itemTraversalIndex;
            } else if (!treePayload->state->selectedId.IsValid() && treePayload->state->selectedIndex == itemTraversalIndex) {
                isSel = true;
                treePayload->state->selectedId = idOuter;
                if (treePayload->opts.selectedId) *treePayload->opts.selectedId = idOuter;
            }
            if (isSel && itemTraversalIndex == treePayload->state->selectedIndex) {
                treePayload->currSelNav = TreeSelectedNavRecord{
                    .idOuter = idOuter,
                    .idRow = idRow,
                    .index = itemTraversalIndex,
                    .parentIndex = parentPayload ? parentPayload->visibleRowIndex : -1,
                    .isBranch = isBranch,
                    .isOpen = isOpen,
                    .defaultOpen = opts.defaultOpen,
                    .hasCheckBinding = (opts.checked != nullptr)
                };
            }
        }
        Response culledRes{};
        culledRes.id = idRow;
        culledRes.ctx = &ctx;
        culledRes.changed = pendingKeyOpenApplied || pendingKeyCheckApplied;
        return TreeItemScope(nullptr, nullptr, nullptr, nullptr, nullptr, culledRes, isOpen, pendingKeyOpenApplied, isSel, pendingKeyCheckApplied, false);
    }

    // Off-screen OPEN ancestor branch: create lightweight branchNode + 1-row virtual spacer so visible descendants lay out cleanly!
    if (!inViewport && effectiveOpen && !filterActive) {
        const keel::i32 myRowIdx = treePayload->visibleItemCount++;
        Node* branchNode = ctx.AllocPayload<Node>();
        branchNode->type = NodeType::TreeBranch;
        branchNode->id = idOuter;
        branchNode->zone = ctx.GetZone();
        branchNode->direction = FlexDirection::Column;
        branchNode->widthMode = SizeMode::Stretch;
        branchNode->heightMode = SizeMode::Fit;
        branchNode->gap = treePayload->scrollNode ? treePayload->scrollNode->gap : 2.0f;
        branchNode->uiSize = activeSize;
        branchNode->disabled = activeDisabled;
        branchNode->postRenderFn = &detail::TreeView::RenderBranchGuides;
        if (targetParent) {
            targetParent->AddChild(branchNode);
        }
        AppendVirtualSpacerRow(ctx, branchNode, treePayload->estRowHeight, branchNode->gap);

        bool isSel = opts.selected;
        if (treePayload->state) {
            if (treePayload->opts.multiSelect) {
                isSel = isSel || HasSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx);
            }
            if (treePayload->state->selectedId.IsValid() && treePayload->state->selectedId == idOuter) {
                isSel = true;
                treePayload->state->selectedIndex = myRowIdx;
            } else if (!treePayload->state->selectedId.IsValid() && treePayload->state->selectedIndex == myRowIdx) {
                isSel = true;
                treePayload->state->selectedId = idOuter;
                if (treePayload->opts.selectedId) *treePayload->opts.selectedId = idOuter;
            }
            if (isSel && myRowIdx == treePayload->state->selectedIndex) {
                treePayload->currSelNav = TreeSelectedNavRecord{
                    .idOuter = idOuter,
                    .idRow = idRow,
                    .index = myRowIdx,
                    .parentIndex = parentPayload ? parentPayload->visibleRowIndex : -1,
                    .isBranch = true,
                    .isOpen = isOpen,
                    .defaultOpen = opts.defaultOpen,
                    .hasCheckBinding = (opts.checked != nullptr)
                };
            }
        }

        auto* payload = ctx.AllocPayload<TreeItemPayload>();
        payload->ctx = &ctx;
        payload->branchNode = branchNode;
        payload->rowNode = nullptr;
        payload->tree = treePayload;
        payload->parentItem = parentPayload;
        payload->state = &st;
        payload->opts = opts;
        payload->idOuter = idOuter;
        payload->idRow = idRow;
        payload->depth = parentPayload ? keel::as<keel::u16>(parentPayload->depth + 1u) : 0u;
        payload->visibleRowIndex = myRowIdx;
        payload->open = isOpen;
        payload->effectiveOpen = true;
        payload->selected = isSel;
        payload->isLeaf = false;
        payload->explicitBranch = explicitBranch;
        payload->hasChildItems = false;
        branchNode->SetPayload(payload);

        ctx.PushContainer(branchNode);
        Response culledRes{};
        culledRes.id = idRow;
        culledRes.ctx = &ctx;
        culledRes.changed = pendingKeyOpenApplied || pendingKeyCheckApplied;
        return TreeItemScope(&ctx, branchNode, nullptr, nullptr, payload, culledRes, isOpen, pendingKeyOpenApplied, isSel, pendingKeyCheckApplied, true);
    }

    // Check if mouse is over embedded trailing controls from previous frame
    const Vec2 mousePos = ctx.GetMousePos();
    const bool overEmbeddedControls = (st.controlsRect.w > 0.0f && st.controlsRect.h > 0.0f && st.controlsRect.Contains(mousePos));

    Response res{};
    res.id = idRow;
    res.ctx = &ctx;
    if (overEmbeddedControls) {
        res.rect = ctx.GetPrevFrameBounds(idRow);
        const bool occluded = ctx.IsMouseOccluded(idRow, mousePos);
        res.hovered = !occluded && res.rect.Contains(mousePos);
    } else {
        res = ctx.Interact(idRow);
    }

    bool wasToggled = pendingKeyOpenApplied;
    bool wasCheckChanged = pendingKeyCheckApplied;
    if (pendingKeyOpenApplied || pendingKeyCheckApplied) {
        res.changed = true;
    }

    bool isSelected = opts.selected;
    if (treePayload && treePayload->state) {
        if (treePayload->opts.multiSelect) {
            if (HasSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx)) {
                isSelected = true;
            }
        }
        if (treePayload->state->selectedId.IsValid() && treePayload->state->selectedId == idOuter) {
            isSelected = true;
            treePayload->state->selectedIndex = itemTraversalIndex;
            if (treePayload->opts.multiSelect) {
                InsertSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx);
            }
        } else if (!treePayload->state->selectedId.IsValid() &&
                   treePayload->state->selectedIndex >= 0 &&
                   treePayload->state->selectedIndex == itemTraversalIndex) {
            isSelected = true;
            treePayload->state->selectedId = idOuter;
            if (treePayload->opts.selectedId) {
                *treePayload->opts.selectedId = idOuter;
            }
        }
    }

    if (activeDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.doubleClicked = false;
        res.rightClicked = false;
        st.suppressClickAfterDoubleClick = false;
    } else {
        const bool clickedChevron = isBranch && st.chevronRect.w > 0.0f && st.chevronRect.Contains(mousePos);
        const bool clickedCheckbox = (opts.checked != nullptr) && st.checkboxRect.w > 0.0f && st.checkboxRect.Contains(mousePos);

        if (res.doubleClicked && !clickedChevron && !clickedCheckbox) {
            st.suppressClickAfterDoubleClick = true;
        } else if (st.suppressClickAfterDoubleClick) {
            if (res.clicked) {
                res.clicked = false;
                st.suppressClickAfterDoubleClick = false;
            } else if (!ctx.IsMouseDown()) {
                st.suppressClickAfterDoubleClick = false;
            }
        }

        if (res.clicked) {
            if (treePayload && treePayload->outerNode) {
                ctx.RequestFocus(treePayload->outerNode->id);
            } else {
                ctx.RequestFocus(idRow);
            }
            if (clickedChevron) {
                isOpen = !isOpen;
                wasToggled = true;
                res.changed = true;
            } else if (clickedCheckbox) {
                *opts.checked = !(*opts.checked);
                wasCheckChanged = true;
                res.changed = true;
            } else {
                if (treePayload && treePayload->state) {
                    const KeyModifiers mods = ctx.GetKeyModifiers();
                    const bool primaryMod = mods.IsPrimary();
                    if (treePayload->opts.multiSelect) {
                        if (mods.shift && treePayload->state->selectionAnchor >= 0) {
                            SetRangeTreeSel(*treePayload->state, keel::as<keel::usize>(treePayload->state->selectionAnchor), uRowIdx, primaryMod);
                            treePayload->state->selectedIndex = itemTraversalIndex;
                            treePayload->state->selectedId = idOuter;
                            isSelected = true;
                        } else if (primaryMod) {
                            if (HasSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx)) {
                                RemoveSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx);
                                isSelected = false;
                                if (treePayload->state->selectedIndex == itemTraversalIndex) {
                                    treePayload->state->selectedId = Id::Null();
                                    treePayload->state->selectedIndex = treePayload->state->selectedIndices.empty()
                                        ? -1
                                        : keel::as<keel::i32>(treePayload->state->selectedIndices[treePayload->state->selectedIndices.size() - 1]);
                                }
                            } else {
                                InsertSelectedTreeIdx(treePayload->state->selectedIndices, uRowIdx);
                                treePayload->state->selectedIndex = itemTraversalIndex;
                                treePayload->state->selectionAnchor = itemTraversalIndex;
                                treePayload->state->selectedId = idOuter;
                                isSelected = true;
                            }
                        } else {
                            SetSingleTreeSel(*treePayload->state, uRowIdx, idOuter);
                            isSelected = true;
                        }
                        SyncExternalTreeSelOut(*treePayload->state, treePayload->opts.selectedIndices);
                    } else {
                        SetSingleTreeSel(*treePayload->state, uRowIdx, idOuter);
                        isSelected = true;
                    }
                    treePayload->selectionChanged = true;
                    if (treePayload->opts.selectedId) {
                        *treePayload->opts.selectedId = treePayload->state->selectedId;
                    }
                    if (treePayload->opts.selectedIndex) {
                        *treePayload->opts.selectedIndex = treePayload->state->selectedIndex;
                    }
                } else {
                    isSelected = true;
                }
                if (isBranch && treePayload && treePayload->opts.expandOnSelect) {
                    isOpen = !isOpen;
                    wasToggled = true;
                    res.changed = true;
                }
            }
            ctx.InvalidateAll();
        }

        if (res.doubleClicked && !clickedChevron && !clickedCheckbox && isBranch) {
            isOpen = !isOpen;
            wasToggled = true;
            res.changed = true;
            ctx.InvalidateAll();
        }
    }

    if (!isLeaf) {
        st.open = isOpen;
        if (externalOpen) {
            *externalOpen = isOpen;
        }
    }

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    const bool finalEffectiveOpen = isLeaf ? false : (filterActive ? true : isOpen);

    bool selfMatches = true;
    bool ancestorMatched = (parentPayload != nullptr && parentPayload->ancestorMatched);
    if (filterActive) {
        if (!ancestorMatched) {
            const keel::StringRef q = treePayload->activeFilter;
            selfMatches = ContainsIgnoreCase(opts.text.text, q) ||
                          ContainsIgnoreCase(opts.description.text, q) ||
                          ContainsIgnoreCase(opts.detail.text, q) ||
                          ContainsIgnoreCase(opts.badge.text, q);
            if (selfMatches) {
                ancestorMatched = true;
            }
        }
        if (selfMatches) {
            for (TreeItemPayload* anc = parentPayload; anc != nullptr; anc = anc->parentItem) {
                anc->matchesFilter = true;
            }
        }
    }

    // Create branchNode under targetParent (NOT under parentRow if nested inside another TreeItem)
    Node* branchNode = ctx.AllocPayload<Node>();
    branchNode->type = NodeType::TreeBranch;
    branchNode->id = idOuter;
    branchNode->zone = ctx.GetZone();
    const keel::f32 itemDensity = branchNode->GetDensity();
    branchNode->direction = FlexDirection::Column;
    branchNode->widthMode = SizeMode::Stretch;
    branchNode->heightMode = SizeMode::Fit;
    branchNode->gap = (treePayload && treePayload->scrollNode) ? treePayload->scrollNode->gap : (2.0f * itemDensity);
    branchNode->uiSize = activeSize;
    branchNode->disabled = activeDisabled;
    branchNode->postRenderFn = &detail::TreeView::RenderBranchGuides;
    if (targetParent) {
        targetParent->AddChild(branchNode);
    }

    // Create rowNode as child #0 of branchNode
    const bool treeFocusRing = treePayload && treePayload->outerNode && ctx.IsFocusVisible(treePayload->outerNode->id) && isSelected;
    Node* rowNode = ctx.AllocPayload<Node>();
    rowNode->type = NodeType::TreeItem;
    rowNode->id = idRow;
    rowNode->zone = branchNode->zone;
    rowNode->uiSize = activeSize;
    rowNode->SetCellTextTypography(TextRole::LabelMedium, activeSize);
    rowNode->disabled = activeDisabled;
    rowNode->hovered = res.hovered;
    rowNode->pressed = res.pressed;
    rowNode->focused = ctx.IsFocusVisible(idRow) || treeFocusRing;
    rowNode->checked = isOpen;
    rowNode->active = isSelected;
    rowNode->widthMode = SizeMode::Stretch;
    rowNode->heightMode = SizeMode::Fit;
    branchNode->AddChild(rowNode);

    auto* payload = ctx.AllocPayload<TreeItemPayload>();
    payload->ctx = &ctx;
    payload->branchNode = branchNode;
    payload->rowNode = rowNode;
    payload->tree = treePayload;
    payload->parentItem = parentPayload;
    payload->state = &st;
    payload->opts = opts;
    payload->opts.text = ctx.AllocText(opts.text);
    payload->opts.description = ctx.AllocText(opts.description);
    payload->opts.detail = ctx.AllocText(opts.detail);
    payload->opts.badge = ctx.AllocText(opts.badge);
    payload->opts.tooltip = ctx.AllocText(opts.tooltip);
    if (!opts.icon.GetPath().empty()) {
        payload->opts.icon = opts.icon.WithPath(ctx.AllocString(opts.icon.GetPath()));
    }
    if (!opts.openIcon.GetPath().empty()) {
        payload->opts.openIcon = opts.openIcon.WithPath(ctx.AllocString(opts.openIcon.GetPath()));
    }
    payload->idOuter = idOuter;
    payload->idRow = idRow;
    payload->depth = parentPayload ? keel::as<keel::u16>(parentPayload->depth + 1u) : 0u;
    payload->open = isOpen;
    payload->effectiveOpen = finalEffectiveOpen;
    payload->selected = isSelected;
    payload->isLeaf = isLeaf;
    payload->explicitBranch = explicitBranch;
    payload->hasChildItems = false;
    payload->ancestorMatched = ancestorMatched;
    payload->matchesFilter = selfMatches;

    if (treePayload) {
        payload->visibleRowIndex = treePayload->visibleItemCount++;
        if (!treePayload->currFirstRowId.IsValid()) {
            treePayload->currFirstRowId = idRow;
        }
        treePayload->currLastRowId = idRow;
        if (isSelected && (!treePayload->state || payload->visibleRowIndex == treePayload->state->selectedIndex || !treePayload->currSelNav.idOuter.IsValid())) {
            treePayload->currSelNav = TreeSelectedNavRecord{
                .idOuter = idOuter,
                .idRow = idRow,
                .index = payload->visibleRowIndex,
                .parentIndex = parentPayload ? parentPayload->visibleRowIndex : -1,
                .isBranch = isBranch,
                .isOpen = isOpen,
                .defaultOpen = opts.defaultOpen,
                .hasCheckBinding = (opts.checked != nullptr)
            };
        }
    } else {
        ctx.RegisterFocusable(idRow, activeDisabled);
    }

    branchNode->SetPayload(payload);
    rowNode->SetPayload(payload);
    rowNode->text = payload->opts.text.text;

    const bool chkVal = (opts.checked != nullptr) ? *opts.checked : false;
    rowNode->visualHash = keel::hash_args(
        payload->opts.text,
        payload->opts.description,
        payload->opts.detail,
        payload->opts.badge,
        payload->depth,
        isOpen,
        isSelected,
        opts.checked != nullptr,
        chkVal,
        opts.indeterminate,
        opts.forceBranch,
        explicitBranch,
        isLeaf,
        opts.background,
        opts.border,
        activeDisabled,
        keel::as<keel::u8>(opts.icon.GetType()),
        keel::as<keel::u8>(opts.icon.GetId()),
        keel::as<keel::u8>(opts.openIcon.GetType()),
        keel::as<keel::u8>(opts.openIcon.GetId()),
        opts.color,
        treePayload ? keel::as<keel::u8>(treePayload->opts.selectionStyle) : keel::u8{0},
        treePayload ? treePayload->opts.color : StateColor{},
        treePayload ? treePayload->opts.striped : false,
        treePayload ? treePayload->opts.gridLines : false,
        treePayload ? treePayload->columnCount : keel::usize{0},
        payload->visibleRowIndex & 1
    );

    rowNode->measureFn = &detail::TreeView::MeasureRow;
    rowNode->arrangeFn = &detail::TreeView::ArrangeRow;
    rowNode->renderFn = &detail::TreeView::RenderRow;

    // Reset current-frame hit rects until ArrangeRow computes fresh ones
    st.chevronRect = Rect{};
    st.checkboxRect = Rect{};
    st.controlsRect = Rect{};

    ctx.SetLastItem(idRow, res.rect);

    const bool activeScope = isLeaf ? true : finalEffectiveOpen;
    if (activeScope) {
        ctx.FinishContainer(rowNode);
        res.focused = rowNode->focused;
        return TreeItemScope(&ctx, rowNode, &ctx, rowNode, payload, res, isOpen, wasToggled, isSelected, wasCheckChanged, true);
    }
    res.focused = rowNode->focused;
    return TreeItemScope(nullptr, nullptr, &ctx, rowNode, payload, res, isOpen, wasToggled, isSelected, wasCheckChanged, false);
}

Vec2 detail::TreeView::MeasureRow(
    const Node* rowNode,
    keel::f32 availableWidth,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (!rowNode) return {0.0f, 0.0f};
    const auto* p = rowNode->As<TreeItemPayload>();
    if (!p) return {0.0f, 0.0f};
    p->lastCanvas = canvas;

    const RowMetrics rm = ComputeRowMetrics(*p, rowNode->uiSize, theme);
    const Icon activeIcon = (p->open && p->opts.openIcon.IsValid()) ? p->opts.openIcon : p->opts.icon;

    keel::f32 leftW = rm.padX + rm.indentWidth + rm.chevronSlotW + rm.gap;
    if (p->opts.checked != nullptr) {
        leftW += rm.checkboxSize + rm.gap;
    }
    if (activeIcon.IsValid()) {
        leftW += rm.iconSize + rm.gap;
    }

    keel::f32 textW = 0.0f;
    if (p->opts.text.HasContentOrReserve()) {
        textW = TextUtil::MeasureWidth(p->opts.text, rm.labelFont, canvas);
    }
    if (p->opts.description.HasContentOrReserve()) {
        textW = keel::max(textW, TextUtil::MeasureWidth(p->opts.description, rm.descFont, canvas));
    }
    leftW += textW;

    keel::f32 rightDecorW = 0.0f;
    if (p->opts.detail.HasContentOrReserve()) {
        rightDecorW += rm.gap + TextUtil::MeasureWidth(p->opts.detail, rm.detailFont, canvas);
    }
    if (p->opts.badge.HasContentOrReserve()) {
        const keel::f32 badgePadX = keel::max(5.0f, rm.badgeFont * 0.45f);
        rightDecorW += rm.gap + TextUtil::MeasureWidth(p->opts.badge, rm.badgeFont, canvas) + badgePadX * 2.0f;
    }

    const Vec2 ctrlSlot = MeasureControlsSlot(rowNode, *p, availableWidth, leftW + rightDecorW, rm, canvas, theme);
    keel::f32 totalW = leftW + rightDecorW + rm.padX;
    if (ctrlSlot.x > 0.0f) {
        totalW += rm.gap + ctrlSlot.x;
    }

    const keel::f32 labelLineH = canvas ? canvas->GetLineHeight(rm.labelFont) : (rm.labelFont * 1.28f);
    keel::f32 contentH = keel::max(labelLineH, keel::max(rm.chevronSize, rm.iconSize));
    if (p->opts.checked != nullptr) {
        contentH = keel::max(contentH, rm.checkboxSize);
    }
    if (p->opts.description.HasContentOrReserve()) {
        const keel::f32 descLineH = canvas ? canvas->GetLineHeight(rm.descFont) : (rm.descFont * 1.25f);
        contentH += 2.0f + descLineH;
    }
    contentH = keel::max(contentH, ctrlSlot.y);

    const keel::f32 totalH = keel::max(rm.minRowH, contentH + rm.padY * 2.0f);
    return {totalW, totalH};
}

namespace {

bool IsInteractiveEmbeddedLeaf(const Node* node) noexcept {
    if (!node || node->isSpacer) return false;
    if (node->type == NodeType::Text) return false;
    if (node->type == NodeType::Element && node->firstChild == nullptr) return false;
    if (node->type == NodeType::Cell) {
        return node->firstChild != nullptr;
    }
    return true;
}

void ArrangeEmbeddedContainerChildren(
    Node* containerNode,
    const Rect& cellRect,
    Alignment colAlign,
    const RowMetrics& rm,
    ICanvas* canvas,
    const UiTheme& theme,
    Rect& ioUnionControls
) noexcept {
    if (!containerNode) return;
    containerNode->computedRect = cellRect;
    if (!containerNode->firstChild) return;

    const Rect inner(
        cellRect.x + containerNode->padding.left,
        cellRect.y + containerNode->padding.top,
        keel::max(0.0f, cellRect.w - containerNode->padding.Horizontal()),
        keel::max(0.0f, cellRect.h - containerNode->padding.Vertical())
    );
    const keel::f32 gap = (containerNode->gap > 0.0f) ? containerNode->gap : rm.gap;

    Alignment effectiveAlign = colAlign;
    if (containerNode->type == NodeType::Cell) {
        if (const auto* cp = containerNode->As<TreeCellPayload>()) {
            if (cp->opts.align.has_value()) {
                effectiveAlign = *cp->opts.align;
            }
        }
    } else if (containerNode->justify == Justify::Center) {
        effectiveAlign = Alignment::Center;
    } else if (containerNode->justify == Justify::End) {
        effectiveAlign = Alignment::End;
    }

    keel::f32 totalW = 0.0f;
    keel::u32 count = 0;
    keel::u32 stretchCount = 0;

    for (Node* gc = containerNode->firstChild; gc != nullptr; gc = gc->nextSibling) {
        if (gc->isSpacer) continue;
        const UiTheme& gcTheme = gc->GetTheme(theme);
        Vec2 intr{};
        if (gc->measureFn) {
            intr = gc->measureFn(gc, inner.w, canvas, gcTheme);
        } else if (!gc->IsLeaf()) {
            Solver::Measure(gc, canvas, gcTheme);
            intr = gc->intrinsicSize;
        } else {
            intr = gc->intrinsicSize;
        }
        if (gc->widthMode == SizeMode::Fixed && gc->fixedWidth > 0.0f) {
            intr.x = gc->fixedWidth;
        }
        if (gc->heightMode == SizeMode::Fixed && gc->fixedHeight > 0.0f) {
            intr.y = gc->fixedHeight;
        }
        gc->intrinsicSize = intr;

        if (gc->widthMode == SizeMode::Fixed && gc->fixedWidth > 0.0f) {
            totalW += gc->fixedWidth;
        } else if (gc->widthMode == SizeMode::Stretch) {
            ++stretchCount;
        } else {
            totalW += intr.x;
        }
        ++count;
    }

    const keel::f32 totalGaps = (count > 1) ? (keel::as<keel::f32>(count - 1) * gap) : 0.0f;
    const keel::f32 freeW = keel::max(0.0f, inner.w - totalW - totalGaps);
    const keel::f32 stretchShare = (stretchCount > 0) ? (freeW / keel::as<keel::f32>(stretchCount)) : 0.0f;
    const keel::f32 usedW = (stretchCount > 0) ? inner.w : keel::min(inner.w, totalW + totalGaps);

    keel::f32 curX = inner.x + (inner.w - usedW) * AlignToFactor(effectiveAlign);

    for (Node* gc = containerNode->firstChild; gc != nullptr; gc = gc->nextSibling) {
        if (gc->isSpacer) {
            gc->computedRect = Rect(curX, inner.y, 0.0f, 0.0f);
            continue;
        }
        const UiTheme& gcTheme = gc->GetTheme(theme);
        const Vec2 intr = gc->intrinsicSize;

        keel::f32 cw = intr.x;
        if (gc->widthMode == SizeMode::Fixed && gc->fixedWidth > 0.0f) {
            cw = gc->fixedWidth;
        } else if (gc->widthMode == SizeMode::Stretch) {
            cw = keel::max(intr.x, stretchShare);
        }
        cw = keel::min(cw, keel::max(0.0f, inner.Right() - curX));

        const keel::f32 ch = keel::min(inner.h - 2.0f, keel::max(intr.y, 18.0f));
        const keel::f32 cy = inner.y + (inner.h - ch) * 0.5f;
        const Rect cRect(curX, cy, cw, ch);

        if (gc->type == NodeType::Cell) {
            if (auto* gcp = gc->As<TreeCellPayload>()) {
                gcp->resolvedAlign = effectiveAlign;
            }
        }
        if (gc->arrangeFn) {
            gc->arrangeFn(gc, cRect, gcTheme);
        } else if (!gc->IsLeaf()) {
            Solver::Arrange(gc, cRect, gcTheme, canvas);
        } else {
            gc->computedRect = cRect;
        }

        if (IsInteractiveEmbeddedLeaf(gc)) {
            ioUnionControls = (ioUnionControls.w <= 0.0f) ? cRect : ioUnionControls.Union(cRect);
        }
        curX += cw + gap;
    }
}

} // namespace

void detail::TreeView::ArrangeRow(
    Node* rowNode,
    const Rect& availableRect,
    const UiTheme& theme
) noexcept {
    if (!rowNode) return;
    rowNode->computedRect = availableRect;

    auto* p = rowNode->As<TreeItemPayload>();
    if (!p || !p->state) return;
    if (p->tree && p->tree->state && !p->tree->opts.rowHeight.has_value() && availableRect.h > 0.0f && p->opts.description.empty()) {
        p->tree->state->measuredRowHeight = availableRect.h;
    }

    const RowMetrics rm = ComputeRowMetrics(*p, rowNode->uiSize, theme);
    const Rect bounds = availableRect;

    const keel::f32 chevX = bounds.x + rm.padX + rm.indentWidth;
    p->state->chevronRect = Rect(chevX - 2.0f, bounds.y, rm.chevronSlotW + 4.0f, bounds.h);

    keel::f32 curX = chevX + rm.chevronSlotW + rm.gap;
    if (p->opts.checked != nullptr) {
        const keel::f32 chkY = bounds.y + (bounds.h - rm.checkboxSize) * 0.5f;
        p->state->checkboxRect = Rect(curX - 2.0f, chkY - 2.0f, rm.checkboxSize + 4.0f, rm.checkboxSize + 4.0f);
        curX += rm.checkboxSize + rm.gap;
    } else {
        p->state->checkboxRect = Rect{};
    }

    // Multi-Column Mode: Col 0 is Hierarchy, Col 1..N-1 map to direct children of rowNode in order
    if (p->tree && p->tree->columnCount > 0) {
        ResolveTreeColumns(*p->tree, bounds.w, theme);
        p->tree->resolvedColOriginX = bounds.x;
        p->tree->resolvedColTotalW = bounds.w;
        if (p->tree->state) {
            p->tree->state->lastColOriginX = bounds.x;
            p->tree->state->lastColTotalW = bounds.w;
        }

        if (!rowNode->firstChild) {
            p->state->controlsRect = Rect{};
            return;
        }

        Rect unionControls{};
        keel::usize colIdx = 1;
        for (Node* child = rowNode->firstChild; child != nullptr; child = child->nextSibling, ++colIdx) {
            if (colIdx >= p->tree->columnCount) {
                child->computedRect = Rect{};
                continue;
            }

            const keel::f32 colX = bounds.x + p->tree->resolvedColX[colIdx];
            const keel::f32 colW = p->tree->resolvedColW[colIdx];
            const Alignment colAlign = p->tree->columns[colIdx].align;
            const Rect innerRect(
                colX + rm.padX,
                bounds.y,
                keel::max(0.0f, colW - rm.padX * 2.0f),
                bounds.h
            );

            if (child->isSpacer) {
                child->computedRect = Rect(innerRect.x, innerRect.y, 0.0f, 0.0f);
                continue;
            }

            // Multi-widget cell container (item.Cell(), ui.Row(), etc.)
            if (child->firstChild != nullptr &&
                (child->type == NodeType::Cell || child->type == NodeType::Row ||
                 child->type == NodeType::Column || child->type == NodeType::Box)) {
                ArrangeEmbeddedContainerChildren(child, innerRect, colAlign, rm, p->lastCanvas, theme, unionControls);
                continue;
            }

            if (child->type == NodeType::Cell) {
                child->computedRect = innerRect;
                continue;
            }

            const UiTheme& childTheme = child->GetTheme(theme);
            Vec2 intr = child->measureFn
                ? child->measureFn(child, innerRect.w, p->lastCanvas, childTheme)
                : child->intrinsicSize;
            if (child->widthMode == SizeMode::Fixed && child->fixedWidth > 0.0f) {
                intr.x = child->fixedWidth;
            }
            if (child->heightMode == SizeMode::Fixed && child->fixedHeight > 0.0f) {
                intr.y = child->fixedHeight;
            }

            // Non-interactive Text or standalone Element (icon+label / pill badge) inside a column
            const bool isPlainOrBadgeElement = (child->type == NodeType::Element && child->firstChild == nullptr);
            if (child->type == NodeType::Text || isPlainOrBadgeElement) {
                const keel::f32 tw = keel::min(innerRect.w, intr.x);
                const keel::f32 th = keel::min(innerRect.h, intr.y);
                Alignment effAlign = colAlign;
                if (child->type == NodeType::Text && child->align != Alignment::Start) {
                    effAlign = child->align;
                } else if (isPlainOrBadgeElement) {
                    if (const auto* ep = child->As<ElementPayload>(); ep && ep->opts.align != Alignment::Start) {
                        effAlign = ep->opts.align;
                    }
                }
                const keel::f32 tx = innerRect.x + (innerRect.w - tw) * AlignToFactor(effAlign);
                const keel::f32 ty = innerRect.y + (innerRect.h - th) * 0.5f;
                const Rect tRect(tx, ty, tw, th);
                if (child->arrangeFn) {
                    child->arrangeFn(child, tRect, childTheme);
                } else {
                    child->computedRect = tRect;
                }
                continue;
            }

            // Interactive Control widget inside a column
            keel::f32 cw = intr.x;
            if (child->widthMode == SizeMode::Fixed && child->fixedWidth > 0.0f) {
                cw = keel::min(innerRect.w, child->fixedWidth);
            } else if (child->widthMode == SizeMode::Stretch) {
                cw = innerRect.w;
            } else {
                cw = keel::min(innerRect.w, intr.x);
            }
            const keel::f32 ch = keel::min(innerRect.h - 4.0f, keel::max(intr.y, 18.0f));
            const keel::f32 cx = innerRect.x + (innerRect.w - cw) * AlignToFactor(colAlign);
            const keel::f32 cy = innerRect.y + (innerRect.h - ch) * 0.5f;
            const Rect cRect(cx, cy, cw, ch);

            if (child->arrangeFn) {
                child->arrangeFn(child, cRect, childTheme);
            } else {
                child->computedRect = cRect;
            }
            unionControls = (unionControls.w <= 0.0f) ? cRect : unionControls.Union(cRect);
        }

        p->state->controlsRect = unionControls;
        return;
    }

    if (!rowNode->firstChild) {
        p->state->controlsRect = Rect{};
        return;
    }

    // Single-Column Mode: reserve badge width on the far right, then place embedded controls to the left of badge
    keel::f32 rightEdge = bounds.Right() - rm.padX;
    if (!p->opts.badge.empty()) {
        const keel::f32 badgePadX = keel::max(5.0f, rm.badgeFont * 0.45f);
        const keel::f32 badgeW = TextUtil::MeasureWidth(p->opts.badge, rm.badgeFont, p->lastCanvas) + badgePadX * 2.0f;
        rightEdge -= (badgeW + rm.gap);
    }

    const Vec2 ctrlSlot = MeasureControlsSlot(rowNode, *p, bounds.w, curX, rm, p->lastCanvas, theme);
    keel::f32 ctrlStartX = keel::max(curX, rightEdge - ctrlSlot.x);
    keel::f32 x = ctrlStartX;
    Rect unionControls{};
    const bool singleChild = (rowNode->childCount == 1);

    for (Node* child = rowNode->firstChild; child != nullptr; child = child->nextSibling) {
        if (child->isSpacer) {
            child->computedRect = Rect(x, bounds.y, 0.0f, 0.0f);
            continue;
        }

        const Vec2 cm = MeasureEmbeddedChild(child, bounds.w, singleChild, p->opts.controlWidth, rm, p->lastCanvas, theme);
        const keel::f32 cw = keel::min(cm.x, keel::max(0.0f, rightEdge - x));
        const keel::f32 ch = keel::min(bounds.h - 2.0f, keel::max(cm.y, 18.0f));
        const keel::f32 cy = bounds.y + (bounds.h - ch) * 0.5f;
        const Rect cRect(x, cy, cw, ch);

        if (child->firstChild != nullptr &&
            (child->type == NodeType::Cell || child->type == NodeType::Row ||
             child->type == NodeType::Column || child->type == NodeType::Box)) {
            ArrangeEmbeddedContainerChildren(child, cRect, Alignment::End, rm, p->lastCanvas, theme, unionControls);
        } else {
            const UiTheme& childTheme = child->GetTheme(theme);
            if (child->type == NodeType::Cell) {
                if (auto* cp = child->As<TreeCellPayload>()) {
                    cp->resolvedAlign = Alignment::End;
                }
            }
            if (child->arrangeFn) {
                child->arrangeFn(child, cRect, childTheme);
            } else {
                child->computedRect = cRect;
            }
            if (IsInteractiveEmbeddedLeaf(child)) {
                unionControls = (unionControls.w <= 0.0f) ? cRect : unionControls.Union(cRect);
            }
        }
        x += cw + rm.gap;
    }

    p->state->controlsRect = unionControls;
}

void detail::TreeView::RenderRow(
    const Node* rowNode,
    ICanvas& canvas,
    const UiTheme& theme
) noexcept {
    if (!rowNode) return;
    const Rect bounds = rowNode->computedRect;
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) return;

    const auto* p = rowNode->As<TreeItemPayload>();
    if (!p) return;

    const auto& pal = theme.palette;
    const RowMetrics rm = ComputeRowMetrics(*p, rowNode->uiSize, theme);
    const bool hovered = rowNode->hovered;
    const bool pressed = rowNode->pressed;
    const bool disabled = rowNode->disabled;
    const bool selected = p->selected;
    const bool isBranch = !p->isLeaf && (p->hasChildItems || p->opts.forceBranch || p->explicitBranch || !p->opts.defaultOpen);

    const ChromeMetrics chromeM = theme.Painter().GetChromeMetrics(theme);
    const bool solidSel = chromeM.solidSelectionHighlight;
    const TreeSelectionStyle selStyle = p->tree ? p->tree->opts.selectionStyle : TreeSelectionStyle::Indicator;
    const Color accentCol = p->opts.color.HasAny()
        ? theme.ResolveColor(p->opts.color, hovered, selected, disabled, pal.accent)
        : ((p->tree && p->tree->opts.color.HasAny())
            ? theme.ResolveColor(p->tree->opts.color, hovered, selected, disabled, pal.accent)
            : pal.accent);
    const bool hasGridLines = (p->tree != nullptr && p->tree->opts.gridLines);
    const keel::f32 themeRadius = theme.GetRadius(rowNode->uiSize);
    const keel::f32 radius = p->opts.border.radius.has_value()
        ? *p->opts.border.radius
        : ((hasGridLines || solidSel || themeRadius <= 0.01f) ? 0.0f : keel::max(4.0f, themeRadius * 0.70f));

    // 1. Row background (zebra stripe, custom background, hover, selection)
    const bool onSolidSel = selected && solidSel && !p->opts.background.HasAny();
    Color rowBg = Color::Transparent();
    if (p->tree && p->tree->opts.striped && (p->visibleRowIndex & 1) == 1) {
        rowBg = pal.surfaceHover.WithAlphaF(0.22f);
    }
    if (p->opts.background.HasAny()) {
        rowBg = theme.ResolveColor(
            p->opts.background,
            hovered,
            pressed || selected,
            disabled,
            pal.surfaceHover,
            pal.surfaceHover,
            pal.surfaceActive,
            pal.surfaceHover.WithAlphaF(0.30f)
        );
    } else if (selected) {
        if (solidSel) {
            rowBg = disabled ? accentCol.WithAlphaF(theme.disabledOpacity) : accentCol;
        } else {
            const keel::f32 alpha = (selStyle == TreeSelectionStyle::Pill)
                ? (hovered ? 0.26f : 0.20f)
                : (hovered ? 0.20f : 0.14f);
            rowBg = accentCol.WithAlphaF(disabled ? 0.08f : alpha);
        }
    } else if (!disabled && (hovered || pressed)) {
        rowBg = pressed ? pal.surfaceActive.WithAlphaF(0.75f) : pal.surfaceHover.WithAlphaF(0.55f);
    }

    const keel::f32 borderW = (p->opts.border.width > 0.0f) ? p->opts.border.width : 0.0f;
    Color borderCol = Color::Transparent();
    if (borderW > 0.0f) {
        borderCol = theme.ResolveColor(p->opts.border.color, hovered, selected, disabled, pal.borderSubtle, pal.borderHover, accentCol, pal.borderSubtle);
    }
    if (rowBg.a > 0 || borderW > 0.0f) {
        if (radius > 0.0f) {
            canvas.DrawRoundRect(bounds, radius, rowBg, borderCol, borderW);
        } else {
            canvas.DrawRect(bounds, rowBg);
            if (borderW > 0.0f && borderCol.a > 0u) {
                canvas.DrawRoundRect(bounds, 0.0f, Color::Transparent(), borderCol, borderW);
            }
        }
    }

    if (hasGridLines) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const keel::f32 lineY = bounds.Bottom() - pg.UnitStepDp() * 0.5f;
        pg.DrawAlignedLine(canvas, {bounds.x, lineY}, {bounds.Right(), lineY}, pal.borderSubtle.WithAlpha(85), 1.0f);
    }

    // Left vertical accent indicator bar when selected in Indicator mode (modern translucent selection only)
    if (selected && selStyle == TreeSelectionStyle::Indicator && !solidSel) {
        const keel::f32 barW = 3.0f;
        const keel::f32 barPadY = keel::max(4.0f, bounds.h * 0.18f);
        const Rect barRect(bounds.x + 1.0f, bounds.y + barPadY, barW, keel::max(4.0f, bounds.h - barPadY * 2.0f));
        canvas.DrawRoundRect(barRect, barW * 0.5f, disabled ? accentCol.WithAlphaF(theme.disabledOpacity) : accentCol);
    }

    // Focus ring
    if (rowNode->focused && !disabled && !theme.Painter().GetChromeMetrics(theme).suppressFocusRing) {
        const Color ringCol = onSolidSel ? pal.accentText.WithAlphaF(0.75f) : pal.focusRing.WithAlphaF(0.75f);
        canvas.DrawRoundRect(bounds.Inset(1.0f), radius, Color::Transparent(), ringCol, 1.0f);
    }

    keel::f32 curX = bounds.x + rm.padX + rm.indentWidth;

    // 2. Branch expander (`[+]`/`[-]` box in Classic3D, chevron arrows otherwise)
    if (isBranch) {
        const keel::f32 chevX = curX + (rm.chevronSlotW - rm.chevronSize) * 0.5f;
        const keel::f32 chevY = bounds.y + (bounds.h - rm.chevronSize) * 0.5f;
        const bool chevHover = hovered && p->state && p->state->chevronRect.Contains(p->ctx ? p->ctx->GetMousePos() : Vec2{-1.0f, -1.0f});
        Color chevCol = onSolidSel ? pal.accentText : (selected ? accentCol : (chevHover ? pal.textPrimary : pal.textSecondary));
        if (disabled) chevCol = chevCol.WithAlphaF(theme.disabledOpacity);
        theme.Painter().DrawTreeExpander(canvas, theme, TreeExpanderPaintParams{
            .rect          = Rect(chevX, chevY, rm.chevronSize, rm.chevronSize),
            .expanded      = p->open,
            .hovered       = chevHover,
            .selected      = selected,
            .disabled      = disabled,
            .fallbackColor = chevCol
        });
    }
    curX += rm.chevronSlotW + rm.gap;

        // 3. Optional Checkbox (delegated to active IStylePainter::DrawCheckbox)
    if (p->opts.checked != nullptr) {
        const keel::f32 chkY = bounds.y + (bounds.h - rm.checkboxSize) * 0.5f;
        const Rect chkRect(curX, chkY, rm.checkboxSize, rm.checkboxSize);
        const keel::f32 chkRadius = (themeRadius <= 0.01f) ? 0.0f : keel::max(3.0f, rm.checkboxSize * 0.22f);
        const bool isChecked = *p->opts.checked;
        const bool isIndet = p->opts.indeterminate;
        const bool chkPressed = pressed && p->state && p->state->checkboxRect.Contains(p->ctx ? p->ctx->GetMousePos() : Vec2{-1.0f, -1.0f});

        Color boxBg = (isChecked || isIndet) ? accentCol : pal.surface;
        Color boxBorder = (isChecked || isIndet) ? (onSolidSel ? pal.accentText : accentCol) : (onSolidSel ? pal.accentText : pal.border);
        if (disabled) {
            boxBg = boxBg.WithAlphaF(theme.disabledOpacity);
            boxBorder = boxBorder.WithAlphaF(theme.disabledOpacity);
        }
        const Color defaultMarkCol = disabled ? pal.textPrimary.WithAlphaF(theme.disabledOpacity) : pal.accentText;
        const CheckState chkState = isIndet
            ? CheckState::Indeterminate
            : (isChecked ? CheckState::Checked : CheckState::Unchecked);
        theme.Painter().DrawCheckbox(canvas, theme, CheckboxPaintParams{
            .rect = chkRect,
            .cornerRadius = chkRadius,
            .fill = boxBg,
            .stroke = boxBorder,
            .strokeWidth = 1.25f,
            .markColor = defaultMarkCol,
            .state = chkState,
            .pressed = chkPressed,
            .disabled = disabled,
            .onSolidHighlight = onSolidSel
        });
        curX += rm.checkboxSize + rm.gap;
    }

    // 4. Optional Icon (supports openIcon when expanded)
    const Icon activeIcon = (p->open && p->opts.openIcon.IsValid()) ? p->opts.openIcon : p->opts.icon;
    if (activeIcon.IsValid()) {
        const keel::f32 iconY = bounds.y + (bounds.h - rm.iconSize) * 0.5f;
        Color iconCol = onSolidSel
            ? (disabled ? pal.accentText.WithAlphaF(theme.disabledOpacity) : pal.accentText)
            : (selected ? accentCol : theme.ResolveTextColor(p->opts.text, UiVariant::Secondary, disabled, hovered, selected));
        if (!p->opts.text.color.HasAny() && !selected) {
            iconCol = hovered ? pal.textPrimary : pal.textSecondary;
            if (disabled) iconCol = iconCol.WithAlphaF(theme.disabledOpacity);
        }
        activeIcon.Draw(canvas, Rect(curX, iconY, rm.iconSize, rm.iconSize), iconCol);
        curX += rm.iconSize + rm.gap;
    }

    // 5. Compute right boundary of Column 0 (or full row in single-column mode)
    const bool multiCol = (p->tree != nullptr && p->tree->columnCount > 0);
    keel::f32 rightLimit = multiCol
        ? (bounds.x + p->tree->resolvedColW[0] - rm.padX)
        : (bounds.Right() - rm.padX);

    // 5a. Trailing Badge (in Col 0 or row right)
    if (!p->opts.badge.empty() && rightLimit > curX + 24.0f) {
        const keel::f32 badgePadX = keel::max(5.0f, rm.badgeFont * 0.45f);
        const keel::f32 badgeTextW = TextUtil::MeasureWidth(p->opts.badge, rm.badgeFont, &canvas);
        const keel::f32 badgeW = badgeTextW + badgePadX * 2.0f;
        const keel::f32 badgeH = keel::max(16.0f, rm.badgeFont + 4.0f);
        const keel::f32 badgeX = rightLimit - badgeW;
        const keel::f32 badgeY = bounds.y + (bounds.h - badgeH) * 0.5f;

        Color badgeBg = onSolidSel ? pal.accentText.WithAlphaF(0.20f) : (selected ? accentCol.WithAlphaF(0.24f) : pal.surfaceHover);
        Color badgeTextCol = onSolidSel ? pal.accentText : (selected ? accentCol : pal.textSecondary);
        if (p->opts.badge.color.HasAny() && !onSolidSel) {
            const Color resolved = theme.ResolveColor(p->opts.badge.color, hovered, selected, disabled, accentCol);
            const Color treeBg = (p->tree && p->tree->outerNode && p->tree->outerNode->backgroundColor.a > 0u)
                ? p->tree->outerNode->backgroundColor
                : pal.inputBackground;
            badgeBg = resolved.WithAlphaF(disabled ? 0.12f : 0.20f);
            badgeTextCol = disabled ? resolved.WithAlphaF(theme.disabledOpacity) : theme.EnsureReadableInk(resolved, treeBg);
        } else if (disabled) {
            badgeBg = badgeBg.WithAlphaF(theme.disabledOpacity);
            badgeTextCol = badgeTextCol.WithAlphaF(theme.disabledOpacity);
        }

        const Rect badgeR(badgeX, badgeY, badgeW, badgeH);
        theme.Painter().DrawBadge(canvas, theme, badgeR, badgeBg, Color::Transparent(), 0.0f, badgeH * 0.5f);
        canvas.DrawDefaultTextBox(p->opts.badge.text, badgeR, rm.badgeFont, badgeTextCol, 0.5f, 0.5f);
        rightLimit = badgeX - rm.gap;
    }

    // 5b. Embedded trailing controls slot reservation (single-column mode only)
    if (!multiCol && p->state && p->state->controlsRect.w > 0.0f) {
        rightLimit = keel::min(rightLimit, p->state->controlsRect.x - rm.gap);
    }

    // 5c. Detail metadata text (to the left of controls/badge)
    if (!p->opts.detail.empty() && rightLimit > curX + 40.0f) {
        const keel::f32 detailW = keel::min(
            TextUtil::MeasureWidth(p->opts.detail, rm.detailFont, &canvas),
            keel::max(0.0f, (rightLimit - curX) * 0.45f)
        );
        if (detailW > 12.0f) {
            const keel::f32 detailX = rightLimit - detailW;
            const Color rawDetailCol = theme.ResolveTextColor(p->opts.detail, UiVariant::Muted, disabled, hovered, selected);
            Color detailCol = rawDetailCol;
            if (onSolidSel) {
                const bool autoDerivedSingle = p->opts.detail.color.normal.has_value() &&
                    p->opts.detail.color.active.has_value() &&
                    (*p->opts.detail.color.active == StateColor::DarkenColor(*p->opts.detail.color.normal));
                if (!p->opts.detail.color.active.has_value() || autoDerivedSingle ||
                    Color::ContrastRatio(rawDetailCol, pal.accent) < 4.5f) {
                    detailCol = disabled ? pal.accentText.WithAlphaF(theme.disabledOpacity) : pal.accentText.WithAlphaF(0.84f);
                }
            }
            const auto displayDetail = TextUtil::TruncateWithEllipsis(p->opts.detail.text, detailW, rm.detailFont, &canvas);
            canvas.DrawDefaultTextBox(displayDetail, Rect(detailX, bounds.y, detailW, bounds.h), rm.detailFont, detailCol, 1.0f, 0.5f);
            rightLimit = detailX - rm.gap;
        }
    }

    // 6. Primary Label + optional Description
    const keel::f32 availTextW = keel::max(0.0f, rightLimit - curX);
    if (availTextW > 2.0f) {
        const Color rawLabelCol = theme.ResolveTextColor(
            p->opts.text,
            UiVariant::Default,
            disabled,
            hovered,
            selected
        );
        Color labelCol = rawLabelCol;
        if (onSolidSel) {
            const bool autoDerivedSingle = p->opts.text.color.normal.has_value() &&
                p->opts.text.color.active.has_value() &&
                (*p->opts.text.color.active == StateColor::DarkenColor(*p->opts.text.color.normal));
            if (!p->opts.text.color.active.has_value() || autoDerivedSingle ||
                Color::ContrastRatio(rawLabelCol, pal.accent) < 4.5f) {
                labelCol = disabled ? pal.accentText.WithAlphaF(theme.disabledOpacity) : pal.accentText;
            }
        }
        const bool hasDesc = !p->opts.description.empty();
        if (!hasDesc) {
            const auto displayLabel = TextUtil::TruncateWithEllipsis(p->opts.text.text, availTextW, rm.labelFont, &canvas);
            canvas.DrawDefaultTextBox(displayLabel, Rect(curX, bounds.y, availTextW, bounds.h), rm.labelFont, labelCol, 0.0f, 0.5f);
        } else {
            const keel::f32 labelLineH = canvas.GetLineHeight(rm.labelFont);
            const keel::f32 descLineH = canvas.GetLineHeight(rm.descFont);
            const keel::f32 lineGap = 2.0f;
            const keel::f32 totalTextH = labelLineH + lineGap + descLineH;
            const keel::f32 startY = bounds.y + (bounds.h - totalTextH) * 0.5f;

            const auto displayLabel = TextUtil::TruncateWithEllipsis(p->opts.text.text, availTextW, rm.labelFont, &canvas);
            canvas.DrawDefaultTextBox(displayLabel, Rect(curX, startY, availTextW, labelLineH), rm.labelFont, labelCol, 0.0f, 0.5f);

            const Color rawDescCol = theme.ResolveTextColor(p->opts.description, UiVariant::Muted, disabled, hovered, selected);
            Color descCol = rawDescCol;
            if (onSolidSel) {
                const bool autoDerivedSingle = p->opts.description.color.normal.has_value() &&
                    p->opts.description.color.active.has_value() &&
                    (*p->opts.description.color.active == StateColor::DarkenColor(*p->opts.description.color.normal));
                if (!p->opts.description.color.active.has_value() || autoDerivedSingle ||
                    Color::ContrastRatio(rawDescCol, pal.accent) < 4.5f) {
                    descCol = disabled ? pal.accentText.WithAlphaF(theme.disabledOpacity) : pal.accentText.WithAlphaF(0.84f);
                }
            }
            const auto displayDesc = TextUtil::TruncateWithEllipsis(p->opts.description.text, availTextW, rm.descFont, &canvas);
            canvas.DrawDefaultTextBox(displayDesc, Rect(curX, startY + labelLineH + lineGap, availTextW, descLineH), rm.descFont, descCol, 0.0f, 0.5f);
        }
    }
}

void detail::TreeView::RenderHeader(
    const Node* headerNode,
    ICanvas& canvas,
    const UiTheme& theme
) noexcept {
    if (!headerNode) return;
    const Rect headerRect = headerNode->computedRect;
    if (headerRect.w <= 0.0f || headerRect.h <= 0.0f) return;

    auto* tree = headerNode->As<TreeViewPayload>();
    if (!tree || tree->columnCount == 0) return;

    const auto& pal = theme.palette;
    constexpr keel::f32 scale = 1.0f;
    const ComponentMetrics& cm = theme.GetMetrics(headerNode->uiSize);
    const keel::f32 cellPadX = keel::max(6.0f, keel::round(cm.paddingX * 0.65f));

    const keel::f32 colOriginX = (tree->resolvedColTotalW > 0.0f) ? tree->resolvedColOriginX : headerRect.x;
    const keel::f32 colTotalW = (tree->resolvedColTotalW > 0.0f) ? tree->resolvedColTotalW : headerRect.w;
    ResolveTreeColumns(*const_cast<TreeViewPayload*>(tree), colTotalW, theme);

    if (tree->state) {
        tree->state->lastHeaderRect = headerRect;
        tree->state->lastColOriginX = colOriginX;
        tree->state->lastColTotalW = colTotalW;
    }

    canvas.PushClip(headerRect);
    const ChromeMetrics chromeM = theme.Painter().GetChromeMetrics(theme);
    const Color headerBg = (theme.mode == ThemeMode::Light) ? pal.surface : pal.surfaceElevated;
    canvas.DrawRect(headerRect, headerBg);

    keel::f32 rightmostDrawn = headerRect.x;
    for (keel::usize i = 0; i < tree->columnCount; ++i) {
        const auto& col = tree->columns[i];
        const keel::f32 colX = colOriginX + tree->resolvedColX[i];
        const keel::f32 colW = tree->resolvedColW[i];
        const Rect colHdrRect(colX, headerRect.y, colW, headerRect.h);
        rightmostDrawn = keel::max(rightmostDrawn, colHdrRect.Right());
        if (!colHdrRect.Intersects(headerRect)) continue;

        const keel::i32 iCol = keel::as<keel::i32>(i);
        const bool isHovered = (tree->hoveredHeaderCol == iCol) && col.sortable;
        const bool isPressed = (tree->pressedHeaderCol == iCol) && col.sortable;
        const bool isSorted = tree->state && (tree->state->sortColumn == iCol) &&
                              (tree->state->sortDirection != TableSortDirection::None);
        const bool dividerActive = (tree->state && tree->state->resizingCol == iCol) ||
                                   (tree->hoveredDividerCol == iCol);
        theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
            .rect = colHdrRect,
            .hovered = isHovered,
            .pressed = isPressed,
            .sorted = isSorted,
            .sortable = col.sortable,
            .dividerActive = dividerActive,
            .showRightDivider = (i + 1 < tree->columnCount),
            .isFrozenSeam = false
        });

        const keel::f32 sortArrowReserve = col.sortable ? 14.0f : 0.0f;
        Rect titleRect(
            colX + cellPadX,
            headerRect.y,
            keel::max(0.0f, colW - cellPadX * 2.0f - sortArrowReserve),
            headerRect.h
        );
        const Color baseTitleCol = isSorted ? pal.accent : (chromeM.recessedRegions ? pal.textPrimary : pal.textSecondary);
        const Color titleCol = headerNode->disabled ? baseTitleCol.WithAlphaF(theme.disabledOpacity) : baseTitleCol;
        const keel::f32 colFontSize = theme.ResolveFontSize(col.title, TextRole::LabelMedium, headerNode->uiSize);

        if (col.icon.IsValid()) {
            const keel::f32 iconSz = keel::min(keel::max(10.0f, keel::round(colFontSize * 1.15f)) * scale, headerRect.h * 0.55f);
            const Rect iconRect(titleRect.x, headerRect.y + (headerRect.h - iconSz) * 0.5f, iconSz, iconSz);
            col.icon.Draw(canvas, iconRect, titleCol);
            const keel::f32 adv = iconSz + 5.0f * scale;
            titleRect.x += adv;
            titleRect.w = keel::max(0.0f, titleRect.w - adv);
        }

        if (!col.title.empty() && titleRect.w > 2.0f) {
            const Color resolvedTitleCol = isSorted
                ? titleCol
                : theme.ResolveColor(col.title.color, isHovered, isPressed, headerNode->disabled, titleCol);
            const auto truncated = TextUtil::TruncateWithEllipsis(
                col.title.text,
                titleRect.w,
                colFontSize,
                &canvas
            );
            canvas.DrawTextBox(
                truncated,
                titleRect,
                colFontSize,
                resolvedTitleCol,
                AlignToFactor(col.align),
                0.5f
            );
        }

        if (col.sortable) {
            const keel::f32 arrowCx = colX + colW - cellPadX - 4.0f;
            const keel::f32 arrowCy = headerRect.Center().y;
            const keel::f32 s = 3.5f;
            if (isSorted) {
                if (tree->state->sortDirection == TableSortDirection::Ascending) {
                    canvas.DrawLine(Vec2(arrowCx - s, arrowCy + s * 0.5f), Vec2(arrowCx, arrowCy - s * 0.6f), pal.accent, 1.6f);
                    canvas.DrawLine(Vec2(arrowCx, arrowCy - s * 0.6f), Vec2(arrowCx + s, arrowCy + s * 0.5f), pal.accent, 1.6f);
                } else {
                    canvas.DrawLine(Vec2(arrowCx - s, arrowCy - s * 0.5f), Vec2(arrowCx, arrowCy + s * 0.6f), pal.accent, 1.6f);
                    canvas.DrawLine(Vec2(arrowCx, arrowCy + s * 0.6f), Vec2(arrowCx + s, arrowCy - s * 0.5f), pal.accent, 1.6f);
                }
            } else if (isHovered) {
                const Color hintCol = pal.textMuted.WithAlpha(160);
                canvas.DrawLine(Vec2(arrowCx - s * 0.8f, arrowCy - 1.5f), Vec2(arrowCx, arrowCy - s), hintCol, 1.2f);
                canvas.DrawLine(Vec2(arrowCx, arrowCy - s), Vec2(arrowCx + s * 0.8f, arrowCy - 1.5f), hintCol, 1.2f);
                canvas.DrawLine(Vec2(arrowCx - s * 0.8f, arrowCy + 1.5f), Vec2(arrowCx, arrowCy + s), hintCol, 1.2f);
                canvas.DrawLine(Vec2(arrowCx, arrowCy + s), Vec2(arrowCx + s * 0.8f, arrowCy + 1.5f), hintCol, 1.2f);
            }
        }
    }

    // Fill any trailing header strip above the vertical scrollbar gutter with a matching header cap cell
    if (rightmostDrawn < headerRect.Right() - 0.5f) {
        theme.Painter().DrawTableHeaderCell(canvas, theme, TableHeaderCellPaintParams{
            .rect = Rect(rightmostDrawn, headerRect.y, headerRect.Right() - rightmostDrawn, headerRect.h),
            .hovered = false,
            .pressed = false,
            .sorted = false,
            .sortable = false,
            .dividerActive = false,
            .showRightDivider = false,
            .isFrozenSeam = false
        });
    }
    if (!chromeM.recessedRegions) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const keel::f32 hdrBotY = headerRect.Bottom() - pg.UnitStepDp() * 0.5f;
        pg.DrawAlignedLine(
            canvas,
            Vec2(headerRect.x, hdrBotY),
            Vec2(headerRect.Right(), hdrBotY),
            pal.border,
            1.0f
        );
    }
    canvas.PopClip();
}

void detail::TreeView::RenderOverlay(
    const Node* outerNode,
    ICanvas& canvas,
    const UiTheme& theme
) noexcept {
    if (!outerNode) return;
    const auto* tree = outerNode->As<TreeViewPayload>();
    if (!tree || tree->columnCount == 0 || !tree->scrollNode) return;

    const Rect bodyRect = tree->scrollNode->computedRect;
    if (bodyRect.w <= 0.0f || bodyRect.h <= 0.0f) return;

    const auto& pal = theme.palette;
    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::f32 colOriginX = (tree->resolvedColTotalW > 0.0f) ? tree->resolvedColOriginX : bodyRect.x;

    canvas.PushClip(bodyRect);

    if (tree->opts.gridLines) {
        for (keel::usize i = 0; i + 1 < tree->columnCount; ++i) {
            const keel::f32 divX = colOriginX + tree->resolvedColX[i] + tree->resolvedColW[i];
            if (divX >= bodyRect.x && divX < bodyRect.Right() - 0.5f) {
                pg.DrawAlignedLine(
                    canvas,
                    Vec2(divX, bodyRect.y),
                    Vec2(divX, bodyRect.Bottom()),
                    pal.borderSubtle.WithAlpha(85),
                    1.0f
                );
            }
        }
    }

    const keel::i32 activeDivCol = (tree->state && tree->state->resizingCol >= 0)
        ? tree->state->resizingCol
        : tree->hoveredDividerCol;
    if (activeDivCol >= 0 && keel::as<keel::usize>(activeDivCol) + 1 < tree->columnCount) {
        const keel::usize colIdx = keel::as<keel::usize>(activeDivCol);
        const bool isDragging = (tree->state && tree->state->resizingCol >= 0);
        const keel::f32 guideX = keel::clamp(
            colOriginX + tree->resolvedColX[colIdx] + tree->resolvedColW[colIdx],
            bodyRect.x + 1.0f,
            bodyRect.Right() - 1.5f
        );
        const Color guideCol = isDragging
            ? pal.accent.WithAlpha(210)
            : pal.accent.WithAlpha(110);
        pg.DrawAlignedLine(
            canvas,
            Vec2(guideX, bodyRect.y),
            Vec2(guideX, bodyRect.Bottom()),
            guideCol,
            isDragging ? 1.5f : 1.0f
        );
    }

    canvas.PopClip();
}

void detail::TreeView::RenderBranchGuides(
    const Node* branchNode,
    ICanvas& canvas,
    const UiTheme& theme
) noexcept {
    if (!branchNode || !branchNode->firstChild) return;
    const auto* p = branchNode->As<TreeItemPayload>();
    if (!p || !p->effectiveOpen || !p->hasChildItems) return;

    const TreeGuides guides = p->tree ? p->tree->opts.guides : TreeGuides::Connected;
    if (guides == TreeGuides::None) return;

    const Node* parentRow = branchNode->firstChild;
    const Node* firstChildBranch = parentRow->nextSibling;
    if (!firstChildBranch) return;

    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::i32 step = pg.UnitStepPx();
    const keel::f32 stepDp = pg.PxToDp(step);
    const RowMetrics rm = ComputeRowMetrics(*p, parentRow->uiSize, theme);
    const keel::f32 guideX = pg.SnapLineCenterX(parentRow->computedRect.x + rm.padX + rm.indentWidth + rm.chevronSlotW * 0.5f, step);
    const keel::f32 startY = pg.SnapEdgeY(parentRow->computedRect.Bottom());

    const Node* lastChildRow = nullptr;
    const Node* trailingVirtualSpacer = nullptr;
    for (const Node* cb = firstChildBranch; cb != nullptr; cb = cb->nextSibling) {
        if (cb->type == NodeType::TreeBranch && cb->firstChild && cb->firstChild->computedRect.h > 0.0f) {
            lastChildRow = cb->firstChild;
            trailingVirtualSpacer = nullptr;
        } else if (cb->id == kVirtualSpacerId && cb->computedRect.h > 0.0f) {
            trailingVirtualSpacer = cb;
        }
    }
    if (!lastChildRow && !trailingVirtualSpacer) return;

    const auto& pal = theme.palette;
    const Color accentCol = p->opts.color.HasAny()
        ? theme.ResolveColor(p->opts.color, false, p->selected, parentRow->disabled, pal.accent)
        : ((p->tree && p->tree->opts.color.HasAny())
            ? theme.ResolveColor(p->tree->opts.color, false, p->selected, parentRow->disabled, pal.accent)
            : pal.accent);
    const Color guideCol = p->selected
        ? accentCol.WithAlphaF(0.55f)
        : pal.border.WithAlphaF(0.65f);

    const keel::f32 endY = trailingVirtualSpacer
        ? pg.SnapEdgeY(trailingVirtualSpacer->computedRect.Bottom())
        : ((guides == TreeGuides::Connected)
            ? pg.SnapLineCenterY(lastChildRow->computedRect.Center().y, step)
            : pg.SnapEdgeY(lastChildRow->computedRect.Bottom()));

    if (endY > startY) {
        canvas.DrawLine({guideX, startY}, {guideX, endY}, guideCol, stepDp);
    }

    if (guides == TreeGuides::Connected) {
        const keel::f32 tickLen = keel::max(6.0f, rm.indentStep - rm.chevronSlotW * 0.5f - 2.0f);
        for (const Node* cb = firstChildBranch; cb != nullptr; cb = cb->nextSibling) {
            if (cb->type == NodeType::TreeBranch && cb->firstChild && cb->firstChild->computedRect.h > 0.0f) {
                const keel::f32 cy = pg.SnapLineCenterY(cb->firstChild->computedRect.Center().y, step);
                canvas.DrawLine({guideX, cy}, {guideX + tickLen, cy}, guideCol, stepDp);
            }
        }
    }
}

} // namespace guikit
