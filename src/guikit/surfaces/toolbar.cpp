#include "guikit/surfaces/toolbar.hpp"
#include "guikit/display/separator.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/overlays/context_menu.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/solver.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/surfaces/carousel.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "keel/math.h"
#include "keel/small_array.h"

namespace guikit {

using detail::CarouselData;

namespace {
struct ToolButtonPayload {
    ButtonOptions btn{};
    UiText origText{};
    UiText compactText{};
    Icon origIcon{};
    Icon compactIcon{};
    UiText badge{};
    UiVariant badgeVariant{UiVariant::Primary};
    keel::f32 expandedWidth{0.0f};
    keel::f32 compactLabelWidth{0.0f};
    keel::f32 iconOnlyWidth{0.0f};
    keel::f32 splitChevronWidth{0.0f};
    bool origSquare{false};
    bool collapsible{true};
    bool isSplit{false};
    bool chevronHovered{false};
    bool chevronPressed{false};
    bool chevronOpen{false};
};

struct ToolbarLabelPayload {
    UiText label{};
    TextOptions opts{};
    keel::f32 expandedWidth{0.0f};
    bool collapsible{true};
};

void ApplyToolButtonCompactTier(Node* child, detail::CompactTier tier, const UiTheme&) noexcept {
    if (!child) return;
    auto* p = child->As<ToolButtonPayload>();
    if (!p) return;

    child->collapsedHidden = 0u;
    p->btn.square = p->origSquare;
    p->btn.icon = p->origIcon;
    p->btn.text = (p->origSquare && p->origIcon.IsValid()) ? UiText{} : p->origText;
    keel::f32 targetW = p->expandedWidth;

    if (p->collapsible && !p->origSquare && tier != detail::CompactTier::Expanded) {
        const Icon effIcon = p->origIcon.IsValid() ? p->origIcon : p->compactIcon;
        const bool canIconCollapse =
            effIcon.IsValid() &&
            !p->origText.empty() &&
            p->btn.iconPlacement == Placement::Leading;
        if (tier == detail::CompactTier::IconOnly && canIconCollapse) {
            p->btn.square = p->isSplit || !p->btn.trailingIcon.IsValid();
            p->btn.icon = effIcon;
            p->btn.text = UiText{};
            targetW = p->iconOnlyWidth;
        } else if (!p->compactText.empty()) {
            p->btn.square = false;
            p->btn.icon = p->origIcon;
            p->btn.text = p->compactText;
            targetW = p->compactLabelWidth;
        }
    }

    child->text = p->btn.text.text;
    if (targetW > 0.0f) {
        child->intrinsicSize.x = targetW;
    }
}

void MeasureToolButtonTiers(
    const Node* n,
    ToolButtonPayload* p,
    keel::f32 availableWidth,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (!p) return;
    const keel::f32 splitExtra = p->isSplit ? p->splitChevronWidth : 0.0f;

    p->btn.square = p->origSquare;
    p->btn.icon = p->origIcon;
    p->btn.text = (p->origSquare && p->origIcon.IsValid()) ? UiText{} : p->origText;
    const Vec2 expSz = detail::Button::Measure(p->btn, n->uiSize, canvas, theme, availableWidth);
    p->expandedWidth = expSz.x + splitExtra;
    p->compactLabelWidth = p->expandedWidth;
    p->iconOnlyWidth = p->expandedWidth;

    if (p->collapsible && !p->origSquare) {
        if (!p->compactText.empty()) {
            ButtonOptions compactBtn = p->btn;
            compactBtn.square = false;
            compactBtn.icon = p->origIcon;
            compactBtn.text = p->compactText;
            p->compactLabelWidth = detail::Button::Measure(compactBtn, n->uiSize, canvas, theme, availableWidth).x + splitExtra;
            p->iconOnlyWidth = p->compactLabelWidth;
        }
        const Icon effIcon = p->origIcon.IsValid() ? p->origIcon : p->compactIcon;
        if (effIcon.IsValid() && !p->origText.empty() && p->btn.iconPlacement == Placement::Leading) {
            ButtonOptions iconBtn = p->btn;
            iconBtn.square = p->isSplit || !p->btn.trailingIcon.IsValid();
            iconBtn.icon = effIcon;
            iconBtn.text = UiText{};
            p->iconOnlyWidth = detail::Button::Measure(iconBtn, n->uiSize, canvas, theme, availableWidth).x + splitExtra;
        }
    }
}

constexpr PanelHooks kToolButtonHooks{
    .applyCompactTier = &ApplyToolButtonCompactTier
};

void ApplyToolbarLabelCompactTier(Node* child, detail::CompactTier tier, const UiTheme&) noexcept {
    if (!child) return;
    const auto* p = child->As<ToolbarLabelPayload>();
    if (!p || !p->collapsible) {
        child->collapsedHidden = 0u;
        return;
    }
    const bool hide = (tier >= detail::CompactTier::CompactLabels);
    child->collapsedHidden = hide ? 1u : 0u;
    child->intrinsicSize.x = hide ? 0.0f : p->expandedWidth;
}

constexpr PanelHooks kToolbarLabelHooks{
    .applyCompactTier = &ApplyToolbarLabelCompactTier
};

void RenderToolBadge(const Node* n, const ToolButtonPayload* p, ICanvas& canvas, const UiTheme& theme) noexcept {
    if (!p || p->badge.empty()) return;
    const auto& pal = theme.palette;
    const Color semanticBg = theme.GetSemanticAccent(p->badgeVariant);
    const Color resolvedBg = p->badge.color.HasAny()
        ? theme.ResolveSemanticAccent(p->badge.color, p->badgeVariant, n->hovered, n->pressed, false)
        : semanticBg;
    const keel::f32 badgeFont = keel::max(9.0f, theme.ResolveFontSize(p->badge, TextRole::LabelSmall, n->uiSize) - 1.5f);
    const Vec2 badgeDims = canvas.MeasureText(p->badge.text, badgeFont);
    const keel::f32 badgeH = keel::min(n->computedRect.h * 0.48f, keel::max(13.0f, badgeFont + 3.0f));
    const keel::f32 badgeW = keel::min(n->computedRect.w - 4.0f, keel::max(badgeH, badgeDims.x + 6.0f));
    const keel::f32 rightInset = p->isSplit ? (p->splitChevronWidth + 2.0f) : 2.0f;
    const Rect badgeRect(
        n->computedRect.Right() - badgeW - rightInset,
        n->computedRect.y + 2.0f,
        badgeW,
        badgeH
    );
    const Color badgeBg = n->disabled ? resolvedBg.WithAlphaF(theme.disabledOpacity) : resolvedBg;
    const Color baseInk = Color::BestTextColor(resolvedBg);
    const Color badgeTextCol = n->disabled ? baseInk.WithAlphaF(theme.disabledOpacity) : baseInk;
    theme.Painter().DrawBadge(canvas, theme, badgeRect, badgeBg, pal.surface, 1.5f, badgeH * 0.5f);
    canvas.DrawTextBox(p->badge.text, badgeRect, badgeFont, badgeTextCol, 0.5f, 0.5f);
}

void RenderToolButtonNode(const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
    const auto* p = n->As<ToolButtonPayload>();
    if (!p || !p->isSplit) {
        ButtonOptions effOpts = p ? p->btn : ButtonOptions{};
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
        detail::Button::Render(canvas, n->computedRect, effOpts, n->uiSize, n->hovered, n->pressed, n->disabled, theme, n->focused);
        RenderToolBadge(n, p, canvas, theme);
        return;
    }

    const Rect fullRect = n->computedRect;
    if (fullRect.w <= 0.0f || fullRect.h <= 0.0f) return;

    const keel::f32 chevW = keel::min(p->splitChevronWidth, fullRect.w * 0.45f);
    const Rect mainRect(fullRect.x, fullRect.y, keel::max(0.0f, fullRect.w - chevW), fullRect.h);
    const Rect chevRect(fullRect.Right() - chevW, fullRect.y, chevW, fullRect.h);

    const ComponentMetrics& m = theme.GetMetrics(n->uiSize);
    const auto& pal = theme.palette;
    const keel::f32 radius = p->btn.border.radius.value_or(m.cornerRadius);
    const bool active = p->btn.active;
    const bool mainHov = n->hovered;
    const bool mainPress = n->pressed;
    const bool chevHov = p->chevronHovered || p->chevronOpen;
    const bool chevPress = p->chevronPressed || p->chevronOpen;
    const bool anyHov = mainHov || chevHov;
    const bool anyPress = mainPress || chevPress;

    const detail::ButtonResolvedColors rc = detail::Button::ResolveColors(
        p->btn, theme, anyHov, anyPress, n->disabled, n->focused
    );
    const Color baseBg = n->disabled ? rc.restBg : (active ? rc.activeBg : rc.restBg);
    const Color mainBg = n->disabled ? baseBg : (mainPress ? rc.activeBg : (mainHov ? rc.hoverBg : baseBg));
    const Color chevBg = n->disabled ? baseBg : (chevPress ? rc.activeBg : (chevHov ? rc.hoverBg : baseBg));
    const Color textCol = rc.textCol;
    const Color borderCol = (rc.isGhost && !n->disabled && anyHov && !active && rc.borderW <= 0.0f)
        ? pal.borderSubtle
        : rc.borderCol;
    const keel::f32 borderW = (rc.isGhost && !n->disabled && anyHov && !active && rc.borderW <= 0.0f)
        ? 1.0f
        : rc.borderW;

    const FrameKind splitKind = rc.isGhost ? FrameKind::ToolbarButton : FrameKind::Button;
    const keel::Optional<Gradient> bgGrad = p->btn.background.IsBackgroundEnabled(true)
        ? theme.ResolveGradient(p->btn.background, anyHov, anyPress || active, n->disabled)
        : keel::kNullOpt;
    const keel::Optional<Gradient> bdrGrad = (borderW > 0.0f)
        ? theme.ResolveGradient(p->btn.border.color, anyHov, anyPress || active || n->focused, n->disabled)
        : keel::kNullOpt;
    theme.Painter().DrawFrame(canvas, theme, splitKind, FramePaintParams{
        .rect = fullRect,
        .radius = radius,
        .explicitRadius = p->btn.border.radius.has_value(),
        .bg = baseBg,
        .border = borderCol,
        .borderWidth = borderW,
        .explicitBorder = p->btn.border.HasExplicitStroke(),
        .hovered = anyHov,
        .pressed = anyPress,
        .active = active,
        .focused = n->focused && !n->disabled,
        .disabled = n->disabled,
        .accent = pal.accent,
        .bgGradient = bgGrad.has_value() ? keel::Optional<const Gradient&>(*bgGrad) : keel::kNullOpt,
        .borderGradient = bdrGrad.has_value() ? keel::Optional<const Gradient&>(*bdrGrad) : keel::kNullOpt
    });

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

    const keel::f32 mainShift = theme.Painter().GetButtonContentOffset(theme, mainPress, active, n->disabled);
    const Rect shiftedMainRect(mainRect.x + mainShift, mainRect.y + mainShift, mainRect.w, mainRect.h);
    ButtonOptions mainBtn = p->btn;
    mainBtn.style = ButtonStyle::Ghost;
    mainBtn.background = StateColor::None();
    mainBtn.border = {.width = 0.0f};
    mainBtn.active = false;
    mainBtn.text.color = StateColor{textCol, textCol, textCol, textCol};
    if (!mainBtn.iconColor.has_value()) {
        mainBtn.iconColor = textCol;
    }
    detail::Button::Render(canvas, shiftedMainRect, mainBtn, n->uiSize, false, false, n->disabled, theme, false);

    const keel::f32 sepX = chevRect.x;
    const keel::f32 sepPadY = (anyHov && !active) ? 2.0f : keel::round(fullRect.h * 0.20f);
    const Color sepCol = active
        ? textCol.WithAlphaF(n->disabled ? 0.15f : 0.28f)
        : pal.border.WithAlphaF(n->disabled ? 0.20f : (anyHov ? 0.85f : 0.45f));
    theme.Painter().DrawDivider(canvas, theme, Vec2(sepX, fullRect.y + sepPadY), Vec2(sepX, fullRect.Bottom() - sepPadY), sepCol, 1.0f);

    const keel::f32 chevShift = theme.Painter().GetButtonContentOffset(theme, chevPress, false, n->disabled);
    const keel::f32 chevIconSz = keel::round(m.iconSize * 0.72f);
    const Rect chevIconRect(
        chevRect.x + (chevRect.w - chevIconSz) * 0.5f + chevShift,
        chevRect.y + (chevRect.h - chevIconSz) * 0.5f + chevShift,
        chevIconSz,
        chevIconSz
    );
    const Color chevCol = textCol.WithAlphaF(n->disabled ? theme.disabledOpacity : (chevHov || active ? 0.95f : 0.75f));
    Icon::ChevronDown().Draw(canvas, chevIconRect, chevCol);

    RenderToolBadge(n, p, canvas, theme);
    canvas.PopClip();
}
} // namespace

void ToolbarScope::InvalidateContext() noexcept {
    if (m_ctx) {
        m_ctx->InvalidateAll();
    }
}

void ToolbarScope::Separator(keel::f32 ratio, keel::CallSite loc) {
    if (!m_ctx || !m_node) return;
    guikit::detail::Separator::Run(*m_ctx, ratio, m_node->borderColor, loc);
}

void ToolbarScope::Spacer(keel::f32 flex, keel::CallSite loc) {
    if (!m_ctx) return;
    const Id id = m_ctx->MakeChildId(loc);
    Node* spacer = m_ctx->CreateNode(NodeType::Spacer, id);
    if (m_opts.orientation == Orientation::Vertical) {
        spacer->widthMode = SizeMode::Fit;
        spacer->heightMode = SizeMode::Stretch;
    } else {
        spacer->widthMode = SizeMode::Stretch;
    }
    spacer->isSpacer = true;
    spacer->flexGrow = flex;
    spacer->measureFn = [](const Node*, keel::f32 /*availableWidth*/, ICanvas*, const UiTheme&) noexcept -> Vec2 {
        return {0.0f, 0.0f};
    };
}

void ToolbarScope::Gap(keel::f32 dp, keel::CallSite loc) {
    if (!m_ctx) return;
    guikit::detail::Spacer::Gap(*m_ctx, dp, loc);
}

Response ToolbarScope::Label(
    UiText text,
    bool collapsible,
    TextOptions textOpts,
    keel::CallSite loc
) {
    if (!m_ctx) return Response{};
    const Id id = m_ctx->MakeChildId(loc);
    const bool effectiveDisabled = m_ctx->IsDisabled();
    Response res = m_ctx->Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    }

    Node* node = m_ctx->CreateNode(NodeType::Text, id);
    auto* data = m_ctx->AllocPayload<ToolbarLabelPayload>();
    data->label = m_ctx->AllocText(text);
    data->opts = textOpts;
    data->collapsible = collapsible;

    node->text = data->label.text;
    node->SetPayload(data);
    node->panelHooks = &kToolbarLabelHooks;
    node->visualHash = keel::hash_args(data->opts.role, data->opts.variant, data->opts.align, data->label, data->collapsible);
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        auto* d = const_cast<ToolbarLabelPayload*>(n->As<ToolbarLabelPayload>());
        if (!d) {
            return detail::Text::Measure(n->text, TextOptions{}, canvas, theme, availableWidth);
        }
        const Vec2 sz = detail::Text::Measure(d->label, d->opts, canvas, theme, availableWidth);
        d->expandedWidth = sz.x;
        return sz;
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
        if (n->IsCollapsedOut() || n->computedRect.w <= 0.0f || n->computedRect.h <= 0.0f) {
            return;
        }
        const auto* d = n->As<ToolbarLabelPayload>();
        UiText lbl = d ? d->label : UiText(n->text);
        const TextOptions effOpts = d ? d->opts : TextOptions{};
        if (!lbl.color.HasAny() &&
            (effOpts.variant == UiVariant::Default || effOpts.variant == UiVariant::Secondary || effOpts.variant == UiVariant::Muted)) {
            Color ambPrimary{};
            Color ambSecondary{};
            if (Control::ResolveAmbientContrastInk(n, theme, ambPrimary, ambSecondary)) {
                const Color ink = (effOpts.variant == UiVariant::Default) ? ambPrimary : ambSecondary;
                lbl.color = StateColor{ink, ink, ink};
            }
        }
        detail::Text::Render(canvas, n->computedRect, lbl, effOpts, n->hovered, n->disabled, theme);
    };
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->align = textOpts.align;
    node->uiSize = m_opts.size;
    node->widthIndependentHeight = 1u;
    node->widthMode = SizeMode::Fit;
    node->heightMode = SizeMode::Fit;

    m_ctx->AdaptChildToContainer(node);
    return res;
}

Response ToolbarScope::Action(
    ToolButtonOptions opts,
    keel::CallSite loc
) {
    if (!m_ctx) return Response{};
    if (!opts.style.has_value()) {
        opts.style = m_opts.buttonStyle;
    }
    return detail::Toolbar::ToolButton(*m_ctx, opts, loc);
}

Response ToolbarScope::Toggle(
    bool& active,
    ToolButtonOptions opts,
    keel::CallSite loc
) {
    if (!m_ctx) return Response{};
    ApplyToggleStyle(opts, m_opts.buttonStyle, active);
    Response res = detail::Toolbar::ToolButton(*m_ctx, opts, loc);
    if (res.clicked) {
        active = !active;
        res.changed = true;
        m_ctx->InvalidateAll();
    }
    return res;
}

ContextMenuResponse ToolbarScope::Dropdown(
    ToolButtonOptions opts,
    keel::ArrayRef<ContextMenuItem> menuItems,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    if (!m_ctx) return ContextMenuResponse{};
    if (!opts.style.has_value()) {
        opts.style = m_opts.buttonStyle;
    }
    const bool hasExplicitTrailing =
        opts.trailingIcon.IsValid() ||
        (opts.icon.IsValid() && opts.iconPlacement == Placement::Trailing);
    if (!opts.square && !hasExplicitTrailing) {
        opts.trailingIcon = Icon::ChevronDown();
    }
    struct DropdownMenuState {
        bool open{false};
        Id popupId{};
    };
    const Id rootId = m_ctx->MakeChildId(loc);
    auto& state = m_ctx->GetOrCreateState<DropdownMenuState>(rootId);
    const bool visualOpen = state.open && state.popupId.IsValid() && m_ctx->IsPopupOpen(state.popupId);
    opts.active = opts.active || visualOpen;

    auto scope = m_ctx->IdScope(rootId.value);
    const Response btnRes = detail::Toolbar::ToolButton(*m_ctx, opts, keel::CallSite::current());
    if (opts.disabled || m_ctx->IsDisabled()) {
        state.open = false;
    } else if (btnRes.clicked) {
        state.open = !state.open;
        m_ctx->InvalidateAll();
    }
    menuOpts.anchorRect = btnRes.rect;
    ContextMenuResponse res = detail::ContextMenu::Run(*m_ctx, state.open, menuItems, menuOpts, keel::CallSite::current());
    state.popupId = res.id;
    return res;
}

SplitButtonResponse ToolbarScope::SplitButton(
    ToolButtonOptions opts,
    keel::ArrayRef<ContextMenuItem> menuItems,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    if (!m_ctx) return SplitButtonResponse{};
    if (!opts.style.has_value()) {
        opts.style = m_opts.buttonStyle;
    }
    return detail::Toolbar::SplitButton(*m_ctx, opts, menuItems, keel::move(menuOpts), loc);
}

SplitButtonResponse ToolbarScope::SplitToggle(
    bool& active,
    keel::i32& selectedIndex,
    keel::ArrayRef<keel::StringRef> items,
    ToolButtonOptions opts,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    if (!m_ctx) return SplitButtonResponse{};
    keel::SmallArray<ContextMenuItem, 16> menuItems;
    menuItems.reserve(items.size());
    for (keel::usize i = 0; i < items.size(); ++i) {
        ContextMenuItem item{};
        item.text = UiText{items[i]};
        item.hasCheck = true;
        item.checked = (keel::as<keel::i32>(i) == selectedIndex);
        menuItems.push_back(item);
    }
    return SplitToggle(active, selectedIndex, keel::ArrayRef<ContextMenuItem>(menuItems), keel::move(opts), keel::move(menuOpts), loc);
}

SplitButtonResponse ToolbarScope::SplitToggle(
    bool& active,
    keel::i32& selectedIndex,
    keel::ArrayRef<ContextMenuItem> items,
    ToolButtonOptions opts,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    if (!m_ctx) return SplitButtonResponse{};
    ApplyToggleStyle(opts, m_opts.buttonStyle, active);

    keel::SmallArray<ContextMenuItem, 16> menuItems;
    menuItems.reserve(items.size());
    for (keel::usize i = 0; i < items.size(); ++i) {
        ContextMenuItem item = items[i];
        if (!item.isSeparatorOnly) {
            item.hasCheck = true;
            item.checked = (keel::as<keel::i32>(i) == selectedIndex);
        }
        menuItems.push_back(item);
    }

    SplitButtonResponse res = detail::Toolbar::SplitButton(*m_ctx, opts, menuItems, keel::move(menuOpts), loc);
    if (res.clicked) {
        active = !active;
        res.toggled = true;
        res.changed = true;
        m_ctx->InvalidateAll();
    }
    if (res.selectionChanged && res.selectedIndex >= 0 && res.selectedIndex < keel::as<keel::i32>(menuItems.size())) {
        if (selectedIndex != res.selectedIndex) {
            selectedIndex = res.selectedIndex;
        }
        if (!active) {
            active = true;
            res.toggled = true;
        }
        res.changed = true;
        m_ctx->InvalidateAll();
    } else {
        res.selectedIndex = selectedIndex;
    }
    return res;
}

ToolbarScope detail::Toolbar::Open(
    Context& ctx,
    ToolbarOptions opts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    Node* node = ctx.CreateNode(NodeType::Toolbar, id, opts.disabled);
    const UiTheme& theme = node->GetTheme(ctx.GetTheme());
    const keel::f32 density = node->GetDensity();
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = node->disabled;
    const bool isVertical = (opts.orientation == Orientation::Vertical);
    const bool isInline = (opts.style == ToolbarStyle::Inline);
    const SurfaceRole toolbarRole = isInline
        ? SurfaceRole::None
        : ((opts.style == ToolbarStyle::Floating) ? SurfaceRole::Raised : SurfaceRole::DockEdge);
    const bool isFloatingPanel = isInline ||
        (opts.style == ToolbarStyle::Floating) ||
        (opts.style == ToolbarStyle::Surface && theme.shellStyle == ShellStyle::Floating);
    const DockSeam toolbarSeam = isFloatingPanel
        ? DockSeam::None
        : (isVertical ? DockSeam::Right : DockSeam::Bottom);
    const keel::f32 toolbarBorderW = isInline
        ? opts.border.width
        : ((opts.border.width > 0.0f) ? opts.border.width : theme.shell.panelBorderWidth);
    const keel::f32 toolbarFrameInset = theme.Painter().GetSurfaceFrameInset(
        theme,
        toolbarRole,
        toolbarBorderW,
        opts.border.radius.has_value() && (*opts.border.radius > 0.01f),
        toolbarSeam
    );
    const ComponentMetrics& m = theme.GetMetrics(activeSize);

    Response res{};
    res.id = id;
    res.rect = ctx.GetPrevUnclippedBounds(id);
    res.ctx = &ctx;

    node->direction = isVertical
        ? FlexDirection::Column
        : (opts.overflow == ToolbarOverflow::Wrap ? FlexDirection::Wrap : FlexDirection::Row);
    node->align = Alignment::Center;
    const keel::f32 defaultGap = keel::max(4.0f, keel::round(theme.GetGap(activeSize) * 0.5f)) * density;
    const keel::f32 crossPad = 4.0f * density;
    node->gap = opts.gap.has_value() ? theme.ResolveGap(opts.gap, activeSize, density) : defaultGap;
    node->runGap = node->gap;
    node->clipChildren = true;

    Padding toolbarPadding;
    if (opts.padding.has_value()) {
        if (opts.padding->IsToken()) {
            const UiSize t = opts.padding->GetToken();
            if (t.IsNone()) {
                toolbarPadding = Padding{};
            } else {
                const keel::f32 g = keel::max(4.0f, keel::round(theme.GetGap(t) * 0.5f)) * density;
                toolbarPadding = isVertical
                    ? Padding::Symmetric(crossPad, g)
                    : Padding::Symmetric(g, crossPad);
            }
        } else {
            toolbarPadding = theme.ResolvePadding(opts.padding, UiSize::None, density);
        }
    } else if (isInline) {
        toolbarPadding = Padding::All(0.0f);
    } else {
        toolbarPadding = isVertical
            ? Padding::Symmetric(crossPad, defaultGap)
            : Padding::Symmetric(defaultGap, crossPad);
    }
    node->padding = toolbarPadding;

    const keel::f32 barExtent = isInline
        ? (m.defaultHeight + (isVertical ? toolbarPadding.Horizontal() : toolbarPadding.Vertical()) + toolbarFrameInset * 2.0f)
        : (m.defaultHeight + 8.0f + keel::max(0.0f, toolbarFrameInset - 1.0f) * 2.0f);

    if (isVertical) {
        node->widthMode = SizeMode::Fixed;
        node->fixedWidth = barExtent;
        node->heightMode = (opts.style == ToolbarStyle::Floating) ? SizeMode::Fit : SizeMode::Stretch;
    } else if (opts.overflow == ToolbarOverflow::Wrap) {
        node->widthMode = (opts.style == ToolbarStyle::Floating) ? SizeMode::Fit : SizeMode::Stretch;
        node->heightMode = SizeMode::Fit;
        node->minHeight = barExtent;
    } else {
        node->widthMode = (opts.style == ToolbarStyle::Floating) ? SizeMode::Fit : SizeMode::Stretch;
        node->heightMode = SizeMode::Fixed;
        node->fixedHeight = barExtent;
    }

    node->uiSize = activeSize;

    static constexpr PanelHooks kToolbarStaticHooks{
        .contentClip = [](const Node* n, const UiTheme&) -> Rect { return detail::Toolbar::GetContentClipRect(n); },
        .scrollToChild = &detail::Carousel::ScrollToChild,
        .collectBounds = &detail::Carousel::CollectBounds
    };
    static constexpr PanelHooks kToolbarScrollHooks{
        .contentClip = [](const Node* n, const UiTheme&) -> Rect { return detail::Toolbar::GetContentClipRect(n); },
        .update = &detail::Carousel::Update,
        .scrollToChild = &detail::Carousel::ScrollToChild,
        .collectBounds = &detail::Carousel::CollectBounds
    };
    node->panelHooks = &kToolbarStaticHooks;

    if (!isVertical && (opts.overflow == ToolbarOverflow::AutoCompact ||
                        opts.overflow == ToolbarOverflow::Scroll ||
                        (opts.overflow == ToolbarOverflow::Clip && opts.centerMiddle))) {
        auto* cData = ctx.AllocPayload<CarouselData>();
        cData->autoCompact = (opts.overflow == ToolbarOverflow::AutoCompact);
        cData->centerMiddle = opts.centerMiddle;
        cData->clipOverflow = (opts.overflow == ToolbarOverflow::Clip);
        node->SetPayload(cData);
        node->arrangeFn = &detail::Toolbar::Arrange;
        if (opts.overflow == ToolbarOverflow::AutoCompact || opts.overflow == ToolbarOverflow::Scroll) {
            node->panelHooks = &kToolbarScrollHooks;
            node->postRenderFn = &detail::Carousel::RenderArrows;
            detail::Carousel::BeginScrollInteraction(ctx, node, cData, true, effectiveDisabled);
        }
    }

    const auto& pal = theme.palette;
    const Node* surfaceParent = node->parent;
    while (surfaceParent != nullptr &&
           surfaceParent->backgroundColor.a == 0u &&
           (surfaceParent->type == NodeType::Row || surfaceParent->type == NodeType::Column) &&
           surfaceParent->padding.left == 0.0f && surfaceParent->padding.top == 0.0f) {
        surfaceParent = surfaceParent->parent;
    }
    const bool insideRoundedSurface =
        (opts.style == ToolbarStyle::Header) &&
        (surfaceParent != nullptr) &&
        (surfaceParent->cornerRadius > 0.0f) &&
        (surfaceParent->backgroundColor.a > 0u);

    const Color styleBg = isInline
        ? Color::Transparent()
        : ((opts.style == ToolbarStyle::Floating)
            ? pal.surfaceElevated
            : (insideRoundedSurface ? Color::Transparent() : pal.surface));
    if (!opts.background.IsBackgroundEnabled(true)) {
        node->backgroundColor = Color::Transparent();
    } else if (opts.background.HasAny()) {
        node->backgroundColor = theme.ResolveColor(opts.background, false, false, effectiveDisabled, pal.surface);
    } else {
        node->backgroundColor = styleBg;
    }

    node->explicitRadius = (opts.border.radius.has_value() || opts.style != ToolbarStyle::Surface) ? 1 : 0;
    node->borderColor = theme.ResolveColor(opts.border.color, false, false, effectiveDisabled, pal.border);
    ctx.ApplySurfaceGradients(
        node,
        theme,
        opts.background.IsBackgroundEnabled(true) ? opts.background : StateColor{},
        opts.border.color,
        false,
        false,
        effectiveDisabled
    );
    node->SetSurfaceRole(toolbarRole);
    node->SetDockSeam(toolbarSeam);
    node->borderWidth = toolbarBorderW;

    if (opts.border.radius.has_value()) {
        node->cornerRadius = *opts.border.radius;
    } else if (opts.style == ToolbarStyle::Header || isInline) {
        node->cornerRadius = 0.0f;
    } else if (opts.style == ToolbarStyle::Floating) {
        node->cornerRadius = theme.ResolveRadius(keel::kNullOpt, activeSize) + 2.0f;
    } else {
        node->cornerRadius = theme.shell.panelRadius;
    }

    const auto* tbCar = node->As<CarouselData>();
    node->uiSize = activeSize;
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(theme.shellStyle),
        keel::as<keel::u8>(opts.style),
        keel::as<keel::u8>(opts.orientation),
        keel::as<keel::u8>(opts.overflow),
        keel::as<keel::u8>(opts.buttonStyle),
        node->cornerRadius,
        node->borderWidth,
        opts.background,
        opts.border,
        opts.centerMiddle,
        tbCar ? tbCar->leftArrowHovered : false,
        tbCar ? tbCar->leftArrowPressed : false,
        tbCar ? tbCar->rightArrowHovered : false,
        tbCar ? tbCar->rightArrowPressed : false
    );

    ctx.FinishContainer(node);

    return ToolbarScope(&ctx, node, res, opts);
}

Response detail::Toolbar::ToolButton(
    Context& ctx,
    const ToolButtonOptions& opts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const Node* parent = ctx.GetCurrentContainer();
    const UiSize activeSize = opts.size.value_or((parent != nullptr) ? parent->uiSize : UiSize::Md);

    ctx.RegisterFocusable(id, effectiveDisabled);

    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
    } else {
        if (res.clicked) {
            ctx.RequestFocus(id);
        }
        if (ctx.IsFocused(id) && (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter))) {
            res.clicked = true;
        }
    }

    if (res.hovered) {
        bool wasCompacted = false;
        if (opts.tooltip.empty() && !opts.text.empty() && !opts.square && opts.collapsible &&
            (!opts.compactText.empty() || opts.icon.IsValid() || opts.compactIcon.IsValid()) &&
            res.rect.w > 0.0f) {
            ButtonOptions fullBtn{};
            fullBtn.text = opts.text;
            fullBtn.icon = opts.icon;
            fullBtn.trailingIcon = opts.trailingIcon;
            fullBtn.iconPlacement = opts.iconPlacement;
            fullBtn.badge = opts.badge;
            const keel::f32 fullW = detail::Button::Measure(fullBtn, activeSize, ctx.GetCanvas(), ctx.GetTheme()).x;
            wasCompacted = (res.rect.w + 0.5f < fullW);
        }
        const UiText effTooltip = !opts.tooltip.empty()
            ? opts.tooltip
            : (((opts.square && opts.icon.IsValid()) || wasCompacted) && !opts.text.empty() ? opts.text : UiText{});
        if (!effTooltip.empty()) {
            ctx.SetTooltip(effTooltip, res.rect);
        }
    }

    Node* node = ctx.CreateNode(NodeType::Button, id);

    auto* payload = ctx.AllocPayload<ToolButtonPayload>();
    payload->origText = ctx.AllocText(opts.text);
    payload->compactText = ctx.AllocText(opts.compactText);
    payload->origIcon = ctx.AllocIcon(opts.icon);
    payload->compactIcon = ctx.AllocIcon(opts.compactIcon);
    payload->origSquare = opts.square;
    payload->collapsible = opts.collapsible;
    payload->btn.text = opts.square ? UiText{} : payload->origText;
    payload->btn.tooltip = ctx.AllocText(opts.tooltip);
    node->text = payload->btn.text.text;
    payload->btn.icon = payload->origIcon;
    payload->btn.trailingIcon = ctx.AllocIcon(opts.trailingIcon);
    const ButtonStyle resolvedStyle = opts.style.value_or(ButtonStyle::Ghost);
    payload->btn.style = resolvedStyle;
    payload->btn.variant = opts.variant;
    payload->btn.background = opts.background;
    payload->btn.border = opts.border;
    payload->btn.iconPlacement = opts.iconPlacement;
    payload->btn.align = opts.align;
    payload->btn.width = opts.width;
    payload->btn.minWidth = opts.minWidth;
    payload->btn.disabled = effectiveDisabled;
    payload->btn.active = opts.active;
    payload->btn.square = opts.square;
    payload->btn.iconColor = opts.iconColor;
    payload->badge = ctx.AllocText(opts.badge);
    payload->badgeVariant = (opts.variant == UiVariant::Default) ? UiVariant::Primary : opts.variant;

    node->SetPayload(payload);
    node->panelHooks = &kToolButtonHooks;
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(resolvedStyle),
        keel::as<keel::u8>(opts.variant),
        opts.background,
        opts.border,
        opts.iconPlacement,
        opts.active,
        opts.square,
        opts.collapsible,
        opts.iconColor.value_or(Color::Transparent()),
        opts.width,
        opts.minWidth.value_or(0.0f),
        activeSize,
        keel::as<keel::u8>(payload->origIcon.GetType()),
        keel::as<keel::u8>(payload->origIcon.GetId()),
        payload->origIcon.GetPath(),
        keel::as<keel::u8>(payload->compactIcon.GetType()),
        keel::as<keel::u8>(payload->compactIcon.GetId()),
        payload->compactIcon.GetPath(),
        payload->origText,
        payload->compactText,
        payload->badge
    );
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        auto* p = const_cast<ToolButtonPayload*>(n->As<ToolButtonPayload>());
        MeasureToolButtonTiers(n, p, availableWidth, canvas, theme);
        Vec2 sz = detail::Button::Measure(p ? p->btn : ButtonOptions{}, n->uiSize, canvas, theme, availableWidth);
        if (p) {
            sz.x = p->expandedWidth;
        }
        return sz;
    };
    node->renderFn = &RenderToolButtonNode;
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = ctx.IsFocusVisible(id);
    node->widthMode = opts.width.ResolveMode(SizeMode::Fit);
    node->fixedWidth = opts.width.IsFixed() ? opts.width.Dp() : 0.0f;
    if (opts.minWidth.has_value() && *opts.minWidth > 0.0f) {
        node->minWidth = *opts.minWidth;
    }
    node->heightMode = SizeMode::Fit;
    node->flexGrow = Control::ResolveFlexGrow(node->parent, opts.width, AxisSize::Fit(), 1.0f);

    ctx.AdaptChildToContainer(node);

    return res;
}

SplitButtonResponse detail::Toolbar::SplitButton(
    Context& ctx,
    const ToolButtonOptions& opts,
    keel::ArrayRef<ContextMenuItem> menuItems,
    ContextMenuOptions menuOpts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const Node* parent = ctx.GetCurrentContainer();
    const UiSize activeSize = opts.size.value_or((parent != nullptr) ? parent->uiSize : UiSize::Md);
    const keel::f32 chevW = 20.0f;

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

    ctx.RegisterFocusable(id, effectiveDisabled);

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

    Node* node = ctx.CreateNode(NodeType::Button, id);

    auto* payload = ctx.AllocPayload<ToolButtonPayload>();
    payload->origText = ctx.AllocText(opts.text);
    payload->compactText = ctx.AllocText(opts.compactText);
    payload->origIcon = ctx.AllocIcon(opts.icon);
    payload->compactIcon = ctx.AllocIcon(opts.compactIcon);
    payload->origSquare = opts.square;
    payload->collapsible = opts.collapsible;
    payload->btn.text = opts.square ? UiText{} : payload->origText;
    payload->btn.tooltip = ctx.AllocText(opts.tooltip);
    node->text = payload->btn.text.text;
    payload->btn.icon = payload->origIcon;
    payload->btn.trailingIcon = ctx.AllocIcon(opts.trailingIcon);
    const ButtonStyle resolvedStyle = opts.style.value_or(ButtonStyle::Ghost);
    payload->btn.style = resolvedStyle;
    payload->btn.variant = opts.variant;
    payload->btn.background = opts.background;
    payload->btn.border = opts.border;
    payload->btn.iconPlacement = opts.iconPlacement;
    payload->btn.align = opts.align;
    payload->btn.width = opts.width;
    payload->btn.minWidth = opts.minWidth;
    payload->btn.disabled = effectiveDisabled;
    payload->btn.active = opts.active;
    payload->btn.square = opts.square;
    payload->btn.iconColor = opts.iconColor;
    payload->badge = ctx.AllocText(opts.badge);
    payload->badgeVariant = (opts.variant == UiVariant::Default) ? UiVariant::Primary : opts.variant;
    payload->isSplit = true;
    payload->splitChevronWidth = chevW;
    payload->chevronHovered = !effectiveDisabled && inChevron;

    struct SplitDropdownState {
        bool open{false};
    };
    auto& dropState = ctx.GetOrCreateState<SplitDropdownState>(id);
    if (!effectiveDisabled && inChevron && ctx.IsMouseClicked()) {
        dropState.open = !dropState.open;
        ctx.ConsumeMouseClick();
        ctx.InvalidateAll();
    }

    menuOpts.disabled = effectiveDisabled;
    menuOpts.size = activeSize;
    menuOpts.anchorRect = chevRect;
    if (!menuOpts.minWidth.has_value()) {
        menuOpts.minWidth = keel::max(160.0f, prevRect.w);
    }
    if (!menuOpts.anchorPos.has_value() && prevRect.w > 0.0f && prevRect.h > 0.0f) {
        menuOpts.anchorPos = Vec2{prevRect.x, prevRect.Bottom() + 4.0f};
    }
    const ContextMenuResponse menuRes = detail::ContextMenu::Run(ctx, dropState.open, menuItems, menuOpts, loc);
    if ((baseRes.hovered || payload->chevronHovered) && !menuRes.isOpen) {
        bool wasCompacted = false;
        if (opts.tooltip.empty() && !opts.text.empty() && !opts.square && opts.collapsible &&
            (!opts.compactText.empty() || opts.icon.IsValid() || opts.compactIcon.IsValid()) &&
            prevRect.w > 0.0f) {
            ButtonOptions fullBtn{};
            fullBtn.text = opts.text;
            fullBtn.icon = opts.icon;
            fullBtn.trailingIcon = opts.trailingIcon;
            fullBtn.iconPlacement = opts.iconPlacement;
            fullBtn.badge = opts.badge;
            const keel::f32 fullW = detail::Button::Measure(fullBtn, activeSize, ctx.GetCanvas(), ctx.GetTheme()).x + chevW;
            wasCompacted = (prevRect.w + 0.5f < fullW);
        }
        const UiText effTooltip = !opts.tooltip.empty()
            ? opts.tooltip
            : (((opts.square && opts.icon.IsValid()) || wasCompacted) && !opts.text.empty() ? opts.text : UiText{});
        if (!effTooltip.empty()) {
            ctx.SetTooltip(effTooltip, prevRect);
        }
    }
    payload->chevronOpen = menuRes.isOpen;
    payload->chevronPressed = !effectiveDisabled && inChevron && (ctx.IsMouseClicked() || menuRes.isOpen);

    node->SetPayload(payload);
    node->panelHooks = &kToolButtonHooks;
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(resolvedStyle),
        keel::as<keel::u8>(opts.variant),
        opts.background,
        opts.border,
        opts.iconPlacement,
        opts.active,
        opts.square,
        opts.collapsible,
        opts.iconColor.value_or(Color::Transparent()),
        opts.width,
        opts.minWidth.value_or(0.0f),
        activeSize,
        keel::as<keel::u8>(payload->origIcon.GetType()),
        keel::as<keel::u8>(payload->origIcon.GetId()),
        payload->origIcon.GetPath(),
        keel::as<keel::u8>(payload->compactIcon.GetType()),
        keel::as<keel::u8>(payload->compactIcon.GetId()),
        payload->compactIcon.GetPath(),
        payload->origText,
        payload->compactText,
        payload->badge,
        payload->isSplit,
        payload->chevronHovered,
        payload->chevronPressed,
        payload->chevronOpen
    );
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        auto* p = const_cast<ToolButtonPayload*>(n->As<ToolButtonPayload>());
        MeasureToolButtonTiers(n, p, availableWidth, canvas, theme);
        Vec2 sz = detail::Button::Measure(p ? p->btn : ButtonOptions{}, n->uiSize, canvas, theme, availableWidth);
        if (p) {
            sz.x = p->expandedWidth;
        }
        return sz;
    };
    node->renderFn = &RenderToolButtonNode;
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = baseRes.hovered;
    node->pressed = baseRes.pressed;
    node->focused = ctx.IsFocusVisible(id);
    if (opts.width.IsFixed()) {
        node->widthMode = SizeMode::Fixed;
        node->fixedWidth = opts.width.Dp() + chevW;
    } else {
        node->widthMode = opts.width.ResolveMode(SizeMode::Fit);
        node->fixedWidth = 0.0f;
    }
    if (opts.minWidth.has_value() && *opts.minWidth > 0.0f) {
        node->minWidth = *opts.minWidth + chevW;
    }
    node->heightMode = SizeMode::Fit;
    node->flexGrow = Control::ResolveFlexGrow(node->parent, opts.width, AxisSize::Fit(), 1.0f);

    ctx.AdaptChildToContainer(node);

    SplitButtonResponse res{};
    static_cast<Response&>(res) = baseRes;
    res.toggled = baseRes.clicked;
    res.selectedIndex = menuRes.clickedIndex;
    res.selectionChanged = (menuRes.clickedIndex >= 0);
    res.changed = res.toggled || res.selectionChanged;
    res.isOpen = menuRes.isOpen;
    return res;
}

void detail::Toolbar::RenderSeparator(
    ICanvas& canvas,
    Rect bounds,
    Color color,
    const UiTheme& theme,
    Orientation orientation
) {
    detail::Separator::Render(
        canvas,
        bounds,
        color,
        theme,
        orientation,
        orientation == Orientation::Vertical ? 0.18f : 0.20f
    );
}

void detail::Toolbar::Arrange(
    Node* node,
    const Rect& availableRect,
    const UiTheme& theme
) {
    if (!node) return;

    keel::f32 w = availableRect.w;
    keel::f32 h = (node->heightMode == SizeMode::Fixed) ? node->fixedHeight : availableRect.h;
    if (node->parent == nullptr && !node->isSpacer && node->widthMode == SizeMode::Fit) {
        w = node->intrinsicSize.x;
    }

    node->computedRect = Rect(availableRect.x, availableRect.y, w, h);
    if (node->childCount == 0) return;

    const keel::f32 frameInset = GetNodeFrameInset(node, theme);
    const Padding effPad{
        node->padding.left + frameInset,
        node->padding.top + frameInset,
        node->padding.right + frameInset,
        node->padding.bottom + frameInset
    };

    auto arrangeFittingRow = [&](keel::f32 contentTotalW) {
        keel::f32 boxW = w;
        keel::f32 boxX = availableRect.x;
        if (node->widthMode == SizeMode::Fit) {
            boxW = keel::min(w, contentTotalW + effPad.Horizontal());
            if (node->parent != nullptr) {
                const bool centerInCol = (node->parent->direction == FlexDirection::Column && node->parent->align == Alignment::Center);
                const bool centerInRow = (node->parent->direction == FlexDirection::Row && node->parent->justify == Justify::Center);
                const bool endInCol = (node->parent->direction == FlexDirection::Column && node->parent->align == Alignment::End);
                const bool endInRow = (node->parent->direction == FlexDirection::Row && node->parent->justify == Justify::End);
                if (centerInCol || centerInRow) {
                    boxX = availableRect.x + (availableRect.w - boxW) * 0.5f;
                } else if (endInCol || endInRow) {
                    boxX = availableRect.Right() - boxW;
                }
            }
        }
        node->computedRect.x = boxX;
        node->computedRect.w = boxW;
        const keel::f32 sX = boxX + effPad.left;
        const keel::f32 sY = node->computedRect.y + effPad.top;
        const keel::f32 fW = keel::max(0.0f, boxW - effPad.Horizontal());
        const keel::f32 fH = keel::max(0.0f, node->computedRect.h - effPad.Vertical());

        if (auto* cData = node->As<CarouselData>()) {
            cData->showLeftArrow = false;
            cData->showRightArrow = false;
            cData->leftArrowRect = Rect(0.0f, 0.0f, 0.0f, 0.0f);
            cData->rightArrowRect = Rect(0.0f, 0.0f, 0.0f, 0.0f);
            cData->viewportRect = Rect(sX, sY, fW, fH);
            cData->targetOffsetX = 0.0f;
            cData->animatingX = false;
            cData->stepDirection = 0;
        }
        if (node->scroll) {
            node->scroll->offset.x = 0.0f;
        }

        keel::f32 nonFlexSum = 0.0f;
        keel::f32 totalFlexGrow = 0.0f;
        keel::u32 nonSpacerFlowCount = 0;
        keel::u32 spacerCount = 0;
        bool hasNonSpacerStretch = false;
        keel::f32 zoneWidthSum[3] = {0.0f, 0.0f, 0.0f};
        keel::u32 zoneItemCount[3] = {0u, 0u, 0u};
        for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
            if (child->IsOutOfFlow() || child->IsCollapsedOut()) continue;
            if (child->isSpacer) {
                totalFlexGrow += keel::max(0.01f, child->flexGrow);
                ++spacerCount;
            } else {
                ++nonSpacerFlowCount;
                if (child->widthMode == SizeMode::Stretch) {
                    totalFlexGrow += keel::max(0.01f, child->flexGrow);
                    hasNonSpacerStretch = true;
                } else {
                    const keel::f32 cw = (child->widthMode == SizeMode::Fixed) ? child->fixedWidth : child->intrinsicSize.x;
                    nonFlexSum += cw;
                    if (spacerCount < 3u) {
                        zoneWidthSum[spacerCount] += cw;
                        ++zoneItemCount[spacerCount];
                    }
                }
            }
        }

        const keel::f32 totalGap = (nonSpacerFlowCount > 1u)
            ? keel::as<keel::f32>(nonSpacerFlowCount - 1u) * node->gap
            : 0.0f;
        const keel::f32 freeSpace = keel::max(0.0f, fW - totalGap - nonFlexSum);
        if (node->scroll) {
            node->scroll->contentSize = {nonFlexSum + totalGap, fH};
        }

        const auto* cDataRef = node->As<CarouselData>();
        const bool balanceCenter = (cDataRef != nullptr) && cDataRef->centerMiddle &&
                                   (spacerCount == 2u) && !hasNonSpacerStretch;
        keel::f32 centeredSpacers[2] = {0.0f, 0.0f};
        if (balanceCenter) {
            const keel::f32 leadVisualW = (zoneItemCount[0] > 0u)
                ? (zoneWidthSum[0] + keel::as<keel::f32>(zoneItemCount[0] - 1u) * node->gap)
                : 0.0f;
            const keel::f32 midVisualW = (zoneItemCount[1] > 0u)
                ? (zoneWidthSum[1] + keel::as<keel::f32>(zoneItemCount[1] - 1u) * node->gap)
                : 0.0f;
            const keel::f32 leadMidGap = (zoneItemCount[0] > 0u && zoneItemCount[1] > 0u) ? node->gap : 0.0f;
            const keel::f32 idealSp1 = (fW - midVisualW) * 0.5f - leadVisualW - leadMidGap;
            centeredSpacers[0] = keel::clamp(idealSp1, 0.0f, freeSpace);
            centeredSpacers[1] = freeSpace - centeredSpacers[0];
        }

        keel::f32 curX = sX;
        keel::u32 seenSpacers = 0u;
        bool prevHadNonSpacer = false;
        for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
            if (child->IsOutOfFlow()) continue;
            if (child->IsCollapsedOut()) {
                child->computedRect = Rect(curX, sY, 0.0f, 0.0f);
                continue;
            }
            const keel::f32 childH = (child->heightMode == SizeMode::Fixed) ? child->fixedHeight :
                                 (child->heightMode == SizeMode::Stretch ? fH : child->intrinsicSize.y);
            keel::f32 childY = sY;
            if (node->align == Alignment::Center) {
                childY += (fH - childH) * 0.5f;
            } else if (node->align == Alignment::End) {
                childY += (fH - childH);
            }
            if (child->isSpacer) {
                const keel::f32 spW = (balanceCenter && seenSpacers < 2u)
                    ? centeredSpacers[seenSpacers++]
                    : ((totalFlexGrow > 0.0f)
                        ? (freeSpace * (keel::max(0.01f, child->flexGrow) / totalFlexGrow))
                        : 0.0f);
                child->computedRect = Rect(curX, childY, spW, childH);
                Solver::Arrange(child, child->computedRect, theme);
                curX += spW;
                continue;
            }
            if (prevHadNonSpacer) {
                curX += node->gap;
            }
            prevHadNonSpacer = true;

            keel::f32 childW = 0.0f;
            if (child->widthMode == SizeMode::Stretch) {
                childW = (totalFlexGrow > 0.0f)
                    ? (freeSpace * (keel::max(0.01f, child->flexGrow) / totalFlexGrow))
                    : 0.0f;
            } else if (child->widthMode == SizeMode::Fixed) {
                childW = child->fixedWidth;
            } else {
                childW = child->intrinsicSize.x;
            }
            child->computedRect = Rect(curX, childY, childW, childH);
            Solver::Arrange(child, child->computedRect, theme);
            curX += childW;
        }
    };

    const keel::f32 availContentW = keel::max(0.0f, w - effPad.Horizontal());
    auto applyTierAndSumWidth = [&](detail::CompactTier tier) -> keel::f32 {
        keel::f32 totalW = 0.0f;
        keel::u32 nonSpacerCount = 0u;
        for (Node* child = node->firstChild; child != nullptr; child = child->nextSibling) {
            if (child->IsOutOfFlow()) continue;
            if (child->panelHooks && child->panelHooks->applyCompactTier) {
                child->panelHooks->applyCompactTier(child, tier, theme);
            } else {
                child->collapsedHidden = 0u;
            }
            if (child->IsCollapsedOut() || child->isSpacer) continue;
            ++nonSpacerCount;
            const keel::f32 cw = (child->widthMode == SizeMode::Fixed) ? child->fixedWidth : child->intrinsicSize.x;
            totalW += cw;
        }
        if (nonSpacerCount > 1u) {
            totalW += keel::as<keel::f32>(nonSpacerCount - 1u) * node->gap;
        }
        return totalW;
    };

    const keel::f32 expandedTotalW = applyTierAndSumWidth(detail::CompactTier::Expanded);
    auto* cData = node->As<CarouselData>();
    if (expandedTotalW <= availContentW + 0.5f || (cData && cData->clipOverflow)) {
        arrangeFittingRow(expandedTotalW);
        return;
    }

    if (cData && cData->autoCompact) {
        const keel::f32 tier1TotalW = applyTierAndSumWidth(detail::CompactTier::CompactLabels);
        if (tier1TotalW <= availContentW + 0.5f) {
            arrangeFittingRow(tier1TotalW);
            return;
        }

        const keel::f32 tier2TotalW = applyTierAndSumWidth(detail::CompactTier::IconOnly);
        if (tier2TotalW <= availContentW + 0.5f) {
            arrangeFittingRow(tier2TotalW);
            return;
        }
    }

    detail::Carousel::Arrange(node, availableRect, theme);
}

Rect detail::Toolbar::GetContentClipRect(const Node* node) noexcept {
    if (!node) return Rect{};
    if (const auto* cData = node->As<CarouselData>()) {
        if (cData->viewportRect.w > 0.0f || cData->viewportRect.h > 0.0f) {
            return Rect(
                cData->viewportRect.x,
                node->computedRect.y,
                cData->viewportRect.w,
                node->computedRect.h
            );
        }
    }
    return Rect(
        node->computedRect.x + node->padding.left,
        node->computedRect.y,
        keel::max(0.0f, node->computedRect.w - node->padding.Horizontal()),
        node->computedRect.h
    );
}

} // namespace guikit
