#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;

/// Fixed-capacity UTF-8 panel identifier stored inline without heap allocations.
using DockPanelId = keel::FixedString<64>;

/// Fixed-capacity UTF-8 docking group identifier (e.g. `"scripts"`, `"variables"`).
using DockGroupId = keel::FixedString<32>;

/// Clamps an arbitrary UTF-8 string reference into a fixed-capacity `DockGroupId`.
[[nodiscard]] inline DockGroupId MakeDockGroupId(keel::StringRef group) noexcept {
    return DockGroupId(group.size() >= 32u ? group.substr(0u, 31u) : group);
}

/// Sentinel index indicating an absent or uninitialized node in `DockLayout`.
inline constexpr keel::u32 kDockInvalidNode = 0xFFFFFFFFu;

/// Bitmask of structural drag-and-drop operations permitted for a dock panel.
enum class DockDragFlags : keel::u8 {
    None      = 0u,
    Reorder   = 1u << 0, ///< Reorder tabs within own tab group
    TabMerge  = 1u << 1, ///< Merge as a tab into a compatible tab group (Center / tab strip)
    SplitPane = 1u << 2, ///< Split a compatible pane (Left / Right / Top / Bottom)
    RootEdge  = 1u << 3, ///< Dock onto the outer perimeter of the DockArea
    Float     = 1u << 4, ///< Detach into an in-window floating card

    /// Unrestricted docking (default for general-purpose apps).
    Freeform  = Reorder | TabMerge | SplitPane | RootEdge | Float,
    /// Typed document tab (e.g. scripts): reorder, tab-merge, and side-by-side split strictly inside its group.
    Document  = Reorder | TabMerge | SplitPane,
    /// Single-pane tab group (e.g. Variable Inspector): reorder and tab-merge within its group, no splitting.
    TabGroup  = Reorder | TabMerge,
    /// Singleton tool panel (e.g. Workspace, Files, Console): never merges as a tab; repositions via split or root edge.
    ToolPane  = SplitPane | RootEdge
};

[[nodiscard]] constexpr DockDragFlags operator|(DockDragFlags a, DockDragFlags b) noexcept {
    return keel::from_underlying<DockDragFlags>(keel::as<keel::u8>(keel::as<keel::u8>(a) | keel::as<keel::u8>(b)));
}

[[nodiscard]] constexpr DockDragFlags operator&(DockDragFlags a, DockDragFlags b) noexcept {
    return keel::from_underlying<DockDragFlags>(keel::as<keel::u8>(keel::as<keel::u8>(a) & keel::as<keel::u8>(b)));
}

[[nodiscard]] constexpr DockDragFlags operator~(DockDragFlags a) noexcept {
    return keel::from_underlying<DockDragFlags>(keel::as<keel::u8>(~keel::as<keel::u8>(a)));
}

[[nodiscard]] constexpr bool HasDockFlag(DockDragFlags flags, DockDragFlags bit) noexcept {
    return (keel::as<keel::u8>(flags) & keel::as<keel::u8>(bit)) == keel::as<keel::u8>(bit);
}

[[nodiscard]] constexpr bool HasAnyDockFlag(DockDragFlags flags, DockDragFlags mask) noexcept {
    return (keel::as<keel::u8>(flags) & keel::as<keel::u8>(mask)) != 0u;
}

/// Target side when docking or splitting a panel relative to another panel or the DockArea root.
enum class DockSide : keel::u8 {
    Center = 0, ///< Insert as a tab inside the target tab group
    Left,       ///< Split horizontally, placing the panel on the left
    Right,      ///< Split horizontally, placing the panel on the right
    Top,        ///< Split vertically, placing the panel on the top
    Bottom      ///< Split vertically, placing the panel on the bottom
};

/// Discriminator for nodes in the binary docking tree.
enum class DockNodeKind : keel::u8 {
    Tabs = 0, ///< Leaf tab group containing one or more docked panel IDs
    Split     ///< Internal binary split dividing space along `orientation`
};

/// Single node inside a `DockLayout` binary tree.
struct DockNode {
    DockNodeKind kind{DockNodeKind::Tabs};
    Orientation orientation{Orientation::Horizontal}; ///< Split axis when `kind == DockNodeKind::Split`
    keel::f32 ratio{0.5f};                            ///< First-child fraction clamped to [0.05..0.95]
    keel::u32 first{kDockInvalidNode};                ///< Left/Top child node index
    keel::u32 second{kDockInvalidNode};               ///< Right/Bottom child node index
    DockGroupId group{};                              ///< Typed group owning this tab leaf (empty = unrestricted)
    keel::SmallArray<DockPanelId, 8> panelIds;        ///< Ordered tab IDs when `kind == DockNodeKind::Tabs`
    keel::usize activeTab{0};                         ///< Selected tab index within `panelIds`
    bool collapsed{false};                            ///< When true, `Tabs` or `Split` subtree collapses into a single compact rail
    bool placeholder{false};                          ///< Transient empty edge drop slot (never serialized)
    DockSide placeholderEdge{DockSide::Center};       ///< Edge associated with a transient empty drop slot
};

/// In-window floating card state for a torn-off dock panel.
struct DockFloatCard {
    DockPanelId panelId{};
    Rect bounds{40.0f, 40.0f, 320.0f, 240.0f}; ///< Bounds in logical dp relative to `DockArea`
    keel::u32 zOrder{0};                       ///< Higher values render & hit-test above lower values
    bool minimized{false};                     ///< True when collapsed to its title bar
    DockPanelId lastDockTarget{};              ///< Sibling panel remembered for one-click redock
    DockSide lastDockSide{DockSide::Center};   ///< Dock relation relative to `lastDockTarget`
    keel::f32 lastDockRatio{0.5f};             ///< Split ratio remembered if redocking via split
};

/// Declarative, serializable model of a binary docking split tree, tab groups, and floating cards.
/// Owned by the application (or persisted in `Context`'s `StateStore` via the stateless `DockArea(ui, opts)` overload).
class DockLayout {
public:
    DockLayout() = default;
    ~DockLayout() = default;
    DockLayout(DockLayout&&) noexcept = default;
    DockLayout& operator=(DockLayout&&) noexcept = default;
    DockLayout(const DockLayout&) = delete;
    DockLayout& operator=(const DockLayout&) = delete;

    /// Creates a deep copy of this layout (nodes, floating cards, and closed panel history).
    [[nodiscard]] DockLayout Clone() const;

    /// Resets the entire layout to empty (clears tree, floating cards, and closed history).
    void Clear() noexcept;

    /// Returns true if neither docked panels nor floating cards are present.
    [[nodiscard]] bool IsEmpty() const noexcept;

    /// Returns true if `id` is present anywhere in the layout (docked or floating).
    [[nodiscard]] bool HasPanel(keel::StringRef id) const noexcept;

    /// Returns true if `id` is currently docked inside the split tree.
    [[nodiscard]] bool HasDockedPanel(keel::StringRef id) const noexcept;

    /// Returns true if `id` is currently open as a floating card.
    [[nodiscard]] bool IsPanelFloating(keel::StringRef id) const noexcept;

    /// Returns true if `id` was explicitly closed via `ClosePanel()` (prevents auto-dock resurrection).
    [[nodiscard]] bool IsPanelClosed(keel::StringRef id) const noexcept;

    /// Returns true if `id` is the active tab of a non-collapsed docked group, an open non-minimized
    /// floating card, or the currently expanded overlay panel.
    [[nodiscard]] bool IsPanelActive(keel::StringRef id) const noexcept;

    /// Docks (or moves) `id` relative to `targetPanelId` (or the root when `targetPanelId` is empty).
    /// Also removes `id` from `closedPanels` and any previous docked/floating location.
    bool DockPanel(
        keel::StringRef id,
        DockSide side = DockSide::Center,
        keel::StringRef targetPanelId = {},
        keel::f32 ratio = 0.5f
    );

    /// Associates panel `panelId` with typed docking `group` (empty clears group association).
    /// Also updates its hosting `Tabs` node's group when the node is ungrouped or single-panel.
    void SetPanelGroup(keel::StringRef panelId, keel::StringRef group);

    /// Registers a default fallback dock placement for `panelId`, used by `ReopenPanel` / `RedockPanel` /
    /// `DockArea::Panel` auto-binding when no valid close/float history exists (e.g. after `LoadLayout()`).
    /// Preserved across `LoadLayout()`; cleared by `Clear()`. Does not bump `Revision()` when unchanged.
    void SetPanelDefaultDock(
        keel::StringRef panelId,
        DockSide side,
        keel::StringRef targetPanelId = {},
        keel::f32 ratio = 0.25f,
        keel::StringRef targetGroup = {}
    );

    /// Returns the registered docking group for `panelId` (or empty if ungrouped).
    [[nodiscard]] keel::StringRef PanelGroup(keel::StringRef panelId) const noexcept;

    /// Returns the most recently active docked `Tabs` node belonging to `group`, or `kDockInvalidNode`.
    [[nodiscard]] keel::u32 FindActiveGroupNode(keel::StringRef group) const noexcept;

    /// Docks `id` as a tab inside the active pane of `group`, or uses `(fallbackSide, fallbackTarget, fallbackRatio)`
    /// if no pane for `group` currently exists in the tree.
    bool DockPanelInGroup(
        keel::StringRef id,
        keel::StringRef group,
        DockSide fallbackSide = DockSide::Center,
        keel::StringRef fallbackTarget = {},
        keel::f32 fallbackRatio = 0.5f
    );

    /// Docks (or moves) `id` onto an outer edge of the entire root tree (`Left`, `Right`, `Top`, `Bottom`, or `Center`).
    bool DockPanelToRoot(keel::StringRef id, DockSide side, keel::f32 ratio = 0.25f);

    /// Docks (or moves) `id` relative to an explicit tab-group node index (`targetNodeIdx`).
    /// When `side == DockSide::Center`, optional `insertIndex` controls exact insertion position within the tab strip.
    bool MovePanelToNode(
        keel::StringRef id,
        keel::u32 targetNodeIdx,
        DockSide side = DockSide::Center,
        keel::f32 ratio = 0.5f,
        keel::usize insertIndex = keel::kInvalidIndex
    );

    /// Reorders a tab within a single tab-group node (`tabNodeIdx`).
    bool ReorderTab(keel::u32 tabNodeIdx, keel::usize fromIndex, keel::usize toIndex);

    /// Removes `id` from the docked tree or floating cards and collapses any orphaned split ancestors.
    bool RemovePanel(keel::StringRef id);

    /// Alias for `RemovePanel(id)`.
    bool UndockPanel(keel::StringRef id) { return RemovePanel(id); }

    /// Removes `id` from the layout and records it as closed so immediate-mode auto-binding will not re-add it.
    bool ClosePanel(keel::StringRef id);

    /// Reopens a previously closed panel into its remembered target (or the first tab group / root).
    bool ReopenPanel(keel::StringRef id);

    /// Detaches `id` into an in-window floating card at `localBounds` (remembering its prior dock target for redock).
    bool FloatPanel(keel::StringRef id, Rect localBounds);

    /// Returns floating card `id` back into the docked tree using its remembered target (or first tab group / root).
    bool RedockPanel(keel::StringRef id);

    /// Activates `id` in its tab group (or brings it to front if floating). Uncollapses the hosting group if collapsed.
    bool SetActivePanel(keel::StringRef id);

    /// Returns the most recently activated panel across the layout (or empty if none).
    [[nodiscard]] keel::StringRef ActivePanelId() const noexcept;

    /// Returns the most recently activated panel belonging to typed docking `group`
    /// (falling back to the active tab of the first docked pane in `group`, or empty if none).
    [[nodiscard]] keel::StringRef ActivePanelInGroup(keel::StringRef group) const noexcept;

    /// Queries or updates collapsed compact-rail state for any docked `Tabs` or `Split` node (or the panel `id`).
    /// Collapsing a `Split` preserves the internal accordion `collapsed` state of its descendants.
    /// Invariant: at least one docked `Tabs` group remains expanded in a non-empty docked tree.
    [[nodiscard]] bool IsNodeCollapsed(keel::u32 nodeIdx) const noexcept;
    [[nodiscard]] bool IsSubtreeCollapsed(keel::u32 nodeIdx) const noexcept;
    [[nodiscard]] bool CanCollapseNode(keel::u32 nodeIdx) const noexcept;
    bool SetNodeCollapsed(keel::u32 nodeIdx, bool collapsed) noexcept;
    bool ToggleNodeCollapsed(keel::u32 nodeIdx) noexcept;
    [[nodiscard]] bool IsPanelCollapsed(keel::StringRef id) const noexcept;
    bool SetPanelCollapsed(keel::StringRef id, bool collapsed) noexcept;
    bool ExpandAllCollapsed() noexcept;

    /// Returns the lowest common ancestor node index of `nodeA` and `nodeB`, or `kDockInvalidNode`.
    [[nodiscard]] keel::u32 FindCommonAncestor(keel::u32 nodeA, keel::u32 nodeB) const noexcept;

    /// Returns the lowest common ancestor covering all docked `Tabs` leaves belonging to `group`
    /// (or the sole leaf when unsplit), or `kDockInvalidNode` if no pane for `group` is docked.
    [[nodiscard]] keel::u32 FindGroupSubtree(keel::StringRef group) const noexcept;

    /// Spatial edge-region queries relative to a central anchor (`centerGroup`, falling back to
    /// `fallbackCenterPanel` if no tabs of `centerGroup` are docked).
    /// Covers all docked subtrees positioned on `edge` (`Left`, `Right`, `Top`, `Bottom`) of the anchor,
    /// regardless of which specific panels were dragged there.
    [[nodiscard]] bool HasEdgeRegion(
        DockSide edge,
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel = {}
    ) const noexcept;
    [[nodiscard]] bool IsEdgeRegionOpen(
        DockSide edge,
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel = {}
    ) const noexcept;
    [[nodiscard]] bool IsPanelInEdgeRegion(
        keel::StringRef panelId,
        DockSide edge,
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel = {}
    ) const noexcept;
    bool SetEdgeRegionCollapsed(
        DockSide edge,
        bool collapsed,
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel = {}
    ) noexcept;
    bool ToggleEdgeRegion(
        DockSide edge,
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel = {}
    ) noexcept;

    /// Transient empty drop slots on an outer or anchor edge (`Left`, `Right`, `Top`, `Bottom`).
    /// Never serialized by `SaveLayout()`; dropping or docking a panel onto `edge` replaces the slot in place.
    [[nodiscard]] keel::u32 FindEmptyEdgeSlot(DockSide edge) const noexcept;
    [[nodiscard]] bool HasEmptyEdgeSlot(DockSide edge) const noexcept {
        return FindEmptyEdgeSlot(edge) != kDockInvalidNode;
    }
    bool OpenEmptyEdgeSlot(
        DockSide edge,
        keel::f32 ratio = 0.22f,
        keel::StringRef centerGroup = {}
    );
    bool CloseEmptyEdgeSlot(DockSide edge);
    bool CloseAllEmptyEdgeSlots();
    /// Closes any open empty edge slot whose edge now holds 1+ real docked panels.
    bool PruneOccupiedEmptyEdgeSlots(
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel = {}
    );

    /// Returns total docked panel count inside subtree `nodeIdx`.
    [[nodiscard]] keel::usize SubtreePanelCount(keel::u32 nodeIdx) const noexcept;

    /// Raises floating card `id` above all other floating cards.
    bool BringFloatToFront(keel::StringRef id);

    /// Expands `id` into a focus modal overlay above the viewport (optionally immediately in fullscreen).
    /// Orthogonal to the dock tree and floating cards: restoring returns the panel to its exact prior location.
    bool ExpandPanel(keel::StringRef id, bool fullscreen = false);

    /// Toggles or sets fullscreen (100% viewport) mode for the currently expanded panel.
    bool SetExpandedFullscreen(bool fullscreen) noexcept;
    bool ToggleExpandedFullscreen() noexcept { return SetExpandedFullscreen(!m_expandedFullscreen); }

    /// Restores the currently expanded panel back to its docked or floating position.
    bool RestoreExpanded() noexcept;

    /// Queries for the currently expanded panel overlay state.
    [[nodiscard]] keel::StringRef ExpandedPanelId() const noexcept { return m_expandedPanelId.as_ref(); }
    [[nodiscard]] bool HasExpandedPanel() const noexcept { return !m_expandedPanelId.empty(); }
    [[nodiscard]] bool IsPanelExpanded(keel::StringRef id) const noexcept {
        return !id.empty() && m_expandedPanelId.as_ref() == id;
    }
    [[nodiscard]] bool IsExpandedFullscreen() const noexcept {
        return !m_expandedPanelId.empty() && m_expandedFullscreen;
    }

    /// Sets the split ratio of node `nodeIdx` (clamped to [0.05..0.95]).
    bool SetSplitRatio(keel::u32 nodeIdx, keel::f32 ratio) noexcept;

    /// Returns the index of the `Tabs` node hosting docked panel `id`, or `kDockInvalidNode`.
    [[nodiscard]] keel::u32 FindPanelNode(keel::StringRef id) const noexcept;

    /// Returns the first `Tabs` leaf node in the tree, or `kDockInvalidNode` if empty.
    [[nodiscard]] keel::u32 FindFirstTabNode() const noexcept;

    /// Finds a floating card by panel ID, or nullptr if not floating.
    [[nodiscard]] DockFloatCard* FindFloatCard(keel::StringRef id) noexcept;
    [[nodiscard]] const DockFloatCard* FindFloatCard(keel::StringRef id) const noexcept;

    /// Returns read-only access to the node pool, root index, floating cards, and closed IDs.
    [[nodiscard]] keel::ArrayRef<DockNode> Nodes() const noexcept { return m_nodes; }
    [[nodiscard]] keel::u32 RootIndex() const noexcept { return m_rootIndex; }
    [[nodiscard]] keel::ArrayRef<DockFloatCard> FloatingCards() const noexcept { return m_floating; }
    [[nodiscard]] keel::Array<DockFloatCard>& MutableFloatingCards() noexcept { return m_floating; }
    [[nodiscard]] keel::ArrayRef<DockPanelId> ClosedPanels() const noexcept { return m_closedPanels; }
    [[nodiscard]] keel::u64 Revision() const noexcept { return m_revision; }
    /// Monotonically incremented only on serializable layout mutations (excludes transient empty edge slots
    /// and expanded-overlay toggles), suitable for session-persistence dirty checks.
    [[nodiscard]] keel::u64 PersistentRevision() const noexcept { return m_persistentRevision; }

    /// Serializes the layout to a compact, human-readable text format:
    /// - Dock tree only: `H(0.22,VC(0.5,T(0;files),T(0;ws)),V(0.72,T(0;editor),TC(0;log)))` (`TC`/`HC`/`VC` = collapsed rail)
    /// - With floating cards: `D2(H(...);F(inspector,420,80,320,260))`
    [[nodiscard]] keel::String SaveLayout() const;

    /// Strictly parses and validates a serialized layout string.
    /// Leaves the existing layout completely untouched and returns `false` on any syntax/validation error.
    bool LoadLayout(keel::StringRef serialized);

    /// Returns true if `id` is non-empty, fits `DockPanelId`, and contains no format control characters.
    [[nodiscard]] static bool IsValidPanelId(keel::StringRef id) noexcept;

private:
    struct ClosedPanelRecord {
        DockPanelId panelId{};
        DockPanelId lastDockTarget{};
        DockSide lastDockSide{DockSide::Center};
        keel::f32 lastDockRatio{0.5f};
    };

    struct PanelGroupRecord {
        DockPanelId panelId{};
        DockGroupId group{};
    };

    struct PanelDefaultDockRecord {
        DockPanelId panelId{};
        DockSide side{DockSide::Center};
        DockPanelId targetPanelId{};
        DockGroupId targetGroup{};
        keel::f32 ratio{0.25f};
    };

    struct GroupActiveRecord {
        DockGroupId group{};
        DockPanelId activePanelId{};
    };

    [[nodiscard]] const PanelDefaultDockRecord* FindPanelDefaultDock(keel::StringRef id) const noexcept;
    bool DockWithHintOrDefault(
        keel::StringRef id,
        bool hasHint,
        keel::StringRef hintTarget,
        DockSide hintSide,
        keel::f32 hintRatio
    );
    bool RecordGroupActivity(keel::StringRef panelId);
    void RefreshActiveRecordsAfterRemoval(
        keel::StringRef removedId,
        keel::StringRef priorGroup,
        keel::StringRef preferredPanelId = {}
    ) noexcept;
    void CaptureRestoreHint(
        keel::StringRef id,
        DockPanelId& outTarget,
        DockSide& outSide,
        keel::f32& outRatio
    ) const noexcept;
    bool RemoveFromDockedTree(keel::StringRef id);
    bool RemoveLeafNode(keel::u32 leafIdx);
    bool RemoveFromFloating(keel::StringRef id);
    void EraseClosedRecord(keel::StringRef id);
    keel::u32 FindParentSplit(keel::u32 childIdx) const noexcept;
    [[nodiscard]] keel::u32 ResolveEdgeAnchor(
        keel::StringRef centerGroup,
        keel::StringRef fallbackCenterPanel
    ) const noexcept;
    void CollectEdgeRegionNodes(
        DockSide edge,
        keel::u32 anchorIdx,
        keel::SmallArray<keel::u32, 16>& outNodes
    ) const noexcept;
    bool UncollapsePathToRoot(keel::u32 nodeIdx) noexcept;
    void EnsureAtLeastOneExpanded() noexcept;
    void CompactNodes();
    void BumpRevision(bool persistent = true) noexcept {
        ++m_revision;
        if (persistent) {
            ++m_persistentRevision;
        }
    }
    keel::u32 NextZOrder() const noexcept;

    keel::Array<DockNode> m_nodes;
    keel::u32 m_rootIndex{kDockInvalidNode};
    keel::Array<DockFloatCard> m_floating;
    keel::Array<DockPanelId> m_closedPanels;
    keel::Array<ClosedPanelRecord> m_closedHistory;
    keel::Array<PanelGroupRecord> m_panelGroups;
    keel::Array<PanelDefaultDockRecord> m_panelDefaults;
    keel::SmallArray<GroupActiveRecord, 8> m_groupActivePanels;
    DockPanelId m_lastActivePanelId{};
    DockPanelId m_expandedPanelId{};
    bool m_expandedFullscreen{false};
    keel::u64 m_revision{1};
    keel::u64 m_persistentRevision{1};
};

/// Per-panel presentation & behavior options passed to `dock.Panel(id, opts)`.
struct DockPanelOptions {
    UiText title{};
    Icon icon{};
    UiText badge{};
    keel::StringRef group{};                            ///< Typed docking group (empty = unrestricted / singleton tool)
    DockDragFlags dragFlags{DockDragFlags::Freeform};   ///< Allowed drag/drop/split/float capabilities
    DockSide defaultSide{DockSide::Center};             ///< Fallback dock side if panel has no layout node or restore history
    keel::StringRef defaultTarget{};                    ///< Optional fallback target panel (empty = root edge for non-Center sides)
    keel::StringRef defaultTargetGroup{};               ///< Optional fallback target group (e.g. `"scripts"`) when `defaultTarget` is empty/absent
    keel::f32 defaultRatio{0.25f};                      ///< Fallback split ratio when docking via `defaultSide`
    bool closable{false};
    bool deferClose{false};                             ///< When true, close 'x' / middle-click emits `Closed()` without mutating `DockLayout` (e.g. for unsaved-changes confirmation)
    bool expandable{true};
    bool deferExpand{false};                            ///< When true, expand '[□]' / tab double-click emits `ExpandRequested()` without mutating `DockLayout` (e.g. to open a dedicated viewer)
    UiText expandTooltip{};                             ///< Optional custom tooltip for the '[□]' expand button (defaults to "Expand panel (double-click tab)")
    bool collapsible{true};                           ///< Allow collapsing this panel's dock group into a compact rail when `DockAreaOptions::collapsible` is true
    keel::Optional<keel::f32> gap{0.0f};
    keel::Optional<Padding> padding{Padding::All(0.0f)};
    bool scrollable{false};
    bool clipChildren{true};
    UiText tooltip{};
    bool disabled{false};
};

/// Configuration options for `guikit::DockArea`.
struct DockAreaOptions {
    keel::f32 sashSize{6.0f};          ///< Thickness of split resize sashes in logical dp
    keel::f32 minPaneSize{96.0f};      ///< Minimum width/height of any docked tab group in logical dp
    bool resizable{true};              ///< Allow dragging split sashes to resize panes
    bool reorderable{true};            ///< Allow dragging tabs within a tab group to reorder
    bool dockable{true};               ///< Allow dragging tabs between groups and splitting panes/edges
    bool tearable{true};               ///< Allow detaching a panel into an in-window floating card
    bool collapsible{false};           ///< Allow collapsing edge/tool dock groups into compact sidebar-style tab rails
    keel::f32 collapsedRailSize{34.0f};///< Thickness of collapsed dock rail in logical dp (width for vertical rails, height for horizontal rails)
    bool expandable{true};             ///< Allow double-clicking a tab or clicking Expand to open in modal/fullscreen
    bool expandCloseOnBackdrop{true};  ///< Clicking the dimmed backdrop outside the expanded modal restores the panel
    bool expandCloseOnEscape{true};    ///< Pressing Escape while a panel is expanded restores the panel to dock
    keel::f32 expandBackdropOpacity{0.58f}; ///< Dimmed backdrop alpha behind the expanded modal (0.0..0.95)
    bool showTabBarForSingle{true};    ///< Render the tab bar even when a group has only one panel
    bool animateLayout{true};          ///< Smoothly interpolate pane rects on structural layout changes
    bool pruneUnregisteredPanels{true};///< Automatically remove docked/floating panel IDs from `DockLayout` when no matching `dock.Panel(id, ...)` call occurs during the frame
    TabBarStyle tabStyle{TabBarStyle::Underline};
    UiSize size{UiSize::Md};
    AxisSize width{SizeMode::Stretch};
    AxisSize height{SizeMode::Stretch};
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};
    StateColor background{};
    Border border{};
    bool disabled{false};
};

/// RAII scope returned by `dock.Panel(id, opts)`.
/// Evaluates to `true` (`operator bool()`) only when the panel is currently visible (active tab or open floating card),
/// skipping child widget execution for hidden/inactive tabs.
class [[nodiscard]] DockPanelScope : public ContainerScope {
public:
    DockPanelScope() noexcept : ContainerScope(nullptr, nullptr) {}

    DockPanelScope(
        Context* ctx,
        detail::Node* node,
        bool hasIdScope,
        bool active,
        bool floating,
        bool closed,
        Rect bounds,
        detail::Node* outerContainer = nullptr,
        detail::Node* modalContainer = nullptr,
        bool expanded = false,
        Response tabResponse = {},
        bool expandRequested = false,
        DockLayout* layout = nullptr,
        DockPanelId panelId = {},
        Id focusOwnerId = Id::Null(),
        Id focusBefore = Id::Null(),
        bool hasFocusOwner = false,
        bool focusChangedAtOpen = false,
        bool suppressFocusSync = false
    ) noexcept
        : ContainerScope(ctx, node)
        , m_outerContainer(outerContainer)
        , m_modalContainer(modalContainer)
        , m_layout(layout)
        , m_panelId(panelId)
        , m_focusOwnerId(focusOwnerId)
        , m_focusBefore(focusBefore)
        , m_hasFocusOwner(hasFocusOwner)
        , m_focusChangedAtOpen(focusChangedAtOpen)
        , m_suppressFocusSync(suppressFocusSync)
        , m_hasIdScope(hasIdScope)
        , m_active(active)
        , m_floating(floating)
        , m_expanded(expanded)
        , m_expandRequested(expandRequested)
        , m_closed(closed)
        , m_bounds(bounds)
        , m_tabResponse(tabResponse) {}

    ~DockPanelScope() noexcept {
        ClosePanel();
    }

    DockPanelScope(const DockPanelScope&) = delete;
    DockPanelScope& operator=(const DockPanelScope&) = delete;

    DockPanelScope(DockPanelScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , m_outerContainer(other.m_outerContainer)
        , m_modalContainer(other.m_modalContainer)
        , m_layout(other.m_layout)
        , m_panelId(other.m_panelId)
        , m_focusOwnerId(other.m_focusOwnerId)
        , m_focusBefore(other.m_focusBefore)
        , m_hasFocusOwner(other.m_hasFocusOwner)
        , m_focusChangedAtOpen(other.m_focusChangedAtOpen)
        , m_suppressFocusSync(other.m_suppressFocusSync)
        , m_hasIdScope(other.m_hasIdScope)
        , m_active(other.m_active)
        , m_floating(other.m_floating)
        , m_expanded(other.m_expanded)
        , m_expandRequested(other.m_expandRequested)
        , m_closed(other.m_closed)
        , m_bounds(other.m_bounds)
        , m_tabResponse(other.m_tabResponse) {
        other.m_outerContainer = nullptr;
        other.m_modalContainer = nullptr;
        other.m_layout = nullptr;
        other.m_panelId.clear();
        other.m_focusOwnerId = Id::Null();
        other.m_focusBefore = Id::Null();
        other.m_hasFocusOwner = false;
        other.m_focusChangedAtOpen = false;
        other.m_suppressFocusSync = false;
        other.m_hasIdScope = false;
        other.m_active = false;
        other.m_floating = false;
        other.m_expanded = false;
        other.m_expandRequested = false;
        other.m_closed = false;
        other.m_tabResponse = {};
    }

    DockPanelScope& operator=(DockPanelScope&& other) noexcept {
        if (this != &other) {
            ClosePanel();
            ContainerScope::operator=(keel::move(other));
            m_outerContainer = other.m_outerContainer;
            m_modalContainer = other.m_modalContainer;
            m_layout = other.m_layout;
            m_panelId = other.m_panelId;
            m_focusOwnerId = other.m_focusOwnerId;
            m_focusBefore = other.m_focusBefore;
            m_hasFocusOwner = other.m_hasFocusOwner;
            m_focusChangedAtOpen = other.m_focusChangedAtOpen;
            m_suppressFocusSync = other.m_suppressFocusSync;
            m_hasIdScope = other.m_hasIdScope;
            m_active = other.m_active;
            m_floating = other.m_floating;
            m_expanded = other.m_expanded;
            m_expandRequested = other.m_expandRequested;
            m_closed = other.m_closed;
            m_bounds = other.m_bounds;
            m_tabResponse = other.m_tabResponse;
            other.m_outerContainer = nullptr;
            other.m_modalContainer = nullptr;
            other.m_layout = nullptr;
            other.m_panelId.clear();
            other.m_focusOwnerId = Id::Null();
            other.m_focusBefore = Id::Null();
            other.m_hasFocusOwner = false;
            other.m_focusChangedAtOpen = false;
            other.m_suppressFocusSync = false;
            other.m_hasIdScope = false;
            other.m_active = false;
            other.m_floating = false;
            other.m_expanded = false;
            other.m_expandRequested = false;
            other.m_closed = false;
            other.m_tabResponse = {};
        }
        return *this;
    }

    /// Evaluates to true only when this panel is visible and its body should be emitted.
    [[nodiscard]] explicit constexpr operator bool() const noexcept {
        return m_node != nullptr && m_active && !m_closed;
    }

    [[nodiscard]] constexpr bool IsActive() const noexcept { return m_active; }
    [[nodiscard]] constexpr bool IsFloating() const noexcept { return m_floating; }
    [[nodiscard]] constexpr bool IsExpanded() const noexcept { return m_expanded; }
    [[nodiscard]] constexpr bool ExpandRequested() const noexcept { return m_expandRequested; }
    [[nodiscard]] constexpr bool IsClosed() const noexcept { return m_closed; }
    [[nodiscard]] constexpr bool Closed() const noexcept { return m_closed; }
    [[nodiscard]] constexpr Rect Bounds() const noexcept { return m_bounds; }
    /// Interaction response for this panel's tab header (or floating card title bar),
    /// populated even when the panel is an inactive tab (`ContextMenuOnRightClick(ui, p.TabResponse())`).
    [[nodiscard]] constexpr const Response& TabResponse() const noexcept { return m_tabResponse; }

private:
    void ClosePanel() noexcept {
        Context* savedCtx = m_ctx;
        detail::Node* outer = m_outerContainer;
        detail::Node* modal = m_modalContainer;
        DockLayout* layout = m_layout;
        const DockPanelId panelId = m_panelId;
        const Id focusOwnerId = m_focusOwnerId;
        const Id focusBefore = m_focusBefore;
        const bool hasFocusOwner = m_hasFocusOwner;
        const bool focusChangedAtOpen = m_focusChangedAtOpen;
        const bool suppressFocusSync = m_suppressFocusSync;
        const bool popId = m_hasIdScope;
        m_outerContainer = nullptr;
        m_modalContainer = nullptr;
        m_layout = nullptr;
        m_panelId.clear();
        m_focusOwnerId = Id::Null();
        m_focusBefore = Id::Null();
        m_hasFocusOwner = false;
        m_focusChangedAtOpen = false;
        m_suppressFocusSync = false;
        m_hasIdScope = false;
        ContainerScope::Close();
        if (outer != nullptr && savedCtx != nullptr) {
            savedCtx->PopContainer(outer);
        }
        if (modal != nullptr && savedCtx != nullptr) {
            const Id modalId = modal->id;
            savedCtx->PopContainer(modal);
            savedCtx->EndModalScope(true, modalId);
        }
        if (hasFocusOwner && savedCtx != nullptr) {
            if (!suppressFocusSync && layout != nullptr && !panelId.empty()) {
                const Id focusAfter = savedCtx->GetFocusedId();
                const bool focusMoved = (focusAfter != focusBefore) || focusChangedAtOpen;
                if (focusMoved && focusAfter.IsValid() && savedCtx->IsFocusWithin(focusOwnerId)) {
                    const keel::StringRef grp = layout->PanelGroup(panelId.as_ref());
                    const bool needActivate =
                        (layout->ActivePanelId() != panelId.as_ref()) ||
                        (!grp.empty() && layout->ActivePanelInGroup(grp) != panelId.as_ref());
                    if (needActivate) {
                        keel::discard(layout->SetActivePanel(panelId.as_ref()));
                        savedCtx->RequestRepaint(2);
                    }
                }
            }
            savedCtx->PopFocusOwner();
        }
        if (popId && savedCtx != nullptr) {
            savedCtx->PopId();
        }
    }

    detail::Node* m_outerContainer{nullptr};
    detail::Node* m_modalContainer{nullptr};
    DockLayout* m_layout{nullptr};
    DockPanelId m_panelId{};
    Id m_focusOwnerId{};
    Id m_focusBefore{};
    bool m_hasFocusOwner{false};
    bool m_focusChangedAtOpen{false};
    bool m_suppressFocusSync{false};
    bool m_hasIdScope{false};
    bool m_active{false};
    bool m_floating{false};
    bool m_expanded{false};
    bool m_expandRequested{false};
    bool m_closed{false};
    Rect m_bounds{};
    Response m_tabResponse{};
};

/// RAII scope returned by `guikit::DockArea(ui, layout, opts)`.
class [[nodiscard]] DockAreaScope : public ContainerScope {
public:
    Response response{};

    DockAreaScope() noexcept : ContainerScope(nullptr, nullptr) {}

    DockAreaScope(
        Context* ctx,
        detail::Node* node,
        Response res,
        DockLayout* layout,
        bool layoutChanged,
        keel::StringRef closedPanelId,
        keel::StringRef activePanelId,
        keel::StringRef expandRequestedPanelId = {},
        keel::u64 openRevision = 0u
    ) noexcept
        : ContainerScope(ctx, node)
        , response(res)
        , m_layout(layout)
        , m_layoutChanged(layoutChanged)
        , m_closedPanelId(closedPanelId)
        , m_activePanelId(activePanelId)
        , m_expandRequestedPanelId(expandRequestedPanelId)
        , m_openRevision(openRevision) {}

    ~DockAreaScope() noexcept;

    DockAreaScope(DockAreaScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , response(other.response)
        , m_layout(other.m_layout)
        , m_layoutChanged(other.m_layoutChanged)
        , m_closedPanelId(other.m_closedPanelId)
        , m_activePanelId(other.m_activePanelId)
        , m_expandRequestedPanelId(other.m_expandRequestedPanelId)
        , m_openRevision(other.m_openRevision) {
        other.m_layout = nullptr;
        other.m_layoutChanged = false;
        other.m_openRevision = 0u;
    }

    DockAreaScope& operator=(DockAreaScope&& other) noexcept {
        if (this != &other) {
            Finalize();
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            m_layout = other.m_layout;
            m_layoutChanged = other.m_layoutChanged;
            m_closedPanelId = other.m_closedPanelId;
            m_activePanelId = other.m_activePanelId;
            m_expandRequestedPanelId = other.m_expandRequestedPanelId;
            m_openRevision = other.m_openRevision;
            other.m_layout = nullptr;
            other.m_layoutChanged = false;
            other.m_openRevision = 0u;
        }
        return *this;
    }

    /// Registers a dockable panel and opens its scoped content container if currently visible.
    /// Wraps panel content in `ui.IdScope(panelId)` so widget state survives moves across groups & floating cards.
    [[nodiscard]] DockPanelScope Panel(
        keel::StringRef panelId,
        const DockPanelOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Registers a dockable panel synchronized with an external `open` boolean.
    /// Clicking Close (`X`) sets `open = false`; setting `open = true` reopens the panel automatically.
    [[nodiscard]] DockPanelScope Panel(
        keel::StringRef panelId,
        bool& open,
        const DockPanelOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    [[nodiscard]] constexpr bool LayoutChanged() const noexcept { return m_layoutChanged; }
    [[nodiscard]] constexpr keel::StringRef ClosedPanelId() const noexcept { return m_closedPanelId; }
    [[nodiscard]] constexpr keel::StringRef ActivePanelId() const noexcept { return m_activePanelId; }
    [[nodiscard]] constexpr keel::StringRef ExpandRequestedPanelId() const noexcept { return m_expandRequestedPanelId; }
    [[nodiscard]] DockLayout* Layout() const noexcept { return m_layout; }
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

private:
    void Finalize() noexcept;

    DockLayout* m_layout{nullptr};
    bool m_layoutChanged{false};
    keel::StringRef m_closedPanelId{};
    keel::StringRef m_activePanelId{};
    keel::StringRef m_expandRequestedPanelId{};
    keel::u64 m_openRevision{0u};
};

namespace detail {

class DockArea {
public:
    [[nodiscard]] static DockAreaScope Open(
        Context& ctx,
        DockLayout& layout,
        const DockAreaOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    [[nodiscard]] static DockAreaScope Open(
        Context& ctx,
        const DockAreaOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    [[nodiscard]] static DockPanelScope OpenPanel(
        Context& ctx,
        Node* dockNode,
        DockLayout* layout,
        keel::StringRef panelId,
        bool* externalOpen,
        const DockPanelOptions& opts,
        keel::CallSite loc
    );
};

} // namespace detail

/// Opens an interactive docking workspace bound to an application-owned `DockLayout`.
[[nodiscard]] inline DockAreaScope DockArea(
    Context& ui,
    DockLayout& layout,
    const DockAreaOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::DockArea::Open(ui, layout, opts, loc);
}

/// Opens an interactive docking workspace whose `DockLayout` is managed automatically in `Context`'s `StateStore`.
[[nodiscard]] inline DockAreaScope DockArea(
    Context& ui,
    const DockAreaOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::DockArea::Open(ui, opts, loc);
}

} // namespace guikit
