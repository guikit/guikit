#pragma once

#include "keel/core.h"
#include "keel/string.h"

namespace guikit::detail {

#if defined(GUIKIT_WITH_HIGHWAY) && GUIKIT_WITH_HIGHWAY

void FilterSubpixel3xRowHwy(
    const keel::u8* srcSubpixels,
    keel::u8* dstRgb,
    keel::u32 pixelWidth
) noexcept;

void ToneMapScalarF32RowHwy(
    const keel::f32* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept;

void ToneMapScalarU16RowHwy(
    const keel::u16* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept;

void ToneMapScalarU8RowHwy(
    const keel::u8* src,
    keel::u32* dstAbgr,
    keel::usize count,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept;

void ComputeImageMinMaxSumF32Hwy(
    const keel::f32* src,
    keel::usize numPixels,
    keel::u32 chCount,
    keel::f32& outMin,
    keel::f32& outMax,
    keel::f64& outSum
) noexcept;

void ComputeImageMinMaxSumU16Hwy(
    const keel::u16* src,
    keel::usize numPixels,
    keel::u32 chCount,
    keel::f32& outMin,
    keel::f32& outMax,
    keel::f64& outSum
) noexcept;

void ComputeImageMinMaxSumU8Hwy(
    const keel::u8* src,
    keel::usize numPixels,
    keel::u32 chCount,
    keel::f32& outMin,
    keel::f32& outMax,
    keel::f64& outSum
) noexcept;

// mode: 0 = Luminance, 1 = RedOnly, 2 = GreenOnly, 3 = BlueOnly
void ToneMapMultiChScalarF32RowHwy(
    const keel::f32* srcRow,
    keel::u32 chCount,
    keel::u32 mode,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept;

void ToneMapMultiChScalarU16RowHwy(
    const keel::u16* srcRow,
    keel::u32 chCount,
    keel::u32 mode,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept;

void ToneMapMultiChScalarU8RowHwy(
    const keel::u8* srcRow,
    keel::u32 chCount,
    keel::u32 mode,
    keel::u32* dstAbgr,
    keel::usize width,
    keel::f32 minV,
    keel::f32 invSpanLut,
    keel::f32 maxIdxF,
    const keel::u32* toneAbgrLut
) noexcept;

void ToneMapRgbF32RowHwy(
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
) noexcept;

void ToneMapRgbU16RowHwy(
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
) noexcept;

void ToneMapRgbU8RowHwy(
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
) noexcept;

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
) noexcept;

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
) noexcept;

#endif // GUIKIT_WITH_HIGHWAY

#if defined(GUIKIT_WITH_HIGHWAY) && GUIKIT_WITH_HIGHWAY
[[nodiscard]] keel::StringRef GetActiveHighwayTargetName() noexcept;
#else
[[nodiscard]] inline keel::StringRef GetActiveHighwayTargetName() noexcept { return "Scalar"; }
#endif

} // namespace guikit::detail
