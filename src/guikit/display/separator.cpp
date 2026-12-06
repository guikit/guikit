#include "guikit/display/separator.hpp"
#include "keel/math.h"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/engine/internal_aliases.hpp"

namespace guikit {

void detail::Separator::RenderLine(
    ICanvas& canvas,
    Vec2 p0,
    Vec2 p1,
    Color color,
    keel::f32 thickness
) noexcept {
    PixelGrid::From(canvas).DrawAlignedLine(canvas, p0, p1, color, thickness);
}

void detail::Separator::Render(
    ICanvas& canvas,
    Rect bounds,
    Color color,
    const UiTheme& theme,
    Orientation orientation,
    keel::f32 insetRatio,
    keel::f32 thickness
) noexcept {
    const Color stroke = color.a > 0 ? color : theme.palette.borderSubtle;
    const keel::f32 effThick = keel::max(1.0f, thickness);
    if (orientation == Orientation::Vertical) {
        const keel::f32 midY = bounds.Center().y;
        const keel::f32 padX = keel::max(2.0f, bounds.w * insetRatio);
        theme.Painter().DrawDivider(canvas, theme, Vec2(bounds.x + padX, midY), Vec2(bounds.Right() - padX, midY), stroke, effThick);
    } else {
        const keel::f32 midX = bounds.Center().x;
        const keel::f32 padY = keel::max(2.0f, bounds.h * insetRatio);
        theme.Painter().DrawDivider(canvas, theme, Vec2(midX, bounds.y + padY), Vec2(midX, bounds.Bottom() - padY), stroke, effThick);
    }
}

void detail::Separator::Run(
    Context& ctx,
    const SeparatorOptions& opts,
    keel::SourceLocation loc
) {
    Color resolvedColor = Color::Transparent();
    if (opts.color.HasAny()) {
        const UiTheme& theme = ctx.GetTheme();
        resolvedColor = theme.ResolveColor(opts.color, false, false, ctx.IsDisabled(), theme.palette.borderSubtle);
    }
    Run(ctx, opts.extentRatio, resolvedColor, loc, opts.orientation, opts.thickness);
}

void detail::Separator::Run(
    Context& ctx,
    keel::f32 extentRatio,
    Color colorOverride,
    keel::SourceLocation loc,
    keel::Optional<Orientation> lineOrientationOverride,
    keel::f32 thickness
) {
    const Id id = ctx.MakeChildId(loc);
    Node* parent = ctx.GetCurrentContainer();
    const bool drawVerticalLine = lineOrientationOverride.has_value()
        ? (*lineOrientationOverride == Orientation::Vertical)
        : (parent != nullptr && (parent->direction == FlexDirection::Row || parent->direction == FlexDirection::Wrap));

    Node* sep = ctx.CreateNode(NodeType::Separator, id);
    if (colorOverride.a > 0) {
        sep->borderColor = colorOverride;
    } else if (parent != nullptr && parent->borderColor.a > 0) {
        sep->borderColor = parent->borderColor;
    } else {
        sep->borderColor = ctx.GetTheme().palette.borderSubtle;
    }
    const keel::f32 effThick = keel::max(1.0f, thickness);
    sep->borderWidth = effThick;
    const keel::f32 clampedExtent = (extentRatio > 0.0f) ? keel::clamp(extentRatio, 0.05f, 1.0f) : 0.0f;
    sep->visualHash = keel::hash_args(sep->borderColor, drawVerticalLine, clampedExtent, effThick);

    if (drawVerticalLine) {
        const bool isStatusBar = (parent != nullptr && parent->type == NodeType::StatusBar);
        sep->widthMode = SizeMode::Fixed;
        sep->fixedWidth = isStatusBar ? 8.0f : keel::max(10.0f, effThick + 8.0f);
        if ((parent != nullptr && (parent->fixedHeight > 0.0f || parent->type == NodeType::Toolbar)) || clampedExtent > 0.0f || isStatusBar) {
            const keel::f32 minR = isStatusBar ? 0.2f : 0.1f;
            const keel::f32 maxR = isStatusBar ? 0.9f : 1.0f;
            const keel::f32 ratio = (clampedExtent > 0.0f) ? keel::clamp(clampedExtent, minR, maxR) : 0.55f;
            const keel::f32 parentH = (parent != nullptr && parent->fixedHeight > 0.0f)
                ? parent->fixedHeight
                : ((parent != nullptr && parent->minHeight > 0.0f)
                    ? parent->minHeight
                    : (isStatusBar ? 26.0f : 32.0f));
            sep->heightMode = SizeMode::Fixed;
            sep->fixedHeight = parentH * ratio;
        } else {
            sep->heightMode = SizeMode::Stretch;
        }
        sep->measureFn = [](const Node* n, keel::f32 /*availableWidth*/, ICanvas* /*canvas*/, const UiTheme& /*theme*/) noexcept -> Vec2 {
            const bool sb = (n->parent != nullptr && n->parent->type == NodeType::StatusBar);
            return {
                n->fixedWidth > 0.0f ? n->fixedWidth : (sb ? 8.0f : 10.0f),
                n->fixedHeight > 0.0f ? n->fixedHeight : (sb ? 14.0f : 20.0f)
            };
        };
        sep->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
            const keel::f32 strokeW = keel::max(1.0f, n->borderWidth);
            if (n->parent != nullptr && n->parent->type == NodeType::StatusBar) {
                const Color stroke = n->borderColor.a > 0 ? n->borderColor : theme.palette.borderSubtle;
                const keel::f32 midX = n->computedRect.Center().x;
                const keel::f32 centerY = n->computedRect.Center().y;
                const keel::f32 halfH = keel::max(4.0f, keel::round(n->computedRect.h * 0.42f));
                theme.Painter().DrawDivider(
                    canvas,
                    theme,
                    Vec2(midX, centerY - halfH),
                    Vec2(midX, centerY + halfH),
                    stroke,
                    strokeW
                );
                return;
            }
            detail::Separator::Render(canvas, n->computedRect, n->borderColor, theme, Orientation::Horizontal, 0.20f, strokeW);
        };
    } else {
        sep->widthMode = SizeMode::Stretch;
        if (clampedExtent > 0.0f && clampedExtent < 1.0f) {
            sep->fixedWidth = clampedExtent;
        }
        sep->heightMode = SizeMode::Fixed;
        sep->fixedHeight = keel::max(8.0f, effThick + 6.0f);
        sep->measureFn = [](const Node* n, keel::f32 /*availableWidth*/, ICanvas* /*canvas*/, const UiTheme& /*theme*/) noexcept -> Vec2 {
            const bool inToolbar = (n->parent != nullptr && n->parent->type == NodeType::Toolbar);
            return {
                inToolbar ? 20.0f : 0.0f,
                n->fixedHeight > 0.0f ? n->fixedHeight : 8.0f
            };
        };
        sep->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
            const keel::f32 y = n->computedRect.Center().y;
            const Color stroke = n->borderColor.a > 0 ? n->borderColor : theme.palette.borderSubtle;
            const keel::f32 strokeW = keel::max(1.0f, n->borderWidth);
            keel::f32 padX = 2.0f;
            if (n->fixedWidth > 0.0f && n->fixedWidth < 1.0f) {
                padX = keel::max(0.0f, n->computedRect.w * (1.0f - n->fixedWidth) * 0.5f);
            } else if (n->parent && n->parent->type == NodeType::Toolbar) {
                padX = keel::max(2.0f, n->computedRect.w * 0.18f);
            } else if (n->parent && n->parent->type == NodeType::Sidebar && n->parent->IsCompactDock()) {
                padX = keel::min(6.0f, n->computedRect.w * 0.18f);
            }
            theme.Painter().DrawDivider(
                canvas,
                theme,
                Vec2(n->computedRect.x + padX, y),
                Vec2(n->computedRect.Right() - padX, y),
                stroke,
                strokeW
            );
        };
    }
}

} // namespace guikit
