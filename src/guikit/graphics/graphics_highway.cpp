#if defined(GUIKIT_WITH_HIGHWAY) && GUIKIT_WITH_HIGHWAY

#include "guikit/graphics/graphics_simd.hpp"
#include "keel/math.h"

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "guikit/graphics/graphics_highway.cpp"
#include <hwy/foreach_target.h>
#include <hwy/highway.h>

HWY_BEFORE_NAMESPACE();
namespace guikit::detail::HWY_NAMESPACE {

namespace hn = hwy::HWY_NAMESPACE;

void FilterSubpixel3xRowImpl(
    const keel::u8* srcSubpixels,
    keel::u8* dstRgb,
    keel::u32 pixelWidth
) {
    if (!srcSubpixels || !dstRgb || pixelWidth == 0u) return;
    const keel::i32 totalSub = keel::as<keel::i32>(pixelWidth * 3u);
    auto sample = [&](keel::i32 idx) noexcept -> keel::u32 {
        return (idx >= 0 && idx < totalSub) ? keel::as<keel::u32>(srcSubpixels[idx]) : 0u;
    };

    // Border head (first 2 samples)
    const keel::i32 headEnd = keel::min(totalSub, 2);
    for (keel::i32 i = 0; i < headEnd; ++i) {
        const keel::u32 acc =
            8u * sample(i - 2) + 77u * sample(i - 1) + 86u * sample(i) +
            77u * sample(i + 1) + 8u * sample(i + 2);
        dstRgb[i] = keel::as<keel::u8>((acc + 128u) >> 8u);
    }

    keel::i32 i = 2;
    const keel::i32 bodyEnd = totalSub - 2;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::u16> d16;
    const hn::Rebind<keel::u8, decltype(d16)> d8;
    const keel::i32 lanes = keel::as<keel::i32>(hn::Lanes(d16));
    const auto w8 = hn::Set(d16, keel::u16{8u});
    const auto w77 = hn::Set(d16, keel::u16{77u});
    const auto w86 = hn::Set(d16, keel::u16{86u});
    const auto v128 = hn::Set(d16, keel::u16{128u});

    for (; i + lanes <= bodyEnd; i += lanes) {
        const auto m2 = hn::PromoteTo(d16, hn::LoadU(d8, srcSubpixels + i - 2));
        const auto m1 = hn::PromoteTo(d16, hn::LoadU(d8, srcSubpixels + i - 1));
        const auto c0 = hn::PromoteTo(d16, hn::LoadU(d8, srcSubpixels + i));
        const auto p1 = hn::PromoteTo(d16, hn::LoadU(d8, srcSubpixels + i + 1));
        const auto p2 = hn::PromoteTo(d16, hn::LoadU(d8, srcSubpixels + i + 2));

        const auto sumOuter = hn::Mul(hn::Add(m2, p2), w8);
        const auto sumMid = hn::Mul(hn::Add(m1, p1), w77);
        const auto sumCen = hn::Mul(c0, w86);
        const auto acc = hn::Add(hn::Add(sumOuter, sumMid), hn::Add(sumCen, v128));
        hn::StoreU(hn::DemoteTo(d8, hn::ShiftRight<8>(acc)), d8, dstRgb + i);
    }
#endif
    for (; i < totalSub; ++i) {
        const keel::u32 acc =
            8u * sample(i - 2) + 77u * sample(i - 1) + 86u * sample(i) +
            77u * sample(i + 1) + 8u * sample(i + 2);
        dstRgb[i] = keel::as<keel::u8>((acc + 128u) >> 8u);
    }
}

void ToneMapScalarF32RowImpl(
    const keel::f32* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);

    for (; i + lanes <= count; i += lanes) {
        const auto vv = hn::LoadU(df, src + i);
        const auto vidxF = hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx);
        const auto vidx = hn::ConvertTo(di32, vidxF);
        hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
    }
#endif
    for (; i < count; ++i) {
        const keel::usize idx = keel::as<keel::usize>(keel::clamp((src[i] - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = toneAbgrLut[idx];
    }
}

void ToneMapScalarU16RowImpl(
    const keel::u16* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u16, decltype(df)> du16;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);

    for (; i + lanes <= count; i += lanes) {
        const auto vu32 = hn::PromoteTo(du32, hn::LoadU(du16, src + i));
        const auto vv = hn::ConvertTo(df, vu32);
        const auto vidxF = hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx);
        const auto vidx = hn::ConvertTo(di32, vidxF);
        hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
    }
#endif
    for (; i < count; ++i) {
        const keel::f32 s = keel::as<keel::f32>(src[i]);
        const keel::usize idx = keel::as<keel::usize>(keel::clamp((s - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = toneAbgrLut[idx];
    }
}


void ToneMapScalarU8RowImpl(
    const keel::u8* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u8, decltype(df)> du8;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);

    for (; i + lanes <= count; i += lanes) {
        const auto vu32 = hn::PromoteTo(du32, hn::LoadU(du8, src + i));
        const auto vv = hn::ConvertTo(df, vu32);
        const auto vidxF = hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx);
        const auto vidx = hn::ConvertTo(di32, vidxF);
        hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
    }
#endif
    for (; i < count; ++i) {
        const keel::f32 s = keel::as<keel::f32>(src[i]);
        const keel::usize idx = keel::as<keel::usize>(keel::clamp((s - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = toneAbgrLut[idx];
    }
}

[[nodiscard]] HWY_INLINE keel::f32 ScalarLum(keel::f32 r, keel::f32 g, keel::f32 b) noexcept {
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

void ComputeImageMinMaxSumF32Impl(
    const keel::f32* src,
    keel::usize numPixels,
    keel::u32 chCount,
    keel::f32& outMin,
    keel::f32& outMax,
    keel::f64& outSum
) {
    keel::f32 mn = 1e30f;
    keel::f32 mx = -1e30f;
    keel::f64 sum = 0.0;
    if (!src || numPixels == 0u || chCount == 0u) {
        outMin = mn;
        outMax = mx;
        outSum = sum;
        return;
    }

    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const keel::usize lanes = hn::Lanes(df);
    auto vmn = hn::Set(df, mn);
    auto vmx = hn::Set(df, mx);
    const auto vWr = hn::Set(df, 0.2126f);
    const auto vWg = hn::Set(df, 0.7152f);
    const auto vWb = hn::Set(df, 0.0722f);
    const auto vBaseIota = hn::Mul(hn::Iota(di32, 0), hn::Set(di32, keel::as<keel::i32>(chCount)));
    keel::f32 sumBuf[HWY_MAX_LANES_D(decltype(df))];

    if (chCount == 1u) {
        for (; i + lanes <= numPixels; i += lanes) {
            const auto vv = hn::LoadU(df, src + i);
            const auto fin = hn::IsFinite(vv);
            vmn = hn::IfThenElse(fin, hn::Min(vmn, vv), vmn);
            vmx = hn::IfThenElse(fin, hn::Max(vmx, vv), vmx);
            hn::StoreU(hn::IfThenElseZero(fin, vv), df, sumBuf);
            for (keel::usize k = 0u; k < lanes; ++k) sum += keel::as<keel::f64>(sumBuf[k]);
        }
    } else if (chCount <= 2u) {
        for (; i + lanes <= numPixels; i += lanes) {
            const auto vv = hn::GatherIndex(df, src + i * chCount, vBaseIota);
            const auto fin = hn::IsFinite(vv);
            vmn = hn::IfThenElse(fin, hn::Min(vmn, vv), vmn);
            vmx = hn::IfThenElse(fin, hn::Max(vmx, vv), vmx);
            hn::StoreU(hn::IfThenElseZero(fin, vv), df, sumBuf);
            for (keel::usize k = 0u; k < lanes; ++k) sum += keel::as<keel::f64>(sumBuf[k]);
        }
    } else {
        const auto vOff1 = hn::Add(vBaseIota, hn::Set(di32, 1));
        const auto vOff2 = hn::Add(vBaseIota, hn::Set(di32, 2));
        for (; i + lanes <= numPixels; i += lanes) {
            const keel::f32* ptr = src + i * chCount;
            const auto vr = hn::GatherIndex(df, ptr, vBaseIota);
            const auto vg = hn::GatherIndex(df, ptr, vOff1);
            const auto vb = hn::GatherIndex(df, ptr, vOff2);
            const auto fin = hn::And(hn::And(hn::IsFinite(vr), hn::IsFinite(vg)), hn::IsFinite(vb));
            vmn = hn::IfThenElse(fin, hn::Min(hn::Min(vmn, vr), hn::Min(vg, vb)), vmn);
            vmx = hn::IfThenElse(fin, hn::Max(hn::Max(vmx, vr), hn::Max(vg, vb)), vmx);
            const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
            hn::StoreU(hn::IfThenElseZero(fin, lum), df, sumBuf);
            for (keel::usize k = 0u; k < lanes; ++k) sum += keel::as<keel::f64>(sumBuf[k]);
        }
    }
    mn = hn::ReduceMin(df, vmn);
    mx = hn::ReduceMax(df, vmx);
#endif
    if (chCount <= 2u) {
        for (; i < numPixels; ++i) {
            const keel::f32 v = src[i * chCount];
            if (keel::is_finite(v)) {
                if (v < mn) mn = v;
                if (v > mx) mx = v;
                sum += keel::as<keel::f64>(v);
            }
        }
    } else {
        for (; i < numPixels; ++i) {
            const keel::usize base = i * chCount;
            const keel::f32 r = src[base];
            const keel::f32 g = src[base + 1u];
            const keel::f32 b = src[base + 2u];
            if (keel::is_finite(r) && keel::is_finite(g) && keel::is_finite(b)) {
                mn = keel::min(keel::min(mn, r), keel::min(g, b));
                mx = keel::max(keel::max(mx, r), keel::max(g, b));
                sum += keel::as<keel::f64>(ScalarLum(r, g, b));
            }
        }
    }
    outMin = mn;
    outMax = mx;
    outSum = sum;
}

void ComputeImageMinMaxSumU16Impl(
    const keel::u16* src,
    keel::usize numPixels,
    keel::u32 chCount,
    keel::f32& outMin,
    keel::f32& outMax,
    keel::f64& outSum
) {
    keel::f32 mn = 1e30f;
    keel::f32 mx = -1e30f;
    keel::f64 sum = 0.0;
    if (!src || numPixels == 0u || chCount == 0u) {
        outMin = mn;
        outMax = mx;
        outSum = sum;
        return;
    }

    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u16, decltype(df)> du16;
    const keel::usize lanes = hn::Lanes(df);
    if (chCount == 1u) {
        const hn::ScalableTag<keel::u16> d16;
        const keel::usize l16 = hn::Lanes(d16);
        auto vmn16 = hn::Set(d16, keel::u16{65535u});
        auto vmx16 = hn::Set(d16, keel::u16{0u});
        keel::u64 isum = 0u;
        const hn::Rebind<keel::u32, hn::Half<decltype(d16)>> d32h;
        keel::u32 sbuf[HWY_MAX_LANES_D(decltype(d32h))];
        for (; i + l16 <= numPixels; i += l16) {
            const auto v = hn::LoadU(d16, src + i);
            vmn16 = hn::Min(vmn16, v);
            vmx16 = hn::Max(vmx16, v);
            hn::StoreU(hn::PromoteLowerTo(d32h, v), d32h, sbuf);
            for (keel::usize k = 0u; k < l16 / 2u; ++k) isum += sbuf[k];
            hn::StoreU(hn::PromoteUpperTo(d32h, v), d32h, sbuf);
            for (keel::usize k = 0u; k < l16 / 2u; ++k) isum += sbuf[k];
        }
        if (i > 0u) {
            mn = keel::as<keel::f32>(hn::ReduceMin(d16, vmn16));
            mx = keel::as<keel::f32>(hn::ReduceMax(d16, vmx16));
            sum = keel::as<keel::f64>(isum);
        }
    } else if (chCount >= 3u) {
        auto vmn = hn::Set(df, mn);
        auto vmx = hn::Set(df, mx);
        const auto vWr = hn::Set(df, 0.2126f);
        const auto vWg = hn::Set(df, 0.7152f);
        const auto vWb = hn::Set(df, 0.0722f);
        keel::u16 rBuf[HWY_MAX_LANES_D(decltype(du16))];
        keel::u16 gBuf[HWY_MAX_LANES_D(decltype(du16))];
        keel::u16 bBuf[HWY_MAX_LANES_D(decltype(du16))];
        keel::f32 sumBuf[HWY_MAX_LANES_D(decltype(df))];
        for (; i + lanes <= numPixels; i += lanes) {
            const keel::usize base = i * chCount;
            for (keel::usize k = 0u; k < lanes; ++k) {
                const keel::usize p = base + k * chCount;
                rBuf[k] = src[p];
                gBuf[k] = src[p + 1u];
                bBuf[k] = src[p + 2u];
            }
            const auto vr = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, rBuf)));
            const auto vg = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, gBuf)));
            const auto vb = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, bBuf)));
            vmn = hn::Min(hn::Min(vmn, vr), hn::Min(vg, vb));
            vmx = hn::Max(hn::Max(vmx, vr), hn::Max(vg, vb));
            const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
            hn::StoreU(lum, df, sumBuf);
            for (keel::usize k = 0u; k < lanes; ++k) sum += keel::as<keel::f64>(sumBuf[k]);
        }
        if (i > 0u) {
            mn = hn::ReduceMin(df, vmn);
            mx = hn::ReduceMax(df, vmx);
        }
    }
#endif
    if (chCount <= 2u) {
        for (; i < numPixels; ++i) {
            const keel::f32 v = keel::as<keel::f32>(src[i * chCount]);
            if (v < mn) mn = v;
            if (v > mx) mx = v;
            sum += keel::as<keel::f64>(v);
        }
    } else {
        for (; i < numPixels; ++i) {
            const keel::usize base = i * chCount;
            const keel::f32 r = keel::as<keel::f32>(src[base]);
            const keel::f32 g = keel::as<keel::f32>(src[base + 1u]);
            const keel::f32 b = keel::as<keel::f32>(src[base + 2u]);
            mn = keel::min(keel::min(mn, r), keel::min(g, b));
            mx = keel::max(keel::max(mx, r), keel::max(g, b));
            sum += keel::as<keel::f64>(ScalarLum(r, g, b));
        }
    }
    outMin = mn;
    outMax = mx;
    outSum = sum;
}

void ComputeImageMinMaxSumU8Impl(
    const keel::u8* src,
    keel::usize numPixels,
    keel::u32 chCount,
    keel::f32& outMin,
    keel::f32& outMax,
    keel::f64& outSum
) {
    keel::f32 mn = 1e30f;
    keel::f32 mx = -1e30f;
    keel::f64 sum = 0.0;
    if (!src || numPixels == 0u || chCount == 0u) {
        outMin = mn;
        outMax = mx;
        outSum = sum;
        return;
    }

    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u8, decltype(df)> du8;
    const keel::usize lanes = hn::Lanes(df);
    if (chCount == 1u) {
        const hn::ScalableTag<keel::u8> d8;
        const keel::usize l8 = hn::Lanes(d8);
        auto vmn8 = hn::Set(d8, keel::u8{255u});
        auto vmx8 = hn::Set(d8, keel::u8{0u});
        keel::u64 isum = 0u;
        const hn::ScalableTag<keel::u64> d64;
        const hn::Repartition<keel::u8, decltype(d64)> d8s;
        keel::u64 sbuf[HWY_MAX_LANES_D(decltype(d64))];
        for (; i + l8 <= numPixels; i += l8) {
            const auto v = hn::LoadU(d8, src + i);
            vmn8 = hn::Min(vmn8, v);
            vmx8 = hn::Max(vmx8, v);
            hn::StoreU(hn::SumsOf8(hn::BitCast(d8s, v)), d64, sbuf);
            for (keel::usize k = 0u; k < hn::Lanes(d64); ++k) isum += sbuf[k];
        }
        if (i > 0u) {
            mn = keel::as<keel::f32>(hn::ReduceMin(d8, vmn8));
            mx = keel::as<keel::f32>(hn::ReduceMax(d8, vmx8));
            sum = keel::as<keel::f64>(isum);
        }
    } else if (chCount >= 3u) {
        auto vmn = hn::Set(df, mn);
        auto vmx = hn::Set(df, mx);
        const auto vWr = hn::Set(df, 0.2126f);
        const auto vWg = hn::Set(df, 0.7152f);
        const auto vWb = hn::Set(df, 0.0722f);
        const auto vMaskFF = hn::Set(du32, 0xFFu);
        keel::u8 rBuf[HWY_MAX_LANES_D(decltype(du8))];
        keel::u8 gBuf[HWY_MAX_LANES_D(decltype(du8))];
        keel::u8 bBuf[HWY_MAX_LANES_D(decltype(du8))];
        keel::f32 sumBuf[HWY_MAX_LANES_D(decltype(df))];

        if (chCount == 4u) {
            const auto* src32 = reinterpret_cast<const keel::u32*>(src);
            for (; i + lanes <= numPixels; i += lanes) {
                const auto vpx = hn::LoadU(du32, src32 + i);
                const auto vr = hn::ConvertTo(df, hn::And(vpx, vMaskFF));
                const auto vg = hn::ConvertTo(df, hn::And(hn::ShiftRight<8>(vpx), vMaskFF));
                const auto vb = hn::ConvertTo(df, hn::And(hn::ShiftRight<16>(vpx), vMaskFF));
                vmn = hn::Min(hn::Min(vmn, vr), hn::Min(vg, vb));
                vmx = hn::Max(hn::Max(vmx, vr), hn::Max(vg, vb));
                const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
                hn::StoreU(lum, df, sumBuf);
                for (keel::usize k = 0u; k < lanes; ++k) sum += keel::as<keel::f64>(sumBuf[k]);
            }
        } else {
            for (; i + lanes <= numPixels; i += lanes) {
                const keel::usize base = i * chCount;
                for (keel::usize k = 0u; k < lanes; ++k) {
                    const keel::usize p = base + k * chCount;
                    rBuf[k] = src[p];
                    gBuf[k] = src[p + 1u];
                    bBuf[k] = src[p + 2u];
                }
                const auto vr = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, rBuf)));
                const auto vg = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, gBuf)));
                const auto vb = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, bBuf)));
                vmn = hn::Min(hn::Min(vmn, vr), hn::Min(vg, vb));
                vmx = hn::Max(hn::Max(vmx, vr), hn::Max(vg, vb));
                const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
                hn::StoreU(lum, df, sumBuf);
                for (keel::usize k = 0u; k < lanes; ++k) sum += keel::as<keel::f64>(sumBuf[k]);
            }
        }
        if (i > 0u) {
            mn = hn::ReduceMin(df, vmn);
            mx = hn::ReduceMax(df, vmx);
        }
    }
#endif
    if (chCount <= 2u) {
        for (; i < numPixels; ++i) {
            const keel::f32 v = keel::as<keel::f32>(src[i * chCount]);
            if (v < mn) mn = v;
            if (v > mx) mx = v;
            sum += keel::as<keel::f64>(v);
        }
    } else {
        for (; i < numPixels; ++i) {
            const keel::usize base = i * chCount;
            const keel::f32 r = keel::as<keel::f32>(src[base]);
            const keel::f32 g = keel::as<keel::f32>(src[base + 1u]);
            const keel::f32 b = keel::as<keel::f32>(src[base + 2u]);
            mn = keel::min(keel::min(mn, r), keel::min(g, b));
            mx = keel::max(keel::max(mx, r), keel::max(g, b));
            sum += keel::as<keel::f64>(ScalarLum(r, g, b));
        }
    }
    outMin = mn;
    outMax = mx;
    outSum = sum;
}

void ToneMapMultiChScalarF32RowImpl(
    const keel::f32* srcRow,
    keel::u32 chCount,
    keel::u32 mode,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);
    const auto vWr = hn::Set(df, 0.2126f);
    const auto vWg = hn::Set(df, 0.7152f);
    const auto vWb = hn::Set(df, 0.0722f);
    const auto vBase = hn::Mul(hn::Iota(di32, 0), hn::Set(di32, keel::as<keel::i32>(chCount)));

    if (mode == 0u && chCount >= 3u) {
        const auto vOff1 = hn::Add(vBase, hn::Set(di32, 1));
        const auto vOff2 = hn::Add(vBase, hn::Set(di32, 2));
        for (; i + lanes <= width; i += lanes) {
            const keel::f32* p = srcRow + i * chCount;
            const auto vr = hn::GatherIndex(df, p, vBase);
            const auto vg = hn::GatherIndex(df, p, vOff1);
            const auto vb = hn::GatherIndex(df, p, vOff2);
            const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(lum, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    } else {
        const keel::u32 chOff = (mode == 2u && chCount >= 2u) ? 1u : (mode == 3u && chCount >= 3u) ? 2u : 0u;
        const auto vOff = hn::Add(vBase, hn::Set(di32, keel::as<keel::i32>(chOff)));
        for (; i + lanes <= width; i += lanes) {
            const auto vv = hn::GatherIndex(df, srcRow + i * chCount, vOff);
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    }
#endif
    for (; i < width; ++i) {
        const keel::usize base = i * chCount;
        keel::f32 s = srcRow[base];
        if (mode == 0u && chCount >= 3u) s = ScalarLum(srcRow[base], srcRow[base + 1u], srcRow[base + 2u]);
        else if (mode == 2u && chCount >= 2u) s = srcRow[base + 1u];
        else if (mode == 3u && chCount >= 3u) s = srcRow[base + 2u];
        const keel::usize idx = keel::as<keel::usize>(keel::clamp((s - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = toneAbgrLut[idx];
    }
}

void ToneMapMultiChScalarU16RowImpl(
    const keel::u16* srcRow,
    keel::u32 chCount,
    keel::u32 mode,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u16, decltype(df)> du16;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);
    const auto vWr = hn::Set(df, 0.2126f);
    const auto vWg = hn::Set(df, 0.7152f);
    const auto vWb = hn::Set(df, 0.0722f);
    keel::u16 rBuf[HWY_MAX_LANES_D(decltype(du16))];
    keel::u16 gBuf[HWY_MAX_LANES_D(decltype(du16))];
    keel::u16 bBuf[HWY_MAX_LANES_D(decltype(du16))];

    if (mode == 0u && chCount >= 3u) {
        for (; i + lanes <= width; i += lanes) {
            const keel::usize base = i * chCount;
            for (keel::usize k = 0u; k < lanes; ++k) {
                const keel::usize p = base + k * chCount;
                rBuf[k] = srcRow[p];
                gBuf[k] = srcRow[p + 1u];
                bBuf[k] = srcRow[p + 2u];
            }
            const auto vr = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, rBuf)));
            const auto vg = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, gBuf)));
            const auto vb = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, bBuf)));
            const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(lum, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    } else {
        const keel::u32 chOff = (mode == 2u && chCount >= 2u) ? 1u : (mode == 3u && chCount >= 3u) ? 2u : 0u;
        for (; i + lanes <= width; i += lanes) {
            const keel::usize base = i * chCount + chOff;
            for (keel::usize k = 0u; k < lanes; ++k) {
                rBuf[k] = srcRow[base + k * chCount];
            }
            const auto vv = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, rBuf)));
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    }
#endif
    for (; i < width; ++i) {
        const keel::usize base = i * chCount;
        keel::f32 s = keel::as<keel::f32>(srcRow[base]);
        if (mode == 0u && chCount >= 3u) {
            s = ScalarLum(keel::as<keel::f32>(srcRow[base]), keel::as<keel::f32>(srcRow[base + 1u]), keel::as<keel::f32>(srcRow[base + 2u]));
        } else if (mode == 2u && chCount >= 2u) s = keel::as<keel::f32>(srcRow[base + 1u]);
        else if (mode == 3u && chCount >= 3u) s = keel::as<keel::f32>(srcRow[base + 2u]);
        const keel::usize idx = keel::as<keel::usize>(keel::clamp((s - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = toneAbgrLut[idx];
    }
}

void ToneMapMultiChScalarU8RowImpl(
    const keel::u8* srcRow,
    keel::u32 chCount,
    keel::u32 mode,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u8, decltype(df)> du8;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);
    const auto vWr = hn::Set(df, 0.2126f);
    const auto vWg = hn::Set(df, 0.7152f);
    const auto vWb = hn::Set(df, 0.0722f);
    const auto vMaskFF = hn::Set(du32, 0xFFu);
    keel::u8 rBuf[HWY_MAX_LANES_D(decltype(du8))];
    keel::u8 gBuf[HWY_MAX_LANES_D(decltype(du8))];
    keel::u8 bBuf[HWY_MAX_LANES_D(decltype(du8))];

    if (chCount == 4u) {
        const auto* src32 = reinterpret_cast<const keel::u32*>(srcRow);
        for (; i + lanes <= width; i += lanes) {
            const auto vpx = hn::LoadU(du32, src32 + i);
            auto vv = vzero;
            if (mode == 0u) {
                const auto vr = hn::ConvertTo(df, hn::And(vpx, vMaskFF));
                const auto vg = hn::ConvertTo(df, hn::And(hn::ShiftRight<8>(vpx), vMaskFF));
                const auto vb = hn::ConvertTo(df, hn::And(hn::ShiftRight<16>(vpx), vMaskFF));
                vv = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
            } else if (mode == 2u) {
                vv = hn::ConvertTo(df, hn::And(hn::ShiftRight<8>(vpx), vMaskFF));
            } else if (mode == 3u) {
                vv = hn::ConvertTo(df, hn::And(hn::ShiftRight<16>(vpx), vMaskFF));
            } else {
                vv = hn::ConvertTo(df, hn::And(vpx, vMaskFF));
            }
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    } else if (mode == 0u && chCount >= 3u) {
        for (; i + lanes <= width; i += lanes) {
            const keel::usize base = i * chCount;
            for (keel::usize k = 0u; k < lanes; ++k) {
                const keel::usize p = base + k * chCount;
                rBuf[k] = srcRow[p];
                gBuf[k] = srcRow[p + 1u];
                bBuf[k] = srcRow[p + 2u];
            }
            const auto vr = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, rBuf)));
            const auto vg = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, gBuf)));
            const auto vb = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, bBuf)));
            const auto lum = hn::Add(hn::Add(hn::Mul(vr, vWr), hn::Mul(vg, vWg)), hn::Mul(vb, vWb));
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(lum, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    } else {
        const keel::u32 chOff = (mode == 2u && chCount >= 2u) ? 1u : (mode == 3u && chCount >= 3u) ? 2u : 0u;
        for (; i + lanes <= width; i += lanes) {
            const keel::usize base = i * chCount + chOff;
            for (keel::usize k = 0u; k < lanes; ++k) {
                rBuf[k] = srcRow[base + k * chCount];
            }
            const auto vv = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, rBuf)));
            const auto vidx = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vv, vminV), vscale), vzero, vmaxIdx));
            hn::StoreU(hn::GatherIndex(du32, toneAbgrLut, vidx), du32, dstAbgr + i);
        }
    }
#endif
    for (; i < width; ++i) {
        const keel::usize base = i * chCount;
        keel::f32 s = keel::as<keel::f32>(srcRow[base]);
        if (mode == 0u && chCount >= 3u) {
            s = ScalarLum(keel::as<keel::f32>(srcRow[base]), keel::as<keel::f32>(srcRow[base + 1u]), keel::as<keel::f32>(srcRow[base + 2u]));
        } else if (mode == 2u && chCount >= 2u) s = keel::as<keel::f32>(srcRow[base + 1u]);
        else if (mode == 3u && chCount >= 3u) s = keel::as<keel::f32>(srcRow[base + 2u]);
        const keel::usize idx = keel::as<keel::usize>(keel::clamp((s - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = toneAbgrLut[idx];
    }
}

void ToneMapRgbF32RowImpl(
    const keel::f32* srcRow,
    keel::u32 chCount,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* lutRAlpha,
    const keel::u32* lutGShift8,
    const keel::u32* lutBShift16
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);
    const auto vBase = hn::Mul(hn::Iota(di32, 0), hn::Set(di32, keel::as<keel::i32>(chCount)));
    const auto vOff1 = hn::Add(vBase, hn::Set(di32, 1));
    const auto vOff2 = hn::Add(vBase, hn::Set(di32, 2));

    for (; i + lanes <= width; i += lanes) {
        const keel::f32* p = srcRow + i * chCount;
        const auto ir = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(hn::GatherIndex(df, p, vBase), vminV), vscale), vzero, vmaxIdx));
        const auto ig = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(hn::GatherIndex(df, p, vOff1), vminV), vscale), vzero, vmaxIdx));
        const auto ib = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(hn::GatherIndex(df, p, vOff2), vminV), vscale), vzero, vmaxIdx));
        const auto out = hn::Or(
            hn::Or(hn::GatherIndex(du32, lutRAlpha, ir), hn::GatherIndex(du32, lutGShift8, ig)),
            hn::GatherIndex(du32, lutBShift16, ib)
        );
        hn::StoreU(out, du32, dstAbgr + i);
    }
#endif
    for (; i < width; ++i) {
        const keel::usize base = i * chCount;
        const keel::usize ir = keel::as<keel::usize>(keel::clamp((srcRow[base] - minV) * invSpanLut, 0.0f, maxIdxF));
        const keel::usize ig = keel::as<keel::usize>(keel::clamp((srcRow[base + 1u] - minV) * invSpanLut, 0.0f, maxIdxF));
        const keel::usize ib = keel::as<keel::usize>(keel::clamp((srcRow[base + 2u] - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = lutRAlpha[ir] | lutGShift8[ig] | lutBShift16[ib];
    }
}

void ToneMapRgbU16RowImpl(
    const keel::u16* srcRow,
    keel::u32 chCount,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* lutRAlpha,
    const keel::u32* lutGShift8,
    const keel::u32* lutBShift16
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u16, decltype(df)> du16;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);
    keel::u16 rBuf[HWY_MAX_LANES_D(decltype(du16))];
    keel::u16 gBuf[HWY_MAX_LANES_D(decltype(du16))];
    keel::u16 bBuf[HWY_MAX_LANES_D(decltype(du16))];

    for (; i + lanes <= width; i += lanes) {
        const keel::usize base = i * chCount;
        for (keel::usize k = 0u; k < lanes; ++k) {
            const keel::usize p = base + k * chCount;
            rBuf[k] = srcRow[p];
            gBuf[k] = srcRow[p + 1u];
            bBuf[k] = srcRow[p + 2u];
        }
        const auto vr = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, rBuf)));
        const auto vg = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, gBuf)));
        const auto vb = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du16, bBuf)));
        const auto ir = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vr, vminV), vscale), vzero, vmaxIdx));
        const auto ig = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vg, vminV), vscale), vzero, vmaxIdx));
        const auto ib = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vb, vminV), vscale), vzero, vmaxIdx));
        const auto out = hn::Or(
            hn::Or(hn::GatherIndex(du32, lutRAlpha, ir), hn::GatherIndex(du32, lutGShift8, ig)),
            hn::GatherIndex(du32, lutBShift16, ib)
        );
        hn::StoreU(out, du32, dstAbgr + i);
    }
#endif
    for (; i < width; ++i) {
        const keel::usize base = i * chCount;
        const keel::usize ir = keel::as<keel::usize>(keel::clamp((keel::as<keel::f32>(srcRow[base]) - minV) * invSpanLut, 0.0f, maxIdxF));
        const keel::usize ig = keel::as<keel::usize>(keel::clamp((keel::as<keel::f32>(srcRow[base + 1u]) - minV) * invSpanLut, 0.0f, maxIdxF));
        const keel::usize ib = keel::as<keel::usize>(keel::clamp((keel::as<keel::f32>(srcRow[base + 2u]) - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = lutRAlpha[ir] | lutGShift8[ig] | lutBShift16[ib];
    }
}

void ToneMapRgbU8RowImpl(
    const keel::u8* srcRow,
    keel::u32 chCount,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* lutRAlpha,
    const keel::u32* lutGShift8,
    const keel::u32* lutBShift16
) {
    keel::usize i = 0u;
#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::f32> df;
    const hn::Rebind<keel::i32, decltype(df)> di32;
    const hn::Rebind<keel::u32, decltype(df)> du32;
    const hn::Rebind<keel::u8, decltype(df)> du8;
    const keel::usize lanes = hn::Lanes(df);
    const auto vzero = hn::Zero(df);
    const auto vminV = hn::Set(df, minV);
    const auto vscale = hn::Set(df, invSpanLut);
    const auto vmaxIdx = hn::Set(df, maxIdxF);
    const auto vMaskFF = hn::Set(du32, 0xFFu);
    keel::u8 rBuf[HWY_MAX_LANES_D(decltype(du8))];
    keel::u8 gBuf[HWY_MAX_LANES_D(decltype(du8))];
    keel::u8 bBuf[HWY_MAX_LANES_D(decltype(du8))];

    if (chCount == 4u) {
        const auto* src32 = reinterpret_cast<const keel::u32*>(srcRow);
        for (; i + lanes <= width; i += lanes) {
            const auto vpx = hn::LoadU(du32, src32 + i);
            const auto vr = hn::ConvertTo(df, hn::And(vpx, vMaskFF));
            const auto vg = hn::ConvertTo(df, hn::And(hn::ShiftRight<8>(vpx), vMaskFF));
            const auto vb = hn::ConvertTo(df, hn::And(hn::ShiftRight<16>(vpx), vMaskFF));
            const auto ir = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vr, vminV), vscale), vzero, vmaxIdx));
            const auto ig = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vg, vminV), vscale), vzero, vmaxIdx));
            const auto ib = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vb, vminV), vscale), vzero, vmaxIdx));
            const auto out = hn::Or(
                hn::Or(hn::GatherIndex(du32, lutRAlpha, ir), hn::GatherIndex(du32, lutGShift8, ig)),
                hn::GatherIndex(du32, lutBShift16, ib)
            );
            hn::StoreU(out, du32, dstAbgr + i);
        }
    } else {
        for (; i + lanes <= width; i += lanes) {
            const keel::usize base = i * chCount;
            for (keel::usize k = 0u; k < lanes; ++k) {
                const keel::usize p = base + k * chCount;
                rBuf[k] = srcRow[p];
                gBuf[k] = srcRow[p + 1u];
                bBuf[k] = srcRow[p + 2u];
            }
            const auto vr = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, rBuf)));
            const auto vg = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, gBuf)));
            const auto vb = hn::ConvertTo(df, hn::PromoteTo(du32, hn::LoadU(du8, bBuf)));
            const auto ir = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vr, vminV), vscale), vzero, vmaxIdx));
            const auto ig = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vg, vminV), vscale), vzero, vmaxIdx));
            const auto ib = hn::ConvertTo(di32, hn::Clamp(hn::Mul(hn::Sub(vb, vminV), vscale), vzero, vmaxIdx));
            const auto out = hn::Or(
                hn::Or(hn::GatherIndex(du32, lutRAlpha, ir), hn::GatherIndex(du32, lutGShift8, ig)),
                hn::GatherIndex(du32, lutBShift16, ib)
            );
            hn::StoreU(out, du32, dstAbgr + i);
        }
    }
#endif
    for (; i < width; ++i) {
        const keel::usize base = i * chCount;
        const keel::usize ir = keel::as<keel::usize>(keel::clamp((keel::as<keel::f32>(srcRow[base]) - minV) * invSpanLut, 0.0f, maxIdxF));
        const keel::usize ig = keel::as<keel::usize>(keel::clamp((keel::as<keel::f32>(srcRow[base + 1u]) - minV) * invSpanLut, 0.0f, maxIdxF));
        const keel::usize ib = keel::as<keel::usize>(keel::clamp((keel::as<keel::f32>(srcRow[base + 2u]) - minV) * invSpanLut, 0.0f, maxIdxF));
        dstAbgr[i] = lutRAlpha[ir] | lutGShift8[ig] | lutBShift16[ib];
    }
}

[[nodiscard]] HWY_INLINE keel::u32 ApproxLuma8Scalar(keel::u32 r, keel::u32 g, keel::u32 b) noexcept {
    return (54u * r + 183u * g + 19u * b) >> 8u;
}

[[nodiscard]] HWY_INLINE keel::u32 BlendPremulSrcOverGlyphScalar(
    keel::u32 dst,
    keel::u32 srcR,
    keel::u32 srcG,
    keel::u32 srcB,
    keel::u32 effAlpha
) noexcept {
    if (effAlpha == 0u) return dst;
    if (effAlpha >= 255u) {
        return 0xFF000000u | (srcB << 16u) | (srcG << 8u) | srcR;
    }
    const keel::u32 invA = 255u - effAlpha;
    const keel::u32 dstA = (dst >> 24u) & 0xFFu;
    if (dstA == 0u) {
        const keel::u32 sr = (srcR * effAlpha + 127u) / 255u;
        const keel::u32 sg = (srcG * effAlpha + 127u) / 255u;
        const keel::u32 sb = (srcB * effAlpha + 127u) / 255u;
        return (effAlpha << 24u) | (sb << 16u) | (sg << 8u) | sr;
    }
    const keel::u32 dr = dst & 0xFFu;
    const keel::u32 dg = (dst >> 8u) & 0xFFu;
    const keel::u32 db = (dst >> 16u) & 0xFFu;
    const keel::u32 outR = keel::min<keel::u32>(255u, (srcR * effAlpha + dr * invA + 127u) / 255u);
    const keel::u32 outG = keel::min<keel::u32>(255u, (srcG * effAlpha + dg * invA + 127u) / 255u);
    const keel::u32 outB = keel::min<keel::u32>(255u, (srcB * effAlpha + db * invA + 127u) / 255u);
    const keel::u32 outA = keel::min<keel::u32>(255u, effAlpha + (dstA * invA + 127u) / 255u);
    return (outA << 24u) | (outB << 16u) | (outG << 8u) | outR;
}

#if HWY_TARGET != HWY_SCALAR
template <class D, class V>
HWY_INLINE V Div255Round127Vec(D /*d*/, V x) {
    const V n = hn::Add(x, hn::Set(D{}, keel::u32{127u}));
    const V t = hn::Add(hn::Add(n, hn::Set(D{}, keel::u32{1u})), hn::ShiftRight<8>(n));
    return hn::ShiftRight<8>(hn::Add(t, hn::ShiftRight<16>(t)));
}
#endif

void BlitGrayscaleGlyphRowImpl(
    keel::u32* dstRow,
    const keel::u8* srcRow,
    keel::i32 spanW,
    keel::u32 srcR,
    keel::u32 srcG,
    keel::u32 srcB,
    keel::u32 srcA,
    keel::u32 srcLuma,
    keel::u32 srcOpaquePx,
    bool useGamma,
    const keel::u8* covLutDarkOnLight,
    const keel::u8* covLutLightOnDark,
    const keel::u16* toLinear12,
    const keel::u8* toSrgb8
) {
    const keel::u32 srcLinR = toLinear12[srcR];
    const keel::u32 srcLinG = toLinear12[srcG];
    const keel::u32 srcLinB = toLinear12[srcB];
    keel::i32 x = 0;

#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::u32> du32;
    const hn::Rebind<keel::u8, decltype(du32)> du8;
    const hn::Rebind<keel::i32, decltype(du32)> di32;
    const keel::i32 lanes = keel::as<keel::i32>(hn::Lanes(du32));
    const auto vzeroU = hn::Zero(du32);
    const auto vff = hn::Set(du32, keel::u32{0xFFu});
    const auto v255 = hn::Set(du32, keel::u32{255u});
    const auto vSrcOpaque = hn::Set(du32, srcOpaquePx);
    const auto vSrcLuma = hn::Set(du32, srcLuma);
    const auto vSrcA = hn::Set(du32, srcA);
    const auto vSrcR = hn::Set(du32, srcR);
    const auto vSrcG = hn::Set(du32, srcG);
    const auto vSrcB = hn::Set(du32, srcB);
    const auto vSrcLinR = hn::Set(du32, srcLinR);
    const auto vSrcLinG = hn::Set(du32, srcLinG);
    const auto vSrcLinB = hn::Set(du32, srcLinB);
    const auto vAlphaMask = hn::Set(du32, keel::u32{0xFF000000u});
    const auto v54 = hn::Set(du32, keel::u32{54u});
    const auto v183 = hn::Set(du32, keel::u32{183u});
    const auto v19 = hn::Set(du32, keel::u32{19u});

    for (; x + lanes <= spanW; x += lanes) {
        const auto vraw = hn::PromoteTo(du32, hn::LoadU(du8, srcRow + x));
        const auto nonZeroMask = hn::Ne(vraw, vzeroU);
        if (hn::AllFalse(du32, nonZeroMask)) {
            continue;
        }

        const auto vdst = hn::LoadU(du32, dstRow + x);
        const auto vdstA = hn::ShiftRight<24>(vdst);
        const auto allOpaqueDst = hn::AllTrue(du32, hn::Eq(vdstA, v255));
        if (!allOpaqueDst) {
            for (keel::i32 k = 0; k < lanes; ++k) {
                const keel::i32 xi = x + k;
                const keel::u8 rawCov = srcRow[xi];
                if (rawCov == 0u) continue;
                const keel::u32 dstPx = dstRow[xi];
                const keel::u32 dstA = (dstPx >> 24u) & 0xFFu;
                const keel::u32 dr = dstPx & 0xFFu;
                const keel::u32 dg = (dstPx >> 8u) & 0xFFu;
                const keel::u32 db = (dstPx >> 16u) & 0xFFu;
                const bool isLightOnDark = (dstA == 255u) ? (srcLuma > ApproxLuma8Scalar(dr, dg, db)) : (srcLuma >= 128u);
                const keel::u32 shaped = isLightOnDark ? covLutLightOnDark[rawCov] : covLutDarkOnLight[rawCov];
                const keel::u32 effA = (srcA == 255u) ? shaped : ((shaped * srcA + 127u) / 255u);
                if (effA == 0u) continue;
                if (effA == 255u) {
                    dstRow[xi] = srcOpaquePx;
                    continue;
                }
                if (dstA < 255u) {
                    dstRow[xi] = BlendPremulSrcOverGlyphScalar(dstPx, srcR, srcG, srcB, effA);
                    continue;
                }
                const keel::u32 invA = 255u - effA;
                if (useGamma) {
                    const keel::u32 outLinR = (keel::as<keel::u32>(toLinear12[dr]) * invA + srcLinR * effA + 127u) / 255u;
                    const keel::u32 outLinG = (keel::as<keel::u32>(toLinear12[dg]) * invA + srcLinG * effA + 127u) / 255u;
                    const keel::u32 outLinB = (keel::as<keel::u32>(toLinear12[db]) * invA + srcLinB * effA + 127u) / 255u;
                    dstRow[xi] = 0xFF000000u | (keel::as<keel::u32>(toSrgb8[outLinB]) << 16u) |
                                 (keel::as<keel::u32>(toSrgb8[outLinG]) << 8u) | keel::as<keel::u32>(toSrgb8[outLinR]);
                } else {
                    const keel::u32 outR = (dr * invA + srcR * effA + 127u) / 255u;
                    const keel::u32 outG = (dg * invA + srcG * effA + 127u) / 255u;
                    const keel::u32 outB = (db * invA + srcB * effA + 127u) / 255u;
                    dstRow[xi] = 0xFF000000u | (outB << 16u) | (outG << 8u) | outR;
                }
            }
            continue;
        }

        const auto vdr = hn::And(vdst, vff);
        const auto vdg = hn::And(hn::ShiftRight<8>(vdst), vff);
        const auto vdb = hn::And(hn::ShiftRight<16>(vdst), vff);
        const auto vdstLuma = hn::ShiftRight<8>(hn::Add(hn::Add(hn::Mul(vdr, v54), hn::Mul(vdg, v183)), hn::Mul(vdb, v19)));
        const auto isLight = hn::Gt(vSrcLuma, vdstLuma);

        keel::u32 rawTmp[HWY_MAX_LANES_D(decltype(du32))];
        keel::u32 effTmp[HWY_MAX_LANES_D(decltype(du32))];
        keel::u32 lightMaskBits[HWY_MAX_LANES_D(decltype(du32))];
        hn::StoreU(vraw, du32, rawTmp);
        hn::StoreU(hn::IfThenElseZero(isLight, hn::Set(du32, keel::u32{1u})), du32, lightMaskBits);
        for (keel::i32 k = 0; k < lanes; ++k) {
            const keel::u32 rc = rawTmp[k];
            const keel::u32 sh = lightMaskBits[k] ? covLutLightOnDark[rc] : covLutDarkOnLight[rc];
            effTmp[k] = (srcA == 255u) ? sh : ((sh * srcA + 127u) / 255u);
        }
        const auto veffA = hn::LoadU(du32, effTmp);
        const auto vinvA = hn::Sub(v255, veffA);
        const auto keepDst = hn::Eq(veffA, vzeroU);
        if (hn::AllTrue(du32, keepDst)) {
            continue;
        }
        const auto fullSrc = hn::Eq(veffA, v255);
        if (hn::AllTrue(du32, fullSrc)) {
            hn::StoreU(vSrcOpaque, du32, dstRow + x);
            continue;
        }
        keel::unused(vSrcA);
        keel::unused(di32);

        if (useGamma) {
            keel::u32 drTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 dgTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 dbTmp[HWY_MAX_LANES_D(decltype(du32))];
            hn::StoreU(vdr, du32, drTmp);
            hn::StoreU(vdg, du32, dgTmp);
            hn::StoreU(vdb, du32, dbTmp);
            keel::u32 lrTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 lgTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 lbTmp[HWY_MAX_LANES_D(decltype(du32))];
            for (keel::i32 k = 0; k < lanes; ++k) {
                lrTmp[k] = toLinear12[drTmp[k]];
                lgTmp[k] = toLinear12[dgTmp[k]];
                lbTmp[k] = toLinear12[dbTmp[k]];
            }
            const auto outLinR = Div255Round127Vec(du32, hn::Add(hn::Mul(hn::LoadU(du32, lrTmp), vinvA), hn::Mul(vSrcLinR, veffA)));
            const auto outLinG = Div255Round127Vec(du32, hn::Add(hn::Mul(hn::LoadU(du32, lgTmp), vinvA), hn::Mul(vSrcLinG, veffA)));
            const auto outLinB = Div255Round127Vec(du32, hn::Add(hn::Mul(hn::LoadU(du32, lbTmp), vinvA), hn::Mul(vSrcLinB, veffA)));
            hn::StoreU(outLinR, du32, lrTmp);
            hn::StoreU(outLinG, du32, lgTmp);
            hn::StoreU(outLinB, du32, lbTmp);
            keel::u32 outTmp[HWY_MAX_LANES_D(decltype(du32))];
            for (keel::i32 k = 0; k < lanes; ++k) {
                outTmp[k] = 0xFF000000u |
                            (keel::as<keel::u32>(toSrgb8[lbTmp[k]]) << 16u) |
                            (keel::as<keel::u32>(toSrgb8[lgTmp[k]]) << 8u) |
                            keel::as<keel::u32>(toSrgb8[lrTmp[k]]);
            }
            auto vout = hn::LoadU(du32, outTmp);
            vout = hn::IfThenElse(fullSrc, vSrcOpaque, vout);
            vout = hn::IfThenElse(keepDst, vdst, vout);
            hn::StoreU(vout, du32, dstRow + x);
        } else {
            const auto outR = Div255Round127Vec(du32, hn::Add(hn::Mul(vdr, vinvA), hn::Mul(vSrcR, veffA)));
            const auto outG = Div255Round127Vec(du32, hn::Add(hn::Mul(vdg, vinvA), hn::Mul(vSrcG, veffA)));
            const auto outB = Div255Round127Vec(du32, hn::Add(hn::Mul(vdb, vinvA), hn::Mul(vSrcB, veffA)));
            auto vout = hn::Or(vAlphaMask, hn::Or(hn::Or(outR, hn::ShiftLeft<8>(outG)), hn::ShiftLeft<16>(outB)));
            vout = hn::IfThenElse(fullSrc, vSrcOpaque, vout);
            vout = hn::IfThenElse(keepDst, vdst, vout);
            hn::StoreU(vout, du32, dstRow + x);
        }
    }
#endif

    for (; x < spanW; ++x) {
        const keel::u8 rawCov = srcRow[x];
        if (rawCov == 0u) continue;
        const keel::u32 dstPx = dstRow[x];
        const keel::u32 dstA = (dstPx >> 24u) & 0xFFu;
        const keel::u32 dr = dstPx & 0xFFu;
        const keel::u32 dg = (dstPx >> 8u) & 0xFFu;
        const keel::u32 db = (dstPx >> 16u) & 0xFFu;
        const bool isLightOnDark = (dstA == 255u) ? (srcLuma > ApproxLuma8Scalar(dr, dg, db)) : (srcLuma >= 128u);
        const keel::u32 shaped = isLightOnDark ? covLutLightOnDark[rawCov] : covLutDarkOnLight[rawCov];
        const keel::u32 effA = (srcA == 255u) ? shaped : ((shaped * srcA + 127u) / 255u);
        if (effA == 0u) continue;
        if (effA == 255u) {
            dstRow[x] = srcOpaquePx;
            continue;
        }
        if (dstA < 255u) {
            dstRow[x] = BlendPremulSrcOverGlyphScalar(dstPx, srcR, srcG, srcB, effA);
            continue;
        }
        const keel::u32 invA = 255u - effA;
        if (useGamma) {
            const keel::u32 outLinR = (keel::as<keel::u32>(toLinear12[dr]) * invA + srcLinR * effA + 127u) / 255u;
            const keel::u32 outLinG = (keel::as<keel::u32>(toLinear12[dg]) * invA + srcLinG * effA + 127u) / 255u;
            const keel::u32 outLinB = (keel::as<keel::u32>(toLinear12[db]) * invA + srcLinB * effA + 127u) / 255u;
            dstRow[x] = 0xFF000000u | (keel::as<keel::u32>(toSrgb8[outLinB]) << 16u) |
                        (keel::as<keel::u32>(toSrgb8[outLinG]) << 8u) | keel::as<keel::u32>(toSrgb8[outLinR]);
        } else {
            const keel::u32 outR = (dr * invA + srcR * effA + 127u) / 255u;
            const keel::u32 outG = (dg * invA + srcG * effA + 127u) / 255u;
            const keel::u32 outB = (db * invA + srcB * effA + 127u) / 255u;
            dstRow[x] = 0xFF000000u | (outB << 16u) | (outG << 8u) | outR;
        }
    }
}

void BlitSubpixelGlyphRowImpl(
    keel::u32* dstRow,
    const keel::u8* srcRowRgb,
    keel::i32 spanW,
    keel::usize idxR,
    keel::usize idxG,
    keel::usize idxB,
    keel::u32 srcR,
    keel::u32 srcG,
    keel::u32 srcB,
    keel::u32 srcA,
    keel::u32 srcLuma,
    keel::u32 srcOpaquePx,
    keel::i32 keepLightQ8,
    keel::i32 keepDarkQ8,
    bool useGamma,
    const keel::u8* covLutDarkOnLight,
    const keel::u8* covLutLightOnDark,
    const keel::u16* toLinear12,
    const keel::u8* toSrgb8
) {
    const keel::u32 srcLinR = toLinear12[srcR];
    const keel::u32 srcLinG = toLinear12[srcG];
    const keel::u32 srcLinB = toLinear12[srcB];
    keel::i32 x = 0;

#if HWY_TARGET != HWY_SCALAR
    const hn::ScalableTag<keel::u32> du32;
    const keel::i32 lanes = keel::as<keel::i32>(hn::Lanes(du32));
    const auto vzeroU = hn::Zero(du32);
    const auto vff = hn::Set(du32, keel::u32{0xFFu});
    const auto v255 = hn::Set(du32, keel::u32{255u});
    const auto vSrcOpaque = hn::Set(du32, srcOpaquePx);
    const auto vSrcLuma = hn::Set(du32, srcLuma);
    const auto vSrcR = hn::Set(du32, srcR);
    const auto vSrcG = hn::Set(du32, srcG);
    const auto vSrcB = hn::Set(du32, srcB);
    const auto vSrcLinR = hn::Set(du32, srcLinR);
    const auto vSrcLinG = hn::Set(du32, srcLinG);
    const auto vSrcLinB = hn::Set(du32, srcLinB);
    const auto vAlphaMask = hn::Set(du32, keel::u32{0xFF000000u});
    const auto v54 = hn::Set(du32, keel::u32{54u});
    const auto v183 = hn::Set(du32, keel::u32{183u});
    const auto v19 = hn::Set(du32, keel::u32{19u});

    for (; x + lanes <= spanW; x += lanes) {
        const keel::u8* chunk = srcRowRgb + keel::as<keel::usize>(x) * 3u;
        // Fast all-zero RGB mask skip (scans packed bytes)
        const keel::i32 byteCount = lanes * 3;
        keel::u32 anyNz = 0u;
        for (keel::i32 bi = 0; bi < byteCount; ++bi) {
            anyNz |= chunk[bi];
        }
        if (anyNz == 0u) continue;

        const auto vdst = hn::LoadU(du32, dstRow + x);
        const auto vdstA = hn::ShiftRight<24>(vdst);
        if (!hn::AllTrue(du32, hn::Eq(vdstA, v255))) {
            for (keel::i32 k = 0; k < lanes; ++k) {
                const keel::i32 xi = x + k;
                const keel::u8* sub = srcRowRgb + keel::as<keel::usize>(xi) * 3u;
                const keel::u8 rawR = sub[idxR];
                const keel::u8 rawG = sub[idxG];
                const keel::u8 rawB = sub[idxB];
                if ((rawR | rawG | rawB) == 0u) continue;
                const keel::u32 dstPx = dstRow[xi];
                const keel::u32 dstA = (dstPx >> 24u) & 0xFFu;
                const keel::u32 dr = dstPx & 0xFFu;
                const keel::u32 dg = (dstPx >> 8u) & 0xFFu;
                const keel::u32 db = (dstPx >> 16u) & 0xFFu;
                const bool isLightOnDark = (dstA == 255u) ? (srcLuma > ApproxLuma8Scalar(dr, dg, db)) : (srcLuma >= 128u);
                const keel::u8* activeLut = isLightOnDark ? covLutLightOnDark : covLutDarkOnLight;
                keel::i32 shR = keel::as<keel::i32>(activeLut[rawR]);
                keel::i32 shG = keel::as<keel::i32>(activeLut[rawG]);
                keel::i32 shB = keel::as<keel::i32>(activeLut[rawB]);
                const keel::i32 keepQ8 = isLightOnDark ? keepDarkQ8 : keepLightQ8;
                if (keepQ8 < 256) {
                    const keel::i32 avg = (shR + shG + shB + 1) / 3;
                    shR = avg + (((shR - avg) * keepQ8) >> 8);
                    shG = avg + (((shG - avg) * keepQ8) >> 8);
                    shB = avg + (((shB - avg) * keepQ8) >> 8);
                }
                const keel::u32 uShR = keel::as<keel::u32>(keel::clamp(shR, 0, 255));
                const keel::u32 uShG = keel::as<keel::u32>(keel::clamp(shG, 0, 255));
                const keel::u32 uShB = keel::as<keel::u32>(keel::clamp(shB, 0, 255));
                const keel::u32 covR = (srcA == 255u) ? uShR : ((uShR * srcA + 127u) / 255u);
                const keel::u32 covG = (srcA == 255u) ? uShG : ((uShG * srcA + 127u) / 255u);
                const keel::u32 covB = (srcA == 255u) ? uShB : ((uShB * srcA + 127u) / 255u);
                if ((covR | covG | covB) == 0u) continue;
                if ((covR & covG & covB) == 255u) {
                    dstRow[xi] = srcOpaquePx;
                    continue;
                }
                if (dstA < 255u) {
                    const keel::u32 scalarCov = (covR + covG + covB + 1u) / 3u;
                    dstRow[xi] = BlendPremulSrcOverGlyphScalar(dstPx, srcR, srcG, srcB, scalarCov);
                    continue;
                }
                if (useGamma) {
                    const keel::u32 outLinR = (keel::as<keel::u32>(toLinear12[dr]) * (255u - covR) + srcLinR * covR + 127u) / 255u;
                    const keel::u32 outLinG = (keel::as<keel::u32>(toLinear12[dg]) * (255u - covG) + srcLinG * covG + 127u) / 255u;
                    const keel::u32 outLinB = (keel::as<keel::u32>(toLinear12[db]) * (255u - covB) + srcLinB * covB + 127u) / 255u;
                    dstRow[xi] = 0xFF000000u | (keel::as<keel::u32>(toSrgb8[outLinB]) << 16u) |
                                 (keel::as<keel::u32>(toSrgb8[outLinG]) << 8u) | keel::as<keel::u32>(toSrgb8[outLinR]);
                } else {
                    const keel::u32 outR = (dr * (255u - covR) + srcR * covR + 127u) / 255u;
                    const keel::u32 outG = (dg * (255u - covG) + srcG * covG + 127u) / 255u;
                    const keel::u32 outB = (db * (255u - covB) + srcB * covB + 127u) / 255u;
                    dstRow[xi] = 0xFF000000u | (outB << 16u) | (outG << 8u) | outR;
                }
            }
            continue;
        }

        const auto vdr = hn::And(vdst, vff);
        const auto vdg = hn::And(hn::ShiftRight<8>(vdst), vff);
        const auto vdb = hn::And(hn::ShiftRight<16>(vdst), vff);
        const auto vdstLuma = hn::ShiftRight<8>(hn::Add(hn::Add(hn::Mul(vdr, v54), hn::Mul(vdg, v183)), hn::Mul(vdb, v19)));
        const auto isLight = hn::Gt(vSrcLuma, vdstLuma);

        keel::u32 lightBits[HWY_MAX_LANES_D(decltype(du32))];
        keel::u32 covRTmp[HWY_MAX_LANES_D(decltype(du32))];
        keel::u32 covGTmp[HWY_MAX_LANES_D(decltype(du32))];
        keel::u32 covBTmp[HWY_MAX_LANES_D(decltype(du32))];
        hn::StoreU(hn::IfThenElseZero(isLight, hn::Set(du32, keel::u32{1u})), du32, lightBits);
        for (keel::i32 k = 0; k < lanes; ++k) {
            const keel::u8* sub = chunk + keel::as<keel::usize>(k) * 3u;
            const keel::u8 rawR = sub[idxR];
            const keel::u8 rawG = sub[idxG];
            const keel::u8 rawB = sub[idxB];
            if ((rawR | rawG | rawB) == 0u) {
                covRTmp[k] = 0u;
                covGTmp[k] = 0u;
                covBTmp[k] = 0u;
                continue;
            }
            const bool ld = lightBits[k] != 0u;
            const keel::u8* activeLut = ld ? covLutLightOnDark : covLutDarkOnLight;
            keel::i32 shR = keel::as<keel::i32>(activeLut[rawR]);
            keel::i32 shG = keel::as<keel::i32>(activeLut[rawG]);
            keel::i32 shB = keel::as<keel::i32>(activeLut[rawB]);
            const keel::i32 keepQ8 = ld ? keepDarkQ8 : keepLightQ8;
            if (keepQ8 < 256) {
                const keel::i32 avg = (shR + shG + shB + 1) / 3;
                shR = avg + (((shR - avg) * keepQ8) >> 8);
                shG = avg + (((shG - avg) * keepQ8) >> 8);
                shB = avg + (((shB - avg) * keepQ8) >> 8);
            }
            const keel::u32 uShR = keel::as<keel::u32>(keel::clamp(shR, 0, 255));
            const keel::u32 uShG = keel::as<keel::u32>(keel::clamp(shG, 0, 255));
            const keel::u32 uShB = keel::as<keel::u32>(keel::clamp(shB, 0, 255));
            covRTmp[k] = (srcA == 255u) ? uShR : ((uShR * srcA + 127u) / 255u);
            covGTmp[k] = (srcA == 255u) ? uShG : ((uShG * srcA + 127u) / 255u);
            covBTmp[k] = (srcA == 255u) ? uShB : ((uShB * srcA + 127u) / 255u);
        }

        const auto vcovR = hn::LoadU(du32, covRTmp);
        const auto vcovG = hn::LoadU(du32, covGTmp);
        const auto vcovB = hn::LoadU(du32, covBTmp);
        const auto keepDst = hn::Eq(hn::Or(hn::Or(vcovR, vcovG), vcovB), vzeroU);
        if (hn::AllTrue(du32, keepDst)) {
            continue;
        }
        const auto fullSrc = hn::Eq(hn::And(hn::And(vcovR, vcovG), vcovB), v255);
        if (hn::AllTrue(du32, fullSrc)) {
            hn::StoreU(vSrcOpaque, du32, dstRow + x);
            continue;
        }

        if (useGamma) {
            keel::u32 drTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 dgTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 dbTmp[HWY_MAX_LANES_D(decltype(du32))];
            hn::StoreU(vdr, du32, drTmp);
            hn::StoreU(vdg, du32, dgTmp);
            hn::StoreU(vdb, du32, dbTmp);
            keel::u32 lrTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 lgTmp[HWY_MAX_LANES_D(decltype(du32))];
            keel::u32 lbTmp[HWY_MAX_LANES_D(decltype(du32))];
            for (keel::i32 k = 0; k < lanes; ++k) {
                lrTmp[k] = toLinear12[drTmp[k]];
                lgTmp[k] = toLinear12[dgTmp[k]];
                lbTmp[k] = toLinear12[dbTmp[k]];
            }
            const auto outLinR = Div255Round127Vec(du32, hn::Add(hn::Mul(hn::LoadU(du32, lrTmp), hn::Sub(v255, vcovR)), hn::Mul(vSrcLinR, vcovR)));
            const auto outLinG = Div255Round127Vec(du32, hn::Add(hn::Mul(hn::LoadU(du32, lgTmp), hn::Sub(v255, vcovG)), hn::Mul(vSrcLinG, vcovG)));
            const auto outLinB = Div255Round127Vec(du32, hn::Add(hn::Mul(hn::LoadU(du32, lbTmp), hn::Sub(v255, vcovB)), hn::Mul(vSrcLinB, vcovB)));
            hn::StoreU(outLinR, du32, lrTmp);
            hn::StoreU(outLinG, du32, lgTmp);
            hn::StoreU(outLinB, du32, lbTmp);
            keel::u32 outTmp[HWY_MAX_LANES_D(decltype(du32))];
            for (keel::i32 k = 0; k < lanes; ++k) {
                outTmp[k] = 0xFF000000u |
                            (keel::as<keel::u32>(toSrgb8[lbTmp[k]]) << 16u) |
                            (keel::as<keel::u32>(toSrgb8[lgTmp[k]]) << 8u) |
                            keel::as<keel::u32>(toSrgb8[lrTmp[k]]);
            }
            auto vout = hn::LoadU(du32, outTmp);
            vout = hn::IfThenElse(fullSrc, vSrcOpaque, vout);
            vout = hn::IfThenElse(keepDst, vdst, vout);
            hn::StoreU(vout, du32, dstRow + x);
        } else {
            const auto outR = Div255Round127Vec(du32, hn::Add(hn::Mul(vdr, hn::Sub(v255, vcovR)), hn::Mul(vSrcR, vcovR)));
            const auto outG = Div255Round127Vec(du32, hn::Add(hn::Mul(vdg, hn::Sub(v255, vcovG)), hn::Mul(vSrcG, vcovG)));
            const auto outB = Div255Round127Vec(du32, hn::Add(hn::Mul(vdb, hn::Sub(v255, vcovB)), hn::Mul(vSrcB, vcovB)));
            auto vout = hn::Or(vAlphaMask, hn::Or(hn::Or(outR, hn::ShiftLeft<8>(outG)), hn::ShiftLeft<16>(outB)));
            vout = hn::IfThenElse(fullSrc, vSrcOpaque, vout);
            vout = hn::IfThenElse(keepDst, vdst, vout);
            hn::StoreU(vout, du32, dstRow + x);
        }
    }
#endif

    for (; x < spanW; ++x) {
        const keel::u8* sub = srcRowRgb + keel::as<keel::usize>(x) * 3u;
        const keel::u8 rawR = sub[idxR];
        const keel::u8 rawG = sub[idxG];
        const keel::u8 rawB = sub[idxB];
        if ((rawR | rawG | rawB) == 0u) continue;
        const keel::u32 dstPx = dstRow[x];
        const keel::u32 dstA = (dstPx >> 24u) & 0xFFu;
        const keel::u32 dr = dstPx & 0xFFu;
        const keel::u32 dg = (dstPx >> 8u) & 0xFFu;
        const keel::u32 db = (dstPx >> 16u) & 0xFFu;
        const bool isLightOnDark = (dstA == 255u) ? (srcLuma > ApproxLuma8Scalar(dr, dg, db)) : (srcLuma >= 128u);
        const keel::u8* activeLut = isLightOnDark ? covLutLightOnDark : covLutDarkOnLight;
        keel::i32 shR = keel::as<keel::i32>(activeLut[rawR]);
        keel::i32 shG = keel::as<keel::i32>(activeLut[rawG]);
        keel::i32 shB = keel::as<keel::i32>(activeLut[rawB]);
        const keel::i32 keepQ8 = isLightOnDark ? keepDarkQ8 : keepLightQ8;
        if (keepQ8 < 256) {
            const keel::i32 avg = (shR + shG + shB + 1) / 3;
            shR = avg + (((shR - avg) * keepQ8) >> 8);
            shG = avg + (((shG - avg) * keepQ8) >> 8);
            shB = avg + (((shB - avg) * keepQ8) >> 8);
        }
        const keel::u32 uShR = keel::as<keel::u32>(keel::clamp(shR, 0, 255));
        const keel::u32 uShG = keel::as<keel::u32>(keel::clamp(shG, 0, 255));
        const keel::u32 uShB = keel::as<keel::u32>(keel::clamp(shB, 0, 255));
        const keel::u32 covR = (srcA == 255u) ? uShR : ((uShR * srcA + 127u) / 255u);
        const keel::u32 covG = (srcA == 255u) ? uShG : ((uShG * srcA + 127u) / 255u);
        const keel::u32 covB = (srcA == 255u) ? uShB : ((uShB * srcA + 127u) / 255u);
        if ((covR | covG | covB) == 0u) continue;
        if ((covR & covG & covB) == 255u) {
            dstRow[x] = srcOpaquePx;
            continue;
        }
        if (dstA < 255u) {
            const keel::u32 scalarCov = (covR + covG + covB + 1u) / 3u;
            dstRow[x] = BlendPremulSrcOverGlyphScalar(dstPx, srcR, srcG, srcB, scalarCov);
            continue;
        }
        if (useGamma) {
            const keel::u32 outLinR = (keel::as<keel::u32>(toLinear12[dr]) * (255u - covR) + srcLinR * covR + 127u) / 255u;
            const keel::u32 outLinG = (keel::as<keel::u32>(toLinear12[dg]) * (255u - covG) + srcLinG * covG + 127u) / 255u;
            const keel::u32 outLinB = (keel::as<keel::u32>(toLinear12[db]) * (255u - covB) + srcLinB * covB + 127u) / 255u;
            dstRow[x] = 0xFF000000u | (keel::as<keel::u32>(toSrgb8[outLinB]) << 16u) |
                        (keel::as<keel::u32>(toSrgb8[outLinG]) << 8u) | keel::as<keel::u32>(toSrgb8[outLinR]);
        } else {
            const keel::u32 outR = (dr * (255u - covR) + srcR * covR + 127u) / 255u;
            const keel::u32 outG = (dg * (255u - covG) + srcG * covG + 127u) / 255u;
            const keel::u32 outB = (db * (255u - covB) + srcB * covB + 127u) / 255u;
            dstRow[x] = 0xFF000000u | (outB << 16u) | (outG << 8u) | outR;
        }
    }
}

keel::i64 GetDispatchedTargetCodeImpl() {
    return keel::as<keel::i64>(HWY_TARGET);
}

} // namespace guikit::detail::HWY_NAMESPACE
HWY_AFTER_NAMESPACE();

#if HWY_ONCE
namespace guikit::detail {
namespace {
HWY_EXPORT(FilterSubpixel3xRowImpl);
HWY_EXPORT(ToneMapScalarF32RowImpl);
HWY_EXPORT(ToneMapScalarU16RowImpl);
HWY_EXPORT(ToneMapScalarU8RowImpl);
HWY_EXPORT(ComputeImageMinMaxSumF32Impl);
HWY_EXPORT(ComputeImageMinMaxSumU16Impl);
HWY_EXPORT(ComputeImageMinMaxSumU8Impl);
HWY_EXPORT(ToneMapMultiChScalarF32RowImpl);
HWY_EXPORT(ToneMapMultiChScalarU16RowImpl);
HWY_EXPORT(ToneMapMultiChScalarU8RowImpl);
HWY_EXPORT(ToneMapRgbF32RowImpl);
HWY_EXPORT(ToneMapRgbU16RowImpl);
HWY_EXPORT(ToneMapRgbU8RowImpl);
HWY_EXPORT(BlitGrayscaleGlyphRowImpl);
HWY_EXPORT(BlitSubpixelGlyphRowImpl);
HWY_EXPORT(GetDispatchedTargetCodeImpl);
} // namespace

void FilterSubpixel3xRowHwy(
    const keel::u8* srcSubpixels,
    keel::u8* dstRgb,
    keel::u32 pixelWidth
) noexcept {
    HWY_DYNAMIC_DISPATCH(FilterSubpixel3xRowImpl)(srcSubpixels, dstRgb, pixelWidth);
}

void ToneMapScalarF32RowHwy(
    const keel::f32* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapScalarF32RowImpl)(src, dstAbgr, count, minV, invSpanLut, maxIdxF, toneAbgrLut);
}

void ToneMapScalarU16RowHwy(
    const keel::u16* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapScalarU16RowImpl)(src, dstAbgr, count, minV, invSpanLut, maxIdxF, toneAbgrLut);
}

void ToneMapScalarU8RowHwy(
    const keel::u8* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapScalarU8RowImpl)(src, dstAbgr, count, minV, invSpanLut, maxIdxF, toneAbgrLut);
}

void ComputeImageMinMaxSumF32Hwy(
    const keel::f32* src, keel::usize numPixels, keel::u32 chCount,
    keel::f32& outMin, keel::f32& outMax, keel::f64& outSum
) noexcept {
    HWY_DYNAMIC_DISPATCH(ComputeImageMinMaxSumF32Impl)(src, numPixels, chCount, outMin, outMax, outSum);
}

void ComputeImageMinMaxSumU16Hwy(
    const keel::u16* src, keel::usize numPixels, keel::u32 chCount,
    keel::f32& outMin, keel::f32& outMax, keel::f64& outSum
) noexcept {
    HWY_DYNAMIC_DISPATCH(ComputeImageMinMaxSumU16Impl)(src, numPixels, chCount, outMin, outMax, outSum);
}

void ComputeImageMinMaxSumU8Hwy(
    const keel::u8* src, keel::usize numPixels, keel::u32 chCount,
    keel::f32& outMin, keel::f32& outMax, keel::f64& outSum
) noexcept {
    HWY_DYNAMIC_DISPATCH(ComputeImageMinMaxSumU8Impl)(src, numPixels, chCount, outMin, outMax, outSum);
}

void ToneMapMultiChScalarF32RowHwy(
    const keel::f32* srcRow, keel::u32 chCount, keel::u32 mode, keel::u32* dstAbgr, keel::usize width,
    keel::f32 minV, keel::f32 invSpanLut, keel::f32 maxIdxF, const keel::u32* toneAbgrLut
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapMultiChScalarF32RowImpl)(srcRow, chCount, mode, dstAbgr, width, minV, invSpanLut, maxIdxF, toneAbgrLut);
}

void ToneMapMultiChScalarU16RowHwy(
    const keel::u16* srcRow, keel::u32 chCount, keel::u32 mode, keel::u32* dstAbgr, keel::usize width,
    keel::f32 minV, keel::f32 invSpanLut, keel::f32 maxIdxF, const keel::u32* toneAbgrLut
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapMultiChScalarU16RowImpl)(srcRow, chCount, mode, dstAbgr, width, minV, invSpanLut, maxIdxF, toneAbgrLut);
}

void ToneMapMultiChScalarU8RowHwy(
    const keel::u8* srcRow, keel::u32 chCount, keel::u32 mode, keel::u32* dstAbgr, keel::usize width,
    keel::f32 minV, keel::f32 invSpanLut, keel::f32 maxIdxF, const keel::u32* toneAbgrLut
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapMultiChScalarU8RowImpl)(srcRow, chCount, mode, dstAbgr, width, minV, invSpanLut, maxIdxF, toneAbgrLut);
}

void ToneMapRgbF32RowHwy(
    const keel::f32* srcRow, keel::u32 chCount, keel::u32* dstAbgr, keel::usize width,
    keel::f32 minV, keel::f32 invSpanLut, keel::f32 maxIdxF,
    const keel::u32* lutRAlpha, const keel::u32* lutGShift8, const keel::u32* lutBShift16
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapRgbF32RowImpl)(srcRow, chCount, dstAbgr, width, minV, invSpanLut, maxIdxF, lutRAlpha, lutGShift8, lutBShift16);
}

void ToneMapRgbU16RowHwy(
    const keel::u16* srcRow, keel::u32 chCount, keel::u32* dstAbgr, keel::usize width,
    keel::f32 minV, keel::f32 invSpanLut, keel::f32 maxIdxF,
    const keel::u32* lutRAlpha, const keel::u32* lutGShift8, const keel::u32* lutBShift16
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapRgbU16RowImpl)(srcRow, chCount, dstAbgr, width, minV, invSpanLut, maxIdxF, lutRAlpha, lutGShift8, lutBShift16);
}

void ToneMapRgbU8RowHwy(
    const keel::u8* srcRow, keel::u32 chCount, keel::u32* dstAbgr, keel::usize width,
    keel::f32 minV, keel::f32 invSpanLut, keel::f32 maxIdxF,
    const keel::u32* lutRAlpha, const keel::u32* lutGShift8, const keel::u32* lutBShift16
) noexcept {
    HWY_DYNAMIC_DISPATCH(ToneMapRgbU8RowImpl)(srcRow, chCount, dstAbgr, width, minV, invSpanLut, maxIdxF, lutRAlpha, lutGShift8, lutBShift16);
}

void BlitGrayscaleGlyphRowHwy(
    keel::u32* dstRow,
    const keel::u8* srcRow,
    keel::i32 spanW,
    keel::u32 srcR,
    keel::u32 srcG,
    keel::u32 srcB,
    keel::u32 srcA,
    keel::u32 srcLuma,
    keel::u32 srcOpaquePx,
    bool useGamma,
    const keel::u8* covLutDarkOnLight,
    const keel::u8* covLutLightOnDark,
    const keel::u16* toLinear12,
    const keel::u8* toSrgb8
) noexcept {
    HWY_DYNAMIC_DISPATCH(BlitGrayscaleGlyphRowImpl)(
        dstRow, srcRow, spanW, srcR, srcG, srcB, srcA, srcLuma, srcOpaquePx,
        useGamma, covLutDarkOnLight, covLutLightOnDark, toLinear12, toSrgb8
    );
}

void BlitSubpixelGlyphRowHwy(
    keel::u32* dstRow,
    const keel::u8* srcRowRgb,
    keel::i32 spanW,
    keel::usize idxR,
    keel::usize idxG,
    keel::usize idxB,
    keel::u32 srcR,
    keel::u32 srcG,
    keel::u32 srcB,
    keel::u32 srcA,
    keel::u32 srcLuma,
    keel::u32 srcOpaquePx,
    keel::i32 keepLightQ8,
    keel::i32 keepDarkQ8,
    bool useGamma,
    const keel::u8* covLutDarkOnLight,
    const keel::u8* covLutLightOnDark,
    const keel::u16* toLinear12,
    const keel::u8* toSrgb8
) noexcept {
    HWY_DYNAMIC_DISPATCH(BlitSubpixelGlyphRowImpl)(
        dstRow, srcRowRgb, spanW, idxR, idxG, idxB, srcR, srcG, srcB, srcA, srcLuma, srcOpaquePx,
        keepLightQ8, keepDarkQ8, useGamma, covLutDarkOnLight, covLutLightOnDark, toLinear12, toSrgb8
    );
}

keel::StringRef GetActiveHighwayTargetName() noexcept {
    const char* name = hwy::TargetName(HWY_DYNAMIC_DISPATCH(GetDispatchedTargetCodeImpl)());
    return (name != nullptr && name[0] != '\0') ? keel::StringRef(name) : keel::StringRef("Scalar");
}

} // namespace guikit::detail
#endif // HWY_ONCE

#endif // GUIKIT_WITH_HIGHWAY
