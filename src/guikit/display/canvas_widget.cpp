#include "guikit/display/canvas_widget.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "keel/math.h"

namespace guikit {

namespace {

struct CanvasWidgetPayload {
    CanvasWidgetOptions opts{};
    Response response{};
    detail::CanvasWidget::DrawThunk thunk{nullptr};
    const void* fnObj{nullptr};
};

ControlSpec EffectiveCanvasWidgetControl(const CanvasWidgetOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    return Control::FromOptions(
        opts,
        SizeMode::Stretch,
        SizeMode::Fit,
        ElementLayout::Stacked,
        cm.lineGap,
        cm.lineGap,
        cm.paddingX
    );
}

} // namespace

Response detail::CanvasWidget::Run(
    Context& ctx,
    const CanvasWidgetOptions& opts,
    DrawThunk thunk,
    const void* fnObj,
    keel::SourceLocation loc
) {
    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiTheme& theme = ctx.GetTheme();

    if (opts.focusable) {
        ctx.RegisterFocusable(id, effectiveDisabled);
    }

    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    } else {
        if (opts.focusable && res.clicked) {
            ctx.RequestFocus(id);
        }
        res.focused = opts.focusable && ctx.IsFocused(id);
        if (res.hovered && opts.cursor.has_value()) {
            ctx.SetCursor(*opts.cursor);
        }
    }

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    CanvasWidgetOptions optsCopy = opts;
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }

    const ControlSpec ctrl = EffectiveCanvasWidgetControl(optsCopy, activeSize, theme);
    Node* node = ctx.CreateNode(NodeType::Custom, id, effectiveDisabled);

    auto* payload = ctx.AllocPayload<CanvasWidgetPayload>();
    payload->opts = optsCopy;
    payload->response = res;
    payload->thunk = thunk;
    payload->fnObj = fnObj;
    node->SetPayload(payload);

    const bool focusRingVisible = !effectiveDisabled && opts.focusable && ctx.IsFocusVisible(id);
    const keel::u64 dynamicSalt = optsCopy.alwaysDirty ? ctx.GetFrameIndex() : keel::u64(0);
    if (optsCopy.alwaysDirty) {
        ctx.RequestRepaint(2);
    }
    node->visualHash = keel::hash_args(
        optsCopy.width,
        optsCopy.height,
        optsCopy.intrinsicSize.x,
        optsCopy.intrinsicSize.y,
        optsCopy.minWidth.value_or(0.0f),
        optsCopy.maxWidth.value_or(0.0f),
        optsCopy.minHeight.value_or(0.0f),
        optsCopy.maxHeight.value_or(0.0f),
        optsCopy.clip,
        optsCopy.contentHash,
        optsCopy.alwaysDirty,
        dynamicSalt,
        res.hovered,
        res.pressed,
        res.focused,
        focusRingVisible,
        effectiveDisabled,
        activeSize
    );

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* /*canvas*/, const UiTheme& th) noexcept -> Vec2 {
        const auto* p = n->As<CanvasWidgetPayload>();
        if (!p) return {120.0f, 80.0f};
        Vec2 boxDims{
            keel::max(0.0f, p->opts.intrinsicSize.x),
            keel::max(0.0f, p->opts.intrinsicSize.y)
        };
        if (p->opts.width.IsFixed()) {
            boxDims.x = p->opts.width.Dp();
        } else if (n->widthMode == SizeMode::Stretch && availableWidth > 0.0f) {
            boxDims.x = availableWidth;
        }
        if (p->opts.height.IsFixed()) {
            boxDims.y = p->opts.height.Dp();
        }
        const ControlSpec cs = EffectiveCanvasWidgetControl(p->opts, n->uiSize, th);
        return Control::Measure(boxDims, cs, th);
    };

    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
        const auto* p = n->As<CanvasWidgetPayload>();
        if (!p || !p->thunk || !p->fnObj) return;
        const Rect r = n->computedRect;
        if (r.w <= 0.0f || r.h <= 0.0f) return;

        Response state = p->response;
        state.rect = r;
        state.hovered = n->hovered;
        state.pressed = n->pressed;

        if (p->opts.clip) {
            canvas.PushClip(r);
        }
        p->thunk(p->fnObj, canvas, r, state, th);
        if (p->opts.clip) {
            canvas.PopClip();
        }
    };

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = focusRingVisible;

    Control::SetupNode(ctx, node, ctrl);
    if ((!node->parent || node->parent->type != NodeType::Element) &&
        optsCopy.height.ResolveMode(SizeMode::Fit) == SizeMode::Fit &&
        node->heightMode == SizeMode::Stretch) {
        node->heightMode = SizeMode::Fit;
    }

    return res;
}

} // namespace guikit
