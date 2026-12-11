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
    TopRight  = 0,
    TopCenter = 1,
    TopLeft   = 2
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
    const keel::f32 innerX = hostRect.x + cfg.hostMargin.left;
    const keel::f32 innerY = hostRect.y + cfg.hostMargin.top;
    const keel::f32 innerW = keel::max(0.0f, hostRect.w - cfg.hostMargin.Horizontal());
    const keel::f32 innerH = keel::max(0.0f, hostRect.h - cfg.hostMargin.Vertical());
    const keel::f32 w = (innerW > 0.0f) ? keel::min(targetWidth, innerW) : targetWidth;
    const keel::f32 h = (innerH > 0.0f) ? keel::min(resolvedHeight, innerH) : resolvedHeight;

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

    Node* ov = ctx.CreateNode(NodeType::AnchoredOverlay, overlayId);
    ov->direction = opts.direction;
    ov->widthMode = SizeMode::Fit;
    ov->heightMode = SizeMode::Fit;
    ov->align = Alignment::Stretch;
    ov->gap = opts.gap;
    ov->explicitGap = true;
    ov->padding = opts.padding;
    ov->explicitPadding = true;
    ov->cornerRadius = opts.cornerRadius;
    ov->explicitRadius = true;
    ov->backgroundColor = pal.surfaceElevated;
    ov->explicitBg = true;
    ov->borderColor = pal.borderHover;
    ov->borderWidth = 1.0f;
    ov->explicitBorder = true;
    ov->SetSurfaceRole(SurfaceRole::Popup);
    ov->clipChildren = true;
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
