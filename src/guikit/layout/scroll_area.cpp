#include "guikit/layout/scroll_area.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/math.h"

namespace guikit {

using detail::ScrollState;

const PanelHooks* detail::ScrollArea::Hooks() noexcept {
    static constexpr PanelHooks kHooks{
        .contentClip = &detail::ScrollArea::GetContentClipRect,
        .update = &detail::ScrollArea::Update,
        .scrollToChild = &detail::ScrollArea::ScrollToChild,
        .renderChrome = &detail::ScrollArea::RenderScrollbar
    };
    return &kHooks;
}

ContainerScope detail::ScrollArea::Open(
    Context& ctx,
    const ScrollAreaOptions& opts,
    keel::SourceLocation loc
) {
    const Id id = ctx.MakeChildId(loc);
    Node* node = ctx.CreateNode(NodeType::ScrollArea, id, opts.disabled);
    const UiTheme& theme = node->GetTheme(ctx.GetTheme());
    const keel::f32 density = node->GetDensity();
    const bool activeDisabled = node->disabled;
    const UiSize activeSize = opts.size;

    node->direction = (opts.orientation == Orientation::Horizontal) ? FlexDirection::Row : FlexDirection::Column;
    node->align = opts.align;
    node->justify = opts.justify;
    node->clipChildren = true;
    node->widthMode = opts.width.ResolveMode(SizeMode::Stretch);
    node->fixedWidth = opts.width.IsFixed() ? opts.width.Dp() : 0.0f;
    node->heightMode = opts.height.ResolveMode(SizeMode::Stretch);
    node->fixedHeight = opts.height.IsFixed() ? opts.height.Dp() : 0.0f;
    node->flexGrow = Control::ResolveFlexGrow(node->parent, opts.width, opts.height, 1.0f);
    if (opts.scrollable) {
        node->scroll = ctx.AllocPayload<ScrollData>();
        node->scroll->orientation = opts.orientation;
        node->scroll->policy = opts.scrollbar;
        node->scroll->solverManaged = true;
        if ((opts.orientation == Orientation::Vertical || opts.orientation == Orientation::Both) &&
            ctx.GetKeyboardOcclusionHeight() > 0.0f) {
            node->scroll->imeUnoccludedBottomY =
                keel::max(0.0f, ctx.GetLogicalViewport().y - ctx.GetKeyboardOcclusionHeight());
        }
        if (!opts.height.IsFixed() && opts.maxHeight.has_value() && *opts.maxHeight > 0.0f) {
            node->scroll->maxHeight = *opts.maxHeight;
            if (node->heightMode == SizeMode::Stretch) {
                node->heightMode = SizeMode::Fit;
            }
        }
    } else if (!opts.height.IsFixed() && opts.maxHeight.has_value() && *opts.maxHeight > 0.0f) {
        node->maxHeight = *opts.maxHeight;
        if (node->heightMode == SizeMode::Stretch) {
            node->heightMode = SizeMode::Fit;
        }
    }
    const auto& pal = theme.palette;
    node->gap = (opts.gap.has_value() ? *opts.gap : 0.0f) * density;
    node->padding = theme.ResolvePadding(opts.padding, UiSize::None, density);
    node->backgroundColor = opts.background.IsBackgroundEnabled(false)
        ? theme.ResolveColor(opts.background, false, false, activeDisabled, pal.surface)
        : Color::Transparent();
    const keel::f32 bw = (opts.border.width > 0.0f) ? opts.border.width : (opts.border.color.HasAny() ? 1.0f : 0.0f);
    node->borderWidth = bw;
    node->borderColor = (bw > 0.0f) ? theme.ResolveColor(opts.border.color, false, false, activeDisabled, pal.border) : Color::Transparent();
    ctx.ApplySurfaceGradients(
        node,
        theme,
        opts.background.IsBackgroundEnabled(false) ? opts.background : StateColor{},
        (bw > 0.0f) ? opts.border.color : StateColor{},
        false,
        false,
        activeDisabled
    );
    node->cornerRadius = opts.border.radius.has_value() ? *opts.border.radius : 0.0f;
    node->explicitRadius = opts.border.radius.has_value() ? 1 : 0;
    node->explicitBorder = opts.border.HasExplicitStroke() ? 1 : 0;
    node->uiSize = activeSize;
    node->visualHash = keel::hash_args(opts.scrollable, opts.background, opts.border);

    if (opts.scrollable) {
        node->panelHooks = detail::ScrollArea::Hooks();
        // Retrieve persistent scroll state (mouse wheel is handled bottom-up in ScrollArea::Update)
        auto& state = ctx.GetOrCreatePersistentState<ScrollState>(id);
        node->scroll->offset = state.offset;
        node->scroll->contentSize = state.contentSize;
    } else if (auto* state = ctx.FindMutableState<ScrollState>(id)) {
        state->offset = {0.0f, 0.0f};
        state->contentSize = {0.0f, 0.0f};
        state->draggingX = false;
        state->draggingY = false;
        state->pressedButtonX = 0u;
        state->pressedButtonY = 0u;
    }

    ctx.FinishContainer(node);
    return ContainerScope(&ctx, node);
}

void detail::ScrollArea::RenderAxisScrollbar(
    ICanvas& canvas,
    Rect viewportRect,
    keel::f32 contentLength,
    keel::f32 scrollOffset,
    bool isHorizontal,
    bool hovered,
    bool active,
    UiSize size,
    const UiTheme& theme,
    keel::f32 cornerReserve,
    keel::u8 hoveredPart,
    keel::u8 pressedPart
) {
    const ScrollbarMetrics& m = theme.GetScrollbar(size);
    const ScrollbarGeometry geom = Scrollbar::ComputeAxis(
        viewportRect,
        contentLength,
        scrollOffset,
        isHorizontal,
        m,
        theme.scrollbarStyle,
        cornerReserve,
        true
    );
    if (!geom.visible) return;

    const ScrollbarPart hPart = static_cast<ScrollbarPart>(hoveredPart);
    const ScrollbarPart pPart = static_cast<ScrollbarPart>(pressedPart);
    Scrollbar::DrawAxis(canvas, geom, isHorizontal, hovered, active, hPart, pPart, m, theme);
}

void detail::ScrollArea::UpdateAxisScrollbar(
    Context& ctx,
    Id ownerId,
    Rect viewportRect,
    keel::f32 contentLength,
    keel::f32& ioScrollOffset,
    bool& ioDragging,
    keel::f32& ioDragStartOffset,
    Vec2& ioDragStartMouse,
    bool& outHovered,
    bool& outActive,
    bool isHorizontal,
    UiSize size,
    const UiTheme& theme,
    keel::f32 cornerReserve,
    keel::u8* outHoveredPart,
    keel::u8* ioPressedButton,
    keel::f64* ioNextRepeatSec
) {
    outHovered = false;
    outActive = false;
    if (outHoveredPart) *outHoveredPart = keel::to_underlying(ScrollbarPart::None);

    const keel::f32 prevOffset = ioScrollOffset;
    const ScrollbarMetrics& m = theme.GetScrollbar(size);
    const keel::f32 viewLen = isHorizontal ? viewportRect.w : viewportRect.h;
    const keel::f32 maxScroll = keel::max(0.0f, contentLength - viewLen);
    ioScrollOffset = keel::clamp(ioScrollOffset, 0.0f, maxScroll);

    if (viewLen <= 10.0f || maxScroll <= 0.0f) {
        ioDragging = false;
        if (ioPressedButton) *ioPressedButton = keel::to_underlying(ScrollbarPart::None);
        return;
    }

    const ScrollbarGeometry geom = Scrollbar::ComputeAxis(
        viewportRect,
        contentLength,
        ioScrollOffset,
        isHorizontal,
        m,
        theme.scrollbarStyle,
        cornerReserve
    );
    if (!geom.visible) {
        ioDragging = false;
        if (ioPressedButton) *ioPressedButton = keel::to_underlying(ScrollbarPart::None);
        return;
    }

    const Vec2 mousePos = ctx.GetMousePos();
    const bool occluded = ctx.IsMouseOccluded(ownerId, mousePos);
    const bool mouseClicked = !occluded && ctx.IsMouseClicked();
    const bool mouseDown = ctx.IsMouseDown();

    const bool hoverStart = !occluded && geom.hasButtons && geom.startButtonRect.Contains(mousePos);
    const bool hoverEnd   = !occluded && geom.hasButtons && geom.endButtonRect.Contains(mousePos);
    const bool hoverThumb = !occluded && !hoverStart && !hoverEnd && geom.hitThumbRect.Contains(mousePos);
    const bool hoverTrack = !occluded && geom.hitTrackRect.Contains(mousePos);
    outHovered = hoverStart || hoverEnd || hoverThumb || hoverTrack;

    ScrollbarPart hovPart = ScrollbarPart::None;
    if (hoverStart)      hovPart = ScrollbarPart::StartButton;
    else if (hoverEnd)   hovPart = ScrollbarPart::EndButton;
    else if (hoverThumb) hovPart = ScrollbarPart::Thumb;
    else if (hoverTrack) hovPart = ScrollbarPart::Track;
    if (outHoveredPart) *outHoveredPart = keel::to_underlying(hovPart);

    const keel::f64 now = ctx.GetCurrentTime();
    keel::u8 pressedBtn = ioPressedButton ? *ioPressedButton : keel::to_underlying(ScrollbarPart::None);

    if (ioDragging) {
        outActive = true;
        if (mouseDown) {
            ctx.ClaimTouchDrag();
            const keel::f32 delta = isHorizontal ? (mousePos.x - ioDragStartMouse.x) : (mousePos.y - ioDragStartMouse.y);
            if (geom.travel > 0.0f) {
                ioScrollOffset = keel::clamp(ioDragStartOffset + (delta / geom.travel) * maxScroll, 0.0f, maxScroll);
            }
        } else {
            ioDragging = false;
            if (ctx.GetActiveId() == ownerId) {
                ctx.SetActiveId(Id::Null());
            }
        }
    } else if (pressedBtn == keel::to_underlying(ScrollbarPart::StartButton) ||
               pressedBtn == keel::to_underlying(ScrollbarPart::EndButton)) {
        if (mouseDown) {
            outActive = true;
            const bool isStart = (pressedBtn == keel::to_underlying(ScrollbarPart::StartButton));
            const bool stillOver = isStart ? hoverStart : hoverEnd;
            if (stillOver) {
                ctx.RequestRepaint(1);
                if (ioNextRepeatSec && now >= *ioNextRepeatSec) {
                    const keel::f32 step = isStart ? -m.scrollStep : m.scrollStep;
                    ioScrollOffset = keel::clamp(ioScrollOffset + step, 0.0f, maxScroll);
                    *ioNextRepeatSec = now + 0.05;
                    ctx.RequestRepaint(2);
                }
            }
        } else {
            pressedBtn = keel::to_underlying(ScrollbarPart::None);
            if (ctx.GetActiveId() == ownerId) {
                ctx.SetActiveId(Id::Null());
            }
        }
    } else if (mouseClicked && outHovered) {
        if (hoverStart) {
            ioScrollOffset = keel::max(0.0f, ioScrollOffset - m.scrollStep);
            pressedBtn = keel::to_underlying(ScrollbarPart::StartButton);
            outActive = true;
            if (ioNextRepeatSec) *ioNextRepeatSec = now + 0.30;
            ctx.SetActiveId(ownerId);
        } else if (hoverEnd) {
            ioScrollOffset = keel::min(maxScroll, ioScrollOffset + m.scrollStep);
            pressedBtn = keel::to_underlying(ScrollbarPart::EndButton);
            outActive = true;
            if (ioNextRepeatSec) *ioNextRepeatSec = now + 0.30;
            ctx.SetActiveId(ownerId);
        } else if (hoverThumb) {
            ioDragging = true;
            outActive = true;
            ioDragStartMouse = mousePos;
            ioDragStartOffset = ioScrollOffset;
            ctx.ClaimTouchDrag();
            ctx.SetActiveId(ownerId);
        } else if (hoverTrack) {
            const keel::f32 mouseCoord = isHorizontal ? mousePos.x : mousePos.y;
            const keel::f32 thumbCoord = isHorizontal ? geom.thumbRect.x : geom.thumbRect.y;
            if (mouseCoord < thumbCoord) {
                ioScrollOffset = keel::max(0.0f, ioScrollOffset - viewLen * 0.8f);
            } else {
                ioScrollOffset = keel::min(maxScroll, ioScrollOffset + viewLen * 0.8f);
            }
        }
    }

    ioScrollOffset = keel::clamp(ioScrollOffset, 0.0f, maxScroll);
    if (ioPressedButton) *ioPressedButton = pressedBtn;

    if (ioDragging || pressedBtn != 0u || keel::abs(ioScrollOffset - prevOffset) > 0.01f) {
        ctx.RequestRepaint(2);
    }
}

void detail::ScrollArea::RenderScrollbar(
    const Node* node,
    ICanvas& canvas,
    const UiTheme& theme
) {
    if (!node || !node->scroll) return;
    const ScrollData& sd = *node->scroll;
    const Rect sbViewport = GetNodeInnerBorderRect(node, theme);
    const bool allowV = (sd.orientation == Orientation::Vertical || sd.orientation == Orientation::Both);
    const bool allowH = (sd.orientation == Orientation::Horizontal || sd.orientation == Orientation::Both);

    const keel::f32 effContentY = sd.contentSize.y + sd.bottomOverhang;
    const bool showV = allowV && (
        sd.policy == VisibilityPolicy::Always ||
        (sd.policy == VisibilityPolicy::Auto && effContentY > sbViewport.h + 0.5f)
    );
    const bool showH = allowH && (
        sd.policy == VisibilityPolicy::Always ||
        (sd.policy == VisibilityPolicy::Auto && sd.contentSize.x > sbViewport.w + 0.5f)
    );

    const ScrollbarMetrics& m = theme.GetScrollbar(node->uiSize);
    const keel::f32 cornerReserve = (showV && showH) ? (m.trackWidth + m.margin) : 0.0f;

    if (showV) {
        RenderAxisScrollbar(
            canvas,
            sbViewport,
            effContentY,
            sd.offset.y,
            false,
            sd.hoveredY,
            sd.activeY,
            node->uiSize,
            theme,
            cornerReserve,
            sd.partHoveredY,
            sd.partPressedY
        );
    }
    if (showH) {
        RenderAxisScrollbar(
            canvas,
            sbViewport,
            sd.contentSize.x,
            sd.offset.x,
            true,
            sd.hoveredX,
            sd.activeX,
            node->uiSize,
            theme,
            cornerReserve,
            sd.partHoveredX,
            sd.partPressedX
        );
    }
    if (showV && showH) {
        const Rect cornerRect(
            keel::floor(sbViewport.Right() - m.trackWidth - m.margin),
            keel::floor(sbViewport.Bottom() - m.trackWidth - m.margin),
            m.trackWidth,
            m.trackWidth
        );
        theme.Painter().DrawScrollbarCorner(canvas, theme, cornerRect);
    }
}

Rect detail::ScrollArea::GetContentClipRect(const Node* node, const UiTheme& theme) {
    if (!node) return Rect();
    const Rect innerRect = GetNodeInnerBorderRect(node, theme);
    const ScrollbarMetrics& sm = theme.GetScrollbar(node->uiSize);
    bool showV = false;
    bool showH = false;
    if (const ScrollData* sd = node->scroll) {
        const bool allowV = (sd->orientation == Orientation::Vertical || sd->orientation == Orientation::Both);
        const bool allowH = (sd->orientation == Orientation::Horizontal || sd->orientation == Orientation::Both);

        showV = allowV && (
            sd->policy == VisibilityPolicy::Always ||
            (sd->policy == VisibilityPolicy::Auto && (sd->contentSize.y + sd->bottomOverhang) > innerRect.h + 0.5f)
        );
        showH = allowH && (
            sd->policy == VisibilityPolicy::Always ||
            (sd->policy == VisibilityPolicy::Auto && sd->contentSize.x > innerRect.w + 0.5f)
        );
    }

    const keel::f32 gutterX = showV ? sm.gutter : 0.0f;
    const keel::f32 gutterY = showH ? sm.gutter : 0.0f;
    return Rect(
        innerRect.x + node->padding.left,
        innerRect.y + node->padding.top,
        keel::max(0.0f, innerRect.w - node->padding.Horizontal() - gutterX),
        keel::max(0.0f, innerRect.h - node->padding.Vertical() - gutterY)
    );
}

void detail::ScrollArea::Update(Context& ctx, Node* node) {
    if (!node || !node->id.IsValid() || !node->scroll) return;
    ScrollData& sd = *node->scroll;

    auto& state = ctx.GetOrCreatePersistentState<ScrollState>(node->id);
    state.contentSize = sd.contentSize;
    if (node->disabled) {
        state.draggingY = false;
        state.draggingX = false;
        state.pressedButtonY = 0u;
        state.pressedButtonX = 0u;
        sd.hoveredY = false;
        sd.activeY = false;
        sd.hoveredX = false;
        sd.activeX = false;
        sd.partHoveredY = 0u;
        sd.partPressedY = 0u;
        sd.partHoveredX = 0u;
        sd.partPressedX = 0u;
        return;
    }

    const UiTheme* resolvedTheme = &node->GetTheme(ctx.GetTheme());
    const Rect sbViewport = GetNodeInnerBorderRect(node, *resolvedTheme);

    const bool allowV = (sd.orientation == Orientation::Vertical || sd.orientation == Orientation::Both);
    const bool allowH = (sd.orientation == Orientation::Horizontal || sd.orientation == Orientation::Both);
    const keel::f32 effContentY = sd.contentSize.y + sd.bottomOverhang;
    const bool showV = allowV && (
        sd.policy == VisibilityPolicy::Always ||
        (sd.policy == VisibilityPolicy::Auto && effContentY > sbViewport.h + 0.5f)
    );
    const bool showH = allowH && (
        sd.policy == VisibilityPolicy::Always ||
        (sd.policy == VisibilityPolicy::Auto && sd.contentSize.x > sbViewport.w + 0.5f)
    );
    const ScrollbarMetrics& m = resolvedTheme->GetScrollbar(node->uiSize);
    const keel::f32 cornerReserve = (showV && showH) ? (m.trackWidth + m.margin) : 0.0f;

    if (sbViewport.w > 0.0f && sbViewport.h > 0.0f) {
        const Vec2 wheel = ctx.GetMouseWheel();
        const Vec2 mousePos = ctx.GetMousePos();
        if ((wheel.x != 0.0f || wheel.y != 0.0f) &&
            node->computedRect.Contains(mousePos) &&
            !ctx.IsMouseOccluded(node->id, mousePos) &&
            !ctx.GetKeyModifiers().IsPrimary()) {
            const keel::f32 maxScrollY = allowV ? keel::max(0.0f, effContentY - sbViewport.h) : 0.0f;
            const keel::f32 maxScrollX = allowH ? keel::max(0.0f, sd.contentSize.x - sbViewport.w) : 0.0f;
            const Vec2 prevOffset = state.offset;

            if (sd.orientation == Orientation::Horizontal ||
                (sd.orientation == Orientation::Both && ctx.GetKeyModifiers().shift && wheel.x == 0.0f)) {
                const keel::f32 delta = (wheel.x != 0.0f) ? wheel.x : wheel.y;
                if (allowH) {
                    state.offset.x = keel::clamp(state.offset.x - delta * m.scrollStep, 0.0f, maxScrollX);
                }
            } else {
                if (allowV) {
                    state.offset.y = keel::clamp(state.offset.y - wheel.y * m.scrollStep, 0.0f, maxScrollY);
                }
                if (allowH) {
                    state.offset.x = keel::clamp(state.offset.x - wheel.x * m.scrollStep, 0.0f, maxScrollX);
                }
            }

            if (keel::abs(state.offset.x - prevOffset.x) > 0.01f ||
                keel::abs(state.offset.y - prevOffset.y) > 0.01f) {
                ctx.ConsumeMouseWheel();
                ctx.RequestRepaint(2);
            }
        }

        const keel::f32 maxTouchY = allowV ? keel::max(0.0f, effContentY - sbViewport.h) : 0.0f;
        const keel::f32 maxTouchX = allowH ? keel::max(0.0f, sd.contentSize.x - sbViewport.w) : 0.0f;
        keel::discard(InteractTouchScroll(
            ctx,
            node->id,
            node->computedRect,
            state.offset.x,
            state.offset.y,
            maxTouchX,
            maxTouchY,
            allowH,
            allowV
        ));
    }

    bool hovY = false, actY = false;
    keel::u8 hovPartY = 0u;
    if (showV) {
        UpdateAxisScrollbar(
            ctx,
            node->id,
            sbViewport,
            effContentY,
            state.offset.y,
            state.draggingY,
            state.dragStartOffset,
            state.dragStartMouse,
            hovY,
            actY,
            false,
            node->uiSize,
            *resolvedTheme,
            cornerReserve,
            &hovPartY,
            &state.pressedButtonY,
            &state.nextRepeatSecY
        );
    } else if (allowV) {
        const keel::f32 maxScrollY = keel::max(0.0f, effContentY - node->computedRect.h);
        state.offset.y = keel::clamp(state.offset.y, 0.0f, maxScrollY);
        state.draggingY = false;
        state.pressedButtonY = 0u;
    } else {
        state.offset.y = 0.0f;
        state.draggingY = false;
        state.pressedButtonY = 0u;
    }
    sd.hoveredY = hovY;
    sd.activeY = actY;
    sd.partHoveredY = hovPartY;
    sd.partPressedY = state.draggingY
        ? keel::to_underlying(ScrollbarPart::Thumb)
        : state.pressedButtonY;

    bool hovX = false, actX = false;
    keel::u8 hovPartX = 0u;
    if (showH) {
        UpdateAxisScrollbar(
            ctx,
            node->id,
            sbViewport,
            sd.contentSize.x,
            state.offset.x,
            state.draggingX,
            state.dragStartOffsetX,
            state.dragStartMouse,
            hovX,
            actX,
            true,
            node->uiSize,
            *resolvedTheme,
            cornerReserve,
            &hovPartX,
            &state.pressedButtonX,
            &state.nextRepeatSecX
        );
    } else if (allowH) {
        const keel::f32 maxScrollX = keel::max(0.0f, sd.contentSize.x - sbViewport.w);
        state.offset.x = keel::clamp(state.offset.x, 0.0f, maxScrollX);
        state.draggingX = false;
        state.pressedButtonX = 0u;
    } else {
        state.offset.x = 0.0f;
        state.draggingX = false;
        state.pressedButtonX = 0u;
    }
    sd.hoveredX = hovX;
    sd.activeX = actX;
    sd.partHoveredX = hovPartX;
    sd.partPressedX = state.draggingX
        ? keel::to_underlying(ScrollbarPart::Thumb)
        : state.pressedButtonX;

    sd.offset = state.offset;
}

void detail::ScrollArea::ScrollToChild(Context& ctx, Node* scrollNode, const Node* targetNode) {
    if (!scrollNode || !targetNode || !scrollNode->id.IsValid() || !scrollNode->scroll) return;
    auto& state = ctx.GetOrCreatePersistentState<ScrollState>(scrollNode->id);
    const Rect innerRect = GetNodeInnerBorderRect(scrollNode, scrollNode->GetTheme(ctx.GetTheme()));
    keel::f32 targetTop = targetNode->computedRect.y;
    keel::f32 targetBottom = targetNode->computedRect.Bottom();

    if (targetNode->id == ctx.GetFocusedId()) {
        const Rect imeFrame = ctx.GetImeTargetRect();
        if (imeFrame.h > 0.0f) {
            const Rect imeLocal = ctx.CurrentSpace().Invert(imeFrame);
            if (imeLocal.Bottom() >= targetTop - 4.0f && imeLocal.y <= targetBottom + 4.0f) {
                targetTop = keel::max(targetTop, imeLocal.y - 6.0f);
                targetBottom = keel::min(targetBottom, imeLocal.Bottom() + 6.0f);
            }
        }
    }

    const keel::f32 viewTop = innerRect.y + scrollNode->padding.top;
    keel::f32 viewBottom = innerRect.Bottom() - scrollNode->padding.bottom;
    const keel::f32 kbH = ctx.GetKeyboardOcclusionHeight();
    if (kbH > 0.0f) {
        const keel::f32 unoccludedFrameBottom =
            ctx.GetLogicalViewport().y - keel::max(ctx.GetSafeAreaInsets().bottom, kbH) - 8.0f;
        const keel::f32 unoccludedLocalBottom = ctx.CurrentSpace().Invert({0.0f, unoccludedFrameBottom}).y;
        viewBottom = keel::min(viewBottom, keel::max(viewTop + 20.0f, unoccludedLocalBottom));
    }

    if (targetTop < viewTop) {
        state.offset.y -= (viewTop - targetTop);
    } else if (targetBottom > viewBottom) {
        state.offset.y += (targetBottom - viewBottom);
    }
    const keel::f32 maxScrollY = keel::max(
        0.0f,
        scrollNode->scroll->contentSize.y + scrollNode->scroll->bottomOverhang - innerRect.h
    );
    state.offset.y = keel::clamp(state.offset.y, 0.0f, maxScrollY);
    scrollNode->scroll->offset = state.offset;
}

void detail::ScrollArea::AnchorVerticalZoom(
    Context& ctx,
    Rect prevChildUnclippedRect,
    keel::f32 focalY,
    keel::f32 scaleRatio
) {
    if (prevChildUnclippedRect.h <= 0.0f || scaleRatio <= 0.01f || keel::abs(scaleRatio - 1.0f) <= 1e-4f) {
        return;
    }
    for (Node* cur = ctx.GetCurrentContainer(); cur != nullptr; cur = cur->parent) {
        if (cur->scroll != nullptr && cur->scroll->solverManaged && cur->id.IsValid()) {
            const bool allowV = (cur->scroll->orientation == Orientation::Vertical ||
                                 cur->scroll->orientation == Orientation::Both);
            if (!allowV) continue;
            const keel::f32 docLocalY = keel::clamp(focalY - prevChildUnclippedRect.y, 0.0f, prevChildUnclippedRect.h);
            auto& state = ctx.GetOrCreatePersistentState<ScrollState>(cur->id);
            state.offset.y = keel::max(0.0f, state.offset.y + docLocalY * (scaleRatio - 1.0f));
            cur->scroll->offset.y = state.offset.y;
            break;
        }
    }
}

} // namespace guikit
