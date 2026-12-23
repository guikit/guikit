#include "guikit/surfaces/header_bar.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/display/separator.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/math.h"

namespace guikit {

namespace {

struct HeaderBarRenderPayload {
    UiText centeredTitle{};
    UiText centeredSubtitle{};
    Icon centeredIcon{};
    Icon centeredLogo{};
    keel::Optional<keel::f32> logoHeight{keel::kNullOpt};
    keel::f32 logoAspect{0.0f};
    bool centerTitle{false};
    bool focused{true};
    bool explicitBg{false};
    Color bgColor{};
    bool drawBottomBorder{true};
    Color borderColor{};
    keel::f32 borderWidth{1.0f};
    keel::f32 topRadius{0.0f};
    keel::f32 topOverlapDp{0.0f};
    keel::f32 bottomShelfDp{0.0f};
    UiSize size{UiSize::Md};
};

struct HeaderTitleBlockPayload {
    UiText title{};
    UiText subtitle{};
    Icon icon{};
    Icon logo{};
    keel::Optional<keel::f32> logoHeight{keel::kNullOpt};
    keel::f32 logoAspect{0.0f};
    bool focused{true};
    UiSize size{UiSize::Md};
};

struct WinCtrlButtonPayload {
    WindowControlKind kind{WindowControlKind::Minimize};
    bool maximized{false};
    bool focused{true};
    bool macStyle{false};
    bool hovered{false};
    bool pressed{false};
    bool disabled{false};
    Icon icon{};
    keel::f32 width{38.0f};
    keel::f32 height{28.0f};
};

[[nodiscard]] keel::f32 ResolveHeaderBarHeight(const UiTheme& theme, UiSize size, bool focused) noexcept {
    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, focused);
    keel::f32 baseH = 38.0f;
    switch (size.GetPreset()) {
        case UiSize::Preset::Xs: baseH = 30.0f; break;
        case UiSize::Preset::Sm: baseH = 34.0f; break;
        case UiSize::Preset::Lg: baseH = 44.0f; break;
        case UiSize::Preset::Xl: baseH = 48.0f; break;
        case UiSize::Preset::Md:
        case UiSize::Preset::None:
            baseH = 38.0f;
            break;
        default:
            baseH = keel::round(38.0f * theme.SizeFactor(size));
            break;
    }
    return keel::max(24.0f, baseH + cm.defaultHeightDelta);
}

[[nodiscard]] WindowControlsPlacement ResolveControlsPlacement(
    const HeaderBarOptions& opts
) noexcept {
    const bool showControls = opts.showWindowControls.value_or(opts.bindToWindow);
    if (!showControls || opts.controlsPlacement == WindowControlsPlacement::None) {
        return WindowControlsPlacement::None;
    }
    if (opts.controlsPlacement != WindowControlsPlacement::Auto) {
        return opts.controlsPlacement;
    }
#if defined(__EMSCRIPTEN__)
    return WindowControlsPlacement::None;
#elif defined(__APPLE__)
    return WindowControlsPlacement::Left;
#else
    return WindowControlsPlacement::Right;
#endif
}

[[nodiscard]] Rect SnapSquareIconRect(
    const ICanvas& canvas,
    keel::f32 x,
    keel::f32 centerY,
    keel::f32 sizeDp
) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::i32 sidePx = keel::max(
        keel::i32{1},
        keel::as<keel::i32>(keel::floor(sizeDp * pg.toPx.scale + 0.5f))
    );
    const keel::i32 x0 = pg.SnapXToPx(x);
    const keel::f32 centerPy = centerY * pg.toPx.scale + pg.toPx.offset.y;
    const keel::i32 y0 = keel::as<keel::i32>(keel::floor(centerPy - keel::as<keel::f32>(sidePx) * 0.5f + 0.5f));
    return pg.PxRectToLogical(x0, y0, x0 + sidePx, y0 + sidePx);
}

[[nodiscard]] Rect SnapRectCenteredY(
    const ICanvas& canvas,
    keel::f32 x,
    keel::f32 centerY,
    Vec2 sizeDp
) noexcept {
    const PixelGrid pg = PixelGrid::From(canvas);
    const keel::i32 wPx = keel::max(
        keel::i32{1},
        keel::as<keel::i32>(keel::floor(sizeDp.x * pg.toPx.scale + 0.5f))
    );
    const keel::i32 hPx = keel::max(
        keel::i32{1},
        keel::as<keel::i32>(keel::floor(sizeDp.y * pg.toPx.scale + 0.5f))
    );
    const keel::i32 x0 = pg.SnapXToPx(x);
    const keel::f32 centerPy = centerY * pg.toPx.scale + pg.toPx.offset.y;
    const keel::i32 y0 = keel::as<keel::i32>(keel::floor(centerPy - keel::as<keel::f32>(hPx) * 0.5f + 0.5f));
    return pg.PxRectToLogical(x0, y0, x0 + wPx, y0 + hPx);
}

[[nodiscard]] Vec2 ResolveHeaderLogoSize(
    const Icon& logo,
    keel::Optional<keel::f32> optH,
    keel::f32 optAspect,
    keel::f32 maxBarH,
    bool accentCaption,
    ICanvas* canvas
) noexcept {
    if (!logo.IsValid()) {
        return {0.0f, 0.0f};
    }
    const keel::f32 defH = accentCaption ? 12.0f : 14.0f;
    const keel::f32 h = keel::clamp(optH.value_or(defH), 8.0f, keel::max(10.0f, maxBarH * 0.62f));
    keel::f32 aspect = (optAspect > 0.1f) ? optAspect : 4.0f;
    if (canvas != nullptr &&
        (logo.GetType() == Icon::SourceType::Asset || logo.GetType() == Icon::SourceType::AssetMask) &&
        !logo.GetPath().empty()) {
        const Vec2 nat = canvas->GetImageSize(logo.GetPath());
        if (nat.x > 0.5f && nat.y > 0.5f) {
            aspect = nat.x / nat.y;
        }
    }
    return {keel::max(8.0f, keel::round(h * aspect)), h};
}

void RenderHeaderBarBackground(const Node* node, ICanvas& canvas, const UiTheme& theme) noexcept {
    if (!node) return;
    const auto* payload = node->As<HeaderBarRenderPayload>();
    if (!payload) return;
    const Rect& r = node->computedRect;
    if (r.w <= 0.5f || r.h <= 0.5f) return;

    theme.Painter().DrawHeaderBar(canvas, theme, HeaderBarPaintParams{
        .rect = r,
        .bg = payload->bgColor,
        .explicitBg = payload->explicitBg,
        .borderColor = payload->borderColor,
        .borderWidth = payload->borderWidth,
        .topRadius = payload->topRadius,
        .drawBottomBorder = payload->drawBottomBorder,
        .focused = payload->focused,
        .topFrameOverlap = payload->topOverlapDp
    });

    if (payload->centerTitle && (payload->centeredLogo.IsValid() || !payload->centeredTitle.empty() || !payload->centeredSubtitle.empty())) {
        const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, payload->focused);
        const Color titleCol = cm.titleColor;
        const Color subCol = cm.subtitleColor;
        const keel::f32 titleFont = theme.ResolveFontSize(payload->centeredTitle, TextRole::LabelLarge, payload->size);
        const keel::f32 subFont = theme.ResolveFontSize(payload->centeredSubtitle, TextRole::LabelSmall, payload->size);

        const Vec2 logoSz = ResolveHeaderLogoSize(payload->centeredLogo, payload->logoHeight, payload->logoAspect, r.h, cm.accentCaption, &canvas);
        const keel::f32 icSz = payload->centeredIcon.IsValid() ? keel::min(16.0f, r.h * 0.50f) : 0.0f;
        const keel::f32 titleW = payload->centeredTitle.empty() ? 0.0f : canvas.MeasureText(payload->centeredTitle.text, titleFont).x;
        const keel::f32 subW = payload->centeredSubtitle.empty() ? 0.0f : canvas.MeasureText(payload->centeredSubtitle.text, subFont).x;
        const keel::f32 logoGap = (logoSz.x > 0.0f && (icSz > 0.0f || titleW > 0.0f)) ? 6.0f : 0.0f;
        const keel::f32 gap1 = (icSz > 0.0f && titleW > 0.0f) ? 6.0f : 0.0f;
        const keel::f32 gap2 = (titleW > 0.0f && subW > 0.0f) ? 8.0f : 0.0f;

        const keel::f32 controlsReserve =
            cm.controlBtnWidth * 3.0f + cm.controlGap * 2.0f + cm.closeExtraGap + cm.rightEdgePadding + 12.0f;
        keel::f32 leadingUsedW = 0.0f;
        for (const Node* ch = node->firstChild; ch != nullptr; ch = ch->nextSibling) {
            if (ch->IsOutOfFlow()) continue;
            if (ch->isSpacer || ch->widthMode == SizeMode::Stretch) break;
            leadingUsedW = keel::max(leadingUsedW, ch->computedRect.Right() - r.x);
        }
        const keel::f32 sideReserve = keel::max(controlsReserve, leadingUsedW + 16.0f);
        const keel::f32 maxCenterW = keel::max(0.0f, r.w - sideReserve * 2.0f);
        if (maxCenterW > 24.0f) {
            const keel::f32 titleBudget = keel::max(0.0f, maxCenterW - logoSz.x - logoGap - icSz - gap1);
            keel::FixedString<256> titleBuf;
            keel::StringRef drawTitle = payload->centeredTitle.text;
            keel::f32 effTitleW = titleW;
            bool titleTruncated = false;
            if (!drawTitle.empty() && titleW > titleBudget + 0.5f) {
                titleBuf = TextUtil::TruncateWithEllipsis(drawTitle, titleBudget, titleFont, &canvas);
                drawTitle = keel::StringRef(titleBuf);
                effTitleW = drawTitle.empty() ? 0.0f : canvas.MeasureText(drawTitle, titleFont).x;
                titleTruncated = true;
            }

            keel::FixedString<256> subBuf;
            keel::StringRef drawSub{};
            keel::f32 effSubW = 0.0f;
            if (!titleTruncated && !payload->centeredSubtitle.empty()) {
                const keel::f32 subBudget = keel::max(0.0f, titleBudget - effTitleW - gap2);
                if (subBudget >= 24.0f) {
                    drawSub = payload->centeredSubtitle.text;
                    effSubW = subW;
                    if (subW > subBudget + 0.5f) {
                        subBuf = TextUtil::TruncateWithEllipsis(drawSub, subBudget, subFont, &canvas);
                        drawSub = keel::StringRef(subBuf);
                        effSubW = drawSub.empty() ? 0.0f : canvas.MeasureText(drawSub, subFont).x;
                    }
                }
            }

            const keel::f32 effLogoGap = (logoSz.x > 0.0f && (icSz > 0.0f || effTitleW > 0.0f || effSubW > 0.0f)) ? 6.0f : 0.0f;
            const keel::f32 effGap1 = (icSz > 0.0f && effTitleW > 0.0f) ? 6.0f : 0.0f;
            const keel::f32 effGap2 = (effTitleW > 0.0f && effSubW > 0.0f) ? 8.0f : 0.0f;
            const keel::f32 drawW = keel::min(logoSz.x + effLogoGap + icSz + effGap1 + effTitleW + effGap2 + effSubW, maxCenterW);
            const Rect visR(r.x, r.y + payload->topOverlapDp, r.w, keel::max(1.0f, r.h - payload->topOverlapDp - payload->bottomShelfDp));
            keel::f32 cx = keel::round(visR.Center().x - drawW * 0.5f);
            const Rect clipR(keel::round(visR.Center().x - maxCenterW * 0.5f), visR.y, maxCenterW, visR.h);
            canvas.PushClip(clipR);
            if (logoSz.x > 0.0f) {
                payload->centeredLogo.Draw(canvas, SnapRectCenteredY(canvas, cx, visR.Center().y, logoSz), titleCol);
                cx += logoSz.x + effLogoGap;
            }
            if (icSz > 0.0f) {
                payload->centeredIcon.Draw(canvas, SnapSquareIconRect(canvas, cx, visR.Center().y, icSz), titleCol);
                cx += icSz + effGap1;
            }
            if (!drawTitle.empty()) {
                const keel::f32 avail = keel::max(0.0f, clipR.Right() - cx);
                canvas.DrawTextBox(drawTitle, Rect(cx, visR.y, avail, visR.h), titleFont, titleCol, 0.0f, 0.5f);
                cx += effTitleW + effGap2;
            }
            if (!drawSub.empty() && cx < clipR.Right() - 4.0f) {
                const keel::f32 avail = keel::max(0.0f, clipR.Right() - cx);
                const keel::f32 subYShift = !drawTitle.empty()
                    ? keel::max(0.0f, (titleFont - subFont) * 0.36f)
                    : 0.0f;
                canvas.DrawTextBox(drawSub, Rect(cx, visR.y + subYShift, avail, visR.h), subFont, subCol, 0.0f, 0.5f);
            }
            canvas.PopClip();
        }
    }
}

Vec2 MeasureHeaderTitleBlock(
    const Node* node,
    keel::f32 /*availableWidth*/,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    const auto* payload = node ? node->As<HeaderTitleBlockPayload>() : nullptr;
    if (!payload) return {0.0f, 0.0f};

    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, payload->focused);
    const keel::f32 leadPad = cm.accentCaption ? 1.0f : 4.0f;
    const keel::f32 titleFont = theme.ResolveFontSize(payload->title, TextRole::LabelLarge, payload->size);
    const keel::f32 subFont = theme.ResolveFontSize(payload->subtitle, TextRole::LabelSmall, payload->size);
    const keel::f32 estBarH = ResolveHeaderBarHeight(theme, payload->size, payload->focused);
    const Vec2 logoSz = ResolveHeaderLogoSize(payload->logo, payload->logoHeight, payload->logoAspect, estBarH, cm.accentCaption, canvas);
    const keel::f32 icSz = payload->icon.IsValid() ? 16.0f : 0.0f;
    const keel::f32 titleW = payload->title.empty() ? 0.0f : TextUtil::MeasureWidth(payload->title, titleFont, canvas);
    const keel::f32 subW = payload->subtitle.empty() ? 0.0f : TextUtil::MeasureWidth(payload->subtitle, subFont, canvas);

    keel::f32 w = leadPad;
    if (logoSz.x > 0.0f) w += logoSz.x;
    if (icSz > 0.0f) w += (logoSz.x > 0.0f ? 6.0f : 0.0f) + icSz;
    if (titleW > 0.0f) w += ((logoSz.x > 0.0f || icSz > 0.0f) ? 6.0f : 0.0f) + titleW;
    if (subW > 0.0f) w += ((logoSz.x > 0.0f || icSz > 0.0f || titleW > 0.0f) ? 8.0f : 0.0f) + subW;
    w += 4.0f;
    const keel::f32 h = keel::max(18.0f, keel::max(titleFont + 6.0f, logoSz.y + 4.0f));
    return {keel::ceil(w), h};
}

void RenderHeaderTitleBlock(const Node* node, ICanvas& canvas, const UiTheme& theme) noexcept {
    if (!node) return;
    const auto* payload = node->As<HeaderTitleBlockPayload>();
    if (!payload) return;
    const Rect& r = node->computedRect;
    if (r.w <= 1.0f || r.h <= 1.0f) return;

    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, payload->focused);
    const Color titleCol = cm.titleColor;
    const Color subCol = cm.subtitleColor;
    const keel::f32 titleFont = theme.ResolveFontSize(payload->title, TextRole::LabelLarge, payload->size);
    const keel::f32 subFont = theme.ResolveFontSize(payload->subtitle, TextRole::LabelSmall, payload->size);

    const keel::f32 leadPad = cm.accentCaption ? 1.0f : 4.0f;
    canvas.PushClip(r);
    keel::f32 cx = r.x + leadPad;
    if (payload->logo.IsValid()) {
        const keel::f32 barH = (node->parent != nullptr && node->parent->computedRect.h > 8.0f)
            ? node->parent->computedRect.h
            : r.h;
        const Vec2 logoSz = ResolveHeaderLogoSize(payload->logo, payload->logoHeight, payload->logoAspect, barH, cm.accentCaption, &canvas);
        if (logoSz.x > 0.0f && logoSz.y > 0.0f) {
            payload->logo.Draw(canvas, SnapRectCenteredY(canvas, cx, r.Center().y, logoSz), titleCol);
            cx += logoSz.x + 6.0f;
        }
    }
    if (payload->icon.IsValid()) {
        const keel::f32 icSz = keel::min(16.0f, r.h * 0.72f);
        payload->icon.Draw(canvas, SnapSquareIconRect(canvas, cx, r.Center().y, icSz), titleCol);
        cx += icSz + 6.0f;
    }
    bool titleTruncated = false;
    if (!payload->title.empty() && cx < r.Right() - 4.0f) {
        const keel::f32 tw = canvas.MeasureText(payload->title.text, titleFont).x;
        const keel::f32 avail = keel::max(0.0f, r.Right() - cx - 4.0f);
        if (tw > avail + 0.5f) {
            const auto trunc = TextUtil::TruncateWithEllipsis(payload->title.text, avail, titleFont, &canvas);
            if (!trunc.empty()) {
                canvas.DrawTextBox(keel::StringRef(trunc), Rect(cx, r.y, avail, r.h), titleFont, titleCol, 0.0f, 0.5f);
            }
            titleTruncated = true;
        } else {
            canvas.DrawTextBox(payload->title.text, Rect(cx, r.y, avail, r.h), titleFont, titleCol, 0.0f, 0.5f);
            cx += tw + 8.0f;
        }
    }
    if (!titleTruncated && !payload->subtitle.empty() && cx < r.Right() - 24.0f) {
        const keel::f32 sw = canvas.MeasureText(payload->subtitle.text, subFont).x;
        const keel::f32 avail = keel::max(0.0f, r.Right() - cx - 4.0f);
        const keel::f32 subYShift = !payload->title.empty()
            ? keel::max(0.0f, (titleFont - subFont) * 0.36f)
            : 0.0f;
        const Rect subRect(cx, r.y + subYShift, avail, r.h);
        if (sw > avail + 0.5f) {
            const auto trunc = TextUtil::TruncateWithEllipsis(payload->subtitle.text, avail, subFont, &canvas);
            if (!trunc.empty()) {
                canvas.DrawTextBox(keel::StringRef(trunc), subRect, subFont, subCol, 0.0f, 0.5f);
            }
        } else {
            canvas.DrawTextBox(payload->subtitle.text, subRect, subFont, subCol, 0.0f, 0.5f);
        }
    }
    canvas.PopClip();
}

Vec2 MeasureWinCtrlButton(
    const Node* node,
    keel::f32 /*availableWidth*/,
    ICanvas* /*canvas*/,
    const UiTheme& /*theme*/
) noexcept {
    const auto* p = node ? node->As<WinCtrlButtonPayload>() : nullptr;
    if (p) {
        return {p->width, p->height};
    }
    return {38.0f, 28.0f};
}

void RenderWinCtrlButton(const Node* node, ICanvas& canvas, const UiTheme& theme) noexcept {
    if (!node) return;
    const auto* p = node->As<WinCtrlButtonPayload>();
    if (!p) return;
    theme.Painter().DrawWindowControlButton(canvas, theme, WindowControlPaintParams{
        .rect = node->computedRect,
        .kind = p->kind,
        .maximized = p->maximized,
        .focused = p->focused,
        .macStyle = p->macStyle,
        .hovered = p->hovered,
        .pressed = p->pressed,
        .disabled = p->disabled,
        .icon = p->icon
    });
}

struct WinCtrlHit {
    bool hovered{false};
    bool pressed{false};
    bool clicked{false};
};

[[nodiscard]] WinCtrlHit EvalWinCtrlBtn(Context& ctx, Id id, Rect rect, bool disabled) noexcept {
    WinCtrlHit out{};
    if (disabled || rect.w <= 0.5f || rect.h <= 0.5f) {
        return out;
    }
    const Vec2 mouse = ctx.GetMousePos();
    const bool occluded = ctx.IsOverlayOccluded(id, mouse, OverlayLayer::Panel);
    const bool inside = !occluded && rect.Contains(mouse);
    const Id active = ctx.GetActiveId();

    out.hovered = inside && (!active.IsValid() || active == id);
    if (inside && ctx.IsMouseClicked() && !active.IsValid()) {
        ctx.SetActiveId(id);
        ctx.ConsumeMouseClick();
    }
    const bool isActive = (ctx.GetActiveId() == id);
    out.pressed = isActive && ctx.IsMouseDown() && inside;
    if (isActive && ctx.IsMouseReleased()) {
        if (inside) {
            out.clicked = true;
        }
        ctx.SetActiveId(Id::Null());
    }
    return out;
}

void EmitWindowControlButton(
    Context& ctx,
    Id btnId,
    WindowControlKind kind,
    WindowHitRegion hitRegion,
    bool bindToWindow,
    bool maximized,
    bool focused,
    bool macStyle,
    bool disabled,
    bool hovered,
    bool pressed,
    keel::f32 btnW,
    keel::f32 btnH
) {
    Node* btn = ctx.CreateNode(NodeType::Button, btnId, disabled);
    btn->widthMode = SizeMode::Fixed;
    btn->heightMode = SizeMode::Fixed;
    btn->fixedWidth = btnW;
    btn->fixedHeight = btnH;
    btn->hovered = hovered;
    btn->pressed = pressed;

    auto* payload = ctx.AllocPayload<WinCtrlButtonPayload>(WinCtrlButtonPayload{
        .kind = kind,
        .maximized = maximized,
        .focused = focused,
        .macStyle = macStyle,
        .hovered = hovered,
        .pressed = pressed,
        .disabled = disabled,
        .width = btnW,
        .height = btnH
    });
    btn->SetPayload(payload);
    btn->widthIndependentHeight = 1u;
    btn->measureFn = &MeasureWinCtrlButton;
    btn->renderFn = &RenderWinCtrlButton;
    btn->visualHash = keel::hash_args(
        keel::as<keel::u8>(kind),
        maximized,
        focused,
        macStyle,
        hovered,
        pressed,
        disabled,
        btnW,
        btnH
    );

    if (bindToWindow) {
        ctx.RegisterWindowControlNode(hitRegion, btnId);
    }
}

void EmitControlsGroup(
    Context& ctx,
    const UiTheme& theme,
    const HeaderBarOptions& opts,
    WindowControlsPlacement placement,
    bool maximized,
    bool focused,
    Id minBtnId,
    Id maxBtnId,
    Id clsBtnId,
    bool minHovered,
    bool minPressed,
    bool maxHovered,
    bool maxPressed,
    bool clsHovered,
    bool clsPressed,
    keel::f32 barHeight
) {
    if (placement == WindowControlsPlacement::None) {
        return;
    }
    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, focused);
    const bool macStyle = (placement == WindowControlsPlacement::Left);
    const Vec2 ctrlSz = cm.ResolveControlSize(barHeight, /*isWindowControlGroup=*/true, 24.0f);
    const keel::f32 btnW = macStyle ? 20.0f : ctrlSz.x;
    const keel::f32 btnH = macStyle ? 20.0f : ctrlSz.y;

    if (macStyle) {
        // macOS traffic-light order: Close, Minimize, Maximize
        EmitWindowControlButton(ctx, clsBtnId, WindowControlKind::Close, WindowHitRegion::CloseButton, opts.bindToWindow, maximized, focused, true, opts.disabled, clsHovered, clsPressed, btnW, btnH);
        EmitWindowControlButton(ctx, minBtnId, WindowControlKind::Minimize, WindowHitRegion::MinimizeButton, opts.bindToWindow, maximized, focused, true, opts.disabled, minHovered, minPressed, btnW, btnH);
        EmitWindowControlButton(ctx, maxBtnId, WindowControlKind::Maximize, WindowHitRegion::MaximizeButton, opts.bindToWindow, maximized, focused, true, opts.disabled, maxHovered, maxPressed, btnW, btnH);
        return;
    }

    // Wrap right-edge controls in a Fixed-width Row so window controls never shrink when title overflows
    constexpr keel::u64 kControlsGroupSeed = keel::hash_args("guikit::HeaderBar::ControlsGroup");
    constexpr keel::u64 kControlsGapSeed   = keel::hash_args("guikit::HeaderBar::ControlsGap");
    const Id grpId(keel::hash_args(minBtnId.value, kControlsGroupSeed));
    Node* grp = ctx.CreateNode(NodeType::Row, grpId, opts.disabled);
    grp->direction = FlexDirection::Row;
    grp->widthMode = SizeMode::Fixed;
    grp->fixedWidth = btnW * 3.0f + cm.controlGap * 2.0f + cm.closeExtraGap;
    grp->heightMode = SizeMode::Fixed;
    grp->fixedHeight = btnH;
    grp->align = Alignment::Center;
    grp->gap = cm.controlGap;
    ctx.FinishContainer(grp);
    ContainerScope grpScope(&ctx, grp);

    EmitWindowControlButton(ctx, minBtnId, WindowControlKind::Minimize, WindowHitRegion::MinimizeButton, opts.bindToWindow, maximized, focused, false, opts.disabled, minHovered, minPressed, btnW, btnH);
    EmitWindowControlButton(ctx, maxBtnId, WindowControlKind::Maximize, WindowHitRegion::MaximizeButton, opts.bindToWindow, maximized, focused, false, opts.disabled, maxHovered, maxPressed, btnW, btnH);
    if (cm.closeExtraGap > 0.0f) {
        const Id gapId(keel::hash_args(clsBtnId.value, kControlsGapSeed));
        Node* gapNode = ctx.CreateNode(NodeType::Spacer, gapId);
        gapNode->widthMode = SizeMode::Fixed;
        gapNode->heightMode = SizeMode::Fixed;
        gapNode->fixedWidth = cm.closeExtraGap;
        gapNode->fixedHeight = 1.0f;
        gapNode->isSpacer = true;
    }
    EmitWindowControlButton(ctx, clsBtnId, WindowControlKind::Close, WindowHitRegion::CloseButton, opts.bindToWindow, maximized, focused, false, opts.disabled, clsHovered, clsPressed, btnW, btnH);
}

} // namespace

bool HeaderBarScope::IsOnFreeCaptionSpace() const noexcept {
    if (!m_ctx || !m_node || m_node->disabled || response.rect.w <= 1.0f || response.rect.h <= 1.0f) {
        return false;
    }
    const Vec2 mouse = m_ctx->GetMousePos();
    if (!response.rect.Contains(mouse) || m_ctx->IsPointInOpenPopup(mouse)) {
        return false;
    }
    if (m_minHovered || m_minPressed || m_maxHovered || m_maxPressed || m_clsHovered || m_clsPressed) {
        return false;
    }
    for (const Node* ch = m_node->firstChild; ch != nullptr; ch = ch->nextSibling) {
        if (ch->IsOutOfFlow() || ch->isSpacer || ch->id == m_titleNodeId) {
            continue;
        }
        if (m_captionGroupNode != nullptr && ch == m_captionGroupNode) {
            for (const Node* gc = ch->firstChild; gc != nullptr; gc = gc->nextSibling) {
                if (gc->IsOutOfFlow() || gc->isSpacer || gc->type == NodeType::Spacer) continue;
                if (gc->hovered || gc->pressed || m_ctx->GetPrevFrameBounds(gc->id).Contains(mouse)) {
                    return false;
                }
            }
            continue;
        }
        if (ch->hovered || ch->pressed || m_ctx->GetPrevFrameBounds(ch->id).Contains(mouse)) {
            return false;
        }
    }
    return true;
}

bool HeaderBarScope::ConsumeCaptionDoubleClick() noexcept {
    if (!m_ctx || m_opts.bindToWindow || !m_opts.allowDoubleClickMaximize || !IsOnFreeCaptionSpace()) {
        return false;
    }
    if (m_ctx->HasOpenTransientOverlay() || m_ctx->GetOpenPopupId().IsValid()) {
        return false;
    }
    if (m_ctx->IsMouseDoubleClicked()) {
        m_ctx->ConsumeMouseClick();
        return true;
    }
    return false;
}

void HeaderBarScope::CloseHeaderBar() noexcept {
    if (!m_activeHeader || !m_ctx) {
        return;
    }
    if (m_placement == WindowControlsPlacement::Right) {
        // Ensure right-edge window controls stay pinned to the right even if caller omitted hb.Spacer()
        bool hasStretchChild = false;
        if (m_node) {
            for (const Node* ch = m_node->firstChild; ch != nullptr; ch = ch->nextSibling) {
                if (ch->widthMode == SizeMode::Stretch || ch->isSpacer) {
                    hasStretchChild = true;
                    break;
                }
            }
        }
        if (!hasStretchChild) {
            Spacer();
        }
        const UiTheme& activeTheme = m_node ? m_node->GetTheme(m_ctx->GetTheme()) : m_ctx->GetTheme();
        detail::HeaderBar::EmitTrailingControls(
            *m_ctx,
            activeTheme,
            m_opts,
            m_placement,
            m_maximized,
            m_focused,
            m_minBtnId,
            m_maxBtnId,
            m_clsBtnId,
            m_minHovered,
            m_minPressed,
            m_maxHovered,
            m_maxPressed,
            m_clsHovered,
            m_clsPressed
        );
    }
    if (!m_opts.bindToWindow &&
        (m_ctx->HasOpenTransientOverlay() || m_ctx->GetOpenPopupId().IsValid()) &&
        (m_ctx->IsMouseClicked() || m_ctx->IsMouseDoubleClicked()) &&
        IsOnFreeCaptionSpace()) {
        m_ctx->DismissTransientOverlays();
        m_ctx->ConsumeMouseClick();
    }
    m_activeHeader = false;
    ContainerScope::Close();
}

void HeaderBarScope::Segment(const StatusItemOptions& opts, keel::CallSite loc) {
    if (!m_ctx) return;
    StatusItemOptions eff = opts;
    detail::StatusBar::RenderSegment(*m_ctx, eff, StatusBarStyle::Header, false, loc);
}

Response HeaderBarScope::Action(ToolButtonOptions opts, keel::CallSite loc) {
    if (!m_ctx) return Response{};
    if (!opts.style.has_value()) {
        opts.style = ButtonStyle::Ghost;
    }
    if (!opts.size.has_value()) {
        opts.size = UiSize::Sm;
    }
    return detail::Toolbar::ToolButton(*m_ctx, opts, loc);
}

Response HeaderBarScope::Toggle(bool& active, ToolButtonOptions opts, keel::CallSite loc) {
    if (!m_ctx) return Response{};
    opts.active = active;
    if (!opts.style.has_value()) {
        opts.style = active ? ButtonStyle::Default : ButtonStyle::Ghost;
    }
    if (active && opts.variant == UiVariant::Default && !opts.background.HasAny()) {
        opts.variant = UiVariant::Primary;
    }
    Response res = Action(keel::move(opts), loc);
    if (res.clicked) {
        active = !active;
        res.changed = true;
        m_ctx->InvalidateAll();
    }
    return res;
}

void HeaderBarScope::InvalidateContext() noexcept {
    if (m_ctx) {
        m_ctx->InvalidateAll();
    }
}

void HeaderBarScope::Spacer(keel::f32 flex, keel::CallSite loc) {
    if (!m_ctx) return;
    const Id id = m_ctx->MakeChildId(loc);
    Node* spacer = m_ctx->CreateNode(NodeType::Spacer, id);
    spacer->widthMode = SizeMode::Stretch;
    spacer->isSpacer = true;
    spacer->flexGrow = flex;
    spacer->measureFn = [](const Node*, keel::f32 /*availableWidth*/, ICanvas*, const UiTheme&) noexcept -> Vec2 {
        return {0.0f, 0.0f};
    };
}

void HeaderBarScope::Gap(keel::f32 dp, keel::CallSite loc) {
    if (!m_ctx) return;
    guikit::detail::Spacer::Gap(*m_ctx, dp, loc);
}

void HeaderBarScope::Separator(keel::f32 ratio, keel::CallSite loc) {
    if (!m_ctx || !m_node) return;
    const UiTheme& theme = m_node->GetTheme(m_ctx->GetTheme());
    Color sepCol = theme.palette.borderSubtle;
    if (!m_node->explicitBg) {
        const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, m_node->active);
        if (cm.accentCaption) {
            sepCol = cm.titleColor.WithAlphaF(0.35f);
        }
    }
    guikit::detail::Separator::Run(*m_ctx, ratio, sepCol, loc);
}

Response HeaderBarScope::CaptionButton(const CaptionButtonOptions& opts, keel::CallSite loc) {
    if (!m_ctx || !m_node) return Response{};
    const UiTheme& theme = m_node->GetTheme(m_ctx->GetTheme());
    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, m_focused);
    const keel::f32 contentBarH = m_opts.height.value_or(ResolveHeaderBarHeight(theme, m_opts.size, m_focused));
    const keel::f32 visBarH = keel::max(
        1.0f,
        contentBarH - ((m_opts.border.width > 0.0f && contentBarH > 12.0f) ? cm.bottomMargin : 0.0f)
    );
    const Vec2 ctrlSz = cm.ResolveControlSize(visBarH, /*isWindowControlGroup=*/false, 24.0f);
    const keel::f32 btnW = ctrlSz.x;
    const keel::f32 btnH = ctrlSz.y;

    if (m_captionGroupNode == nullptr) {
        if (!m_opts.padding.has_value() && m_placement == WindowControlsPlacement::None) {
            m_node->padding.right = cm.rightEdgePadding;
        }
        constexpr keel::u64 kCaptionGrpSeed = keel::hash_args("guikit::HeaderBar::CaptionButtonsGroup");
        const Id grpId(keel::hash_args(m_node->id.value, kCaptionGrpSeed));
        m_captionGroupNode = m_ctx->CreateNode(NodeType::Row, grpId, m_opts.disabled);
        m_captionGroupNode->direction = FlexDirection::Row;
        m_captionGroupNode->widthMode = SizeMode::Fixed;
        m_captionGroupNode->fixedWidth = 0.0f;
        m_captionGroupNode->heightMode = SizeMode::Fixed;
        m_captionGroupNode->fixedHeight = btnH;
        m_captionGroupNode->align = Alignment::Center;
        m_captionGroupNode->gap = cm.controlGap;
        m_captionGroupNode->SetOuterScale(m_captionGroupNode->GetRelativeScale());
    }

    const Id btnId = m_ctx->MakeChildId(loc);
    const bool effDisabled = opts.disabled || m_node->disabled;
    const Rect prevRect = m_ctx->GetPrevFrameBounds(btnId);

    m_ctx->RegisterFocusable(btnId, effDisabled);
    const WinCtrlHit hit = EvalWinCtrlBtn(*m_ctx, btnId, prevRect, effDisabled);
    Response res{};
    res.id = btnId;
    res.rect = prevRect;
    res.hovered = hit.hovered;
    res.pressed = hit.pressed;
    res.clicked = hit.clicked;
    res.ctx = m_ctx;

    if (!effDisabled && m_ctx->IsFocused(btnId) &&
        (m_ctx->ConsumeKey(Key::Space) || m_ctx->ConsumeKey(Key::Enter))) {
        res.clicked = true;
    }
    if (hit.hovered && !opts.tooltip.empty()) {
        m_ctx->SetTooltip(opts.tooltip, prevRect);
    }

    const Icon allocIcon = m_ctx->AllocIcon(opts.icon);

    {
        m_ctx->PushContainer(m_captionGroupNode);
        const bool hadPrev = (m_captionGroupNode->childCount > 0u);
        bool addedCloseGap = false;
        if (opts.kind == WindowControlKind::Close && hadPrev && cm.closeExtraGap > 0.0f) {
            constexpr keel::u64 kCaptionGapSeed = keel::hash_args("guikit::HeaderBar::CaptionCloseGap");
            const Id gapId(keel::hash_args(btnId.value, kCaptionGapSeed));
            Node* gapNode = m_ctx->CreateNode(NodeType::Spacer, gapId);
            gapNode->widthMode = SizeMode::Fixed;
            gapNode->heightMode = SizeMode::Fixed;
            gapNode->fixedWidth = cm.closeExtraGap;
            gapNode->fixedHeight = 1.0f;
            gapNode->isSpacer = false;
            gapNode->flexGrow = 0.0f;
            gapNode->measureFn = [](const Node* n, keel::f32, ICanvas*, const UiTheme&) noexcept -> Vec2 {
                return {n->fixedWidth, n->fixedHeight};
            };
            addedCloseGap = true;
        }
        m_captionGroupNode->fixedWidth +=
            (hadPrev ? cm.controlGap : 0.0f) +
            (addedCloseGap ? (cm.closeExtraGap + cm.controlGap) : 0.0f) +
            btnW;
        Node* btn = m_ctx->CreateNode(NodeType::Button, btnId, effDisabled);
        btn->widthMode = SizeMode::Fixed;
        btn->heightMode = SizeMode::Fixed;
        btn->fixedWidth = btnW;
        btn->fixedHeight = btnH;
        btn->hovered = hit.hovered;
        btn->pressed = hit.pressed;
        btn->focused = !effDisabled && m_ctx->IsFocusVisible(btnId);

        auto* payload = m_ctx->AllocPayload<WinCtrlButtonPayload>(WinCtrlButtonPayload{
            .kind = opts.kind,
            .maximized = opts.maximized,
            .focused = m_focused,
            .macStyle = false,
            .hovered = hit.hovered,
            .pressed = hit.pressed,
            .disabled = effDisabled,
            .icon = allocIcon,
            .width = btnW,
            .height = btnH
        });
        btn->SetPayload(payload);
        btn->widthIndependentHeight = 1u;
        btn->measureFn = &MeasureWinCtrlButton;
        btn->renderFn = &RenderWinCtrlButton;
        btn->visualHash = keel::hash_args(
            keel::as<keel::u8>(opts.kind),
            opts.maximized,
            m_focused,
            hit.hovered,
            hit.pressed,
            effDisabled,
            keel::as<keel::u8>(allocIcon.GetType()),
            keel::as<keel::u8>(allocIcon.GetId()),
            btnW,
            btnH
        );
        m_ctx->PopContainer(m_captionGroupNode);
    }

    return res;
}

void detail::HeaderBar::EmitTrailingControls(
    Context& ctx,
    const UiTheme& theme,
    const HeaderBarOptions& opts,
    WindowControlsPlacement placement,
    bool maximized,
    bool focused,
    Id minBtnId,
    Id maxBtnId,
    Id clsBtnId,
    bool minHovered,
    bool minPressed,
    bool maxHovered,
    bool maxPressed,
    bool clsHovered,
    bool clsPressed
) {
    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, focused);
    const keel::f32 barH = opts.height.value_or(ResolveHeaderBarHeight(theme, opts.size, focused));
    const keel::f32 visBarH = keel::max(
        1.0f,
        barH - ((opts.border.width > 0.0f && barH > 12.0f) ? cm.bottomMargin : 0.0f)
    );
    EmitControlsGroup(
        ctx, theme, opts, placement, maximized, focused,
        minBtnId, maxBtnId, clsBtnId,
        minHovered, minPressed, maxHovered, maxPressed, clsHovered, clsPressed,
        visBarH
    );
}

HeaderBarScope detail::HeaderBar::Open(
    Context& ctx,
    const HeaderBarOptions& opts,
    keel::CallSite loc
) {
    constexpr keel::u64 kMinimizeBtnSeed = keel::hash_args("guikit::HeaderBar::Minimize");
    constexpr keel::u64 kMaximizeBtnSeed = keel::hash_args("guikit::HeaderBar::Maximize");
    constexpr keel::u64 kCloseBtnSeed    = keel::hash_args("guikit::HeaderBar::Close");
    constexpr keel::u64 kTitleNodeSeed   = keel::hash_args("guikit::HeaderBar::Title");
    const Id id = ctx.MakeChildId(loc);
    const Id minBtnId(keel::hash_args(id.value, kMinimizeBtnSeed));
    const Id maxBtnId(keel::hash_args(id.value, kMaximizeBtnSeed));
    const Id clsBtnId(keel::hash_args(id.value, kCloseBtnSeed));
    const Id titleNodeId(keel::hash_args(id.value, kTitleNodeSeed));

    Node* node = ctx.CreateNode(NodeType::HeaderBar, id, opts.disabled);
    const UiTheme& theme = node->GetTheme(ctx.GetTheme());
    const bool activeDisabled = node->disabled;
    const WindowHostService& host = ctx.GetWindowHostService();

    const bool maximized = opts.maximizedOverride.has_value()
        ? *opts.maximizedOverride
        : ((opts.bindToWindow && host.isMaximized) ? host.isMaximized() : false);
    const bool focused = opts.focusedOverride.has_value()
        ? *opts.focusedOverride
        : ((opts.bindToWindow && host.isFocused) ? host.isFocused() : true);
    const WindowControlsPlacement placement = ResolveControlsPlacement(opts);
    const HeaderBarChromeMetrics cm = theme.Painter().GetHeaderBarMetrics(theme, focused);

    // Evaluate each window control button ONCE per frame (avoids double-click consumption)
    WinCtrlHit minHit{};
    WinCtrlHit maxHit{};
    WinCtrlHit clsHit{};
    if (placement != WindowControlsPlacement::None) {
        minHit = EvalWinCtrlBtn(ctx, minBtnId, ctx.GetPrevFrameBounds(minBtnId), activeDisabled);
        maxHit = EvalWinCtrlBtn(ctx, maxBtnId, ctx.GetPrevFrameBounds(maxBtnId), activeDisabled);
        clsHit = EvalWinCtrlBtn(ctx, clsBtnId, ctx.GetPrevFrameBounds(clsBtnId), activeDisabled);
        if (minHit.clicked && opts.bindToWindow && host.minimize) {
            host.minimize();
        }
        if (maxHit.clicked && opts.bindToWindow) {
            if (maximized) {
                if (host.restore) host.restore();
            } else {
                if (host.maximize) host.maximize();
            }
        }
        if (clsHit.clicked && opts.bindToWindow && host.requestClose) {
            host.requestClose();
        }
    }

    // Fallback interaction when OS does not perform native WM_NCHITTEST (e.g. Linux X11):
    // double-click on free caption space toggles maximize/restore; mouse-down initiates system move.
    const Rect prevBarRect = ctx.GetPrevFrameBounds(id);
    if (opts.bindToWindow && !activeDisabled && prevBarRect.w > 1.0f && prevBarRect.h > 1.0f) {
        const Vec2 mouse = ctx.GetMousePos();
        if (prevBarRect.Contains(mouse)) {
            const WindowHitRegion reg = ctx.ResolveWindowHitRegion(mouse);
            if (reg == WindowHitRegion::Caption) {
                if (opts.allowDoubleClickMaximize && ctx.IsMouseDoubleClicked()) {
                    if (ctx.HasOpenTransientOverlay()) {
                        ctx.DismissTransientOverlays();
                    }
                    if (maximized) {
                        if (host.restore) host.restore();
                    } else {
                        if (host.maximize) host.maximize();
                    }
                    ctx.ConsumeMouseClick();
                } else if (opts.allowDrag && ctx.IsMouseClicked() && host.startSystemMove) {
                    if (ctx.HasOpenTransientOverlay()) {
                        ctx.DismissTransientOverlays();
                    }
                    host.startSystemMove();
                    ctx.ConsumeMouseClick();
                }
            }
        }
    }

    const Color resolvedBorder = (opts.border.width > 0.0f || opts.border.color.HasAny())
        ? theme.ResolveColor(opts.border.color, false, false, activeDisabled, theme.palette.borderSubtle)
        : Color::Transparent();
    const bool drawBottomBorder = (opts.border.width > 0.0f && resolvedBorder.a > 0u);

    const bool insideCsdFrame = (ctx.GetActiveWindowFrameInsetDp() > 0.0f) ||
        (node->parent != nullptr && node->parent->GetSurfaceRole() == SurfaceRole::Window && node->parent->borderWidth > 0.0f);
    const keel::f32 rawTopOverlap = (opts.bindToWindow && !maximized && !insideCsdFrame && host.getTopFrameOverlapDp)
        ? keel::max(0.0f, host.getTopFrameOverlapDp())
        : 0.0f;
    const keel::f32 rootZoom = (ctx.GetRootZoom() > 0.01f) ? ctx.GetRootZoom() : 1.0f;
    const keel::f32 topOverlapDp = rawTopOverlap / rootZoom;
    const keel::f32 contentBarH = opts.height.value_or(ResolveHeaderBarHeight(theme, opts.size, focused));
    const keel::f32 bottomShelfDp = (drawBottomBorder && contentBarH > 12.0f) ? cm.bottomMargin : 0.0f;
    const keel::f32 barH = contentBarH + topOverlapDp;
    const keel::f32 gap = opts.gap.value_or(6.0f);
    Padding pad = opts.padding.value_or(Padding(
        cm.leftEdgePadding,
        0.0f,
        (placement == WindowControlsPlacement::Right ? cm.rightEdgePadding : cm.leftEdgePadding),
        0.0f
    ));
    pad.top += topOverlapDp;
    pad.bottom += bottomShelfDp;

    node->direction = FlexDirection::Row;
    node->widthMode = SizeMode::Stretch;
    node->heightMode = SizeMode::Fixed;
    node->fixedHeight = barH;
    node->align = Alignment::Center;
    node->gap = gap;
    node->padding = pad;
    node->clipChildren = true;
    node->uiSize = opts.size;
    node->active = focused;
    node->SetSurfaceRole(SurfaceRole::None);
    node->backgroundColor = Color::Transparent();
    node->borderColor = Color::Transparent();
    node->borderWidth = 0.0f;

    const bool explicitBg = opts.background.HasAny();
    node->explicitBg = explicitBg;
    const Color defaultBg = focused ? theme.palette.surfaceElevated : theme.palette.surface;
    const Color resolvedBg = opts.background.IsBackgroundEnabled(false)
        ? theme.ResolveColor(opts.background, false, false, activeDisabled, defaultBg)
        : defaultBg;

    // Resolve displayed title (fall back to host window title when empty and showWindowTitle is enabled)
    UiText resolvedTitle = opts.title;
    if (resolvedTitle.empty() && opts.showWindowTitle && opts.bindToWindow && host.getTitle) {
        const keel::String hostTitle = host.getTitle();
        if (!hostTitle.empty()) {
            resolvedTitle = UiText(ctx.AllocString(hostTitle.as_ref()));
        }
    }
    const UiText allocTitle = ctx.AllocText(resolvedTitle);
    const UiText allocSub = ctx.AllocText(opts.subtitle);
    const UiText allocCenter = ctx.AllocText(opts.centerText);
    const Icon allocIcon = ctx.AllocIcon(opts.icon);
    const Icon allocLogo = ctx.AllocIcon(opts.logo);

    const bool hasExtraCenter = !opts.centerTitle && !allocCenter.empty();

    const keel::f32 inheritedTopRadius = opts.border.radius.has_value()
        ? *opts.border.radius
        : ((!opts.bindToWindow && node->parent != nullptr && node->parent->cornerRadius > 0.5f)
            ? keel::max(0.0f, node->parent->cornerRadius - node->parent->borderWidth * 0.5f)
            : 0.0f);

    auto* renderPayload = ctx.AllocPayload<HeaderBarRenderPayload>(HeaderBarRenderPayload{
        .centeredTitle = hasExtraCenter ? allocCenter : allocTitle,
        .centeredSubtitle = hasExtraCenter ? UiText{} : allocSub,
        .centeredIcon = hasExtraCenter ? Icon{} : allocIcon,
        .centeredLogo = hasExtraCenter ? Icon{} : allocLogo,
        .logoHeight = opts.logoHeight,
        .logoAspect = opts.logoAspect,
        .centerTitle = opts.centerTitle || hasExtraCenter,
        .focused = focused,
        .explicitBg = explicitBg,
        .bgColor = resolvedBg,
        .drawBottomBorder = drawBottomBorder,
        .borderColor = resolvedBorder,
        .borderWidth = opts.border.width,
        .topRadius = inheritedTopRadius,
        .topOverlapDp = topOverlapDp,
        .bottomShelfDp = bottomShelfDp,
        .size = opts.size
    });
    node->SetPayload(renderPayload);
    node->renderFn = &RenderHeaderBarBackground;
    node->visualHash = keel::hash_args(
        barH,
        topOverlapDp,
        bottomShelfDp,
        resolvedBg.ToUint32(),
        explicitBg,
        resolvedBorder.ToUint32(),
        opts.border.width,
        inheritedTopRadius,
        opts.centerTitle,
        maximized,
        focused,
        cm.accentCaption,
        cm.titleColor.ToUint32(),
        keel::as<keel::u8>(placement),
        allocTitle.text,
        allocSub.text,
        allocCenter.text
    );

    if (opts.bindToWindow && opts.allowDrag) {
        ctx.RegisterWindowDragNode(id);
    }

    ctx.FinishContainer(node);

    // Emit left-edge window controls (macOS traffic-light placement) before title & user children
    if (placement == WindowControlsPlacement::Left) {
        EmitControlsGroup(
            ctx, theme, opts, placement, maximized, focused,
            minBtnId, maxBtnId, clsBtnId,
            minHit.hovered, minHit.pressed,
            maxHit.hovered, maxHit.pressed,
            clsHit.hovered, clsHit.pressed,
            contentBarH
        );
    }

    // Emit inline leading [Logo] [Icon] [Title] [Subtitle] block when not center-aligned
    if (!opts.centerTitle && (allocLogo.IsValid() || allocIcon.IsValid() || !allocTitle.empty() || !allocSub.empty())) {
        Node* titleNode = ctx.CreateNode(NodeType::Text, titleNodeId, activeDisabled);
        titleNode->widthMode = SizeMode::Fit;
        titleNode->heightMode = SizeMode::Fit;
        titleNode->uiSize = opts.size;
        auto* tp = ctx.AllocPayload<HeaderTitleBlockPayload>(HeaderTitleBlockPayload{
            .title = allocTitle,
            .subtitle = allocSub,
            .icon = allocIcon,
            .logo = allocLogo,
            .logoHeight = opts.logoHeight,
            .logoAspect = opts.logoAspect,
            .focused = focused,
            .size = opts.size
        });
        titleNode->SetPayload(tp);
        titleNode->widthIndependentHeight = 1u;
        titleNode->measureFn = &MeasureHeaderTitleBlock;
        titleNode->renderFn = &RenderHeaderTitleBlock;
        titleNode->visualHash = keel::hash_args(
            allocTitle.text,
            allocSub.text,
            focused,
            cm.titleColor.ToUint32(),
            allocIcon.IsValid(),
            allocLogo.IsValid(),
            keel::as<keel::u8>(allocLogo.GetType()),
            allocLogo.GetPath(),
            opts.logoHeight.value_or(0.0f),
            opts.logoAspect
        );
    }

    Response res{};
    res.id = id;
    res.rect = prevBarRect;
    res.hovered = prevBarRect.Contains(ctx.GetMousePos());
    res.ctx = &ctx;

    return HeaderBarScope(
        &ctx,
        node,
        res,
        opts,
        placement,
        maximized,
        focused,
        minHit.clicked,
        maxHit.clicked,
        clsHit.clicked,
        minBtnId,
        maxBtnId,
        clsBtnId,
        titleNodeId,
        minHit.hovered,
        minHit.pressed,
        maxHit.hovered,
        maxHit.pressed,
        clsHit.hovered,
        clsHit.pressed
    );
}

} // namespace guikit
