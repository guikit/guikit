#include "guikit/display/image.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/math.h"

namespace guikit {

namespace detail {
struct ImagePayload {
    enum class SourceKind : keel::u8 {
        AssetOrFile = 0,
        Pixels      = 1,
        Texture     = 2
    };
    SourceKind kind{SourceKind::AssetOrFile};
    keel::StringRef source{};
    PixelRef pixels{};
    keel::u64 textureId{0};
    Vec2 explicitNaturalSize{0.0f, 0.0f};
    ImageOptions opts{};
    mutable ICanvas* lastCanvas{nullptr};
};
} // namespace detail
using detail::ImagePayload;

namespace {

constexpr keel::f32 kDefaultFallbackWidth = 240.0f;
constexpr keel::f32 kDefaultFallbackHeight = 140.0f;

Vec2 ResolveNaturalImageSize(keel::StringRef source, ICanvas* canvas) noexcept {
    if (canvas && !source.empty()) {
        const Vec2 sz = canvas->GetImageSize(source);
        if (sz.x > 0.0f && sz.y > 0.0f) {
            return sz;
        }
    }
    return {kDefaultFallbackWidth, kDefaultFallbackHeight};
}

Vec2 ResolvePayloadNaturalSize(const ImagePayload& p, ICanvas* canvas) noexcept {
    if (p.kind == ImagePayload::SourceKind::Pixels) {
        if (!p.pixels.Empty()) {
            return {keel::as<keel::f32>(p.pixels.Width()), keel::as<keel::f32>(p.pixels.Height())};
        }
        return {kDefaultFallbackWidth, kDefaultFallbackHeight};
    }
    if (p.kind == ImagePayload::SourceKind::Texture) {
        if (p.explicitNaturalSize.x > 0.0f && p.explicitNaturalSize.y > 0.0f) {
            return p.explicitNaturalSize;
        }
        return {kDefaultFallbackWidth, kDefaultFallbackHeight};
    }
    return ResolveNaturalImageSize(p.source, canvas);
}

keel::u64 HashImagePixelsFast(keel::ArrayRef<keel::u32> px, keel::usize count, keel::u64 hash) noexcept {
    constexpr keel::u64 kMul = 0x9E3779B97F4A7C15ull;
    const keel::usize n = keel::min(count, px.size());
    keel::usize i = 0;
    for (; i + 1 < n; i += 2) {
        const keel::u64 w = keel::as<keel::u64>(px[i]) | (keel::as<keel::u64>(px[i + 1]) << 32);
        hash = (hash ^ w) * kMul;
        hash ^= hash >> 29;
    }
    if (i < n) {
        hash = (hash ^ px[i]) * kMul;
        hash ^= hash >> 29;
    }
    return hash;
}

void RenderImageBoxImpl(
    ICanvas& canvas,
    Rect bounds,
    Vec2 naturalSize,
    ImagePayload::SourceKind kind,
    keel::StringRef source,
    PixelRef pixels,
    keel::u64 textureId,
    const ImageOptions& opts,
    UiSize size,
    bool hovered,
    bool disabled,
    const UiTheme& theme
) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) return;

    const ComponentMetrics& cm = theme.GetMetrics(size);
    const Rect box = bounds;

    const keel::f32 rad = opts.border.radius.has_value() ? *opts.border.radius : cm.cornerRadius;
    if (opts.checkerboard) {
        detail::Image::DrawCheckerboard(canvas, box, rad, theme);
    } else if (opts.background.IsBackgroundEnabled(false)) {
        const Color defaultBg = disabled ? theme.palette.surfaceElevated.WithAlphaF(theme.disabledOpacity) : theme.palette.surfaceElevated;
        const Color bg = (!opts.background.HasAny())
            ? defaultBg
            : (opts.background.IsSurface()
                ? defaultBg.ScaleAlpha(opts.background.alphaScale)
                : theme.ResolveColor(opts.background, hovered, false, disabled, defaultBg));
        canvas.DrawRoundRect(box, rad, bg);
    }

    const keel::f32 ax = (opts.alignX == Alignment::End) ? 1.0f : ((opts.alignX == Alignment::Center) ? 0.5f : 0.0f);
    const keel::f32 ay = (opts.alignY == Alignment::End) ? 1.0f : ((opts.alignY == Alignment::Center) ? 0.5f : 0.0f);
    const Rect fitted = ComputeBoxFit(opts.fit, naturalSize, box, ax, ay);

    const bool needsClip = (opts.fit == ObjectFit::Cover || opts.fit == ObjectFit::Original ||
                            fitted.w > box.w + 0.5f || fitted.h > box.h + 0.5f);
    if (needsClip) {
        canvas.PushClip(box);
    }

    const keel::u8 effAlpha = disabled ? keel::as<keel::u8>(opts.opacity / 2) : opts.opacity;
    const keel::f32 imgRad = (keel::abs(fitted.w - box.w) < 1.5f && keel::abs(fitted.h - box.h) < 1.5f) ? rad : 0.0f;

    bool drawn = false;
    if (kind == ImagePayload::SourceKind::Pixels) {
        if (!pixels.Empty()) {
            drawn = canvas.DrawPixels(pixels, fitted, imgRad, effAlpha);
        }
    } else if (kind == ImagePayload::SourceKind::Texture) {
        if (textureId != 0 && effAlpha > 0) {
            Color tint(255, 255, 255, effAlpha);
            if (opts.color.HasAny()) {
                tint = theme.ResolveColor(opts.color, hovered, false, disabled, tint);
                tint.a = keel::as<keel::u8>((keel::as<keel::u32>(tint.a) * effAlpha) / 255u);
            }
            canvas.DrawTexture(textureId, fitted, keel::kNullOpt, tint);
            drawn = true;
        }
    } else {
        drawn = canvas.DrawImage(source, fitted, imgRad, effAlpha);
    }

    if (needsClip) {
        canvas.PopClip();
    }

    if (!drawn) {
        const Color defaultBg = disabled ? theme.palette.surfaceElevated.WithAlphaF(theme.disabledOpacity) : theme.palette.surfaceElevated;
        const Color bg = (!opts.background.HasAny())
            ? defaultBg
            : (opts.background.IsSurface()
                ? defaultBg.ScaleAlpha(opts.background.alphaScale)
                : theme.ResolveColor(opts.background, hovered, false, disabled, defaultBg));
        const Color border = theme.palette.borderSubtle;
        const PixelGrid pg = PixelGrid::From(canvas);
        canvas.DrawRoundRect(pg.SnapRect(box), rad, bg, disabled ? border.WithAlphaF(theme.disabledOpacity) : border, pg.UnitStepDp());

        const keel::f32 fs = cm.companionFontSize;
        keel::StringRef fallbackText = !opts.alt.empty() ? opts.alt.text : (!source.empty() ? source : keel::StringRef("Image Placeholder"));
        canvas.DrawTextBox(fallbackText, box.Inset(cm.paddingX), fs, disabled ? theme.palette.textDisabled : theme.palette.textMuted, 0.5f, 0.5f);
    }

    if (opts.border.width > 0.0f) {
        Color bCol = disabled ? theme.palette.borderSubtle.WithAlphaF(theme.disabledOpacity) : theme.palette.borderSubtle;
        if (opts.border.color.HasAny()) {
            bCol = theme.ResolveColor(opts.border.color, hovered, false, disabled, bCol);
        }
        const PixelGrid pg = PixelGrid::From(canvas);
        canvas.DrawRoundRect(pg.SnapRect(box), rad, Color::Transparent(), bCol, pg.StrokeDp(opts.border.width));
    }
}

ControlSpec EffectiveImageControl(const ImageOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const ComponentMetrics& m = theme.GetMetrics(size);
    const InputFieldMetrics& inputMetrics = theme.GetInputField(size);
    ControlSpec ctrl = Control::FromOptions(
        opts,
        SizeMode::Fit,
        SizeMode::Fit,
        ElementLayout::Stacked,
        inputMetrics.labelGap,
        inputMetrics.descGap,
        m.paddingX
    );
    if (!ctrl.minHeight.has_value() && ctrl.height.IsFixed()) {
        ctrl.minHeight = ctrl.height.Dp();
    }
    return ctrl;
}

Vec2 ComputeControlBoxSize(
    Vec2 naturalSize,
    const ImageOptions& opts,
    keel::f32 availableWidth
) noexcept {
    const keel::f32 natW = keel::max(1.0f, naturalSize.x);
    const keel::f32 natH = keel::max(1.0f, naturalSize.y);
    const keel::f32 aspect = natW / natH;

    keel::f32 ctrlW = natW;
    if (opts.width.IsFixed()) {
        ctrlW = opts.width.Dp();
    } else if (opts.width.ResolveMode(SizeMode::Fit) == SizeMode::Stretch && availableWidth > 0.0f) {
        ctrlW = availableWidth;
    }
    if (availableWidth > 0.0f) {
        ctrlW = keel::min(ctrlW, availableWidth);
    }

    keel::f32 ctrlH = natH;
    if (opts.height.IsFixed()) {
        ctrlH = opts.height.Dp();
    } else if (opts.fit == ObjectFit::Original) {
        ctrlH = natH;
    } else if (aspect > 0.0f) {
        ctrlH = ctrlW / aspect;
    }

    if (opts.maxHeight.has_value() && *opts.maxHeight > 0.0f) {
        ctrlH = keel::min(ctrlH, *opts.maxHeight);
    }

    return { keel::max(1.0f, ctrlW), keel::max(1.0f, ctrlH) };
}

Response RunImageCommon(
    Context& ctx,
    ImagePayload::SourceKind kind,
    keel::StringRef source,
    PixelRef pixels,
    keel::u64 textureId,
    Vec2 explicitNaturalSize,
    const ImageOptions& opts,
    keel::SourceLocation loc
) {
    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiSize activeSize = opts.size;
    const UiTheme& theme = ctx.GetTheme();

    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    }

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    ImageOptions optsCopy = opts;
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Fit);
    }

    const ControlSpec ctrl = EffectiveImageControl(optsCopy, activeSize, theme);
    Node* node = ctx.CreateNode(NodeType::Image, id);
    auto* payload = ctx.AllocPayload<ImagePayload>();
    payload->kind = kind;
    payload->source = ctx.AllocString(source);
    payload->pixels = pixels;
    payload->textureId = textureId;
    payload->explicitNaturalSize = explicitNaturalSize;
    payload->opts = optsCopy;
    payload->opts.alt = ctx.AllocText(optsCopy.alt);
    payload->opts.tooltip = ctx.AllocText(optsCopy.tooltip);
    payload->lastCanvas = ctx.GetCanvas();
    node->text = !payload->source.empty() ? payload->source : payload->opts.alt.text;
    node->SetPayload(payload);

    keel::u64 contentKey = keel::hash_args(payload->source);
    if (kind == ImagePayload::SourceKind::Pixels) {
        contentKey = keel::hash_args(pixels.Width(), pixels.Height(), optsCopy.contentVersion);
        if (optsCopy.contentVersion == 0 && !pixels.Empty()) {
            contentKey = HashImagePixelsFast(pixels.Flat(), pixels.Size(), contentKey);
        }
    } else if (kind == ImagePayload::SourceKind::Texture) {
        contentKey = keel::hash_args(textureId, explicitNaturalSize.x, explicitNaturalSize.y, optsCopy.contentVersion);
    }

    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(kind),
        contentKey,
        payload->opts.alt,
        optsCopy.color,
        optsCopy.background,
        optsCopy.border,
        keel::as<keel::u8>(optsCopy.fit),
        keel::as<keel::u8>(optsCopy.alignX),
        keel::as<keel::u8>(optsCopy.alignY),
        optsCopy.width,
        optsCopy.height,
        optsCopy.minWidth.value_or(0.0f),
        optsCopy.maxWidth.value_or(0.0f),
        optsCopy.minHeight.value_or(0.0f),
        optsCopy.maxHeight.value_or(0.0f),
        optsCopy.checkerboard,
        optsCopy.opacity,
        activeSize,
        effectiveDisabled
    );

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& th) noexcept -> Vec2 {
        const auto* p = n->As<ImagePayload>();
        if (!p) return {0.0f, 0.0f};
        if (canvas) {
            p->lastCanvas = canvas;
        }
        ImageOptions effOpts = p->opts;
        if (n->widthMode == SizeMode::Stretch && !effOpts.width.IsFixed()) {
            effOpts.width = SizeMode::Stretch;
        }
        const Vec2 natSz = ResolvePayloadNaturalSize(*p, canvas ? canvas : p->lastCanvas);
        const Vec2 ctrlSize = ComputeControlBoxSize(natSz, effOpts, availableWidth);
        const ControlSpec cs = EffectiveImageControl(effOpts, n->uiSize, th);
        return Control::Measure(ctrlSize, cs, th);
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
        const auto* p = n->As<ImagePayload>();
        if (!p) return;
        const Vec2 natSz = ResolvePayloadNaturalSize(*p, &canvas);
        RenderImageBoxImpl(canvas, n->computedRect, natSz, p->kind, p->source, p->pixels, p->textureId, p->opts, n->uiSize, n->hovered, n->disabled, th);
    };

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;

    Control::SetupNode(ctx, node, ctrl);
    node->minHeight = keel::max(
        node->minHeight,
        ctrl.height.IsFixed() ? ctrl.height.Dp() : theme.GetMetrics(activeSize).defaultHeight
    );
    if ((!node->parent || node->parent->type != NodeType::Element) &&
        optsCopy.height.ResolveMode(SizeMode::Fit) == SizeMode::Fit &&
        node->heightMode == SizeMode::Stretch) {
        node->heightMode = SizeMode::Fit;
    }

    return res;
}

} // namespace

Response detail::Image::Run(
    Context& ctx,
    keel::StringRef source,
    const ImageOptions& opts,
    keel::SourceLocation loc
) {
    return RunImageCommon(ctx, ImagePayload::SourceKind::AssetOrFile, source, PixelRef{}, 0, {0.0f, 0.0f}, opts, loc);
}

Response detail::Image::RunPixels(
    Context& ctx,
    PixelRef pixels,
    const ImageOptions& opts,
    keel::SourceLocation loc
) {
    return RunImageCommon(ctx, ImagePayload::SourceKind::Pixels, {}, pixels, 0, {0.0f, 0.0f}, opts, loc);
}

Response detail::Image::RunTexture(
    Context& ctx,
    keel::u64 textureId,
    Vec2 naturalSize,
    const ImageOptions& opts,
    keel::SourceLocation loc
) {
    return RunImageCommon(ctx, ImagePayload::SourceKind::Texture, {}, PixelRef{}, textureId, naturalSize, opts, loc);
}

Vec2 detail::Image::Measure(
    keel::StringRef source,
    const ImageOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 availableWidth
) {
    const Vec2 naturalSize = ResolveNaturalImageSize(source, canvas);
    const Vec2 ctrlSize = ComputeControlBoxSize(naturalSize, opts, availableWidth);
    const ControlSpec ctrl = EffectiveImageControl(opts, size, theme);
    return Control::Measure(ctrlSize, ctrl, theme);
}

Vec2 detail::Image::Measure(
    keel::StringRef source,
    const ImageOptions& opts,
    UiSize size,
    ICanvas* canvas,
    keel::f32 availableWidth
) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(source, opts, size, canvas, defaultTheme, availableWidth);
}

void detail::Image::DrawCheckerboard(
    ICanvas& canvas,
    Rect rect,
    keel::f32 radius,
    const UiTheme& theme,
    keel::f32 cellSize
) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;

    const Color baseSurf = theme.palette.inputBackground.WithAlpha(255u);
    const bool isDark = baseSurf.IsDarkSurface();
    const Color c1 = isDark ? baseSurf.Lighten(0.03f) : baseSurf.Darken(0.035f);
    const Color c2 = isDark ? baseSurf.Lighten(0.075f) : baseSurf.Darken(0.09f);

    canvas.DrawRoundRect(rect, radius, c1);
    canvas.PushClip(rect.Inset(keel::max(1.0f, radius * 0.25f)));

    const keel::f32 step = keel::max(4.0f, cellSize);
    const keel::i32 cols = keel::ceil_i32(rect.w / step);
    const keel::i32 rows = keel::ceil_i32(rect.h / step);

    for (keel::i32 r = 0; r < rows; ++r) {
        for (keel::i32 c = (r & 1); c < cols; c += 2) {
            const keel::f32 x = rect.x + keel::as<keel::f32>(c) * step;
            const keel::f32 y = rect.y + keel::as<keel::f32>(r) * step;
            const keel::f32 w = keel::min(step, rect.Right() - x);
            const keel::f32 h = keel::min(step, rect.Bottom() - y);
            if (w > 0.0f && h > 0.0f) {
                canvas.DrawRect(Rect(x, y, w, h), c2);
            }
        }
    }

    canvas.PopClip();
}

void detail::Image::Render(
    ICanvas& canvas,
    Rect bounds,
    keel::StringRef source,
    const ImageOptions& opts,
    UiSize size,
    bool hovered,
    bool disabled,
    const UiTheme& theme
) {
    const Vec2 naturalSize = ResolveNaturalImageSize(source, &canvas);
    RenderImageBoxImpl(canvas, bounds, naturalSize, ImagePayload::SourceKind::AssetOrFile, source, PixelRef{}, 0, opts, size, hovered, disabled, theme);
}

} // namespace guikit
