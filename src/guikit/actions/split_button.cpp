#include "guikit/actions/split_button.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/math.h"

namespace guikit {

namespace {

struct SplitButtonState {
    bool open{false};
    Id popupId{};
};

struct SplitButtonPayload {
    ButtonOptions btn{};
    UiText origText{};
    Icon origIcon{};
    keel::f32 loadingPhase{0.0f};
    keel::f32 chevronWidth{24.0f};
    keel::f32 expandedWidth{0.0f};
    keel::f32 compactLabelWidth{0.0f};
    keel::f32 iconOnlyWidth{0.0f};
    bool chevronHovered{false};
    bool chevronPressed{false};
    bool chevronOpen{false};
};

ControlSpec EffectiveSplitControl(const ButtonOptions& opts, UiSize size, const UiTheme& theme) noexcept;

void ApplySplitButtonCompactTier(Node* child, detail::CompactTier tier, const UiTheme&) noexcept {
    if (!child) return;
    auto* p = child->As<SplitButtonPayload>();
    if (!p) return;

    child->collapsedHidden = 0u;
    p->btn.square = false;
    p->btn.icon = p->origIcon;
    p->btn.text = p->origText;
    keel::f32 targetW = p->expandedWidth;

    if (p->btn.collapsible && !p->btn.width.IsFixed() && tier != detail::CompactTier::Expanded) {
        const Icon effIcon = p->origIcon.IsValid() ? p->origIcon : p->btn.compactIcon;
        const bool canIconCollapse =
            effIcon.IsValid() &&
            !p->origText.empty() &&
            p->btn.iconPlacement == Placement::Leading;
        if (tier == detail::CompactTier::IconOnly && canIconCollapse) {
            p->btn.square = true;
            p->btn.icon = effIcon;
            p->btn.text = UiText{};
            targetW = p->iconOnlyWidth;
        } else if (!p->btn.compactText.empty()) {
            p->btn.square = false;
            p->btn.icon = p->origIcon;
            p->btn.text = p->btn.compactText;
            targetW = p->compactLabelWidth;
        }
    }

    child->text = p->btn.text.text;
    if (targetW > 0.0f) {
        child->intrinsicSize.x = targetW;
    }
}

constexpr PanelHooks kSplitButtonCompactHooks{
    .applyCompactTier = &ApplySplitButtonCompactTier
};

keel::f32 ComputeChevronWidth(const ComponentMetrics& m) noexcept {
    return keel::round(keel::clamp(m.defaultHeight * 0.72f, 20.0f, 32.0f));
}

ControlSpec EffectiveSplitControl(const ButtonOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const ComponentMetrics& m = theme.GetMetrics(size);
    const auto& inputMetrics = theme.GetInputField(size);
    return Control::FromOptions(
        opts,
        SizeMode::Fit,
        SizeMode::Fit,
        ElementLayout::Stacked,
        inputMetrics.labelGap,
        inputMetrics.descGap,
        m.paddingX
    );
}

void RenderSplitButtonNode(const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
    const auto* p = n->As<SplitButtonPayload>();
    if (!p) return;

    const Rect fullRect = n->computedRect;
    if (fullRect.w <= 0.0f || fullRect.h <= 0.0f) return;

    const ComponentMetrics& m = theme.GetMetrics(n->uiSize);
    const keel::f32 chevW = keel::min(p->chevronWidth, fullRect.w * 0.45f);
    const Rect mainRect(fullRect.x, fullRect.y, keel::max(0.0f, fullRect.w - chevW), fullRect.h);
    const Rect chevRect(fullRect.Right() - chevW, fullRect.y, chevW, fullRect.h);

    const bool mainHov = n->hovered;
    const bool mainPress = n->pressed;
    const bool chevHov = p->chevronHovered || p->chevronOpen;
    const bool chevPress = p->chevronPressed || p->chevronOpen;
    const bool anyHov = mainHov || chevHov;
    const bool anyPress = mainPress || chevPress;

    const detail::ButtonResolvedColors rc = detail::Button::ResolveColors(
        p->btn, theme, anyHov, anyPress, n->disabled, n->focused
    );
    const Color baseBg = n->disabled ? rc.restBg : (p->btn.active ? rc.activeBg : rc.restBg);
    const Color mainBg = n->disabled ? baseBg : (mainPress ? rc.activeBg : (mainHov ? rc.hoverBg : baseBg));
    const Color chevBg = n->disabled ? baseBg : (chevPress ? rc.activeBg : (chevHov ? rc.hoverBg : baseBg));
    const Color borderCol = (rc.isGhost && !n->disabled && anyHov && !p->btn.active && rc.borderW <= 0.0f)
        ? theme.palette.borderSubtle
        : rc.borderCol;
    const keel::f32 borderW = (rc.isGhost && !n->disabled && anyHov && !p->btn.active && rc.borderW <= 0.0f)
        ? 1.0f
        : rc.borderW;

    const keel::f32 radius = p->btn.border.radius.value_or(m.cornerRadius);
    const FrameKind frameKind = rc.isGhost ? FrameKind::ToolbarButton : FrameKind::Button;
    const keel::Optional<Gradient> bgGrad = p->btn.background.IsBackgroundEnabled(true)
        ? theme.ResolveGradient(p->btn.background, anyHov, anyPress || p->btn.active, n->disabled)
        : keel::kNullOpt;
    const keel::Optional<Gradient> bdrGrad = (borderW > 0.0f)
        ? theme.ResolveGradient(p->btn.border.color, anyHov, anyPress || p->btn.active || n->focused, n->disabled)
        : keel::kNullOpt;

    theme.Painter().DrawFrame(canvas, theme, frameKind, FramePaintParams{
        .rect = fullRect,
        .radius = radius,
        .explicitRadius = p->btn.border.radius.has_value(),
        .bg = baseBg,
        .border = borderCol,
        .borderWidth = borderW,
        .explicitBorder = p->btn.border.HasExplicitStroke(),
        .hovered = anyHov,
        .pressed = anyPress,
        .active = p->btn.active,
        .focused = n->focused && !n->disabled,
        .disabled = n->disabled,
        .accent = theme.palette.accent,
        .bgGradient = bgGrad.has_value() ? keel::Optional<const Gradient&>(*bgGrad) : keel::kNullOpt,
        .borderGradient = bdrGrad.has_value() ? keel::Optional<const Gradient&>(*bdrGrad) : keel::kNullOpt
    });

    // Preserve outer frame border and 3D bevels when highlighting an individual half
    const keel::f32 frameInset = keel::max(borderW, theme.Painter().GetChromeMetrics(theme).frameBevelInset);
    const Rect innerRect(
        fullRect.x + frameInset,
        fullRect.y + frameInset,
        keel::max(0.0f, fullRect.w - frameInset * 2.0f),
        keel::max(0.0f, fullRect.h - frameInset * 2.0f)
    );
    const keel::f32 innerRadius = keel::max(0.0f, radius - frameInset);

    canvas.PushClip(fullRect);

    if (mainBg.a > 0 && mainBg != baseBg && mainRect.w > 0.0f && innerRect.w > 0.0f && innerRect.h > 0.0f) {
        canvas.PushClip(mainRect);
        canvas.DrawRoundRect(innerRect, innerRadius, mainBg, Color::Transparent(), 0.0f);
        canvas.PopClip();
    }
    if (chevBg.a > 0 && chevBg != baseBg && chevRect.w > 0.0f && innerRect.w > 0.0f && innerRect.h > 0.0f) {
        canvas.PushClip(chevRect);
        canvas.DrawRoundRect(innerRect, innerRadius, chevBg, Color::Transparent(), 0.0f);
        canvas.PopClip();
    }

    // Left primary action content (delegated to Button::Render with transparent chrome)
    const keel::f32 mainShift = theme.Painter().GetButtonContentOffset(theme, mainPress, p->btn.active, n->disabled);
    const Rect shiftedMainRect(mainRect.x + mainShift, mainRect.y + mainShift, mainRect.w, mainRect.h);
    ButtonOptions mainBtn = p->btn;
    mainBtn.style = ButtonStyle::Ghost;
    mainBtn.background = StateColor::None();
    mainBtn.border = {.width = 0.0f};
    mainBtn.active = false;
    mainBtn.trailingIcon = {};
    mainBtn.text.color = StateColor{rc.textCol, rc.textCol, rc.textCol, rc.textCol};
    if (!mainBtn.iconColor.has_value()) {
        mainBtn.iconColor = rc.textCol;
    }
    detail::Button::Render(
        canvas,
        shiftedMainRect,
        mainBtn,
        n->uiSize,
        false,
        false,
        n->disabled,
        theme,
        false,
        p->loadingPhase
    );

    // Subtle vertical divider separating primary action from chevron trigger
    const keel::f32 sepX = chevRect.x;
    const keel::f32 sepPadY = keel::round(fullRect.h * 0.18f);
    const Color sepBase = (p->btn.style == ButtonStyle::Solid || p->btn.variant == UiVariant::Primary ||
                           p->btn.variant == UiVariant::Success || p->btn.variant == UiVariant::Warning ||
                           p->btn.variant == UiVariant::Danger  || p->btn.variant == UiVariant::Info)
        ? rc.textCol.WithAlphaF(n->disabled ? 0.14f : 0.28f)
        : theme.palette.border.WithAlphaF(n->disabled ? 0.20f : (anyHov ? 0.85f : 0.55f));
    theme.Painter().DrawDivider(
        canvas,
        theme,
        Vec2(sepX, fullRect.y + sepPadY),
        Vec2(sepX, fullRect.Bottom() - sepPadY),
        sepBase,
        1.0f
    );

    // Right chevron glyph
    const keel::f32 chevShift = theme.Painter().GetButtonContentOffset(theme, chevPress, false, n->disabled);
    const keel::f32 chevIconSz = keel::round(m.iconSize * 0.78f);
    const Rect chevIconRect(
        chevRect.x + (chevRect.w - chevIconSz) * 0.5f + chevShift,
        chevRect.y + (chevRect.h - chevIconSz) * 0.5f + chevShift,
        chevIconSz,
        chevIconSz
    );
    const Color chevCol = rc.textCol.WithAlphaF(n->disabled ? theme.disabledOpacity : (chevHov ? 0.96f : 0.80f));
    Icon::ChevronDown().Draw(canvas, chevIconRect, chevCol);

    canvas.PopClip();
}

struct SplitPrepared {
    Id menuId{};
    Response baseRes{};
    SplitButtonPayload* payload{nullptr};
    SplitButtonState* state{nullptr};
};

SplitPrepared RunSplitButtonShell(
    Context& ctx,
    ButtonOptions opts,
    ContextMenuOptions& menuOpts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const bool interactionBlocked = effectiveDisabled || opts.loading;
    const UiSize activeSize = opts.size;
    const ComponentMetrics& metrics = ctx.GetTheme().GetMetrics(activeSize);
    const keel::f32 chevW = ComputeChevronWidth(metrics);

    auto idScope = ctx.IdScope(id.value);
    const Id menuId = ctx.MakeChildId(keel::CallSite::current());

    auto& dropState = ctx.GetOrCreateState<SplitButtonState>(id);

    const Rect prevUnclipped = ctx.GetPrevUnclippedBounds(id);
    const Rect prevClipped = ctx.GetPrevFrameBounds(id);
    const Rect prevRect = (prevUnclipped.w > 0.0f) ? prevUnclipped : prevClipped;
    const keel::f32 effChevW = (prevRect.w > chevW) ? chevW : (prevRect.w * 0.35f);
    const Rect chevRect(prevRect.Right() - effChevW, prevRect.y, effChevW, prevRect.h);

    const Vec2 mouse = ctx.GetMousePos();
    const Id activeId = ctx.GetActiveId();
    const bool otherActive = activeId.IsValid() && activeId != id && !ctx.IsMouseClicked();
    const bool overClipped = !otherActive && (prevClipped.w > 0.0f && prevClipped.h > 0.0f) && prevClipped.Contains(mouse);
    const bool overChevron = overClipped && chevRect.Contains(mouse) && !ctx.IsMouseOccluded(id, mouse);
    const bool inChevron = overChevron && activeId != id;

    ctx.RegisterFocusable(id, interactionBlocked);

    Response baseRes{};
    if (!inChevron) {
        baseRes = ctx.Interact(id);
        if (overChevron) {
            baseRes.hovered = false;
            baseRes.clicked = false;
        }
        if (effectiveDisabled) {
            baseRes.clicked = false;
            baseRes.hovered = false;
            baseRes.pressed = false;
        } else if (opts.loading) {
            baseRes.clicked = false;
            baseRes.pressed = false;
        } else {
            if (baseRes.clicked) {
                ctx.RequestFocus(id);
            }
            if (ctx.IsFocused(id) && (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter))) {
                baseRes.clicked = true;
            }
        }
    } else {
        baseRes.id = id;
        baseRes.ctx = &ctx;
        baseRes.rect = prevRect;
    }

    if (interactionBlocked) {
        dropState.open = false;
    } else if (inChevron && ctx.IsMouseClicked()) {
        dropState.open = !dropState.open;
        ctx.ConsumeMouseClick();
        ctx.InvalidateAll();
    } else if (ctx.IsFocused(id) && ctx.ConsumeKey(Key::Down)) {
        if (!dropState.open) {
            dropState.open = true;
            menuOpts.autoFocusFirst = true;
            ctx.InvalidateAll();
        }
    }

    keel::f32 loadingPhase = 0.0f;
    if (opts.loading && !effectiveDisabled) {
        loadingPhase = keel::as<keel::f32>(keel::fmod(keel::max(0.0, ctx.GetCurrentTime()) * 1.35, 1.0));
        ctx.RequestRepaint(2);
    }

    ButtonOptions optsCopy = opts;
    optsCopy.square = false;
    optsCopy.trailingIcon = {};
    optsCopy.text = ctx.AllocText(opts.text);
    optsCopy.compactText = ctx.AllocText(opts.compactText);
    optsCopy.badge = ctx.AllocText(opts.badge);
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);
    if (!opts.icon.GetPath().empty()) {
        optsCopy.icon = opts.icon.WithPath(ctx.AllocString(opts.icon.GetPath()));
    }
    if (!opts.compactIcon.GetPath().empty()) {
        optsCopy.compactIcon = opts.compactIcon.WithPath(ctx.AllocString(opts.compactIcon.GetPath()));
    }

    const bool visualOpen = dropState.open && dropState.popupId.IsValid() && ctx.IsPopupOpen(dropState.popupId);
    const bool chevHovered = !interactionBlocked && inChevron;
    const bool chevPressed = !interactionBlocked && inChevron && (ctx.IsMouseDown() || visualOpen);

    if ((baseRes.hovered || chevHovered) && !visualOpen) {
        bool wasCompacted = false;
        if (opts.tooltip.empty() && !opts.text.empty() && opts.collapsible &&
            (!opts.compactText.empty() || opts.icon.IsValid() || opts.compactIcon.IsValid()) &&
            prevRect.w > 0.0f) {
            ButtonOptions inner = optsCopy;
            inner.width = AxisSize::Fit();
            inner.minWidth = keel::kNullOpt;
            inner.maxWidth = keel::kNullOpt;
            const keel::f32 fullW = detail::Button::Measure(inner, activeSize, ctx.GetCanvas(), ctx.GetTheme()).x + chevW;
            wasCompacted = (prevRect.w + 0.5f < fullW);
        }
        const UiText& effTooltip = !opts.tooltip.empty()
            ? opts.tooltip
            : ((wasCompacted && !opts.text.empty()) ? opts.text : UiText{});
        if (!effTooltip.empty()) {
            ctx.SetTooltip(effTooltip, prevRect);
        }
    }

    Node* node = ctx.CreateNode(NodeType::Button, id);
    auto* payload = ctx.AllocPayload<SplitButtonPayload>(SplitButtonPayload{
        .btn = optsCopy,
        .origText = optsCopy.text,
        .origIcon = optsCopy.icon,
        .loadingPhase = loadingPhase,
        .chevronWidth = chevW,
        .chevronHovered = chevHovered,
        .chevronPressed = chevPressed,
        .chevronOpen = visualOpen
    });
    node->text = payload->btn.text.text;
    node->SetPayload(payload);
    if (payload->btn.collapsible && !payload->btn.width.IsFixed() &&
        (!payload->btn.compactText.empty() ||
         ((payload->origIcon.IsValid() || payload->btn.compactIcon.IsValid()) && !payload->origText.empty()))) {
        node->panelHooks = &kSplitButtonCompactHooks;
    }

    const ControlSpec ctrl = EffectiveSplitControl(payload->btn, activeSize, ctx.GetTheme());
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(payload->btn.style),
        keel::as<keel::u8>(payload->btn.variant),
        payload->btn.iconPlacement,
        keel::as<keel::u8>(payload->btn.align),
        payload->btn.active,
        payload->btn.loading,
        payload->btn.collapsible,
        loadingPhase,
        payload->btn.iconColor.value_or(Color::Transparent()),
        payload->btn.width,
        payload->btn.height,
        activeSize,
        payload->btn.background,
        payload->btn.border,
        keel::as<keel::u8>(payload->origIcon.GetType()),
        keel::as<keel::u8>(payload->origIcon.GetId()),
        payload->origIcon.GetPath(),
        keel::as<keel::u8>(payload->btn.compactIcon.GetType()),
        keel::as<keel::u8>(payload->btn.compactIcon.GetId()),
        payload->btn.compactIcon.GetPath(),
        payload->origText,
        payload->btn.compactText,
        payload->btn.badge,
        chevW,
        chevHovered,
        chevPressed,
        visualOpen
    );

    node->widthIndependentHeight = 1u;
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        auto* p = const_cast<SplitButtonPayload*>(n->As<SplitButtonPayload>());
        if (!p) return {};
        const ControlSpec c = EffectiveSplitControl(p->btn, n->uiSize, theme);
        auto measureVariant = [&](const ButtonOptions& b) noexcept -> Vec2 {
            ButtonOptions inner = b;
            inner.width = AxisSize::Fit();
            inner.minWidth = keel::kNullOpt;
            inner.maxWidth = keel::kNullOpt;
            Vec2 sz = detail::Button::Measure(inner, n->uiSize, canvas, theme, availableWidth);
            sz.x += p->chevronWidth;
            if (c.width.IsFixed()) {
                sz.x = c.width.Dp();
            } else if (c.minWidth.has_value()) {
                sz.x = keel::max(*c.minWidth, sz.x);
            }
            return Control::Measure(sz, c, theme);
        };
        p->btn.square = false;
        p->btn.icon = p->origIcon;
        p->btn.text = p->origText;
        const Vec2 expSz = measureVariant(p->btn);
        p->expandedWidth = expSz.x;
        p->compactLabelWidth = expSz.x;
        p->iconOnlyWidth = expSz.x;
        if (p->btn.collapsible && !p->btn.width.IsFixed()) {
            if (!p->btn.compactText.empty()) {
                ButtonOptions compactBtn = p->btn;
                compactBtn.square = false;
                compactBtn.icon = p->origIcon;
                compactBtn.text = p->btn.compactText;
                p->compactLabelWidth = measureVariant(compactBtn).x;
                p->iconOnlyWidth = p->compactLabelWidth;
            }
            const Icon effIcon = p->origIcon.IsValid() ? p->origIcon : p->btn.compactIcon;
            if (effIcon.IsValid() && !p->origText.empty() && p->btn.iconPlacement == Placement::Leading) {
                ButtonOptions iconBtn = p->btn;
                iconBtn.square = true;
                iconBtn.icon = effIcon;
                iconBtn.text = UiText{};
                p->iconOnlyWidth = measureVariant(iconBtn).x;
            }
        }
        return expSz;
    };
    node->renderFn = &RenderSplitButtonNode;
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = baseRes.hovered;
    node->pressed = baseRes.pressed;
    node->focused = ctx.IsFocusVisible(id);

    Control::SetupNode(ctx, node, ctrl);

    menuOpts.disabled = interactionBlocked;
    if (menuOpts.size == UiSize::Md && activeSize != UiSize::Md) {
        menuOpts.size = activeSize;
    }
    menuOpts.anchorRect = chevRect;
    if (!menuOpts.minWidth.has_value()) {
        menuOpts.minWidth = keel::max(160.0f, prevRect.w);
    }
    if (!menuOpts.anchorPos.has_value() && prevRect.w > 0.0f && prevRect.h > 0.0f) {
        menuOpts.anchorPos = Vec2{prevRect.x, prevRect.Bottom() + 4.0f};
    }

    return SplitPrepared{
        .menuId = menuId,
        .baseRes = baseRes,
        .payload = payload,
        .state = &dropState
    };
}

} // namespace

SplitButtonResponse detail::SplitButton::Run(
    Context& ctx,
    keel::ArrayRef<ContextMenuItem> items,
    ButtonOptions opts,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    const SplitPrepared prep = RunSplitButtonShell(ctx, keel::move(opts), menuOpts, loc);
    auto scope = ctx.IdScope(prep.menuId.value);
    const ContextMenuResponse menuRes = detail::ContextMenu::Run(
        ctx,
        prep.state->open,
        items,
        menuOpts,
        keel::CallSite::current()
    );
    prep.state->popupId = menuRes.id;
    if (prep.payload) {
        prep.payload->chevronOpen = menuRes.isOpen;
    }

    SplitButtonResponse out{};
    static_cast<Response&>(out) = prep.baseRes;
    out.toggled = prep.baseRes.clicked;
    out.selectionChanged = menuRes.changed;
    out.selectedIndex = menuRes.clickedIndex;
    out.clickedId = menuRes.clickedId;
    out.isOpen = menuRes.isOpen;
    out.changed = out.toggled || out.selectionChanged;
    return out;
}

MenuScope detail::SplitButton::Open(
    Context& ctx,
    bool& primaryClicked,
    ButtonOptions opts,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    const SplitPrepared prep = RunSplitButtonShell(ctx, keel::move(opts), menuOpts, loc);
    primaryClicked = prep.baseRes.clicked;
    prep.state->popupId = prep.menuId;
    return detail::ContextMenu::OpenWithId(ctx, prep.menuId, prep.state->open, menuOpts);
}

} // namespace guikit
