#include "guikit/controls/switch.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/context.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/layout/element.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/text_util.hpp"

namespace guikit {

namespace {

Vec2 MeasureSwitchControl(
    const SwitchOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    const SwitchMetrics& m = theme.GetSwitch(size);
    keel::f32 ctrlW = m.trackSize.x;
    keel::f32 ctrlH = m.trackSize.y;

    if (!opts.textLeft.empty() || !opts.textLeft.variants.empty()) {
        const keel::f32 leftFont = theme.ResolveFontSize(opts.textLeft, TextRole::LabelMedium, size);
        const keel::f32 leftW = TextUtil::MeasureWidth(opts.textLeft, leftFont, canvas);
        const keel::f32 leftH = canvas ? canvas->GetLineHeight(leftFont) : theme.GetLineHeight(leftFont);
        ctrlW += leftW + m.gap;
        ctrlH = keel::max(ctrlH, leftH);
    }

    if (!opts.textRight.empty() || !opts.textRight.variants.empty()) {
        const keel::f32 rightFont = theme.ResolveFontSize(opts.textRight, TextRole::LabelMedium, size);
        const keel::f32 rightW = TextUtil::MeasureWidth(opts.textRight, rightFont, canvas);
        const keel::f32 rightH = canvas ? canvas->GetLineHeight(rightFont) : theme.GetLineHeight(rightFont);
        ctrlW += m.gap + rightW;
        ctrlH = keel::max(ctrlH, rightH);
    }

    return {ctrlW, ctrlH};
}

ControlSpec EffectiveSwitchControl(UiSize size, const UiTheme& theme) noexcept {
    const SwitchMetrics& m = theme.GetSwitch(size);
    ControlSpec ctrl{};
    ctrl.width = AxisSize::Fit();
    ctrl.height = AxisSize::Fit();
    ctrl.defaultLayout = ElementLayout::Trailing;
    ctrl.labelGap = m.labelGap;
    ctrl.descGap = m.descGap;
    ctrl.inlineGap = m.gap;
    return ctrl;
}

} // namespace

Response detail::Switch::RunLabeled(
    Context& ctx,
    UiText label,
    bool* value,
    bool checkedState,
    const SwitchOptions& opts,
    keel::CallSite loc
) {
    ElementOptions elOpts{};
    elOpts.label = keel::move(label);
    elOpts.layout = ElementLayout::Trailing;
    elOpts.width = SizeMode::Fit;
    elOpts.size = opts.size;
    elOpts.tooltip = opts.tooltip;
    elOpts.disabled = opts.disabled;

    SwitchOptions innerOpts = opts;
    innerOpts.tooltip = {};

    Response res{};
    if (auto el = detail::Element::Open(ctx, elOpts, loc)) {
        WidgetExecGuard guard(ctx);
        res = detail::Switch::Run(ctx, value, checkedState, innerOpts, loc);
        if (el.response.rect.w > 0.0f && el.response.rect.h > 0.0f) {
            res.rect = el.response.rect;
        }
    }
    return res;
}

Response detail::Switch::Run(
    Context& ctx,
    bool* value,
    bool checkedState,
    const SwitchOptions& opts,
    keel::CallSite loc
) {

    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();

    ctx.RegisterFocusable(id, effectiveDisabled);

    Response res = ctx.Interact(id);
    Control::ForwardParentElementInteraction(ctx, effectiveDisabled, res);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    } else {
        if (res.clicked) {
            ctx.RequestFocus(id);
        }
        if (ctx.IsFocused(id) && (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter))) {
            res.clicked = true;
        }
    }

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    bool currentChecked = (value != nullptr) ? *value : checkedState;

    if (!effectiveDisabled && ctx.ConsumeAutomationBool(id, currentChecked)) {
        if (value != nullptr) *value = currentChecked;
        res.changed = true;
    }
    if (res.clicked && !effectiveDisabled) {
        currentChecked = !currentChecked;
        if (value != nullptr) {
            *value = currentChecked;
        }
        res.changed = true;
    }
    ctx.RecordAutomationBool(id, currentChecked);

    SwitchOptions optsCopy = opts;
    optsCopy.textLeft = ctx.AllocText(opts.textLeft);
    optsCopy.textRight = ctx.AllocText(opts.textRight);
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);

    const ControlSpec ctrl = EffectiveSwitchControl(activeSize, ctx.GetTheme());
    Node* node = ctx.CreateNode(NodeType::Switch, id);
    node->text = !optsCopy.textRight.empty() ? optsCopy.textRight.text : optsCopy.textLeft.text;
    node->SetPayload(ctx.AllocPayload<SwitchOptions>(optsCopy));
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(optsCopy.variant),
        optsCopy.color,
        optsCopy.symmetric,
        currentChecked,
        optsCopy.textLeft,
        optsCopy.textRight
    );
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        const auto* opts = n->As<SwitchOptions>();
        return detail::Switch::Measure(opts ? *opts : SwitchOptions{}, n->uiSize, canvas, theme, availableWidth);
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
        const auto* opts = n->As<SwitchOptions>();
        detail::Switch::Render(
            canvas,
            n->computedRect,
            n->checked,
            opts ? *opts : SwitchOptions{},
            n->uiSize,
            n->hovered,
            n->pressed,
            n->disabled,
            theme,
            n->focused
        );
    };
    node->checked = currentChecked;
    node->uiSize = activeSize;
    node->widthIndependentHeight = 1u;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = ctx.IsFocusVisible(id);

    Control::SetupNode(ctx, node, ctrl);

    return res;
}

Vec2 detail::Switch::Measure(
    const SwitchOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 /*availableWidth*/
) {
    const Vec2 ctrlDims = MeasureSwitchControl(opts, size, canvas, theme);
    const ControlSpec ctrl = EffectiveSwitchControl(size, theme);
    return Control::Measure(ctrlDims, ctrl, theme);
}

Vec2 detail::Switch::Measure(
    const SwitchOptions& opts,
    UiSize size,
    ICanvas* canvas,
    keel::f32 availableWidth
) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(opts, size, canvas, defaultTheme, availableWidth);
}

void detail::Switch::Render(
    ICanvas& canvas,
    Rect bounds,
    bool checked,
    const SwitchOptions& opts,
    UiSize size,
    bool hovered,
    bool pressed,
    bool disabled,
    const UiTheme& theme,
    bool focused
) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) {
        return;
    }

    const SwitchMetrics& m = theme.GetSwitch(size);
    const auto& pal = theme.palette;

    const Vec2 ctrlDims = MeasureSwitchControl(opts, size, &canvas, theme);
    const Rect ctrlRect = bounds;
    keel::f32 curX = ctrlRect.x + keel::max(0.0f, (ctrlRect.w - ctrlDims.x) * 0.5f);
    if (!opts.textLeft.empty() || !opts.textLeft.variants.empty()) {
        const keel::f32 leftFont = theme.ResolveFontSize(opts.textLeft, TextRole::LabelMedium, size);
        const keel::f32 leftW = TextUtil::MeasureWidth(opts.textLeft, leftFont, &canvas);
        if (!opts.textLeft.empty()) {
            const UiVariant defaultLeftVar = checked ? UiVariant::Secondary : UiVariant::Default;
            const Color leftCol = theme.ResolveTextColor(opts.textLeft, defaultLeftVar, disabled);
            canvas.DrawTextBox(
                opts.textLeft.text,
                Rect(curX, ctrlRect.y, leftW, ctrlRect.h),
                leftFont,
                leftCol,
                1.0f,
                0.5f
            );
        }
        curX += leftW + m.gap;
    }

    const keel::f32 trackY = ctrlRect.y + (ctrlRect.h - m.trackSize.y) * 0.5f;
    const Rect trackRect(curX, trackY, m.trackSize.x, m.trackSize.y);
    curX += m.trackSize.x;

    if (!opts.textRight.empty() || !opts.textRight.variants.empty()) {
        curX += m.gap;
        const keel::f32 rightFont = theme.ResolveFontSize(opts.textRight, TextRole::LabelMedium, size);
        const keel::f32 rightW = TextUtil::MeasureWidth(opts.textRight, rightFont, &canvas);
        if (!opts.textRight.empty()) {
            const UiVariant defaultRightVar = checked ? UiVariant::Default : UiVariant::Secondary;
            const Color rightCol = theme.ResolveTextColor(opts.textRight, defaultRightVar, disabled);
            canvas.DrawTextBox(
                opts.textRight.text,
                Rect(curX, ctrlRect.y, rightW, ctrlRect.h),
                rightFont,
                rightCol,
                0.0f,
                0.5f
            );
        }
    }

    // Determine track & knob colors
    Color trackFill;
    Color trackStroke{0, 0, 0, 0};
    keel::f32 strokeWidth = 0.0f;
    Color knobFill;

    if (opts.symmetric) {
        trackFill = (hovered && !disabled) ? pal.controlTrackHover : pal.controlTrack;
        trackStroke = (hovered && !disabled) ? pal.borderHover : pal.border;
        strokeWidth = 1.0f;
        knobFill = theme.ResolveOnFillInk(trackFill, pal.controlKnob, 2.0f);
    } else if (checked) {
        const UiVariant activeVar = (opts.variant == UiVariant::Default) ? UiVariant::Primary : opts.variant;
        const VariantColors& v = theme.GetVariant(activeVar);
        if (!opts.color.HasAny()) {
            const bool isOutlineTrack = (v.bg.a == 0u);
            trackFill = isOutlineTrack
                ? ((hovered && !disabled) ? pal.accentHover : pal.accent)
                : ((hovered && !disabled) ? v.bgHover : v.bg);
            trackStroke = (v.borderWidth > 0.0f) ? v.border : Color::Transparent();
            strokeWidth = v.borderWidth;
            knobFill = isOutlineTrack
                ? theme.ResolveOnFillInk(trackFill, pal.accentText, 3.0f)
                : ((theme.fillStyle == FillStyle::Soft)
                    ? v.text
                    : theme.ResolveOnFillInk(trackFill, pal.controlKnobActive, 3.0f, /*gradientFill=*/true));
        } else if (opts.color.token == StateColorToken::Ghost || (opts.color.normal.has_value() && opts.color.normal->a == 0)) {
            const StateColor resolved = theme.ResolveStateColor(opts.color);
            trackFill = (hovered && !disabled) ? resolved.hover.value_or(theme.GetVariant(UiVariant::Ghost).bgHover) : Color::Transparent();
            trackStroke = (hovered && !disabled) ? pal.borderHover : pal.border;
            strokeWidth = 1.0f;
            knobFill = pal.textPrimary;
        } else {
            const Color resolved = theme.ResolveColor(opts.color, hovered && !disabled, pressed && !disabled, false, v.bg, v.bgHover, v.bgActive, v.bg);
            const Color solidAccent = theme.ResolveSemanticAccent(opts.color, UiVariant::Primary, hovered && !disabled, pressed && !disabled, false);
            const bool isOutlineTrack = (resolved.a == 0u);
            trackFill = isOutlineTrack ? solidAccent : resolved;
            trackStroke = Color::Transparent();
            strokeWidth = 0.0f;
            knobFill = isOutlineTrack
                ? theme.ResolveOnFillInk(solidAccent, pal.controlKnobActive, 3.0f)
                : ((theme.fillStyle == FillStyle::Soft)
                    ? theme.EnsureReadableInk(solidAccent, trackFill)
                    : theme.ResolveOnFillInk(trackFill, pal.controlKnobActive, 3.0f, /*gradientFill=*/true));
        }
    } else {
        trackFill = (hovered && !disabled) ? pal.controlTrackHover : pal.controlTrack;
        trackStroke = (hovered && !disabled) ? pal.borderHover : pal.border;
        strokeWidth = 1.0f;
        knobFill = (hovered && !disabled) ? pal.controlKnobHover : pal.controlKnob;
    }

    if (disabled) {
        trackFill = trackFill.WithAlphaF(theme.disabledOpacity);
        trackStroke = trackStroke.WithAlphaF(theme.disabledOpacity);
        knobFill = knobFill.WithAlphaF(theme.disabledOpacity);
    } else if (focused) {
        trackStroke = pal.focusRing;
        strokeWidth = keel::max(strokeWidth, theme.focusRingWidth);
    }

    // Draw track & knob via active style painter
    theme.Painter().DrawSwitch(canvas, theme, SwitchPaintParams{
        .trackRect = trackRect,
        .knobDiameter = m.knobDiameter,
        .knobPadding = m.knobPadding,
        .trackFill = trackFill,
        .trackStroke = trackStroke,
        .strokeWidth = strokeWidth,
        .knobFill = knobFill,
        .checked = checked,
        .focused = focused,
        .disabled = disabled,
        .themeRadius = theme.GetRadius(size)
    });
}

} // namespace guikit
