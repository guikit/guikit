#include "guikit/overlays/popover.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "keel/math.h"

namespace guikit {

namespace {

struct PopoverPayload {
    PopoverOptions opts{};
    Rect viewportRect{};
};

struct PopoverButtonState {
    bool open{false};
};

} // namespace

PopoverScope detail::Popover::OpenButton(
    Context& ctx,
    ButtonOptions triggerOpts,
    PopoverOptions popoverOpts,
    keel::SourceLocation loc
) {
    const Id rootId = ctx.MakeChildId(loc);
    auto& state = ctx.GetOrCreateState<PopoverButtonState>(rootId);
    const bool effectiveDisabled = triggerOpts.disabled || ctx.IsDisabled();

    auto scope = ctx.IdScope(rootId.value);
    const bool dismissingNow = state.open && popoverOpts.closeOnClickOutside && ctx.WasPopoverDismissRequestedThisFrame();
    triggerOpts.active = triggerOpts.active || (state.open && !dismissingNow);

    Response btnRes{};
    {
        WidgetExecGuard guard(ctx);
        btnRes = detail::Button::Run(ctx, triggerOpts, keel::SourceLocation::current());
    }

    if (effectiveDisabled) {
        state.open = false;
    } else if (btnRes.clicked) {
        state.open = !state.open;
        ctx.InvalidateAll();
    }

    if (popoverOpts.anchorRect.w <= 0.0f && popoverOpts.anchorRect.h <= 0.0f) {
        popoverOpts.anchorRect = btnRes.rect;
    }
    return detail::Popover::Open(ctx, state.open, popoverOpts, keel::SourceLocation::current());
}

PopoverScope::~PopoverScope() noexcept {
    EndPopoverIfNeeded();
}

void PopoverScope::Close() noexcept {
    if (m_openPtr) {
        *m_openPtr = false;
    }
    if (m_ctx) {
        m_ctx->InvalidateAll();
    }
}

void PopoverScope::EndPopoverIfNeeded() noexcept {
    if (m_activePopover && m_ctx) {
        const bool stillOpen = m_openPtr ? *m_openPtr : false;
        const Id popId = m_node ? m_node->id : Id::Null();
        if (!stillOpen && m_node) {
            if (m_node->parent) {
                m_node->parent->RemoveChild(m_node);
            }
        }
        m_ctx->EndPopoverScope(stillOpen, popId);
        m_activePopover = false;
    }
}

PopoverScope detail::Popover::Open(
    Context& ctx,
    bool& open,
    const PopoverOptions& opts,
    keel::SourceLocation loc
) {
    const Id id = ctx.MakeChildId(loc);
    const bool wasOpenPrevFrame = ctx.HasPrevFramePopover(id);

    if (!open) {
        if (wasOpenPrevFrame) {
            ctx.ClearPopoverBlock(id);
            ctx.InvalidateAll();
        }
        return PopoverScope(&ctx, nullptr, &open, {}, false);
    }

    const bool justOpened = !wasOpenPrevFrame;
    const Rect viewportRect = opts.viewport.has_value()
        ? *opts.viewport
        : ctx.GetPopupViewportRect();
    const Rect prevPopoverRect = ctx.GetPrevUnclippedBounds(id);

    Response res{};
    res.id = id;
    res.rect = prevPopoverRect;
    res.ctx = &ctx;

    const bool childPopupOpenOrDismissed = ctx.HasChildPopupOpenOrDismissed(id);
    const bool anyPopupOpenOrDismissed = ctx.GetOpenPopupId().IsValid() || ctx.WasPopupDismissedThisFrame();
    const bool externalPopupOpen = ctx.GetOpenPopupId().IsValid() && !childPopupOpenOrDismissed;

    {
        auto hitScope = ctx.ScopedOverlayHitCheck(id, OverlayLayer::Portal);
        const Vec2 mouse = ctx.GetMousePos();
        const bool occluded = ctx.IsOverlayOccluded(id, mouse, OverlayLayer::Portal);
        res.hovered = !occluded && prevPopoverRect.w > 0.0f && prevPopoverRect.Contains(mouse);

        const bool anyClicked = ctx.IsMouseClicked(MouseButton::Left) ||
                                ctx.IsMouseClicked(MouseButton::Right) ||
                                ctx.IsMouseClicked(MouseButton::Middle);
        const bool externalDismiss = opts.closeOnClickOutside && (ctx.WasPopoverDismissRequestedThisFrame() || externalPopupOpen);
        if (!justOpened && opts.closeOnClickOutside && (!occluded || externalPopupOpen) && !childPopupOpenOrDismissed && (anyClicked || externalDismiss)) {
            const bool insidePopover = !externalDismiss && prevPopoverRect.w > 0.0f && prevPopoverRect.h > 0.0f && prevPopoverRect.Contains(mouse);
            const bool insideAnchor = !externalDismiss && opts.anchorRect.w > 0.0f && opts.anchorRect.h > 0.0f && opts.anchorRect.Contains(mouse);

            if (!insidePopover && !insideAnchor) {
                open = false;
                res.changed = true;
                ctx.ClearPopoverBlock(id);
                if (anyClicked && opts.consumeOutsideClick) {
                    ctx.ConsumeMouseClick();
                }
                ctx.InvalidateAll();
                return PopoverScope(&ctx, nullptr, &open, res, true);
            }
        }
    }

    if (opts.closeOnEscape && !anyPopupOpenOrDismissed && !ctx.HasModalAboveCurrentScope() &&
        ctx.IsTopPopover(id) && ctx.ConsumeAction(KeyAction::Cancel)) {
        open = false;
        res.changed = true;
        ctx.ClearPopoverBlock(id);
        ctx.InvalidateAll();
        return PopoverScope(&ctx, nullptr, &open, res, true);
    }

    Node* node = ctx.CreateNode(NodeType::Popover, id);
    node->direction = FlexDirection::Column;
    node->widthMode = SizeMode::Fit;
    node->heightMode = SizeMode::Fit;
    node->gap = 0.0f;
    node->padding = Padding::All(0.0f);
    node->clipChildren = false;
    node->uiSize = UiSize::Md;

    auto* payload = ctx.AllocPayload<PopoverPayload>(PopoverPayload{
        .opts = opts,
        .viewportRect = viewportRect
    });
    node->SetPayload(payload);
    static constexpr PanelHooks kPopoverHooks{
        .placeOutOfFlow = &detail::Popover::ResolvePopoverRect
    };
    node->measureFn = &detail::Popover::Measure;
    node->panelHooks = &kPopoverHooks;
    node->visualHash = keel::hash_args(
        opts.anchorRect.x,
        opts.anchorRect.y,
        opts.anchorRect.w,
        opts.anchorRect.h,
        keel::as<keel::u8>(opts.placement),
        opts.offset,
        viewportRect.x,
        viewportRect.y,
        viewportRect.w,
        viewportRect.h
    );

    ctx.BeginPopoverScope(id);
    ctx.FinishContainer(node);
    return PopoverScope(&ctx, node, &open, res, false);
}

Vec2 detail::Popover::Measure(
    const Node* node,
    keel::f32 availableWidth,
    ICanvas* /*canvas*/,
    const UiTheme& /*theme*/
) {
    keel::f32 maxVpW = availableWidth > 0.0f ? availableWidth : 480.0f;
    if (const auto* payload = node->As<PopoverPayload>()) {
        if (payload->viewportRect.w > 0.0f) {
            maxVpW = payload->viewportRect.w;
        }
    }

    keel::f32 totalH = 0.0f;
    keel::f32 maxW = 0.0f;

    for (const Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
        if (child->IsOutOfFlow()) continue;
        const keel::f32 cw = (child->widthMode == SizeMode::Fixed) ? child->fixedWidth : child->intrinsicSize.x;
        const keel::f32 ch = (child->heightMode == SizeMode::Fixed) ? child->fixedHeight : child->intrinsicSize.y;
        totalH += ch;
        maxW = keel::max(maxW, cw);
    }

    const keel::f32 w = (maxVpW > 0.0f) ? keel::min(maxW, maxVpW) : maxW;
    return {w, totalH};
}

void detail::Popover::Arrange(
    Node* /*node*/,
    const Rect& /*availableRect*/,
    const UiTheme& /*theme*/
) {
    // Arranged in Solver::ArrangeNode for NodeType::Popover
}

Rect detail::Popover::ResolvePopoverRect(
    const Node* node,
    keel::f32 resolvedWidth,
    keel::f32 resolvedHeight,
    const Rect& fallbackViewport
) noexcept {
    if (!node) return fallbackViewport;

    Rect vp = fallbackViewport;
    PopoverOptions opts{};
    if (const auto* payload = node->As<PopoverPayload>()) {
        opts = payload->opts;
        if (payload->viewportRect.w > 1.0f && payload->viewportRect.h > 1.0f) {
            vp = payload->viewportRect;
        }
    }

    const keel::f32 margin = 8.0f;
    const keel::f32 maxVpW = keel::max(0.0f, vp.w - margin * 2.0f);
    const keel::f32 maxVpH = keel::max(0.0f, vp.h - margin * 2.0f);
    const keel::f32 w = keel::clamp(resolvedWidth, 0.0f, (vp.w > margin * 2.0f) ? maxVpW : vp.w);
    const keel::f32 h = keel::clamp(resolvedHeight, 0.0f, (vp.h > margin * 2.0f) ? maxVpH : vp.h);

    const Rect& anchor = opts.anchorRect;
    if (anchor.w <= 0.0f && anchor.h <= 0.0f) {
        const keel::f32 cx = keel::round(vp.x + (vp.w - w) * 0.5f);
        const keel::f32 cy = keel::round(vp.y + (vp.h - h) * 0.5f);
        return Rect(cx, cy, keel::round(w), keel::round(h));
    }

    PopoverPlacement resolvedPlacement = opts.placement;
    if (resolvedPlacement == PopoverPlacement::Overlay) {
        const keel::f32 ox = keel::clamp(anchor.x, vp.x + margin, keel::max(vp.x + margin, vp.Right() - margin - w));
        const keel::f32 oy = keel::clamp(anchor.y, vp.y + margin, keel::max(vp.y + margin, vp.Bottom() - margin - h));
        return Rect(keel::round(ox), keel::round(oy), keel::round(w), keel::round(h));
    }
    if (resolvedPlacement == PopoverPlacement::Auto) {
        resolvedPlacement = (anchor.Center().x > vp.Center().x)
            ? PopoverPlacement::BottomEnd
            : PopoverPlacement::BottomStart;
    }

    const keel::f32 gap = keel::max(0.0f, opts.offset);
    keel::f32 x = anchor.x;
    if (resolvedPlacement == PopoverPlacement::BottomEnd || resolvedPlacement == PopoverPlacement::TopEnd) {
        x = anchor.Right() - w;
    }

    const keel::f32 belowY = anchor.Bottom() + gap;
    const keel::f32 aboveY = anchor.y - gap - h;
    keel::f32 y = belowY;

    if (resolvedPlacement == PopoverPlacement::TopStart || resolvedPlacement == PopoverPlacement::TopEnd) {
        y = aboveY;
        if (y < vp.y + margin && belowY + h <= vp.Bottom() - margin) {
            y = belowY;
        }
    } else {
        if (y + h > vp.Bottom() - margin) {
            if (aboveY >= vp.y + margin) {
                y = aboveY;
            } else {
                const keel::f32 spaceBelow = vp.Bottom() - anchor.Bottom();
                const keel::f32 spaceAbove = anchor.y - vp.y;
                y = (spaceAbove > spaceBelow) ? aboveY : belowY;
            }
        }
    }

    x = keel::clamp(x, vp.x + margin, keel::max(vp.x + margin, vp.Right() - margin - w));
    y = keel::clamp(y, vp.y + margin, keel::max(vp.y + margin, vp.Bottom() - margin - h));
    return Rect(keel::round(x), keel::round(y), keel::round(w), keel::round(h));
}

} // namespace guikit
