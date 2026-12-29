#include "guikit/display/text.hpp"
#include "guikit/context.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/rich_text.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/utf8.h"

namespace guikit {

namespace {

struct TextPayload {
    UiText label;
    TextOptions opts;
    mutable const ICanvas* cachedCanvas{nullptr};
    mutable keel::f32 cachedPrimaryWidth{-1.0f};
};

} // namespace

Response detail::Text::Run(
    Context& ctx,
    UiText label,
    const TextOptions& opts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = ctx.IsDisabled();

    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    }

    Node* node = ctx.CreateNode(NodeType::Text, id);
    auto* data = ctx.AllocPayload<TextPayload>();
    data->label = ctx.AllocText(label);
    data->opts = opts;

    // Inherit ambient cell/row typography when placed inside a compact row/cell container without explicit overrides
    if (const auto cellRole = node->GetCellTextRole();
        cellRole.has_value() &&
        opts.role == TextRole::BodyMedium &&
        label.size.px <= 0.0f &&
        label.size.preset.IsNone() &&
        !label.size.role.has_value()) {
        data->opts.role = *cellRole;
        data->label.size.preset = node->uiSize.IsNone() ? UiSize::Md : node->uiSize;
    }

    node->text = data->label.text;
    node->SetPayload(data);
    node->visualHash = keel::hash_args(data->opts.role, data->opts.variant, data->opts.align, data->label);
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        const auto* d = n->As<TextPayload>();
        if (!d) {
            return detail::Text::Measure(n->text, TextOptions{}, canvas, theme, availableWidth);
        }
        const Vec2 sz = detail::Text::Measure(d->label, d->opts, canvas, theme, availableWidth);
        if (canvas && !d->label.wrap.rich && !d->label.wrap.IsWordWrap() &&
            d->label.variants.empty() && d->label.text.find('\n') == keel::kInvalidIndex) {
            d->cachedCanvas = canvas;
            d->cachedPrimaryWidth = sz.x;
        } else {
            d->cachedCanvas = nullptr;
            d->cachedPrimaryWidth = -1.0f;
        }
        return sz;
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
        const auto* d = n->As<TextPayload>();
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
        if (d && d->cachedPrimaryWidth >= 0.0f &&
            d->cachedPrimaryWidth <= n->computedRect.w + kTextSubpixelTolerance &&
            !lbl.empty() && n->computedRect.w > 0.0f && n->computedRect.h > 0.0f) {
            const TextRole effectiveRole = (effOpts.role != TextRole::BodyMedium)
                ? effOpts.role
                : lbl.size.role.value_or(effOpts.role);
            const TypographyMetrics& m = theme.GetTypography(effectiveRole);
            const keel::f32 fontSize = (lbl.size.px > 0.0f)
                ? lbl.size.px
                : (lbl.size.preset != UiSize::None ? theme.ResolveFontSize(effectiveRole, lbl.size.preset) : m.fontSize);
            const keel::f32 lineHeight = (lbl.size.px > 0.0f || lbl.size.preset != UiSize::None)
                ? theme.GetLineHeight(fontSize)
                : m.lineHeight;
            const auto& pal = theme.palette;
            Color color;
            if (lbl.color.HasAny()) {
                const Color fallback = theme.GetTextColor(effOpts.variant);
                color = theme.ResolveTextStateColor(lbl.color).Resolve(
                    n->hovered,
                    false,
                    n->disabled,
                    fallback,
                    pal.textPrimary,
                    pal.textPrimary,
                    fallback.WithAlphaF(theme.disabledOpacity)
                );
            } else {
                color = theme.GetTextColor(effOpts.variant);
                if (n->disabled) {
                    color = color.WithAlphaF(theme.disabledOpacity);
                } else if (n->hovered) {
                    if (effOpts.variant == UiVariant::Default || effOpts.variant == UiVariant::Secondary ||
                        effOpts.variant == UiVariant::Muted || effOpts.variant == UiVariant::Ghost) {
                        color = pal.textPrimary;
                    } else {
                        color = (theme.mode == ThemeMode::Dark) ? color.Lighten(0.12f) : color.Darken(0.12f);
                    }
                }
            }
            keel::f32 alignFactor = 0.0f;
            if (effOpts.align == Alignment::Center) {
                alignFactor = 0.5f;
            } else if (effOpts.align == Alignment::End) {
                alignFactor = 1.0f;
            }
            const FontStyle roleFont = m.isMonospace ? FontStyle::Monospace : theme.DefaultFontStyle();
            const ICanvas::ScopedDefaultFont fontScope(&canvas, roleFont);
            const Rect bounds = n->computedRect;
            const Rect drawRect = (lbl.wrap.minLines > 1 && bounds.h > lineHeight + kTextSubpixelTolerance)
                ? Rect(bounds.x, bounds.y, bounds.w, lineHeight)
                : bounds;
            canvas.DrawDefaultTextBox(lbl.text, drawRect, fontSize, color, alignFactor, 0.5f);
            return;
        }
        detail::Text::Render(
            canvas,
            n->computedRect,
            lbl,
            effOpts,
            n->hovered,
            n->disabled,
            theme
        );
    };
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->align = opts.align;
    node->uiSize = UiSize::Md;
    node->widthIndependentHeight = data->label.wrap.IsWordWrap() ? 0u : 1u;
    node->widthMode = (opts.align != Alignment::Start || label.wrap.IsWordWrap())
        ? SizeMode::Stretch
        : SizeMode::Fit;
    node->heightMode = SizeMode::Fit;

    ctx.AdaptChildToContainer(node);

    return res;
}

Vec2 detail::Text::Measure(
    const UiText& label,
    const TextOptions& opts,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 availableWidth
) {
    if (!label.HasContentOrReserve()) {
        return {0.0f, 0.0f};
    }
    const TextRole effectiveRole = (opts.role != TextRole::BodyMedium)
        ? opts.role
        : label.size.role.value_or(opts.role);
    const TypographyMetrics& m = theme.GetTypography(effectiveRole);
    const keel::f32 fontSize = (label.size.px > 0.0f)
        ? label.size.px
        : (label.size.preset != UiSize::None ? theme.ResolveFontSize(effectiveRole, label.size.preset) : m.fontSize);
    const keel::f32 lineHeight = (label.size.px > 0.0f || label.size.preset != UiSize::None)
        ? theme.GetLineHeight(fontSize)
        : m.lineHeight;

    const FontStyle roleFont = m.isMonospace ? FontStyle::Monospace : theme.DefaultFontStyle();
    const ICanvas::ScopedDefaultFont fontScope(canvas, roleFont);

    keel::f32 w = 0.0f;
    keel::f32 measuredPrimaryH = 0.0f;
    if (label.wrap.rich) {
        w = TextUtil::MeasureUiTextWidth(label, fontSize, canvas);
    } else {
        auto measureSingleLine = [&](keel::StringRef sv) -> Vec2 {
            if (sv.empty()) {
                return {0.0f, 0.0f};
            }
            if (canvas) {
                return canvas->MeasureDefaultText(sv, fontSize);
            }
            const keel::f32 estW = keel::as<keel::f32>(keel::utf8_codepoint_count(sv)) *
                (fontSize * (m.isMonospace ? kMonospaceCharAdvanceRatio : kDefaultCharAdvanceRatio));
            return {estW, lineHeight};
        };

        const Vec2 primaryDims = measureSingleLine(label.text);
        w = primaryDims.x;
        measuredPrimaryH = primaryDims.y;
        for (keel::StringRef var : label.variants) {
            w = keel::max(w, measureSingleLine(var).x);
        }
    }

    keel::f32 h = TextUtil::MeasureUiTextHeight(label, availableWidth, fontSize, lineHeight, canvas, theme);
    if (canvas && !label.text.empty() && !label.wrap.IsWordWrap() && label.wrap.minLines <= 1 && !label.wrap.rich) {
        h = keel::max(h, measuredPrimaryH);
    }
    return {w, h};
}

Vec2 detail::Text::Measure(
    const UiText& label,
    const TextOptions& opts,
    ICanvas* canvas,
    keel::f32 availableWidth
) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(label, opts, canvas, defaultTheme, availableWidth);
}

void detail::Text::Render(
    ICanvas& canvas,
    Rect bounds,
    const UiText& label,
    const TextOptions& opts,
    bool hovered,
    bool disabled,
    const UiTheme& theme
) {
    if (label.empty() || bounds.w <= 0.0f || bounds.h <= 0.0f) {
        return;
    }
    const TextRole effectiveRole = (opts.role != TextRole::BodyMedium)
        ? opts.role
        : label.size.role.value_or(opts.role);
    const TypographyMetrics& m = theme.GetTypography(effectiveRole);
    const keel::f32 fontSize = (label.size.px > 0.0f)
        ? label.size.px
        : (label.size.preset != UiSize::None ? theme.ResolveFontSize(effectiveRole, label.size.preset) : m.fontSize);
    const keel::f32 lineHeight = (label.size.px > 0.0f || label.size.preset != UiSize::None)
        ? theme.GetLineHeight(fontSize)
        : m.lineHeight;
    const auto& pal = theme.palette;

    Color color;
    if (label.color.HasAny()) {
        const Color fallback = theme.GetTextColor(opts.variant);
        color = theme.ResolveTextStateColor(label.color).Resolve(
            hovered,
            false,
            disabled,
            fallback,
            pal.textPrimary,
            pal.textPrimary,
            fallback.WithAlphaF(theme.disabledOpacity)
        );
    } else {
        color = theme.GetTextColor(opts.variant);
        if (disabled) {
            color = color.WithAlphaF(theme.disabledOpacity);
        } else if (hovered) {
            if (opts.variant == UiVariant::Default || opts.variant == UiVariant::Secondary || opts.variant == UiVariant::Muted || opts.variant == UiVariant::Ghost) {
                color = pal.textPrimary;
            } else {
                color = (theme.mode == ThemeMode::Dark) ? color.Lighten(0.12f) : color.Darken(0.12f);
            }
        }
    }

    keel::f32 alignFactor = 0.0f;
    if (opts.align == Alignment::Center) {
        alignFactor = 0.5f;
    } else if (opts.align == Alignment::End) {
        alignFactor = 1.0f;
    }

    const FontStyle roleFont = m.isMonospace ? FontStyle::Monospace : theme.DefaultFontStyle();
    const ICanvas::ScopedDefaultFont fontScope(&canvas, roleFont);

    if (label.wrap.rich) {
        const keel::f32 baseLh = canvas.GetLineHeight(fontSize);
        const keel::f32 lhScale = (baseLh > 0.0f) ? (lineHeight / baseLh) : 1.0f;
        const keel::f32 effAvailW = label.wrap.IsWordWrap() ? bounds.w : 100000.0f;
        auto flow = GetOrBuildRichTextFlow(
            &canvas,
            label.text,
            effAvailW,
            fontSize,
            fontSize * 0.92f,
            lhScale,
            theme,
            1.0f,
            roleFont,
            label.wrap.IsWordWrap() ? opts.align : Alignment::Start
        );
        keel::f32 drawY = bounds.y;
        if (!label.wrap.IsWordWrap() && bounds.h > flow->height + kTextSubpixelTolerance) {
            drawY += (bounds.h - flow->height) * 0.5f;
        }
        keel::f32 drawX = bounds.x;
        if (!label.wrap.IsWordWrap() && opts.align != Alignment::Start) {
            drawX += (bounds.w - flow->width) * alignFactor;
        }
        const bool needsClip = (!label.wrap.IsWordWrap() && flow->width > bounds.w + kTextSubpixelTolerance) ||
                               (label.wrap.maxLines > 0 && flow->height > bounds.h + kTextSubpixelTolerance);
        if (needsClip) {
            canvas.PushClip(bounds);
        }
        RenderInlineFlowLayout(canvas, *flow, {drawX, drawY}, {drawX, drawY}, color, keel::kNullOpt, keel::kNullOpt, theme);
        if (needsClip) {
            canvas.PopClip();
        }
        return;
    }

    TextUtil::DrawUiText(canvas, label, bounds, fontSize, lineHeight, color, alignFactor, 0.5f, theme);
}

} // namespace guikit
