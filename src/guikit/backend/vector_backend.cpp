#include "guikit/backend/vector_backend.hpp"

#include "keel/atomic.h"
#include "keel/bits.h"
#include "keel/math.h"
#include "keel/memory.h"
#if defined(GUIKIT_HAS_KEEL_IMAGEFILE) && GUIKIT_HAS_KEEL_IMAGEFILE
#include "keel/imagefile.h"
#endif

namespace guikit {

namespace {

static constexpr keel::u32 kMaxDecodedImageDim = 4096u;

keel::Atomic<VectorCanvasFactory> g_defaultCanvasFactory{nullptr};
keel::Atomic<ImageDecoderFn> g_defaultImageDecoder{nullptr};

#if defined(GUIKIT_HAS_KEEL_IMAGEFILE) && GUIKIT_HAS_KEEL_IMAGEFILE
[[nodiscard]] bool DecodeViaKeelImagefile(
    keel::ArrayRef<keel::u8> encodedBytes,
    keel::u32& outWidth,
    keel::u32& outHeight,
    keel::Array<keel::u32>& outRgbaPixels
) {
    keel::imagefile::ImageDecodeOptions opts{};
    opts.max_width = kMaxDecodedImageDim;
    opts.max_height = kMaxDecodedImageDim;
    opts.expand_indexed = true;
    opts.apply_exif_orientation = true;

    auto res = keel::imagefile::decode_image_rgba8(encodedBytes, opts);
    if (!res) {
        return false;
    }

    const keel::imagefile::Image& img = *res;
    if (img.empty() || img.width == 0u || img.height == 0u ||
        img.width > kMaxDecodedImageDim || img.height > kMaxDecodedImageDim ||
        img.channels != 4u || img.sample_type != keel::imagefile::SampleType::U8) {
        return false;
    }

    const auto totalPxOpt = keel::checked_mul(keel::as<keel::usize>(img.width), keel::as<keel::usize>(img.height));
    if (!totalPxOpt) {
        return false;
    }
    const keel::usize totalPx = *totalPxOpt;
    const auto neededBytesOpt = keel::checked_mul(totalPx, sizeof(keel::u32));
    if (!neededBytesOpt || img.pixels.size() < *neededBytesOpt) {
        return false;
    }

    outRgbaPixels.resize(totalPx);
    const keel::u8* src = img.pixels.data();
    keel::u32* dst = outRgbaPixels.data();
#if !defined(__BYTE_ORDER__) || (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    keel::mem_copy(dst, src, *neededBytesOpt);
#else
    for (keel::usize i = 0u; i < totalPx; ++i) {
        dst[i] = keel::read_le32(src + i * 4u);
    }
#endif

    outWidth = img.width;
    outHeight = img.height;
    return true;
}
#endif

} // namespace

void RegisterDefaultVectorCanvasFactory(VectorCanvasFactory factory) noexcept {
    g_defaultCanvasFactory.store(factory, keel::MemoryOrder::Release);
}

bool HasDefaultVectorCanvasFactory() noexcept {
    return g_defaultCanvasFactory.load(keel::MemoryOrder::Acquire) != nullptr;
}

void RegisterDefaultImageDecoder(ImageDecoderFn decoder) noexcept {
    g_defaultImageDecoder.store(decoder, keel::MemoryOrder::Release);
}

keel::UniquePtr<ICanvas> CreateVectorCanvas(bool loadDefaultFonts) {
    const VectorCanvasFactory factory = g_defaultCanvasFactory.load(keel::MemoryOrder::Acquire);
    if (factory != nullptr) {
        return factory(loadDefaultFonts);
    }
    return nullptr;
}

keel::UniquePtr<ICanvas> CreateOffscreenVectorCanvas() {
    return CreateVectorCanvas(/*loadDefaultFonts=*/false);
}

bool InspectImageFromMemory(
    keel::ArrayRef<keel::u8> encodedBytes,
    keel::u32& outWidth,
    keel::u32& outHeight
) noexcept {
    outWidth = 0u;
    outHeight = 0u;
    if (encodedBytes.size() < 4u) {
        return false;
    }
#if defined(GUIKIT_HAS_KEEL_IMAGEFILE) && GUIKIT_HAS_KEEL_IMAGEFILE
    if (auto info = keel::imagefile::peek_image(encodedBytes)) {
        keel::u32 w = info->width;
        keel::u32 h = info->height;
        if (info->exif_orientation >= 5u && info->exif_orientation <= 8u) {
            keel::swap(w, h);
        }
        if (w > 0u && h > 0u && w <= kMaxDecodedImageDim && h <= kMaxDecodedImageDim) {
            outWidth = w;
            outHeight = h;
            return true;
        }
    }
#endif
    return false;
}

bool DecodeImageFromMemory(
    keel::ArrayRef<keel::u8> encodedBytes,
    keel::u32& outWidth,
    keel::u32& outHeight,
    keel::Array<keel::u32>& outRgbaPixels
) {
    outWidth = 0u;
    outHeight = 0u;
    if (encodedBytes.size() < 4u) {
        return false;
    }
#if defined(GUIKIT_HAS_KEEL_IMAGEFILE) && GUIKIT_HAS_KEEL_IMAGEFILE
    if (DecodeViaKeelImagefile(encodedBytes, outWidth, outHeight, outRgbaPixels)) {
        return true;
    }
#endif
    const ImageDecoderFn decoder = g_defaultImageDecoder.load(keel::MemoryOrder::Acquire);
    if (decoder == nullptr) {
        return false;
    }
    return decoder(encodedBytes, outWidth, outHeight, outRgbaPixels);
}

void ICanvas::DrawArc(
    Vec2 center,
    keel::f32 radius,
    keel::f32 startAngleRad,
    keel::f32 endAngleRad,
    Color color,
    keel::f32 strokeWidth,
    bool roundCaps
) {
    if (color.a == 0u || radius <= 0.25f || strokeWidth <= 0.1f) {
        return;
    }
    keel::f32 a0 = startAngleRad;
    keel::f32 a1 = endAngleRad;
    if (a1 < a0) {
        keel::swap(a0, a1);
    }
    const keel::f32 span = a1 - a0;
    if (span < 1e-4f) {
        return;
    }

    const keel::f32 halfT = strokeWidth * 0.5f;
    const keel::f32 rOuter = radius + halfT;
    const keel::f32 rInner = keel::max(0.25f, radius - halfT);

    if (span >= keel::kTauF - 1e-4f) {
        DrawRoundRect(
            Rect(center.x - rOuter, center.y - rOuter, rOuter * 2.0f, rOuter * 2.0f),
            rOuter,
            Color(0, 0, 0, 0),
            color,
            strokeWidth
        );
        return;
    }

    // Split circular arc into <= 90 deg exact cubic Bezier segments with optional integrated semicircular caps
    const keel::i32 nSegs = keel::clamp(keel::ceil_i32(span / (keel::kPiF * 0.5f)), 1, 8);
    const keel::f32 dTheta = span / keel::as<keel::f32>(nSegs);
    const keel::f32 kArc = (4.0f / 3.0f) * keel::tan(dTheta * 0.25f);
    static constexpr keel::f32 kQuadCap = 0.55228475f;

    VectorPath path;
    path.Reserve(keel::as<keel::usize>(nSegs * 2 + 8), keel::as<keel::usize>(nSegs * 6 + 18));

    const Vec2 uStart(keel::cos(a0), keel::sin(a0));
    const Vec2 tStart(-uStart.y, uStart.x);
    const Vec2 uEnd(keel::cos(a1), keel::sin(a1));
    const Vec2 tEnd(-uEnd.y, uEnd.x);

    path.MoveTo(center + uStart * rOuter);
    for (keel::i32 i = 0; i < nSegs; ++i) {
        const keel::f32 ang0 = a0 + dTheta * keel::as<keel::f32>(i);
        const keel::f32 ang1 = a0 + dTheta * keel::as<keel::f32>(i + 1);
        const Vec2 u0(keel::cos(ang0), keel::sin(ang0));
        const Vec2 u1(keel::cos(ang1), keel::sin(ang1));
        const Vec2 t0(-u0.y, u0.x);
        const Vec2 t1(-u1.y, u1.x);
        const Vec2 p0 = center + u0 * rOuter;
        const Vec2 p3 = center + u1 * rOuter;
        path.CubicTo(p0 + t0 * (kArc * rOuter), p3 - t1 * (kArc * rOuter), p3);
    }

    const keel::f32 capR = (rOuter - rInner) * 0.5f;
    const keel::f32 capMidR = (rOuter + rInner) * 0.5f;
    if (roundCaps && capR > 0.1f) {
        const Vec2 capC = center + uEnd * capMidR;
        const Vec2 o1 = capC + uEnd * capR;
        const Vec2 apex1 = capC + tEnd * capR;
        const Vec2 i1 = capC - uEnd * capR;
        path.CubicTo(o1 + tEnd * (kQuadCap * capR), apex1 + uEnd * (kQuadCap * capR), apex1);
        path.CubicTo(apex1 - uEnd * (kQuadCap * capR), i1 + tEnd * (kQuadCap * capR), i1);
    } else {
        path.LineTo(center + uEnd * rInner);
    }

    for (keel::i32 i = nSegs - 1; i >= 0; --i) {
        const keel::f32 ang0 = a0 + dTheta * keel::as<keel::f32>(i);
        const keel::f32 ang1 = a0 + dTheta * keel::as<keel::f32>(i + 1);
        const Vec2 u0(keel::cos(ang0), keel::sin(ang0));
        const Vec2 u1(keel::cos(ang1), keel::sin(ang1));
        const Vec2 t0(-u0.y, u0.x);
        const Vec2 t1(-u1.y, u1.x);
        const Vec2 p0 = center + u1 * rInner;
        const Vec2 p3 = center + u0 * rInner;
        path.CubicTo(p0 - t1 * (kArc * rInner), p3 + t0 * (kArc * rInner), p3);
    }

    if (roundCaps && capR > 0.1f) {
        const Vec2 capC = center + uStart * capMidR;
        const Vec2 i0 = capC - uStart * capR;
        const Vec2 apex0 = capC - tStart * capR;
        const Vec2 o0 = capC + uStart * capR;
        path.CubicTo(i0 - tStart * (kQuadCap * capR), apex0 - uStart * (kQuadCap * capR), apex0);
        path.CubicTo(apex0 + uStart * (kQuadCap * capR), o0 - tStart * (kQuadCap * capR), o0);
    }
    path.Close();

    PathPaint paint{};
    paint.fillColor = color;
    paint.renderFill = true;
    DrawPath(path, paint);
}

void ICanvas::DrawShadow(
    Rect rect,
    keel::f32 cornerRadius,
    keel::f32 blurRadius,
    Vec2 offset,
    Color color,
    keel::f32 spread
) {
    if (color.a == 0u || rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const Rect base(
        rect.x + offset.x - spread,
        rect.y + offset.y - spread,
        rect.w + spread * 2.0f,
        rect.h + spread * 2.0f
    );
    if (base.w <= 0.0f || base.h <= 0.0f) {
        return;
    }
    const keel::f32 blur = keel::max(0.0f, blurRadius);
    if (blur < 1.0f) {
        DrawRoundRect(base, keel::max(0.0f, cornerRadius + spread), color);
        return;
    }

    // Soft 3-layer concentric fallback for software/vector canvases without a Gaussian shadow shader
    const keel::f32 baseAlpha = keel::as<keel::f32>(color.a) / 255.0f;
    static constexpr keel::f32 kExpands[3] = {0.55f, 0.28f, 0.08f};
    static constexpr keel::f32 kWeights[3] = {0.22f, 0.34f, 0.44f};
    for (keel::usize i = 0u; i < 3u; ++i) {
        const keel::f32 pad = blur * kExpands[i];
        const keel::u8 a = keel::as<keel::u8>(keel::clamp(keel::round_i32(baseAlpha * kWeights[i] * 255.0f), 0, 255));
        if (a == 0u) continue;
        const Rect layer(base.x - pad, base.y - pad, base.w + pad * 2.0f, base.h + pad * 2.0f);
        DrawRoundRect(layer, keel::max(0.0f, cornerRadius + spread + pad * 0.5f), Color(color.r, color.g, color.b, a));
    }
}

void ICanvas::DrawGlassRect(Rect rect, keel::f32 radius, const GlassParams& params) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const keel::f32 r = keel::clamp(radius, 0.0f, keel::min(rect.w, rect.h) * 0.5f);
    auto boostFrostAlpha = [&params](Color c) noexcept -> Color {
        if (c.a == 0u) return c;
        const keel::f32 baseA = keel::as<keel::f32>(c.a) / 255.0f;
        const keel::f32 frostBoost = keel::clamp(params.frost, 0.0f, 1.0f) * 0.42f;
        const keel::f32 effA = keel::clamp(baseA + (1.0f - baseA) * frostBoost, 0.0f, 0.94f);
        c.a = keel::as<keel::u8>(keel::round_i32(effA * 255.0f));
        return c;
    };

    const Color fillStart = boostFrostAlpha(params.tint);
    if (params.tintEnd.a > 0u) {
        const Color fillEnd = boostFrostAlpha(params.tintEnd);
        const Gradient fillGrad = params.tintRadial
            ? Gradient::Radial(fillStart, fillEnd)
            : Gradient::Linear(fillStart, fillEnd, params.tintAngleDeg);
        if (params.borderColorEnd.a > 0u && params.borderWidth > 0.0f) {
            const Gradient bdrGrad = Gradient::Linear(params.borderColor, params.borderColorEnd, params.tintAngleDeg);
            DrawGradientRoundRect(rect, r, fillGrad, params.borderColor, params.borderWidth, bdrGrad);
        } else {
            DrawGradientRoundRect(rect, r, fillGrad, params.borderColor, params.borderWidth, keel::kNullOpt);
        }
    } else if (params.borderColorEnd.a > 0u && params.borderWidth > 0.0f) {
        const Gradient solidFill = Gradient::Linear(fillStart, fillStart, params.tintAngleDeg);
        const Gradient bdrGrad = Gradient::Linear(params.borderColor, params.borderColorEnd, params.tintAngleDeg);
        DrawGradientRoundRect(rect, r, solidFill, params.borderColor, params.borderWidth, bdrGrad);
    } else {
        DrawRoundRect(rect, r, fillStart, params.borderColor, params.borderWidth);
    }

    if (params.rimLight > 0.01f && rect.w > 8.0f && rect.h > 4.0f) {
        const keel::f32 inset = keel::clamp(r * 0.65f, 1.5f, rect.w * 0.25f);
        const keel::f32 x0 = rect.x + inset;
        const keel::f32 x1 = rect.Right() - inset;
        if (x1 > x0) {
            const Color rim = params.rimColor.WithAlphaF(keel::clamp(params.rimLight * 0.55f, 0.0f, 0.85f));
            DrawLine(Vec2(x0, rect.y + 0.75f), Vec2(x1, rect.y + 0.75f), rim, 1.0f);
        }
    }
}

void ICanvas::DrawGradientRoundRect(
    Rect rect,
    keel::f32 radius,
    const Gradient& fill,
    Color stroke,
    keel::f32 strokeWidth,
    keel::Optional<const Gradient&> strokeGradient
) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const Color avgFill = fill.IsValid() ? fill.AverageColor() : Color::Transparent();
    const Color avgStroke = (strokeGradient && strokeGradient->IsValid())
        ? strokeGradient->AverageColor()
        : stroke;
    DrawRoundRect(rect, radius, avgFill, avgStroke, strokeWidth);
}

} // namespace guikit
