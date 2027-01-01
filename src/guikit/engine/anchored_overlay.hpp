#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/engine/node.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/hash.h"
#include "keel/math.h"

namespace guikit::detail {

enum class AnchoredOverlayAlign : keel::u8 {
    TopRight   = 0,
    TopCenter  = 1,
    TopLeft    = 2,
    TopStretch = 3
};

struct AnchoredOverlayPayload {
    AnchoredOverlayAlign align{AnchoredOverlayAlign::TopRight};
    Padding hostMargin{8.0f, 8.0f, 8.0f, 8.0f};
};

[[nodiscard]] inline Rect PlaceAnchoredOverlayNode(
    const Node* node,
    keel::f32 targetWidth,
    keel::f32 resolvedHeight,
    const Rect& hostRect
) noexcept {
    AnchoredOverlayPayload cfg{};
    if (node != nullptr) {
        if (const auto* p = node->As<AnchoredOverlayPayload>()) {
            cfg = *p;
        }
    }

    // Pin to the visible clipped viewport of the host when inside a ScrollArea (CSS `position: sticky` semantics)
    Rect anchorHostRect = hostRect;
    if (node != nullptr && node->parent != nullptr) {
        Rect visibleRect = hostRect;
        Transform2D hostToAnc{};
        for (const Node* cur = node->parent; cur->parent != nullptr; cur = cur->parent) {
            const keel::f32 relScale = cur->GetRelativeScale();
            if (relScale > 0.0f && keel::abs(relScale - 1.0f) > 1e-6f) {
                const Transform2D localToParent = Transform2D::ScaleAbout(
                    Vec2{cur->computedRect.x, cur->computedRect.y},
                    relScale
                );
                hostToAnc = localToParent.Then(hostToAnc);
            }
            const Node* anc = cur->parent;
            if (anc->clipChildren) {
                const Rect ancLocalRect = hostToAnc.IsIdentity()
                    ? anc->computedRect
                    : hostToAnc.Invert(anc->computedRect);
                visibleRect = visibleRect.Intersect(ancLocalRect);
            }
        }
        if (visibleRect.w > 1.0f && visibleRect.h > 1.0f) {
            anchorHostRect = visibleRect;
        }
    }

    const keel::f32 innerX = anchorHostRect.x + cfg.hostMargin.left;
    const keel::f32 innerY = anchorHostRect.y + cfg.hostMargin.top;
    const keel::f32 innerW = keel::max(0.0f, anchorHostRect.w - cfg.hostMargin.Horizontal());
    const keel::f32 w = (cfg.align == AnchoredOverlayAlign::TopStretch)
        ? innerW
        : ((innerW > 0.0f) ? keel::min(targetWidth, innerW) : targetWidth);
    const keel::f32 h = resolvedHeight;

    keel::f32 x = innerX;
    if (cfg.align == AnchoredOverlayAlign::TopRight) {
        x = innerX + keel::max(0.0f, innerW - w);
    } else if (cfg.align == AnchoredOverlayAlign::TopCenter) {
        x = innerX + keel::max(0.0f, (innerW - w) * 0.5f);
    }
    return Rect(keel::round(x), keel::round(innerY), keel::round(w), keel::round(h));
}

struct AnchoredOverlayOptions {
    AnchoredOverlayAlign align{AnchoredOverlayAlign::TopRight};
    Padding hostMargin{8.0f, 8.0f, 8.0f, 8.0f};
    Padding padding{Padding::All(6.0f)};
    keel::f32 gap{4.0f};
    keel::f32 cornerRadius{6.0f};
    UiSize size{UiSize::Sm};
    FlexDirection direction{FlexDirection::Column};
};

[[nodiscard]] inline ContainerScope BeginAnchoredOverlay(
    Context& ctx,
    Id overlayId,
    const AnchoredOverlayOptions& opts = {}
) {
    const UiTheme& theme = ctx.GetTheme();
    const ThemePalette& pal = theme.palette;

    const bool isStretchBar = (opts.align == AnchoredOverlayAlign::TopStretch);
    Node* ov = ctx.CreateNode(NodeType::AnchoredOverlay, overlayId);
    ov->direction = opts.direction;
    ov->widthMode = isStretchBar ? SizeMode::Stretch : SizeMode::Fit;
    ov->heightMode = SizeMode::Fit;
    ov->align = Alignment::Stretch;
    ov->gap = opts.gap;
    ov->explicitGap = true;
    ov->padding = opts.padding;
    ov->explicitPadding = true;
    ov->cornerRadius = isStretchBar ? 0.0f : opts.cornerRadius;
    ov->explicitRadius = true;
    ov->backgroundColor = isStretchBar ? pal.surface : pal.surfaceElevated;
    ov->explicitBg = true;
    ov->borderColor = isStretchBar ? Color::Transparent() : pal.borderHover;
    ov->borderWidth = isStretchBar ? 0.0f : 1.0f;
    ov->explicitBorder = true;
    ov->SetSurfaceRole(isStretchBar ? SurfaceRole::None : SurfaceRole::Popup);
    ov->clipChildren = true;
    ov->preservesFocusOnClick = 1u;
    ov->uiSize = opts.size;

    auto* payload = ctx.AllocPayload<AnchoredOverlayPayload>(AnchoredOverlayPayload{
        .align = opts.align,
        .hostMargin = opts.hostMargin
    });
    ov->SetPayload(payload);

    static constexpr PanelHooks kHooks{
        .placeOutOfFlow = &PlaceAnchoredOverlayNode
    };
    ov->panelHooks = &kHooks;
    ov->visualHash = keel::hash_args(
        keel::as<keel::u8>(opts.align),
        opts.hostMargin.left,
        opts.hostMargin.top,
        opts.hostMargin.right,
        opts.hostMargin.bottom,
        opts.padding.left,
        opts.padding.top,
        opts.padding.right,
        opts.padding.bottom,
        opts.gap,
        opts.cornerRadius
    );

    ctx.FinishContainer(ov);
    return ContainerScope(&ctx, ov);
}

} // namespace guikit::detail
