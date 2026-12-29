#include "guikit/actions/button.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/math.h"

namespace guikit {

namespace {

ControlSpec EffectiveButtonControl(const ButtonOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const ComponentMetrics& m = theme.GetMetrics(size);
    const auto& inputMetrics = theme.GetInputField(size);
    ControlSpec c = Control::FromOptions(
        opts,
        SizeMode::Fit,
        SizeMode::Fit,
        ElementLayout::Stacked,
        inputMetrics.labelGap,
        inputMetrics.descGap,
        m.paddingX
    );
    if (opts.square) {
        c.width = AxisSize::Fit();
        c.minWidth = keel::kNullOpt;
        c.maxWidth = keel::kNullOpt;
    }
    return c;
}

void DrawButtonSpinner(ICanvas& canvas, Rect r, Color col, keel::f32 phase) {
    if (r.w <= 1.0f || r.h <= 1.0f || col.a == 0) return;
    const keel::f32 diameter = keel::min(r.w, r.h);
    const keel::f32 strokeW = keel::clamp(diameter * 0.14f, 1.5f, 3.0f);
    const keel::f32 radius = keel::max(1.0f, (diameter - strokeW) * 0.5f);
    const Vec2 center(r.x + r.w * 0.5f, r.y + r.h * 0.5f);

    // Concentric background ring + 250-degree rotating arc (single-quad SDF on GPU canvases)
    canvas.DrawArc(center, radius, 0.0f, keel::kTauF, col.WithAlphaF(0.22f), strokeW, /*roundCaps=*/false);

    const keel::f32 startA = phase * keel::kTauF;
    const keel::f32 sweep = 1.38f * keel::kPiF;
    canvas.DrawArc(center, radius, startA, startA + sweep, col, strokeW, /*roundCaps=*/true);
}

void DrawButtonGlyph(ICanvas& canvas, const ButtonOptions& opts, Rect r, Color col, keel::f32 phase) {
    if (opts.loading) {
        DrawButtonSpinner(canvas, r, col, phase);
    } else if (opts.icon.IsValid()) {
        opts.icon.Draw(canvas, r, col);
    }
}

Vec2 MeasureButtonCapsule(
    const ButtonOptions& opts,
    const ControlSpec& ctrl,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) {
    const ComponentMetrics& m = theme.GetMetrics(size);
    const keel::f32 capFontSize = theme.ResolveFontSize(opts.text, TextRole::LabelLarge, size);
    const keel::f32 badgeFontSize = theme.ResolveFontSize(opts.badge, m.fontSize * 0.78f);
    const bool hasIcon = opts.loading || opts.icon.IsValid();
    const bool hasTrailingIcon = opts.trailingIcon.IsValid();
    const bool hasCapsuleText = !opts.text.empty();
    const bool hasBadge = opts.badge.HasContentOrReserve();
    const keel::f32 baseH = ctrl.height.IsFixed() ? ctrl.height.Dp() : m.defaultHeight;

    // Explicit square button or icon-only button with no text variants or badge defaults to square
    if (opts.square) {
        return {baseH, baseH};
    }
    if (hasIcon && !hasTrailingIcon && !hasCapsuleText && opts.text.variants.empty() && !hasBadge) {
        const keel::f32 w = ctrl.width.IsFixed() ? ctrl.width.Dp() : baseH;
        return {w, baseH};
    }

    const keel::f32 maxTextW = TextUtil::MeasureWidth(opts.text, capFontSize, canvas);

    keel::f32 contentW = 0.0f;
    keel::f32 contentH = baseH;
    if (hasIcon && maxTextW > 0.0f) {
        if (opts.iconPlacement == Placement::Top || opts.iconPlacement == Placement::Bottom) {
            contentW = keel::max(m.iconSize, maxTextW);
            contentH = keel::max(baseH, m.iconSize + 4.0f + capFontSize + m.paddingY * 2.0f);
        } else {
            const keel::f32 gap = keel::max(4.0f, m.paddingX * 0.55f);
            contentW = m.iconSize + gap + maxTextW;
        }
    } else if (hasIcon) {
        contentW = m.iconSize;
    } else if (maxTextW > 0.0f) {
        contentW = maxTextW;
    }

    if (hasBadge) {
        const keel::f32 badgeTextW = TextUtil::MeasureWidth(opts.badge, badgeFontSize, canvas);
        const keel::f32 badgeW = badgeTextW + 10.0f;
        if (contentW > 0.0f) {
            contentW += 6.0f;
        }
        contentW += badgeW;
    }

    if (hasTrailingIcon) {
        const keel::f32 trailSz = keel::round(m.iconSize * 0.82f);
        const keel::f32 trailGap = keel::max(4.0f, m.paddingX * 0.45f);
        if (contentW > 0.0f) {
            contentW += trailGap;
        }
        contentW += trailSz;
    }

    keel::f32 totalW = contentW + m.paddingX * 2.0f;
    if (ctrl.width.IsFixed()) {
        totalW = ctrl.width.Dp();
    } else if (ctrl.minWidth.has_value()) {
        totalW = keel::max(m.defaultHeight, keel::max(*ctrl.minWidth, totalW));
    } else {
        totalW = keel::max(m.defaultHeight, totalW);
    }
    return {totalW, contentH};
}

} // namespace

namespace {

struct ButtonPayload {
    ButtonOptions opts{};
    UiText origText{};
    Icon origIcon{};
    bool origSquare{false};
    keel::f32 loadingPhase{0.0f};
    keel::f32 expandedWidth{0.0f};
    keel::f32 compactLabelWidth{0.0f};
    keel::f32 iconOnlyWidth{0.0f};
};

void ApplyButtonCompactTier(Node* child, detail::CompactTier tier, const UiTheme&) noexcept {
    if (!child) return;
    auto* p = child->As<ButtonPayload>();
    if (!p) return;

    child->collapsedHidden = 0u;
    p->opts.square = p->origSquare;
    p->opts.icon = p->origIcon;
    p->opts.text = p->origText;
    keel::f32 targetW = p->expandedWidth;

    if (p->opts.collapsible && !p->origSquare && !p->opts.width.IsFixed() && tier != detail::CompactTier::Expanded) {
        const Icon effIcon = p->origIcon.IsValid() ? p->origIcon : p->opts.compactIcon;
        const bool canIconCollapse =
            effIcon.IsValid() &&
            !p->origText.empty() &&
            p->opts.iconPlacement == Placement::Leading;
        if (tier == detail::CompactTier::IconOnly && canIconCollapse) {
            p->opts.square = !p->opts.trailingIcon.IsValid();
            p->opts.icon = effIcon;
            p->opts.text = UiText{};
            targetW = p->iconOnlyWidth;
        } else if (!p->opts.compactText.empty()) {
            p->opts.square = false;
            p->opts.icon = p->origIcon;
            p->opts.text = p->opts.compactText;
            targetW = p->compactLabelWidth;
        }
    }

    child->text = p->opts.text.text;
    if (targetW > 0.0f) {
        child->intrinsicSize.x = targetW;
    }
}

constexpr PanelHooks kButtonCompactHooks{
    .applyCompactTier = &ApplyButtonCompactTier
};

} // namespace

bool detail::Button::IsGhostNode(const Node* node) noexcept {
    if (!node || node->type != NodeType::Button) return false;
    const auto* p = node->As<ButtonPayload>();
    if (!p) return false;
    return (p->opts.style == ButtonStyle::Ghost) ||
           (p->opts.style == ButtonStyle::Default && p->opts.variant == UiVariant::Ghost);
}

Response detail::Button::Run(Context& ctx, const ButtonOptions& opts, keel::CallSite loc) {

    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const bool interactionBlocked = effectiveDisabled || opts.loading;
    const UiSize activeSize = opts.size;

    if (opts.focusable) {
        ctx.RegisterFocusable(id, interactionBlocked);
    }

    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    } else if (opts.loading) {
        res.clicked = false;
        res.pressed = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    } else {
        if (res.clicked && opts.focusable) {
            ctx.RequestFocus(id);
        }
        if (opts.focusable && ctx.IsFocused(id) && (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter))) {
            res.clicked = true;
        }
    }

    if (res.hovered) {
        bool wasCompacted = false;
        if (opts.tooltip.empty() && !opts.text.empty() && !opts.square && opts.collapsible &&
            (!opts.compactText.empty() || opts.icon.IsValid() || opts.compactIcon.IsValid()) &&
            res.rect.w > 0.0f) {
            const keel::f32 fullW = detail::Button::Measure(opts, activeSize, ctx.GetCanvas(), ctx.GetTheme()).x;
            wasCompacted = (res.rect.w + 0.5f < fullW);
        }
        const UiText& effTooltip = !opts.tooltip.empty()
            ? opts.tooltip
            : (((opts.square && opts.icon.IsValid()) || wasCompacted) && !opts.text.empty() ? opts.text : UiText{});
        if (!effTooltip.empty()) {
            ctx.SetTooltip(effTooltip, res.rect);
        }
    }

    keel::f32 loadingPhase = 0.0f;
    if (opts.loading && !effectiveDisabled) {
        loadingPhase = keel::as<keel::f32>(keel::fmod(keel::max(0.0, ctx.GetCurrentTime()) * 1.35, 1.0));
        ctx.RequestRepaint(2);
    }

    ButtonOptions optsCopy = opts;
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
    if (!opts.trailingIcon.GetPath().empty()) {
        optsCopy.trailingIcon = opts.trailingIcon.WithPath(ctx.AllocString(opts.trailingIcon.GetPath()));
    }

    Node* node = ctx.CreateNode(NodeType::Button, id);
    node->preservesFocusOnClick = opts.focusable ? 0u : 1u;
    auto* payload = ctx.AllocPayload<ButtonPayload>(ButtonPayload{
        .opts = optsCopy,
        .origText = optsCopy.text,
        .origIcon = optsCopy.icon,
        .origSquare = optsCopy.square,
        .loadingPhase = loadingPhase
    });
    const ButtonOptions* bOpts = &payload->opts;
    node->text = bOpts->text.text;
    node->SetPayload(payload);
    if (bOpts->collapsible && !bOpts->square && !bOpts->width.IsFixed() &&
        (!bOpts->compactText.empty() || ((bOpts->icon.IsValid() || bOpts->compactIcon.IsValid()) && !bOpts->text.empty()))) {
        node->panelHooks = &kButtonCompactHooks;
    }

    const ControlSpec ctrl = EffectiveButtonControl(*bOpts, activeSize, ctx.GetTheme());
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(bOpts->style),
        keel::as<keel::u8>(bOpts->variant),
        bOpts->iconPlacement,
        keel::as<keel::u8>(bOpts->align),
        bOpts->active,
        bOpts->loading,
        loadingPhase,
        bOpts->square,
        bOpts->collapsible,
        bOpts->iconColor.value_or(Color::Transparent()),
        bOpts->width,
        bOpts->height,
        bOpts->minWidth.value_or(0.0f),
        bOpts->maxWidth.value_or(0.0f),
        bOpts->minHeight.value_or(0.0f),
        bOpts->maxHeight.value_or(0.0f),
        activeSize,
        bOpts->background,
        bOpts->border,
        keel::as<keel::u8>(bOpts->icon.GetType()),
        keel::as<keel::u8>(bOpts->icon.GetId()),
        bOpts->icon.GetPath(),
        keel::as<keel::u8>(bOpts->compactIcon.GetType()),
        keel::as<keel::u8>(bOpts->compactIcon.GetId()),
        bOpts->compactIcon.GetPath(),
        keel::as<keel::u8>(bOpts->trailingIcon.GetType()),
        keel::as<keel::u8>(bOpts->trailingIcon.GetId()),
        bOpts->trailingIcon.GetPath(),
        bOpts->text,
        bOpts->compactText,
        bOpts->badge
    );
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        auto* p = const_cast<ButtonPayload*>(n->As<ButtonPayload>());
        if (!p) {
            return detail::Button::Measure(ButtonOptions{}, n->uiSize, canvas, theme, availableWidth);
        }
        p->opts.square = p->origSquare;
        p->opts.icon = p->origIcon;
        p->opts.text = p->origText;
        const Vec2 expSz = detail::Button::Measure(p->opts, n->uiSize, canvas, theme, availableWidth);
        p->expandedWidth = expSz.x;
        p->compactLabelWidth = expSz.x;
        p->iconOnlyWidth = expSz.x;
        if (p->opts.collapsible && !p->origSquare && !p->opts.width.IsFixed()) {
            if (!p->opts.compactText.empty()) {
                ButtonOptions compactOpts = p->opts;
                compactOpts.square = false;
                compactOpts.icon = p->origIcon;
                compactOpts.text = p->opts.compactText;
                p->compactLabelWidth = detail::Button::Measure(compactOpts, n->uiSize, canvas, theme, availableWidth).x;
                p->iconOnlyWidth = p->compactLabelWidth;
            }
            const Icon effIcon = p->origIcon.IsValid() ? p->origIcon : p->opts.compactIcon;
            if (effIcon.IsValid() && !p->origText.empty() && p->opts.iconPlacement == Placement::Leading) {
                ButtonOptions iconOpts = p->opts;
                iconOpts.square = !p->opts.trailingIcon.IsValid();
                iconOpts.icon = effIcon;
                iconOpts.text = UiText{};
                p->iconOnlyWidth = detail::Button::Measure(iconOpts, n->uiSize, canvas, theme, availableWidth).x;
            }
        }
        return expSz;
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
        const auto* p = n->As<ButtonPayload>();
        ButtonOptions effOpts = p ? p->opts : ButtonOptions{};
        const bool isGhost = (effOpts.style == ButtonStyle::Ghost) ||
                             (effOpts.style == ButtonStyle::Default && effOpts.variant == UiVariant::Ghost);
        const bool isNeutral = (effOpts.variant == UiVariant::Default ||
                                effOpts.variant == UiVariant::Ghost ||
                                effOpts.variant == UiVariant::Secondary ||
                                effOpts.variant == UiVariant::Muted);
        if (isGhost && isNeutral) {
            Color ambPrimary{};
            Color ambSecondary{};
            if (Control::ResolveAmbientContrastInk(n, theme, ambPrimary, ambSecondary)) {
                if (!effOpts.text.color.HasAny()) {
                    effOpts.text.color = StateColor{ambPrimary, ambPrimary, ambPrimary};
                }
                if (!effOpts.iconColor.has_value()) {
                    effOpts.iconColor = ambPrimary;
                }
                if (!effOpts.background.HasAny() && effOpts.background.IsBackgroundEnabled(true)) {
                    effOpts.background = StateColor{
                        Color::Transparent(),
                        ambPrimary.WithAlphaF(0.18f),
                        ambPrimary.WithAlphaF(0.28f),
                        Color::Transparent()
                    };
                }
            }
        }
        detail::Button::Render(
            canvas,
            n->computedRect,
            effOpts,
            n->uiSize,
            n->hovered,
            n->pressed,
            n->disabled,
            theme,
            n->focused,
            p ? p->loadingPhase : 0.0f
        );
    };
    node->uiSize = activeSize;
    node->widthIndependentHeight = 1u;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = ctx.IsFocusVisible(id);

    Control::SetupNode(ctx, node, ctrl);
    if (!ctrl.width.IsFixed()) {
        const keel::f32 defaultMinW = (bOpts->square && bOpts->height.IsFixed())
            ? bOpts->height.Dp()
            : ctx.GetTheme().GetMetrics(activeSize).defaultHeight;
        node->minWidth = keel::max(node->minWidth, defaultMinW);
    }
    if (bOpts->square && (!node->parent || node->parent->type != NodeType::Element) &&
        !bOpts->height.IsFixed() && !bOpts->height.IsStretch()) {
        node->heightMode = SizeMode::Fit;
    }

    return res;
}

Vec2 detail::Button::Measure(const ButtonOptions& opts, UiSize size, ICanvas* canvas, const UiTheme& theme, keel::f32 /*availableWidth*/) {
    const ControlSpec ctrl = EffectiveButtonControl(opts, size, theme);
    const Vec2 capsuleDims = MeasureButtonCapsule(opts, ctrl, size, canvas, theme);
    return Control::Measure(capsuleDims, ctrl, theme);
}

Vec2 detail::Button::Measure(const ButtonOptions& opts, UiSize size, ICanvas* canvas, keel::f32 availableWidth) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(opts, size, canvas, defaultTheme, availableWidth);
}

detail::ButtonResolvedColors detail::Button::ResolveColors(
    const ButtonOptions& opts,
    const UiTheme& theme,
    bool hovered,
    bool pressed,
    bool disabled,
    bool focused
) noexcept {
    ButtonResolvedColors out{};
    const auto& pal = theme.palette;
    const bool isDark = (theme.mode == ThemeMode::Dark);
    const bool hasCtrlBg = opts.background.IsBackgroundEnabled(true);
    const bool isGhostBtn = (opts.style == ButtonStyle::Ghost) ||
                            (opts.style == ButtonStyle::Default && opts.variant == UiVariant::Ghost);
    const bool isSemantic = (opts.variant == UiVariant::Primary ||
                             opts.variant == UiVariant::Success ||
                             opts.variant == UiVariant::Warning ||
                             opts.variant == UiVariant::Danger  ||
                             opts.variant == UiVariant::Info);

    out.isGhost = isGhostBtn;
    out.borderW = (opts.border.width > 0.0f) ? opts.border.width : 0.0f;

    Color restBg = Color::Transparent();
    Color hovBg = Color::Transparent();
    Color actBg = Color::Transparent();
    Color defaultText = pal.textPrimary;

    if (isGhostBtn) {
        const VariantColors& ghost = theme.GetVariant(UiVariant::Ghost);
        if (isSemantic) {
            const Color seed = theme.GetSemanticAccent(opts.variant);
            defaultText = theme.EnsureReadableInk(seed, pal.surface);
            if (hasCtrlBg) {
                hovBg = seed.WithAlphaF(theme.SoftTintAlpha(false, false));
                actBg = seed.WithAlphaF(theme.SoftTintAlpha(false, true));
            }
        } else {
            defaultText = ghost.text;
            if (hasCtrlBg) {
                hovBg = ghost.bgHover;
                actBg = ghost.bgActive;
            }
        }
        out.borderCol = (opts.border.width > 0.0f) ? pal.border : ghost.border;
        if (!disabled && opts.active) {
            out.borderCol = defaultText.WithAlphaF(0.35f);
            out.borderW = keel::max(out.borderW, 1.0f);
        }
    } else if (opts.style == ButtonStyle::Default) {
        const UiVariant effVar = isSemantic ? opts.variant : UiVariant::Secondary;
        const VariantColors& vc = theme.GetVariant(effVar);
        defaultText = vc.text;
        out.borderCol = vc.border;
        if (opts.border.width <= 0.0f) out.borderW = vc.borderWidth;
        if (hasCtrlBg) {
            restBg = vc.bg;
            hovBg = vc.bgHover;
            actBg = vc.bgActive;
        }
    } else if (opts.style == ButtonStyle::Solid) {
        const bool useCuratedSolid = isSemantic && (theme.fillStyle == FillStyle::Solid);
        const Color seed = isSemantic ? theme.GetSemanticAccent(opts.variant) : pal.accent;
        if (hasCtrlBg) {
            if (useCuratedSolid) {
                const VariantColors& vc = theme.GetVariant(opts.variant);
                restBg = vc.bg;
                hovBg = vc.bgHover;
                actBg = vc.bgActive;
            } else {
                restBg = seed;
                hovBg = isDark ? seed.Lighten(0.08f) : seed.Lighten(0.07f);
                actBg = isDark ? seed.Darken(0.08f) : seed.Darken(0.09f);
            }
        }
        const Color effBg = hasCtrlBg
            ? (pressed ? actBg : (opts.active ? (hovered ? hovBg : actBg) : (hovered ? hovBg : restBg)))
            : seed;
        const Color autoText = Color::BestTextColor(effBg);
        if (useCuratedSolid) {
            const VariantColors& vc = theme.GetVariant(opts.variant);
            defaultText = (Color::ContrastRatio(vc.text, effBg) >= 4.5f) ? vc.text : autoText;
        } else {
            defaultText = autoText;
        }
        if (opts.border.width > 0.0f) {
            out.borderCol = defaultText.WithAlphaF(0.65f);
        }
    } else if (opts.style == ButtonStyle::Soft) {
        const Color seed = isSemantic ? theme.GetSemanticAccent(opts.variant) : pal.accent;
        const Color baseBg = Color::Lerp(pal.surface, seed, isDark ? 0.22f : 0.15f).WithAlpha(255u);
        out.borderCol = Color::Lerp(pal.border, seed, isDark ? 0.45f : 0.40f).WithAlpha(255u);
        if (opts.border.width <= 0.0f) out.borderW = 1.0f * keel::max(theme.borderScale, 0.5f);
        if (hasCtrlBg) {
            restBg = baseBg;
            hovBg = Color::Lerp(pal.surface, seed, isDark ? 0.32f : 0.23f).WithAlpha(255u);
            actBg = Color::Lerp(pal.surface, seed, isDark ? 0.42f : 0.31f).WithAlpha(255u);
        }
        const Color effBg = hasCtrlBg
            ? (pressed ? actBg : (opts.active ? (hovered ? hovBg : actBg) : (hovered ? hovBg : restBg)))
            : pal.surface;
        defaultText = theme.EnsureReadableInk(isDark ? seed.Lighten(0.18f) : seed.Darken(0.16f), effBg);
    } else {
        // ButtonStyle::Outline
        const Color seed = isSemantic ? theme.GetSemanticAccent(opts.variant) : pal.borderHover;
        defaultText = isSemantic ? theme.EnsureReadableInk(seed, pal.surface) : pal.textPrimary;
        out.borderCol = isSemantic ? seed.WithAlphaF(0.85f) : pal.borderHover;
        if (opts.border.width <= 0.0f) out.borderW = 1.25f * keel::max(theme.borderScale, 0.5f);
        if (hasCtrlBg) {
            hovBg = isSemantic ? seed.WithAlphaF(theme.SoftTintAlpha(false, false)) : pal.surfaceHover;
            actBg = isSemantic ? seed.WithAlphaF(theme.SoftTintAlpha(false, true)) : pal.surfaceActive;
        }
    }

    // Explicit low-level flat background override (never alters ButtonStyle / FrameKind)
    if (hasCtrlBg && opts.background.HasAny() && !opts.background.IsNone()) {
        if (opts.background.IsSurface()) {
            if (opts.background.HasAlphaScale()) {
                restBg = restBg.ScaleAlpha(opts.background.alphaScale);
                hovBg = hovBg.ScaleAlpha(opts.background.alphaScale);
                actBg = actBg.ScaleAlpha(opts.background.alphaScale);
            }
        } else {
            restBg = theme.ResolveColor(opts.background, false, opts.active, disabled, restBg);
            hovBg = theme.ResolveColor(opts.background, true, false, disabled, hovBg);
            actBg = theme.ResolveColor(opts.background, false, true, disabled, actBg);
            if (!opts.text.color.HasAny()) {
                if (const auto bgGrad = theme.ResolveGradient(opts.background, false, false, false)) {
                    const Color darkInk = Color::DefaultDarkInk();
                    const Color lightInk = Color::DefaultLightInk();
                    const Color c0 = bgGrad->stops[0].color;
                    const Color c1 = bgGrad->stops[(bgGrad->stopCount > 1u) ? (bgGrad->stopCount - 1u) : 0u].color;
                    if (c0.a >= 180u || c1.a >= 180u) {
                        const keel::f32 minDark = keel::min(Color::ContrastRatio(darkInk, c0), Color::ContrastRatio(darkInk, c1));
                        const keel::f32 minLight = keel::min(Color::ContrastRatio(lightInk, c0), Color::ContrastRatio(lightInk, c1));
                        defaultText = (minLight >= minDark) ? lightInk : darkInk;
                    }
                } else if (restBg.a >= 180u) {
                    defaultText = Color::BestTextColor(restBg);
                }
            }
        }
    }

    if (disabled) {
        out.restBg = restBg.WithAlphaF(theme.disabledOpacity);
        out.hoverBg = out.restBg;
        out.activeBg = out.restBg;
        out.bg = out.restBg;
        out.borderCol = out.borderCol.WithAlphaF(theme.disabledOpacity);
        if (!isGhostBtn && restBg.a >= 180u && !opts.text.color.HasAny()) {
            const keel::f32 bgAlpha = keel::as<keel::f32>(out.bg.a) / 255.0f;
            const Color compBg = Color::Lerp(pal.surface, restBg, bgAlpha).WithAlpha(255u);
            if (Color::ContrastRatio(defaultText, compBg) < 4.5f) {
                defaultText = Color::BestTextColor(compBg);
            }
        }
    } else {
        out.restBg = restBg;
        out.hoverBg = hovBg;
        out.activeBg = actBg;
        if (pressed) out.bg = actBg;
        else if (opts.active) out.bg = hovered ? hovBg : actBg;
        else if (hovered) out.bg = hovBg;
        else out.bg = restBg;
    }

    out.textCol = opts.text.color.HasAny()
        ? theme.ResolveTextStateColor(opts.text.color).Resolve(hovered, pressed || opts.active, disabled, defaultText)
        : (disabled ? defaultText.WithAlphaF(theme.disabledOpacity) : defaultText);

    if (opts.border.color.HasAny()) {
        out.borderCol = theme.ResolveColor(opts.border.color, hovered, pressed || opts.active || focused, disabled, out.borderCol);
    }

    if (focused && !disabled) {
        if (!opts.border.color.active.has_value()) {
            out.borderCol = pal.focusRing;
        }
        out.borderW = keel::max(out.borderW, theme.focusRingWidth);
    }

    return out;
}

void detail::Button::Render(
    ICanvas& canvas,
    Rect bounds,
    const ButtonOptions& opts,
    UiSize size,
    bool hovered,
    bool pressed,
    bool disabled,
    const UiTheme& theme,
    bool focused,
    keel::f32 loadingPhase
) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) {
        return;
    }

    const ComponentMetrics& m = theme.GetMetrics(size);
    const UiText& effectiveCapsuleText = opts.text;
    const keel::f32 capFontSize = theme.ResolveFontSize(effectiveCapsuleText, TextRole::LabelLarge, size);
    const Rect capsuleRect = bounds;

    const ButtonResolvedColors rc = ResolveColors(opts, theme, hovered, pressed, disabled, focused);
    const Color textCol = rc.textCol;

    // Clip all button capsule content strictly to capsuleRect to prevent any bleeding
    canvas.PushClip(capsuleRect);

    // Background & border via active style painter
    const keel::f32 radius = opts.border.radius.has_value() ? *opts.border.radius : m.cornerRadius;
    const keel::Optional<Gradient> bgGrad = opts.background.IsBackgroundEnabled(true)
        ? theme.ResolveGradient(opts.background, hovered, pressed || opts.active, disabled)
        : keel::kNullOpt;
    const keel::Optional<Gradient> bdrGrad = (rc.borderW > 0.0f)
        ? theme.ResolveGradient(opts.border.color, hovered, pressed || opts.active || focused, disabled)
        : keel::kNullOpt;

    theme.Painter().DrawFrame(
        canvas,
        theme,
        rc.isGhost ? FrameKind::ToolbarButton : FrameKind::Button,
        FramePaintParams{
            .rect = capsuleRect,
            .radius = radius,
            .explicitRadius = opts.border.radius.has_value(),
            .bg = rc.bg,
            .border = rc.borderCol,
            .borderWidth = rc.borderW,
            .explicitBorder = opts.border.HasExplicitStroke(),
            .hovered = hovered,
            .pressed = pressed,
            .active = opts.active,
            .focused = focused,
            .disabled = disabled,
            .bgGradient = bgGrad.has_value() ? keel::Optional<const Gradient&>(*bgGrad) : keel::kNullOpt,
            .borderGradient = bdrGrad.has_value() ? keel::Optional<const Gradient&>(*bdrGrad) : keel::kNullOpt
        }
    );

    const bool hasIcon = opts.loading || opts.icon.IsValid();
    const bool hasCapsuleText = !effectiveCapsuleText.empty();
    const Color icoCol = opts.iconColor.has_value()
        ? (disabled ? opts.iconColor->WithAlphaF(theme.disabledOpacity) : *opts.iconColor)
        : textCol;
    const keel::f32 padX = opts.square ? keel::min(m.paddingX, 2.0f) : m.paddingX;

    // Reserve optional trailing icon and trailing badge inside capsule
    const keel::f32 trailSz = keel::round(m.iconSize * 0.82f);
    const keel::f32 trailGap = keel::max(4.0f, m.paddingX * 0.45f);
    bool drawTrailingIcon = false;
    keel::f32 trailReserve = 0.0f;
    if (opts.trailingIcon.IsValid() && !opts.square) {
        if (capsuleRect.w >= padX * 2.0f + trailSz) {
            drawTrailingIcon = true;
            trailReserve = trailSz + ((hasIcon || hasCapsuleText) ? trailGap : 0.0f);
        }
    }

    const keel::f32 badgeFontSize = theme.ResolveFontSize(opts.badge, m.fontSize * 0.78f);
    keel::f32 badgeW = 0.0f;
    keel::f32 badgeGap = 0.0f;
    bool drawBadge = false;
    if (!opts.badge.empty() && !opts.square) {
        badgeW = TextUtil::MeasureWidth(opts.badge, badgeFontSize, &canvas) + 10.0f;
        badgeGap = (hasIcon || hasCapsuleText) ? 6.0f : 0.0f;
        if (capsuleRect.w >= padX * 2.0f + trailReserve + badgeW + badgeGap + (hasCapsuleText ? capFontSize * 1.5f : (hasIcon ? m.iconSize : 0.0f))) {
            drawBadge = true;
        }
    }
    const keel::f32 pressShift = theme.Painter().GetButtonContentOffset(theme, pressed, opts.active, disabled);
    const keel::f32 rightReserved = (drawBadge ? (badgeW + badgeGap) : 0.0f) + trailReserve;
    const Rect contentBounds(
        capsuleRect.x + pressShift,
        capsuleRect.y + pressShift,
        keel::max(0.0f, capsuleRect.w - rightReserved),
        capsuleRect.h
    );
    if (drawTrailingIcon) {
        const Rect trailRect(
            capsuleRect.Right() - padX - trailSz + pressShift,
            capsuleRect.y + (capsuleRect.h - trailSz) * 0.5f + pressShift,
            trailSz,
            trailSz
        );
        const Color trailCol = icoCol.WithAlphaF(disabled ? 0.55f : (hovered || pressed || opts.active ? 0.95f : 0.78f));
        opts.trailingIcon.Draw(canvas, trailRect, trailCol);
    }
    if (drawBadge) {
        const keel::f32 badgeH = keel::min(capsuleRect.h - 4.0f, badgeFontSize + 5.0f);
        const Rect badgeRect(
            capsuleRect.Right() - padX - trailReserve - badgeW + pressShift,
            capsuleRect.y + (capsuleRect.h - badgeH) * 0.5f + pressShift,
            badgeW,
            badgeH
        );
        Color badgeBg = textCol.WithAlphaF(0.18f);
        Color badgeFg = textCol;
        if (opts.badge.color.HasAny()) {
            badgeFg = theme.ResolveTextStateColor(opts.badge.color).Resolve(hovered, pressed || opts.active, disabled, textCol);
            badgeBg = badgeFg.WithAlphaF(0.20f);
        }
        theme.Painter().DrawBadge(canvas, theme, badgeRect, badgeBg, Color::Transparent(), 0.0f, badgeH * 0.5f);
        canvas.DrawTextBox(opts.badge.text, badgeRect, badgeFontSize, badgeFg, 0.5f, 0.5f);
    }

    if (hasIcon && (!hasCapsuleText || opts.square)) {
        // Icon-only or Square ToolButton with icon
        const keel::f32 isz = m.iconSize;
        keel::f32 iconX = contentBounds.x + (contentBounds.w - isz) * 0.5f;
        if (!opts.square) {
            if (opts.align == Alignment::Start) {
                iconX = contentBounds.x + padX;
            } else if (opts.align == Alignment::End) {
                iconX = contentBounds.x + contentBounds.w - padX - isz;
            }
        }
        const Rect iconBounds(
            iconX,
            contentBounds.y + (contentBounds.h - isz) * 0.5f,
            isz, isz
        );
        DrawButtonGlyph(canvas, opts, iconBounds, icoCol, loadingPhase);
    } else if (!hasIcon && hasCapsuleText) {
        // Label-only with automatic ellipsis
        const keel::f32 rightPad = (drawBadge && !drawTrailingIcon) ? 0.0f : padX;
        const keel::f32 availW = keel::max(0.0f, contentBounds.w - padX - rightPad);
        const Rect textRect(contentBounds.x + padX, contentBounds.y, availW, contentBounds.h);
        keel::f32 alignX = 0.5f;
        if (!opts.square) {
            if (opts.align == Alignment::Start) {
                alignX = 0.0f;
            } else if (opts.align == Alignment::End) {
                alignX = 1.0f;
            }
        }
        theme.Painter().DrawControlText(canvas, theme, effectiveCapsuleText.text, textRect, capFontSize, textCol, disabled, alignX, 0.5f);
    } else if (hasIcon && hasCapsuleText) {
        // Icon + Label
        const keel::f32 rightPad = (drawBadge && !drawTrailingIcon) ? 0.0f : padX;
        const keel::f32 gap = keel::max(4.0f, m.paddingX * 0.55f);
        if (opts.iconPlacement == Placement::Top) {
            const keel::f32 vGap = 4.0f;
            const keel::f32 textH = canvas.GetLineHeight(capFontSize);
            const keel::f32 totalContentH = m.iconSize + vGap + textH;
            const keel::f32 startY = contentBounds.y + (contentBounds.h - totalContentH) * 0.5f;
            keel::f32 iconX = contentBounds.x + (contentBounds.w - m.iconSize) * 0.5f;
            keel::f32 alignX = 0.5f;
            if (opts.align == Alignment::Start) {
                iconX = contentBounds.x + padX;
                alignX = 0.0f;
            } else if (opts.align == Alignment::End) {
                iconX = contentBounds.x + contentBounds.w - rightPad - m.iconSize;
                alignX = 1.0f;
            }
            DrawButtonGlyph(canvas, opts, Rect(iconX, startY, m.iconSize, m.iconSize), icoCol, loadingPhase);
            const Rect textRect(contentBounds.x + padX, startY + m.iconSize + vGap, keel::max(0.0f, contentBounds.w - padX - rightPad), textH);
            theme.Painter().DrawControlText(canvas, theme, effectiveCapsuleText.text, textRect, capFontSize, textCol, disabled, alignX, 0.5f);
        } else if (opts.iconPlacement == Placement::Bottom) {
            const keel::f32 vGap = 4.0f;
            const keel::f32 textH = canvas.GetLineHeight(capFontSize);
            const keel::f32 totalContentH = m.iconSize + vGap + textH;
            const keel::f32 startY = contentBounds.y + (contentBounds.h - totalContentH) * 0.5f;
            keel::f32 iconX = contentBounds.x + (contentBounds.w - m.iconSize) * 0.5f;
            keel::f32 alignX = 0.5f;
            if (opts.align == Alignment::Start) {
                iconX = contentBounds.x + padX;
                alignX = 0.0f;
            } else if (opts.align == Alignment::End) {
                iconX = contentBounds.x + contentBounds.w - rightPad - m.iconSize;
                alignX = 1.0f;
            }
            const Rect textRect(contentBounds.x + padX, startY, keel::max(0.0f, contentBounds.w - padX - rightPad), textH);
            theme.Painter().DrawControlText(canvas, theme, effectiveCapsuleText.text, textRect, capFontSize, textCol, disabled, alignX, 0.5f);
            DrawButtonGlyph(canvas, opts, Rect(iconX, startY + textH + vGap, m.iconSize, m.iconSize), icoCol, loadingPhase);
        } else if (opts.iconPlacement == Placement::Trailing) {
            const keel::f32 availTextW = keel::max(0.0f, contentBounds.w - padX - rightPad - m.iconSize - gap);
            const keel::f32 iconY = contentBounds.y + (contentBounds.h - m.iconSize) * 0.5f;
            keel::f32 textW = canvas.MeasureText(effectiveCapsuleText.text, capFontSize).x;
            if (textW > availTextW + kTextSubpixelTolerance && availTextW < capFontSize * 1.25f) {
                DrawButtonGlyph(canvas, opts, Rect(contentBounds.x + (contentBounds.w - m.iconSize) * 0.5f, iconY, m.iconSize, m.iconSize), icoCol, loadingPhase);
            } else {
                keel::FixedString<256> truncatedLabel;
                keel::StringRef displayLabel = effectiveCapsuleText.text;
                if (textW > availTextW + kTextSubpixelTolerance && availTextW > 0.0f) {
                    truncatedLabel = TextUtil::TruncateWithEllipsis(effectiveCapsuleText.text, availTextW, capFontSize, &canvas);
                    displayLabel = truncatedLabel;
                    textW = canvas.MeasureText(displayLabel, capFontSize).x;
                }
                const keel::f32 totalContentW = m.iconSize + gap + textW;
                const keel::f32 centeredStartX = contentBounds.x + (contentBounds.w - totalContentW) * 0.5f;
                const keel::f32 minStartX = contentBounds.x + padX;
                const keel::f32 maxStartX = contentBounds.x + contentBounds.w - rightPad - totalContentW;
                keel::f32 startX = centeredStartX;
                if (opts.align == Alignment::Start) {
                    startX = minStartX;
                } else if (opts.align == Alignment::End) {
                    startX = maxStartX;
                } else if (!effectiveCapsuleText.variants.empty() || contentBounds.w < totalContentW + padX + rightPad) {
                    startX = minStartX;
                }
                const Rect textRect(startX, contentBounds.y, textW, contentBounds.h);
                canvas.DrawTextBox(displayLabel, textRect, capFontSize, textCol, 0.0f, 0.5f);
                DrawButtonGlyph(canvas, opts, Rect(startX + textW + gap, iconY, m.iconSize, m.iconSize), icoCol, loadingPhase);
            }
        } else { // Leading / default
            const keel::f32 availTextW = keel::max(0.0f, contentBounds.w - padX - rightPad - m.iconSize - gap);
            const keel::f32 iconY = contentBounds.y + (contentBounds.h - m.iconSize) * 0.5f;
            keel::f32 textW = canvas.MeasureText(effectiveCapsuleText.text, capFontSize).x;
            if (textW > availTextW + kTextSubpixelTolerance && availTextW < capFontSize * 1.25f) {
                DrawButtonGlyph(canvas, opts, Rect(contentBounds.x + (contentBounds.w - m.iconSize) * 0.5f, iconY, m.iconSize, m.iconSize), icoCol, loadingPhase);
            } else {
                keel::FixedString<256> truncatedLabel;
                keel::StringRef displayLabel = effectiveCapsuleText.text;
                if (textW > availTextW + kTextSubpixelTolerance && availTextW > 0.0f) {
                    truncatedLabel = TextUtil::TruncateWithEllipsis(effectiveCapsuleText.text, availTextW, capFontSize, &canvas);
                    displayLabel = truncatedLabel;
                    textW = canvas.MeasureText(displayLabel, capFontSize).x;
                }
                const keel::f32 totalContentW = m.iconSize + gap + textW;
                const keel::f32 centeredStartX = contentBounds.x + (contentBounds.w - totalContentW) * 0.5f;
                const keel::f32 minStartX = contentBounds.x + padX;
                const keel::f32 maxStartX = contentBounds.x + contentBounds.w - rightPad - totalContentW;
                keel::f32 startX = centeredStartX;
                if (opts.align == Alignment::Start) {
                    startX = minStartX;
                } else if (opts.align == Alignment::End) {
                    startX = maxStartX;
                } else if (!effectiveCapsuleText.variants.empty() || contentBounds.w < totalContentW + padX + rightPad) {
                    startX = minStartX;
                }
                DrawButtonGlyph(canvas, opts, Rect(startX, iconY, m.iconSize, m.iconSize), icoCol, loadingPhase);
                const keel::f32 remainingW = keel::max(0.0f, (contentBounds.x + contentBounds.w - rightPad) - (startX + m.iconSize + gap));
                const Rect textRect(startX + m.iconSize + gap, contentBounds.y, remainingW, contentBounds.h);
                canvas.DrawTextBox(displayLabel, textRect, capFontSize, textCol, 0.0f, 0.5f);
            }
        }
    }

    canvas.PopClip();
}

} // namespace guikit
