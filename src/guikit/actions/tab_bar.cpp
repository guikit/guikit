#include "guikit/actions/tab_bar.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/context.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/surfaces/carousel.hpp"

namespace guikit {

namespace detail {
struct TabItemData {
    TabItem item{};
    TabBarOptions barOpts{};
    bool closeHovered{false};
};
} // namespace detail
using detail::TabItemData;
using detail::CarouselData;

namespace {

Rect ComputeTabCloseButtonRect(Rect bounds, const ComponentMetrics& m) noexcept {
    const keel::f32 btnSz = keel::max(12.0f, m.iconSize);
    const keel::f32 padX = keel::min(m.paddingX, bounds.w * 0.12f);
    const keel::f32 bx = bounds.Right() - keel::max(4.0f, padX * 0.65f) - btnSz;
    const keel::f32 by = bounds.y + (bounds.h - btnSz) * 0.5f;
    return Rect(bx, by, btnSz, btnSz);
}

struct TabBarResolvedChrome {
    Color resolvedBg{};
    Color resolvedBorderCol{};
    keel::f32 effectiveBorderWidth{0.0f};
    keel::f32 resolvedRadius{0.0f};
    Padding resolvedPadding{};
    keel::f32 activeTabGap{0.0f};
    keel::f32 fixedHeight{0.0f};
    bool hasBaselineSeparator{false};
};

TabBarResolvedChrome ResolveTabBarChrome(
    const UiTheme& theme,
    const TabBarOptions& opts,
    UiSize activeSize,
    keel::f32 barDensity,
    bool activeDisabled
) noexcept {
    TabBarResolvedChrome out{};
    const ComponentMetrics& m = theme.GetMetrics(activeSize);
    const keel::f32 fallbackTabGap = (opts.style == TabBarStyle::Card || opts.style == TabBarStyle::Folder)
        ? 2.0f
        : ((theme.SizeFactor(activeSize) < 0.90f) ? theme.GetGap(UiSize::Xs) : theme.GetGap(UiSize::Sm));
    const keel::f32 defaultTabGap = theme.Painter().GetTabGap(theme, fallbackTabGap);
    out.activeTabGap = (opts.gap.has_value() ? *opts.gap : defaultTabGap) * barDensity;

    out.resolvedBg = opts.background.IsBackgroundEnabled(false)
        ? (opts.background.IsSurface()
            ? theme.palette.surfaceElevated.ScaleAlpha(opts.background.alphaScale)
            : theme.ResolveColor(opts.background, false, false, activeDisabled, theme.palette.surfaceElevated))
        : Color::Transparent();
    out.resolvedBorderCol = (opts.border.width > 0.0f || opts.border.color.HasAny())
        ? theme.ResolveColor(opts.border.color, false, false, activeDisabled, theme.palette.borderSubtle)
        : Color::Transparent();
    const bool hasCustomBgOrBorder = (out.resolvedBg.a > 0 || out.resolvedBorderCol.a > 0 || opts.border.width > 0.0f);

    if (opts.padding.has_value()) {
        out.resolvedPadding = theme.ResolvePadding(opts.padding, UiSize::Md, barDensity);
    } else if (opts.style == TabBarStyle::Pill && hasCustomBgOrBorder) {
        const keel::f32 defaultPad = ((theme.SizeFactor(activeSize) < 0.90f) ? 2.0f : 3.0f) * barDensity;
        out.resolvedPadding = Padding{defaultPad, defaultPad, defaultPad, defaultPad};
    }

    if (opts.border.radius.has_value()) {
        out.resolvedRadius = *opts.border.radius;
    } else if (opts.style == TabBarStyle::Pill && hasCustomBgOrBorder) {
        out.resolvedRadius = m.cornerRadius + 2.0f;
    }

    out.effectiveBorderWidth = (opts.border.width > 0.0f)
        ? opts.border.width
        : (out.resolvedBorderCol.a > 0 ? 1.0f : 0.0f);
    out.fixedHeight = m.defaultHeight + out.resolvedPadding.Vertical();
    out.hasBaselineSeparator = opts.showSeparator &&
        (opts.style == TabBarStyle::Underline || opts.style == TabBarStyle::Card || opts.style == TabBarStyle::Folder);
    return out;
}

TabBarResponse RunTabBarImpl(
    Context& ctx,
    keel::i32& activeIndex,
    keel::ArrayRef<TabItem> tabs,
    const TabBarOptions& opts,
    bool drawBaseline,
    bool stretchInScope,
    keel::SourceLocation loc
) {
    TabBarResponse res;
    if (tabs.empty()) return res;

    const UiSize activeSize = opts.size;
    const bool activeDisabled = opts.disabled || ctx.IsDisabled();

    keel::Optional<ContainerScope> carouselScope;
    Node* barNode = nullptr;

    if (!opts.wrap && opts.scrollable && !opts.fullWidth) {
        CarouselOptions cOpts{};
        cOpts.size = activeSize;
        cOpts.disabled = activeDisabled;

        keel::discard(carouselScope.emplace(guikit::Carousel(ctx, cOpts, loc)));
        barNode = carouselScope->GetNode();
    } else {
        const Id barId = ctx.MakeChildId(loc);
        barNode = ctx.CreateNode(opts.wrap ? NodeType::Wrap : NodeType::Row, barId);
        barNode->direction = opts.wrap ? FlexDirection::Wrap : FlexDirection::Row;
        barNode->align = Alignment::Center;
        barNode->equalWidths = (opts.wrap && opts.fullWidth);
        barNode->uiSize = activeSize;
        barNode->disabled = activeDisabled;
        barNode->widthMode = (opts.wrap || opts.fullWidth || stretchInScope) ? SizeMode::Stretch : SizeMode::Fit;
        if (stretchInScope) {
            barNode->flexGrow = 1.0f;
        }

        ctx.PushContainer(barNode);
    }

    const UiTheme& theme = barNode->GetTheme(ctx.GetTheme());
    const ComponentMetrics& m = theme.GetMetrics(activeSize);
    const keel::f32 barDensity = barNode->GetDensity();
    const TabBarResolvedChrome chrome = ResolveTabBarChrome(theme, opts, activeSize, barDensity, activeDisabled);

    barNode->gap = chrome.activeTabGap;
    if (opts.wrap) {
        barNode->runGap = opts.runGap.has_value()
            ? keel::max(0.0f, *opts.runGap * barDensity)
            : chrome.activeTabGap;
    }
    barNode->padding = chrome.resolvedPadding;
    barNode->heightMode = opts.wrap ? SizeMode::Fit : (stretchInScope ? SizeMode::Stretch : SizeMode::Fixed);
    barNode->fixedHeight = (opts.wrap || stretchInScope) ? 0.0f : chrome.fixedHeight;
    barNode->backgroundColor = chrome.resolvedBg;
    barNode->borderColor = chrome.resolvedBorderCol;
    barNode->borderWidth = chrome.effectiveBorderWidth;
    barNode->explicitBorder = opts.border.HasExplicitStroke() ? 1 : 0;
    barNode->explicitRadius = opts.border.radius.has_value() ? 1 : 0;
    barNode->cornerRadius = chrome.resolvedRadius;
    if (chrome.resolvedRadius > 0.0f) {
        barNode->clipChildren = true;
    }
    barNode->visualHash = keel::hash_args(
        opts.style,
        opts.showSeparator,
        opts.wrap,
        opts.runGap.value_or(-1.0f),
        drawBaseline,
        chrome.resolvedBg.ToUint32(),
        chrome.resolvedBorderCol.ToUint32(),
        chrome.effectiveBorderWidth,
        chrome.resolvedRadius,
        chrome.resolvedPadding.top,
        chrome.resolvedPadding.left
    );
    if (drawBaseline && chrome.hasBaselineSeparator) {
        barNode->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
            th.Painter().DrawTabBarBaseline(canvas, th, n->computedRect);
        };
    }

    // Auto-scroll to active tab when activeIndex changes or on initial display
    keel::i32& lastActive = ctx.GetOrCreatePersistentState<keel::i32>(barNode->id, -1);
    if (lastActive != activeIndex) {
        lastActive = activeIndex;
        if (barNode->type == NodeType::Carousel) {
            if (auto* cData = barNode->As<CarouselData>()) {
                cData->scrollToActiveTab = true;
            }
        }
    }

    for (keel::usize i = 0; i < tabs.size(); ++i) {
        const TabItem& item = tabs[i];
        const Id tabId = MakeId(keel::as<keel::u32>(i), loc, barNode->id);
        const bool effectiveDisabled = activeDisabled || item.disabled;

        ctx.RegisterFocusable(tabId, effectiveDisabled);

        Response tabRes = ctx.Interact(tabId);
        bool closeHovered = false;
        bool closeClicked = false;
        if (effectiveDisabled) {
            tabRes.clicked = false;
            tabRes.hovered = false;
            tabRes.pressed = false;
        } else {
            if (item.closable && tabRes.rect.w > 0.0f && (tabRes.hovered || tabRes.clicked || tabRes.pressed)) {
                const Rect closeRect = ComputeTabCloseButtonRect(tabRes.rect, m);
                if (closeRect.Contains(ctx.GetMousePos())) {
                    closeHovered = true;
                    if (tabRes.clicked) {
                        closeClicked = true;
                        tabRes.clicked = false;
                    }
                }
            }
            if (tabRes.clicked) {
                ctx.RequestFocus(tabId);
            }
            if (ctx.IsFocused(tabId) && (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter))) {
                tabRes.clicked = true;
            }
        }

        if (closeClicked) {
            res.closedIndex = i;
            ctx.RequestRepaint(2);
        }

        if (tabRes.hovered && !closeHovered && !item.tooltip.empty()) {
            ctx.SetTooltip(item.tooltip, tabRes.rect);
        }

        if (tabRes.clicked && !effectiveDisabled && activeIndex != keel::as<keel::i32>(i)) {
            activeIndex = keel::as<keel::i32>(i);
            res.changed = true;
            res.clicked = true;
            ctx.GetOrCreatePersistentState<keel::i32>(barNode->id) = activeIndex;
            if (barNode->type == NodeType::Carousel) {
                if (auto* cData = barNode->As<CarouselData>()) {
                    cData->scrollToActiveTab = true;
                }
            }
            ctx.RequestRepaint(3);
        }

        Node* tabNode = ctx.CreateNode(NodeType::TabItem, tabId);
        auto* tData = ctx.AllocPayload<TabItemData>();
        tData->item = item;
        tData->item.text = ctx.AllocText(item.text);
        tData->item.badge = ctx.AllocText(item.badge);
        tData->item.tooltip = ctx.AllocText(item.tooltip);
        tData->item.icon = ctx.AllocIcon(item.icon);
        tData->barOpts = opts;
        tData->closeHovered = closeHovered;
        tabNode->text = tData->item.text.text;
        tabNode->SetPayload(tData);
        tabNode->visualHash = keel::hash_args(
            opts.style,
            opts.showSeparator,
            opts.variant,
            opts.color,
            opts.border.radius.value_or(-1.0f),
            item.variant,
            item.closable,
            closeHovered,
            tData->item.badge,
            tData->item.text,
            keel::as<keel::u8>(tData->item.icon.GetType()),
            keel::as<keel::u8>(tData->item.icon.GetId()),
            tData->item.icon.GetPath()
        );
        tabNode->widthIndependentHeight = 1u;
        tabNode->measureFn = [](const Node* n, keel::f32 /*availableWidth*/, ICanvas* canvas, const UiTheme& th) noexcept -> Vec2 {
            const auto* d = n->As<TabItemData>();
            return detail::TabBar::MeasureTab(
                d ? d->item : TabItem{},
                d ? d->barOpts : TabBarOptions{},
                n->uiSize,
                canvas,
                th
            );
        };
        tabNode->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
            const auto* d = n->As<TabItemData>();
            detail::TabBar::RenderTab(
                canvas,
                n->computedRect,
                d ? d->item : TabItem{},
                d ? d->barOpts : TabBarOptions{},
                n->uiSize,
                n->active,
                n->hovered,
                n->pressed,
                n->disabled,
                th,
                n->focused,
                d ? d->closeHovered : false
            );
        };
        tabNode->active = (activeIndex == keel::as<keel::i32>(i));
        tabNode->uiSize = activeSize;
        tabNode->disabled = effectiveDisabled;
        tabNode->hovered = tabRes.hovered;
        tabNode->pressed = tabRes.pressed;
        tabNode->focused = ctx.IsFocusVisible(tabId);
        tabNode->widthMode = opts.fullWidth ? SizeMode::Stretch : SizeMode::Fit;
        tabNode->heightMode = opts.wrap ? SizeMode::Fit : SizeMode::Stretch;
    }

    if (!carouselScope) {
        ctx.PopContainer(barNode);
        ctx.AdaptChildToContainer(barNode);
    }

    res.rect = ctx.GetPrevFrameBounds(barNode->id);
    return res;
}

} // namespace

TabBarScope detail::TabBar::Open(
    Context& ctx,
    const TabBarOptions& opts,
    keel::SourceLocation loc
) {
    const Id barId = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    Node* barNode = ctx.CreateNode(NodeType::Row, barId, opts.disabled);
    const UiTheme& theme = barNode->GetTheme(ctx.GetTheme());
    const bool activeDisabled = barNode->disabled;
    const keel::f32 barDensity = barNode->GetDensity();
    const TabBarResolvedChrome chrome = ResolveTabBarChrome(theme, opts, activeSize, barDensity, activeDisabled);

    Response res{};
    res.id = barId;
    res.rect = ctx.GetPrevUnclippedBounds(barId);
    res.ctx = &ctx;

    barNode->direction = FlexDirection::Row;
    barNode->align = Alignment::Center;
    barNode->gap = keel::max(4.0f, theme.GetGap(UiSize::Xs)) * barDensity;
    barNode->padding = chrome.resolvedPadding;
    barNode->widthMode = SizeMode::Stretch;
    barNode->heightMode = opts.wrap ? SizeMode::Fit : SizeMode::Fixed;
    barNode->fixedHeight = opts.wrap ? 0.0f : chrome.fixedHeight;
    barNode->uiSize = activeSize;
    barNode->backgroundColor = chrome.resolvedBg;
    barNode->borderColor = chrome.resolvedBorderCol;
    barNode->borderWidth = chrome.effectiveBorderWidth;
    barNode->explicitBorder = opts.border.HasExplicitStroke() ? 1 : 0;
    barNode->explicitRadius = opts.border.radius.has_value() ? 1 : 0;
    barNode->cornerRadius = chrome.resolvedRadius;
    if (chrome.resolvedRadius > 0.0f) {
        barNode->clipChildren = true;
    }
    barNode->visualHash = keel::hash_args(
        opts.style,
        opts.showSeparator,
        opts.wrap,
        opts.runGap.value_or(-1.0f),
        chrome.resolvedBg.ToUint32(),
        chrome.resolvedBorderCol.ToUint32(),
        chrome.effectiveBorderWidth,
        chrome.resolvedRadius,
        chrome.resolvedPadding.top,
        chrome.resolvedPadding.left,
        chrome.resolvedPadding.right,
        chrome.resolvedPadding.bottom
    );
    if (chrome.hasBaselineSeparator) {
        barNode->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
            th.Painter().DrawTabBarBaseline(canvas, th, n->computedRect);
        };
    }

    ctx.FinishContainer(barNode);
    TabBarScope scope(&ctx, barNode, res, opts);
    scope.m_activeTabIdx = ctx.GetOrCreatePersistentState<keel::i32>(barId);
    return scope;
}

void TabBarScope::PopHeaderScope() noexcept {
    if (m_ctx && m_headerNode) {
        m_ctx->PopContainer(m_headerNode);
        m_headerNode = nullptr;
    }
}

Response TabBarScope::Action(
    TabBarActionOptions opts,
    keel::SourceLocation loc
) {
    if (!m_ctx) return Response{};
    return detail::TabBar::ActionButton(*m_ctx, opts, m_opts, loc);
}

TabContentScope detail::TabBar::RunScopedTab(
    TabBarScope& bar,
    UiText label,
    TabItem item,
    keel::SourceLocation loc
) {
    if (!bar.m_ctx || !bar.m_node) {
        return TabContentScope{};
    }
    Context& ctx = *bar.m_ctx;
    Node* outerNode = bar.m_node;
    const TabBarOptions& opts = bar.m_opts;
    const UiSize activeSize = opts.size;
    const UiTheme& theme = outerNode->GetTheme(ctx.GetTheme());
    const ComponentMetrics& m = theme.GetMetrics(activeSize);
    const keel::f32 barDensity = outerNode->GetDensity();

    // Lazily promote outerNode into Column[headerRowNode, bodyPaneNode] on the first `.Tab(...)` call!
    if (bar.m_headerNode == nullptr) {
        const TabBarResolvedChrome chrome = ResolveTabBarChrome(theme, opts, activeSize, barDensity, outerNode->disabled);

        // Detach any leading widgets/actions already added before the first Tab() so they move into headerRowNode
        Node* existingFirst = outerNode->firstChild;
        Node* existingLast = outerNode->lastChild;
        const keel::u32 existingCount = outerNode->childCount;
        outerNode->firstChild = nullptr;
        outerNode->lastChild = nullptr;
        outerNode->childCount = 0;

        outerNode->type = NodeType::Column;
        outerNode->direction = FlexDirection::Column;
        outerNode->align = Alignment::Stretch;
        outerNode->gap = theme.GetGap(UiSize::Sm) * barDensity;
        outerNode->padding = Padding{};
        outerNode->heightMode = SizeMode::Fit;
        outerNode->fixedHeight = 0.0f;
        outerNode->backgroundColor = Color::Transparent();
        outerNode->borderColor = Color::Transparent();
        outerNode->borderWidth = 0.0f;
        outerNode->cornerRadius = 0.0f;
        outerNode->clipChildren = false;
        outerNode->renderFn = nullptr;

        constexpr keel::u64 kTabHeaderSeed = keel::hash_args("guikit::TabBar::Header");
        const Id hdrId(keel::hash_args(outerNode->id.value, kTabHeaderSeed));
        Node* hdrNode = ctx.CreateNode(opts.wrap ? NodeType::Wrap : NodeType::Row, hdrId, outerNode->disabled);
        hdrNode->direction = opts.wrap ? FlexDirection::Wrap : FlexDirection::Row;
        hdrNode->align = Alignment::Center;
        hdrNode->equalWidths = (opts.wrap && opts.fullWidth);
        hdrNode->gap = chrome.activeTabGap;
        if (opts.wrap) {
            hdrNode->runGap = opts.runGap.has_value()
                ? keel::max(0.0f, *opts.runGap * barDensity)
                : chrome.activeTabGap;
        }
        hdrNode->padding = chrome.resolvedPadding;
        hdrNode->widthMode = SizeMode::Stretch;
        hdrNode->heightMode = opts.wrap ? SizeMode::Fit : SizeMode::Fixed;
        hdrNode->fixedHeight = opts.wrap ? 0.0f : chrome.fixedHeight;
        hdrNode->uiSize = activeSize;
        hdrNode->backgroundColor = chrome.resolvedBg;
        hdrNode->borderColor = chrome.resolvedBorderCol;
        hdrNode->borderWidth = chrome.effectiveBorderWidth;
        hdrNode->explicitBorder = opts.border.HasExplicitStroke() ? 1 : 0;
        hdrNode->explicitRadius = opts.border.radius.has_value() ? 1 : 0;
        hdrNode->cornerRadius = chrome.resolvedRadius;
        if (chrome.resolvedRadius > 0.0f) {
            hdrNode->clipChildren = true;
        }
        if (chrome.hasBaselineSeparator) {
            hdrNode->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
                th.Painter().DrawTabBarBaseline(canvas, th, n->computedRect);
            };
        }
        hdrNode->visualHash = outerNode->visualHash;

        // Re-parent any pre-Tab leading widgets into hdrNode
        if (existingFirst != nullptr) {
            hdrNode->firstChild = existingFirst;
            hdrNode->lastChild = existingLast;
            hdrNode->childCount = existingCount;
            keel::u32 idx = 0;
            for (Node* ch = existingFirst; ch != nullptr; ch = ch->nextSibling) {
                ch->parent = hdrNode;
                ch->childIndex = idx++;
            }
        }

        constexpr keel::u64 kTabBodySeed = keel::hash_args("guikit::TabBar::Body");
        const Id bodyId(keel::hash_args(outerNode->id.value, kTabBodySeed));
        Node* bodyNode = ctx.CreateNode(NodeType::Column, bodyId, outerNode->disabled);
        bodyNode->direction = FlexDirection::Column;
        bodyNode->align = Alignment::Stretch;
        bodyNode->gap = theme.GetGap(UiSize::Sm) * barDensity;
        bodyNode->widthMode = SizeMode::Stretch;
        bodyNode->heightMode = SizeMode::Fit;

        bar.m_headerNode = hdrNode;
        bar.m_bodyNode = bodyNode;
        // Keep headerRowNode as the active container for subsequent Tab(), Spacer(), Action(), and header widgets!
        ctx.PushContainer(hdrNode);

        if (bar.m_extIndexPtr != nullptr) {
            ctx.GetOrCreatePersistentState<keel::i32>(outerNode->id) = bar.m_activeTabIdx;
        } else {
            bar.m_activeTabIdx = ctx.GetOrCreatePersistentState<keel::i32>(outerNode->id);
        }
        if (bar.m_activeTabIdx < 0) {
            bar.m_activeTabIdx = 0;
        }
    }

    item.text = keel::move(label);
    const keel::u32 idx = bar.m_tabOrdinal++;
    const keel::i32 iIdx = keel::as<keel::i32>(idx);

    const Id tabId = MakeId(idx, loc, bar.m_headerNode->id);
    const bool effectiveDisabled = outerNode->disabled || opts.disabled || item.disabled;

    ctx.RegisterFocusable(tabId, effectiveDisabled);
    Response tabRes = ctx.Interact(tabId);
    bool closeHovered = false;
    bool closeClicked = false;

    if (effectiveDisabled) {
        tabRes.clicked = false;
        tabRes.hovered = false;
        tabRes.pressed = false;
    } else {
        if (item.closable && tabRes.rect.w > 0.0f && (tabRes.hovered || tabRes.clicked || tabRes.pressed)) {
            const Rect closeRect = ComputeTabCloseButtonRect(tabRes.rect, m);
            if (closeRect.Contains(ctx.GetMousePos())) {
                closeHovered = true;
                if (tabRes.clicked) {
                    closeClicked = true;
                    tabRes.clicked = false;
                }
            }
        }
        if (tabRes.clicked) {
            ctx.RequestFocus(tabId);
        }
        if (ctx.IsFocused(tabId) && (ctx.ConsumeKey(Key::Space) || ctx.ConsumeKey(Key::Enter))) {
            tabRes.clicked = true;
        }
    }

    if (tabRes.hovered && !closeHovered && !item.tooltip.empty()) {
        ctx.SetTooltip(item.tooltip, tabRes.rect);
    }

    if (tabRes.clicked && !effectiveDisabled && bar.m_activeTabIdx != iIdx) {
        bar.m_activeTabIdx = iIdx;
        ctx.GetOrCreatePersistentState<keel::i32>(outerNode->id) = bar.m_activeTabIdx;
        if (bar.m_extIndexPtr && bar.m_writeBackFn) {
            bar.m_writeBackFn(bar.m_extIndexPtr, bar.m_activeTabIdx);
        }
        tabRes.changed = true;
        bar.response.changed = true;
        ctx.InvalidateAll();
        ctx.RequestRepaint(2);
    }

    Node* tabNode = ctx.CreateNode(NodeType::TabItem, tabId);
    auto* tData = ctx.AllocPayload<TabItemData>();
    tData->item = item;
    tData->item.text = ctx.AllocText(item.text);
    tData->item.badge = ctx.AllocText(item.badge);
    tData->item.tooltip = ctx.AllocText(item.tooltip);
    tData->item.icon = ctx.AllocIcon(item.icon);
    tData->barOpts = opts;
    tData->closeHovered = closeHovered;
    tabNode->text = tData->item.text.text;
    tabNode->SetPayload(tData);
    tabNode->visualHash = keel::hash_args(
        opts.style,
        opts.showSeparator,
        opts.variant,
        opts.color,
        opts.border.radius.value_or(-1.0f),
        item.variant,
        item.closable,
        closeHovered,
        tData->item.badge,
        tData->item.text,
        keel::as<keel::u8>(tData->item.icon.GetType()),
        keel::as<keel::u8>(tData->item.icon.GetId()),
        tData->item.icon.GetPath()
    );
    tabNode->widthIndependentHeight = 1u;
    tabNode->measureFn = [](const Node* n, keel::f32, ICanvas* canvas, const UiTheme& th) noexcept -> Vec2 {
        const auto* d = n->As<TabItemData>();
        return detail::TabBar::MeasureTab(d ? d->item : TabItem{}, d ? d->barOpts : TabBarOptions{}, n->uiSize, canvas, th);
    };
    tabNode->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
        const auto* d = n->As<TabItemData>();
        detail::TabBar::RenderTab(
            canvas, n->computedRect, d ? d->item : TabItem{}, d ? d->barOpts : TabBarOptions{},
            n->uiSize, n->active, n->hovered, n->pressed, n->disabled, th, n->focused, d ? d->closeHovered : false
        );
    };
    tabNode->active = (bar.m_activeTabIdx == iIdx);
    tabNode->uiSize = activeSize;
    tabNode->disabled = effectiveDisabled;
    tabNode->hovered = tabRes.hovered;
    tabNode->pressed = tabRes.pressed;
    tabNode->focused = ctx.IsFocusVisible(tabId);
    tabNode->widthMode = opts.fullWidth ? SizeMode::Stretch : SizeMode::Fit;
    tabNode->heightMode = opts.wrap ? SizeMode::Fit : SizeMode::Stretch;

    if (!bar.m_bodyEmitted && bar.m_activeTabIdx == iIdx && bar.m_bodyNode != nullptr) {
        bar.m_bodyEmitted = true;
        ctx.PushContainer(bar.m_bodyNode);
        return TabContentScope(&ctx, bar.m_bodyNode, tabRes, closeClicked);
    }
    return TabContentScope(nullptr, nullptr, tabRes, closeClicked);
}

TabBarResponse detail::TabBar::Run(
    Context& ctx,
    keel::i32& activeIndex,
    keel::ArrayRef<TabItem> tabs,
    const TabBarOptions& opts,
    keel::SourceLocation loc
) {
    return RunTabBarImpl(ctx, activeIndex, tabs, opts, /*drawBaseline=*/true, /*stretchInScope=*/false, loc);
}

TabBarResponse detail::TabBar::RunStrip(
    Context& ctx,
    keel::i32& activeIndex,
    keel::ArrayRef<TabItem> tabs,
    const TabBarOptions& opts,
    keel::SourceLocation loc
) {
    TabBarOptions stripOpts = opts;
    stripOpts.background = StateColor::None();
    stripOpts.border = Border{.width = 0.0f};
    stripOpts.padding = Padding{};
    return RunTabBarImpl(ctx, activeIndex, tabs, stripOpts, /*drawBaseline=*/false, /*stretchInScope=*/true, loc);
}

Response detail::TabBar::ActionButton(
    Context& ctx,
    const TabBarActionOptions& opts,
    const TabBarOptions& barOpts,
    keel::SourceLocation loc
) {
    ButtonOptions btnOpts{};
    btnOpts.text = opts.text;
    btnOpts.tooltip = opts.tooltip;
    btnOpts.icon = opts.icon;
    btnOpts.style = opts.style;
    btnOpts.variant = opts.variant;
    btnOpts.square = opts.square;
    btnOpts.active = opts.active;
    btnOpts.disabled = opts.disabled || barOpts.disabled;
    btnOpts.size = opts.size.value_or(barOpts.size);
    return detail::Button::Run(ctx, btnOpts, loc);
}

Vec2 detail::TabBar::MeasureTab(
    const TabItem& item,
    const TabBarOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) {
    const ComponentMetrics& m = theme.GetMetrics(size);
    const keel::f32 labelFont = theme.ResolveFontSize(item.text, TextRole::LabelLarge, size);
    const keel::f32 badgeFontSize = theme.ResolveFontSize(item.badge, m.fontSize * 0.78f);
    keel::f32 contentW = 0.0f;

    if (item.icon.IsValid()) {
        contentW += m.iconSize;
    }

    if (item.text.HasContentOrReserve()) {
        if (contentW > 0.0f) {
            contentW += 6.0f; // Gap between icon and text
        }
        contentW += TextUtil::MeasureWidth(item.text, labelFont, canvas);
    }

    if (item.badge.HasContentOrReserve()) {
        contentW += 6.0f; // Gap between text and badge
        const keel::f32 badgeTextW = TextUtil::MeasureWidth(item.badge, badgeFontSize, canvas);
        contentW += badgeTextW + 12.0f; // Badge padding
    }

    if (item.closable) {
        const keel::f32 closeBtnSz = keel::max(12.0f, m.iconSize);
        contentW += (contentW > 0.0f ? 6.0f : 0.0f) + closeBtnSz;
    }

    const keel::f32 padX = m.paddingX + (opts.style == TabBarStyle::Folder ? 4.0f : 0.0f);
    const keel::f32 totalW = contentW + padX * 2.0f;

    return {keel::max(m.defaultHeight, totalW), m.defaultHeight};
}

Vec2 detail::TabBar::MeasureTab(
    const TabItem& item,
    const TabBarOptions& opts,
    UiSize size,
    ICanvas* canvas
) {
    return MeasureTab(item, opts, size, canvas, UiTheme::Dark());
}

void detail::TabBar::RenderTab(
    ICanvas& canvas,
    Rect bounds,
    const TabItem& item,
    const TabBarOptions& opts,
    UiSize size,
    bool active,
    bool hovered,
    bool pressed,
    bool disabled,
    const UiTheme& theme,
    bool focused,
    bool closeHovered
) {
    keel::unused(pressed);
    const ComponentMetrics& m = theme.GetMetrics(size);
    const auto& pal = theme.palette;
    const keel::f32 labelFont = theme.ResolveFontSize(item.text, TextRole::LabelLarge, size);
    const keel::f32 badgeFontSize = theme.ResolveFontSize(item.badge, m.fontSize * 0.78f);

    canvas.PushClip(bounds);

    const UiVariant effVariant = (item.variant != UiVariant::Default) ? item.variant : opts.variant;
    const Color defaultAccent = (effVariant != UiVariant::Default)
        ? theme.GetSemanticAccent(effVariant)
        : pal.accent;
    const Color accentCol = opts.color.HasAny()
        ? theme.ResolveColor(opts.color, hovered, active, disabled, defaultAccent)
        : defaultAccent;

    TabChromeStyle chromeStyle = TabChromeStyle::Pill;
    if (opts.style == TabBarStyle::Underline) chromeStyle = TabChromeStyle::Underline;
    else if (opts.style == TabBarStyle::Card) chromeStyle = TabChromeStyle::Card;
    else if (opts.style == TabBarStyle::Folder) chromeStyle = TabChromeStyle::Folder;

    keel::f32 tabRadius = opts.border.radius.has_value() ? *opts.border.radius : m.cornerRadius;
    if (opts.style == TabBarStyle::Pill) {
        const bool hasCustomBgOrBorder = (opts.background.IsBackgroundEnabled(false) || opts.border.color.HasAny() || opts.border.width > 0.0f);
        keel::f32 padTop = 0.0f;
        if (opts.padding.has_value()) {
            padTop = opts.padding->top;
        } else if (hasCustomBgOrBorder) {
            padTop = (theme.SizeFactor(size) < 0.90f) ? 2.0f : 3.0f;
        }
        if (opts.border.radius.has_value()) {
            tabRadius = (*opts.border.radius == 0.0f) ? 0.0f : keel::max(0.0f, *opts.border.radius - padTop);
        }
    }
    const Color defaultPillCol = (effVariant != UiVariant::Default)
        ? theme.GetVariant(effVariant).bgActive
        : pal.surfaceActive;
    const Color pillActiveCol = opts.color.HasAny()
        ? theme.ResolveColor(opts.color, hovered, active, disabled, defaultPillCol)
        : defaultPillCol;

    const keel::f32 chromeYShift = theme.Painter().DrawTabChrome(canvas, theme, TabPaintParams{
        .bounds = bounds,
        .style = chromeStyle,
        .active = active,
        .hovered = hovered,
        .focused = focused,
        .disabled = disabled,
        .showSeparator = opts.showSeparator,
        .accentColor = accentCol,
        .pillActiveColor = pillActiveCol,
        .radius = tabRadius
    });

    // Determine foreground colors for text and icon
    Color fgCol;
    if (item.text.color.HasAny()) {
        fgCol = theme.ResolveTextStateColor(item.text.color).Resolve(hovered, active, disabled, pal.textSecondary, pal.textPrimary, pal.textPrimary, pal.textDisabled);
    } else if (disabled) {
        fgCol = pal.textDisabled;
    } else if (active || hovered) {
        fgCol = pal.textPrimary;
    } else {
        fgCol = pal.textSecondary;
    }

    const Rect closeRect = item.closable ? ComputeTabCloseButtonRect(bounds, m) : Rect{};
    const keel::f32 closeReserve = item.closable ? (closeRect.w + 6.0f) : 0.0f;

    // Measure components to center content within tab bounds (gracefully adapting at narrow tab widths)
    const keel::f32 padX = keel::min(m.paddingX, bounds.w * 0.12f);
    const keel::f32 innerW = keel::max(0.0f, bounds.w - padX * 2.0f - closeReserve);
    const bool hasIcon = item.icon.IsValid();
    const bool hasLabel = item.text.HasContentOrReserve();
    keel::f32 badgeW = 0.0f;
    if (item.badge.HasContentOrReserve()) {
        badgeW = TextUtil::MeasureWidth(item.badge, badgeFontSize, &canvas) + 12.0f;
    }
    const bool showBadge = !item.badge.empty() &&
        (innerW >= (hasIcon ? m.iconSize + 6.0f : 0.0f) + badgeW + (hasLabel ? labelFont * 2.2f + 6.0f : 0.0f));

    const keel::f32 iconAndBadgeW = (hasIcon ? m.iconSize : 0.0f) + (showBadge ? badgeW + 6.0f : 0.0f);
    const keel::f32 availLabelW = keel::max(0.0f, innerW - iconAndBadgeW - ((hasIcon && hasLabel) ? 6.0f : 0.0f));
    const bool showLabel = !item.text.empty() && (!hasIcon || availLabelW >= labelFont * 1.35f);

    keel::FixedString<256> truncatedLabel;
    keel::StringRef displayLabel = item.text.text;
    keel::f32 labelW = 0.0f;
    if (showLabel) {
        labelW = canvas.MeasureText(displayLabel, labelFont).x;
        if (labelW > availLabelW + kTextSubpixelTolerance && availLabelW > 0.0f) {
            truncatedLabel = TextUtil::TruncateWithEllipsis(item.text.text, availLabelW, labelFont, &canvas);
            displayLabel = truncatedLabel;
            labelW = keel::min(availLabelW, canvas.MeasureText(displayLabel, labelFont).x);
        }
    }

    keel::f32 contentW = 0.0f;
    if (hasIcon) contentW += m.iconSize;
    if (showLabel) {
        if (contentW > 0.0f) contentW += 6.0f;
        contentW += labelW;
    }
    if (showBadge) {
        if (contentW > 0.0f) contentW += 6.0f;
        contentW += badgeW;
    }

    const keel::f32 contentAreaW = keel::max(0.0f, bounds.w - closeReserve);
    keel::f32 curX = bounds.x + keel::max(padX, (contentAreaW - contentW) * 0.5f);
    const keel::f32 centerY = bounds.y + bounds.h * 0.5f + chromeYShift;

    // Draw Icon
    if (hasIcon) {
        const Rect iconR(curX, centerY - m.iconSize * 0.5f, m.iconSize, m.iconSize);
        item.icon.Draw(canvas, iconR, fgCol);
        curX += m.iconSize + (showLabel ? 6.0f : 0.0f);
    }

    // Draw Label
    if (showLabel) {
        const Rect textR(curX, bounds.y + chromeYShift, availLabelW, bounds.h);
        theme.Painter().DrawControlText(canvas, theme, displayLabel, textR, labelFont, fgCol, disabled, 0.0f, 0.5f);
        curX += labelW;
    }

    // Draw Badge
    if (showBadge) {
        if (hasIcon || showLabel) curX += 6.0f;
        const keel::f32 badgeH = badgeFontSize + 6.0f;
        const Rect badgeR(curX, centerY - badgeH * 0.5f, badgeW, badgeH);

        Color badgeBg = active ? pal.accent.WithAlphaF(0.25f) : pal.surfaceHover;
        Color badgeText = active ? pal.accent : pal.textSecondary;

        if (item.badge.color.HasAny()) {
            const Color resolved = theme.ResolveColor(item.badge.color, hovered, active, disabled, badgeText);
            badgeBg = resolved.WithAlphaF(0.25f);
            badgeText = resolved;
        } else if (item.badge.text == "Live") {
            const Color okCol = theme.GetSemanticAccent(UiVariant::Success);
            badgeBg = okCol.WithAlphaF(0.25f);
            badgeText = theme.EnsureReadableInk(okCol, pal.surface);
        }

        theme.Painter().DrawBadge(canvas, theme, badgeR, badgeBg, Color::Transparent(), 0.0f, 4.0f);
        canvas.DrawTextBox(item.badge.text, badgeR, badgeFontSize, badgeText, 0.5f, 0.5f);
    }

    // Draw trailing Close ('X') button if closable
    if (item.closable && closeRect.w > 4.0f && bounds.w > closeRect.w + 8.0f) {
        if (closeHovered && !disabled) {
            canvas.DrawRoundRect(closeRect, keel::min(3.5f, m.cornerRadius), pal.surfaceHover);
        }
        const keel::f32 icSz = keel::max(8.0f, closeRect.w * 0.68f);
        const Rect icRect(
            closeRect.x + (closeRect.w - icSz) * 0.5f,
            closeRect.y + (closeRect.h - icSz) * 0.5f,
            icSz,
            icSz
        );
        const Color closeCol = disabled ? pal.textDisabled : (closeHovered ? pal.textPrimary : pal.textSecondary);
        Icon::Close().Draw(canvas, icRect, closeCol);
    }

    canvas.PopClip();
}

} // namespace guikit
