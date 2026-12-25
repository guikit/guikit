#pragma once

#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/font_style.hpp"
#include "guikit/graphics/pixel_ref.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/arena.h"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {

class Context;
class SceneScope;

/// Visual background pattern for a 2D Scene viewport.
enum class SceneBackground : keel::u8 {
    Solid = 0,      ///< Solid theme background / surface fill
    Checkerboard,   ///< Transparency checkerboard (for PNG/SVG asset inspection)
    GridDots,       ///< World-space adaptive dot matrix (for schematics and node graphs)
    GridLines       ///< World-space adaptive coordinate grid lines (for CAD, maps, and plots)
};

/// Configuration options for an interactive world-space item inside a Scene.
struct SceneItemOptions {
    keel::StringRef id{};                       ///< Unique item identifier within the scene (e.g. "R100", "TR101")
    keel::StringRef title{};                    ///< Display value or part number (e.g. "220K", "BC 154")
    keel::StringRef category{};                 ///< Component category/type (e.g. "Resistor", "PNP Transistor")
    keel::Optional<Rect> hitRect{keel::kNullOpt}; ///< Explicit world-space hit box (auto-computed from geometry if nullopt)
    bool selectable{true};                      ///< Whether this item participates in hit-testing and selection
    bool showSelectionFrame{true};              ///< Whether to draw automatic CAD hover/selection box around worldBounds
    bool draggable{false};                      ///< Pressing the item drags it (SceneItemScope::GetDrag) instead of panning the scene; hit-tested even when SceneOptions::selectableItems is false
    UiText tooltip{};                           ///< Floating tooltip while the item is hovered (not while dragging)
};

/// Resolved metadata, interaction flags, and world-space bounding box of a recorded SceneItem.
struct SceneItemInfo {
    keel::u64 key{0};                ///< Deterministic 64-bit item key
    keel::StringRef id{};           ///< Frame-arena allocated identifier
    keel::StringRef title{};        ///< Frame-arena allocated title/value
    keel::StringRef category{};     ///< Frame-arena allocated category
    Rect worldBounds{};             ///< World-space bounding box of the item's geometry
    keel::i32 firstCmdIndex{0};       ///< First draw command index belonging to this item
    bool hasExplicitBounds{false};  ///< True if hitRect was explicitly provided
    bool selectable{true};
    bool showSelectionFrame{true};
    bool draggable{false};
    UiText tooltip{};               ///< Frame-arena allocated tooltip
    bool hovered{false};
    bool selected{false};
    bool clicked{false};
};

/// Pointer drag of a draggable SceneItem. The scene reports where the pointer is; the caller owns the
/// dragged value: remember it on `started`, apply `Delta()` while `active`, restore it on `canceled`.
struct SceneItemDrag {
    bool started{false};    ///< Pointer pressed on the item this frame (drag begins; `active` is also set)
    bool active{false};     ///< Pointer held: the item follows it
    bool ended{false};      ///< Pointer released this frame: commit
    bool canceled{false};   ///< Escape pressed while dragging: restore the value saved on `started`
    Vec2 startWorld{};      ///< Pointer world position at press
    Vec2 currentWorld{};    ///< Pointer world position now (last one on ended / canceled)

    [[nodiscard]] Vec2 Delta() const noexcept { return currentWorld - startWorld; }
};

/// Persistent camera and interaction state for a 2D Scene viewport.
struct SceneState {
    Vec2 pan{0.0f, 0.0f};       ///< Offset of world origin (0,0) relative to viewport top-left in screen pixels
    keel::f32 zoom{1.0f};           ///< Active camera zoom factor
    bool initialized{false};    ///< True once initial fit/framing has been computed
    bool pointerDown{false};    ///< True while left mouse button is held after pressing inside viewport
    bool panning{false};        ///< True while dragging the canvas with mouse
    Vec2 panStartMouse{0.0f, 0.0f};
    Vec2 panStartOffset{0.0f, 0.0f};
    bool draggingScrollX{false};
    bool draggingScrollY{false};
    keel::f32 dragStartScrollX{0.0f};
    keel::f32 dragStartScrollY{0.0f};
    Vec2 dragStartScrollMouse{0.0f, 0.0f};
    keel::u8 hoveredHudBtn{0};   ///< 1 = '-', 2 = 'Fit', 3 = '100%', 4 = '+'

    // Interactive SceneItem selection & marquee state
    keel::u64 hoveredItemKey{0};
    keel::u64 clickedItemKey{0};
    bool backgroundClicked{false};       ///< One-frame: left click released on empty background without panning
    keel::Array<keel::u64> selectedItemKeys{};
    keel::u64 hoveredDraggableKey{0};    ///< hoveredItemKey when that item is draggable (press starts a drag)
    keel::u64 draggedItemKey{0};         ///< Item being dragged (0 = none)
    keel::u64 dragStartedKey{0};         ///< One-frame: drag started on this item
    keel::u64 dragEndedKey{0};           ///< One-frame: drag of this item ended (released or canceled)
    keel::u64 dragClickKey{0};           ///< Drag released without moving: reported as a click in Update
    bool dragCanceled{false};           ///< One-frame: the ended drag was canceled with Escape
    Vec2 dragStartWorld{0.0f, 0.0f};
    Vec2 dragCurrentWorld{0.0f, 0.0f};
    Vec2 dragStartMouse{0.0f, 0.0f};
    bool boxSelecting{false};
    Vec2 boxSelectStartWorld{0.0f, 0.0f};
    Vec2 boxSelectCurrentWorld{0.0f, 0.0f};
    keel::Optional<Vec2> pendingCenterWorld{keel::kNullOpt};
    keel::Optional<keel::f32> pendingCenterZoom{keel::kNullOpt};
    Rect lastViewport{};
    keel::Optional<Rect> lastWorldBounds{keel::kNullOpt};
    Padding lastFitPadding{};
    bool preUpdatedCamera{false};
    bool preUpdateHudConsumed{false};
    bool preUpdateScrollbarBusy{false};
    bool cameraModifiedByInput{false};

    [[nodiscard]] bool IsSelected(keel::u64 key) const noexcept {
        if (key == 0) return false;
        for (keel::u64 k : selectedItemKeys) {
            if (k == key) return true;
        }
        return false;
    }
};

/// Options for positioning, anchor-aligning, and styling world-space text labels in a Scene.
struct SceneTextOptions {
    FontStyle style{FontStyle::Regular};
    Vec2 align{0.0f, 0.0f};     ///< Anchor on text box: {0,0}=TopLeft, {0.5,0}=TopCenter, {0.5,1}=BottomCenter, {1,0.5}=MiddleRight
    Vec2 offset{0.0f, 0.0f};    ///< Screen-space offset in dp from worldPos (invariant to camera zoom)
    bool scaleWithZoom{false};  ///< false = constant readable UI font size in dp; true = scales with world zoom
    keel::f32 angleDeg{0.0f};       ///< Rotation angle in degrees
};

/// Corner placement for the Scene's floating item inspector pill (hover / selection readout).
enum class SceneInspectorPlacement : keel::u8 {
    BottomLeft = 0, ///< Bottom-left beside the Zoom HUD (default CAD schematic layout)
    TopLeft         ///< Top-left corner (avoids bottom-left overlays such as map scale bars)
};

/// Configuration options for a 2D Scene camera viewport.
struct SceneOptions {
    keel::Optional<Vec2> worldSize{keel::kNullOpt};     ///< Bounded world dimensions (0..W, 0..H), or nullopt for infinite world (OSM maps, graphs)
    keel::Optional<Rect> worldBounds{keel::kNullOpt};   ///< Arbitrary world coordinate rectangle (minX, minY, width, height) to frame in viewport
    Padding fitPadding{};                               ///< Screen-space inset padding in dp reserved around fitted worldBounds / worldSize
    ObjectFit initialFit{ObjectFit::Contain};           ///< Initial camera framing when worldSize / worldBounds is set
    SceneBackground backgroundStyle{SceneBackground::Checkerboard};
    keel::f32 gridStep{32.0f};                              ///< Base world-space step in units for GridDots / GridLines
    keel::f32 minZoom{0.1f};
    keel::f32 maxZoom{16.0f};
    keel::f32 zoomStep{1.2f};
    bool zoomable{true};                                ///< Allow mouse wheel zooming towards cursor
    bool pannable{true};                                ///< Allow mouse drag panning
    bool selectableItems{true};                         ///< Enable interactive hit-testing, click selection, and Shift+Drag marquee selection
    bool showScrollbars{true};                          ///< Render 2D (X/Y) scrollbars when worldSize overflows viewport
    bool showControls{true};                            ///< Render floating Zoom HUD (-, Fit, 100%, +)
    bool showZoomPercent{true};                         ///< Show the `100%` reset button and zoom percentage readout in the Zoom HUD
    SceneInspectorPlacement inspectorPlacement{SceneInspectorPlacement::BottomLeft}; ///< Corner anchor for the floating hover/selection inspector pill
    Vec2 inspectorOffset{0.0f, 0.0f};                   ///< Additional screen-space inset in dp for the floating inspector pill
    bool clampToWorld{true};                            ///< Clamp panning to worldSize bounds when worldSize is finite
    keel::Optional<bool> scaleStrokeWithZoom{keel::kNullOpt}; ///< Scale line/rect strokeWidth with zoom (defaults to false when worldBounds is set, true otherwise)
    UiText tooltip{};                                   ///< Floating tooltip while the scene is hovered and no item with its own tooltip is under the pointer
    bool disabled{false};
    UiSize size{UiSize::Md};                            ///< Scrollbar and HUD size
    AxisSize width{};                                   ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or fixed `dp`)
    AxisSize height{SizeMode::Stretch};                 ///< Vertical sizing policy (`Stretch`, `Fit`, or fixed `dp`)
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};    ///< Minimum fallback height when placed inside a Fit/ScrollArea container (nullopt = 220 dp)
    StateColor background{};
    Border border{.width = 1.0f, .radius = 6.0f};
};

namespace detail {
struct SceneDrawCmd;
struct ScenePayload;
} // namespace detail

/// RAII scope that groups world-space draw commands into an interactive, selectable SceneItem.
class [[nodiscard]] SceneItemScope {
public:
    SceneItemScope() noexcept = default;
    SceneItemScope(
        SceneScope* scene,
        keel::i32 itemIndex,
        keel::i32 prevItemIndex,
        bool hovered,
        bool selected,
        bool clicked,
        SceneItemDrag drag = {}
    ) noexcept;
    ~SceneItemScope() noexcept;

    SceneItemScope(const SceneItemScope&) = delete;
    SceneItemScope& operator=(const SceneItemScope&) = delete;
    SceneItemScope(SceneItemScope&& other) noexcept;
    SceneItemScope& operator=(SceneItemScope&& other) noexcept;

    [[nodiscard]] explicit operator bool() const noexcept { return true; }
    [[nodiscard]] bool IsHovered() const noexcept { return m_hovered; }
    [[nodiscard]] bool IsSelected() const noexcept { return m_selected; }
    [[nodiscard]] bool Clicked() const noexcept { return m_clicked; }
    /// True while the pointer drags this item (SceneItemOptions::draggable).
    [[nodiscard]] bool IsDragging() const noexcept { return m_drag.active; }
    /// Drag lifecycle and pointer positions for this frame (all false unless the item is draggable).
    [[nodiscard]] const SceneItemDrag& GetDrag() const noexcept { return m_drag; }
    [[nodiscard]] keel::i32 GetItemIndex() const noexcept { return m_itemIndex; }

private:
    SceneScope* m_scene{nullptr};
    keel::i32 m_itemIndex{-1};
    keel::i32 m_prevItemIndex{-1};
    bool m_hovered{false};
    bool m_selected{false};
    bool m_clicked{false};
    SceneItemDrag m_drag{};
};

/// RAII scope for a 2D Scene container providing World <-> Screen transforms and world-space drawing.
class [[nodiscard]] SceneScope : public ContainerScope {
public:
    SceneScope() noexcept : ContainerScope(nullptr, nullptr), m_ownsContainer(false) {}
    SceneScope(
        Context* ctx,
        detail::Node* node,
        detail::ScenePayload* payload,
        Rect prevViewport,
        bool ownsContainer = true
    ) noexcept;
    ~SceneScope() noexcept;
    SceneScope(SceneScope&& other) noexcept;
    SceneScope& operator=(SceneScope&& other) noexcept;

    /// Attaches a post-layout paint callback invoked during `EndFrame` once `GetViewportRect()`
    /// holds the exact current-frame `computedRect` (eliminating 1-frame resize/splitter lag).
    template <typename PaintFn>
        requires requires(PaintFn& fn, SceneScope& sc) { fn(sc); }
    void OnPaint(PaintFn&& paintFn);

    /// Declares an interactive world-space item whose bounding box is automatically computed from enclosed geometry.
    [[nodiscard]] SceneItemScope Item(const SceneItemOptions& opts);

    /// Returns all interactive items recorded in the scene during this frame.
    [[nodiscard]] keel::ArrayRef<SceneItemInfo> GetItems() const noexcept;

    /// Returns the currently hovered item (or nullptr if none).
    [[nodiscard]] const SceneItemInfo* GetHoveredItem() const noexcept;

    /// Returns the number of currently selected items.
    [[nodiscard]] keel::usize GetSelectedCount() const noexcept;

    /// Clears all selected items in the scene.
    void ClearSelection() noexcept;

    /// Selects an item by its string identifier.
    void SelectItem(keel::StringRef id, bool addToSelection = false) noexcept;

    /// Returns the current camera zoom multiplier.
    [[nodiscard]] keel::f32 GetZoom() const noexcept;

    /// Returns the effective screen-pixels-per-world-unit scale factor (zoom * themeScale).
    [[nodiscard]] keel::f32 GetWorldScale() const noexcept;

    /// Sets the camera zoom multiplier (clamped to [minZoom, maxZoom]).
    void SetZoom(keel::f32 zoom) noexcept;

    /// Centers the camera on a specific world-space coordinate with an optional new zoom multiplier.
    void CenterOn(Vec2 worldPoint, keel::Optional<keel::f32> zoom = keel::kNullOpt) noexcept;

    /// Resets camera to initial fit framing.
    void ResetView() noexcept;

    /// Returns the current screen-space pan offset of the world origin (0,0).
    [[nodiscard]] Vec2 GetPan() const noexcept;

    /// Returns true if the user is actively dragging/panning the scene viewport.
    [[nodiscard]] bool IsPanning() const noexcept;

    /// Returns true if user input (mouse wheel zoom, drag pan, HUD controls, or scrollbars) modified camera zoom/pan in this frame.
    [[nodiscard]] bool WasCameraModified() const noexcept;

    /// Returns true if the mouse cursor is currently inside the scene viewport and not occluded by any overlay, panel, or child widget.
    [[nodiscard]] bool IsHovered() const noexcept;

    /// Returns true if the given mouse button was clicked on the unoccluded scene canvas in this frame.
    [[nodiscard]] bool WasClicked(MouseButton button = MouseButton::Left) const noexcept;

    /// Returns true for one frame when the user clicked (pressed and released without panning/dragging)
    /// on empty scene background rather than on any interactive `Scene::Item` or HUD control.
    [[nodiscard]] bool WasBackgroundClicked() const noexcept;

    /// Returns the screen-space viewport rectangle.
    [[nodiscard]] Rect GetViewportRect() const noexcept { return m_viewport; }

    /// Returns the currently visible region in World Coordinates (ideal for tile culling in OSM maps).
    [[nodiscard]] Rect GetVisibleWorldRect() const noexcept;

    /// Transforms a point from World Space to Screen Space.
    [[nodiscard]] Vec2 WorldToScreen(Vec2 worldPt) const noexcept;

    /// Transforms a point from Screen Space to World Space.
    [[nodiscard]] Vec2 ScreenToWorld(Vec2 screenPt) const noexcept;

    /// Transforms a rectangle from World Space to Screen Space.
    [[nodiscard]] Rect WorldToScreen(Rect worldRect) const noexcept;

    /// Returns the current mouse cursor position in World Space.
    [[nodiscard]] Vec2 GetMouseWorldPos() const noexcept;

    /// Queues a vector or raster image (SVG, PNG, JPG) in World Coordinates.
    void DrawImage(
        keel::StringRef source,
        Rect worldRect,
        keel::f32 radius = 0.0f,
        keel::u8 opacity = 255
    );

    /// Queues an in-memory ABGR8888 2D raster view in World Coordinates.
    /// The buffer content takes part in damage tracking: it is hashed every frame unless
    /// `contentVersion` (non-zero, changed whenever the pixels change) is given.
    void DrawPixels(
        PixelRef pixels,
        Rect worldRect,
        keel::f32 radius = 0.0f,
        keel::u8 opacity = 255,
        keel::u64 contentVersion = 0
    );

    /// Queues a retained GPU-cached raster view identified by `(cacheKey, generation)` in World Coordinates.
    /// Never hashes pixel memory on the CPU; GPU backends skip re-uploading when `(cacheKey, generation)` matches.
    void DrawCachedPixels(
        keel::u64 cacheKey,
        keel::u64 generation,
        PixelRef pixels,
        Rect worldRect,
        keel::f32 radius = 0.0f,
        keel::u8 opacity = 255
    );

    /// Returns the currently bound `ICanvas` (or `nullptr` if unavailable).
    [[nodiscard]] ICanvas* GetCanvas() const noexcept;

    /// Allocates an arena-backed `DrawList` valid for the current frame (for `BakeAndDrawCachedLayer`).
    [[nodiscard]] DrawList* AllocLayerDrawList();

    /// Returns true if the active `IRetainedLayerCanvas` holds a valid cached layer matching `(layerKey, stateHash)`.
    [[nodiscard]] bool IsCachedLayerValidScaled(keel::u64 layerKey, keel::u64 stateHash) const noexcept;

    /// Queues drawing a previously baked retained GPU layer into `worldRect`.
    void DrawCachedLayer(
        keel::u64 layerKey,
        keel::u64 stateHash,
        Rect worldRect,
        keel::f32 maxScaleRatio = 8.0f
    );

    /// Bakes `localCommands` into a retained GPU layer (when supported) and draws it into `worldRect`.
    void BakeAndDrawCachedLayer(
        keel::u64 layerKey,
        keel::u64 stateHash,
        Vec2 logicalSize,
        const DrawList* localCommands,
        Rect worldRect,
        keel::f32 maxScaleRatio = 8.0f
    );

    /// Queues a batch of non-indexed 2D triangles (`worldVertices.size()` multiple of 3) in World Coordinates.
    void DrawTriangles(keel::ArrayRef<ColoredVertex2D> worldVertices);

    /// Queues a filled/stroked rectangle in World Coordinates.
    void DrawRect(
        Rect worldRect,
        Color fill,
        keel::f32 radius = 0.0f,
        Color stroke = Color::Transparent(),
        keel::f32 strokeWidth = 0.0f
    );

    /// Queues a filled/stroked circle in World Coordinates.
    void DrawCircle(
        Vec2 worldCenter,
        keel::f32 worldRadius,
        Color fill,
        Color stroke = Color::Transparent(),
        keel::f32 strokeWidth = 0.0f
    );

    /// Queues a filled/stroked triangle in World Coordinates.
    void DrawTriangle(
        Vec2 worldP1,
        Vec2 worldP2,
        Vec2 worldP3,
        Color fill,
        Color stroke = Color::Transparent(),
        keel::f32 strokeWidth = 0.0f
    );

    /// Queues a circular arc in World Coordinates (angles in degrees, 0 = +X, 90 = +Y).
    void DrawArc(
        Vec2 worldCenter,
        keel::f32 worldRadius,
        keel::f32 startAngleDeg,
        keel::f32 sweepAngleDeg,
        Color color,
        keel::f32 strokeWidth = 1.0f,
        keel::i32 segments = 14
    );

    /// Queues a line segment in World Coordinates.
    void DrawLine(Vec2 worldP1, Vec2 worldP2, Color color, keel::f32 strokeWidth = 1.0f);

    /// Queues a connected polyline (or closed polygon outline) in World Coordinates.
    void DrawPolyline(
        keel::ArrayRef<Vec2> points,
        Color color,
        keel::f32 strokeWidth = 1.0f,
        bool closed = false
    );

    /// Queues a filled/stroked convex polygon in World Coordinates.
    void DrawPolygon(
        keel::ArrayRef<Vec2> points,
        Color fill,
        Color stroke = Color::Transparent(),
        keel::f32 strokeWidth = 0.0f
    );

    /// Queues an arbitrary 2D vector path (compound polylines, polygons with interior holes, Bezier curves) in World Coordinates.
    void DrawPath(
        const VectorPath& path,
        const PathPaint& paint
    );

    /// Queues a text label in World Coordinates.
    void DrawText(
        keel::StringRef text,
        Vec2 worldPos,
        keel::f32 fontSize,
        Color color,
        FontStyle style = FontStyle::Regular,
        bool scaleWithZoom = true,
        keel::f32 angleDeg = 0.0f
    );

    /// Queues an anchor-aligned text label at a world coordinate with optional screen-space dp offset.
    void DrawText(
        keel::StringRef text,
        Vec2 worldPos,
        keel::f32 fontSize,
        Color color,
        const SceneTextOptions& opts
    );

    /// Queues aligned text inside a World Coordinate bounding box (with optional rotation angle in degrees).
    void DrawTextBox(
        keel::StringRef text,
        Rect worldRect,
        keel::f32 fontSize,
        Color color,
        keel::f32 alignX = 0.5f,
        keel::f32 alignY = 0.5f,
        FontStyle style = FontStyle::Regular,
        bool scaleWithZoom = true,
        keel::f32 angleDeg = 0.0f
    );

private:
    friend class SceneItemScope;
    void FinalizeItem(keel::i32 itemIndex, keel::i32 prevItemIndex) noexcept;
    /// Records a draw command and folds it into the content fingerprint: a scene whose drawing
    /// changes is repainted even when the camera does not move.
    void PushCmd(const detail::SceneDrawCmd& cmd) noexcept;

    detail::ScenePayload* m_payload{nullptr};
    Rect m_viewport{};
    bool m_ownsContainer{true};
};

/// 2D Camera and World Viewport container implementation.
namespace detail {

class Scene {
public:
    using PaintThunk = void (*)(void* userData, SceneScope& scope);
    using DestroyThunk = void (*)(void* userData) noexcept;

    /// Opens an immediate mode 2D Scene container.
    [[nodiscard]] static SceneScope Open(
        Context& ctx,
        const SceneOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Opens an immediate mode 2D Scene container using an already-resolved widget ID (e.g. MapView wrapper).
    [[nodiscard]] static SceneScope OpenWithId(
        Context& ctx,
        Id explicitId,
        const SceneOptions& opts = {}
    );

    /// Attaches a deferred post-layout paint callback to an open `SceneScope`.
    static void SetDeferredPaint(
        SceneScope& scope,
        PaintThunk invoke,
        void* userData,
        DestroyThunk destroy,
        const Zone* zone = nullptr
    ) noexcept;

    /// Opens a 2D Scene container whose content is recorded after layout arrangement via `invoke`.
    static Response OpenDeferredWithId(
        Context& ctx,
        Id explicitId,
        const SceneOptions& opts,
        PaintThunk invoke,
        void* userData,
        DestroyThunk destroy
    );

    /// Returns the inner viewport clip rectangle for a Scene node.
    [[nodiscard]] static Rect GetViewportRect(const Node* node, ICanvas* canvas, const UiTheme& theme) noexcept;

    /// Updates camera initialization, mouse wheel zoom, drag panning, HUD buttons, and 2D scrollbars.
    static void Update(Context& ctx, Node* node);

    /// Measures the Scene node (including external label/description via ElementComposer).
    static Vec2 Measure(
        const SceneOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );

    /// Renders background grid/checkerboard and world-space draw commands before child UI nodes.
    static void RenderBackgroundAndWorld(
        const Node* node,
        ICanvas& canvas,
        const UiTheme& theme
    );

    /// Renders 2D scrollbars, floating Zoom HUD, and border after child UI nodes.
    static void RenderOverlays(
        const Node* node,
        ICanvas& canvas,
        const UiTheme& theme
    );
};

} // namespace detail

[[nodiscard]] inline SceneScope Scene(
    Context& ui,
    SceneOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::Scene::Open(ui, opts, loc);
}

/// Opens an interactive 2D Scene viewport with an explicit deterministic `Id`.
[[nodiscard]] inline SceneScope OpenSceneWithId(
    Context& ui,
    Id id,
    const SceneOptions& opts = {}
) {
    return detail::Scene::OpenWithId(ui, id, opts);
}

template <typename PaintFn>
    requires requires(PaintFn& fn, SceneScope& sc) { fn(sc); }
inline void SceneScope::OnPaint(PaintFn&& paintFn) {
    if (!m_ctx || !m_payload) return;
    using StoredFn = keel::RemoveCvRef<PaintFn>;
    StoredFn* stored = m_ctx->AllocPayload<StoredFn>(keel::forward<PaintFn>(paintFn));
    const detail::Scene::PaintThunk invoke = [](void* data, SceneScope& sc) {
        (*static_cast<StoredFn*>(data))(sc);
    };
    // AllocPayload (keel::Arena::create) registers ~StoredFn() on arena reset/destruction
    detail::Scene::SetDeferredPaint(*this, invoke, stored, nullptr, m_ctx->GetZone());
}

/// Opens a 2D Scene viewport with an explicit `Id` and invokes `paintFn(SceneScope&)` during `EndFrame`
/// right after layout arrangement so `sc.GetViewportRect()` reflects the exact current-frame bounds.
template <typename PaintFn>
    requires requires(PaintFn& fn, SceneScope& sc) { fn(sc); }
inline Response OpenSceneWithId(
    Context& ui,
    Id id,
    const SceneOptions& opts,
    PaintFn&& paintFn
) {
    using StoredFn = keel::RemoveCvRef<PaintFn>;
    StoredFn* stored = ui.AllocPayload<StoredFn>(keel::forward<PaintFn>(paintFn));
    const detail::Scene::PaintThunk invoke = [](void* data, SceneScope& sc) {
        (*static_cast<StoredFn*>(data))(sc);
    };
    return detail::Scene::OpenDeferredWithId(ui, id, opts, invoke, stored, nullptr);
}

/// Opens a 2D Scene viewport and invokes `paintFn(SceneScope&)` right after layout arrangement
/// so `sc.GetViewportRect()` has zero 1-frame lag during window or splitter resizing.
template <typename PaintFn>
    requires requires(PaintFn& fn, SceneScope& sc) { fn(sc); }
inline Response Scene(
    Context& ui,
    const SceneOptions& opts,
    PaintFn&& paintFn,
    keel::CallSite loc = keel::CallSite::current()
) {
    return OpenSceneWithId(ui, ui.MakeChildId(loc), opts, keel::forward<PaintFn>(paintFn));
}

} // namespace guikit
