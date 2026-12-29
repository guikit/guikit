#include "guikit/engine/damage_tracker.hpp"
#include "guikit/style/theme.hpp"

namespace guikit::detail {

void DamageTracker::ComputeFrameDamage(
    Node* root,
    Vec2 logicalSize,
    const UiTheme& rootTheme,
    const Locale& rootLocale,
    const EditSnapshotInfo& editInfo,
    keel::ArrayRef<Rect> extraDamageRects,
    bool debugBoundsEnabled,
    bool inspectModeEnabled,
    bool hadDebugBoundsLastFrame,
    bool hadInspectModeLastFrame,
    const OverlayDamageInfo& overlayInfo,
    bool& outAnyDebugBounds,
    bool& outAnyInspectMode
) {
    keel::HashMap<Id, WidgetSnapshot> currSnapshots;
    currSnapshots.reserve(m_prevSnapshots.size() + 16);
    keel::Array<Rect> damageRects = keel::move(m_explicitDamageRects);
    m_explicitDamageRects.clear();

    auto addDamage = [&](Rect r) {
        if (r.w > 0.0f && r.h > 0.0f) {
            damageRects.push_back(r);
        }
    };

    for (const Rect& r : extraDamageRects) {
        addDamage(r);
    }

    bool anyDebugBounds = debugBoundsEnabled;
    bool anyInspectMode = inspectModeEnabled;

    const keel::u64 rootThemeFp = rootTheme.Fingerprint();
    const keel::u64 rootLocaleFp = rootLocale.Fingerprint();

    auto collectSnapshots = [&](
        auto& self,
        Node* n,
        Rect parentClip,
        const UiTheme& parentTheme,
        keel::u64 parentThemeFp,
        const Locale& parentLocale,
        keel::u64 parentLocaleFp,
        const Transform2D& parentSpace
    ) -> void {
        if (!n) return;
        const UiTheme& activeTheme = n->GetTheme(parentTheme);
        const keel::u64 activeThemeFp = (&activeTheme == &parentTheme)
            ? parentThemeFp
            : activeTheme.Fingerprint();
        const Locale& activeLocale = (n->zone && n->zone->locale) ? *n->zone->locale : parentLocale;
        const keel::u64 activeLocaleFp = (&activeLocale == &parentLocale)
            ? parentLocaleFp
            : activeLocale.Fingerprint();
        const Transform2D space = NodeSpace(n, parentSpace);
        const Rect frameRect = space.Apply(n->computedRect);
        if (n->IsGlobalPortal()) {
            parentClip = Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y);
        }
        if (n->GetDebugBoundsOverride().value_or(false)) {
            anyDebugBounds = true;
        }
        if (n->GetInspectModeOverride().value_or(false)) {
            anyInspectMode = true;
        }
        if (n->id.IsValid()) {
            constexpr keel::f32 kLeafHaloMarginDp      = 2.0f;
            constexpr keel::f32 kCardShadowMarginDp    = 12.0f;
            constexpr keel::f32 kOverlayShadowMarginDp = 16.0f;

            WidgetSnapshot snap;
            Rect paddedNodeRect = n->IsSelfPaintedWidget() ? frameRect.Inset(-kLeafHaloMarginDp) : frameRect;
            if (n->type == NodeType::Sidebar || n->type == NodeType::BottomPanel) {
                paddedNodeRect = frameRect.Inset(-kOverlayShadowMarginDp);
            } else if (n->type == NodeType::Card ||
                       n->GetSurfaceRole() == SurfaceRole::Raised ||
                       n->GetSurfaceRole() == SurfaceRole::Popup ||
                       (n->GetSurfaceRole() == SurfaceRole::Window && n->borderWidth > 0.0f)) {
                paddedNodeRect = frameRect.Inset(-kCardShadowMarginDp);
            } else if (n->type == NodeType::Modal) {
                paddedNodeRect = frameRect.Inset(-kOverlayShadowMarginDp);
                const Rect bd = parentSpace.Apply(GetNodeContentClipRect(n, activeTheme));
                if (bd.w > 0.0f && bd.h > 0.0f) {
                    paddedNodeRect = paddedNodeRect.Union(bd);
                }
            } else if (n->type == NodeType::Popover) {
                paddedNodeRect = frameRect.Inset(-kOverlayShadowMarginDp);
            }
            snap.rect = paddedNodeRect.Intersect(parentClip);
            const bool trackHoverFlag = n->IsSelfPaintedWidget() || n->type == NodeType::TreeItem || n->type == NodeType::Element;
            snap.flags = ((trackHoverFlag && n->hovered) ? snapshot_flags::kHovered : snapshot_flags::kNone) |
                         (n->pressed ? snapshot_flags::kPressed : snapshot_flags::kNone) |
                         (n->disabled ? snapshot_flags::kDisabled : snapshot_flags::kNone) |
                         (n->checked ? snapshot_flags::kChecked : snapshot_flags::kNone) |
                         (n->active ? snapshot_flags::kActive : snapshot_flags::kNone) |
                         (n->focused ? snapshot_flags::kFocused : snapshot_flags::kNone) |
                         ((n->scroll && n->scroll->hoveredY) ? snapshot_flags::kScrollHoverY : snapshot_flags::kNone) |
                         ((n->scroll && n->scroll->activeY) ? snapshot_flags::kScrollActiveY : snapshot_flags::kNone) |
                         ((n->scroll && n->scroll->hoveredX) ? snapshot_flags::kScrollHoverX : snapshot_flags::kNone) |
                         ((n->scroll && n->scroll->activeX) ? snapshot_flags::kScrollActiveX : snapshot_flags::kNone);
            snap.bgColor = n->backgroundColor.ToUint32();
            snap.borderColor = n->borderColor.ToUint32();

            const Vec2 scrollOff = n->GetScrollOffset();
            keel::u64 h = n->visualHash;
            keel::hash_append(
                h,
                n->text,
                activeThemeFp,
                activeLocaleFp,
                n->GetScale(),
                n->GetDensity(),
                n->computedRect,
                n->borderWidth,
                n->cornerRadius,
                n->padding,
                n->gap,
                n->childCount,
                keel::as<keel::u16>(n->surfaceRoleBits),
                keel::as<keel::u16>(n->collapsedHidden),
                keel::as<keel::u8>(n->dockSeamBits),
                keel::as<keel::u8>(n->dockFlags),
                scrollOff
            );
            if (editInfo.id.IsValid() && n->id == editInfo.id) {
                snap.flags |= (editInfo.cursorVisible ? snapshot_flags::kCursorVisible : snapshot_flags::kNone) |
                              snapshot_flags::kActiveEdit;
                snap.cursor = editInfo.cursor;
                snap.selectionAnchor = editInfo.selectionAnchor;
                keel::hash_append(h, editInfo.text);
            }
            snap.visualHash = h;

            const WidgetSnapshot* prevSnap = m_prevSnapshots.get(n->id);
            if (prevSnap != nullptr) {
                if (*prevSnap != snap) {
                    const bool curValid = (snap.rect.w > 0.0f && snap.rect.h > 0.0f);
                    const bool prevValid = (prevSnap->rect.w > 0.0f && prevSnap->rect.h > 0.0f);
                    if (curValid && prevValid) {
                        addDamage(snap.rect.Union(prevSnap->rect));
                    } else if (curValid) {
                        addDamage(snap.rect);
                    } else if (prevValid) {
                        addDamage(prevSnap->rect);
                    }
                }
            } else {
                addDamage(snap.rect);
            }

            currSnapshots.put(n->id, snap);
        }

        Rect effectiveClip = parentClip;
        if (n->clipChildren || n->type == NodeType::StatusBar || n->type == NodeType::Toolbar ||
            n->type == NodeType::Sidebar || n->type == NodeType::BottomPanel) {
            effectiveClip = parentClip.Intersect(space.Apply(GetNodeContentClipRect(n, activeTheme)));
        }

        for (Node* c = n->firstChild; c != nullptr; c = c->nextSibling) {
            self(self, c, effectiveClip, activeTheme, activeThemeFp, activeLocale, activeLocaleFp, space);
        }
    };

    collectSnapshots(
        collectSnapshots,
        root,
        Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y),
        rootTheme,
        rootThemeFp,
        rootLocale,
        rootLocaleFp,
        Transform2D{}
    );
    outAnyDebugBounds = anyDebugBounds;
    outAnyInspectMode = anyInspectMode;

    // Detect removed widgets
    for (const auto& [id, prevSnap] : m_prevSnapshots) {
        if (!currSnapshots.contains(id)) {
            addDamage(prevSnap.rect);
        }
    }

    const bool debugBoundsChanged = (anyDebugBounds != hadDebugBoundsLastFrame);
    const bool inspectModeChanged = (anyInspectMode != hadInspectModeLastFrame);
    const bool anyOverlayStateChanged =
        overlayInfo.anyOverlayStateChanged || debugBoundsChanged || inspectModeChanged;
    const bool activeOverlayRequiresFullOnDamage =
        !damageRects.empty() &&
        (overlayInfo.hasActiveFullRepaintOverlay || anyDebugBounds || anyInspectMode);

    m_dirtyRects.clear();
    const keel::f32 totalViewportArea = logicalSize.x * logicalSize.y;
    if (!m_dirtyRectEnabled || m_forceFullRepaint || m_prevSnapshots.empty() ||
        anyOverlayStateChanged || activeOverlayRequiresFullOnDamage) {
        m_isFullRepaint = true;
        m_hasDirtyDamage = true;
        m_dirtyRect = Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y);
        m_dirtyRects.push_back(m_dirtyRect);
    } else if (damageRects.empty()) {
        m_isFullRepaint = false;
        m_hasDirtyDamage = false;
        m_dirtyRect = Rect{0.0f, 0.0f, 0.0f, 0.0f};
    } else {
        for (const Rect& raw : damageRects) {
            const keel::f32 x1 = keel::max(0.0f, keel::floor(raw.x));
            const keel::f32 y1 = keel::max(0.0f, keel::floor(raw.y));
            const keel::f32 x2 = keel::min(logicalSize.x, keel::ceil(raw.Right()));
            const keel::f32 y2 = keel::min(logicalSize.y, keel::ceil(raw.Bottom()));
            if (x2 > x1 && y2 > y1) {
                m_dirtyRects.emplace_back(x1, y1, x2 - x1, y2 - y1);
            }
        }

        bool mergedAny = true;
        while (mergedAny && m_dirtyRects.size() > 1) {
            mergedAny = false;
            for (keel::usize i = 0; i < m_dirtyRects.size() && !mergedAny; ++i) {
                for (keel::usize j = i + 1; j < m_dirtyRects.size(); ++j) {
                    if (m_dirtyRects[i].Intersects(m_dirtyRects[j])) {
                        m_dirtyRects[i] = m_dirtyRects[i].Union(m_dirtyRects[j]);
                        m_dirtyRects.remove_at(j);
                        mergedAny = true;
                        break;
                    }
                }
            }
        }

        if (m_dirtyRects.empty()) {
            m_isFullRepaint = false;
            m_hasDirtyDamage = false;
            m_dirtyRect = Rect{0.0f, 0.0f, 0.0f, 0.0f};
        } else {
            Rect unionRect = m_dirtyRects[0];
            keel::f32 totalDamageArea = m_dirtyRects[0].Area();
            for (keel::usize i = 1; i < m_dirtyRects.size(); ++i) {
                unionRect = unionRect.Union(m_dirtyRects[i]);
                totalDamageArea += m_dirtyRects[i].Area();
            }

            if (totalDamageArea >= 0.96f * totalViewportArea || m_dirtyRects.size() > 8) {
                m_isFullRepaint = true;
                m_dirtyRect = Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y);
                m_dirtyRects.assign(1, m_dirtyRect);
            } else {
                m_isFullRepaint = false;
                m_dirtyRect = unionRect;
            }
            m_hasDirtyDamage = true;
        }
    }

    m_forceFullRepaint = false;
    m_prevSnapshots = keel::move(currSnapshots);
}

} // namespace guikit::detail
