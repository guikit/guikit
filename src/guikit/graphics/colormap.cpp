#include "guikit/graphics/colormap.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "keel/algo.h"
#include "keel/math.h"
#include "keel/static_array.h"

namespace guikit {

namespace {

struct RgbaStop {
    keel::f32 t;
    keel::u8 r;
    keel::u8 g;
    keel::u8 b;
};

[[nodiscard]] Color SampleGradientStops(keel::ArrayRef<RgbaStop> stops, keel::f32 t) noexcept {
    t = keel::clamp(t, 0.0f, 1.0f);
    if (stops.empty()) {
        return Color(0, 0, 0, 255);
    }
    for (keel::usize i = 0; i + 1 < stops.size(); ++i) {
        if (t >= stops[i].t && t <= stops[i + 1].t) {
            const keel::f32 span = keel::max(1e-5f, stops[i + 1].t - stops[i].t);
            const keel::f32 u = (t - stops[i].t) / span;
            const RgbaStop& s0 = stops[i];
            const RgbaStop& s1 = stops[i + 1];
            return Color(
                keel::as<keel::u8>(keel::clamp(
                    keel::round_i32(keel::lerp(keel::as<keel::f32>(s0.r), keel::as<keel::f32>(s1.r), u)), 0, 255
                )),
                keel::as<keel::u8>(keel::clamp(
                    keel::round_i32(keel::lerp(keel::as<keel::f32>(s0.g), keel::as<keel::f32>(s1.g), u)), 0, 255
                )),
                keel::as<keel::u8>(keel::clamp(
                    keel::round_i32(keel::lerp(keel::as<keel::f32>(s0.b), keel::as<keel::f32>(s1.b), u)), 0, 255
                )),
                255
            );
        }
    }
    const auto& last = stops.back();
    return Color(last.r, last.g, last.b, 255);
}

[[nodiscard]] keel::ArrayRef<RgbaStop> GetStopsForColormap(Colormap map) noexcept {
    static constexpr RgbaStop kGrayscale[] = {
        {0.00f,   0,   0,   0},
        {1.00f, 255, 255, 255}
    };
    static constexpr RgbaStop kBone[] = {
        {0.00f,   0,   0,   0},
        {0.375f, 84,  84, 116},
        {0.75f, 168, 199, 199},
        {1.00f, 255, 255, 255}
    };
    static constexpr RgbaStop kAmber[] = {
        {0.00f,   6,   4,   2},
        {0.30f,  72,  42,  12},
        {0.65f, 178, 116,  34},
        {0.88f, 242, 196,  92},
        {1.00f, 255, 248, 220}
    };
    static constexpr RgbaStop kInferno[] = {
        {0.00f,   6,   5,  18},
        {0.20f,  52,  15,  94},
        {0.44f, 138,  34, 106},
        {0.68f, 218,  78,  42},
        {0.88f, 250, 174,  20},
        {1.00f, 252, 252, 164}
    };
    static constexpr RgbaStop kMagma[] = {
        {0.00f,   8,   6,  24},
        {0.20f,  48,  18,  96},
        {0.42f, 126,  36, 130},
        {0.65f, 204,  68, 108},
        {0.85f, 248, 138,  98},
        {1.00f, 252, 244, 196}
    };
    static constexpr RgbaStop kViridis[] = {
        {0.00f,  18,  10,  46},
        {0.22f,  49,  64, 122},
        {0.46f,  36, 126, 141},
        {0.72f,  58, 182, 114},
        {0.88f, 144, 214,  68},
        {1.00f, 253, 231,  37}
    };
    static constexpr RgbaStop kPlasma[] = {
        {0.00f,  13,   8, 135},
        {0.25f, 106,   0, 168},
        {0.50f, 177,  42, 144},
        {0.75f, 225, 100,  98},
        {0.90f, 252, 166,  54},
        {1.00f, 240, 249,  33}
    };
    static constexpr RgbaStop kCividis[] = {
        {0.00f,   0,  32,  76},
        {0.25f,  42,  64, 108},
        {0.50f, 102, 105, 112},
        {0.75f, 166, 156,  86},
        {1.00f, 253, 234,  69}
    };
    static constexpr RgbaStop kTurbo[] = {
        {0.00f,  48,  18,  59},
        {0.15f,  70, 107, 227},
        {0.32f,  40, 188, 235},
        {0.50f, 108, 230, 118},
        {0.68f, 246, 200,  58},
        {0.84f, 244, 101,  22},
        {0.93f, 203,  42,   4},
        {1.00f, 122,   4,   3}
    };
    static constexpr RgbaStop kJet[] = {
        {0.00f,   5,   9,  20},
        {0.18f,  10,  38,  98},
        {0.40f,   8, 135, 175},
        {0.62f,  34, 197,  94},
        {0.82f, 250, 204,  21},
        {1.00f, 244,  63,  94}
    };
    static constexpr RgbaStop kCyanHot[] = {
        {0.00f,   7,  11,  24},
        {0.20f,  14,  52, 112},
        {0.42f,  14, 158, 218},
        {0.64f,  72, 226, 210},
        {0.84f, 249, 152,  36},
        {1.00f, 255, 250, 230}
    };
    static constexpr RgbaStop kHot[] = {
        {0.00f,   4,   0,   0},
        {0.35f, 185,   0,   0},
        {0.70f, 255, 165,   0},
        {0.90f, 255, 240,  90},
        {1.00f, 255, 255, 255}
    };
    static constexpr RgbaStop kRed[] = {
        {0.00f,   8,   4,   6},
        {0.25f,  48,   8,  14},
        {0.55f, 128,  18,  24},
        {0.82f, 220,  48,  38},
        {1.00f, 255, 165, 120}
    };
    static constexpr RgbaStop kGreen[] = {
        {0.00f,   4,  11,   8},
        {0.20f,   8,  38,  20},
        {0.48f,  16, 112,  48},
        {0.76f,  34, 212,  84},
        {0.92f, 134, 248, 158},
        {1.00f, 232, 255, 238}
    };
    static constexpr RgbaStop kBlue[] = {
        {0.00f,   4,   8,  18},
        {0.22f,   8,  28,  68},
        {0.48f,  14,  82, 158},
        {0.74f,  38, 178, 238},
        {0.92f, 145, 232, 255},
        {1.00f, 240, 252, 255}
    };
    static constexpr RgbaStop kGold[] = {
        {0.00f,   5,   8,  15},
        {0.15f,  24,  16,  12},
        {0.38f,  82,  42,  14},
        {0.62f, 168,  88,  20},
        {0.84f, 238, 168,  42},
        {1.00f, 255, 246, 195}
    };

    switch (map) {
        case Colormap::Grayscale: return kGrayscale;
        case Colormap::Bone:      return kBone;
        case Colormap::Amber:     return kAmber;
        case Colormap::Inferno:   return kInferno;
        case Colormap::Magma:     return kMagma;
        case Colormap::Viridis:   return kViridis;
        case Colormap::Plasma:    return kPlasma;
        case Colormap::Cividis:   return kCividis;
        case Colormap::Turbo:     return kTurbo;
        case Colormap::Jet:       return kJet;
        case Colormap::CyanHot:   return kCyanHot;
        case Colormap::Hot:       return kHot;
        case Colormap::Red:       return kRed;
        case Colormap::Green:     return kGreen;
        case Colormap::Blue:      return kBlue;
        case Colormap::Gold:      return kGold;
        case Colormap::Count:     break;
    }
    return kGrayscale;
}

constexpr keel::usize kColormapCount = keel::as<keel::usize>(Colormap::Count);

struct ColormapLutCache {
    keel::StaticArray<keel::StaticArray<Color, 256>, kColormapCount> colorNormal{};
    keel::StaticArray<keel::StaticArray<Color, 256>, kColormapCount> colorInverted{};
    keel::StaticArray<keel::StaticArray<keel::u32, 256>, kColormapCount> abgrNormal{};
    keel::StaticArray<keel::StaticArray<keel::u32, 256>, kColormapCount> abgrInverted{};

    ColormapLutCache() noexcept {
        for (keel::usize m = 0; m < kColormapCount; ++m) {
            const auto cmap = keel::from_underlying<Colormap>(m);
            const auto stops = GetStopsForColormap(cmap);
            for (keel::usize i = 0; i < 256; ++i) {
                const keel::f32 t = keel::as<keel::f32>(i) / 255.0f;
                const Color c = SampleGradientStops(stops, t);
                colorNormal[m][i] = c;
                abgrNormal[m][i] = PackAbgr(c);
            }
            for (keel::usize i = 0; i < 256; ++i) {
                colorInverted[m][i] = colorNormal[m][255 - i];
                abgrInverted[m][i] = abgrNormal[m][255 - i];
            }
        }
    }
};

[[nodiscard]] const ColormapLutCache& GetCache() noexcept {
    static const ColormapLutCache s_cache{};
    return s_cache;
}

[[nodiscard]] constexpr keel::usize SanitizeIndex(Colormap map) noexcept {
    const keel::usize idx = keel::as<keel::usize>(map);
    return idx < kColormapCount ? idx : 0u;
}

} // namespace

Color SampleColormap(Colormap map, keel::f32 t, bool invert) noexcept {
    t = keel::clamp(t, 0.0f, 1.0f);
    if (invert) {
        t = 1.0f - t;
    }
    return SampleGradientStops(GetStopsForColormap(map), t);
}

keel::u32 SampleColormapAbgr(Colormap map, keel::f32 t, bool invert) noexcept {
    return PackAbgr(SampleColormap(map, t, invert));
}

const keel::StaticArray<Color, 256>& GetColormapLut(Colormap map, bool invert) noexcept {
    const auto& cache = GetCache();
    const keel::usize idx = SanitizeIndex(map);
    return invert ? cache.colorInverted[idx] : cache.colorNormal[idx];
}

const keel::StaticArray<keel::u32, 256>& GetColormapLutAbgr(Colormap map, bool invert) noexcept {
    const auto& cache = GetCache();
    const keel::usize idx = SanitizeIndex(map);
    return invert ? cache.abgrInverted[idx] : cache.abgrNormal[idx];
}

void CopyColormapLutAbgr(Colormap map, keel::u32 outAbgr[256], bool invert) noexcept {
    if (!outAbgr) return;
    const auto& lut = GetColormapLutAbgr(map, invert);
    keel::copy_n(lut.data(), 256, outAbgr);
}

keel::StringRef GetColormapName(Colormap map) noexcept {
    const auto names = GetAllColormapNames();
    const keel::usize idx = SanitizeIndex(map);
    return names[idx];
}

keel::ArrayRef<keel::StringRef> GetAllColormapNames() noexcept {
    static constexpr keel::StaticArray<keel::StringRef, kColormapCount> kNames = {{
        "Grayscale",
        "Bone",
        "Amber",
        "Inferno",
        "Magma",
        "Viridis",
        "Plasma",
        "Cividis",
        "Turbo",
        "Jet",
        "CyanHot",
        "Hot",
        "Red",
        "Green",
        "Blue",
        "Gold"
    }};
    return kNames;
}

void DrawColormapBar(
    ICanvas& canvas,
    Rect rect,
    Colormap map,
    bool vertical,
    bool invert,
    keel::f32 cornerRadius,
    Color borderColor
) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const PixelGrid pg = PixelGrid::From(canvas);
    const Rect snappedRect = (borderColor.a > 0) ? pg.SnapRect(rect) : rect;
    const keel::u64 lutKey = keel::hash_args(
        keel::StringRef("GuiKit.ColormapLut"),
        keel::as<keel::u8>(map),
        vertical,
        invert
    );
    if (!vertical) {
        // Horizontal 256x1 pixel strip stretched smoothly by DrawCachedPixels (left = 0.0, right = 1.0)
        const auto& lut = GetColormapLutAbgr(map, invert);
        canvas.DrawCachedPixels(lutKey, 1u, {lut, 256, 1}, snappedRect, cornerRadius, 255);
    } else {
        // Vertical 1x256 pixel strip (top = 1.0, bottom = 0.0) backed by static LUT cache
        const auto& vertLut = GetColormapLutAbgr(map, !invert);
        canvas.DrawCachedPixels(lutKey, 1u, {vertLut, 1, 256}, snappedRect, cornerRadius, 255);
    }
    if (borderColor.a > 0) {
        canvas.DrawRoundRect(snappedRect, cornerRadius, Color::Transparent(), borderColor, pg.UnitStepDp());
    }
}

} // namespace guikit
