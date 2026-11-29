#include "guikit/core/drag_drop.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/core/internal_aliases.hpp"
#include "guikit/core/pixel_grid.hpp"
#include "guikit/core/text_util.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/style/theme.hpp"
#include "keel/math.h"

namespace guikit {

void DragSourceScope::SetRawPayload(
    const void* data,
    keel::usize size,
    keel::TypeId type,
    keel::StringRef tag
) {
    if (!m_ctx || !m_active) return;
    m_ctx->GetDragDropManager().SetPayload(data, size, type, tag);
}

const void* DropTargetScope::PeekRawPayload(
    keel::TypeId expectedType,
    keel::usize expectedSize,
    keel::StringRef expectedTag
) noexcept {
    if (!m_ctx || (!m_hovered && !m_released)) return nullptr;
    return m_ctx->GetDragDropManager().MatchPayload(
        expectedType,
        expectedSize,
        expectedTag,
        m_frameRect,
        m_zone,
        m_highlight,
        /*consumeOnRelease=*/false
    );
}

const void* DropTargetScope::AcceptRawPayload(
    keel::TypeId expectedType,
    keel::usize expectedSize,
    keel::StringRef expectedTag
) noexcept {
    if (!m_ctx || (!m_hovered && !m_released)) return nullptr;
    const void* matched = m_ctx->GetDragDropManager().MatchPayload(
        expectedType,
        expectedSize,
        expectedTag,
        m_frameRect,
        m_zone,
        m_highlight,
        /*consumeOnRelease=*/true
    );
    return m_released ? matched : nullptr;
}

void DropTargetScope::Reject() noexcept {
    if (!m_ctx || (!m_hovered && !m_released)) return;
    m_ctx->GetDragDropManager().RejectTarget();
}

namespace detail {

void DragDropManager::ResetAll() noexcept {
    m_armedSourceId = Id::Null();
    m_activeSourceId = Id::Null();
    m_pressPos = {0.0f, 0.0f};
    m_active = false;
    m_releasingThisFrame = false;
    m_suppressReleaseClick = false;
    m_canceled = false;
    m_dropConsumed = false;
    m_hasPayload = false;
    m_payloadSize = 0u;
    m_payloadBlocks.clear();
    m_payloadTag.clear();
    m_previewText.clear();
    m_previewColor = {};
    m_previewIcon = {};
    m_previewIconPath.clear();
    m_targetAcceptedThisFrame = false;
    m_targetRejectedThisFrame = false;
    m_hoveredHighlight = false;
    m_hoveredTargetRect = {};
    m_hoveredZone = DropZone::None;
}

void DragDropManager::Cancel() noexcept {
    const bool wasActive = m_active || m_releasingThisFrame;
    m_armedSourceId = Id::Null();
    m_activeSourceId = Id::Null();
    m_active = false;
    m_releasingThisFrame = false;
    m_dropConsumed = false;
    m_hasPayload = false;
    m_payloadSize = 0u;
    m_payloadBlocks.clear();
    m_payloadTag.clear();
    m_previewText.clear();
    m_previewIcon = {};
    m_previewIconPath.clear();
    m_targetAcceptedThisFrame = false;
    m_targetRejectedThisFrame = false;
    m_hoveredHighlight = false;
    m_hoveredZone = DropZone::None;
    if (wasActive) {
        m_canceled = true;
        m_suppressReleaseClick = true;
    }
}

void DragDropManager::BeginFrame(
    bool leftDown,
    bool leftClicked,
    bool leftReleased,
    Vec2 /*mousePos*/,
    Vec2 pressPos
) noexcept {
    if (m_releasingThisFrame) {
        ResetAll();
    }

    if (m_canceled) {
        if (!leftDown && !leftReleased) {
            ResetAll();
        }
    } else if (m_active) {
        if (!leftDown || leftReleased) {
            m_active = false;
            m_releasingThisFrame = true;
            m_dropConsumed = false;
        }
    } else {
        if (!leftDown && !leftReleased) {
            m_armedSourceId = Id::Null();
            m_suppressReleaseClick = false;
        }
        if (leftClicked) {
            m_pressPos = pressPos;
        }
    }

    m_targetAcceptedThisFrame = false;
    m_targetRejectedThisFrame = false;
    m_hoveredHighlight = false;
    m_hoveredTargetRect = {};
    m_hoveredZone = DropZone::None;
}

DragSourceScope DragDropManager::BeginSource(Context& ctx, const DragSourceOptions& opts) {
    if (opts.disabled || ctx.IsDisabled() || m_canceled) {
        return DragSourceScope{};
    }

    Id srcId = opts.sourceId;
    if (!srcId.IsValid()) {
        srcId = ctx.GetLastItemId();
        if (!srcId.IsValid()) {
            if (const Node* c = ctx.GetCurrentContainer()) {
                srcId = c->id;
            }
        }
    }
    if (!srcId.IsValid()) {
        return DragSourceScope{};
    }

    Rect srcRect = opts.sourceRect;
    if (srcRect.w <= 0.0f || srcRect.h <= 0.0f) {
        if (srcId == ctx.GetLastItemId() && ctx.GetLastItemRect().w > 0.0f && ctx.GetLastItemRect().h > 0.0f) {
            srcRect = ctx.GetLastItemRect();
        } else {
            srcRect = ctx.GetPrevFrameBounds(srcId);
        }
    }

    const Transform2D space = ctx.CurrentSpace();
    const Rect frameRect = space.Apply(srcRect);
    const Vec2 localPress = ctx.GetMousePressPos();
    const Vec2 framePress = space.Apply(localPress);
    const Vec2 frameMouse = space.Apply(ctx.GetMousePos());
    const Id curActive = ctx.GetActiveId();

    if (!m_active && !m_releasingThisFrame && ctx.IsMouseDown(MouseButton::Left)) {
        if (ctx.IsMouseClicked(MouseButton::Left) &&
            frameRect.w > 0.0f && frameRect.h > 0.0f &&
            frameRect.Contains(framePress) &&
            (!curActive.IsValid() || curActive == srcId) &&
            !ctx.IsMouseOccluded(srcId, localPress)) {
            m_armedSourceId = srcId;
            m_pressPos = framePress;
        }

        if (m_armedSourceId == srcId) {
            const keel::f32 dx = frameMouse.x - m_pressPos.x;
            const keel::f32 dy = frameMouse.y - m_pressPos.y;
            const keel::f32 thresh = keel::max(0.0f, opts.thresholdDp);
            if ((dx * dx + dy * dy) >= (thresh * thresh)) {
                m_active = true;
                m_activeSourceId = srcId;
                m_suppressReleaseClick = true;
                ctx.SetActiveId(srcId);
                ctx.InvalidateAll();
                ctx.RequestRepaint(2);
            }
        }
    }

    if ((m_active || m_releasingThisFrame) && m_activeSourceId == srcId) {
        if (!opts.preview.text.empty()) {
            m_previewText.assign(opts.preview.text);
            m_previewColor = opts.preview.color;
        }
        if (opts.icon.IsValid()) {
            m_previewIcon = opts.icon;
            if (!opts.icon.GetPath().empty()) {
                m_previewIconPath.assign(opts.icon.GetPath());
                m_previewIcon = Icon::File(m_previewIconPath.as_ref());
            }
        }
        return DragSourceScope(&ctx, true);
    }

    return DragSourceScope{};
}

DropTargetScope DragDropManager::BeginTarget(Context& ctx, const DropTargetOptions& opts) {
    if (opts.disabled || ctx.IsDisabled() || (!IsDragging() && !IsReleasing())) {
        return DropTargetScope{};
    }

    Rect tgtRect = opts.targetRect;
    if (tgtRect.w <= 0.0f || tgtRect.h <= 0.0f) {
        if (const Node* c = ctx.GetCurrentContainer()) {
            tgtRect = ctx.GetPrevFrameBounds(c->id);
        }
        if ((tgtRect.w <= 0.0f || tgtRect.h <= 0.0f) && ctx.GetLastItemRect().w > 0.0f) {
            tgtRect = ctx.GetLastItemRect();
        }
    }
    if (tgtRect.w <= 0.0f || tgtRect.h <= 0.0f) {
        return DropTargetScope{};
    }

    const Vec2 localMouse = ctx.GetMousePos();
    if (!tgtRect.Contains(localMouse) || ctx.IsMouseOccluded(Id::Null(), localMouse)) {
        return DropTargetScope{};
    }

    const keel::f32 relY = (tgtRect.h > 0.0f)
        ? keel::clamp((localMouse.y - tgtRect.y) / tgtRect.h, 0.0f, 1.0f)
        : 0.5f;
    DropZone zone = DropZone::Inside;
    switch (opts.zones) {
        case DropZones::InsideOnly:
            zone = DropZone::Inside;
            break;
        case DropZones::ReorderOnly:
            zone = (relY < 0.5f) ? DropZone::Before : DropZone::After;
            break;
        case DropZones::ReorderAndInside:
            if (relY < 0.25f) {
                zone = DropZone::Before;
            } else if (relY > 0.75f) {
                zone = DropZone::After;
            } else {
                zone = DropZone::Inside;
            }
            break;
    }

    const Rect frameRect = ctx.CurrentSpace().Apply(tgtRect);
    return DropTargetScope(&ctx, frameRect, zone, IsDragging(), IsReleasing(), opts.highlight);
}

void DragDropManager::SetPayload(
    const void* data,
    keel::usize size,
    keel::TypeId type,
    keel::StringRef tag
) {
    m_payloadType = type;
    m_payloadSize = size;
    m_payloadTag.assign(tag);
    const keel::usize blockCount = keel::max<keel::usize>(
        1u,
        (size + kMaxDragPayloadAlignment - 1u) / kMaxDragPayloadAlignment
    );
    m_payloadBlocks.resize(blockCount);
    if (size > 0u && data != nullptr) {
        keel::mem_copy(m_payloadBlocks.data(), data, size);
    }
    m_hasPayload = true;
}

const void* DragDropManager::MatchPayload(
    keel::TypeId expectedType,
    keel::usize expectedSize,
    keel::StringRef expectedTag,
    Rect frameTargetRect,
    DropZone zone,
    bool highlight,
    bool consumeOnRelease
) noexcept {
    if (!m_hasPayload || m_payloadType != expectedType || m_payloadSize != expectedSize) {
        m_targetRejectedThisFrame = true;
        return nullptr;
    }
    if (m_payloadTag.as_ref() != expectedTag) {
        m_targetRejectedThisFrame = true;
        return nullptr;
    }

    m_targetAcceptedThisFrame = true;
    m_hoveredTargetRect = frameTargetRect;
    m_hoveredZone = zone;
    m_hoveredHighlight = highlight;

    if (m_releasingThisFrame && consumeOnRelease) {
        if (m_dropConsumed) {
            return nullptr;
        }
        m_dropConsumed = true;
    }
    return m_payloadBlocks.data();
}

void DragDropManager::RejectTarget() noexcept {
    m_targetAcceptedThisFrame = false;
    m_targetRejectedThisFrame = true;
    m_hoveredHighlight = false;
}

void DragDropManager::FinalizeFrame(Context& ctx) {
    if (IsDragging()) {
        m_wasVisualActiveLastFrame = true;
        if (m_targetRejectedThisFrame && !m_targetAcceptedThisFrame) {
            ctx.SetCursor(CursorType::NotAllowed);
        } else {
            ctx.SetCursor(CursorType::Grabbing);
        }

        const bool drawTarget = m_targetAcceptedThisFrame && m_hoveredHighlight &&
                                m_hoveredTargetRect.w > 0.0f && m_hoveredTargetRect.h > 0.0f;
        const Rect tgtRect = m_hoveredTargetRect;
        const DropZone tgtZone = m_hoveredZone;
        const keel::StringRef ghostText = ctx.AllocString(m_previewText.as_ref());
        const StateColor ghostColor = m_previewColor;
        const Icon ghostIcon = ctx.AllocIcon(m_previewIcon);
        const Vec2 frameMouse = ctx.CurrentSpace().Apply(ctx.GetMousePos());
        const Vec2 viewport = ctx.GetLogicalViewport();

        // Capture root theme pointer safely for this frame's overlay pass
        const UiTheme* themePtr = &ctx.GetTheme();
        ctx.RegisterOverlay([=](ICanvas& canvas) {
            const UiTheme& theme = *themePtr;
            const auto& pal = theme.palette;

            if (drawTarget) {
                if (tgtZone == DropZone::Inside) {
                    const keel::f32 rad = keel::min(theme.GetRadius(UiSize::Sm), tgtRect.h * 0.5f);
                    canvas.DrawRoundRect(tgtRect, rad, pal.accent.WithAlpha(36), pal.accent, 1.5f);
                } else if (tgtZone == DropZone::Before || tgtZone == DropZone::After) {
                    const PixelGrid pg = PixelGrid::From(canvas);
                    const keel::f32 rawY = (tgtZone == DropZone::Before) ? tgtRect.y : tgtRect.Bottom();
                    const keel::f32 lineY = pg.SnapEdgeY(rawY);
                    const keel::f32 x0 = tgtRect.x + 4.0f;
                    const keel::f32 x1 = keel::max(x0, tgtRect.Right() - 2.0f);
                    canvas.DrawLine({x0, lineY}, {x1, lineY}, pal.accent, 2.0f);
                    canvas.DrawRoundRect(Rect(x0 - 3.5f, lineY - 3.5f, 7.0f, 7.0f), 3.5f, pal.accent);
                }
            }

            if (!ghostText.empty() || ghostIcon.IsValid()) {
                const ComponentMetrics& cm = theme.GetMetrics(UiSize::Sm);
                const keel::f32 fontSize = cm.fontSize;
                const keel::f32 padX = 10.0f;
                const keel::f32 padY = 5.0f;
                const keel::f32 iconSz = 14.0f;
                const keel::f32 gap = 6.0f;

                keel::f32 contentW = 0.0f;
                if (ghostIcon.IsValid()) {
                    contentW += iconSz + (ghostText.empty() ? 0.0f : gap);
                }
                if (!ghostText.empty()) {
                    contentW += TextUtil::MeasureWidth(UiText{ghostText}, fontSize, &canvas);
                }
                const keel::f32 pillW = contentW + padX * 2.0f;
                const keel::f32 pillH = keel::max(26.0f, canvas.GetLineHeight(fontSize) + padY * 2.0f);
                const keel::f32 pillX = keel::clamp(frameMouse.x + 14.0f, 4.0f, keel::max(4.0f, viewport.x - pillW - 4.0f));
                const keel::f32 pillY = keel::clamp(frameMouse.y + 14.0f, 4.0f, keel::max(4.0f, viewport.y - pillH - 4.0f));
                const Rect pillRect(pillX, pillY, pillW, pillH);
                const keel::f32 rad = theme.GetRadius(UiSize::Sm);

                const SurfacePaintParams sp{
                    .rect = pillRect,
                    .role = SurfaceRole::Popup,
                    .radius = rad,
                    .bg = pal.surfaceElevated.WithAlpha(240),
                    .border = pal.accent.WithAlpha(180),
                    .borderWidth = 1.0f,
                    .explicitBorder = true,
                    .elevation = Elevation::Md
                };
                theme.Painter().DrawSurfaceBg(canvas, theme, sp);

                keel::f32 curX = pillRect.x + padX;
                const Color textCol = ghostColor.HasAny()
                    ? theme.ResolveColor(ghostColor, false, false, false, pal.textPrimary)
                    : pal.textPrimary;
                if (ghostIcon.IsValid()) {
                    ghostIcon.Draw(canvas, Rect(curX, pillRect.y + (pillH - iconSz) * 0.5f, iconSz, iconSz), pal.accent);
                    curX += iconSz + gap;
                }
                if (!ghostText.empty()) {
                    canvas.DrawTextBox(
                        ghostText,
                        Rect(curX, pillRect.y, keel::max(0.0f, pillRect.Right() - padX - curX), pillH),
                        fontSize,
                        textCol,
                        0.0f,
                        0.5f
                    );
                }
                theme.Painter().DrawSurfaceFrame(canvas, theme, sp);
            }
        }, OverlayLayer::Notification);

        ctx.InvalidateAll();
        ctx.RequestRepaint(2);
    } else if (m_wasVisualActiveLastFrame) {
        m_wasVisualActiveLastFrame = false;
        ctx.InvalidateAll();
        ctx.RequestRepaint(2);
    }
}

} // namespace detail

DragSourceScope BeginDragSource(Context& ui, const DragSourceOptions& opts) {
    return ui.GetDragDropManager().BeginSource(ui, opts);
}

DragSourceScope BeginDragSource(Context& ui, const Response& target, DragSourceOptions opts) {
    if (!opts.sourceId.IsValid()) {
        opts.sourceId = target.id;
    }
    if (opts.sourceRect.w <= 0.0f || opts.sourceRect.h <= 0.0f) {
        opts.sourceRect = target.rect;
    }
    return ui.GetDragDropManager().BeginSource(ui, opts);
}

DropTargetScope BeginDropTarget(Context& ui, const DropTargetOptions& opts) {
    return ui.GetDragDropManager().BeginTarget(ui, opts);
}

DropTargetScope BeginDropTarget(Context& ui, const Response& target, DropTargetOptions opts) {
    if (opts.targetRect.w <= 0.0f || opts.targetRect.h <= 0.0f) {
        opts.targetRect = target.rect;
    }
    return ui.GetDragDropManager().BeginTarget(ui, opts);
}

} // namespace guikit
