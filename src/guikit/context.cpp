#include "guikit/context.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/solver.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/fs.h"
#include "keel/math.h"
#include "keel/memory.h"
#include "keel/time.h"
#include "keel/utf8.h"

namespace guikit {

using detail::DebugInspector;
using detail::EditSnapshotInfo;
using detail::EndFrameHook;
using detail::HitNodeRecord;
using detail::HitTestTree;
using detail::OverlayDamageInfo;
using detail::OverlayDamageSummary;
using detail::OverlayHitBuilder;
using detail::OverlayHitRegion;
using detail::OverlayManager;
using detail::OverlayPass;
using detail::Solver;
using detail::TextBuffer;
using detail::TextEditHistory;
using detail::TextEditOp;

Context::Context()
    : m_startTimeNs(keel::monotonic_ns()) {
    m_locale.builtinCatalog = GetBuiltinCatalog(BuiltinLocale::English);
}

Context::~Context() {
    ClearPostLayoutCallbacks();
    m_overlays.ClearOverlayPasses();
    m_overlays.ClearOverlayHitBuilders();
}

void Context::ClearPostLayoutCallbacks() noexcept {
    for (auto& cb : m_postLayoutCallbacks) {
        if (cb.destroy) {
            cb.destroy(cb.ctx);
        }
    }
    m_postLayoutCallbacks.clear();
}

void Context::BeginFrame(Vec2 viewportSize, keel::f32 displayScale, keel::f32 rootZoom) {
    ++m_frameIndex;
    const keel::f32 effDisplay = (displayScale > 0.0f) ? displayScale : 1.0f;
    const keel::f32 effZoom = (rootZoom > 0.0f) ? rootZoom : 1.0f;
    const keel::f32 effScale = effDisplay * effZoom;
    if (m_viewportSize != viewportSize || m_pixelsPerDp != effScale) {
        InvalidateAll();
        RequestRepaint(2);
    }
    if (m_pixelsPerDp != effScale) {
        // The cursor did not move on screen; only its dp coordinate changed
        m_mousePos = m_mousePosPx / effScale;
        m_mousePressPos = m_mousePressPosPx / effScale;
        m_touchAnchorPosDp = m_touchAnchorPosPx / effScale;
        m_pinchCenterDp = m_pinchPrevCenterPx / effScale;
    }
    m_viewportSize = viewportSize;
    m_displayScale = effDisplay;
    m_rootZoom = effZoom;
    m_pixelsPerDp = effScale;

    SyncAutoClock();

    // Stationary 1-finger touch hold -> synthetic right-click (opens ContextMenu)
    if (m_longPressPending && m_touchPoints.size() == 1u && !m_touchDragClaimed && !m_dragDrop.IsDragging()) {
        if ((m_currentTimeSec - m_longPressStartSec) >= kLongPressDelaySec) {
            m_longPressPending = false;
            m_touchSuppressClick = true;
            m_mouseDownButtons[keel::as<keel::usize>(MouseButton::Left)] = false;
            m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Left)] = false;
            m_focus.SetActiveId(Id::Null());
            m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Right)] = true;
            m_mouseReleasedButtons[keel::as<keel::usize>(MouseButton::Right)] = true;
            InvalidateAll();
            RequestRepaint(3);
        }
    }

    // Post-release inertial kinetic fling decay
    if (m_touchPoints.empty() &&
        (keel::abs(m_touchFlingVelDp.x) > 0.1f || keel::abs(m_touchFlingVelDp.y) > 0.1f)) {
        const keel::f64 rawDt = m_currentTimeSec - m_lastFlingStepSec;
        m_lastFlingStepSec = m_currentTimeSec;
        const keel::f32 dt = keel::clamp(
            keel::as<keel::f32>(rawDt > 0.0 ? rawDt : (1.0 / 60.0)),
            0.0f,
            0.05f
        );
        if (dt > 0.0f) {
            m_touchScrollDeltaDp += m_touchFlingVelDp * dt;
            const keel::f32 decay = keel::exp(-4.5f * dt);
            m_touchFlingVelDp = m_touchFlingVelDp * decay;
        }
        if (keel::hypot(m_touchFlingVelDp.x, m_touchFlingVelDp.y) < 12.0f) {
            m_touchFlingVelDp = {0.0f, 0.0f};
        } else {
            RequestRepaint(1);
        }
    }

    m_overlays.BeginFrame();
    m_focus.BeginFrame();
    m_hitTree.BeginFrame();
    m_idStack.clear();
    m_cursor = CursorType::Default;
    if (m_automationCapture) {
        m_automationMeta.clear();
    }

    const bool capturingKeys = m_captureKeysNextFrame;
    m_captureKeysNextFrame = false;
    m_dismissPopoversThisFrame = m_dismissPopoversRequested;
    m_dismissPopoversRequested = false;
    if (capturingKeys) {
        m_pendingTextInput.clear();
    }

    const Id topModalId = m_overlays.GetPrevFrameModalId();
    if (!capturingKeys && !m_overlays.GetOpenPopupId().IsValid()) {
        const Id curFocused = m_focus.GetFocusedId();
        const bool multilineEditorFocused =
            curFocused.IsValid() && (
                (m_editState.id == curFocused && (m_editState.multiline || m_suspendDirectEditInput) && !m_editState.readOnly) ||
                (m_customTextEditId == curFocused && m_customTextEditMultiline && !m_customTextEditReadOnly)
            );
        for (keel::usize evIdx = 0; evIdx < m_pendingKeyEvents.size(); ) {
            const QueuedKeyEvent ev = m_pendingKeyEvents[evIdx];
            const bool isIndent = m_keymap.Matches(KeyAction::Indent, ev.key, ev.mods);
            const bool isUnindent = m_keymap.Matches(KeyAction::Unindent, ev.key, ev.mods);
            if ((isIndent || isUnindent) && !multilineEditorFocused) {
                const Id nextId = m_focus.ComputeNextFocusTarget(topModalId, isUnindent);
                if (!nextId.IsValid()) {
                    ++evIdx;
                    continue;
                }
                m_pendingKeyEvents.remove_at(evIdx);
                if (m_editState.id.IsValid() && m_editState.id != nextId) {
                    FlushActiveEditHistory();
                    m_editState.id = Id::Null();
                }
                if (m_customTextEditId.IsValid() && m_customTextEditId != nextId) {
                    m_customTextEditId = Id::Null();
                }
                m_focus.SetFocusedId(nextId);
                m_focus.SetInputModality(InputModality::Keyboard);
                m_focus.SetFocusVisible(true);
                m_suspendDirectEditInput = false;
                InvalidateAll();
            } else {
                ++evIdx;
            }
        }
    }

    const bool leftDown = m_mouseDownButtons[keel::as<keel::usize>(MouseButton::Left)];
    const bool leftClicked = m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Left)];
    const bool leftReleased = m_mouseReleasedButtons[keel::as<keel::usize>(MouseButton::Left)];
    m_dragDrop.BeginFrame(leftDown, leftClicked, leftReleased, m_mousePos, m_mousePressPos);
    m_lastItemId = Id::Null();
    m_lastItemRect = {};
    if (leftClicked && m_overlays.GetOpenPopupId().IsValid()) {
        const Rect* selectBounds = m_hitTree.FindPrevBoundsPtr(m_overlays.GetOpenPopupId());
        const bool overSelect = (selectBounds != nullptr) && selectBounds->Contains(m_mousePos);
        const Rect anchorRect = m_overlays.GetOpenPopupAnchorRect();
        const bool overAnchor = (anchorRect.w > 0.0f && anchorRect.h > 0.0f) &&
                                anchorRect.Contains(m_mousePos);
        const bool overPopup = IsPointInOpenPopup(m_mousePos);
        if (!overSelect && !overAnchor && !overPopup) {
            ClosePopup();
        }
    }

    if (leftClicked && m_focus.GetFocusedId().IsValid()) {
        const Id curFocused = m_focus.GetFocusedId();
        const bool overOwnPopup = (m_overlays.GetOpenPopupId() == curFocused) && IsPointInOpenPopup(m_mousePos);
        if (!overOwnPopup) {
            const Rect* focusedBounds = m_hitTree.FindPrevBoundsPtr(curFocused);
            if ((focusedBounds == nullptr || !focusedBounds->Contains(m_mousePos)) &&
                !m_hitTree.DoesPointPreserveFocus(m_mousePos)) {
                if (m_editState.id == curFocused) {
                    FlushActiveEditHistory();
                    m_editState.id = Id::Null();
                }
                if (m_customTextEditId == curFocused) {
                    m_customTextEditId = Id::Null();
                }
                m_focus.SetFocusedId(Id::Null());
                m_focus.SetFocusVisible(false);
                m_suspendDirectEditInput = false;
            }
        }
    }

    ClearPostLayoutCallbacks();
    m_arena.reset();
    m_childIdCounts.clear();
    m_nodeGradients.clear();
    m_nodeCustomPaint.clear();
    m_currWindowDragRects.clear();
    m_currWindowDragNodes.clear();
    m_currWindowControlRects.clear();
    m_currWindowControlNodes.clear();
    m_currWindowFrameInsetDp = 0.0f;
    m_registeredAccelerators.clear();
    m_latchedAcceleratorConsumed = false;
    m_acceleratorsDispatchedThisFrame = false;
    m_containerStack.clear();
    m_zoneStack.clear();
    m_focus.ClearActiveFocusOwners();
    m_runningOverlayHitBuilder = false;
    m_overlayBuilderZLayer = 0;
    m_overlayBuilderPortalId = Id::Null();
    m_activeOverlayHitCheckId = Id::Null();
    m_activeOverlayHitCheckLayer = OverlayLayer::Popup;
    m_widgetExecDepth = 0;
    m_rowDisabled = false;
    m_framePhase = FramePhase::Building;

    m_rootZone = guikit::Zone{
        .theme = &m_theme,
        .locale = &m_locale,
        .scale = 1.0f,
        .density = m_rootDensity,
        .debugBounds = keel::kNullOpt,
        .inspectMode = keel::kNullOpt
    };
    m_zoneStack.push_back(&m_rootZone);
    if (m_lastCanvas != nullptr) {
        m_lastCanvas->SetDefaultFontStyle(m_theme.DefaultFontStyle());
    }

    // Create root container spanning the entire logical viewport
    const Vec2 logicalSize = m_viewportSize / m_pixelsPerDp;
    m_root = m_arena.create<Node>();
    m_root->type = NodeType::Column;
    m_root->direction = FlexDirection::Column;
    m_root->widthMode = SizeMode::Stretch;
    m_root->heightMode = SizeMode::Stretch;
    m_root->computedRect = Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y);
    m_root->id = Id{0xFFFF'FFFF'FFFF'FFFF};
    m_root->zone = &m_rootZone;
    m_root->uiSize = UiSize::Md;
    m_root->disabled = false;

    m_containerStack.push_back(m_root);
}

ZoneScope::~ZoneScope() noexcept {
    PopIfNeeded();
}

void ZoneScope::PopIfNeeded() noexcept {
    if (m_ctx != nullptr) {
        m_ctx->PopZone();
        m_ctx = nullptr;
    }
}

ZoneScope Context::Zone(const ZoneOptions& opts) {
    PushZone(opts);
    return ZoneScope(this);
}

ZoneScope Context::Zone(const Locale& locale) {
    PushZone(ZoneOptions{.locale = locale});
    return ZoneScope(this);
}

void Context::PushZone(const ZoneOptions& opts) {
    m_zoneStack.push_back(ResolveZone(GetZone(), opts, m_arena));
    if (m_lastCanvas != nullptr) {
        m_lastCanvas->SetDefaultFontStyle(GetTheme().DefaultFontStyle());
    }
}

void Context::PopZone() noexcept {
    if (m_zoneStack.size() > 1) {
        m_zoneStack.pop_back();
    }
    if (m_lastCanvas != nullptr) {
        m_lastCanvas->SetDefaultFontStyle(GetTheme().DefaultFontStyle());
    }
}

ScopedId::~ScopedId() noexcept {
    PopIfNeeded();
}

void ScopedId::PopIfNeeded() noexcept {
    if (m_ctx != nullptr) {
        m_ctx->PopId();
        m_ctx = nullptr;
    }
}

ScopedId Context::IdScope(keel::StringRef key) {
    PushId(key);
    return ScopedId(this);
}

ScopedId Context::IdScope(keel::u64 key) {
    PushId(key);
    return ScopedId(this);
}

ScopedId Context::IdScope(keel::i64 key) {
    PushId(key);
    return ScopedId(this);
}

ScopedId Context::IdScope(const void* ptr) {
    PushId(ptr);
    return ScopedId(this);
}

void Context::PushId(keel::StringRef key) {
    keel::u64 h = m_idStack.empty() ? keel::kFnv1aOffsetBasis : m_idStack.back();
    m_idStack.push_back(keel::hash_append(h, key));
}

void Context::PushId(keel::u64 key) {
    keel::u64 h = m_idStack.empty() ? keel::kFnv1aOffsetBasis : m_idStack.back();
    m_idStack.push_back(keel::hash_append(h, key));
}

void Context::PushId(keel::i64 key) {
    PushId(keel::as<keel::u64>(key));
}

void Context::PushId(const void* ptr) {
    PushId(keel::as<keel::u64>(reinterpret_cast<keel::usize>(ptr)));
}

void Context::PopId() noexcept {
    if (!m_idStack.empty()) {
        m_idStack.pop_back();
    }
}

Node* Context::CreateNode(NodeType type, Id id, bool disabled) {
    Node* node = m_arena.create<Node>();
    node->type = type;
    node->id = id;
    node->zone = GetZone();
    node->disabled = IsDisabled() || disabled;

    if (!m_containerStack.empty()) {
        Node* parent = m_containerStack.back();
        parent->AddChild(node);
        if (parent->cellTextRoleBits != 0u &&
            (node->GetCategory() == NodeCategory::Layout || type == NodeType::Box || type == NodeType::Text)) {
            node->cellTextRoleBits = parent->cellTextRoleBits;
            node->uiSize = parent->uiSize;
        }
    }
    return node;
}

void Context::ApplySurfaceGradients(
    Node* node,
    const UiTheme& theme,
    const StateColor& bg,
    const StateColor& border,
    bool hovered,
    bool active,
    bool disabled
) {
    if (!node || (!bg.HasGradient() && !border.HasGradient())) {
        return;
    }
    NodeGradients entry{};
    if (bg.HasGradient()) {
        if (const auto resolved = theme.ResolveGradient(bg, hovered, active, disabled)) {
            if (auto* copy = m_arena.create<Gradient>(*resolved)) {
                entry.bg = copy;
            }
        }
    }
    if (border.HasGradient()) {
        if (const auto resolved = theme.ResolveGradient(border, hovered, active, disabled)) {
            if (auto* copy = m_arena.create<Gradient>(*resolved)) {
                entry.border = copy;
                node->hasBorderGradient = 1u;
            }
        }
    }
    if (entry.bg != nullptr || entry.border != nullptr) {
        m_nodeGradients.put(node, entry);
    }
}

Context::NodeGradients Context::GetNodeGradients(const Node* node) const noexcept {
    if (!node || m_nodeGradients.empty()) {
        return {};
    }
    if (const NodeGradients* found = m_nodeGradients.get(node)) {
        return *found;
    }
    return {};
}

void Context::AttachContainerUnderlay(Node* node, CustomContainerPaintThunk thunk, const void* fnObj, keel::u64 contentHash) {
    if (!node || !thunk || !fnObj) return;
    constexpr keel::u64 kUnderlaySeed = keel::hash_args("guikit::ContainerUnderlay");
    NodeCustomPaint entry = GetNodeCustomPaint(node);
    entry.underlayThunk = thunk;
    entry.underlayObj = fnObj;
    m_nodeCustomPaint.put(node, entry);
    keel::hash_append(node->visualHash, kUnderlaySeed, contentHash);
}

void Context::AttachContainerOverlay(Node* node, CustomContainerPaintThunk thunk, const void* fnObj, keel::u64 contentHash) {
    if (!node || !thunk || !fnObj) return;
    constexpr keel::u64 kOverlaySeed = keel::hash_args("guikit::ContainerOverlay");
    NodeCustomPaint entry = GetNodeCustomPaint(node);
    entry.overlayThunk = thunk;
    entry.overlayObj = fnObj;
    m_nodeCustomPaint.put(node, entry);
    keel::hash_append(node->visualHash, kOverlaySeed, contentHash);
}

Context::NodeCustomPaint Context::GetNodeCustomPaint(const Node* node) const noexcept {
    if (!node || m_nodeCustomPaint.empty()) {
        return {};
    }
    if (const NodeCustomPaint* found = m_nodeCustomPaint.get(node)) {
        return *found;
    }
    return {};
}

Id Context::MakeChildIdForParent(Id parentId, keel::CallSite site) {
    const Id effectiveParent = m_idStack.empty()
        ? parentId
        : Id(keel::hash_args(parentId.value, m_idStack.back()));
    const keel::u64 callsiteHash = detail::HashCallsite(effectiveParent, site);
    const keel::u32 occurrenceIndex = m_childIdCounts.get_or_insert(callsiteHash, 0u)++;
    return detail::FinalizeCallsiteId(callsiteHash, occurrenceIndex);
}

Id Context::MakeChildId(keel::CallSite site) {
    const Id parentId = m_containerStack.empty() ? Id::Null() : m_containerStack.back()->id;
    return MakeChildIdForParent(parentId, site);
}

Id Context::PeekNextChildId(keel::CallSite site) const noexcept {
    const Id parentId = m_containerStack.empty() ? Id::Null() : m_containerStack.back()->id;
    const Id effectiveParent = m_idStack.empty()
        ? parentId
        : Id(keel::hash_args(parentId.value, m_idStack.back()));
    const keel::u64 callsiteHash = detail::HashCallsite(effectiveParent, site);
    const keel::u32* existing = m_childIdCounts.get(callsiteHash);
    const keel::u32 occurrenceIndex = existing ? *existing : 0u;
    return detail::FinalizeCallsiteId(callsiteHash, occurrenceIndex);
}

Response Context::Interact(Id id) {
    Response res;
    res.id = id;
    res.ctx = this;

    const Rect prevUnclipped = m_hitTree.GetPrevUnclippedBounds(id);
    const Rect* pClipped = m_hitTree.FindPrevBoundsPtr(id);
    if (prevUnclipped.w > 0.0f || prevUnclipped.h > 0.0f) {
        res.rect = CurrentSpace().Invert(prevUnclipped);
    } else if (pClipped != nullptr) {
        res.rect = CurrentSpace().Invert(*pClipped);
    }

    const bool leftDown = m_mouseDownButtons[keel::as<keel::usize>(MouseButton::Left)];
    const bool leftClicked = m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Left)];
    const bool leftReleased = m_mouseReleasedButtons[keel::as<keel::usize>(MouseButton::Left)];
    const bool middleClicked = m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Middle)];
    const bool rightClicked = m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Right)];

    // Suppress interaction on background widgets occluded by floating popups, modals, splitter sashes, or higher Z-layer panels
    if (IsMouseOccludedInFrame(id, m_mousePos)) {
        if (leftReleased && m_focus.GetActiveId() == id) {
            m_focus.SetActiveId(Id::Null());
        }
        return res;
    }

    if (pClipped != nullptr) {
        res.hovered = pClipped->Contains(m_mousePos);
    }

    const Id curActive = m_focus.GetActiveId();
    if (!AnyMouseClickedRaw() && AnyMouseDownRaw() && curActive.IsValid() && curActive != id) {
        res.hovered = false;
    }

    if (res.hovered) {
        m_focus.SetHoveredId(id);
        if (leftClicked) {
            m_focus.SetActiveId(id);
        }
        if (m_mouseDoubleClicked) {
            res.doubleClicked = true;
        }
        if (rightClicked) {
            res.rightClicked = true;
        }
        if (middleClicked) {
            res.middleClicked = true;
        }
    }

    const Id activeNow = m_focus.GetActiveId();
    res.pressed = (activeNow == id && leftDown && (!m_touchPanning || m_touchDragClaimed));
    res.released = (leftReleased && res.hovered);
    res.clicked = (activeNow == id && leftReleased && res.hovered &&
                   !m_dragDrop.SuppressClickRelease() && !m_touchSuppressClick);

    if (leftReleased && activeNow == id) {
        m_focus.SetActiveId(Id::Null());
    }

    m_lastItemId = id;
    m_lastItemRect = res.rect;
    return res;
}

void Context::AdaptChildToContainer(Node* node) {
    if (!node) return;
    Node* parent = node->parent ? node->parent : (m_containerStack.empty() ? nullptr : m_containerStack.back());
    if (!parent) return;
    if (parent->direction == FlexDirection::Column || parent->direction == FlexDirection::Grid) {
        if (node->widthMode != SizeMode::Fit && node->widthMode != SizeMode::Fixed) {
            node->widthMode = SizeMode::Stretch;
        }
        if (parent->heightMode == SizeMode::Fixed && node->heightMode != SizeMode::Fixed) {
            node->heightMode = SizeMode::Stretch;
        }
    }
}

Transform2D Context::GetNodeSpace(Id id) const noexcept {
    return m_hitTree.GetNodeSpace(id);
}

Transform2D Context::CurrentSpace() const noexcept {
    if (m_spaceOverride != nullptr) {
        return *m_spaceOverride;
    }
    if (!m_containerStack.empty()) {
        const Node* top = m_containerStack.back();
        if (top != nullptr && top->id.IsValid()) {
            return GetNodeSpace(top->id);
        }
    }
    return Transform2D{};
}

Rect Context::GetPrevFrameBounds(Id id) const {
    if (const Rect* r = m_hitTree.FindPrevBoundsPtr(id)) {
        return CurrentSpace().Invert(*r);
    }
    return Rect{};
}

Rect Context::GetPrevUnclippedBounds(Id id) const {
    const Rect r = m_hitTree.GetPrevUnclippedBounds(id);
    if (r.w > 0.0f || r.h > 0.0f) {
        return CurrentSpace().Invert(r);
    }
    return GetPrevFrameBounds(id);
}

Rect Context::GetParentPrevFrameBounds() const {
    keel::i32 startIdx = -1;
    Rect r{};
    for (keel::i32 i = keel::as<keel::i32>(m_containerStack.size()) - 1; i >= 0; --i) {
        const Node* parent = m_containerStack[keel::as<keel::usize>(i)];
        if (!parent || !parent->id.IsValid()) continue;
        const Rect* found = m_hitTree.FindPrevBoundsPtr(parent->id);
        if (found != nullptr && found->w > 1.0f && found->h > 1.0f) {
            startIdx = i;
            r = *found;
            break;
        }
    }
    if (startIdx < 0) {
        return Rect{};
    }

    const keel::i32 stackSize = keel::as<keel::i32>(m_containerStack.size());
    for (keel::i32 i = startIdx; i < stackSize; ++i) {
        const Node* c = m_containerStack[keel::as<keel::usize>(i)];
        if (!c) continue;

        const keel::f32 localToFrame = GetNodeSpace(c->id).scale;                        // c's own units
        const keel::f32 outerToFrame = localToFrame / c->GetRelativeScale();             // c's parent's units
        if (i > startIdx) {
            if (c->heightMode == SizeMode::Fixed && c->fixedHeight > 0.0f) {
                const keel::f32 h = keel::min(r.h, c->fixedHeight * outerToFrame);
                if (c->type == NodeType::BottomPanel) {
                    r.y = r.Bottom() - h;
                }
                r.h = h;
            }
            if (c->widthMode == SizeMode::Fixed && c->fixedWidth > 0.0f) {
                r.w = keel::min(r.w, c->fixedWidth * outerToFrame);
            }
        } else if ((c->type == NodeType::BottomPanel || c->type == NodeType::Sidebar) &&
                   c->heightMode == SizeMode::Fixed && c->fixedHeight > 0.0f) {
            r.h = c->fixedHeight * outerToFrame;
        }

        r.x += c->padding.left * localToFrame;
        r.y += c->padding.top * localToFrame;
        r.w = keel::max(0.0f, r.w - (c->padding.left + c->padding.right) * localToFrame);
        r.h = keel::max(0.0f, r.h - (c->padding.top + c->padding.bottom) * localToFrame);

        if (c->direction == FlexDirection::Column &&
            (i + 1 < stackSize || c->type == NodeType::BottomPanel || c->type == NodeType::Sidebar)) {
            const Node* stopChild = (i + 1 < stackSize)
                ? m_containerStack[keel::as<keel::usize>(i + 1)]
                : c->lastChild;
            for (const Node* ch = c->firstChild; ch != nullptr && ch != stopChild; ch = ch->nextSibling) {
                if (ch->heightMode == SizeMode::Fixed && ch->fixedHeight > 0.0f && !ch->IsCollapsed()) {
                    const keel::f32 consumeH = (ch->fixedHeight + c->gap) * localToFrame;
                    r.y += consumeH;
                    r.h = keel::max(0.0f, r.h - consumeH);
                }
            }
        }
    }

    return (r.w > 1.0f && r.h > 1.0f) ? CurrentSpace().Invert(r) : Rect{};
}

Rect Context::GetPopupViewportRect() const noexcept {
    return CurrentSpace().Invert(PopupViewportInFrame());
}

Rect Context::GetModalBackdropRect() const noexcept {
    return CurrentSpace().Invert(ModalBackdropInFrame());
}

Rect Context::ModalBackdropInFrame() const noexcept {
    const Vec2 logical = GetLogicalViewport();
    Rect vp(0.0f, 0.0f, logical.x, logical.y);
    Transform2D space{};
    for (const Node* n : m_containerStack) {
        if (!n) continue;
        space = NodeSpace(n, space);
        if (!n->id.IsValid()) continue;
        if (n->confinePopups) {
            Rect boxRect{};
            keel::f32 spaceScale = space.scale;
            if (n != m_root && n->computedRect.w > 1.0f && n->computedRect.h > 1.0f) {
                boxRect = space.Apply(n->computedRect);
            } else if (const Rect* found = m_hitTree.FindPrevBoundsPtr(n->id);
                       found != nullptr && found->w > 1.0f && found->h > 1.0f) {
                boxRect = *found;
                spaceScale = GetNodeSpace(n->id).scale;
            }
            if (boxRect.w > 1.0f && boxRect.h > 1.0f) {
                const keel::f32 border = n->borderWidth * spaceScale;
                if (border > 0.0f && boxRect.w > border * 2.0f && boxRect.h > border * 2.0f) {
                    boxRect = boxRect.Inset(border);
                }
                const Rect intersected = vp.Intersect(boxRect);
                if (intersected.w > 1.0f && intersected.h > 1.0f) {
                    vp = intersected;
                }
            }
        }
    }
    return vp;
}

Rect Context::PopupViewportInFrame() const noexcept {
    const Vec2 logical = GetLogicalViewport();
    const keel::f32 insetL = keel::max(0.0f, m_safeAreaInsets.left);
    const keel::f32 insetT = keel::max(0.0f, m_safeAreaInsets.top);
    const keel::f32 insetR = keel::max(0.0f, m_safeAreaInsets.right);
    const keel::f32 insetB = keel::max(keel::max(0.0f, m_safeAreaInsets.bottom), keel::max(0.0f, m_keyboardOcclusionHeight));
    Rect vp(
        insetL,
        insetT,
        keel::max(32.0f, logical.x - insetL - insetR),
        keel::max(32.0f, logical.y - insetT - insetB)
    );
    const Rect confined = ModalBackdropInFrame();
    const Rect intersected = vp.Intersect(confined);
    return (intersected.w > 1.0f && intersected.h > 1.0f) ? intersected : confined;
}

void Context::PushContainer(Node* node) {
    m_containerStack.push_back(node);
}

void Context::PopContainer(Node* node) {
    if (!m_containerStack.empty() && m_containerStack.back() == node) {
        m_containerStack.pop_back();
        if (node->panelHooks && node->panelHooks->onPopContainer) {
            node->panelHooks->onPopContainer(*this, node);
        }
    }
}

keel::StringRef Context::String(keel::StringRef text) {
    if (text.empty()) return keel::StringRef{};
    return m_arena.alloc_string(text);
}

keel::StringRef Context::AllocString(keel::StringRef text) {
    if (text.empty()) return keel::StringRef{};
    return m_arena.alloc_string(text);
}

keel::StringRef Context::FormatNumber(keel::f64 value, keel::i32 decimals) {
    char buf[96];
    const keel::usize len = FormatLocalizedNumber(buf, sizeof(buf), value, decimals, GetLocale().number);
    return AllocString(keel::StringRef(buf, len));
}

keel::StringRef Context::FormatDate(const DateTime& dt) {
    const Locale& loc = GetLocale();
    char buf[64];
    const keel::usize len = FormatLocalizedDateTime(
        buf,
        sizeof(buf),
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute,
        dt.second,
        /*includeDate=*/true,
        /*includeTime=*/false,
        /*includeSeconds=*/false,
        loc.dateTime,
        loc.strings.am,
        loc.strings.pm
    );
    return AllocString(keel::StringRef(buf, len));
}

keel::StringRef Context::FormatTime(const DateTime& dt, bool showSeconds) {
    const Locale& loc = GetLocale();
    char buf[64];
    const keel::usize len = FormatLocalizedDateTime(
        buf,
        sizeof(buf),
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute,
        dt.second,
        /*includeDate=*/false,
        /*includeTime=*/true,
        showSeconds,
        loc.dateTime,
        loc.strings.am,
        loc.strings.pm
    );
    return AllocString(keel::StringRef(buf, len));
}

keel::StringRef Context::FormatDateTime(const DateTime& dt, bool showSeconds) {
    const Locale& loc = GetLocale();
    char buf[64];
    const keel::usize len = FormatLocalizedDateTime(
        buf,
        sizeof(buf),
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute,
        dt.second,
        /*includeDate=*/true,
        /*includeTime=*/true,
        showSeconds,
        loc.dateTime,
        loc.strings.am,
        loc.strings.pm
    );
    return AllocString(keel::StringRef(buf, len));
}

void Context::RequestFocus(Id id, FocusReason reason) {
    if (m_focus.GetFocusedId() != id && m_editState.id.IsValid() && m_editState.id != id) {
        FlushActiveEditHistory();
        m_editState.id = Id::Null();
    }
    if (m_focus.GetFocusedId() != id && m_customTextEditId.IsValid() && m_customTextEditId != id) {
        m_customTextEditId = Id::Null();
    }
    m_focus.SetFocusedId(id);
    if (!id.IsValid()) {
        m_focus.SetFocusVisible(false);
    } else if (reason == FocusReason::Keyboard) {
        m_focus.SetInputModality(InputModality::Keyboard);
        m_focus.SetFocusVisible(true);
    } else if (reason == FocusReason::Pointer) {
        m_focus.SetInputModality(InputModality::Pointer);
        m_focus.SetFocusVisible(false);
    } else {
        m_focus.SetFocusVisible(m_focus.GetInputModality() == InputModality::Keyboard);
    }
    ResetCursorBlink();
}

void Context::SetClipboardCallbacks(ClipboardGetFn getFn, ClipboardSetFn setFn) {
    m_clipboardGetFn = keel::move(getFn);
    m_clipboardSetFn = keel::move(setFn);
}

void Context::SetClipboardText(keel::StringRef text) {
    m_clipboardText.assign(text);
    if (m_clipboardSetFn) {
        m_clipboardSetFn(text);
    }
}

keel::String Context::GetClipboardText() const {
    if (m_clipboardGetFn) {
        keel::String ext = m_clipboardGetFn();
        if (!ext.empty() || m_clipboardText.empty()) {
            return ext;
        }
    }
    return m_clipboardText.clone();
}

void FileClipboardData::SetSingle(FileClipboardOp nextOp, keel::StringRef path) {
    paths.clear();
    if (nextOp == FileClipboardOp::None || path.empty()) {
        op = FileClipboardOp::None;
        return;
    }
    op = nextOp;
    paths.push_back(keel::path_normalize(path));
}

FileClipboardData FileClipboardData::Clone() const {
    FileClipboardData out;
    out.op = op;
    out.paths.reserve(paths.size());
    for (keel::usize i = 0u; i < paths.size(); ++i) {
        out.paths.push_back(paths[i].clone());
    }
    return out;
}

bool FileClipboardData::Equals(const FileClipboardData& other) const noexcept {
    if (op != other.op || paths.size() != other.paths.size()) {
        return false;
    }
    for (keel::usize i = 0u; i < paths.size(); ++i) {
        if (!keel::ascii_equals_ignore_case(paths[i].as_ref(), other.paths[i].as_ref())) {
            return false;
        }
    }
    return true;
}

bool FileClipboardData::IsCutTarget(keel::StringRef normPath) const noexcept {
    if (op != FileClipboardOp::Cut || normPath.empty()) {
        return false;
    }
    for (keel::usize i = 0u; i < paths.size(); ++i) {
        const keel::StringRef p = paths[i].as_ref();
        if (p.empty()) {
            continue;
        }
        if (keel::ascii_equals_ignore_case(p, normPath) || keel::fs_same_file(p, normPath)) {
            return true;
        }
    }
    return false;
}

void Context::SetFileClipboardCallbacks(FileClipboardGetFn getFn, FileClipboardSetFn setFn) {
    m_fileClipboardGetFn = keel::move(getFn);
    m_fileClipboardSetFn = keel::move(setFn);
}

void Context::SetClipboardFiles(FileClipboardOp op, keel::ArrayRef<keel::String> paths) {
    m_clipboardFiles.Clear();
    if (op != FileClipboardOp::None && !paths.empty()) {
        m_clipboardFiles.op = op;
        m_clipboardFiles.paths.reserve(paths.size());
        for (keel::usize i = 0u; i < paths.size(); ++i) {
            if (!paths[i].empty()) {
                m_clipboardFiles.paths.push_back(keel::path_normalize(paths[i].as_ref()));
            }
        }
        if (m_clipboardFiles.paths.empty()) {
            m_clipboardFiles.op = FileClipboardOp::None;
        }
    }
    if (m_fileClipboardSetFn) {
        m_fileClipboardSetFn(m_clipboardFiles);
    }
}

void Context::SetClipboardFile(FileClipboardOp op, keel::StringRef path) {
    if (op == FileClipboardOp::None || path.empty()) {
        ClearClipboardFiles();
        return;
    }
    keel::String single = keel::path_normalize(path);
    SetClipboardFiles(op, keel::ArrayRef<keel::String>(&single, 1u));
}

void Context::ClearClipboardFiles() {
    m_clipboardFiles.Clear();
    if (m_fileClipboardSetFn) {
        m_fileClipboardSetFn(m_clipboardFiles);
    }
}

FileClipboardData Context::GetClipboardFiles() const {
    if (m_fileClipboardGetFn) {
        return m_fileClipboardGetFn();
    }
    return m_clipboardFiles.Clone();
}

bool Context::HasClipboardFiles() const {
    return GetClipboardFiles().HasFiles();
}

void Context::RequestRepaint(keel::i32 frames) noexcept {
    if (frames <= 0) return;
    const keel::i32 target = (!m_containerStack.empty() && frames == 1) ? 2 : frames;
    m_repaintFrames = keel::max(m_repaintFrames, target);
}

bool Context::NeedsRepaint() const noexcept {
    if (m_repaintFrames > 0) return true;
    if (AnyMouseDownRaw()) return true;
    if (!m_touchPoints.empty()) return true;
    if (keel::abs(m_touchFlingVelDp.x) > 0.1f || keel::abs(m_touchFlingVelDp.y) > 0.1f) return true;
    if (m_focus.GetActiveId().IsValid()) return true;
    if (m_overlays.AnyHookNeedsRepaint(*this)) return true;
    return false;
}

keel::i32 Context::GetRecommendedSleepTimeoutMs() const noexcept {
    if (NeedsRepaint()) {
        return 0;
    }
    if (m_longPressPending) {
        const keel::f64 remSec = kLongPressDelaySec - (m_currentTimeSec - m_longPressStartSec);
        if (remSec <= 0.0) return 0;
        return keel::max(1, keel::ceil_i32(keel::as<keel::f32>(remSec * 1000.0)));
    }
    if ((m_editState.id.IsValid() || m_customTextEditId.IsValid()) && m_cursorConfig.mode == CursorBlinkMode::Blinking) {
        return 120; // Periodically wake up for smooth cursor blinking
    }
    if (m_stateStore.HasUntrimmedInactive() && (m_idleHeartbeatMs <= 0 || m_idleHeartbeatMs > 500)) {
        return 500;
    }
    return m_idleHeartbeatMs; // User-configurable heartbeat interval (or <= 0 for deep sleep)
}

void Context::OnMouseMove(Vec2 pos) {
    if (m_touchPoints.empty()) {
        m_touchReleaseHoverResetPending = false;
    }
    const keel::f32 scale = m_pixelsPerDp;
    const Vec2 newPos = pos / scale;
    m_mousePosPx = pos;
    if (keel::abs(newPos.x - m_mousePos.x) < 0.25f && keel::abs(newPos.y - m_mousePos.y) < 0.25f) {
        return;
    }
    m_mousePos = newPos;
    RequestRepaint(1);
    if (m_inspector.IsInspectMode() || m_inspector.IsAnyScopedInspectActive()) {
        InvalidateAll();
    }
}

void Context::OnMouseDown(MouseButton button) {
    const auto idx = keel::as<keel::usize>(button);
    if (idx >= kMouseButtonCount) {
        return;
    }
    m_focus.SetInputModality(InputModality::Pointer);
    m_focus.SetFocusVisible(false);
    m_mouseDownButtons[idx] = true;
    m_mouseClickedButtons[idx] = true;

    if (button == MouseButton::Left) {
        m_mousePressPos = m_mousePos;
        m_mousePressPosPx = m_mousePosPx;
        SyncAutoClock();
        const keel::f64 now = m_currentTimeSec;
        const keel::f32 dx = m_mousePos.x - m_lastClickPos.x;
        const keel::f32 dy = m_mousePos.y - m_lastClickPos.y;
        if (m_lastClickTimeSec >= 0.0 && (now - m_lastClickTimeSec) <= kDoubleClickThresholdSec && (dx * dx + dy * dy) <= 64.0f) {
            m_mouseDoubleClicked = true;
            m_lastClickTimeSec = -1.0;
        } else {
            m_lastClickTimeSec = now;
            m_lastClickPos = m_mousePos;
        }
        ResetCursorBlink();
    }
    RequestRepaint(3);
}

void Context::OnMouseUp(MouseButton button) {
    const auto idx = keel::as<keel::usize>(button);
    if (idx >= kMouseButtonCount) {
        return;
    }
    m_mouseDownButtons[idx] = false;
    m_mouseReleasedButtons[idx] = true;
    RequestRepaint(3);
}

void Context::OnMouseWheel(keel::f32 x, keel::f32 y) {
    m_mouseWheel = {x, y};
    m_touchFlingVelDp = {0.0f, 0.0f};
    RequestRepaint(3);
}

void Context::SetSafeAreaInsets(Padding insets) noexcept {
    insets.left = keel::max(0.0f, insets.left);
    insets.top = keel::max(0.0f, insets.top);
    insets.right = keel::max(0.0f, insets.right);
    insets.bottom = keel::max(0.0f, insets.bottom);
    if (keel::abs(m_safeAreaInsets.left - insets.left) > 0.01f ||
        keel::abs(m_safeAreaInsets.top - insets.top) > 0.01f ||
        keel::abs(m_safeAreaInsets.right - insets.right) > 0.01f ||
        keel::abs(m_safeAreaInsets.bottom - insets.bottom) > 0.01f) {
        m_safeAreaInsets = insets;
        InvalidateAll();
    }
}

void Context::SetKeyboardOcclusionHeight(keel::f32 heightDp) noexcept {
    const keel::f32 clamped = keel::max(0.0f, heightDp);
    if (keel::abs(m_keyboardOcclusionHeight - clamped) > 0.01f) {
        m_keyboardOcclusionHeight = clamped;
        InvalidateAll();
    }
}

void Context::ClaimTouchDrag() noexcept {
    m_touchDragClaimed = true;
    m_touchPanning = false;
    m_longPressPending = false;
    m_touchScrollDeltaDp = {0.0f, 0.0f};
    m_touchVelocityDp = {0.0f, 0.0f};
    m_touchFlingVelDp = {0.0f, 0.0f};
}

Vec2 Context::GetTouchScrollDelta() const noexcept {
    if (m_touchDragClaimed || m_touchPoints.size() >= 2u || IsMouseBlockedForCurrentScope()) {
        return {0.0f, 0.0f};
    }
    const keel::f32 s = keel::max(0.001f, CurrentSpace().scale);
    return m_touchScrollDeltaDp / s;
}

void Context::ConsumeTouchScrollDelta(bool horizontal, bool vertical) noexcept {
    if (horizontal) {
        m_touchScrollDeltaDp.x = 0.0f;
    }
    if (vertical) {
        m_touchScrollDeltaDp.y = 0.0f;
    }
}

void Context::StopTouchFling(bool horizontal, bool vertical) noexcept {
    if (horizontal) {
        m_touchFlingVelDp.x = 0.0f;
    }
    if (vertical) {
        m_touchFlingVelDp.y = 0.0f;
    }
}

PinchGesture Context::GetPinchGesture() const noexcept {
    if (m_touchPoints.size() < 2u || IsMouseBlockedForCurrentScope()) {
        return PinchGesture{};
    }
    const Transform2D space = CurrentSpace();
    const keel::f32 invScale = 1.0f / keel::max(0.001f, space.scale);
    return PinchGesture{
        .active = true,
        .center = space.Invert(m_pinchCenterDp),
        .panDelta = m_pinchPanDeltaDp * invScale,
        .scaleFactor = m_pinchScaleAccum
    };
}

void Context::ConsumePinchGesture() noexcept {
    m_pinchPanDeltaDp = {0.0f, 0.0f};
    m_pinchScaleAccum = 1.0f;
}

void Context::OnTouchDown(keel::i64 pointerId, Vec2 posPx) {
    SyncAutoClock();
    m_touchFlingVelDp = {0.0f, 0.0f};

    TouchPoint* existing = nullptr;
    for (auto& tp : m_touchPoints) {
        if (tp.id == pointerId) {
            existing = &tp;
            break;
        }
    }
    if (existing != nullptr) {
        existing->posPx = posPx;
        existing->startPosPx = posPx;
    } else if (m_touchPoints.size() < kMaxTouchPoints) {
        m_touchPoints.push_back(TouchPoint{
            .id = pointerId,
            .posPx = posPx,
            .startPosPx = posPx
        });
    } else {
        return;
    }

    if (m_touchPoints.size() == 1u) {
        m_touchPrimaryId = pointerId;
        m_touchPanning = false;
        m_touchDragClaimed = false;
        m_touchSuppressClick = false;
        m_touchReleaseHoverResetPending = false;
        m_touchScrollDeltaDp = {0.0f, 0.0f};
        m_touchVelocityDp = {0.0f, 0.0f};
        m_lastTouchMoveSec = m_currentTimeSec;
        m_touchAnchorPosPx = posPx;
        m_touchAnchorPosDp = posPx / m_pixelsPerDp;
        m_longPressPending = true;
        m_longPressStartSec = m_currentTimeSec;
        OnMouseMove(posPx);
        OnMouseDown(MouseButton::Left);
    } else {
        m_longPressPending = false;
        m_touchPanning = false;
        m_touchSuppressClick = true;
        m_touchScrollDeltaDp = {0.0f, 0.0f};
        m_touchVelocityDp = {0.0f, 0.0f};
        const auto leftIdx = keel::as<keel::usize>(MouseButton::Left);
        if (m_mouseDownButtons[leftIdx]) {
            m_mouseDownButtons[leftIdx] = false;
            m_mouseClickedButtons[leftIdx] = false;
            m_focus.SetActiveId(Id::Null());
        }
        const Vec2 p0 = m_touchPoints[0].posPx;
        const Vec2 p1 = m_touchPoints[1].posPx;
        m_pinchPrevCenterPx = (p0 + p1) * 0.5f;
        m_pinchPrevDistPx = keel::hypot(p1.x - p0.x, p1.y - p0.y);
        m_pinchCenterDp = m_pinchPrevCenterPx / m_pixelsPerDp;
        m_pinchPanDeltaDp = {0.0f, 0.0f};
        m_pinchScaleAccum = 1.0f;
        m_touchAnchorPosPx = m_pinchPrevCenterPx;
        m_touchAnchorPosDp = m_pinchCenterDp;
        m_mousePosPx = m_pinchPrevCenterPx;
        m_mousePos = m_pinchCenterDp;
        RequestRepaint(3);
    }
}

void Context::OnTouchMove(keel::i64 pointerId, Vec2 posPx) {
    SyncAutoClock();
    TouchPoint* moved = nullptr;
    for (auto& tp : m_touchPoints) {
        if (tp.id == pointerId) {
            moved = &tp;
            break;
        }
    }
    if (moved == nullptr) {
        return;
    }

    const Vec2 prevPosPx = moved->posPx;
    moved->posPx = posPx;

    if (m_touchPoints.size() >= 2u) {
        const Vec2 p0 = m_touchPoints[0].posPx;
        const Vec2 p1 = m_touchPoints[1].posPx;
        const Vec2 curCenterPx = (p0 + p1) * 0.5f;
        const keel::f32 curDistPx = keel::hypot(p1.x - p0.x, p1.y - p0.y);
        const keel::f32 minPinchPx = 4.0f * m_pixelsPerDp;

        m_pinchPanDeltaDp += (curCenterPx - m_pinchPrevCenterPx) / m_pixelsPerDp;
        if (m_pinchPrevDistPx > minPinchPx && curDistPx > minPinchPx) {
            m_pinchScaleAccum *= (curDistPx / m_pinchPrevDistPx);
        }
        m_pinchPrevCenterPx = curCenterPx;
        m_pinchPrevDistPx = curDistPx;
        m_pinchCenterDp = curCenterPx / m_pixelsPerDp;
        m_mousePosPx = curCenterPx;
        m_mousePos = m_pinchCenterDp;
        RequestRepaint(2);
        return;
    }

    if (moved->id == m_touchPrimaryId) {
        const Vec2 totalMoveDp = (posPx - moved->startPosPx) / m_pixelsPerDp;
        const keel::f32 totalDistDp = keel::hypot(totalMoveDp.x, totalMoveDp.y);
        if (totalDistDp > kTouchSlopDp) {
            m_longPressPending = false;
            if (!m_touchDragClaimed && !m_dragDrop.IsDragging()) {
                if (!m_touchPanning) {
                    m_touchPanning = true;
                    m_touchSuppressClick = true;
                }
                const Vec2 stepScrollDp = (prevPosPx - posPx) / m_pixelsPerDp;
                m_touchScrollDeltaDp += stepScrollDp;
                const keel::f64 dt = m_currentTimeSec - m_lastTouchMoveSec;
                if (dt > 0.0005 && dt < 0.25) {
                    const Vec2 instVel = stepScrollDp / keel::as<keel::f32>(dt);
                    m_touchVelocityDp = m_touchVelocityDp * 0.35f + instVel * 0.65f;
                } else if (dt >= 0.25) {
                    m_touchVelocityDp = {0.0f, 0.0f};
                }
                m_lastTouchMoveSec = m_currentTimeSec;
            }
        }
        OnMouseMove(posPx);
        RequestRepaint(2);
    }
}

void Context::OnTouchUp(keel::i64 pointerId, Vec2 posPx) {
    SyncAutoClock();
    for (keel::usize i = 0u; i < m_touchPoints.size(); ++i) {
        if (m_touchPoints[i].id == pointerId) {
            m_touchPoints[i].posPx = posPx;
            m_touchPoints.remove_at(i);
            break;
        }
    }
    m_longPressPending = false;

    if (m_touchPoints.empty()) {
        if (m_touchPanning && !m_touchDragClaimed && !m_dragDrop.IsDragging()) {
            if ((m_currentTimeSec - m_lastTouchMoveSec) < 0.10) {
                const keel::f32 speed = keel::hypot(m_touchVelocityDp.x, m_touchVelocityDp.y);
                if (speed >= 65.0f) {
                    const keel::f32 capped = keel::min(speed, 4200.0f);
                    m_touchFlingVelDp = m_touchVelocityDp * (capped / speed);
                    m_lastFlingStepSec = m_currentTimeSec;
                }
            }
        }
        m_touchPanning = false;
        if (m_mouseDownButtons[keel::as<keel::usize>(MouseButton::Left)]) {
            OnMouseMove(posPx);
            OnMouseUp(MouseButton::Left);
        }
        m_touchReleaseHoverResetPending = true;
        RequestRepaint(3);
    } else if (m_touchPoints.size() == 1u) {
        m_touchPrimaryId = m_touchPoints[0].id;
        m_touchPoints[0].startPosPx = m_touchPoints[0].posPx;
        m_touchVelocityDp = {0.0f, 0.0f};
        m_lastTouchMoveSec = m_currentTimeSec;
        m_touchSuppressClick = true;
        RequestRepaint(2);
    } else {
        const Vec2 p0 = m_touchPoints[0].posPx;
        const Vec2 p1 = m_touchPoints[1].posPx;
        m_pinchPrevCenterPx = (p0 + p1) * 0.5f;
        m_pinchPrevDistPx = keel::hypot(p1.x - p0.x, p1.y - p0.y);
        m_pinchCenterDp = m_pinchPrevCenterPx / m_pixelsPerDp;
        RequestRepaint(2);
    }
}

void Context::OnTouchCancel() noexcept {
    m_touchPoints.clear();
    m_longPressPending = false;
    m_touchPanning = false;
    m_touchDragClaimed = false;
    m_touchSuppressClick = false;
    m_touchReleaseHoverResetPending = false;
    m_touchScrollDeltaDp = {0.0f, 0.0f};
    m_touchVelocityDp = {0.0f, 0.0f};
    m_touchFlingVelDp = {0.0f, 0.0f};
    m_pinchPanDeltaDp = {0.0f, 0.0f};
    m_pinchScaleAccum = 1.0f;
    m_mousePos = {-10000.0f, -10000.0f};
    m_mousePosPx = {-10000.0f, -10000.0f};
    const auto leftIdx = keel::as<keel::usize>(MouseButton::Left);
    if (m_mouseDownButtons[leftIdx]) {
        m_mouseDownButtons[leftIdx] = false;
    }
    m_focus.SetActiveId(Id::Null());
    RequestRepaint(2);
}

bool Context::IsFocusBlockedByOverlay(Id queryId, Id focusedId) const noexcept {
    const Id openPopup = m_overlays.GetOpenPopupId();
    if (openPopup.IsValid() && openPopup != queryId && openPopup != focusedId) {
        const Id openPopupPortal = m_overlays.GetOpenPopupPortalId();
        bool insideOpenPopupPortal = false;
        if (openPopupPortal.IsValid()) {
            if (CurrentPortalId() == openPopupPortal) {
                insideOpenPopupPortal = true;
            } else if (const HitNodeRecord* focHit = m_hitTree.FindPrevHitNode(focusedId)) {
                insideOpenPopupPortal = (focHit->portalId == openPopupPortal);
            }
        }
        if (!insideOpenPopupPortal) return true;
    }
    if (m_overlays.IsInModalScope()) {
        return m_overlays.HasModalAboveCurrentScope();
    }
    Id topModalId = Id::Null();
    if (m_framePhase == FramePhase::PostLayout) {
        topModalId = m_overlays.GetCurrFrameModalId();
    } else if (m_framePhase == FramePhase::Building) {
        const Id currTop = m_overlays.GetCurrFrameModalId();
        const Id prevTop = m_overlays.GetPrevFrameModalId();
        topModalId = (currTop.IsValid() && m_overlays.IsTopModal(currTop)) ? currTop : prevTop;
    } else {
        topModalId = m_overlays.GetPrevFrameModalId();
    }
    if (topModalId.IsValid() && !m_focus.IsInsideModal(topModalId, focusedId)) {
        return true;
    }
    return false;
}

bool Context::IsFocused(Id id) const noexcept {
    if (!id.IsValid() || m_focus.GetFocusedId() != id) return false;
    return !IsFocusBlockedByOverlay(id, id);
}

bool Context::IsFocusWithin(Id id) const noexcept {
    if (!id.IsValid() || !m_focus.IsFocusWithin(id)) return false;
    return !IsFocusBlockedByOverlay(id, m_focus.GetFocusedId());
}

void Context::PushFocusOwner(Id ownerId, bool trapTab) {
    m_focus.PushFocusOwner(ownerId, trapTab);
}

void Context::PopFocusOwner() noexcept {
    m_focus.PopFocusOwner();
}

bool Context::IsDirectEditAllowed() const noexcept {
    const Id curFocused = m_focus.GetFocusedId();
    const bool leftClicked = m_mouseClickedButtons[keel::as<keel::usize>(MouseButton::Left)];
    if (m_suspendDirectEditInput || leftClicked || !curFocused.IsValid() || m_editState.id != curFocused) {
        return false;
    }
    return !IsFocusBlockedByOverlay(curFocused, curFocused);
}

void Context::OnTextInput(keel::StringRef utf8Text) {
    m_ime.Clear();
    ResetCursorBlink();
    RequestRepaint(3);
    if (IsDirectEditAllowed()) {
        m_editState.Insert(utf8Text);
    } else {
        m_pendingTextInput.push_back(keel::String::from(utf8Text));
    }
}

void Context::OnTextComposition(keel::StringRef preeditText, keel::usize cursor, keel::usize selectionLength) {
    ResetCursorBlink();
    RequestRepaint(3);
    if (preeditText.empty()) {
        m_ime.Clear();
    } else {
        m_ime.text.assign(preeditText);
        m_ime.cursor = keel::min(cursor, m_ime.text.size());
        m_ime.selectionLength = keel::min(selectionLength, m_ime.text.size() - m_ime.cursor);
        m_ime.active = true;
    }
    InvalidateAll();
}

void Context::OnTextCompositionEnd(keel::StringRef committedText) {
    m_ime.Clear();
    if (!committedText.empty()) {
        OnTextInput(committedText);
    } else {
        RequestRepaint(2);
        InvalidateAll();
    }
}

void Context::OnFilesDropped(keel::ArrayRef<keel::StringRef> paths, Vec2 posPx) {
    m_droppedFiles.clear();
    m_droppedFiles.reserve(paths.size());
    for (keel::StringRef p : paths) {
        if (!p.empty()) {
            m_droppedFiles.push_back(keel::String::from(p));
        }
    }
    const keel::f32 scale = (m_pixelsPerDp > 0.0f) ? m_pixelsPerDp : 1.0f;
    m_droppedFilesPos = posPx / scale;
    RequestRepaint(3);
}

static bool IsKeyboardFocusTriggerKey(Key key, KeyModifiers mods) noexcept {
    if (mods.ctrl || mods.alt || mods.super) {
        return false;
    }
    switch (key) {
        case Key::Tab:
        case Key::Enter:
        case Key::NumpadEnter:
        case Key::Space:
        case Key::Left:
        case Key::Right:
        case Key::Up:
        case Key::Down:
        case Key::Home:
        case Key::End:
        case Key::PageUp:
        case Key::PageDown:
            return true;
        default:
            return false;
    }
}

void Context::OnKeyDown(Key key, KeyModifiers mods) {
    m_keyMods = mods;
    const auto keyIdx = keel::as<keel::usize>(key);
    if (keyIdx > 0u && keyIdx < kKeyCount) {
        m_keyDown[keyIdx] = true;
        m_keyPressed[keyIdx] = true;
    }
    if (IsKeyboardFocusTriggerKey(key, mods)) {
        m_focus.SetInputModality(InputModality::Keyboard);
        if (m_focus.GetFocusedId().IsValid()) {
            m_focus.SetFocusVisible(true);
        }
    }
    ResetCursorBlink();
    RequestRepaint(3);

    if (m_keymap.Matches(KeyAction::Cancel, key, mods) && m_dragDrop.IsDragging()) {
        CancelDrag();
        return;
    }

    if (m_keymap.Matches(KeyAction::Cancel, key, mods) && m_overlays.GetOpenPopupId().IsValid()) {
        if (IsDirectEditAllowed() && m_overlays.GetOpenPopupPortalId().IsValid()) {
            bool lostFocus = false;
            if (m_editState.HandleKey(*this, key, mods, lostFocus)) {
                if (lostFocus) {
                    m_focus.SetFocusedId(Id::Null());
                }
                return;
            }
        }
        ClosePopup();
        return;
    }

    if (IsDirectEditAllowed()) {
        bool lostFocus = false;
        if (m_editState.HandleKey(*this, key, mods, lostFocus)) {
            if (lostFocus) {
                m_focus.SetFocusedId(Id::Null());
            }
            return;
        }
    }
    m_pendingKeyEvents.push_back({key, mods});
}

void Context::OnKeyUp(Key key, KeyModifiers mods) noexcept {
    m_keyMods = mods;
    const auto keyIdx = keel::as<keel::usize>(key);
    if (keyIdx > 0u && keyIdx < kKeyCount) {
        m_keyDown[keyIdx] = false;
        m_keyReleased[keyIdx] = true;
    }
    RequestRepaint(2);
}

void Context::OnFocusLost() noexcept {
    OnTouchCancel();
    m_ime.Clear();
    m_keyMods = {};
    for (keel::usize i = 0u; i < kKeyCount; ++i) {
        if (m_keyDown[i]) {
            m_keyDown[i] = false;
            m_keyReleased[i] = true;
        }
    }
    for (keel::usize i = 0u; i < kMouseButtonCount; ++i) {
        if (m_mouseDownButtons[i]) {
            m_mouseDownButtons[i] = false;
            m_mouseReleasedButtons[i] = true;
        }
    }
    m_dragDrop.Cancel();
    m_focus.SetActiveId(Id::Null());
    DismissTransientOverlays();
    InvalidateAll();
    RequestRepaint(2);
}

void Context::OpenPopup(Id id, Rect bounds, Rect anchorRect, Id portalId) {
    const Rect frameBounds = CurrentSpace().Apply(bounds);
    const Rect anchorFrameBounds = (anchorRect.w > 0.0f && anchorRect.h > 0.0f)
        ? CurrentSpace().Apply(anchorRect)
        : Rect{};
    keel::SmallArray<Rect, 16> invalidated;
    m_overlays.OpenPopup(id, frameBounds, anchorFrameBounds, invalidated, portalId);
    for (const Rect& r : invalidated) {
        InvalidateFrameRect(r);
    }
}

void Context::AddOpenPopupRect(Rect bounds) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) {
        return;
    }
    m_overlays.AddOpenPopupRect(CurrentSpace().Apply(bounds));
}

bool Context::IsPointInOpenPopup(Vec2 framePos) const noexcept {
    return m_overlays.IsPointInOpenPopup(framePos);
}

void Context::ClosePopup() {
    const Id portalId = m_overlays.GetOpenPopupPortalId();
    keel::SmallArray<Rect, 16> invalidated;
    if (m_overlays.ClosePopup(invalidated)) {
        if (portalId.IsValid()) {
            ClearPopoverBlock(portalId);
        }
        for (const Rect& r : invalidated) {
            InvalidateFrameRect(r);
        }
        RequestRepaint(2);
    }
}

bool Context::HasOpenTransientOverlay() const noexcept {
    return m_overlays.GetOpenPopupId().IsValid() ||
           m_overlays.HasAnyPrevFramePopover() ||
           m_overlays.IsInPopoverScope();
}

void Context::DismissTransientOverlays() {
    if (m_overlays.GetOpenPopupId().IsValid()) {
        ClosePopup();
    }
    if (m_overlays.HasAnyPrevFramePopover() ||
        m_overlays.IsInPopoverScope() ||
        m_overlays.HasCurrFramePopovers()) {
        if (m_framePhase == FramePhase::Building) {
            m_dismissPopoversThisFrame = true;
            if (m_overlays.IsInPopoverScope() || m_overlays.HasCurrFramePopovers()) {
                m_dismissPopoversRequested = true;
            }
        } else {
            m_dismissPopoversRequested = true;
        }
        InvalidateAll();
        RequestRepaint(2);
    }
}

void Context::InvalidateAll() noexcept {
    m_damage.InvalidateAll();
    RequestRepaint(2);
}

void Context::InvalidateRect(Rect rect) noexcept {
    InvalidateFrameRect(CurrentSpace().Apply(rect));
}

void Context::InvalidateFrameRect(Rect frameRect) noexcept {
    if (frameRect.w > 0.0f && frameRect.h > 0.0f) {
        m_damage.InvalidateFrameRect(frameRect);
        RequestRepaint(2);
    }
}

void Context::InvalidateDamageRectQuiet(Rect frameRect) noexcept {
    if (frameRect.w > 0.0f && frameRect.h > 0.0f) {
        m_damage.InvalidateFrameRect(frameRect);
    }
}

void Context::RegisterOverlayHitRegion(Id id, Rect rect, OverlayLayer layer) {
    if (id.IsValid() && rect.w > 0.0f && rect.h > 0.0f) {
        const keel::u8 scopeZ = m_runningOverlayHitBuilder ? m_overlayBuilderZLayer : CurrentScopeZLayer();
        const Id ownerPortal = m_runningOverlayHitBuilder ? m_overlayBuilderPortalId : CurrentPortalId();
        const bool isGlobalTopOverlay = (keel::as<keel::u8>(layer) >= keel::as<keel::u8>(OverlayLayer::Popup));
        const keel::u8 effectiveZ = isGlobalTopOverlay
            ? keel::as<keel::u8>(layer)
            : keel::max<keel::u8>(keel::as<keel::u8>(layer), scopeZ);
        m_overlays.AddOverlayHitRegion(OverlayHitRegion{
            .id = id,
            .rect = CurrentSpace().Apply(rect),
            .layer = layer,
            .zLayer = effectiveZ,
            .ownerPortalId = isGlobalTopOverlay ? Id::Null() : ownerPortal
        });
    }
}

keel::u8 Context::CurrentScopeZLayer() const noexcept {
    keel::u8 zLayer = m_overlays.IsInModalScope() ? 2 : 0;
    for (const Node* n : m_containerStack) {
        if (!n) continue;
        if (n->IsGlobalPortal()) {
            zLayer = keel::max<keel::u8>(zLayer, 2);
        } else if (n->type == NodeType::Sidebar ||
                   n->type == NodeType::BottomPanel ||
                   n->type == NodeType::StatusBar ||
                   n->type == NodeType::DockFloat) {
            zLayer = keel::max<keel::u8>(zLayer, 1);
        }
    }
    return zLayer;
}

Id Context::CurrentPortalId() const noexcept {
    for (keel::usize i = m_containerStack.size(); i > 0; --i) {
        const Node* n = m_containerStack[i - 1];
        if (n && (n->IsGlobalPortal() || n->type == NodeType::DockFloat) && n->id.IsValid()) {
            return n->id;
        }
    }
    return m_overlays.GetActiveModalId();
}

void Context::BeginModalScope(Id id, Rect backdropRect) noexcept {
    const Id curFocused = m_focus.GetFocusedId();
    if (!m_overlays.IsInModalScope() && curFocused.IsValid()) {
        if (m_focus.IsInCurrentFocusables(curFocused)) {
            if (!m_focus.GetSavedFocusBeforeModal().IsValid()) {
                m_focus.SetSavedFocusBeforeModal(curFocused);
            }
            if (m_editState.id == curFocused) {
                FlushActiveEditHistory();
                m_editState.id = Id::Null();
            }
            m_focus.SetFocusedId(Id::Null());
            m_suspendDirectEditInput = false;
            m_pendingTextInput.clear();
        }
    }
    m_overlays.PushModal(id, CurrentSpace().Apply(backdropRect));
}

void Context::EndModalScope(bool stillOpen, Id id) noexcept {
    const Id closedId = m_overlays.PopModal(stillOpen, id);
    if (!stillOpen) {
        const Id curFocused = m_focus.GetFocusedId();
        if (curFocused.IsValid() && m_focus.IsInsideModal(closedId, curFocused)) {
            if (m_editState.id == curFocused) {
                FlushActiveEditHistory();
                m_editState.id = Id::Null();
            }
            if (m_customTextEditId == curFocused) {
                m_customTextEditId = Id::Null();
            }
            m_focus.SetFocusedId(Id::Null());
            m_focus.SetFocusVisible(false);
            m_suspendDirectEditInput = false;
        }
        m_focus.ClearModalFocusables(closedId);
        InvalidateAll();
    }
}

void Context::ClearModalBlock(Id id) noexcept {
    const Id curFocused = m_focus.GetFocusedId();
    if (curFocused.IsValid() && m_focus.IsInsideModal(id, curFocused)) {
        if (m_editState.id == curFocused) {
            FlushActiveEditHistory();
            m_editState.id = Id::Null();
        }
        if (m_customTextEditId == curFocused) {
            m_customTextEditId = Id::Null();
        }
        m_focus.SetFocusedId(Id::Null());
        m_focus.SetFocusVisible(false);
        m_suspendDirectEditInput = false;
    }
    m_overlays.ClearModalBlock(id);
    m_focus.ClearModalFocusables(id);
}

void Context::BeginPopoverScope(Id id) noexcept {
    m_overlays.PushPopover(id);
}

void Context::EndPopoverScope(bool stillOpen, Id id) noexcept {
    const Id closedId = m_overlays.PopPopover(stillOpen, id);
    if (!stillOpen && closedId.IsValid()) {
        m_hitTree.ClearPopoverBlock(closedId);
        InvalidateAll();
    }
}

void Context::ClearPopoverBlock(Id id) noexcept {
    m_overlays.ClearPopoverStack(id);
    m_hitTree.ClearPopoverBlock(id);
}

bool Context::IsTopPopover(Id id) const noexcept {
    return m_overlays.IsTopPopover(id);
}

bool Context::HasPrevFrameModal(Id id) const noexcept {
    return m_overlays.HasPrevFrameModal(id);
}

bool Context::HasPrevFramePopover(Id id) const noexcept {
    return m_overlays.HasPrevFramePopover(id);
}

bool Context::IsTopModal(Id id) const noexcept {
    return m_overlays.IsTopModal(id);
}

bool Context::HasModalAboveCurrentScope() const noexcept {
    return m_overlays.HasModalAboveCurrentScope();
}

bool Context::HasPrevFramePopoverOver(Id modalId) const noexcept {
    if (!modalId.IsValid()) return false;
    const HitNodeRecord* modalRec = m_hitTree.FindPrevHitNode(modalId);
    if (modalRec == nullptr) return false;
    for (const auto& b : m_hitTree.GetPrevHitNodes()) {
        if (b.type != NodeType::Popover || !b.blocksHit) continue;
        const bool isDescendant = (modalRec->preIndex < b.preIndex && b.postIndex <= modalRec->postIndex);
        const bool isAfter = (b.preIndex > modalRec->postIndex);
        if (isDescendant || isAfter) {
            return true;
        }
    }
    return false;
}

bool Context::IsModalBlockingInFrame(Vec2 pos, Id exemptModalId) const noexcept {
    return m_overlays.IsModalBlockingInFrame(pos, exemptModalId);
}

bool Context::IsPopoverBlockingInFrame(Vec2 pos, Id ownerPortalOverride) const noexcept {
    const Id activePortalId = ownerPortalOverride.IsValid() ? ownerPortalOverride : CurrentPortalId();
    const HitNodeRecord* activePortalRec = activePortalId.IsValid()
        ? m_hitTree.FindPrevHitNode(activePortalId)
        : nullptr;

    for (const auto& b : m_hitTree.GetPrevHitNodes()) {
        if (b.type != NodeType::Popover || !b.blocksHit || !b.rect.Contains(pos)) {
            continue;
        }
        if (activePortalId.IsValid()) {
            if (activePortalId == b.id) {
                continue;
            }
            if (activePortalRec != nullptr) {
                const bool bIsDescendant = (activePortalRec->preIndex < b.preIndex && b.postIndex <= activePortalRec->postIndex);
                const bool bIsAfter = (b.preIndex > activePortalRec->postIndex);
                if (!bIsDescendant && !bIsAfter) {
                    continue;
                }
            } else {
                continue;
            }
        }
        return true;
    }
    return false;
}

bool Context::IsOverlayOccludedInFrame(Id id, Vec2 pos, OverlayLayer layer) const noexcept {
    const keel::u8 layerRank = keel::as<keel::u8>(layer);

    const Id openPopup = m_overlays.GetOpenPopupId();
    const Id openPopupPortal = m_overlays.GetOpenPopupPortalId();
    if (layerRank <= keel::as<keel::u8>(OverlayLayer::Popup) &&
        openPopup.IsValid() && openPopup != id && openPopupPortal != id && IsPointInOpenPopup(pos)) {
        return true;
    }
    for (const auto& ov : m_overlays.GetPrevOverlayHitRegions()) {
        if (keel::as<keel::u8>(ov.layer) > layerRank && ov.id != id && ov.rect.Contains(pos)) {
            return true;
        }
    }

    if (layerRank < keel::as<keel::u8>(OverlayLayer::Popup)) {
        if (layer == OverlayLayer::Panel) {
            if (IsModalBlockingInFrame(pos, Id::Null())) {
                return true;
            }
            if (IsPopoverBlockingInFrame(pos)) {
                return true;
            }
        } else if (layer == OverlayLayer::Portal) {
            const Id exemptModal = m_overlays.FindModalIdInPrevOrCurr(id);
            if (exemptModal.IsValid()) {
                if (IsModalBlockingInFrame(pos, exemptModal)) {
                    return true;
                }
                if (IsPopoverBlockingInFrame(pos, exemptModal)) {
                    return true;
                }
            } else {
                if (IsModalBlockingInFrame(pos)) {
                    return true;
                }
                if (IsPopoverBlockingInFrame(pos, id)) {
                    return true;
                }
            }
        }
    }

    return false;
}

bool Context::IsMouseOccluded(Id id, Vec2 pos) const noexcept {
    return IsMouseOccludedInFrame(id, CurrentSpace().Apply(pos));
}

bool Context::IsMouseOccludedInFrame(Id id, Vec2 pos) const noexcept {
    const Id openPopup = m_overlays.GetOpenPopupId();
    const Id openPopupPortal = m_overlays.GetOpenPopupPortalId();
    const bool insideOpenPopupPortal = openPopupPortal.IsValid() && CurrentPortalId() == openPopupPortal;
    if (openPopup.IsValid() && id != openPopup && !insideOpenPopupPortal && IsPointInOpenPopup(pos)) {
        return true;
    }
    if (IsModalBlockingInFrame(pos)) {
        return true;
    }
    const Id curActive = m_focus.GetActiveId();
    if (curActive.IsValid() && curActive == id) {
        return false;
    }
    if (IsPopoverBlockingInFrame(pos)) {
        return true;
    }

    const HitNodeRecord* hitA = m_hitTree.FindPrevHitNode(id);
    keel::u8 targetZLayer = CurrentScopeZLayer();
    Id targetPortalId = CurrentPortalId();
    if (hitA != nullptr) {
        targetZLayer = keel::max<keel::u8>(targetZLayer, hitA->zLayer);
        if (!targetPortalId.IsValid()) {
            targetPortalId = hitA->portalId;
        }
    }

    for (const auto& ov : m_overlays.GetPrevOverlayHitRegions()) {
        if (curActive.IsValid() && curActive == ov.id) {
            return ov.id != id;
        }
        if (OverlayManager::DoesOverlayRegionOcclude(ov, id, targetZLayer, targetPortalId, pos)) {
            return true;
        }
    }

    const auto prevHitNodes = m_hitTree.GetPrevHitNodes();
    auto checkOccludedByNodes = [&](const HitNodeRecord& target) -> bool {
        for (const auto& b : prevHitNodes) {
            if (!b.blocksHit || b.id == target.id || !b.rect.Contains(pos)) {
                continue;
            }
            if (b.preIndex < target.preIndex && b.postIndex >= target.postIndex) {
                continue;
            }
            const bool bIsDescendant = (target.preIndex < b.preIndex && b.postIndex <= target.postIndex);
            if (bIsDescendant) {
                if (target.type == NodeType::Scene || b.type == NodeType::AnchoredOverlay) {
                    return true;
                }
                continue;
            }
            if (b.zLayer > target.zLayer) {
                return true;
            }
            if (b.zLayer == target.zLayer && b.type == NodeType::DockFloat && b.preIndex > target.postIndex) {
                return true;
            }
            if (b.zLayer == target.zLayer && target.type == NodeType::Scene && b.preIndex > target.postIndex) {
                return true;
            }
        }
        return false;
    };

    if (hitA != nullptr) {
        return checkOccludedByNodes(*hitA);
    }

    for (keel::usize sIdx = m_containerStack.size(); sIdx > 0; --sIdx) {
        const Node* cNode = m_containerStack[sIdx - 1];
        if (!cNode || !cNode->id.IsValid()) continue;
        if (const HitNodeRecord* hitC = m_hitTree.FindPrevHitNode(cNode->id)) {
            return checkOccludedByNodes(*hitC);
        }
    }
    return false;
}

bool Context::IsRectHovered(Id id, const Rect& rect) const noexcept {
    if (!CurrentSpace().Apply(rect).Contains(m_mousePos)) {
        return false;
    }
    if (id.IsValid()) {
        const Rect* prevRect = m_hitTree.FindPrevBoundsPtr(id);
        if (prevRect != nullptr && !prevRect->Contains(m_mousePos)) {
            return false;
        }
    }
    if (IsMouseOccludedInFrame(id, m_mousePos)) {
        return false;
    }
    return true;
}

bool Context::IsMouseBlockedForCurrentScope() const noexcept {
    const Id curActive = m_focus.GetActiveId();
    if (m_activeOverlayHitCheckId.IsValid()) {
        if (curActive.IsValid() && curActive == m_activeOverlayHitCheckId) {
            return false;
        }
        return IsOverlayOccludedInFrame(m_activeOverlayHitCheckId, m_mousePos, m_activeOverlayHitCheckLayer);
    }

    const Id openPopupPortal = m_overlays.GetOpenPopupPortalId();
    const bool insideOpenPopupPortal = openPopupPortal.IsValid() && CurrentPortalId() == openPopupPortal;
    if (m_overlays.GetOpenPopupId().IsValid() && !insideOpenPopupPortal && IsPointInOpenPopup(m_mousePos)) {
        return true;
    }
    if (IsModalBlockingInFrame(m_mousePos)) {
        return true;
    }

    const bool clickImpulse = AnyMouseClickedRaw();

    for (const auto& ov : m_overlays.GetPrevOverlayHitRegions()) {
        if (curActive.IsValid() && curActive == ov.id) {
            return true;
        }
    }

    const bool hasActiveCapture = curActive.IsValid() && !clickImpulse;
    const keel::u8 currentZLayer = CurrentScopeZLayer();
    const Id currentPortalId = CurrentPortalId();

    if (!hasActiveCapture) {
        for (const auto& ov : m_overlays.GetPrevOverlayHitRegions()) {
            if (OverlayManager::DoesOverlayRegionOcclude(ov, Id::Null(), currentZLayer, currentPortalId, m_mousePos)) {
                return true;
            }
        }
        if (IsPopoverBlockingInFrame(m_mousePos)) {
            return true;
        }
    }

    if (currentZLayer < 2 && !hasActiveCapture) {
        const HitNodeRecord* curPortalHit = currentPortalId.IsValid() ? m_hitTree.FindPrevHitNode(currentPortalId) : nullptr;
        const HitNodeRecord* curContainerHit = nullptr;
        for (keel::usize sIdx = m_containerStack.size(); sIdx > 0; --sIdx) {
            const Node* cNode = m_containerStack[sIdx - 1];
            if (cNode && cNode->id.IsValid()) {
                if (const HitNodeRecord* rec = m_hitTree.FindPrevHitNode(cNode->id)) {
                    curContainerHit = rec;
                    break;
                }
            }
        }
        for (const auto& b : m_hitTree.GetPrevHitNodes()) {
            if (!b.blocksHit || !b.rect.Contains(m_mousePos)) {
                continue;
            }
            if (curContainerHit != nullptr &&
                curContainerHit->type != NodeType::Scene &&
                b.zLayer < 2 &&
                curContainerHit->preIndex < b.preIndex &&
                b.postIndex <= curContainerHit->postIndex) {
                continue;
            }
            if (b.zLayer > currentZLayer) {
                return true;
            }
            if (b.zLayer == currentZLayer && b.type == NodeType::DockFloat &&
                curPortalHit != nullptr && curPortalHit->type == NodeType::DockFloat &&
                b.id != curPortalHit->id && b.preIndex > curPortalHit->postIndex) {
                return true;
            }
        }
    }

    if (m_widgetExecDepth == 0 && !m_containerStack.empty()) {
        const Node* topContainer = m_containerStack.back();
        if (topContainer && topContainer->type == NodeType::Scene && topContainer->id.IsValid()) {
            const Id sceneId = topContainer->id;
            if (hasActiveCapture && curActive != sceneId) {
                return true;
            }
            if (IsMouseOccludedInFrame(sceneId, m_mousePos)) {
                return true;
            }
            if (topContainer->scroll && (topContainer->scroll->activeY || topContainer->scroll->activeX)) {
                return true;
            }
            if (topContainer->scroll && (topContainer->scroll->hoveredY || topContainer->scroll->hoveredX) && curActive != sceneId) {
                return true;
            }
            const Rect* vpRect = m_hitTree.FindPrevBoundsPtr(sceneId);
            if (vpRect != nullptr && vpRect->w > 0.1f && vpRect->h > 0.1f) {
                if (!vpRect->Contains(m_mousePos) && curActive != sceneId) {
                    return true;
                }
            }
        }
    }

    return false;
}

void Context::SetTooltip(UiText tooltip, Rect anchorRect) {
    if (tooltip.empty() || m_overlays.GetOpenPopupId().IsValid() || IsModalBlockingInFrame(m_mousePos) || IsPopoverBlockingInFrame(m_mousePos)) {
        return;
    }
    m_overlays.SetTooltip(AllocText(tooltip), CurrentSpace().Apply(anchorRect), PopupViewportInFrame(), &GetTheme());
}

void Context::RegisterFocusable(Id id, bool disabled) {
    m_focus.RegisterFocusable(id, disabled, m_overlays.GetActiveModalId());
}

bool Context::ConsumeKey(Key key) {
    for (keel::usize i = 0; i < m_pendingKeyEvents.size(); ++i) {
        if (m_pendingKeyEvents[i].key == key) {
            m_pendingKeyEvents.remove_at(i);
            return true;
        }
    }
    return false;
}

bool Context::ConsumeKey(Key key, KeyModifiers& outMods) {
    for (keel::usize i = 0; i < m_pendingKeyEvents.size(); ++i) {
        if (m_pendingKeyEvents[i].key == key) {
            outMods = m_pendingKeyEvents[i].mods;
            m_pendingKeyEvents.remove_at(i);
            return true;
        }
    }
    return false;
}

bool Context::ConsumeNextKey(Key& outKey, KeyModifiers& outMods) noexcept {
    if (m_pendingKeyEvents.empty()) {
        return false;
    }
    outKey = m_pendingKeyEvents[0].key;
    outMods = m_pendingKeyEvents[0].mods;
    m_pendingKeyEvents.remove_at(0);
    return true;
}

void Context::ProcessPendingKeys(keel::FunctionRef<bool(Key, KeyModifiers)> handler) {
    if (!handler || m_pendingKeyEvents.empty()) {
        return;
    }
    keel::usize i = 0;
    while (i < m_pendingKeyEvents.size()) {
        const QueuedKeyEvent ev = m_pendingKeyEvents[i];
        if (handler(ev.key, ev.mods)) {
            m_pendingKeyEvents.remove_at(i);
        } else {
            ++i;
        }
    }
}

void Context::RegisterCustomTextEdit(Id id, bool multiline, bool readOnly) noexcept {
    if (!id.IsValid()) {
        m_customTextEditId = Id::Null();
        m_customTextEditMultiline = false;
        m_customTextEditReadOnly = false;
        return;
    }
    if (m_editState.id.IsValid() && m_editState.id != id) {
        FlushActiveEditHistory();
        m_editState.id = Id::Null();
    } else if (m_editState.id == id) {
        m_editState.id = Id::Null();
    }
    m_customTextEditId = id;
    m_customTextEditMultiline = multiline;
    m_customTextEditReadOnly = readOnly;
}

bool Context::ConsumeShortcut(KeyChord chord) {
    if (!chord.IsValid()) {
        return false;
    }
    for (keel::usize i = 0; i < m_pendingKeyEvents.size(); ++i) {
        const auto& ev = m_pendingKeyEvents[i];
        if (chord.Matches(ev.key, ev.mods)) {
            m_pendingKeyEvents.remove_at(i);
            return true;
        }
    }
    return false;
}

bool Context::ConsumeAction(KeyAction action) {
    if (action == KeyAction::None) {
        return false;
    }
    for (keel::usize i = 0; i < m_pendingKeyEvents.size(); ++i) {
        const auto& ev = m_pendingKeyEvents[i];
        if (m_keymap.Matches(action, ev.key, ev.mods)) {
            m_pendingKeyEvents.remove_at(i);
            return true;
        }
    }
    return false;
}

keel::StringRef Context::ChordShortcut(KeyChord chord) {
    if (!chord.IsValid()) {
        return {};
    }
    const auto formatted = chord.Format();
    return AllocString(formatted.as_ref());
}

keel::StringRef Context::ActionShortcut(KeyAction action) {
    return ChordShortcut(m_keymap.GetBinding(action).primary);
}

keel::StringRef Context::FormatTooltip(keel::StringRef label, KeyAction action) {
    return FormatTooltip(label, m_keymap.GetBinding(action).primary);
}

keel::StringRef Context::FormatTooltip(keel::StringRef label, KeyChord chord) {
    const auto formatted = chord.Format();
    if (formatted.empty()) {
        return AllocString(label);
    }
    return Format("{0} ({1})", label, formatted.as_ref());
}

bool Context::ShouldProbeAccelerators() const noexcept {
    if (HasModalAboveCurrentScope()) {
        return false;
    }
    if (m_latchedAcceleratorId.IsValid() && !m_latchedAcceleratorConsumed) {
        return true;
    }
    return !m_pendingKeyEvents.empty();
}

void Context::RegisterDeferredAccelerator(Id itemId, KeyAction action, KeyChord chord) {
    if (!itemId.IsValid() || HasModalAboveCurrentScope()) {
        return;
    }
    if (action == KeyAction::None && !chord.IsValid()) {
        return;
    }
    m_registeredAccelerators.push_back(DeferredAccelerator{
        .itemId = itemId,
        .action = action,
        .chord = chord
    });
}

bool Context::ConsumeLatchedAccelerator(Id itemId) noexcept {
    if (!itemId.IsValid() || HasModalAboveCurrentScope()) {
        return false;
    }
    if (m_latchedAcceleratorId == itemId && !m_latchedAcceleratorConsumed) {
        m_latchedAcceleratorId = Id::Null();
        m_latchedAcceleratorConsumed = true;
        return true;
    }
    return false;
}

void Context::DispatchDeferredAccelerators() {
    if (m_acceleratorsDispatchedThisFrame) {
        m_registeredAccelerators.clear();
        return;
    }
    m_acceleratorsDispatchedThisFrame = true;
    if (!m_latchedAcceleratorConsumed) {
        m_latchedAcceleratorId = Id::Null();
    }
    if (!m_pendingKeyEvents.empty() && !m_registeredAccelerators.empty() && !m_overlays.HasCurrFrameModals()) {
        bool matched = false;
        for (keel::usize evIdx = 0u; evIdx < m_pendingKeyEvents.size() && !matched; ++evIdx) {
            const auto& ev = m_pendingKeyEvents[evIdx];
            for (const auto& acc : m_registeredAccelerators) {
                const bool hit = (acc.action != KeyAction::None && m_keymap.Matches(acc.action, ev.key, ev.mods)) ||
                                 (acc.chord.IsValid() && acc.chord.Matches(ev.key, ev.mods));
                if (hit) {
                    m_pendingKeyEvents.remove_at(evIdx);
                    m_latchedAcceleratorId = acc.itemId;
                    if (m_overlays.GetOpenPopupId().IsValid()) {
                        ClosePopup();
                    }
                    InvalidateAll();
                    RequestRepaint(2);
                    matched = true;
                    break;
                }
            }
        }
    }
    m_registeredAccelerators.clear();
}

void Context::RequestKeyCapture() noexcept {
    m_captureKeysNextFrame = true;
    m_pendingTextInput.clear();
}

keel::Array<keel::String> Context::ConsumePendingTextInput() {
    keel::Array<keel::String> res = keel::move(m_pendingTextInput);
    m_pendingTextInput.clear();
    return res;
}

void Context::FlushActiveEditHistory() noexcept {
    if (!m_editState.id.IsValid()) {
        return;
    }
    if (!m_editState.undoOps.empty() || !m_editState.redoOps.empty()) {
        TextEditHistory* hist = m_editHistories.get(m_editState.id);
        if (!hist) {
            m_editHistories.put(m_editState.id, TextEditHistory{});
            hist = m_editHistories.get(m_editState.id);
        }
        if (hist) {
            hist->lastText.assign(m_editState.text.as_ref());
            hist->undoOps = keel::move(m_editState.undoOps);
            hist->redoOps = keel::move(m_editState.redoOps);
        }
        m_editState.undoOps.clear();
        m_editState.redoOps.clear();
    } else if (TextEditHistory* existing = m_editHistories.get(m_editState.id)) {
        existing->lastText.assign(m_editState.text.as_ref());
        existing->undoOps.clear();
        existing->redoOps.clear();
    }
}

keel::StringRef Context::EnsureTextEdit(
    Id id,
    keel::StringRef initialText,
    bool multiline,
    bool readOnly
) {
    if (m_editState.id != id) {
        FlushActiveEditHistory();
        m_ime.Clear();
        m_editState.id = id;
        m_editState.text.assign(initialText);
        m_editState.cursor = m_editState.text.size();
        m_editState.selectionAnchor = m_editState.cursor;
        m_editState.undoOps.clear();
        m_editState.redoOps.clear();
        if (id.IsValid()) {
            if (TextEditHistory* hist = m_editHistories.get(id)) {
                if (hist->lastText == initialText) {
                    m_editState.undoOps = keel::move(hist->undoOps);
                    m_editState.redoOps = keel::move(hist->redoOps);
                } else {
                    hist->lastText.assign(initialText);
                    hist->undoOps.clear();
                    hist->redoOps.clear();
                }
            }
        }
        m_editState.preferredColumn.reset();
        m_editState.changed = false;
        m_editState.submitted = false;
        m_editState.multiline = multiline;
        m_editState.readOnly = readOnly;
        m_editState.autoCloseBrackets = false;
        m_editState.blurOnSubmit = true;
        m_editState.blurOnCancel = true;
        m_editState.tabSize = 4;
        m_editState.insertSpaces = true;
    } else {
        m_editState.multiline = multiline;
        m_editState.readOnly = readOnly;
        if ((multiline || readOnly) && !m_editState.changed && m_editState.text != initialText) {
            m_editState.text.assign(initialText);
            m_editState.cursor = keel::min(m_editState.cursor, m_editState.text.size());
            m_editState.selectionAnchor = keel::min(m_editState.selectionAnchor, m_editState.text.size());
            m_editState.undoOps.clear();
            m_editState.redoOps.clear();
            m_editState.preferredColumn.reset();
        }
    }
    return m_editState.text.as_ref();
}

keel::StringRef Context::GetOrStartTextEdit(
    Id id,
    keel::StringRef initialText,
    keel::usize& outCursor,
    bool& outChanged,
    bool& outSubmitted,
    bool multiline
) {
    keel::usize anchor = 0;
    return GetOrStartTextEdit(id, initialText, outCursor, anchor, outChanged, outSubmitted, multiline, false);
}

keel::StringRef Context::GetOrStartTextEdit(
    Id id,
    keel::StringRef initialText,
    keel::usize& outCursor,
    keel::usize& outSelectionAnchor,
    bool& outChanged,
    bool& outSubmitted,
    bool multiline,
    bool readOnly
) {
    EnsureTextEdit(id, initialText, multiline, readOnly);

    for (const auto& txt : m_pendingTextInput) {
        m_editState.Insert(txt.as_ref());
    }
    m_pendingTextInput.clear();

    for (keel::usize i = 0; i < m_pendingKeyEvents.size(); ) {
        const QueuedKeyEvent ev = m_pendingKeyEvents[i];
        bool lostFocus = false;
        if (m_editState.HandleKey(*this, ev.key, ev.mods, lostFocus)) {
            if (lostFocus) {
                m_focus.SetFocusedId(Id::Null());
            }
            m_pendingKeyEvents.remove_at(i);
        } else {
            ++i;
        }
    }

    m_editState.cursor = keel::min(m_editState.cursor, m_editState.text.size());
    m_editState.selectionAnchor = keel::min(m_editState.selectionAnchor, m_editState.text.size());

    outCursor = m_editState.cursor;
    outSelectionAnchor = m_editState.selectionAnchor;
    outChanged = m_editState.changed;
    outSubmitted = m_editState.submitted;

    m_editState.changed = false;
    m_editState.submitted = false;
    if (outSubmitted && m_editState.blurOnSubmit) {
        FlushActiveEditHistory();
        m_editState.id = Id::Null();
    }

    return m_editState.text.as_ref();
}

void Context::SetTextEditBuffer(Id id, keel::StringRef text) {
    if (!id.IsValid()) return;
    m_editState.id = id;
    m_editState.text.assign(text);
    m_editState.cursor = m_editState.text.size();
    m_editState.selectionAnchor = m_editState.cursor;
    m_editState.preferredColumn.reset();
    m_editState.changed = false;
    m_editState.submitted = false;
    ResetCursorBlink();
}

void Context::SetTextEditCursor(Id id, keel::usize cursor, keel::usize selectionAnchor) noexcept {
    if (m_editState.id == id && id.IsValid()) {
        m_editState.cursor = keel::min(cursor, m_editState.text.size());
        m_editState.selectionAnchor = keel::min(selectionAnchor, m_editState.text.size());
        m_editState.preferredColumn.reset();
        ResetCursorBlink();
    }
}

void Context::SetTextEditAutoClose(
    Id id,
    bool enabled,
    bool allowSingleQuotes,
    bool suppressPostfixQuotes
) noexcept {
    if (m_editState.id == id && id.IsValid()) {
        m_editState.autoCloseBrackets = enabled;
        m_editState.autoCloseSingleQuotes = allowSingleQuotes;
        m_editState.suppressPostfixQuoteAutoClose = suppressPostfixQuotes;
    }
}

void Context::SetTextEditBehavior(Id id, bool blurOnSubmit, bool blurOnCancel) noexcept {
    if (m_editState.id == id && id.IsValid()) {
        m_editState.blurOnSubmit = blurOnSubmit;
        m_editState.blurOnCancel = blurOnCancel;
    }
}

void Context::SetTextEditIndentation(Id id, keel::u8 tabSize, bool insertSpaces) noexcept {
    if (m_editState.id == id && id.IsValid()) {
        m_editState.tabSize = keel::as<keel::u8>(keel::clamp<keel::i32>(tabSize, 1, 16));
        m_editState.insertSpaces = insertSpaces;
    }
}

void Context::ApplyTextEditChange(Id id, keel::StringRef newText, keel::usize newCursor, keel::usize newSelectionAnchor) {
    if (!id.IsValid() || m_editState.id != id || m_editState.readOnly) return;
    m_editState.ApplyDiff(newText, newCursor, newSelectionAnchor);
    ResetCursorBlink();
}

bool Context::UndoTextEdit(Id id) {
    if (m_editState.id == id && id.IsValid() && !m_editState.readOnly) {
        if (m_editState.Undo()) {
            ResetCursorBlink();
            return true;
        }
    }
    return false;
}

bool Context::RedoTextEdit(Id id) {
    if (m_editState.id == id && id.IsValid() && !m_editState.readOnly) {
        if (m_editState.Redo()) {
            ResetCursorBlink();
            return true;
        }
    }
    return false;
}

bool Context::CanUndoTextEdit(Id id) const noexcept {
    if (!id.IsValid()) return false;
    if (m_editState.id == id) {
        return !m_editState.readOnly && !m_editState.undoOps.empty();
    }
    if (const detail::TextEditHistory* hist = m_editHistories.get(id)) {
        return !hist->undoOps.empty();
    }
    return false;
}

bool Context::CanRedoTextEdit(Id id) const noexcept {
    if (!id.IsValid()) return false;
    if (m_editState.id == id) {
        return !m_editState.readOnly && !m_editState.redoOps.empty();
    }
    if (const detail::TextEditHistory* hist = m_editHistories.get(id)) {
        return !hist->redoOps.empty();
    }
    return false;
}

bool Context::GetTextEditSelection(Id id, keel::usize& outStart, keel::usize& outEnd) const noexcept {
    if (m_editState.id == id && id.IsValid()) {
        outStart = m_editState.SelectionStart();
        outEnd = m_editState.SelectionEnd();
        return m_editState.HasSelection();
    }
    outStart = 0;
    outEnd = 0;
    return false;
}

void Context::SyncAutoClock() noexcept {
    if (!m_manualTime) {
        const keel::u64 nowNs = keel::monotonic_ns();
        m_currentTimeSec = (nowNs >= m_startTimeNs)
            ? keel::as<keel::f64>(nowNs - m_startTimeNs) * 1e-9
            : 0.0;
    }
}

void Context::ResetCursorBlink() noexcept {
    m_lastInputTimeSec = m_currentTimeSec;
}

void Context::SetCurrentTime(keel::f64 timeSeconds) noexcept {
    m_manualTime = true;
    m_currentTimeSec = timeSeconds;
}

void Context::AdvanceTime(keel::f64 deltaSeconds) noexcept {
    m_manualTime = true;
    m_currentTimeSec += deltaSeconds;
}

bool Context::IsCursorVisible(keel::Optional<CursorBlinkMode> modeOverride) const noexcept {
    const CursorBlinkMode mode = modeOverride.value_or(m_cursorConfig.mode);
    switch (mode) {
        case CursorBlinkMode::Hidden:
            return false;
        case CursorBlinkMode::Solid:
            return true;
        case CursorBlinkMode::Blinking: {
            const keel::f64 elapsedSinceInput = m_currentTimeSec - m_lastInputTimeSec;
            // Typing reset phase: cursor remains solid/visible for 0.5s after user interaction
            if (elapsedSinceInput >= 0.0 && elapsedSinceInput < 0.5) {
                return true;
            }
            if (m_cursorConfig.blinkPeriod <= 0.0f) {
                return true;
            }
            const keel::f64 cycleTime = elapsedSinceInput - 0.5;
            const keel::f64 phase = keel::fmod(cycleTime, keel::as<keel::f64>(m_cursorConfig.blinkPeriod));
            return phase < (keel::as<keel::f64>(m_cursorConfig.blinkPeriod) * 0.5);
        }
    }
    return true;
}

bool Context::UpdateScrollAreasRecursive(Node* node) {
    if (!node) return false;

    const bool isModal = (node->type == NodeType::Modal);
    if (isModal) {
        m_overlays.PushModal(node->id, CurrentSpace().Apply(GetNodeContentClipRect(node, node->GetTheme(m_theme))));
    }

    const bool pushedToStack = (node != m_root);
    if (pushedToStack) {
        m_containerStack.push_back(node);
    }

    bool scrollChanged = false;

    for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
        if (UpdateScrollAreasRecursive(child)) {
            scrollChanged = true;
        }
    }

    if (node->panelHooks && node->panelHooks->update) {
        const Vec2 prevScroll = node->GetScrollOffset();
        ScopedResolvedZone zoneGuard(*this, node->zone);
        ++m_widgetExecDepth;
        node->panelHooks->update(*this, node);
        if (m_widgetExecDepth > 0) {
            --m_widgetExecDepth;
        }
        if (node->IsSolverScrollable() || node->type == NodeType::Carousel || node->type == NodeType::Toolbar) {
            const Vec2 curScroll = node->GetScrollOffset();
            if (keel::abs(curScroll.x - prevScroll.x) > 0.01f ||
                keel::abs(curScroll.y - prevScroll.y) > 0.01f) {
                scrollChanged = true;
            }
        }
    }

    if (pushedToStack && !m_containerStack.empty() && m_containerStack.back() == node) {
        m_containerStack.pop_back();
    }
    if (isModal) {
        keel::discard(m_overlays.PopModal(true, node->id));
    }
    return scrollChanged;
}

void Context::ScrollToId(Id id) {
    if (!id.IsValid() || !m_root) return;

    Node* target = nullptr;
    auto findNode = [&](auto& self, Node* n) -> void {
        if (!n || target) return;
        if (n->id == id) {
            target = n;
            return;
        }
        for (Node* c = n->firstChild; c != nullptr; c = c->nextSibling) {
            self(self, c);
        }
    };
    findNode(findNode, m_root);

    if (!target) return;

    for (Node* p = target->parent; p != nullptr; p = p->parent) {
        if (p->id.IsValid() && p->panelHooks && p->panelHooks->scrollToChild) {
            p->panelHooks->scrollToChild(*this, p, target);
            break;
        }
    }
}

void Context::AutoScrollFocusedForKeyboard() noexcept {
    if (m_keyboardOcclusionHeight <= 0.0f || !m_root) {
        return;
    }
    const Id focusedId = m_focus.GetFocusedId();
    if (!focusedId.IsValid()) {
        return;
    }

    Node* target = nullptr;
    auto findNode = [&](auto& self, Node* n) -> void {
        if (!n || target) return;
        if (n->id == focusedId) {
            target = n;
            return;
        }
        for (Node* c = n->firstChild; c != nullptr; c = c->nextSibling) {
            self(self, c);
        }
    };
    findNode(findNode, m_root);
    if (!target) {
        return;
    }

    const bool isTextTarget =
        WantsTextInput() ||
        target->type == NodeType::InputField ||
        target->type == NodeType::TextArea ||
        target->type == NodeType::Console ||
        target->type == NodeType::TagInput ||
        target->type == NodeType::SpinBox;
    if (!isTextTarget) {
        return;
    }

    bool anyScrolled = false;
    for (Node* p = target->parent; p != nullptr; p = p->parent) {
        if (!p->id.IsValid() || !p->panelHooks || !p->panelHooks->scrollToChild) {
            continue;
        }
        keel::SmallArray<Node*, 16> chain;
        for (Node* anc = p->parent; anc != nullptr && anc != m_root; anc = anc->parent) {
            chain.push_back(anc);
        }
        const keel::usize prevDepth = m_containerStack.size();
        for (keel::usize ci = chain.size(); ci > 0u; --ci) {
            m_containerStack.push_back(chain[ci - 1u]);
        }
        Transform2D liveSpace{};
        for (const Node* anc : m_containerStack) {
            liveSpace = NodeSpace(anc, liveSpace);
        }
        const Transform2D* prevOverride = m_spaceOverride;
        m_spaceOverride = &liveSpace;

        const Vec2 prevOffset = p->GetScrollOffset();
        p->panelHooks->scrollToChild(*this, p, target);
        const Vec2 curOffset = p->GetScrollOffset();
        if (keel::abs(curOffset.x - prevOffset.x) > 0.01f ||
            keel::abs(curOffset.y - prevOffset.y) > 0.01f) {
            anyScrolled = true;
        }

        m_spaceOverride = prevOverride;
        while (m_containerStack.size() > prevDepth) {
            m_containerStack.pop_back();
        }
        break;
    }

    if (anyScrolled) {
        const Vec2 logicalSize = m_viewportSize / m_pixelsPerDp;
        Solver::Arrange(m_root, Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y), m_theme, m_lastCanvas);
    }
}

void Context::EndFrame(ICanvas& canvas) {
    m_lastCanvas = &canvas;
    canvas.SetDefaultFontStyle(m_theme.DefaultFontStyle());

    // Balance any unclosed container, zone, identity, and modal scopes
    while (m_containerStack.size() > 1) {
        m_containerStack.pop_back();
    }
    m_zoneStack.clear();
    m_idStack.clear();
    m_focus.ClearActiveFocusOwners();
    m_overlays.ClearActiveModalStack();
    m_framePhase = FramePhase::PostLayout;

    const Vec2 logicalSize = m_viewportSize / m_pixelsPerDp;

    // Resolve shell styling and safe-area insets before pure geometric layout passes
    Solver::ResolveShellStyles(m_root, m_theme, m_safeAreaInsets);
    Solver::Measure(m_root, &canvas, m_theme);
    Solver::Arrange(m_root, Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y), m_theme, &canvas);

    // Update interactive scrollbars; re-arrange only if a scrollbar drag or track click modified scrollOffset
    if (UpdateScrollAreasRecursive(m_root)) {
        Solver::Arrange(m_root, Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y), m_theme, &canvas);
    }

    // Auto-scroll enclosing ScrollArea when software keyboard (IME) occludes the focused input field
    AutoScrollFocusedForKeyboard();

    for (keel::usize i = 0u; i < m_postLayoutCallbacks.size(); ++i) {
        const PostLayoutCallback cb = m_postLayoutCallbacks[i];
        if (cb.invoke) {
            ScopedResolvedZone zoneGuard(*this, cb.zone != nullptr ? cb.zone : &m_rootZone);
            const keel::usize prevContainerDepth = m_containerStack.size();
            keel::SmallArray<Node*, 16> containerChain;
            for (Node* p = cb.container; p != nullptr && p != m_root; p = p->parent) {
                containerChain.push_back(p);
            }
            for (keel::usize ci = containerChain.size(); ci > 0u; --ci) {
                m_containerStack.push_back(containerChain[ci - 1u]);
            }
            Transform2D liveSpace{};
            for (const Node* anc : m_containerStack) {
                liveSpace = NodeSpace(anc, liveSpace);
            }
            const Transform2D* prevSpaceOverride = m_spaceOverride;
            m_spaceOverride = &liveSpace;
            const keel::usize prevIdDepth = m_idStack.size();
            if (cb.hasIdSeed) {
                m_idStack.push_back(cb.idSeed);
            }
            cb.invoke(cb.ctx);
            while (m_idStack.size() > prevIdDepth) {
                m_idStack.pop_back();
            }
            m_spaceOverride = prevSpaceOverride;
            while (m_containerStack.size() > prevContainerDepth) {
                m_containerStack.pop_back();
            }
        }
    }
    ClearPostLayoutCallbacks();

    // Run registered end-of-frame overlay hooks (e.g. detached Toast host & Drag-and-Drop ghost preview)
    m_zoneStack.push_back(&m_rootZone);
    if (m_lastCanvas != nullptr) {
        m_lastCanvas->SetDefaultFontStyle(m_theme.DefaultFontStyle());
    }
    m_overlays.RunEndFrameHooks(*this);
    m_dragDrop.FinalizeFrame(*this);
    m_zoneStack.clear();

    // Cache computed bounds, Z-order hit records, overlay hit regions, and focusable widget list for next frame
    m_hitTree.CollectFromTree(m_root, logicalSize, m_theme);
    for (const auto& builder : m_overlays.GetOverlayHitBuilders()) {
        if (builder.invoke) {
            m_spaceOverride = &builder.space;
            m_runningOverlayHitBuilder = true;
            m_overlayBuilderZLayer = builder.scopeZLayer;
            m_overlayBuilderPortalId = builder.ownerPortalId;
            builder.invoke(builder.ctx);
            m_runningOverlayHitBuilder = false;
            m_overlayBuilderZLayer = 0;
            m_overlayBuilderPortalId = Id::Null();
            m_spaceOverride = nullptr;
        }
    }
    m_overlays.ClearOverlayHitBuilders();
    m_overlays.CommitOverlayHitRegions();
    m_hitTree.CommitFrame();
    m_focus.CommitFrame();

    // Resolve CSD window drag & control regions in frame logical coordinates for OS hit-testing
    m_prevWindowDragRects.clear();
    for (const Rect& r : m_currWindowDragRects) {
        if (r.w > 0.0f && r.h > 0.0f) {
            m_prevWindowDragRects.push_back(r);
        }
    }
    for (const Id nid : m_currWindowDragNodes) {
        const Rect r = m_hitTree.GetPrevFrameBounds(nid);
        if (r.w > 0.0f && r.h > 0.0f) {
            m_prevWindowDragRects.push_back(r);
        }
    }
    m_prevWindowControlRegions.clear();
    for (const auto& cr : m_currWindowControlRects) {
        if (cr.rect.w > 0.0f && cr.rect.h > 0.0f) {
            m_prevWindowControlRegions.push_back(cr);
        }
    }
    for (const auto& cn : m_currWindowControlNodes) {
        const Rect r = m_hitTree.GetPrevFrameBounds(cn.nodeId);
        if (r.w > 0.0f && r.h > 0.0f) {
            m_prevWindowControlRegions.push_back(WindowControlRect{.region = cn.region, .rect = r});
        }
    }
    m_prevWindowFrameInsetDp = m_currWindowFrameInsetDp;

    if (const Id portalId = m_overlays.GetOpenPopupPortalId(); portalId.IsValid()) {
        const Rect portalRect = m_hitTree.GetPrevUnclippedBounds(portalId);
        if (portalRect.w > 0.0f && portalRect.h > 0.0f) {
            m_overlays.UpdateOpenPopupRect(portalRect);
        }
    }

    // Suspend focus from occluded background widgets when a Modal opens, and restore it when all Modals close
    if (m_overlays.HasCurrFrameModals()) {
        const Id curFocused = m_focus.GetFocusedId();
        if (curFocused.IsValid()) {
            const Id topModalId = m_overlays.GetCurrFrameModalId();
            if (!m_focus.IsInsideModal(topModalId, curFocused)) {
                if (!m_focus.GetSavedFocusBeforeModal().IsValid()) {
                    m_focus.SetSavedFocusBeforeModal(curFocused);
                }
                if (m_editState.id == curFocused) {
                    FlushActiveEditHistory();
                    m_editState.id = Id::Null();
                }
                if (m_customTextEditId == curFocused) {
                    m_customTextEditId = Id::Null();
                }
                m_focus.SetFocusedId(Id::Null());
                m_focus.SetFocusVisible(false);
                m_suspendDirectEditInput = false;
            }
        }
    } else if (m_focus.GetSavedFocusBeforeModal().IsValid()) {
        if (!m_focus.GetFocusedId().IsValid()) {
            const Id saved = m_focus.GetSavedFocusBeforeModal();
            if (m_focus.IsInPrevFocusables(saved)) {
                m_focus.SetFocusedId(saved);
                m_focus.SetFocusVisible(m_focus.GetInputModality() == InputModality::Keyboard);
            }
        }
        m_focus.SetSavedFocusBeforeModal(Id::Null());
    }

    // Reset single-frame mouse, touch, and keyboard impulse states
    m_mouseClickedButtons = {};
    m_mouseReleasedButtons = {};
    m_mouseDoubleClicked = false;
    m_mouseWheel = {0.0f, 0.0f};
    m_touchScrollDeltaDp = {0.0f, 0.0f};
    m_pinchPanDeltaDp = {0.0f, 0.0f};
    m_pinchScaleAccum = 1.0f;
    if (m_touchPoints.empty()) {
        m_touchSuppressClick = false;
        m_touchDragClaimed = false;
        if (m_touchReleaseHoverResetPending) {
            m_touchReleaseHoverResetPending = false;
            m_mousePos = {-10000.0f, -10000.0f};
            m_mousePosPx = {-10000.0f, -10000.0f};
            RequestRepaint(1);
        }
    }
    m_keyPressed = {};
    m_keyReleased = {};
    if (!AnyMouseDownRaw()) {
        m_focus.SetActiveId(Id::Null());
    }

    DispatchDeferredAccelerators();

    // Evaluate overlay state transitions and compute minimal disjoint dirty damage rectangles
    const OverlayDamageSummary ovSummary = m_overlays.FinalizeFrameState(*this, canvas, logicalSize, m_mousePos, m_theme);
    m_framePhase = FramePhase::Rendering;
    const EditSnapshotInfo editInfo{
        .id = m_editState.id,
        .text = m_editState.text.as_ref(),
        .cursor = m_editState.cursor,
        .selectionAnchor = m_editState.selectionAnchor,
        .cursorVisible = IsCursorVisible()
    };
    const OverlayDamageInfo ovDamageInfo{
        .anyOverlayStateChanged = ovSummary.anyOverlayStateChanged,
        .hasActiveFullRepaintOverlay = ovSummary.hasActiveFullRepaintOverlay
    };
    bool anyDebugBounds = false;
    bool anyInspectMode = false;
    m_damage.ComputeFrameDamage(
        m_root,
        logicalSize,
        m_theme,
        m_locale,
        editInfo,
        keel::ArrayRef<Rect>(ovSummary.popupDamageRects.data(), ovSummary.popupDamageRects.size()),
        m_inspector.IsDebugBounds(),
        m_inspector.IsInspectMode(),
        m_inspector.HadDebugBoundsLastFrame(),
        m_inspector.HadInspectModeLastFrame(),
        ovDamageInfo,
        anyDebugBounds,
        anyInspectMode
    );
    m_inspector.CommitFrameState(anyDebugBounds, anyInspectMode);
    m_lastEndFrameHasTooltip = ovSummary.hasTooltip;
    m_lastEndFrameDebugBounds = anyDebugBounds;
    m_lastEndFrameInspectMode = anyInspectMode;

    // Overlays draw (and query the context) in the space they were registered from
    auto invokeOverlay = [&](const OverlayPass& pass, ICanvas& sink) {
        const ICanvas::ScopedDefaultFont fontScope(&sink, pass.defaultFontStyle);
        const bool transformed = !pass.space.IsIdentity();
        if (transformed) {
            sink.PushTransform(pass.space);
        }
        m_spaceOverride = &pass.space;
        pass.invoke(pass.ctx, sink);
        m_spaceOverride = nullptr;
        if (transformed) {
            sink.PopTransform();
        }
    };

    auto runOverlayPasses = [&](ICanvas& sink, OverlayLayer targetLayer, const Rect& clipBounds, bool intersectWithClip) {
        for (const auto& pass : m_overlays.GetOverlayPasses()) {
            if (pass.layer != targetLayer) continue;
            if (pass.clipRect.w > 0.0f && pass.clipRect.h > 0.0f) {
                if (intersectWithClip) {
                    const Rect clip = pass.clipRect.Intersect(clipBounds);
                    if (clip.w <= 0.0f || clip.h <= 0.0f) continue;
                    sink.PushClip(clip);
                    invokeOverlay(pass, sink);
                    sink.PopClip();
                } else {
                    if (!pass.clipRect.Intersects(clipBounds)) continue;
                    sink.PushClip(pass.clipRect);
                    invokeOverlay(pass, sink);
                    sink.PopClip();
                }
            } else {
                invokeOverlay(pass, sink);
            }
        }
    };

    // If damage exists, clear target buffer and rasterize scene graph
    if (m_damage.HasDirtyDamage()) {
        const keel::u32 vpW = keel::as<keel::u32>(m_viewportSize.x);
        const keel::u32 vpH = keel::as<keel::u32>(m_viewportSize.y);
        canvas.Begin(vpW, vpH, m_pixelsPerDp);

        auto renderFullPass = [&](ICanvas& sink, const Rect& dirty) {
            sink.PushClip(dirty);
            sink.Clear(m_clearColor);
            RenderNodeRecursive(m_root, sink, dirty, m_theme);
            runOverlayPasses(sink, OverlayLayer::Panel, dirty, false);
            RenderModalsRecursive(m_root, sink, dirty, m_theme);
            runOverlayPasses(sink, OverlayLayer::Portal, dirty, false);
            runOverlayPasses(sink, OverlayLayer::Popup, dirty, false);
            runOverlayPasses(sink, OverlayLayer::Notification, dirty, false);
            if (ovSummary.hasTooltip) {
                m_overlays.RenderTooltipOverlay(sink, logicalSize, m_mousePos, m_theme);
            }
            if (anyDebugBounds) {
                m_inspector.RenderDebugBounds(m_root, sink, m_theme);
            }
            if (anyInspectMode) {
                m_inspector.RenderInspectOverlay(m_root, sink, logicalSize, m_mousePos, m_theme, m_hitTree);
            }
            sink.PopClip();
        };

        auto renderDirtyRectPass = [&](ICanvas& sink, const Rect& dr) {
            sink.PushClip(dr);
            sink.Clear(m_clearColor, dr);
            RenderNodeRecursive(m_root, sink, dr, m_theme);
            runOverlayPasses(sink, OverlayLayer::Panel, dr, true);
            RenderModalsRecursive(m_root, sink, dr, m_theme);
            runOverlayPasses(sink, OverlayLayer::Portal, dr, true);
            runOverlayPasses(sink, OverlayLayer::Popup, dr, true);
            runOverlayPasses(sink, OverlayLayer::Notification, dr, true);
            if (ovSummary.hasTooltip && ovSummary.tooltipDamageRect.Intersects(dr)) {
                m_overlays.RenderTooltipOverlay(sink, logicalSize, m_mousePos, m_theme);
            }
            sink.PopClip();
        };

        if (m_damage.IsFullRepaint()) {
            const Rect dirty = m_damage.GetDirtyRect();
            if (m_drawListEnabled) {
                m_drawList.Reset(&m_arena);
                DrawListRecorder recorder(m_drawList, &canvas);
                recorder.Begin(vpW, vpH, m_pixelsPerDp);
                renderFullPass(recorder, dirty);
                if (recorder.HadPartialFlush()) {
                    recorder.FlushToTarget();
                } else {
                    canvas.Submit(m_drawList);
                }
            } else {
                renderFullPass(canvas, dirty);
            }
            canvas.End();
        } else {
            for (const Rect& dr : m_damage.GetDirtyRects()) {
                if (m_drawListEnabled) {
                    m_drawList.Reset(&m_arena);
                    DrawListRecorder recorder(m_drawList, &canvas);
                    recorder.Begin(vpW, vpH, m_pixelsPerDp);
                    renderDirtyRectPass(recorder, dr);
                    if (recorder.HadPartialFlush()) {
                        recorder.FlushToTarget();
                    } else {
                        canvas.Submit(m_drawList);
                    }
                } else {
                    renderDirtyRectPass(canvas, dr);
                }
                canvas.End();
            }
        }
    }

    if (m_endFrameHook != nullptr) {
        m_endFrameHook(*this, canvas, m_endFrameHookCtx);
    }

    m_pendingKeyEvents.clear();
    m_pendingTextInput.clear();
    m_droppedFiles.clear();

    bool trimmedAny = m_stateStore.Maintain(
        m_frameIndex,
        m_currentTimeSec,
        m_repaintFrames,
        m_focus.GetFocusedId(),
        m_focus.GetActiveId()
    );
    if (!m_focus.GetFocusedId().IsValid() && !m_editState.id.IsValid() && m_editState.TrimIdleMemory()) {
        trimmedAny = true;
    }

    if (trimmedAny) {
        keel::memory_trim();
    }

    if (m_repaintFrames > 0) {
        --m_repaintFrames;
    }
    m_containerStack.clear();
    m_framePhase = FramePhase::Idle;
}

namespace {

/// Masks outer corner wedges when a rounded clipping container hosts children that actually touch
/// the corner regions (e.g. full-bleed toolbars, titlebars, or sidebars) so rectangular child fills
/// never bleed outside the parent's rounded corners.
void MaskRoundedContainerCorners(
    ICanvas& canvas,
    const Node* node,
    const Rect& childClipRect,
    Color clearColor
) {
    if (!node || !node->clipChildren || node->cornerRadius <= 1.5f || node->firstChild == nullptr) {
        return;
    }

    const Rect& r = node->computedRect;
    const keel::f32 rad = keel::clamp(node->cornerRadius, 0.0f, keel::min(r.w, r.h) * 0.5f);
    if (rad <= 1.5f) {
        return;
    }

    const Rect tlCorner(r.x, r.y, rad, rad);
    const Rect trCorner(r.Right() - rad, r.y, rad, rad);
    const Rect blCorner(r.x, r.Bottom() - rad, rad, rad);
    const Rect brCorner(r.Right() - rad, r.Bottom() - rad, rad, rad);
    bool maskTL = false;
    bool maskTR = false;
    bool maskBL = false;
    bool maskBR = false;
    for (const Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
        if (child->IsGlobalPortal()) continue;
        const Rect childBounds = NodeLocalTransform(child).Apply(child->computedRect).Intersect(childClipRect);
        if (childBounds.w <= 0.0f || childBounds.h <= 0.0f) continue;
        if (childBounds.Intersects(tlCorner)) maskTL = true;
        if (childBounds.Intersects(trCorner)) maskTR = true;
        if (childBounds.Intersects(blCorner)) maskBL = true;
        if (childBounds.Intersects(brCorner)) maskBR = true;
        if (maskTL && maskTR && maskBL && maskBR) break;
    }
    if (!(maskTL || maskTR || maskBL || maskBR)) {
        return;
    }

    keel::SmallArray<Color, 8> semiLayers;
    Color outerBg = clearColor;
    for (const Node* anc = node->parent; anc != nullptr; anc = anc->parent) {
        if (anc->backgroundColor.a == 255u) {
            outerBg = anc->backgroundColor;
            break;
        }
        if (anc->backgroundColor.a > 0u) {
            semiLayers.push_back(anc->backgroundColor);
        }
    }
    for (keel::usize li = semiLayers.size(); li > 0u; --li) {
        const Color layer = semiLayers[li - 1u];
        outerBg = Color::Mix255(outerBg, layer.WithAlpha(255u), layer.a);
    }
    if (outerBg.a == 0u) {
        return;
    }

    const keel::i32 steps = keel::ceil_i32(rad);
    for (keel::i32 i = 0; i < steps; ++i) {
        const keel::f32 dy = keel::as<keel::f32>(i);
        const keel::f32 rem = keel::max(0.0f, rad - dy - 0.35f);
        const keel::f32 dx = keel::max(0.0f, rad - keel::sqrt(keel::max(0.0f, rad * rad - rem * rem)));
        if (dx > 0.25f) {
            const keel::f32 w = keel::min(dx + 0.5f, r.w * 0.5f);
            const keel::f32 h = keel::min(1.25f, r.h - dy);
            if (maskTL) canvas.DrawRect(Rect(r.x, r.y + dy, w, h), outerBg);
            if (maskTR) canvas.DrawRect(Rect(r.Right() - w, r.y + dy, w, h), outerBg);
            if (maskBL) canvas.DrawRect(Rect(r.x, r.Bottom() - dy - h, w, h), outerBg);
            if (maskBR) canvas.DrawRect(Rect(r.Right() - w, r.Bottom() - dy - h, w, h), outerBg);
        }
    }
}

} // namespace

void Context::RenderNodeRecursive(Node* node, ICanvas& canvas, const Rect& dirtyRect, const UiTheme& parentTheme) {
    if (!node) return;
    if (node->computedRect.w <= 0.0f || node->computedRect.h <= 0.0f) return;
    // A scaled node draws itself and its subtree in its local space; `dirtyRect` arrives in the parent's
    const Transform2D local = NodeLocalTransform(node);
    const Rect cullRect = (node->type == NodeType::AnchoredOverlay)
        ? node->computedRect.Inset(-16.0f)
        : node->computedRect;
    if (!node->IsGlobalPortal() && !local.Apply(cullRect).Intersects(dirtyRect)) return;
    const bool transformed = !local.IsIdentity();
    if (transformed) {
        canvas.PushTransform(local);
    }
    const Rect nodeDirty = transformed ? local.Invert(dirtyRect) : dirtyRect;

    const UiTheme& activeTheme = node->GetTheme(parentTheme);
    const ICanvas::ScopedDefaultFont fontScope(&canvas, activeTheme.DefaultFontStyle());

    // 1. Render container surface background & shadow before children via active IStylePainter
    const bool isContainerSurface = (!node->IsSelfPaintedWidget() && !node->IsGlobalPortal());
    const NodeGradients nodeGrads = isContainerSurface ? GetNodeGradients(node) : NodeGradients{};
    const SurfaceRole nodeSurfRole = node->GetSurfaceRole();
    const SurfaceRole resolvedSurfaceRole = (nodeSurfRole != SurfaceRole::None)
        ? nodeSurfRole
        : (((node->borderColor.a > 0 || nodeGrads.border != nullptr) && node->borderWidth > 0.0f) ? SurfaceRole::Flat : SurfaceRole::None);
    const SurfacePaintParams surfParams{
        .rect = node->computedRect,
        .role = resolvedSurfaceRole,
        .dockSeam = node->GetDockSeam(),
        .radius = node->cornerRadius,
        .explicitRadius = node->explicitRadius != 0,
        .bg = node->backgroundColor,
        .border = node->borderColor,
        .borderWidth = node->borderWidth,
        .explicitBorder = node->explicitBorder != 0,
        .elevation = (resolvedSurfaceRole == SurfaceRole::Raised) ? Elevation::Md
                   : ((resolvedSurfaceRole == SurfaceRole::Popup || (resolvedSurfaceRole == SurfaceRole::Window && node->borderWidth > 0.0f)) ? Elevation::Lg : Elevation::None),
        .bgGradient = nodeGrads.bg ? keel::Optional<const Gradient&>(*nodeGrads.bg) : keel::kNullOpt,
        .borderGradient = nodeGrads.border ? keel::Optional<const Gradient&>(*nodeGrads.border) : keel::kNullOpt,
        .title = (node->type == NodeType::Card) ? node->text : keel::StringRef{},
        .active = (node->active != 0)
    };
    const bool hasContainerBorder = HasNodeContainerFrame(node);
    if (isContainerSurface && (node->backgroundColor.a > 0 || nodeGrads.bg != nullptr)) {
        activeTheme.Painter().DrawSurfaceBg(canvas, activeTheme, surfParams);
    }

    // Render specific widget contents
    if (node->renderFn) {
        node->renderFn(node, canvas, activeTheme);
    }
    const NodeCustomPaint customPaint = GetNodeCustomPaint(node);
    if (customPaint.underlayThunk != nullptr && customPaint.underlayObj != nullptr) {
        customPaint.underlayThunk(customPaint.underlayObj, canvas, node->computedRect, activeTheme);
    }

    keel::f32 borderInset = 0.0f;
    const Rect innerContainerRect = hasContainerBorder
        ? GetNodeInnerBorderRect(node, activeTheme, &borderInset)
        : node->computedRect;

    const bool roundedOverride = (node->explicitRadius != 0) && (node->cornerRadius > 0.01f);
    const bool useBevel = (activeTheme.Painter().GetChromeMetrics(activeTheme).frameBevelInset > 0.0f) && !roundedOverride;
    const keel::f32 effOuterRadius = useBevel ? 0.0f : node->cornerRadius;
    const keel::f32 innerRadius = keel::max(0.0f, effOuterRadius - borderInset);
    const RenderFunc chromeFn = (node->panelHooks && node->panelHooks->renderChrome)
        ? node->panelHooks->renderChrome
        : nullptr;

    Rect childClipRect = node->computedRect;
    Rect childDirtyRect = nodeDirty;
    const bool nativeRoundedClip = canvas.SupportsRoundedClip();
    bool pushedOuterClip = false;
    bool pushedChildClip = false;

    if (node->clipChildren) {
        childClipRect = GetNodeContentClipRect(node, activeTheme).Intersect(innerContainerRect);
        const bool sameAsInner =
            keel::abs(childClipRect.x - innerContainerRect.x) < 0.01f &&
            keel::abs(childClipRect.y - innerContainerRect.y) < 0.01f &&
            keel::abs(childClipRect.w - innerContainerRect.w) < 0.01f &&
            keel::abs(childClipRect.h - innerContainerRect.h) < 0.01f;

        if (chromeFn != nullptr || (nativeRoundedClip && innerRadius > 0.5f)) {
            if (nativeRoundedClip && innerRadius > 0.5f) {
                canvas.PushRoundedClip(innerContainerRect, innerRadius);
            } else {
                canvas.PushClip(innerContainerRect);
            }
            pushedOuterClip = true;
            if (!sameAsInner) {
                canvas.PushClip(childClipRect);
                pushedChildClip = true;
            }
        } else {
            canvas.PushClip(childClipRect);
            pushedChildClip = true;
        }
        childDirtyRect = nodeDirty.Intersect(childClipRect);
    }

    // Recurse on children (skip out-of-flow overlays during normal tree walk; overlays render in RenderModalsRecursive)
    if (childDirtyRect.w > 0.0f && childDirtyRect.h > 0.0f) {
        for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
            if (child->IsOutOfFlow()) continue;
            RenderNodeRecursive(child, canvas, childDirtyRect, activeTheme);
        }
    }

    if (pushedChildClip) {
        canvas.PopClip();
    }

    // Internal container chrome (e.g. ScrollArea scrollbars) renders inside the container's rounded clip & border
    if (chromeFn != nullptr) {
        chromeFn(node, canvas, activeTheme);
    }

    // Local anchored overlays (e.g. TextArea Find/Replace) render above host contents & scrollbars inside host clip
    if (childDirtyRect.w > 0.0f && childDirtyRect.h > 0.0f) {
        bool pushedOverlayClip = false;
        for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
            if (child->type == NodeType::AnchoredOverlay) {
                if (node->clipChildren && !pushedOuterClip && !pushedOverlayClip) {
                    canvas.PushClip(innerContainerRect);
                    pushedOverlayClip = true;
                }
                RenderNodeRecursive(child, canvas, childDirtyRect, activeTheme);
            }
        }
        if (pushedOverlayClip) {
            canvas.PopClip();
        }
    }

    if (pushedOuterClip) {
        canvas.PopClip();
    }

    // Legacy fallback corner mask ONLY for canvases without native PushRoundedClip (e.g. legacy 2D SDL renderer)
    if (isContainerSurface && !nativeRoundedClip) {
        MaskRoundedContainerCorners(canvas, node, innerContainerRect, m_clearColor);
    }

    // 2. Render container border / 3D bevel / directional sheen / dock seam on top of children & internal chrome
    if (hasContainerBorder) {
        activeTheme.Painter().DrawSurfaceFrame(canvas, activeTheme, surfParams);
    }

    // Render post-pass external overlay decorations (after border and outside clip)
    if (node->postRenderFn) {
        node->postRenderFn(node, canvas, activeTheme);
    }
    if (customPaint.overlayThunk != nullptr && customPaint.overlayObj != nullptr) {
        customPaint.overlayThunk(customPaint.overlayObj, canvas, node->computedRect, activeTheme);
    }

    if (transformed) {
        canvas.PopTransform();
    }
}

void Context::RenderModalsRecursive(Node* node, ICanvas& canvas, const Rect& dirtyRect, const UiTheme& parentTheme) {
    if (!node) return;
    const UiTheme& activeTheme = node->GetTheme(parentTheme);
    const ICanvas::ScopedDefaultFont fontScope(&canvas, activeTheme.DefaultFontStyle());

    for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
        if (child->type == NodeType::Modal) {
            const Rect backdropClip = GetNodeContentClipRect(child, activeTheme);
            if (backdropClip.w > 0.0f && backdropClip.h > 0.0f) {
                canvas.PushClip(backdropClip);
                RenderNodeRecursive(child, canvas, dirtyRect, activeTheme);
                canvas.PopClip();
            } else {
                RenderNodeRecursive(child, canvas, dirtyRect, activeTheme);
            }
        } else if (child->type == NodeType::Popover) {
            RenderNodeRecursive(child, canvas, dirtyRect, activeTheme);
        }
        // Modals nested in a scaled subtree render in that subtree's space
        const Transform2D childLocal = NodeLocalTransform(child);
        if (childLocal.IsIdentity()) {
            RenderModalsRecursive(child, canvas, dirtyRect, activeTheme);
        } else {
            canvas.PushTransform(childLocal);
            RenderModalsRecursive(child, canvas, childLocal.Invert(dirtyRect), activeTheme);
            canvas.PopTransform();
        }
    }
}

void Context::SetThemeMode(ThemeMode mode) noexcept {
    if (m_theme.mode != mode) {
        m_theme.SetMode(mode);
        m_clearColor = m_theme.palette.background;
        InvalidateAll();
    }
}

void Context::SetDebugBounds(bool enabled) noexcept {
    if (m_inspector.SetDebugBounds(enabled)) {
        InvalidateAll();
    }
}

void Context::SetInspectMode(bool enabled) noexcept {
    if (m_inspector.SetInspectMode(enabled)) {
        InvalidateAll();
    }
}

void Context::RegisterWindowDragRect(Rect rect) {
    const Rect frameRect = CurrentSpace().Apply(rect);
    if (frameRect.w > 0.0f && frameRect.h > 0.0f) {
        m_currWindowDragRects.push_back(frameRect);
    }
}

void Context::RegisterWindowDragNode(Id nodeId) {
    if (nodeId.IsValid()) {
        m_currWindowDragNodes.push_back(nodeId);
    }
}

void Context::RegisterWindowControlRect(WindowHitRegion region, Rect rect) {
    const Rect frameRect = CurrentSpace().Apply(rect);
    if (frameRect.w > 0.0f && frameRect.h > 0.0f) {
        m_currWindowControlRects.push_back(WindowControlRect{.region = region, .rect = frameRect});
    }
}

void Context::RegisterWindowControlNode(WindowHitRegion region, Id nodeId) {
    if (nodeId.IsValid()) {
        m_currWindowControlNodes.push_back(WindowControlNodeRef{.region = region, .nodeId = nodeId});
    }
}

void Context::ResetMouseButtonsAfterModalDialog() noexcept {
    m_mouseDownButtons = {};
    m_mouseClickedButtons = {};
    m_mouseReleasedButtons = {};
    m_mouseDoubleClicked = false;
    m_dragDrop.Cancel();
    m_focus.SetActiveId(Id::Null());
    InvalidateAll();
}

WindowHitRegion Context::ResolveWindowHitRegion(Vec2 logicalPos, keel::f32 resizeBorderDp) const noexcept {
    const bool resizable = m_windowHost.isResizable ? m_windowHost.isResizable() : true;
    const bool maximized = m_windowHost.isMaximized ? m_windowHost.isMaximized() : false;
    const bool outerFrame = m_windowHost.hasOuterResizeFrame ? m_windowHost.hasOuterResizeFrame() : false;
    return ResolveWindowHitRegion(logicalPos, resizable, maximized, resizeBorderDp, outerFrame);
}

WindowHitRegion Context::ResolveWindowHitRegion(
    Vec2 logicalPos,
    bool resizable,
    bool maximized,
    keel::f32 resizeBorderDp,
    bool outerResizeFrame
) const noexcept {
    const Vec2 logicalSize = (m_pixelsPerDp > 0.001f) ? (m_viewportSize / m_pixelsPerDp) : m_viewportSize;

    // 1. 8-edge window resize borders with generous L-shaped corner arms (only when resizable and not maximized)
    if (resizable && !maximized && logicalSize.x > 16.0f && logicalSize.y > 16.0f && resizeBorderDp > 0.0f) {
        const keel::f32 b = resizeBorderDp;
        const keel::f32 corner = keel::min(keel::max(b * 2.5f, 16.0f), keel::min(logicalSize.x, logicalSize.y) * 0.25f);
        const bool insideX = logicalPos.x >= -1.0f && logicalPos.x <= (logicalSize.x + 1.0f);
        const bool insideY = logicalPos.y >= -1.0f && logicalPos.y <= (logicalSize.y + 1.0f);
        if (insideX && insideY) {
            const keel::f32 sideB = outerResizeFrame ? m_prevWindowFrameInsetDp : b;
            const bool onLeft   = (sideB > 0.0f) && (logicalPos.x < sideB);
            const bool onRight  = (sideB > 0.0f) && (logicalPos.x >= (logicalSize.x - sideB));
            const bool onTop    = logicalPos.y < b;
            const bool onBottom = (sideB > 0.0f) && (logicalPos.y >= (logicalSize.y - sideB));

            const bool nearLeft   = logicalPos.x < corner;
            const bool nearRight  = logicalPos.x >= (logicalSize.x - corner);
            const bool nearTop    = logicalPos.y < corner;
            const bool nearBottom = logicalPos.y >= (logicalSize.y - corner);

            if ((onTop && nearLeft) || (onLeft && nearTop))         return WindowHitRegion::ResizeTopLeft;
            if ((onTop && nearRight) || (onRight && nearTop))       return WindowHitRegion::ResizeTopRight;
            if ((onBottom && nearLeft) || (onLeft && nearBottom))   return WindowHitRegion::ResizeBottomLeft;
            if ((onBottom && nearRight) || (onRight && nearBottom)) return WindowHitRegion::ResizeBottomRight;
            if (onLeft)   return WindowHitRegion::ResizeLeft;
            if (onRight)  return WindowHitRegion::ResizeRight;
            if (onTop)    return WindowHitRegion::ResizeTop;
            if (onBottom) return WindowHitRegion::ResizeBottom;
        }
    }

    // Active modal backdrop or any popup/popover/overlay covering logicalPos always receives client input
    if (m_overlays.GetPrevFrameModalId().IsValid() ||
        m_overlays.HadModalOverlayLastFrame() ||
        IsPointInOpenPopup(logicalPos)) {
        return WindowHitRegion::Client;
    }
    for (const auto& ov : m_overlays.GetPrevOverlayHitRegions()) {
        if (keel::as<keel::u8>(ov.layer) >= keel::as<keel::u8>(OverlayLayer::Portal) &&
            ov.rect.Contains(logicalPos)) {
            return WindowHitRegion::Client;
        }
    }
    for (const auto& rec : m_hitTree.GetPrevHitNodes()) {
        if (rec.zLayer >= 2u && rec.blocksHit && rec.rect.Contains(logicalPos)) {
            return WindowHitRegion::Client;
        }
    }

    // 2. Registered semantic window control buttons (Minimize / Maximize / Close)
    for (const auto& ctrl : m_prevWindowControlRegions) {
        const bool isResizeReg =
            keel::as<keel::u8>(ctrl.region) >= keel::as<keel::u8>(WindowHitRegion::ResizeLeft) &&
            keel::as<keel::u8>(ctrl.region) <= keel::as<keel::u8>(WindowHitRegion::ResizeBottomRight);
        if (isResizeReg && (!resizable || maximized)) {
            continue;
        }
        if (ctrl.rect.Contains(logicalPos)) {
            return ctrl.region;
        }
    }

    // 3. Registered window drag regions (Caption unless covered by an interactive widget)
    bool inDragRect = false;
    for (const Rect& r : m_prevWindowDragRects) {
        if (r.Contains(logicalPos)) {
            inDragRect = true;
            break;
        }
    }
    if (!inDragRect) {
        return WindowHitRegion::Client;
    }

    // Future-proof check: any non-passive node, overlay portal (zLayer >= 2), or focusable widget keeps Client input
    if (m_hitTree.HasInteractiveHitAt(logicalPos, m_focus)) {
        return WindowHitRegion::Client;
    }

    return WindowHitRegion::Caption;
}

void Context::SetVirtualFsRootBoundary(keel::StringRef rootBoundary) {
    m_virtualFsRootBoundary = rootBoundary.empty()
        ? keel::String{}
        : NormalizePathOrExpandTilde(rootBoundary);
}

FileDialogResult ShowFileDialog(Context& ui, const FileDialogOptions& opts) {
    const WindowHostService& host = ui.GetWindowHostService();
    if (!host.showFileDialog) {
        return FileDialogResult{.accepted = false, .supported = false, .paths = {}};
    }
    FileDialogOptions effectiveOpts = opts;
    if (effectiveOpts.rootBoundary.empty() && !ui.GetVirtualFsRootBoundary().empty()) {
        effectiveOpts.rootBoundary = ui.GetVirtualFsRootBoundary();
    }
    if (!effectiveOpts.showHiddenFiles && ui.GetVirtualFsShowHiddenFiles()) {
        effectiveOpts.showHiddenFiles = true;
    }
    FileDialogResult res = host.showFileDialog(effectiveOpts);
    ui.ResetMouseButtonsAfterModalDialog();
    return res;
}

FileDialogResult ShowOpenFileDialog(Context& ui, FileDialogOptions opts) {
    opts.kind = FileDialogKind::OpenFile;
    return ShowFileDialog(ui, opts);
}

FileDialogResult ShowOpenFilesDialog(Context& ui, FileDialogOptions opts) {
    opts.kind = FileDialogKind::OpenFiles;
    return ShowFileDialog(ui, opts);
}

FileDialogResult ShowSaveFileDialog(Context& ui, FileDialogOptions opts) {
    opts.kind = FileDialogKind::SaveFile;
    return ShowFileDialog(ui, opts);
}

FileDialogResult ShowSelectFolderDialog(Context& ui, FileDialogOptions opts) {
    opts.kind = FileDialogKind::SelectFolder;
    return ShowFileDialog(ui, opts);
}

void ShowFileDialogAsync(
    Context& ui,
    FileDialogOptions opts,
    keel::Function<void(FileDialogResult)> onDone
) {
    if (opts.rootBoundary.empty() && !ui.GetVirtualFsRootBoundary().empty()) {
        opts.rootBoundary = ui.GetVirtualFsRootBoundary();
    }
    if (!opts.showHiddenFiles && ui.GetVirtualFsShowHiddenFiles()) {
        opts.showHiddenFiles = true;
    }
    const WindowHostService& host = ui.GetWindowHostService();
    if (host.showFileDialogAsync) {
        host.showFileDialogAsync(opts, keel::move(onDone));
        return;
    }
    FileDialogResult res = ShowFileDialog(ui, opts);
    if (onDone) {
        onDone(keel::move(res));
    }
}

MessageBoxChoice ShowMessageBox(Context& ui, const MessageBoxOptions& opts) {
    const WindowHostService& host = ui.GetWindowHostService();
    if (!host.showMessageBox) {
        return MessageBoxChoice::Cancel;
    }
    const MessageBoxChoice choice = host.showMessageBox(opts);
    ui.ResetMouseButtonsAfterModalDialog();
    return choice;
}

keel::StringRef FileManagerDisplayName() noexcept {
#if defined(_WIN32) && !defined(KEEL_FREESTANDING)
    return "File Explorer";
#elif defined(__APPLE__)
    return "Finder";
#else
    return "File Manager";
#endif
}

bool SupportsFileDialogs(const Context& ui) noexcept {
    const WindowHostService& host = ui.GetWindowHostService();
    return host.supportsFileDialogs ? host.supportsFileDialogs() : false;
}

bool SupportsMultiWindow(const Context& ui) noexcept {
    const WindowHostService& host = ui.GetWindowHostService();
    return host.supportsMultiWindow ? host.supportsMultiWindow() : false;
}

bool SupportsWindowClose(const Context& ui) noexcept {
    const WindowHostService& host = ui.GetWindowHostService();
    return host.supportsWindowClose ? host.supportsWindowClose() : false;
}

bool SupportsFileManagerReveal(const Context& ui) noexcept {
    const WindowHostService& host = ui.GetWindowHostService();
    return host.supportsFileManagerReveal ? host.supportsFileManagerReveal() : false;
}

bool RevealInFileManager(Context& ui, keel::StringRef path, bool selectItem) {
    if (path.empty()) {
        return false;
    }
    const WindowHostService& host = ui.GetWindowHostService();
    if (!host.revealInFileManager) {
        return false;
    }
    return host.revealInFileManager(path, selectItem);
}

bool SupportsVirtualFileTransfer(const Context& ui) noexcept {
    const WindowHostService& host = ui.GetWindowHostService();
    return host.supportsVirtualFileTransfer ? host.supportsVirtualFileTransfer() : false;
}

void ImportVirtualFilesAsync(
    Context& ui,
    keel::StringRef destDir,
    keel::ArrayRef<FileDialogFilter> filters,
    bool allowMultiple,
    keel::Function<void(FileDialogResult)> onDone
) {
    const WindowHostService& host = ui.GetWindowHostService();
    if (!host.importVirtualFilesAsync) {
        if (onDone) {
            onDone(FileDialogResult{.accepted = false, .supported = false, .paths = {}});
        }
        return;
    }
    host.importVirtualFilesAsync(destDir, filters, allowMultiple, keel::move(onDone));
}

bool DownloadVirtualFileToHost(const Context& ui, keel::StringRef vfsPath, keel::StringRef suggestedName) {
    if (vfsPath.empty()) {
        return false;
    }
    const WindowHostService& host = ui.GetWindowHostService();
    if (!host.downloadVirtualFileToHost) {
        return false;
    }
    return host.downloadVirtualFileToHost(vfsPath, suggestedName);
}

void SyncVirtualFilesystem(const Context& ui) noexcept {
    const WindowHostService& host = ui.GetWindowHostService();
    if (host.syncVirtualFilesystem) {
        host.syncVirtualFilesystem();
    }
}

namespace {

[[nodiscard]] bool PathSegmentEquals(keel::StringRef a, keel::StringRef b) noexcept {
#if defined(_WIN32) && !defined(KEEL_FREESTANDING)
    return keel::ascii_equals_ignore_case(a, b);
#else
    return a == b;
#endif
}

void SplitNormalizedPathSegments(keel::StringRef norm, keel::Array<keel::StringRef>& out) {
    out.clear();
    keel::usize pos = 0u;
    while (pos < norm.size()) {
        while (pos < norm.size() && norm[pos] == '/') {
            ++pos;
        }
        if (pos >= norm.size()) {
            break;
        }
        const keel::usize slash = norm.find('/', pos);
        const keel::usize end = (slash == keel::StringRef::npos) ? norm.size() : slash;
        out.push_back(norm.substr(pos, end - pos));
        if (slash == keel::StringRef::npos) {
            break;
        }
        pos = slash + 1u;
    }
}

} // namespace

keel::String FormatNativePath(keel::StringRef path) {
    if (path.empty()) {
        return {};
    }
    keel::String out = keel::path_normalize(path);
    constexpr char sep = keel::fs_native_sep();
    if constexpr (sep != '/') {
        for (keel::usize i = 0u; i < out.size(); ++i) {
            if (out[i] == '/') {
                out[i] = sep;
            }
        }
    }
    return out;
}

keel::String ComputeRelativeNativePath(keel::StringRef baseDir, keel::StringRef targetPath) {
    if (targetPath.empty()) {
        return {};
    }
    const keel::String targetNorm = keel::path_normalize(targetPath);
    if (baseDir.empty()) {
        return FormatNativePath(targetNorm.as_ref());
    }
    const keel::String baseNorm = keel::path_normalize(baseDir);

    keel::Array<keel::StringRef> baseSegs;
    keel::Array<keel::StringRef> targetSegs;
    SplitNormalizedPathSegments(baseNorm.as_ref(), baseSegs);
    SplitNormalizedPathSegments(targetNorm.as_ref(), targetSegs);
    if (baseSegs.empty() || targetSegs.empty()) {
        return FormatNativePath(targetNorm.as_ref());
    }
    // Different Windows drive roots (e.g. C: vs D:) cannot form a relative path.
    if (baseSegs[0u].find(':') != keel::StringRef::npos || targetSegs[0u].find(':') != keel::StringRef::npos) {
        if (!keel::ascii_equals_ignore_case(baseSegs[0u], targetSegs[0u])) {
            return FormatNativePath(targetNorm.as_ref());
        }
    }

    keel::usize common = 0u;
    const keel::usize minN = (baseSegs.size() < targetSegs.size()) ? baseSegs.size() : targetSegs.size();
    while (common < minN && PathSegmentEquals(baseSegs[common], targetSegs[common])) {
        ++common;
    }

    constexpr char sep = keel::fs_native_sep();
    keel::String rel;
    for (keel::usize i = common; i < baseSegs.size(); ++i) {
        if (!rel.empty()) {
            rel.push_back(sep);
        }
        rel.append("..");
    }
    for (keel::usize i = common; i < targetSegs.size(); ++i) {
        if (!rel.empty()) {
            rel.push_back(sep);
        }
        rel.append(targetSegs[i]);
    }
    if (rel.empty()) {
        return keel::String::from(".");
    }
    return rel;
}

keel::String NormalizePathOrExpandTilde(keel::StringRef rawPath, keel::StringRef homeOverride) {
    if (rawPath.empty()) {
        return {};
    }
    if (rawPath[0u] == '~' && (rawPath.size() == 1u || rawPath[1u] == '/' || rawPath[1u] == '\\')) {
        keel::String home;
        if (!homeOverride.empty()) {
            home = keel::path_normalize(homeOverride);
        } else if (auto hd = keel::fs_home_dir(); hd.is_ok() && !hd.value().empty()) {
            home = keel::path_normalize(hd.value().as_ref());
        }
        if (!home.empty()) {
            if (rawPath.size() == 1u) {
                return home;
            }
            const keel::StringRef rest = rawPath.substr(2u);
            if (rest.empty()) {
                return home;
            }
            return keel::path_normalize(keel::path_join(home.as_ref(), rest).as_ref());
        }
    }
    return keel::path_normalize(rawPath);
}

bool IsPathWithinBoundary(keel::StringRef candidatePath, keel::StringRef rootBoundary) {
    if (rootBoundary.empty()) {
        return true;
    }
    const keel::String bound = NormalizePathOrExpandTilde(rootBoundary);
    if (bound.empty()) {
        return true;
    }
    if (candidatePath.empty()) {
        return false;
    }
    const keel::String cand = NormalizePathOrExpandTilde(candidatePath, bound.as_ref());
    if (cand.empty()) {
        return false;
    }

    const bool boundUnc = bound.as_ref().starts_with("//");
    const bool candUnc = cand.as_ref().starts_with("//");
    if (boundUnc != candUnc) {
        return false;
    }
    const bool boundDrive = (bound.size() >= 2u && bound[1u] == ':');
    const bool candDrive = (cand.size() >= 2u && cand[1u] == ':');
    if (boundDrive != candDrive) {
        return false;
    }
    if (boundDrive && !keel::ascii_equals_ignore_case(bound.as_ref().substr(0u, 2u), cand.as_ref().substr(0u, 2u))) {
        return false;
    }
    const bool boundPosixAbs = (!boundUnc && !boundDrive && bound[0u] == '/');
    const bool candPosixAbs = (!candUnc && !candDrive && cand[0u] == '/');
    if (boundPosixAbs != candPosixAbs) {
        return false;
    }
    if (boundPosixAbs && bound.as_ref() == "/") {
        return true;
    }

    keel::Array<keel::StringRef> boundSegs;
    keel::Array<keel::StringRef> candSegs;
    SplitNormalizedPathSegments(bound.as_ref(), boundSegs);
    SplitNormalizedPathSegments(cand.as_ref(), candSegs);
    if (candSegs.size() < boundSegs.size()) {
        return false;
    }
    for (keel::usize i = 0u; i < boundSegs.size(); ++i) {
        if (!PathSegmentEquals(candSegs[i], boundSegs[i])) {
            return false;
        }
    }
    return true;
}

keel::String ClampPathToBoundary(keel::StringRef candidatePath, keel::StringRef rootBoundary) {
    if (rootBoundary.empty()) {
        return NormalizePathOrExpandTilde(candidatePath);
    }
    keel::String bound = NormalizePathOrExpandTilde(rootBoundary);
    if (bound.empty()) {
        return NormalizePathOrExpandTilde(candidatePath);
    }
    if (candidatePath.empty()) {
        return bound;
    }
    keel::String cand = NormalizePathOrExpandTilde(candidatePath, bound.as_ref());
    if (cand.empty() || !IsPathWithinBoundary(cand.as_ref(), bound.as_ref())) {
        return bound;
    }
    return cand;
}

} // namespace guikit
