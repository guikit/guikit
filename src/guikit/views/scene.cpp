#include "guikit/views/scene.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/graphics/draw_list.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "guikit/display/image.hpp"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/string.h"

namespace guikit {

namespace detail {

struct SceneDrawCmd {
    enum class Type : keel::u8 {
        Image = 0,
        Pixels,
        Rect,
        Line,
        Arc,
        Triangle,
        Text,
        TextBox,
        Path,
        CachedLayer,
        Triangles
    };
    Type type{Type::Rect};
    keel::i32 itemIndex{-1};
    keel::StringRef textOrSource{};
    PixelRef pixels{};
    keel::u64 cacheKey{0u};
    keel::u64 contentVersion{0u};
    const DrawList* bakedDrawList{nullptr};
    keel::ArrayRef<ColoredVertex2D> triVertices{};
    keel::ArrayRef<PathVerb> pathVerbs{};
    keel::ArrayRef<Vec2> pathPoints{};
    PathPaint pathPaint{};
    Rect rect{};
    Vec2 p1{};
    Vec2 p2{};
    Vec2 p3{};
    Color fill{};
    Color stroke{};
    keel::f32 radius{0.0f};
    keel::f32 strokeWidth{0.0f};
    keel::f32 fontSize{14.0f};
    keel::f32 alignX{0.5f};
    keel::f32 alignY{0.5f};
    keel::f32 angleDeg{0.0f};
    FontStyle fontStyle{FontStyle::Regular};
    keel::u8 opacity{255};
    bool scaleFontWithZoom{true};
};

struct ScenePayload {
    SceneOptions opts{};
    SceneState* state{nullptr};
    Rect openViewport{};
    keel::StringRef fitLabel{"Fit"};
    keel::ArenaArray<SceneDrawCmd> drawCmds{};
    keel::ArenaArray<SceneItemInfo> items{};
    Scene::PaintThunk paintInvoke{nullptr};
    void* paintData{nullptr};
    Scene::DestroyThunk paintDestroy{nullptr};
    const Zone* paintZone{nullptr};
    keel::i32 activeItemIndex{-1};
    keel::u64 contentHash{0};
};

static_assert(keel::IsTriviallyDestructible<ScenePayload>);

} // namespace detail

using detail::SceneDrawCmd;
using detail::ScenePayload;

namespace {

// Fast fingerprint of a pixel buffer for damage tracking (two pixels per multiply-xorshift step;
// byte-wise FNV is too slow for megapixel images every frame)
keel::u64 HashPixelBuffer(keel::ArrayRef<keel::u32> px, keel::usize count, keel::u64 hash) noexcept {
    constexpr keel::u64 kMul = 0x9E3779B97F4A7C15ull;
    const keel::usize n = keel::min(count, px.size());
    keel::usize i = 0;
    for (; i + 1 < n; i += 2) {
        const keel::u64 w = keel::as<keel::u64>(px[i]) | (keel::as<keel::u64>(px[i + 1]) << 32);
        hash = (hash ^ w) * kMul;
        hash ^= hash >> 29;
    }
    if (i < n) {
        hash = (hash ^ px[i]) * kMul;
        hash ^= hash >> 29;
    }
    return hash;
}

keel::Optional<Rect> ResolveWorldBounds(const SceneOptions& opts) noexcept {
    if (opts.worldBounds.has_value() && opts.worldBounds->w > 0.0f && opts.worldBounds->h > 0.0f) {
        return *opts.worldBounds;
    }
    if (opts.worldSize.has_value() && opts.worldSize->x > 0.0f && opts.worldSize->y > 0.0f) {
        return Rect(0.0f, 0.0f, opts.worldSize->x, opts.worldSize->y);
    }
    return keel::kNullOpt;
}

Vec2 ComputeSceneControlSize(
    const SceneOptions& opts,
    const UiTheme& /*theme*/,
    keel::f32 availableWidth
) noexcept {
    const keel::Optional<Rect> wb = ResolveWorldBounds(opts);
    const SizeMode widthMode = opts.width.ResolveMode(SizeMode::Stretch);
    const SizeMode heightMode = opts.height.ResolveMode(SizeMode::Stretch);
    const keel::f32 aspect = (wb.has_value() && wb->h > 0.0f) ? (wb->w / wb->h) : (16.0f / 9.0f);

    keel::f32 ctrlW = (widthMode == SizeMode::Fit && wb.has_value()) ? wb->w : 240.0f;
    if (opts.width.IsFixed()) {
        ctrlW = opts.width.Dp();
    } else if (widthMode == SizeMode::Stretch && availableWidth > 0.0f) {
        ctrlW = availableWidth;
    }

    constexpr keel::f32 kDefaultSceneMinHeightDp = 220.0f;
    const keel::f32 minH = opts.minHeight.value_or(kDefaultSceneMinHeightDp);
    keel::f32 ctrlH = minH;
    if (opts.height.IsFixed()) {
        ctrlH = opts.height.Dp();
    } else if (heightMode == SizeMode::Fit && wb.has_value() && aspect > 0.0f) {
        ctrlH = keel::max(minH, ctrlW / aspect);
    }

    return { keel::max(40.0f, ctrlW), keel::max(40.0f, ctrlH) };
}

void ApplyInitialFit(
    SceneState& state,
    const SceneOptions& opts,
    Rect vp,
    const UiTheme& theme
) noexcept {
    if (vp.w <= 1.0f || vp.h <= 1.0f) return;

    const keel::Optional<Rect> wb = ResolveWorldBounds(opts);
    state.lastWorldBounds = wb;
    state.lastFitPadding = opts.fitPadding;

    if (!wb.has_value()) {
        state.zoom = 1.0f;
        state.pan = { vp.w * 0.5f, vp.h * 0.5f };
        state.initialized = true;
        return;
    }

    const keel::f32 s = 1.0f;
    const Padding pad = theme.ResolvePadding(opts.fitPadding, UiSize::Md);
    const Rect availBox(
        pad.left,
        pad.top,
        keel::max(1.0f, vp.w - pad.Horizontal()),
        keel::max(1.0f, vp.h - pad.Vertical())
    );
    const Vec2 scaledWorld = { wb->w * s, wb->h * s };
    const Rect fitted = ComputeBoxFit(opts.initialFit, scaledWorld, availBox);
    const keel::f32 fitZoom = (scaledWorld.x > 0.0f) ? (fitted.w / scaledWorld.x) : 1.0f;
    const keel::f32 effMinZoom = opts.worldBounds.has_value() ? keel::min(opts.minZoom, fitZoom * 0.1f) : opts.minZoom;
    const keel::f32 effMaxZoom = opts.worldBounds.has_value() ? keel::max(opts.maxZoom, fitZoom * 10.0f) : opts.maxZoom;
    state.zoom = keel::clamp(fitZoom, effMinZoom, effMaxZoom);

    const keel::f32 ws = s * state.zoom;
    state.pan = {
        fitted.Center().x - wb->Center().x * ws,
        fitted.Center().y - wb->Center().y * ws
    };
    state.initialized = true;
}

void ClampCameraToWorld(
    SceneState& state,
    const SceneOptions& opts,
    Rect vp,
    const UiTheme& theme
) noexcept {
    const keel::Optional<Rect> wb = ResolveWorldBounds(opts);
    if (!opts.clampToWorld || !wb.has_value() || vp.w <= 0.0f || vp.h <= 0.0f) {
        return;
    }
    const keel::f32 s = 1.0f;
    const keel::f32 ws = s * state.zoom;
    const Padding pad = theme.ResolvePadding(opts.fitPadding, UiSize::Md);
    const Rect availBox(
        pad.left,
        pad.top,
        keel::max(1.0f, vp.w - pad.Horizontal()),
        keel::max(1.0f, vp.h - pad.Vertical())
    );
    const keel::f32 worldScreenW = wb->w * ws;
    const keel::f32 worldScreenH = wb->h * ws;

    if (worldScreenW <= availBox.w) {
        state.pan.x = availBox.Center().x - wb->Center().x * ws;
    } else {
        const keel::f32 minPanX = availBox.Right() - wb->Right() * ws;
        const keel::f32 maxPanX = availBox.x - wb->x * ws;
        state.pan.x = keel::clamp(state.pan.x, minPanX, maxPanX);
    }

    if (worldScreenH <= availBox.h) {
        state.pan.y = availBox.Center().y - wb->Center().y * ws;
    } else {
        const keel::f32 minPanY = availBox.Bottom() - wb->Bottom() * ws;
        const keel::f32 maxPanY = availBox.y - wb->y * ws;
        state.pan.y = keel::clamp(state.pan.y, minPanY, maxPanY);
    }
}

struct HudLayout {
    Rect barRect{};
    Rect minusBtn{};
    Rect fitBtn{};
    Rect oneBtn{};
    Rect plusBtn{};
    Rect badgeRect{};
};

HudLayout ComputeHudLayout(
    Rect vp,
    const UiTheme& theme,
    bool hasHScroll,
    bool hasVScroll,
    UiSize size,
    bool showZoomPercent,
    keel::StringRef fitLabel = "Fit",
    ICanvas* canvas = nullptr
) noexcept {
    HudLayout hud{};
    const keel::f32 s = 1.0f;
    const ScrollbarMetrics& sm = theme.GetScrollbar(size);
    const keel::f32 marginX = 10.0f * s + (hasVScroll ? (sm.trackWidth + sm.margin) : 0.0f);
    const keel::f32 marginY = 10.0f * s + (hasHScroll ? (sm.trackWidth + sm.margin) : 0.0f);

    const keel::f32 fs = theme.GetFontSize(TextRole::LabelSmall);
    const keel::f32 btnH = 24.0f * s;
    const keel::f32 sqW = 24.0f * s;
    const keel::f32 measuredFitW = TextUtil::MeasureWidth(fitLabel, fs, canvas) + 12.0f * s;
    const keel::f32 fitW = keel::max(34.0f * s, keel::ceil(measuredFitW));
    const keel::f32 oneW = showZoomPercent ? (40.0f * s) : 0.0f;
    const keel::f32 badgeW = showZoomPercent ? (46.0f * s) : 0.0f;
    const keel::f32 pad = 3.0f * s;
    const keel::f32 gap = 2.0f * s;

    const keel::f32 totalW = showZoomPercent
        ? (pad * 2.0f + sqW + fitW + oneW + sqW + badgeW + gap * 4.0f)
        : (pad * 2.0f + sqW + fitW + sqW + gap * 2.0f);
    const keel::f32 totalH = btnH + pad * 2.0f;

    const keel::f32 x = keel::max(vp.x + 4.0f * s, vp.Right() - totalW - marginX);
    const keel::f32 y = keel::max(vp.y + 4.0f * s, vp.Bottom() - totalH - marginY);

    hud.barRect = Rect(x, y, totalW, totalH);
    keel::f32 cx = x + pad;
    const keel::f32 cy = y + pad;

    hud.minusBtn = Rect(cx, cy, sqW, btnH); cx += sqW + gap;
    hud.fitBtn   = Rect(cx, cy, fitW, btnH); cx += fitW + gap;
    if (showZoomPercent) {
        hud.oneBtn = Rect(cx, cy, oneW, btnH); cx += oneW + gap;
    }
    hud.plusBtn  = Rect(cx, cy, sqW, btnH); cx += sqW + gap;
    if (showZoomPercent) {
        hud.badgeRect = Rect(cx, cy, badgeW, btnH);
    }
    return hud;
}

} // namespace

SceneItemScope::SceneItemScope(
    SceneScope* scene,
    keel::i32 itemIndex,
    keel::i32 prevItemIndex,
    bool hovered,
    bool selected,
    bool clicked,
    SceneItemDrag drag
) noexcept
    : m_scene(scene)
    , m_itemIndex(itemIndex)
    , m_prevItemIndex(prevItemIndex)
    , m_hovered(hovered)
    , m_selected(selected)
    , m_clicked(clicked)
    , m_drag(drag)
{
}

SceneItemScope::~SceneItemScope() noexcept {
    if (m_scene && m_itemIndex >= 0) {
        m_scene->FinalizeItem(m_itemIndex, m_prevItemIndex);
    }
}

SceneItemScope::SceneItemScope(SceneItemScope&& other) noexcept
    : m_scene(other.m_scene)
    , m_itemIndex(other.m_itemIndex)
    , m_prevItemIndex(other.m_prevItemIndex)
    , m_hovered(other.m_hovered)
    , m_selected(other.m_selected)
    , m_clicked(other.m_clicked)
    , m_drag(other.m_drag)
{
    other.m_scene = nullptr;
    other.m_itemIndex = -1;
}

SceneItemScope& SceneItemScope::operator=(SceneItemScope&& other) noexcept {
    if (this != &other) {
        if (m_scene && m_itemIndex >= 0) {
            m_scene->FinalizeItem(m_itemIndex, m_prevItemIndex);
        }
        m_scene = other.m_scene;
        m_itemIndex = other.m_itemIndex;
        m_prevItemIndex = other.m_prevItemIndex;
        m_hovered = other.m_hovered;
        m_selected = other.m_selected;
        m_clicked = other.m_clicked;
        m_drag = other.m_drag;
        other.m_scene = nullptr;
        other.m_itemIndex = -1;
    }
    return *this;
}

SceneScope::SceneScope(
    Context* ctx,
    Node* node,
    ScenePayload* payload,
    Rect prevViewport,
    bool ownsContainer
) noexcept
    : ContainerScope(ctx, node)
    , m_payload(payload)
    , m_viewport(prevViewport)
    , m_ownsContainer(ownsContainer)
{
}

SceneScope::~SceneScope() noexcept {
    if (!m_ownsContainer) {
        m_ctx = nullptr;
        m_node = nullptr;
    }
}

SceneScope::SceneScope(SceneScope&& other) noexcept
    : ContainerScope(keel::move(other))
    , m_payload(other.m_payload)
    , m_viewport(other.m_viewport)
    , m_ownsContainer(other.m_ownsContainer)
{
    other.m_payload = nullptr;
    other.m_ownsContainer = false;
}

SceneScope& SceneScope::operator=(SceneScope&& other) noexcept {
    if (this != &other) {
        if (!m_ownsContainer) {
            m_ctx = nullptr;
            m_node = nullptr;
        }
        ContainerScope::operator=(keel::move(other));
        m_payload = other.m_payload;
        m_viewport = other.m_viewport;
        m_ownsContainer = other.m_ownsContainer;
        other.m_payload = nullptr;
        other.m_ownsContainer = false;
    }
    return *this;
}

SceneItemScope SceneScope::Item(const SceneItemOptions& opts) {
    if (!m_ctx || !m_payload || !m_payload->state) {
        return SceneItemScope(nullptr, -1, -1, false, false, false);
    }

    const keel::i32 prevIdx = m_payload->activeItemIndex;
    const keel::i32 newIdx = keel::as<keel::i32>(m_payload->items.size());

    keel::u64 baseKey = keel::hash_args(opts.id.empty() ? opts.title : opts.id);
    if (baseKey == 0) {
        baseKey = keel::hash_args(keel::as<keel::u32>(newIdx + 1));
    }
    // Disambiguate if another item in the same scene shares the same base string key
    keel::u64 key = baseKey;
    if (m_payload->items.size() < 256) {
        keel::u32 dupCount = 0;
        for (const SceneItemInfo& existing : m_payload->items) {
            if (existing.key == key) {
                ++dupCount;
                key = keel::hash_args(baseKey, dupCount);
            }
        }
    }

    const SceneState& state = *m_payload->state;
    const bool isHov = (key != 0 && state.hoveredItemKey == key);
    const bool isSel = state.IsSelected(key);
    const bool isClk = (key != 0 && state.clickedItemKey == key);

    // Drag state was advanced by the pre-update (before the body), so the item sees this frame's pointer
    SceneItemDrag drag{};
    if (opts.draggable && key != 0) {
        drag.active = state.draggedItemKey == key;
        drag.started = state.dragStartedKey == key;
        drag.ended = state.dragEndedKey == key;
        drag.canceled = drag.ended && state.dragCanceled;
        if (drag.active || drag.ended) {
            drag.startWorld = state.dragStartWorld;
            drag.currentWorld = state.dragCurrentWorld;
        }
    }

    SceneItemInfo info{};
    info.key = key;
    info.id = m_ctx->AllocString(opts.id);
    info.title = m_ctx->AllocString(opts.title);
    info.category = m_ctx->AllocString(opts.category);
    info.firstCmdIndex = keel::as<keel::i32>(m_payload->drawCmds.size());
    info.hasExplicitBounds = opts.hitRect.has_value();
    info.worldBounds = opts.hitRect.value_or(Rect{});
    info.selectable = opts.selectable;
    info.showSelectionFrame = opts.showSelectionFrame;
    info.draggable = opts.draggable;
    info.tooltip = m_ctx->AllocText(opts.tooltip);
    info.hovered = isHov;
    info.selected = isSel;
    info.clicked = isClk;

    m_payload->items.push_back(info);
    m_payload->activeItemIndex = newIdx;

    return SceneItemScope(this, newIdx, prevIdx, isHov || drag.active, isSel, isClk, drag);
}

void SceneScope::PushCmd(const SceneDrawCmd& cmd) noexcept {
    keel::hash_append(
        m_payload->contentHash,
        cmd.type,
        cmd.itemIndex,
        cmd.cacheKey,
        cmd.contentVersion,
        cmd.rect,
        cmd.p1,
        cmd.p2,
        cmd.p3,
        cmd.radius,
        cmd.strokeWidth,
        cmd.fontSize,
        cmd.alignX,
        cmd.alignY,
        cmd.angleDeg,
        cmd.fill,
        cmd.stroke,
        cmd.fontStyle,
        cmd.opacity,
        cmd.scaleFontWithZoom,
        cmd.textOrSource
    );
    m_payload->drawCmds.push_back(cmd);
}

void SceneScope::FinalizeItem(keel::i32 itemIndex, keel::i32 prevItemIndex) noexcept {
    if (!m_payload) return;
    m_payload->activeItemIndex = prevItemIndex;

    if (itemIndex < 0 || itemIndex >= keel::as<keel::i32>(m_payload->items.size())) {
        return;
    }

    SceneItemInfo& item = m_payload->items[keel::as<keel::usize>(itemIndex)];
    if (item.hasExplicitBounds) {
        return;
    }

    keel::f32 minX = 1e30f, minY = 1e30f;
    keel::f32 maxX = -1e30f, maxY = -1e30f;
    bool hasGeom = false;

    auto expandPt = [&](Vec2 p) {
        minX = keel::min(minX, p.x);
        minY = keel::min(minY, p.y);
        maxX = keel::max(maxX, p.x);
        maxY = keel::max(maxY, p.y);
        hasGeom = true;
    };
    auto expandRect = [&](Rect r) {
        if (r.w <= 0.0f && r.h <= 0.0f) return;
        expandPt(r.Pos());
        expandPt({r.Right(), r.Bottom()});
    };

    const keel::i32 cmdCount = keel::as<keel::i32>(m_payload->drawCmds.size());
    for (keel::i32 i = item.firstCmdIndex; i < cmdCount; ++i) {
        const SceneDrawCmd& cmd = m_payload->drawCmds[keel::as<keel::usize>(i)];
        if (cmd.itemIndex != itemIndex) continue;

        switch (cmd.type) {
            case SceneDrawCmd::Type::Image:
            case SceneDrawCmd::Type::Pixels:
            case SceneDrawCmd::Type::CachedLayer:
            case SceneDrawCmd::Type::Triangles:
            case SceneDrawCmd::Type::Rect:
            case SceneDrawCmd::Type::Arc:
            case SceneDrawCmd::Type::Path:
                expandRect(cmd.rect);
                break;
            case SceneDrawCmd::Type::Line:
                expandPt(cmd.p1);
                expandPt(cmd.p2);
                break;
            case SceneDrawCmd::Type::Triangle:
                expandPt(cmd.p1);
                expandPt(cmd.p2);
                expandPt(cmd.p3);
                break;
            case SceneDrawCmd::Type::Text:
            case SceneDrawCmd::Type::TextBox:
                // Excluded from primary geometry pass so external text callouts don't inflate component hitboxes
                break;
        }
    }

    // Fallback if the item consists solely of text commands
    if (!hasGeom) {
        for (keel::i32 i = item.firstCmdIndex; i < cmdCount; ++i) {
            const SceneDrawCmd& cmd = m_payload->drawCmds[keel::as<keel::usize>(i)];
            if (cmd.itemIndex != itemIndex) continue;
            if (cmd.type == SceneDrawCmd::Type::TextBox) {
                expandRect(cmd.rect);
            } else if (cmd.type == SceneDrawCmd::Type::Text) {
                expandRect(Rect(cmd.p1.x, cmd.p1.y - cmd.fontSize, cmd.fontSize * 3.0f, cmd.fontSize));
            }
        }
    }

    if (hasGeom) {
        // Ensure thin single-line items have a minimum 4-unit world AABB thickness
        if (maxX - minX < 4.0f) {
            const keel::f32 cx = 0.5f * (minX + maxX);
            minX = cx - 2.0f;
            maxX = cx + 2.0f;
        }
        if (maxY - minY < 4.0f) {
            const keel::f32 cy = 0.5f * (minY + maxY);
            minY = cy - 2.0f;
            maxY = cy + 2.0f;
        }
        item.worldBounds = Rect(minX, minY, maxX - minX, maxY - minY);
    }
}

keel::ArrayRef<SceneItemInfo> SceneScope::GetItems() const noexcept {
    if (!m_payload) return {};
    return m_payload->items;
}

const SceneItemInfo* SceneScope::GetHoveredItem() const noexcept {
    if (!m_payload) return nullptr;
    for (const SceneItemInfo& item : m_payload->items) {
        if (item.hovered) return &item;
    }
    return nullptr;
}

keel::usize SceneScope::GetSelectedCount() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->selectedItemKeys.size() : 0;
}

void SceneScope::ClearSelection() noexcept {
    if (!m_payload || !m_payload->state) return;
    m_payload->state->selectedItemKeys.clear();
    for (SceneItemInfo& item : m_payload->items) {
        item.selected = false;
    }
}

void SceneScope::SelectItem(keel::StringRef id, bool addToSelection) noexcept {
    if (!m_payload || !m_payload->state || id.empty()) return;
    const keel::u64 key = keel::hash_args(id);
    if (!addToSelection) {
        m_payload->state->selectedItemKeys.clear();
    }
    if (!m_payload->state->IsSelected(key)) {
        m_payload->state->selectedItemKeys.push_back(key);
    }
    for (SceneItemInfo& item : m_payload->items) {
        item.selected = m_payload->state->IsSelected(item.key);
    }
}

keel::f32 SceneScope::GetZoom() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->zoom : 1.0f;
}

keel::f32 SceneScope::GetWorldScale() const noexcept {
    if (!m_ctx || !m_payload || !m_payload->state) return 1.0f;
    return keel::max(0.0001f, m_payload->state->zoom);
}

void SceneScope::SetZoom(keel::f32 zoom) noexcept {
    if (!m_payload || !m_payload->state) return;
    SceneState& st = *m_payload->state;
    const keel::f32 newZoom = keel::clamp(zoom, m_payload->opts.minZoom, m_payload->opts.maxZoom);
    if (keel::abs(newZoom - st.zoom) > 0.0001f) {
        st.zoom = newZoom;
        if (m_ctx && m_viewport.w > 1.0f && m_viewport.h > 1.0f) {
            m_ctx->InvalidateRect(m_viewport);
        }
    }
}

void SceneScope::CenterOn(Vec2 worldPoint, keel::Optional<keel::f32> zoom) noexcept {
    if (!m_payload || !m_payload->state) return;
    SceneState& st = *m_payload->state;
    const keel::f32 prevZoom = st.zoom;
    const Vec2 prevPan = st.pan;
    if (zoom.has_value()) {
        st.zoom = keel::clamp(*zoom, m_payload->opts.minZoom, m_payload->opts.maxZoom);
    }
    if (m_ctx && m_viewport.w > 1.0f && m_viewport.h > 1.0f) {
        const UiTheme& theme = m_ctx->GetTheme();
        const keel::f32 s = st.zoom;
        st.pan.x = m_viewport.w * 0.5f - worldPoint.x * s;
        st.pan.y = m_viewport.h * 0.5f - worldPoint.y * s;
        ClampCameraToWorld(st, m_payload->opts, m_viewport, theme);
        st.initialized = true;
        st.pendingCenterWorld.reset();
        st.pendingCenterZoom.reset();
        if (keel::abs(st.zoom - prevZoom) > 0.0001f ||
            keel::abs(st.pan.x - prevPan.x) > 0.01f ||
            keel::abs(st.pan.y - prevPan.y) > 0.01f) {
            m_ctx->InvalidateRect(m_viewport);
        }
    } else {
        st.pendingCenterWorld = worldPoint;
        st.pendingCenterZoom = zoom;
    }
}

void SceneScope::ResetView() noexcept {
    if (!m_payload || !m_payload->state) return;
    m_payload->state->initialized = false;
    m_payload->state->pendingCenterWorld.reset();
    m_payload->state->pendingCenterZoom.reset();
    if (m_ctx && m_viewport.w > 1.0f && m_viewport.h > 1.0f) {
        m_ctx->InvalidateRect(m_viewport);
    }
}

Vec2 SceneScope::GetPan() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->pan : Vec2{0.0f, 0.0f};
}

bool SceneScope::IsPanning() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->panning : false;
}

bool SceneScope::WasCameraModified() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->cameraModifiedByInput : false;
}

Vec2 SceneScope::WorldToScreen(Vec2 worldPt) const noexcept {
    if (!m_ctx || !m_payload || !m_payload->state) return worldPt;
    const keel::f32 s = m_payload->state->zoom;
    return {
        m_viewport.x + m_payload->state->pan.x + worldPt.x * s,
        m_viewport.y + m_payload->state->pan.y + worldPt.y * s
    };
}

Vec2 SceneScope::ScreenToWorld(Vec2 screenPt) const noexcept {
    if (!m_ctx || !m_payload || !m_payload->state) return screenPt;
    const keel::f32 s = keel::max(0.0001f, m_payload->state->zoom);
    return {
        (screenPt.x - m_viewport.x - m_payload->state->pan.x) / s,
        (screenPt.y - m_viewport.y - m_payload->state->pan.y) / s
    };
}

Rect SceneScope::WorldToScreen(Rect worldRect) const noexcept {
    const Vec2 tl = WorldToScreen(worldRect.Pos());
    const keel::f32 s = (m_ctx && m_payload && m_payload->state)
        ? m_payload->state->zoom
        : 1.0f;
    return { tl.x, tl.y, worldRect.w * s, worldRect.h * s };
}

Rect SceneScope::GetVisibleWorldRect() const noexcept {
    if (m_viewport.w <= 0.0f || m_viewport.h <= 0.0f) return {};
    const Vec2 tl = ScreenToWorld(m_viewport.Pos());
    const Vec2 br = ScreenToWorld({m_viewport.Right(), m_viewport.Bottom()});
    return { tl.x, tl.y, keel::max(0.0f, br.x - tl.x), keel::max(0.0f, br.y - tl.y) };
}

Vec2 SceneScope::GetMouseWorldPos() const noexcept {
    if (!m_ctx) return {};
    return ScreenToWorld(m_ctx->GetMousePos());
}

bool SceneScope::IsHovered() const noexcept {
    if (!m_ctx || !m_node || m_node->disabled) return false;
    if (m_viewport.w <= 1.0f || m_viewport.h <= 1.0f) return false;
    if (!m_ctx->IsRectHovered(m_node->id, m_viewport)) return false;
    if (m_payload && m_payload->state) {
        if (m_payload->state->preUpdateHudConsumed || m_payload->state->preUpdateScrollbarBusy) {
            return false;
        }
    }
    return true;
}

bool SceneScope::WasClicked(MouseButton button) const noexcept {
    if (!IsHovered() || !m_ctx) return false;
    return m_ctx->IsMouseClicked(button);
}

bool SceneScope::WasBackgroundClicked() const noexcept {
    return (m_payload && m_payload->state) ? m_payload->state->backgroundClicked : false;
}

void SceneScope::DrawImage(
    keel::StringRef source,
    Rect worldRect,
    keel::f32 radius,
    keel::u8 opacity
) {
    if (!m_ctx || !m_payload || source.empty()) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Image;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.textOrSource = m_ctx->AllocString(source);
    cmd.rect = worldRect;
    cmd.radius = radius;
    cmd.opacity = opacity;
    PushCmd(cmd);
}

void SceneScope::DrawPixels(
    PixelRef pixels,
    Rect worldRect,
    keel::f32 radius,
    keel::u8 opacity,
    keel::u64 contentVersion
) {
    if (!m_payload || pixels.Empty()) return;
    m_payload->contentHash = contentVersion != 0
        ? keel::fnv1a64_int(contentVersion, m_payload->contentHash)
        : HashPixelBuffer(pixels.Flat(), pixels.Size(), m_payload->contentHash);
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Pixels;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.pixels = pixels;
    cmd.contentVersion = contentVersion;
    cmd.rect = worldRect;
    cmd.radius = radius;
    cmd.opacity = opacity;
    PushCmd(cmd);
}

void SceneScope::DrawCachedPixels(
    keel::u64 cacheKey,
    keel::u64 generation,
    PixelRef pixels,
    Rect worldRect,
    keel::f32 radius,
    keel::u8 opacity
) {
    if (!m_payload || pixels.Empty() || opacity == 0u) return;
    if (cacheKey == 0u) {
        DrawPixels(pixels, worldRect, radius, opacity, generation);
        return;
    }
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Pixels;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.pixels = pixels;
    cmd.cacheKey = cacheKey;
    cmd.contentVersion = generation;
    cmd.rect = worldRect;
    cmd.radius = radius;
    cmd.opacity = opacity;
    PushCmd(cmd);
}

ICanvas* SceneScope::GetCanvas() const noexcept {
    return m_ctx ? m_ctx->GetCanvas() : nullptr;
}

DrawList* SceneScope::AllocLayerDrawList() {
    if (!m_ctx) return nullptr;
    DrawList* list = m_ctx->AllocPayload<DrawList>();
    if (list != nullptr) {
        list->Reset(&m_ctx->GetArena());
    }
    return list;
}

bool SceneScope::IsCachedLayerValidScaled(keel::u64 layerKey, keel::u64 stateHash) const noexcept {
    if (!m_ctx) return false;
    ICanvas* c = m_ctx->GetCanvas();
    if (!c || c->UsesCpuFramebuffer()) return false;
    const auto* rl = c->QueryRetainedLayerCanvas();
    return rl != nullptr && rl->IsCachedLayerValidScaled(layerKey, stateHash);
}

void SceneScope::DrawCachedLayer(
    keel::u64 layerKey,
    keel::u64 stateHash,
    Rect worldRect,
    keel::f32 maxScaleRatio
) {
    if (!m_payload || worldRect.w <= 0.0f || worldRect.h <= 0.0f) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::CachedLayer;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.cacheKey = layerKey;
    cmd.contentVersion = stateHash;
    cmd.rect = worldRect;
    cmd.strokeWidth = maxScaleRatio;
    PushCmd(cmd);
}

void SceneScope::BakeAndDrawCachedLayer(
    keel::u64 layerKey,
    keel::u64 stateHash,
    Vec2 logicalSize,
    const DrawList* localCommands,
    Rect worldRect,
    keel::f32 maxScaleRatio
) {
    if (!m_payload || worldRect.w <= 0.0f || worldRect.h <= 0.0f ||
        logicalSize.x <= 0.5f || logicalSize.y <= 0.5f) {
        return;
    }
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::CachedLayer;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.cacheKey = layerKey;
    cmd.contentVersion = stateHash;
    cmd.bakedDrawList = localCommands;
    cmd.p1 = logicalSize;
    cmd.rect = worldRect;
    cmd.strokeWidth = maxScaleRatio;
    PushCmd(cmd);
}

void SceneScope::DrawTriangles(keel::ArrayRef<ColoredVertex2D> worldVertices) {
    if (!m_ctx || !m_payload || worldVertices.size() < 3u) return;
    const keel::usize n = (worldVertices.size() / 3u) * 3u;
    if (n < 3u) return;

    ColoredVertex2D* buf = m_ctx->GetArena().alloc_array<ColoredVertex2D>(n);
    if (!buf) return;
    keel::mem_copy(buf, worldVertices.data(), n * sizeof(ColoredVertex2D));

    keel::f32 minX = buf[0].pos.x;
    keel::f32 minY = buf[0].pos.y;
    keel::f32 maxX = buf[0].pos.x;
    keel::f32 maxY = buf[0].pos.y;
    for (keel::usize i = 1u; i < n; ++i) {
        const Vec2& p = buf[i].pos;
        if (p.x < minX) minX = p.x;
        if (p.y < minY) minY = p.y;
        if (p.x > maxX) maxX = p.x;
        if (p.y > maxY) maxY = p.y;
    }

    const ColoredVertex2D& vFirst = buf[0];
    const ColoredVertex2D& vMid = buf[n / 2u];
    const ColoredVertex2D& vLast = buf[n - 1u];
    keel::hash_append(
        m_payload->contentHash,
        n,
        vFirst.pos, vFirst.color,
        vMid.pos, vMid.color,
        vLast.pos, vLast.color
    );

    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Triangles;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.triVertices = keel::ArrayRef<ColoredVertex2D>(buf, n);
    cmd.rect = Rect(minX, minY, keel::max(0.0f, maxX - minX), keel::max(0.0f, maxY - minY));
    PushCmd(cmd);
}

void SceneScope::DrawRect(
    Rect worldRect,
    Color fill,
    keel::f32 radius,
    Color stroke,
    keel::f32 strokeWidth
) {
    if (!m_payload) return;
    SceneDrawCmd cmd{};
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.rect = worldRect;
    cmd.fill = fill;
    cmd.radius = radius;
    cmd.stroke = stroke;
    cmd.strokeWidth = strokeWidth;
    PushCmd(cmd);
}

void SceneScope::DrawCircle(
    Vec2 worldCenter,
    keel::f32 worldRadius,
    Color fill,
    Color stroke,
    keel::f32 strokeWidth
) {
    if (worldRadius <= 0.0f) return;
    DrawRect(
        Rect(worldCenter.x - worldRadius, worldCenter.y - worldRadius, worldRadius * 2.0f, worldRadius * 2.0f),
        fill,
        worldRadius,
        stroke,
        strokeWidth
    );
}

void SceneScope::DrawTriangle(
    Vec2 worldP1,
    Vec2 worldP2,
    Vec2 worldP3,
    Color fill,
    Color stroke,
    keel::f32 strokeWidth
) {
    if (!m_payload) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Triangle;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.p1 = worldP1;
    cmd.p2 = worldP2;
    cmd.p3 = worldP3;
    cmd.fill = fill;
    cmd.stroke = stroke;
    cmd.strokeWidth = strokeWidth;
    PushCmd(cmd);
}

void SceneScope::DrawArc(
    Vec2 worldCenter,
    keel::f32 worldRadius,
    keel::f32 startAngleDeg,
    keel::f32 sweepAngleDeg,
    Color color,
    keel::f32 strokeWidth,
    keel::i32 /*segments*/
) {
    if (!m_payload || worldRadius <= 0.0f || keel::abs(sweepAngleDeg) < 0.01f) return;
    const keel::f32 startRad = keel::deg_to_rad(startAngleDeg);
    const keel::f32 endRad = keel::deg_to_rad(startAngleDeg + sweepAngleDeg);

    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Arc;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.rect = Rect(worldCenter.x - worldRadius, worldCenter.y - worldRadius, worldRadius * 2.0f, worldRadius * 2.0f);
    cmd.p1 = worldCenter;
    cmd.p2 = {startRad, endRad};
    cmd.radius = worldRadius;
    cmd.fill = color;
    cmd.strokeWidth = strokeWidth;
    PushCmd(cmd);
}

void SceneScope::DrawLine(Vec2 worldP1, Vec2 worldP2, Color color, keel::f32 strokeWidth) {
    if (!m_payload) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Line;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.p1 = worldP1;
    cmd.p2 = worldP2;
    cmd.fill = color;
    cmd.strokeWidth = strokeWidth;
    PushCmd(cmd);
}

void SceneScope::DrawPolyline(
    keel::ArrayRef<Vec2> points,
    Color color,
    keel::f32 strokeWidth,
    bool closed
) {
    if (!m_payload || points.size() < 2) return;
    for (keel::usize i = 0; i + 1 < points.size(); ++i) {
        DrawLine(points[i], points[i + 1], color, strokeWidth);
    }
    if (closed && points.size() >= 3) {
        DrawLine(points.back(), points.front(), color, strokeWidth);
    }
}

void SceneScope::DrawPolygon(
    keel::ArrayRef<Vec2> points,
    Color fill,
    Color stroke,
    keel::f32 strokeWidth
) {
    if (!m_payload || points.size() < 3) return;
    if (fill.a > 0) {
        for (keel::usize i = 1; i + 1 < points.size(); ++i) {
            DrawTriangle(points[0], points[i], points[i + 1], fill);
        }
    }
    if (stroke.a > 0 && strokeWidth > 0.0f) {
        DrawPolyline(points, stroke, strokeWidth, true);
    }
}

void SceneScope::DrawPath(
    const VectorPath& path,
    const PathPaint& paint
) {
    if (!m_ctx || !m_payload || path.Empty() || path.points.empty()) return;

    auto& arena = m_ctx->GetArena();
    PathVerb* verbsCopy = arena.create_array<PathVerb>(path.verbs.size());
    Vec2* ptsCopy = arena.create_array<Vec2>(path.points.size());
    if (!verbsCopy || !ptsCopy) return;

    for (keel::usize i = 0; i < path.verbs.size(); ++i) {
        verbsCopy[i] = path.verbs[i];
    }

    keel::f32 minX = path.points[0].x;
    keel::f32 minY = path.points[0].y;
    keel::f32 maxX = path.points[0].x;
    keel::f32 maxY = path.points[0].y;
    for (keel::usize i = 0; i < path.points.size(); ++i) {
        const Vec2 pt = path.points[i];
        ptsCopy[i] = pt;
        minX = keel::min(minX, pt.x);
        minY = keel::min(minY, pt.y);
        maxX = keel::max(maxX, pt.x);
        maxY = keel::max(maxY, pt.y);
    }

    keel::hash_append(
        m_payload->contentHash,
        path.verbs,
        path.points,
        paint.fillColor,
        paint.strokeColor,
        paint.strokeWidthPx,
        paint.fillRule,
        paint.renderFill,
        paint.renderStroke,
        paint.dashed
    );

    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Path;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.rect = Rect(minX, minY, keel::max(0.0f, maxX - minX), keel::max(0.0f, maxY - minY));
    cmd.pathVerbs = keel::ArrayRef<PathVerb>(verbsCopy, path.verbs.size());
    cmd.pathPoints = keel::ArrayRef<Vec2>(ptsCopy, path.points.size());
    cmd.pathPaint = paint;
    cmd.fill = paint.fillColor;
    cmd.stroke = paint.strokeColor;
    cmd.strokeWidth = paint.strokeWidthPx;
    PushCmd(cmd);
}

void SceneScope::DrawText(
    keel::StringRef text,
    Vec2 worldPos,
    keel::f32 fontSize,
    Color color,
    FontStyle style,
    bool scaleWithZoom,
    keel::f32 angleDeg
) {
    if (!m_ctx || !m_payload || text.empty()) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Text;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.textOrSource = m_ctx->AllocString(text);
    cmd.p1 = worldPos;
    cmd.p2 = {0.0f, 0.0f};
    cmd.fontSize = fontSize;
    cmd.fill = color;
    cmd.alignX = 0.0f;
    cmd.alignY = 0.0f;
    cmd.fontStyle = style;
    cmd.scaleFontWithZoom = scaleWithZoom;
    cmd.angleDeg = angleDeg;
    PushCmd(cmd);
}

void SceneScope::DrawText(
    keel::StringRef text,
    Vec2 worldPos,
    keel::f32 fontSize,
    Color color,
    const SceneTextOptions& opts
) {
    if (!m_ctx || !m_payload || text.empty()) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::Text;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.textOrSource = m_ctx->AllocString(text);
    cmd.p1 = worldPos;
    cmd.p2 = opts.offset;
    cmd.fontSize = fontSize;
    cmd.fill = color;
    cmd.alignX = opts.align.x;
    cmd.alignY = opts.align.y;
    cmd.fontStyle = opts.style;
    cmd.scaleFontWithZoom = opts.scaleWithZoom;
    cmd.angleDeg = opts.angleDeg;
    PushCmd(cmd);
}

void SceneScope::DrawTextBox(
    keel::StringRef text,
    Rect worldRect,
    keel::f32 fontSize,
    Color color,
    keel::f32 alignX,
    keel::f32 alignY,
    FontStyle style,
    bool scaleWithZoom,
    keel::f32 angleDeg
) {
    if (!m_ctx || !m_payload || text.empty() || worldRect.w <= 0.0f || worldRect.h <= 0.0f) return;
    SceneDrawCmd cmd{};
    cmd.type = SceneDrawCmd::Type::TextBox;
    cmd.itemIndex = m_payload->activeItemIndex;
    cmd.textOrSource = m_ctx->AllocString(text);
    cmd.rect = worldRect;
    cmd.fontSize = fontSize;
    cmd.fill = color;
    cmd.alignX = alignX;
    cmd.alignY = alignY;
    cmd.fontStyle = style;
    cmd.scaleFontWithZoom = scaleWithZoom;
    cmd.angleDeg = angleDeg;
    PushCmd(cmd);
}

namespace {

void UpdateSceneCameraTransform(
    Context& ctx,
    Node* node,
    ScenePayload* payload,
    Rect vp,
    const UiTheme& theme
) {
    SceneState& state = *payload->state;
    const SceneOptions& opts = payload->opts;

    const keel::Optional<Rect> curWorldBounds = ResolveWorldBounds(opts);
    const bool worldConfigChanged =
        (curWorldBounds != state.lastWorldBounds) ||
        (opts.fitPadding != state.lastFitPadding);
    const bool autoRefitOnResize =
        !opts.pannable && !opts.zoomable && curWorldBounds.has_value() &&
        !state.pendingCenterWorld.has_value() &&
        (keel::abs(vp.w - state.lastViewport.w) > 0.5f || keel::abs(vp.h - state.lastViewport.h) > 0.5f);

    if (!state.initialized || worldConfigChanged || autoRefitOnResize) {
        ApplyInitialFit(state, opts, vp, theme);
    }
    if (state.pendingCenterWorld.has_value()) {
        if (state.pendingCenterZoom.has_value()) {
            state.zoom = keel::clamp(*state.pendingCenterZoom, opts.minZoom, opts.maxZoom);
        }
        const keel::f32 s = state.zoom;
        state.pan.x = vp.w * 0.5f - state.pendingCenterWorld->x * s;
        state.pan.y = vp.h * 0.5f - state.pendingCenterWorld->y * s;
        ClampCameraToWorld(state, opts, vp, theme);
        state.initialized = true;
        state.pendingCenterWorld.reset();
        state.pendingCenterZoom.reset();
    }

    state.preUpdateHudConsumed = false;
    state.preUpdateScrollbarBusy = false;
    state.cameraModifiedByInput = false;
    if (node->disabled) {
        ClampCameraToWorld(state, opts, vp, theme);
        return;
    }

    const keel::f32 preInputZoom = state.zoom;
    const Vec2 preInputPan = state.pan;

    const keel::f32 s = 1.0f;
    const keel::f32 worldScale = keel::max(0.0001f, state.zoom * s);
    const Vec2 mousePos = ctx.GetMousePos();
    const bool notOccluded = !ctx.IsMouseOccluded(node->id, mousePos);
    const bool insideVp = ctx.IsRectHovered(node->id, vp);
    const bool mouseClicked = notOccluded && ctx.IsMouseClicked();
    const bool mouseDown = ctx.IsMouseDown();
    const KeyModifiers mods = ctx.GetKeyModifiers();

    const bool hasWorld = opts.worldSize.has_value() && opts.worldSize->x > 0.0f && opts.worldSize->y > 0.0f;
    const keel::f32 worldScreenW = hasWorld ? (opts.worldSize->x * s * state.zoom) : 0.0f;
    const keel::f32 worldScreenH = hasWorld ? (opts.worldSize->y * s * state.zoom) : 0.0f;
    const bool showVScroll = opts.showScrollbars && hasWorld && (worldScreenH > vp.h + 0.5f);
    const bool showHScroll = opts.showScrollbars && hasWorld && (worldScreenW > vp.w + 0.5f);

    // 1. Floating Zoom HUD interaction
    bool hudConsumed = false;
    state.hoveredHudBtn = 0;
    if (opts.showControls && notOccluded) {
        const HudLayout hud = ComputeHudLayout(vp, theme, showHScroll, showVScroll, node->uiSize, opts.showZoomPercent, payload->fitLabel, ctx.GetCanvas());
        if (hud.barRect.Contains(mousePos)) {
            hudConsumed = true;
            if (hud.minusBtn.Contains(mousePos)) state.hoveredHudBtn = 1;
            else if (hud.fitBtn.Contains(mousePos)) state.hoveredHudBtn = 2;
            else if (opts.showZoomPercent && hud.oneBtn.Contains(mousePos)) state.hoveredHudBtn = 3;
            else if (hud.plusBtn.Contains(mousePos)) state.hoveredHudBtn = 4;

            if (mouseClicked && state.hoveredHudBtn != 0) {
                const Vec2 centerRel = { vp.w * 0.5f, vp.h * 0.5f };
                const Vec2 worldCenter = {
                    (centerRel.x - state.pan.x) / worldScale,
                    (centerRel.y - state.pan.y) / worldScale
                };
                if (state.hoveredHudBtn == 1) {
                    state.zoom = keel::clamp(state.zoom / opts.zoomStep, opts.minZoom, opts.maxZoom);
                    state.pan = centerRel - worldCenter * (state.zoom * s);
                } else if (state.hoveredHudBtn == 2) {
                    ApplyInitialFit(state, opts, vp, theme);
                } else if (state.hoveredHudBtn == 3) {
                    state.zoom = keel::clamp(1.0f, opts.minZoom, opts.maxZoom);
                    state.pan = centerRel - worldCenter * (state.zoom * s);
                } else if (state.hoveredHudBtn == 4) {
                    state.zoom = keel::clamp(state.zoom * opts.zoomStep, opts.minZoom, opts.maxZoom);
                    state.pan = centerRel - worldCenter * (state.zoom * s);
                }
                ctx.ConsumeMouseClick();
                ctx.RequestRepaint(2);
            }
        }
    }

    // 2. 2D Scrollbar interaction (when worldSize is finite)
    bool hovY = false, actY = false, hovX = false, actX = false;
    keel::u8 hovPartY = 0u, hovPartX = 0u;
    if (opts.showScrollbars && hasWorld) {
        const ScrollbarMetrics& sm = theme.GetScrollbar(node->uiSize);
        const keel::f32 cornerReserve = (showVScroll && showHScroll) ? (sm.trackWidth + sm.margin) : 0.0f;

        if (showVScroll) {
            keel::f32 scrollY = keel::clamp(-state.pan.y, 0.0f, keel::max(0.0f, worldScreenH - vp.h));
            detail::ScrollArea::UpdateAxisScrollbar(
                ctx,
                node->id,
                vp,
                worldScreenH,
                scrollY,
                state.draggingScrollY,
                state.dragStartScrollY,
                state.dragStartScrollMouse,
                hovY,
                actY,
                false,
                node->uiSize,
                theme,
                cornerReserve,
                &hovPartY
            );
            state.pan.y = -scrollY;
        } else {
            state.draggingScrollY = false;
        }

        if (showHScroll) {
            keel::f32 scrollX = keel::clamp(-state.pan.x, 0.0f, keel::max(0.0f, worldScreenW - vp.w));
            detail::ScrollArea::UpdateAxisScrollbar(
                ctx,
                node->id,
                vp,
                worldScreenW,
                scrollX,
                state.draggingScrollX,
                state.dragStartScrollX,
                state.dragStartScrollMouse,
                hovX,
                actX,
                true,
                node->uiSize,
                theme,
                cornerReserve,
                &hovPartX
            );
            state.pan.x = -scrollX;
        } else {
            state.draggingScrollX = false;
        }
    }
    if (node->scroll) {
        node->scroll->hoveredY = hovY || hudConsumed;
        node->scroll->activeY = actY;
        node->scroll->hoveredX = hovX;
        node->scroll->activeX = actX;
        node->scroll->partHoveredY = hovPartY;
        node->scroll->partHoveredX = hovPartX;
        node->scroll->partPressedY = state.draggingScrollY ? keel::to_underlying(ScrollbarPart::Thumb) : 0u;
        node->scroll->partPressedX = state.draggingScrollX ? keel::to_underlying(ScrollbarPart::Thumb) : 0u;
    }

    const bool scrollbarBusy = hovY || actY || hovX || actX;

    // 3. Unified Viewport Camera Navigation (2-finger pinch/pan, cursor wheel zoom & keyboard zoom shortcuts)
    if (!hudConsumed) {
        const ZoomInputResult zr = InteractZoom(ctx, node->id, vp, state.zoom, {
            .minZoom = opts.minZoom,
            .maxZoom = opts.maxZoom,
            .defaultZoom = 1.0f,
            .step = opts.zoomStep,
            .mode = ZoomStepMode::Exponential,
            .wheelRequiresPrimary = false,
            .allowZoom = opts.zoomable,
            .enablePinch = opts.zoomable || opts.pannable,
            .enableWheel = opts.zoomable,
            .enableKeyActions = opts.zoomable,
            .hovered = insideVp,
            .focused = ctx.IsFocused(node->id)
        });
        if (zr.activePinch) {
            state.pointerDown = false;
            state.panning = false;
        }
        if (opts.pannable && zr.panChanged) {
            state.pan = state.pan + zr.panDelta;
            state.cameraModifiedByInput = true;
        }
        if (zr.resetTriggered) {
            if (ResolveWorldBounds(opts).has_value()) {
                ApplyInitialFit(state, opts, vp, theme);
            } else {
                state.pan = ZoomPanAroundFocal(state.pan, vp, zr.focalPos, zr.prevZoom, zr.zoom);
                state.zoom = zr.zoom;
            }
            state.cameraModifiedByInput = true;
        } else if (zr.zoomChanged) {
            state.pan = ZoomPanAroundFocal(state.pan, vp, zr.focalPos, zr.prevZoom, zr.zoom);
            state.zoom = zr.zoom;
            state.cameraModifiedByInput = true;
        }
    }

    const Vec2 mouseWorld = {
        (mousePos.x - vp.x - state.pan.x) / keel::max(0.0001f, state.zoom * s),
        (mousePos.y - vp.y - state.pan.y) / keel::max(0.0001f, state.zoom * s)
    };

    // 4a. Item drag: one-frame flags reset, then follow / release / cancel, then press on a draggable item.
    // Runs before the body so SceneItemScope sees this frame's pointer (no lag).
    state.dragStartedKey = 0;
    state.dragEndedKey = 0;
    state.dragCanceled = false;
    if (state.draggedItemKey != 0) {
        const bool canceled = ctx.ConsumeAction(KeyAction::Cancel);
        if (canceled || !mouseDown) {
            const Vec2 moved = mousePos - state.dragStartMouse;
            if (!canceled && keel::abs(moved.x) < 3.5f && keel::abs(moved.y) < 3.5f) {
                state.dragClickKey = state.draggedItemKey;
            }
            state.dragEndedKey = state.draggedItemKey;
            state.dragCanceled = canceled;
            state.draggedItemKey = 0;
            if (ctx.GetActiveId() == node->id) {
                ctx.SetActiveId(Id::Null());
            }
        } else {
            state.dragCurrentWorld = mouseWorld;
        }
        ctx.RequestRepaint(2);
    }
    bool dragPressed = false;
    if (!hudConsumed && !scrollbarBusy && insideVp && mouseClicked && !mods.shift &&
        state.draggedItemKey == 0 && state.hoveredDraggableKey != 0) {
        state.draggedItemKey = state.hoveredDraggableKey;
        state.dragStartedKey = state.draggedItemKey;
        state.dragStartWorld = mouseWorld;
        state.dragCurrentWorld = mouseWorld;
        state.dragStartMouse = mousePos;
        state.pointerDown = false;
        state.panning = false;
        ctx.SetActiveId(node->id);
        ctx.RequestRepaint(2);
        dragPressed = true;
    }

    // 4. Pointer Press & Active Drag-to-Pan / Marquee Box Update
    if (!dragPressed && !hudConsumed && !scrollbarBusy && insideVp && mouseClicked) {
        if (opts.selectableItems && mods.shift) {
            state.boxSelecting = true;
            state.boxSelectStartWorld = mouseWorld;
            state.boxSelectCurrentWorld = mouseWorld;
            ctx.SetActiveId(node->id);
            ctx.RequestRepaint(2);
        } else {
            state.pointerDown = true;
            state.panning = false;
            state.panStartMouse = mousePos;
            state.panStartOffset = state.pan;
            ctx.SetActiveId(node->id);
        }
    }

    if (state.boxSelecting && mouseDown) {
        ctx.ClaimTouchDrag();
        state.boxSelectCurrentWorld = mouseWorld;
        ctx.RequestRepaint(2);
    } else if (state.pointerDown && mouseDown) {
        const Vec2 delta = mousePos - state.panStartMouse;
        if (!state.panning && opts.pannable && (keel::abs(delta.x) >= 3.5f || keel::abs(delta.y) >= 3.5f)) {
            state.panning = true;
        }
        if (state.panning) {
            ctx.ClaimTouchDrag();
            const Vec2 newPan = state.panStartOffset + delta;
            if (keel::abs(newPan.x - state.pan.x) > 0.01f || keel::abs(newPan.y - state.pan.y) > 0.01f) {
                state.cameraModifiedByInput = true;
            }
            state.pan = newPan;
            ctx.RequestRepaint(2);
        }
    }

    ClampCameraToWorld(state, opts, vp, theme);
    state.cameraModifiedByInput =
        (keel::abs(state.zoom - preInputZoom) > 0.0001f) ||
        (keel::abs(state.pan.x - preInputPan.x) > 0.01f) ||
        (keel::abs(state.pan.y - preInputPan.y) > 0.01f);
    state.preUpdateHudConsumed = hudConsumed;
    state.preUpdateScrollbarBusy = scrollbarBusy;
}

} // namespace

SceneScope detail::Scene::Open(
    Context& ctx,
    const SceneOptions& opts,
    keel::CallSite loc
) {
    return OpenWithId(ctx, ctx.MakeChildId(loc), opts);
}

namespace {

SceneScope OpenSceneNodeImpl(
    Context& ctx,
    Id id,
    const SceneOptions& opts,
    bool preUpdateCamera
) {
    const SceneOptions& optsCopy = opts;
    const UiSize activeSize = optsCopy.size;
    auto& state = ctx.GetOrCreatePersistentState<SceneState>(id);

    Node* node = ctx.CreateNode(NodeType::Scene, id, optsCopy.disabled);
    node->direction = FlexDirection::Column;
    node->clipChildren = true;
    node->uiSize = activeSize;
    node->scroll = ctx.AllocPayload<ScrollData>();
    node->scroll->orientation = Orientation::Both;
    node->scroll->solverManaged = false;

    auto* payload = ctx.AllocPayload<ScenePayload>();
    payload->opts = optsCopy;
    payload->opts.tooltip = ctx.AllocText(optsCopy.tooltip);   // read in Update, after the caller's string is gone
    payload->fitLabel = ctx.AllocString(ctx.GetStrings().fit.empty() ? keel::StringRef("Fit") : ctx.GetStrings().fit);
    payload->state = &state;
    payload->drawCmds.bind_arena(ctx.GetArena());
    payload->items.bind_arena(ctx.GetArena());
    node->SetPayload(payload);

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& th) noexcept -> Vec2 {
        const auto* p = n->As<ScenePayload>();
        if (!p) return {0.0f, 0.0f};
        return detail::Scene::Measure(p->opts, n->uiSize, canvas, th, availableWidth);
    };
    static constexpr PanelHooks kSceneHooks{
        .contentClip = [](const Node* n, const UiTheme& th) -> Rect { return detail::Scene::GetViewportRect(n, nullptr, th); },
        .update = &detail::Scene::Update
    };
    node->panelHooks = &kSceneHooks;
    node->renderFn = &detail::Scene::RenderBackgroundAndWorld;
    node->postRenderFn = &detail::Scene::RenderOverlays;

    constexpr keel::f32 kDefaultSceneMinHeightDp = 220.0f;
    const keel::f32 effMinHeightDp = optsCopy.height.IsFixed()
        ? optsCopy.height.Dp()
        : optsCopy.minHeight.value_or(kDefaultSceneMinHeightDp);
    if (node->parent && node->parent->type == NodeType::Element) {
        Control::SetupNode(
            ctx,
            node,
            ControlSpec{
                .width = optsCopy.width,
                .height = optsCopy.height,
                .defaultWidthMode = SizeMode::Stretch,
                .defaultHeightMode = SizeMode::Stretch,
                .minHeight = effMinHeightDp,
                .defaultLayout = ElementLayout::Top
            }
        );
    } else {
        node->widthMode = Control::ResolveWidthMode(ctx, optsCopy.width, SizeMode::Stretch);
        if (optsCopy.width.IsFixed()) {
            node->widthMode = SizeMode::Fixed;
            node->fixedWidth = optsCopy.width.Dp();
        }
        node->heightMode = Control::ResolveHeightMode(optsCopy.height, SizeMode::Stretch);
        if (optsCopy.height.IsFixed()) {
            node->fixedHeight = optsCopy.height.Dp();
        }
        node->minHeight = effMinHeightDp;
        node->flexGrow = Control::ResolveFlexGrow(node->parent, optsCopy.width, optsCopy.height, 1.0f);
    }

    bool inScrollableAncestor = false;
    for (const Node* anc = node->parent; anc != nullptr; anc = anc->parent) {
        if (anc->IsSolverScrollable()) {
            inScrollableAncestor = true;
            break;
        }
    }
    Rect prevBounds = inScrollableAncestor ? ctx.GetPrevUnclippedBounds(id) : ctx.GetPrevFrameBounds(id);
    if (prevBounds.w <= 1.0f || prevBounds.h <= 1.0f) {
        prevBounds = ctx.GetPrevUnclippedBounds(id);
    }
    if (prevBounds.w <= 1.0f || prevBounds.h <= 1.0f) {
        prevBounds = ctx.GetParentPrevFrameBounds();
    }
    if (prevBounds.w <= 1.0f || prevBounds.h <= 1.0f) {
        if (state.lastViewport.w > 1.0f && state.lastViewport.h > 1.0f) {
            prevBounds = state.lastViewport;
        }
    }
    const Rect prevVp = prevBounds;
    payload->openViewport = prevVp;

    // Eagerly update camera pan & zoom before SceneScope body runs so GetVisibleWorldRect() and GetZoom() have zero 1-frame lag!
    state.preUpdatedCamera = false;
    if (preUpdateCamera && prevVp.w > 1.0f && prevVp.h > 1.0f) {
        UpdateSceneCameraTransform(ctx, node, payload, prevVp, ctx.GetTheme());
        state.preUpdatedCamera = true;
    }

    node->visualHash = keel::hash_args(
        optsCopy.worldSize.has_value() ? optsCopy.worldSize->x : 0.0f,
        optsCopy.worldSize.has_value() ? optsCopy.worldSize->y : 0.0f,
        optsCopy.worldBounds.has_value() ? optsCopy.worldBounds->x : 0.0f,
        optsCopy.worldBounds.has_value() ? optsCopy.worldBounds->y : 0.0f,
        optsCopy.worldBounds.has_value() ? optsCopy.worldBounds->w : 0.0f,
        optsCopy.worldBounds.has_value() ? optsCopy.worldBounds->h : 0.0f,
        optsCopy.fitPadding.left,
        optsCopy.fitPadding.top,
        optsCopy.fitPadding.right,
        optsCopy.fitPadding.bottom,
        keel::as<keel::u8>(optsCopy.initialFit),
        keel::as<keel::u8>(optsCopy.backgroundStyle),
        optsCopy.gridStep,
        optsCopy.background,
        optsCopy.border,
        optsCopy.width,
        optsCopy.height,
        optsCopy.showScrollbars,
        optsCopy.showControls,
        optsCopy.showZoomPercent,
        optsCopy.inspectorPlacement,
        optsCopy.inspectorOffset.x,
        optsCopy.inspectorOffset.y,
        state.zoom,
        state.pan.x,
        state.pan.y,
        state.hoveredHudBtn,
        state.hoveredItemKey,
        state.selectedItemKeys.size(),
        state.boxSelecting,
        state.boxSelectCurrentWorld.x,
        state.boxSelectCurrentWorld.y,
        activeSize,
        node->disabled
    );

    ctx.FinishContainer(node);
    return SceneScope(&ctx, node, payload, prevVp);
}

} // namespace

SceneScope detail::Scene::OpenWithId(
    Context& ctx,
    Id id,
    const SceneOptions& opts
) {
    return OpenSceneNodeImpl(ctx, id, opts, true);
}

void detail::Scene::SetDeferredPaint(
    SceneScope& scope,
    PaintThunk invoke,
    void* userData,
    DestroyThunk destroy,
    const Zone* zone
) noexcept {
    Node* node = scope.GetNode();
    if (!node) {
        if (destroy) destroy(userData);
        return;
    }
    auto* payload = node->As<ScenePayload>();
    if (!payload) {
        if (destroy) destroy(userData);
        return;
    }
    if (payload->paintDestroy) {
        payload->paintDestroy(payload->paintData);
    }
    payload->paintInvoke = invoke;
    payload->paintData = userData;
    payload->paintDestroy = destroy;
    payload->paintZone = (zone != nullptr) ? zone : node->zone;
}

Response detail::Scene::OpenDeferredWithId(
    Context& ctx,
    Id explicitId,
    const SceneOptions& opts,
    PaintThunk invoke,
    void* userData,
    DestroyThunk destroy
) {
    SceneScope scope = OpenSceneNodeImpl(ctx, explicitId, opts, false);
    SetDeferredPaint(scope, invoke, userData, destroy, ctx.GetZone());
    const Response res = scope.GetResponse();
    scope.Close();
    return res;
}

Rect detail::Scene::GetViewportRect(const Node* node, ICanvas* /*canvas*/, const UiTheme& /*theme*/) noexcept {
    if (!node) return {};
    return node->computedRect;
}

Vec2 detail::Scene::Measure(
    const SceneOptions& opts,
    UiSize /*size*/,
    ICanvas* /*canvas*/,
    const UiTheme& theme,
    keel::f32 availableWidth
) {
    return ComputeSceneControlSize(opts, theme, availableWidth);
}

void detail::Scene::Update(Context& ctx, Node* node) {
    if (!node || !node->id.IsValid()) return;
    auto* payload = node->As<ScenePayload>();
    if (!payload || !payload->state) return;

    SceneState& state = *payload->state;
    const SceneOptions& opts = payload->opts;

    const UiTheme& theme = node->GetTheme(ctx.GetTheme());
    const Rect vp = GetViewportRect(node, nullptr, theme);
    if (vp.w <= 1.0f || vp.h <= 1.0f) {
        state.clickedItemKey = 0;
        state.backgroundClicked = false;
        if (payload->paintDestroy) {
            payload->paintDestroy(payload->paintData);
            payload->paintDestroy = nullptr;
        }
        payload->paintInvoke = nullptr;
        return;
    }

    const bool hasDeferredPaint = (payload->paintInvoke != nullptr);
    if (!state.preUpdatedCamera) {
        UpdateSceneCameraTransform(ctx, node, payload, vp, theme);
        if (!hasDeferredPaint) {
            ctx.InvalidateRect(node->computedRect);
            ctx.RequestRepaint(2);
        }
    } else {
        if (keel::abs(vp.w - payload->openViewport.w) > 1.0f || keel::abs(vp.h - payload->openViewport.h) > 1.0f) {
            if (!opts.pannable && !opts.zoomable && ResolveWorldBounds(opts).has_value() && !state.pendingCenterWorld.has_value()) {
                ApplyInitialFit(state, opts, vp, theme);
            }
            if (!hasDeferredPaint) {
                ctx.InvalidateRect(node->computedRect);
                ctx.RequestRepaint(2);
            }
        }
        ClampCameraToWorld(state, opts, vp, theme);
    }
    state.lastViewport = vp;

    if (hasDeferredPaint) {
        payload->openViewport = vp;
        {
            Context::ScopedResolvedZone paintZoneGuard(ctx, payload->paintZone != nullptr ? payload->paintZone : node->zone);
            SceneScope paintScope(&ctx, node, payload, vp, false);
            payload->paintInvoke(payload->paintData, paintScope);
        }
        if (payload->paintDestroy) {
            payload->paintDestroy(payload->paintData);
            payload->paintDestroy = nullptr;
        }
        payload->paintInvoke = nullptr;
        payload->paintZone = nullptr;
    }

    state.clickedItemKey = 0;
    state.backgroundClicked = false;

    if (node->disabled) return;

    const keel::f32 s = 1.0f;
    const Vec2 mousePos = ctx.GetMousePos();
    const bool notOccluded = !ctx.IsMouseOccluded(node->id, mousePos);
    const bool insideVp = ctx.IsRectHovered(node->id, vp);
    const bool mouseDown = ctx.IsMouseDown();
    const KeyModifiers mods = ctx.GetKeyModifiers();
    const bool hudConsumed = state.preUpdateHudConsumed;
    const bool scrollbarBusy = state.preUpdateScrollbarBusy;

    const bool hasWorld = opts.worldSize.has_value() && opts.worldSize->x > 0.0f && opts.worldSize->y > 0.0f;
    const keel::f32 worldScreenW = hasWorld ? (opts.worldSize->x * s * state.zoom) : 0.0f;
    const keel::f32 worldScreenH = hasWorld ? (opts.worldSize->y * s * state.zoom) : 0.0f;

    const Vec2 mouseWorld = {
        (mousePos.x - vp.x - state.pan.x) / keel::max(0.0001f, state.zoom * s),
        (mousePos.y - vp.y - state.pan.y) / keel::max(0.0001f, state.zoom * s)
    };

    // Spatial Hit-Testing for SceneItems (smallest-area / topmost priority)
    const keel::u64 prevHoveredKey = state.hoveredItemKey;
    state.hoveredItemKey = 0;
    state.hoveredDraggableKey = 0;
    bool anyDraggable = false;
    for (const SceneItemInfo& item : payload->items) {
        anyDraggable = anyDraggable || item.draggable;
    }
    if (state.draggedItemKey != 0) {
        state.hoveredItemKey = state.draggedItemKey;   // the dragged item stays "under the pointer"
    } else if ((opts.selectableItems || anyDraggable) && insideVp && !hudConsumed && !scrollbarBusy &&
               !state.panning && !state.boxSelecting) {
        const keel::f32 worldHitPad = (3.5f * s) / keel::max(0.0001f, state.zoom * s);
        keel::f32 bestArea = 1e30f;

        for (const SceneItemInfo& item : payload->items) {
            const bool hittable = item.draggable || (opts.selectableItems && item.selectable);
            if (!hittable || item.worldBounds.w <= 0.0f || item.worldBounds.h <= 0.0f) {
                continue;
            }
            const Rect hitBox(
                item.worldBounds.x - worldHitPad,
                item.worldBounds.y - worldHitPad,
                item.worldBounds.w + worldHitPad * 2.0f,
                item.worldBounds.h + worldHitPad * 2.0f
            );
            if (hitBox.Contains(mouseWorld)) {
                const keel::f32 area = item.worldBounds.Area();
                if (area <= bestArea * 1.05f) {
                    bestArea = area;
                    state.hoveredItemKey = item.key;
                    state.hoveredDraggableKey = item.draggable ? item.key : 0;
                }
            }
        }
    }
    if (state.hoveredItemKey != prevHoveredKey) {
        ctx.RequestRepaint(2);
    }
    if (state.draggedItemKey != 0 || state.hoveredDraggableKey != 0) {
        ctx.SetCursor(CursorType::Move);
    }
    // A draggable item pressed and released in place is a click (selects like any item)
    if (state.dragClickKey != 0) {
        state.clickedItemKey = state.dragClickKey;
        if (opts.selectableItems) {
            for (const SceneItemInfo& item : payload->items) {
                if (item.key == state.dragClickKey && item.selectable) {
                    if (!mods.IsPrimary()) state.selectedItemKeys.clear();
                    if (!state.IsSelected(item.key)) state.selectedItemKeys.push_back(item.key);
                }
            }
        }
        state.dragClickKey = 0;
        ctx.RequestRepaint(2);
    }
    // Tooltip: hovered item's own, else the scene's (not while dragging or panning)
    if (insideVp && notOccluded && state.draggedItemKey == 0 && !state.panning && !state.boxSelecting) {
        const SceneItemInfo* hov = nullptr;
        for (const SceneItemInfo& item : payload->items) {
            if (item.key != 0 && item.key == state.hoveredItemKey) hov = &item;
        }
        if (hov && !hov->tooltip.text.empty()) {
            const Rect wb = hov->worldBounds;
            const keel::f32 ws = keel::max(0.0001f, state.zoom * s);
            ctx.SetTooltip(hov->tooltip, Rect(vp.x + state.pan.x + wb.x * ws, vp.y + state.pan.y + wb.y * ws,
                                               wb.w * ws, wb.h * ws));
        } else if (!opts.tooltip.text.empty()) {
            ctx.SetTooltip(opts.tooltip, vp);
        }
    }

    // Complete Marquee Box Selection or Click-to-Select on mouse button release
    if (state.boxSelecting && !mouseDown) {
        const keel::f32 x1 = keel::min(state.boxSelectStartWorld.x, state.boxSelectCurrentWorld.x);
        const keel::f32 y1 = keel::min(state.boxSelectStartWorld.y, state.boxSelectCurrentWorld.y);
        const keel::f32 x2 = keel::max(state.boxSelectStartWorld.x, state.boxSelectCurrentWorld.x);
        const keel::f32 y2 = keel::max(state.boxSelectStartWorld.y, state.boxSelectCurrentWorld.y);
        const Rect marquee(x1, y1, x2 - x1, y2 - y1);

        if (!mods.IsPrimary()) {
            state.selectedItemKeys.clear();
        }
        if (marquee.w > 1.0f || marquee.h > 1.0f) {
            for (const SceneItemInfo& item : payload->items) {
                if (item.selectable && item.worldBounds.Intersects(marquee)) {
                    if (!state.IsSelected(item.key)) {
                        state.selectedItemKeys.push_back(item.key);
                    }
                }
            }
        }
        state.boxSelecting = false;
        if (ctx.GetActiveId() == node->id) {
            ctx.SetActiveId(Id::Null());
        }
        ctx.RequestRepaint(2);
    } else if (state.pointerDown && !mouseDown) {
        if (!state.panning && opts.selectableItems) {
            if (state.hoveredItemKey != 0) {
                state.clickedItemKey = state.hoveredItemKey;
                if (mods.IsPrimary()) {
                    bool removed = false;
                    for (keel::usize i = 0; i < state.selectedItemKeys.size(); ++i) {
                        if (state.selectedItemKeys[i] == state.hoveredItemKey) {
                            state.selectedItemKeys.remove_at(i);
                            removed = true;
                            break;
                        }
                    }
                    if (!removed) {
                        state.selectedItemKeys.push_back(state.hoveredItemKey);
                    }
                } else {
                    state.selectedItemKeys.clear();
                    state.selectedItemKeys.push_back(state.hoveredItemKey);
                }
            } else if (!mods.IsPrimary()) {
                state.selectedItemKeys.clear();
                state.backgroundClicked = true;
            }
            ctx.RequestRepaint(2);
        } else if (!state.panning && state.hoveredItemKey == 0 && !mods.IsPrimary()) {
            state.backgroundClicked = true;
            ctx.RequestRepaint(2);
        }
        state.pointerDown = false;
        state.panning = false;
        if (ctx.GetActiveId() == node->id) {
            ctx.SetActiveId(Id::Null());
        }
    }

    // Sync current-frame item flags and visualHash so rendering & damage tracking are immediate
    keel::u64 selHash = 0;
    for (keel::u64 k : state.selectedItemKeys) {
        keel::hash_append(selHash, k);
    }
    for (SceneItemInfo& item : payload->items) {
        item.hovered = (item.key != 0 && item.key == state.hoveredItemKey);
        item.selected = state.IsSelected(item.key);
        item.clicked = (item.key != 0 && item.key == state.clickedItemKey);
    }

    ClampCameraToWorld(state, opts, vp, theme);

    keel::hash_append(node->visualHash,
        payload->openViewport.w,
        payload->openViewport.h,
        payload->drawCmds.size(),
        payload->contentHash,
        payload->items.size(),
        state.draggedItemKey,
        state.zoom,
        state.pan.x,
        state.pan.y,
        state.hoveredHudBtn,
        state.hoveredItemKey,
        selHash,
        state.boxSelecting,
        state.boxSelectCurrentWorld.x,
        state.boxSelectCurrentWorld.y
    );

    if (node->scroll) {
        node->scroll->contentSize = { worldScreenW, worldScreenH };
        node->scroll->offset = { keel::max(0.0f, -state.pan.x), keel::max(0.0f, -state.pan.y) };
    }
}

void detail::Scene::RenderBackgroundAndWorld(
    const Node* node,
    ICanvas& canvas,
    const UiTheme& theme
) {
    if (!node) return;
    const auto* payload = node->As<ScenePayload>();
    if (!payload || !payload->state) return;

    const SceneOptions& opts = payload->opts;
    const SceneState& state = *payload->state;

    const Rect vp = node->computedRect;
    if (vp.w <= 0.0f || vp.h <= 0.0f) return;

    const bool isSunken = (opts.border.width > 0.0f);
    const Color defaultBg = isSunken ? theme.palette.inputBackground : theme.palette.surface;
    const keel::f32 rad = opts.border.radius.has_value() ? *opts.border.radius : 0.0f;
    const Color bgCol = opts.background.IsBackgroundEnabled(true)
        ? theme.ResolveColor(opts.background, false, false, node->disabled, defaultBg)
        : Color::Transparent();

    // 1. Render Background Pattern
    if (opts.backgroundStyle == SceneBackground::Checkerboard) {
        detail::Image::DrawCheckerboard(canvas, vp, rad, theme, 12.0f);
    } else if (bgCol.a > 0) {
        theme.Painter().DrawSurfaceBg(canvas, theme, SurfacePaintParams{
            .rect = vp,
            .role = isSunken ? SurfaceRole::Sunken : SurfaceRole::None,
            .radius = rad,
            .explicitRadius = opts.border.radius.has_value(),
            .bg = bgCol
        });
    }

    canvas.PushClip(vp.Inset(1.0f));

    const keel::f32 s = 1.0f;
    const keel::f32 worldScale = state.zoom * s;

    // Adaptive world-space coordinate grid (GridDots or GridLines)
    if ((opts.backgroundStyle == SceneBackground::GridDots || opts.backgroundStyle == SceneBackground::GridLines) && worldScale > 0.001f) {
        keel::f32 worldStep = keel::max(4.0f, opts.gridStep);
        while (worldStep * worldScale < 16.0f * s) worldStep *= 2.0f;
        while (worldStep * worldScale > 160.0f * s) worldStep *= 0.5f;

        const keel::f32 screenStep = worldStep * worldScale;
        const keel::f32 startX = vp.x + keel::fmod(state.pan.x, screenStep) - (state.pan.x < 0.0f ? 0.0f : screenStep);
        const keel::f32 startY = vp.y + keel::fmod(state.pan.y, screenStep) - (state.pan.y < 0.0f ? 0.0f : screenStep);
        const Color gridCol = theme.palette.borderSubtle.WithAlpha(130);

        if (opts.backgroundStyle == SceneBackground::GridLines) {
            for (keel::f32 x = startX; x <= vp.Right(); x += screenStep) {
                if (x >= vp.x) canvas.DrawLine({x, vp.y}, {x, vp.Bottom()}, gridCol, 1.0f);
            }
            for (keel::f32 y = startY; y <= vp.Bottom(); y += screenStep) {
                if (y >= vp.y) canvas.DrawLine({vp.x, y}, {vp.Right(), y}, gridCol, 1.0f);
            }
            // Highlight world axes (X=0, Y=0)
            const keel::f32 originX = vp.x + state.pan.x;
            const keel::f32 originY = vp.y + state.pan.y;
            const Color axisCol = theme.palette.accent.WithAlpha(110);
            if (originX >= vp.x && originX <= vp.Right()) {
                canvas.DrawLine({originX, vp.y}, {originX, vp.Bottom()}, axisCol, 1.5f);
            }
            if (originY >= vp.y && originY <= vp.Bottom()) {
                canvas.DrawLine({vp.x, originY}, {vp.Right(), originY}, axisCol, 1.5f);
            }
        } else {
            const keel::f32 dotSize = keel::max(2.0f, 2.0f * s);
            for (keel::f32 y = startY; y <= vp.Bottom(); y += screenStep) {
                if (y < vp.y) continue;
                for (keel::f32 x = startX; x <= vp.Right(); x += screenStep) {
                    if (x < vp.x) continue;
                    canvas.DrawRect(Rect(x - dotSize * 0.5f, y - dotSize * 0.5f, dotSize, dotSize), gridCol);
                }
            }
        }
    }

    const keel::f64 vpX = keel::as<keel::f64>(vp.x);
    const keel::f64 vpY = keel::as<keel::f64>(vp.y);
    const keel::f64 panX = keel::as<keel::f64>(state.pan.x);
    const keel::f64 panY = keel::as<keel::f64>(state.pan.y);
    const keel::f64 wScale = keel::as<keel::f64>(worldScale);

    auto worldRectToScreen = [&](Rect wr) noexcept -> Rect {
        const keel::f64 x0 = vpX + panX + keel::as<keel::f64>(wr.x) * wScale;
        const keel::f64 y0 = vpY + panY + keel::as<keel::f64>(wr.y) * wScale;
        const keel::f64 x1 = vpX + panX + (keel::as<keel::f64>(wr.x) + keel::as<keel::f64>(wr.w)) * wScale;
        const keel::f64 y1 = vpY + panY + (keel::as<keel::f64>(wr.y) + keel::as<keel::f64>(wr.h)) * wScale;
        return Rect(
            keel::as<keel::f32>(x0),
            keel::as<keel::f32>(y0),
            keel::as<keel::f32>(x1 - x0),
            keel::as<keel::f32>(y1 - y0)
        );
    };

    auto worldRectToSnappedScreen = [&](Rect wr) noexcept -> Rect {
        const keel::f64 x0 = keel::round(vpX + panX + keel::as<keel::f64>(wr.x) * wScale);
        const keel::f64 y0 = keel::round(vpY + panY + keel::as<keel::f64>(wr.y) * wScale);
        const keel::f64 x1 = keel::round(vpX + panX + (keel::as<keel::f64>(wr.x) + keel::as<keel::f64>(wr.w)) * wScale);
        const keel::f64 y1 = keel::round(vpY + panY + (keel::as<keel::f64>(wr.y) + keel::as<keel::f64>(wr.h)) * wScale);
        return Rect(
            keel::as<keel::f32>(x0),
            keel::as<keel::f32>(y0),
            keel::as<keel::f32>(keel::max(0.0, x1 - x0)),
            keel::as<keel::f32>(keel::max(0.0, y1 - y0))
        );
    };

    auto blendColor = [](Color c, Color target, keel::f32 t) noexcept -> Color {
        if (c.a == 0) return c;
        return Color(
            keel::as<keel::u8>(keel::clamp(keel::round_i32(c.r + (target.r - c.r) * t), 0, 255)),
            keel::as<keel::u8>(keel::clamp(keel::round_i32(c.g + (target.g - c.g) * t), 0, 255)),
            keel::as<keel::u8>(keel::clamp(keel::round_i32(c.b + (target.b - c.b) * t), 0, 255)),
            c.a
        );
    };

    const Color accentCol = theme.palette.accent;
    const keel::f32 boxPad = 4.0f * s;

    // 2. Render subtle backdrop glow under hovered/selected SceneItems
    for (const SceneItemInfo& item : payload->items) {
        if (!item.showSelectionFrame || (!item.hovered && !item.selected) || item.worldBounds.w <= 0.0f || item.worldBounds.h <= 0.0f) {
            continue;
        }
        const Rect sr = worldRectToScreen(item.worldBounds);
        const Rect halo(sr.x - boxPad, sr.y - boxPad, sr.w + boxPad * 2.0f, sr.h + boxPad * 2.0f);
        if (halo.Intersects(vp)) {
            canvas.DrawRoundRect(halo, 3.0f * s, accentCol.WithAlpha(item.selected ? 34 : 18));
        }
    }

    // 3. Execute recorded world-space draw commands (with automatic SceneItem tinting)
    const bool scaleStroke = opts.scaleStrokeWithZoom.value_or(!opts.worldBounds.has_value());
    const keel::f32 strokeScale = scaleStroke ? worldScale : s;
    const keel::i32 itemCount = keel::as<keel::i32>(payload->items.size());
    keel::Array<ColoredVertex2D> screenTriScratch;
    for (const SceneDrawCmd& cmd : payload->drawCmds) {
        const SceneItemInfo* owner = (cmd.itemIndex >= 0 && cmd.itemIndex < itemCount)
            ? &payload->items[keel::as<keel::usize>(cmd.itemIndex)]
            : nullptr;
        const bool isSel = owner && owner->selected;
        const bool isHov = owner && owner->hovered && !isSel;
        const keel::f32 tintFactor = isSel ? 1.0f : (isHov ? 0.72f : 0.0f);
        const keel::f32 strokeBoost = isSel ? 1.25f : (isHov ? 1.12f : 1.0f);

        switch (cmd.type) {
            case SceneDrawCmd::Type::Image: {
                const Rect dst = (cmd.radius <= 0.0f) ? worldRectToSnappedScreen(cmd.rect) : worldRectToScreen(cmd.rect);
                if (dst.Intersects(vp)) {
                    canvas.DrawImage(cmd.textOrSource, dst, cmd.radius * state.zoom, cmd.opacity);
                }
                break;
            }
            case SceneDrawCmd::Type::Pixels: {
                const Rect dst = (cmd.radius <= 0.0f) ? worldRectToSnappedScreen(cmd.rect) : worldRectToScreen(cmd.rect);
                if (dst.Intersects(vp) && !cmd.pixels.Empty()) {
                    if (cmd.cacheKey != 0u) {
                        canvas.DrawCachedPixels(cmd.cacheKey, cmd.contentVersion, cmd.pixels, dst, cmd.radius * state.zoom, cmd.opacity);
                    } else {
                        canvas.DrawPixels(cmd.pixels, dst, cmd.radius * state.zoom, cmd.opacity);
                    }
                }
                break;
            }
            case SceneDrawCmd::Type::CachedLayer: {
                const Rect dst = worldRectToSnappedScreen(cmd.rect);
                if (auto* rl = canvas.QueryRetainedLayerCanvas()) {
                    if (cmd.bakedDrawList != nullptr) {
                        keel::discard(rl->BakeCachedLayer(cmd.cacheKey, cmd.contentVersion, cmd.p1, *cmd.bakedDrawList));
                    }
                    if (dst.Intersects(vp) && dst.w > 0.0f && dst.h > 0.0f) {
                        if (cmd.strokeWidth > 1.0f) {
                            keel::discard(rl->DrawCachedLayerScaled(cmd.cacheKey, cmd.contentVersion, dst, cmd.strokeWidth));
                        } else {
                            keel::discard(rl->DrawCachedLayer(cmd.cacheKey, cmd.contentVersion, dst));
                        }
                    }
                } else if (cmd.bakedDrawList != nullptr && dst.Intersects(vp) && cmd.p1.x > 0.0f && cmd.p1.y > 0.0f) {
                    canvas.PushClip(dst);
                    canvas.PushTransform(Transform2D{dst.w / cmd.p1.x, dst.Pos()});
                    cmd.bakedDrawList->Replay(canvas);
                    canvas.PopTransform();
                    canvas.PopClip();
                }
                break;
            }
            case SceneDrawCmd::Type::Triangles: {
                if (!cmd.triVertices.empty() && worldRectToScreen(cmd.rect).Intersects(vp)) {
                    const keel::usize n = cmd.triVertices.size();
                    screenTriScratch.resize(n);
                    for (keel::usize i = 0u; i < n; ++i) {
                        const ColoredVertex2D& v = cmd.triVertices[i];
                        screenTriScratch[i] = ColoredVertex2D{
                            Vec2{
                                vp.x + state.pan.x + v.pos.x * worldScale,
                                vp.y + state.pan.y + v.pos.y * worldScale
                            },
                            (tintFactor > 0.0f) ? blendColor(v.color, accentCol, tintFactor * 0.5f) : v.color
                        };
                    }
                    canvas.DrawTriangles(screenTriScratch.as_ref());
                }
                break;
            }
            case SceneDrawCmd::Type::Rect: {
                const Rect dst = worldRectToScreen(cmd.rect);
                if (dst.Intersects(vp)) {
                    const keel::f32 sw = (cmd.strokeWidth > 0.0f)
                        ? keel::max(0.75f, cmd.strokeWidth * strokeScale * strokeBoost)
                        : 0.0f;
                    Color fill = cmd.fill;
                    Color stroke = cmd.stroke;
                    if (tintFactor > 0.0f) {
                        if (cmd.strokeWidth > 0.0f && stroke.a > 0) {
                            stroke = blendColor(stroke, accentCol, tintFactor);
                        } else if (cmd.strokeWidth == 0.0f && fill.a > 0) {
                            fill = blendColor(fill, accentCol, tintFactor);
                        }
                    }
                    canvas.DrawRoundRect(dst, cmd.radius * worldScale, fill, stroke, sw);
                }
                break;
            }
            case SceneDrawCmd::Type::Line: {
                const Vec2 sp1 = {
                    vp.x + state.pan.x + cmd.p1.x * worldScale,
                    vp.y + state.pan.y + cmd.p1.y * worldScale
                };
                const Vec2 sp2 = {
                    vp.x + state.pan.x + cmd.p2.x * worldScale,
                    vp.y + state.pan.y + cmd.p2.y * worldScale
                };
                const Color col = (tintFactor > 0.0f) ? blendColor(cmd.fill, accentCol, tintFactor) : cmd.fill;
                canvas.DrawLine(sp1, sp2, col, keel::max(0.75f, cmd.strokeWidth * strokeScale * strokeBoost));
                break;
            }
            case SceneDrawCmd::Type::Arc: {
                const Rect dst = worldRectToScreen(cmd.rect);
                if (dst.Intersects(vp)) {
                    const Vec2 sc{
                        vp.x + state.pan.x + cmd.p1.x * worldScale,
                        vp.y + state.pan.y + cmd.p1.y * worldScale
                    };
                    const Color col = (tintFactor > 0.0f) ? blendColor(cmd.fill, accentCol, tintFactor) : cmd.fill;
                    const keel::f32 sw = keel::max(0.75f, cmd.strokeWidth * strokeScale * strokeBoost);
                    canvas.DrawArc(sc, cmd.radius * worldScale, cmd.p2.x, cmd.p2.y, col, sw, /*roundCaps=*/true);
                }
                break;
            }
            case SceneDrawCmd::Type::Triangle: {
                const Vec2 sp1 = {
                    vp.x + state.pan.x + cmd.p1.x * worldScale,
                    vp.y + state.pan.y + cmd.p1.y * worldScale
                };
                const Vec2 sp2 = {
                    vp.x + state.pan.x + cmd.p2.x * worldScale,
                    vp.y + state.pan.y + cmd.p2.y * worldScale
                };
                const Vec2 sp3 = {
                    vp.x + state.pan.x + cmd.p3.x * worldScale,
                    vp.y + state.pan.y + cmd.p3.y * worldScale
                };
                const keel::f32 sw = (cmd.strokeWidth > 0.0f)
                    ? keel::max(0.75f, cmd.strokeWidth * strokeScale * strokeBoost)
                    : 0.0f;
                const Color fill = (tintFactor > 0.0f) ? blendColor(cmd.fill, accentCol, tintFactor) : cmd.fill;
                const Color stroke = (tintFactor > 0.0f) ? blendColor(cmd.stroke, accentCol, tintFactor) : cmd.stroke;
                canvas.DrawTriangle(sp1, sp2, sp3, fill, stroke, sw);
                break;
            }
            case SceneDrawCmd::Type::Path: {
                const keel::f32 pad = keel::max(2.0f, cmd.pathPaint.strokeWidthPx * strokeScale);
                const Rect dst = worldRectToScreen(cmd.rect);
                const Rect paddedDst(dst.x - pad, dst.y - pad, dst.w + pad * 2.0f, dst.h + pad * 2.0f);
                if (paddedDst.Intersects(vp) && !cmd.pathVerbs.empty() && !cmd.pathPoints.empty()) {
                    VectorPath screenPath;
                    screenPath.Reserve(cmd.pathVerbs.size(), cmd.pathPoints.size());
                    for (PathVerb v : cmd.pathVerbs) {
                        screenPath.verbs.push_back(v);
                    }
                    for (Vec2 wp : cmd.pathPoints) {
                        screenPath.points.push_back({
                            vp.x + state.pan.x + wp.x * worldScale,
                            vp.y + state.pan.y + wp.y * worldScale
                        });
                    }
                    PathPaint effPaint = cmd.pathPaint;
                    if (tintFactor > 0.0f) {
                        if (effPaint.renderStroke && effPaint.strokeColor.a > 0) {
                            effPaint.strokeColor = blendColor(effPaint.strokeColor, accentCol, tintFactor);
                        }
                        if (effPaint.renderFill && effPaint.fillColor.a > 0) {
                            effPaint.fillColor = blendColor(effPaint.fillColor, accentCol, tintFactor * 0.5f);
                        }
                    }
                    if (effPaint.renderStroke && effPaint.strokeWidthPx > 0.0f) {
                        effPaint.strokeWidthPx = keel::max(0.75f, effPaint.strokeWidthPx * strokeScale * strokeBoost);
                    }
                    canvas.DrawPath(screenPath, effPaint);
                }
                break;
            }
            case SceneDrawCmd::Type::Text: {
                Vec2 sp = {
                    vp.x + state.pan.x + cmd.p1.x * worldScale + cmd.p2.x * s,
                    vp.y + state.pan.y + cmd.p1.y * worldScale + cmd.p2.y * s
                };
                const keel::f32 fs = cmd.scaleFontWithZoom
                    ? (cmd.fontSize * worldScale)
                    : cmd.fontSize;
                if (fs >= 2.2f) {
                    const Color col = (tintFactor > 0.0f) ? blendColor(cmd.fill, accentCol, tintFactor) : cmd.fill;
                    if (cmd.alignX != 0.0f || cmd.alignY != 0.0f) {
                        const Vec2 ts = canvas.MeasureTextStyled(cmd.textOrSource, fs, cmd.fontStyle);
                        const keel::f32 textH = (ts.y > 0.0f) ? ts.y : (fs * 1.18f);
                        sp.x -= ts.x * cmd.alignX;
                        sp.y -= textH * cmd.alignY;
                    }
                    canvas.DrawTextStyled(cmd.textOrSource, sp, fs, col, cmd.fontStyle, cmd.angleDeg);
                }
                break;
            }
            case SceneDrawCmd::Type::TextBox: {
                const Rect dst = worldRectToScreen(cmd.rect);
                if (dst.Intersects(vp)) {
                    const keel::f32 fs = cmd.scaleFontWithZoom
                        ? (cmd.fontSize * worldScale)
                        : cmd.fontSize;
                    if (fs >= 2.2f) {
                        const Color col = (tintFactor > 0.0f) ? blendColor(cmd.fill, accentCol, tintFactor) : cmd.fill;
                        if (keel::abs(cmd.angleDeg) <= 0.01f) {
                            canvas.DrawTextBoxStyled(cmd.textOrSource, dst, fs, col, cmd.fontStyle, cmd.alignX, cmd.alignY);
                        } else {
                            const Vec2 ts = canvas.MeasureTextStyled(cmd.textOrSource, fs, cmd.fontStyle);
                            const keel::f32 opticalH = fs * 1.18f;
                            if (keel::abs(cmd.angleDeg + 90.0f) < 1.0f) {
                                const keel::f32 tx = dst.x + (dst.w - opticalH) * cmd.alignX;
                                const keel::f32 ty = dst.y + ts.x + (dst.h - ts.x) * cmd.alignY;
                                canvas.DrawTextStyled(cmd.textOrSource, {tx, ty}, fs, col, cmd.fontStyle, cmd.angleDeg);
                            } else {
                                const keel::f32 tx = dst.x + (dst.w - ts.x) * cmd.alignX;
                                const keel::f32 ty = dst.y + (dst.h - opticalH) * cmd.alignY;
                                canvas.DrawTextStyled(cmd.textOrSource, {tx, ty}, fs, col, cmd.fontStyle, cmd.angleDeg);
                            }
                        }
                    }
                }
                break;
            }
        }
    }

    // 4. Render CAD Selection & Hover Frames with Corner Grips
    const keel::f32 gripSz = 4.5f * s;
    const keel::f32 halfGrip = gripSz * 0.5f;
    for (const SceneItemInfo& item : payload->items) {
        if (!item.showSelectionFrame || (!item.hovered && !item.selected) || item.worldBounds.w <= 0.0f || item.worldBounds.h <= 0.0f) {
            continue;
        }
        const Rect sr = worldRectToScreen(item.worldBounds);
        const Rect frame(sr.x - boxPad, sr.y - boxPad, sr.w + boxPad * 2.0f, sr.h + boxPad * 2.0f);
        if (!frame.Intersects(vp)) continue;

        if (item.selected) {
            canvas.DrawRoundRect(frame, 2.0f * s, Color::Transparent(), accentCol, 1.5f * s);
            const Vec2 corners[4] = {
                {frame.x, frame.y},
                {frame.Right(), frame.y},
                {frame.x, frame.Bottom()},
                {frame.Right(), frame.Bottom()}
            };
            for (const Vec2& c : corners) {
                canvas.DrawRoundRect(
                    Rect(c.x - halfGrip, c.y - halfGrip, gripSz, gripSz),
                    1.0f,
                    accentCol,
                    theme.palette.surfaceElevated,
                    1.0f
                );
            }
        } else if (item.hovered) {
            canvas.DrawRoundRect(frame, 3.0f * s, Color::Transparent(), accentCol.WithAlpha(165), 1.0f * s);
        }
    }

    // 5. Render Shift+Drag Marquee Selection Box
    if (state.boxSelecting) {
        const keel::f32 wx1 = keel::min(state.boxSelectStartWorld.x, state.boxSelectCurrentWorld.x);
        const keel::f32 wy1 = keel::min(state.boxSelectStartWorld.y, state.boxSelectCurrentWorld.y);
        const keel::f32 wx2 = keel::max(state.boxSelectStartWorld.x, state.boxSelectCurrentWorld.x);
        const keel::f32 wy2 = keel::max(state.boxSelectStartWorld.y, state.boxSelectCurrentWorld.y);
        const Rect mScreen = worldRectToScreen(Rect(wx1, wy1, wx2 - wx1, wy2 - wy1));
        if (mScreen.w > 1.0f || mScreen.h > 1.0f) {
            canvas.DrawRoundRect(mScreen, 2.0f * s, accentCol.WithAlpha(35), accentCol, 1.5f * s);
        }
    }

    canvas.PopClip();
}

void detail::Scene::RenderOverlays(
    const Node* node,
    ICanvas& canvas,
    const UiTheme& theme
) {
    if (!node) return;
    const auto* payload = node->As<ScenePayload>();
    if (!payload || !payload->state) return;

    const SceneOptions& opts = payload->opts;
    const SceneState& state = *payload->state;
    const Rect vp = GetViewportRect(node, &canvas, theme);
    if (vp.w <= 0.0f || vp.h <= 0.0f) return;

    const keel::f32 s = 1.0f;
    const bool hasWorld = opts.worldSize.has_value() && opts.worldSize->x > 0.0f && opts.worldSize->y > 0.0f;
    const keel::f32 worldScreenW = hasWorld ? (opts.worldSize->x * s * state.zoom) : 0.0f;
    const keel::f32 worldScreenH = hasWorld ? (opts.worldSize->y * s * state.zoom) : 0.0f;
    const bool showVScroll = opts.showScrollbars && hasWorld && (worldScreenH > vp.h + 0.5f);
    const bool showHScroll = opts.showScrollbars && hasWorld && (worldScreenW > vp.w + 0.5f);
    const ScrollbarMetrics& sm = theme.GetScrollbar(node->uiSize);
    const keel::f32 cornerReserve = (showVScroll && showHScroll) ? (sm.trackWidth + sm.margin) : 0.0f;

    // 1. Render 2D Scrollbars via shared ScrollArea primitive
    const ScrollData* sd = node->scroll;
    if (showVScroll) {
        detail::ScrollArea::RenderAxisScrollbar(
            canvas,
            vp,
            worldScreenH,
            keel::max(0.0f, -state.pan.y),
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
    if (showHScroll) {
        detail::ScrollArea::RenderAxisScrollbar(
            canvas,
            vp,
            worldScreenW,
            keel::max(0.0f, -state.pan.x),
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
    if (showVScroll && showHScroll) {
        const Rect cornerRect(
            vp.Right() - sm.trackWidth - sm.margin,
            vp.Bottom() - sm.trackWidth - sm.margin,
            sm.trackWidth,
            sm.trackWidth
        );
        theme.Painter().DrawScrollbarCorner(canvas, theme, cornerRect);
    }

    // 2. Render Floating Zoom HUD (Bottom-Right) and CAD Selection Inspector Pill (Bottom-Left or Top-Left)
    const keel::f32 minHudViewportW = opts.showZoomPercent ? (180.0f * s) : (110.0f * s);
    if (opts.showControls && vp.w > minHudViewportW && vp.h > 60.0f * s) {
        const PixelGrid pg = PixelGrid::From(canvas);
        const HudLayout hud = ComputeHudLayout(vp, theme, showHScroll, showVScroll, node->uiSize, opts.showZoomPercent, payload->fitLabel, &canvas);
        const Color hudBg = theme.palette.surfaceElevated.WithAlpha(235);
        const Color hudBorder = theme.palette.borderHover;
        canvas.DrawRoundRect(pg.SnapRect(hud.barRect), 6.0f * s, hudBg, hudBorder, pg.UnitStepDp());

        const keel::f32 fs = theme.GetFontSize(TextRole::LabelSmall);
        auto drawHudBtn = [&](Rect r, keel::StringRef text, keel::u8 btnId) {
            if (state.hoveredHudBtn == btnId) {
                canvas.DrawRoundRect(r, 4.0f * s, theme.palette.accent.WithAlpha(45));
            }
            const Color tc = (state.hoveredHudBtn == btnId) ? theme.palette.accent : theme.palette.textPrimary;
            canvas.DrawTextBox(text, r, fs, tc, 0.5f, 0.5f);
        };

        drawHudBtn(hud.minusBtn, "-", 1);
        drawHudBtn(hud.fitBtn, payload->fitLabel, 2);
        if (opts.showZoomPercent) {
            drawHudBtn(hud.oneBtn, "100%", 3);
        }
        drawHudBtn(hud.plusBtn, "+", 4);

        if (opts.showZoomPercent) {
            char zoomBuf[24]{};
            const keel::StringRef zoomStr = keel::format_buf(zoomBuf, "%.0f%%", state.zoom * 100.0f);
            canvas.DrawTextBox(zoomStr, hud.badgeRect, fs, theme.palette.textSecondary, 0.5f, 0.5f);
        }

        // CAD Component Inspector Pill (Bottom-Left) when an item is hovered or selected
        const SceneItemInfo* hovItem = nullptr;
        const SceneItemInfo* primarySelItem = nullptr;
        for (const SceneItemInfo& item : payload->items) {
            if (item.hovered) hovItem = &item;
            if (item.selected) primarySelItem = &item;
        }

        const keel::usize selCount = state.selectedItemKeys.size();
        const SceneItemInfo* activeInfo = hovItem ? hovItem : primarySelItem;
        if (activeInfo || selCount > 0) {
            keel::SmallString<64> badgeText;
            keel::SmallString<192> detailText;
            if (selCount > 1 && !hovItem) {
                badgeText.assign("MULTI-SELECT");
                char buf[96]{};
                detailText.assign(keel::format_buf(buf, "%zu components selected  (Ctrl+Click or Shift+Drag)", selCount));
            } else if (activeInfo) {
                badgeText.assign(activeInfo->category.empty()
                    ? keel::StringRef(activeInfo->selected ? "SELECTED" : "HOVER")
                    : activeInfo->category);
                detailText.assign(activeInfo->id);
                if (!activeInfo->title.empty()) {
                    detailText.append("  —  ");
                    detailText.append(activeInfo->title);
                }
                if (selCount > 1) {
                    char buf[64]{};
                    detailText.append(keel::format_buf(buf, "  (+%zu selected)", selCount - 1));
                }
            }

            if (!detailText.empty()) {
                const keel::f32 pad = 4.0f * s;
                const keel::f32 badgeTextW = canvas.MeasureText(badgeText.as_ref(), fs).x + 14.0f * s;
                const keel::f32 detailTextW = canvas.MeasureText(detailText.as_ref(), fs).x + 16.0f * s;
                const keel::f32 pillX = vp.x + (10.0f + opts.inspectorOffset.x) * s;
                keel::f32 pillY = hud.barRect.y - opts.inspectorOffset.y * s;
                keel::f32 maxPillW = hud.barRect.x - pillX - 6.0f * s;
                if (opts.inspectorPlacement == SceneInspectorPlacement::TopLeft) {
                    pillY = vp.y + (10.0f + opts.inspectorOffset.y) * s;
                    const keel::f32 rightReserve = showVScroll ? (sm.trackWidth + sm.margin + 10.0f * s) : (10.0f * s);
                    maxPillW = vp.Right() - rightReserve - pillX;
                }
                const keel::f32 pillW = keel::min(maxPillW, pad * 2.0f + badgeTextW + detailTextW);
                if (pillW > 80.0f * s) {
                    const Rect pillRect = pg.SnapRect(Rect(pillX, pillY, pillW, hud.barRect.h));
                    canvas.DrawRoundRect(pillRect, 6.0f * s, hudBg, hudBorder, pg.UnitStepDp());

                    const Rect catRect(pillRect.x + pad, pillRect.y + pad, badgeTextW, pillRect.h - pad * 2.0f);
                    canvas.DrawRoundRect(catRect, 4.0f * s, theme.palette.accent.WithAlpha(40));
                    canvas.DrawTextBox(badgeText.as_ref(), catRect, fs, theme.palette.accent, 0.5f, 0.5f);

                    const Rect txtRect(
                        catRect.Right() + 8.0f * s,
                        pillRect.y + pad,
                        keel::max(0.0f, pillRect.Right() - catRect.Right() - 12.0f * s),
                        pillRect.h - pad * 2.0f
                    );
                    canvas.DrawTextBox(detailText.as_ref(), txtRect, fs, theme.palette.textPrimary, 0.0f, 0.5f);
                }
            }
        }
    }

    // 3. Render Viewport Frame Border
    if (opts.border.width > 0.0f) {
        const keel::f32 rad = opts.border.radius.has_value() ? *opts.border.radius : 0.0f;
        const Color bCol = theme.ResolveColor(opts.border.color, false, false, node->disabled, theme.palette.borderSubtle);
        if (bCol.a > 0) {
            theme.Painter().DrawSurfaceFrame(canvas, theme, SurfacePaintParams{
                .rect = vp,
                .role = SurfaceRole::Sunken,
                .radius = rad,
                .explicitRadius = opts.border.radius.has_value(),
                .border = bCol,
                .borderWidth = opts.border.width,
                .explicitBorder = opts.border.HasExplicitStroke()
            });
        }
    }
}

} // namespace guikit
