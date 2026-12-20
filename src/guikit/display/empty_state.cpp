#include "guikit/display/empty_state.hpp"

#include "guikit/actions/button.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/display/text.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/hash.h"
#include "keel/math.h"

namespace guikit {

namespace {

struct EmptyStateIconPayload {
    Icon icon{};
    UiSize size{UiSize::Sm};
};

} // namespace

Response detail::EmptyState::Run(
    Context& ctx,
    const EmptyStateOptions& opts,
    keel::SourceLocation loc
) {
    ContainerScope col = guikit::Column(ctx, {
        .gap = 6.0f,
        .padding = opts.padding,
        .align = Alignment::Center,
        .justify = Justify::Center,
        .width = opts.width,
        .height = opts.height
    }, loc);

    if (col) {
        if (opts.icon.IsValid()) {
            const Id iconId = ctx.MakeChildId(loc);
            Node* iconNode = ctx.CreateNode(NodeType::Element, iconId, ctx.IsDisabled());
            auto* iconData = ctx.AllocPayload<EmptyStateIconPayload>();
            iconData->icon = opts.icon;
            iconData->size = opts.size;
            const keel::f32 iconPx = ctx.GetTheme().GetMetrics(opts.size).iconSize * 1.5f;
            iconNode->widthMode = SizeMode::Fixed;
            iconNode->heightMode = SizeMode::Fixed;
            iconNode->fixedWidth = iconPx;
            iconNode->fixedHeight = iconPx;
            iconNode->SetPayload(iconData);
            iconNode->visualHash = keel::hash_args(iconData->icon, iconPx);
            iconNode->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
                const auto* d = n->As<EmptyStateIconPayload>();
                if (!d || !d->icon.IsValid()) {
                    return;
                }
                Color color = theme.GetTextColor(UiVariant::Muted);
                if (n->disabled) {
                    color = color.WithAlphaF(theme.disabledOpacity);
                }
                d->icon.Draw(canvas, n->computedRect, color);
            };
        }

        if (!opts.title.empty()) {
            UiText titleText = opts.title;
            if (!titleText.wrap.IsWordWrap() && !titleText.wrap.rich) {
                titleText.wrap = TextWrap::Word();
            }
            keel::discard(guikit::Text(ctx, titleText, {
                .role = TextRole::LabelMedium,
                .variant = UiVariant::Muted,
                .align = Alignment::Center
            }));
        }

        if (!opts.description.empty()) {
            UiText descText = opts.description;
            if (!descText.wrap.IsWordWrap() && !descText.wrap.rich) {
                descText.wrap = TextWrap::Word();
            }
            keel::discard(guikit::Text(ctx, descText, {
                .role = TextRole::BodySmall,
                .variant = UiVariant::Muted,
                .align = Alignment::Center
            }));
        }

        if (!opts.actionLabel.empty() && opts.onAction) {
            if (guikit::Button(ctx, {
                .text = opts.actionLabel,
                .size = opts.size,
                .variant = opts.actionVariant
            })) {
                opts.onAction();
            }
        }
    }

    return col.GetResponse();
}

void detail::EmptyState::Paint(
    ICanvas& canvas,
    Rect bounds,
    const UiTheme& theme,
    const UiText& text,
    bool disabled
) {
    if (text.empty()) {
        return;
    }

    const Rect inner(
        bounds.x + 16.0f,
        bounds.y + 8.0f,
        keel::max(0.0f, bounds.w - 32.0f),
        keel::max(0.0f, bounds.h - 16.0f)
    );
    if (inner.w <= 4.0f || inner.h <= 4.0f) {
        return;
    }

    UiText wrapped = text;
    if (!wrapped.wrap.IsWordWrap() && !wrapped.wrap.rich) {
        wrapped.wrap = TextWrap::Word();
    }

    const TextRole effectiveRole = wrapped.size.role.value_or(TextRole::LabelMedium);
    const TypographyMetrics& m = theme.GetTypography(effectiveRole);
    const keel::f32 fontSize = (wrapped.size.px > 0.0f)
        ? wrapped.size.px
        : (wrapped.size.preset != UiSize::None ? theme.ResolveFontSize(effectiveRole, wrapped.size.preset) : m.fontSize);
    const keel::f32 lineHeight = (wrapped.size.px > 0.0f || wrapped.size.preset != UiSize::None)
        ? theme.GetLineHeight(fontSize)
        : m.lineHeight;
    const Color color = theme.ResolveTextColor(wrapped, theme.GetTextColor(UiVariant::Muted), disabled);

    const keel::f32 measuredH = TextUtil::MeasureUiTextHeight(wrapped, inner.w, fontSize, lineHeight, &canvas, &theme);
    const keel::f32 blockH = keel::min(inner.h, keel::max(lineHeight, measuredH));
    const Rect centeredRect(
        inner.x,
        inner.y + keel::max(0.0f, (inner.h - blockH) * 0.5f),
        inner.w,
        blockH
    );

    TextUtil::DrawUiText(canvas, wrapped, centeredRect, fontSize, lineHeight, color, 0.5f, 0.5f, &theme);
}

} // namespace guikit
