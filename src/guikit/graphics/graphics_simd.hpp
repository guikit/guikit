#pragma once

#include "keel/core.h"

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

#endif // GUIKIT_WITH_HIGHWAY

} // namespace guikit::detail
