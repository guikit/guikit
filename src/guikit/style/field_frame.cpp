#include "guikit/style/field_frame.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/style/style_painter.hpp"

namespace guikit {

namespace {

void DrawFieldFrameLayer(
    ICanvas& canvas,
    const UiTheme& theme,
    const FieldFrameParams& p,
    FramePaintLayer layer
) {
    if (p.rect.w <= 0.0f || p.rect.h <= 0.0f) return;

    const auto& pal = theme.palette;
    const bool isActive = p.focused || p.active;
    const bool hasStatus = (p.status != UiVariant::Default);
    const Color statusCol = hasStatus ? theme.GetSemanticAccent(p.status) : pal.focusRing;

    const bool hasBg = p.background.IsBackgroundEnabled(p.style != FieldStyle::Borderless);
    Color baseFill = (p.defaultBgOverride.a > 0u) ? p.defaultBgOverride : pal.inputBackground;
    if (p.style == FieldStyle::Filled) {
        baseFill = (p.hovered && !p.disabled) ? pal.surfaceActive : pal.surfaceHover;
    } else if (p.style == FieldStyle::Borderless) {
        baseFill = (p.hovered && !p.disabled) ? pal.surfaceHover.WithAlphaF(0.45f) : Color::Transparent();
    } else if (p.hovered && !p.disabled && p.defaultBgOverride.a == 0u &&
               theme.Painter().GetChromeMetrics(theme).fieldHoverSurfaceFill) {
        baseFill = pal.surface;
    }

    Color boxBg = hasBg ? baseFill : Color::Transparent();
    Color boxBorder = pal.inputBorder;
    keel::f32 strokeW = (p.border.width > 0.0f) ? p.border.width : p.defaultStrokeWidth;

    if (p.style == FieldStyle::Borderless && p.border.width <= 0.0f && !p.border.color.HasAny()) {
        if (isActive && !p.disabled) {
            boxBorder = hasStatus ? statusCol : pal.focusRing;
            strokeW = 1.0f;
        } else if (hasStatus && !p.disabled) {
            boxBorder = statusCol;
            strokeW = 1.0f;
        } else {
            boxBorder = Color::Transparent();
            strokeW = 0.0f;
        }
    } else if (p.style == FieldStyle::Filled && p.border.width <= 0.0f && !p.border.color.HasAny()) {
        if (isActive && !p.disabled) {
            boxBorder = hasStatus ? statusCol : pal.focusRing;
            strokeW = 1.5f;
        } else if (hasStatus && !p.disabled) {
            boxBorder = statusCol;
            strokeW = 1.0f;
        } else if (p.hovered && !p.disabled) {
            boxBorder = pal.borderHover;
            strokeW = 1.0f;
        } else {
            boxBorder = Color::Transparent();
            strokeW = 0.0f;
        }
    } else {
        if (isActive && !p.disabled) {
            boxBorder = hasStatus ? statusCol : pal.focusRing;
            if (strokeW > 0.0f) {
                strokeW = keel::max(strokeW + 0.5f, theme.focusRingWidth);
            }
        } else if (hasStatus && !p.disabled) {
            boxBorder = statusCol;
        } else if (p.hovered && !p.disabled) {
            boxBorder = pal.borderHover;
        }
    }

    if (p.disabled) {
        boxBg = boxBg.WithAlphaF(theme.disabledOpacity);
        boxBorder = boxBorder.WithAlphaF(theme.disabledOpacity);
    }

    if (hasBg && p.background.HasAny()) {
        if (!p.background.IsSurface()) {
            boxBg = theme.ResolveColor(p.background, p.hovered, isActive, p.disabled, boxBg);
        } else if (p.background.HasAlphaScale()) {
            boxBg = boxBg.ScaleAlpha(p.background.alphaScale);
        }
    }
    if (p.border.color.HasAny()) {
        boxBorder = theme.ResolveColor(p.border.color, p.hovered, isActive, p.disabled, boxBorder);
        if (p.border.color.IsNone()) {
            strokeW = 0.0f;
        }
    }

    const keel::f32 radius = p.border.radius.has_value() ? *p.border.radius : p.defaultRadius;
    const bool isBorderless =
        ((p.style == FieldStyle::Borderless) && !p.border.color.HasAny() && (p.border.width <= 0.0f)) ||
        p.border.color.IsNone();

    theme.Painter().DrawFrame(canvas, theme, FrameKind::Input, FramePaintParams{
        .rect = p.rect,
        .radius = radius,
        .explicitRadius = p.border.radius.has_value(),
        .bg = boxBg,
        .border = boxBorder,
        .borderWidth = strokeW,
        .explicitBorder = p.border.HasExplicitStroke(),
        .borderless = isBorderless,
        .hovered = p.hovered,
        .active = p.active,
        .focused = p.focused,
        .disabled = p.disabled,
        .accent = hasStatus ? statusCol : pal.focusRing,
        .hasStatusAccent = hasStatus && !p.disabled,
        .layer = layer,
        .multilineWell = p.multilineWell
    });
}

} // namespace

Color FieldFrame::ResolveAccent(
    const UiTheme& theme,
    UiVariant status,
    bool disabled
) noexcept {
    const Color base = (status == UiVariant::Default || status == UiVariant::Primary)
        ? theme.palette.accent
        : theme.GetSemanticAccent(status);
    return disabled ? base.WithAlphaF(theme.disabledOpacity) : base;
}

void FieldFrame::Draw(
    ICanvas& canvas,
    const UiTheme& theme,
    const FieldFrameParams& p
) {
    DrawFieldFrameLayer(canvas, theme, p, FramePaintLayer::All);
}

void FieldFrame::DrawBackground(
    ICanvas& canvas,
    const UiTheme& theme,
    const FieldFrameParams& p
) {
    DrawFieldFrameLayer(canvas, theme, p, FramePaintLayer::Background);
}

void FieldFrame::DrawBorder(
    ICanvas& canvas,
    const UiTheme& theme,
    const FieldFrameParams& p
) {
    DrawFieldFrameLayer(canvas, theme, p, FramePaintLayer::Border);
}

keel::f32 FieldFrame::ResolveContentInset(
    const UiTheme& theme,
    FieldStyle style,
    const Border& border,
    const ICanvas* canvas
) noexcept {
    const bool isBorderless =
        ((style == FieldStyle::Borderless) && !border.color.HasAny() && (border.width <= 0.0f)) ||
        border.color.IsNone();
    if (isBorderless) {
        return 0.0f;
    }
    const bool roundedOverride = border.radius.has_value() && (*border.radius > 0.01f);
    const keel::f32 bevelInset = roundedOverride
        ? 0.0f
        : theme.Painter().GetChromeMetrics(theme).frameBevelInset;
    const keel::f32 strokeW = (border.width > 0.0f) ? border.width : 1.0f;
    if (canvas != nullptr) {
        const PixelGrid pg = PixelGrid::From(*canvas);
        const keel::i32 bevelPx = (bevelInset > 1.0f)
            ? (pg.UnitStepPx() * keel::round_i32(bevelInset))
            : 0;
        const keel::i32 strokePx = pg.StrokePx(strokeW);
        return pg.PxToDp(keel::max(bevelPx, strokePx));
    }
    return keel::max(keel::max(1.0f, bevelInset), strokeW);
}

keel::f32 FieldFrame::ResolveEffectiveRadius(
    const UiTheme& theme,
    FieldStyle style,
    const Border& border,
    keel::f32 defaultRadius
) noexcept {
    keel::discard(style);
    const keel::f32 radius = border.radius.has_value() ? *border.radius : defaultRadius;
    const bool roundedOverride = border.radius.has_value() && (*border.radius > 0.01f);
    if (!roundedOverride && theme.Painter().GetChromeMetrics(theme).frameBevelInset > 1.0f) {
        return 0.0f;
    }
    return keel::max(0.0f, radius);
}

keel::f32 FieldFrame::DrawTrigger(
    ICanvas& canvas,
    const UiTheme& theme,
    Rect fieldRect,
    const Icon& icon,
    keel::f32 paddingX,
    keel::f32 iconSize,
    keel::f32 cornerRadius,
    bool explicitRadius,
    bool hovered,
    bool pressed,
    bool active,
    bool disabled,
    bool showHoverPill,
    Color fallbackIconCol
) {
    return theme.Painter().DrawFieldButton(canvas, theme, FieldButtonPaintParams{
        .fieldRect = fieldRect,
        .icon = icon,
        .paddingX = paddingX,
        .iconSize = iconSize,
        .cornerRadius = cornerRadius,
        .explicitRadius = explicitRadius,
        .hovered = hovered,
        .pressed = pressed,
        .active = active,
        .disabled = disabled,
        .showHoverPill = showHoverPill,
        .fallbackIconColor = fallbackIconCol
    });
}

} // namespace guikit
