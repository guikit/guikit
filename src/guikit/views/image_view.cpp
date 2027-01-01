#include "guikit/views/image_view.hpp"
#include "guikit/layout/element.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/surfaces/sidebar.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/display/histogram.hpp"
#include "guikit/controls/switch.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/graphics/graphics_simd.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/layout/grid.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/surfaces/box.hpp"
#include "guikit/surfaces/card.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/controls/checkbox.hpp"
#include "guikit/fields/select.hpp"
#include "guikit/controls/slider.hpp"
#include "guikit/display/text.hpp"
#include "keel/array.h"
#include "keel/bits.h"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/static_array.h"
#include "keel/string.h"

namespace guikit {

namespace {

constexpr keel::usize kHistBins = 256;
constexpr keel::usize kToneLutSize = 4096;
constexpr keel::f32 kDefaultImageViewHeightDp = 620.0f;
constexpr keel::f32 kDefaultImageViewMinHeightDp = 360.0f;

[[nodiscard]] constexpr keel::f32 ResolveEffectiveMinHeightDp(const ImageViewOptions& opts) noexcept {
    const keel::f32 minH = opts.minHeight.value_or(kDefaultImageViewMinHeightDp);
    if (opts.height.IsStretch()) {
        return minH;
    }
    if (opts.height.IsFixed()) {
        return keel::max(minH, opts.height.Dp());
    }
    return keel::max(minH, kDefaultImageViewHeightDp);
}

[[nodiscard]] keel::f32 ReadSampleAsFloat(const ImageViewData& data, keel::usize index) noexcept {
    if (!data.rawPixels || index >= data.sampleCount) {
        return 0.0f;
    }
    switch (data.format) {
        case ImageSampleFormat::Float32:
            return static_cast<const keel::f32*>(data.rawPixels)[index];
        case ImageSampleFormat::UInt16:
            return keel::as<keel::f32>(static_cast<const keel::u16*>(data.rawPixels)[index]);
        case ImageSampleFormat::UInt8:
            return keel::as<keel::f32>(static_cast<const keel::u8*>(data.rawPixels)[index]);
    }
    return 0.0f;
}

[[nodiscard]] keel::StaticArray<keel::f32, 4> ReadPixelChannels(const ImageViewData& data, keel::u32 sx, keel::u32 sy) noexcept {
    keel::StaticArray<keel::f32, 4> out{0.0f, 0.0f, 0.0f, 1.0f};
    if (data.Empty() || sx >= data.width || sy >= data.height) {
        return out;
    }
    const keel::usize base = (keel::as<keel::usize>(sy) * data.width + sx) * data.channels;
    if (data.channels <= 2u) {
        const keel::f32 v = ReadSampleAsFloat(data, base);
        out[0] = v;
        out[1] = v;
        out[2] = v;
        out[3] = (data.channels == 2u) ? ReadSampleAsFloat(data, base + 1u) : 1.0f;
    } else {
        out[0] = ReadSampleAsFloat(data, base + 0);
        out[1] = ReadSampleAsFloat(data, base + 1);
        out[2] = ReadSampleAsFloat(data, base + 2);
        out[3] = (data.channels >= 4u) ? ReadSampleAsFloat(data, base + 3) : 1.0f;
    }
    return out;
}

[[nodiscard]] constexpr keel::f32 ComputeLuminance(keel::f32 r, keel::f32 g, keel::f32 b) noexcept {
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

template <typename T>
[[nodiscard]] inline keel::f32 SampleAsFloat(T v) noexcept {
    return keel::as<keel::f32>(v);
}

constexpr keel::StringRef kImageViewFragGlsl = R"(
#ifdef GL_ES
precision highp float;
#endif
varying vec2 v_uv;

uniform vec2 u_GridDims; // x=texCols, y=texRows
uniform vec3 u_BgColor;
uniform vec4 u_Params[8];
// u_Params[0]: Master curve (normLow, normInvWin, invGamma, invertFlag)
// u_Params[1]: Red curve    (normLow, normInvWin, invGamma, invertFlag)
// u_Params[2]: Green curve  (normLow, normInvWin, invGamma, invertFlag)
// u_Params[3]: Blue curve   (normLow, normInvWin, invGamma, invertFlag)
// u_Params[4]: Visible display rect in [0..dispW]x[0..dispH]: (dispX0, dispY0, dispSpanX, dispSpanY)
// u_Params[5]: Dimensions   (srcW, srcH, dispW, dispH)
// u_Params[6]: Transform    (rotation 0..3, flipH 0/1, flipV 0/1, mode 0..5)
// u_Params[7]: View/Grid    (zoom, gridAlpha, 0, 0)
uniform sampler2D u_DataTex;
uniform sampler2D u_LutTex;

float decodeRG16(vec4 texel) {
    return (texel.r * 65280.0 + texel.g * 255.0) / 65535.0;
}

float evalCurve(float v, vec4 c) {
    float t = clamp((v - c.x) * c.y, 0.0, 1.0);
    if (abs(c.z - 1.0) > 0.001) {
        t = pow(max(t, 1.0e-6), c.z);
    }
    if (c.w > 0.5) {
        t = 1.0 - t;
    }
    return clamp(t, 0.0, 1.0);
}

float fetchPlaneSample(float x, float y, float offX, float offY) {
    vec2 uv = vec2((x + offX + 0.5) / u_GridDims.x, (y + offY + 0.5) / u_GridDims.y);
    return decodeRG16(texture2D(u_DataTex, uv));
}

float samplePlaneFiltered(float x0, float x1, float wx, float y0, float y1, float wy, float offX, float offY) {
    float v00 = fetchPlaneSample(x0, y0, offX, offY);
    float v10 = fetchPlaneSample(x1, y0, offX, offY);
    float v01 = fetchPlaneSample(x0, y1, offX, offY);
    float v11 = fetchPlaneSample(x1, y1, offX, offY);
    float v0 = v00 + wx * (v10 - v00);
    float v1 = v01 + wx * (v11 - v01);
    return v0 + wy * (v1 - v0);
}

vec3 sampleLut(float t) {
    float u = (clamp(t, 0.0, 1.0) * 255.0 + 0.5) / 256.0;
    return texture2D(u_LutTex, vec2(u, 0.5)).rgb;
}

void main() {
    float dx = u_Params[4].x + v_uv.x * u_Params[4].z;
    float dy = u_Params[4].y + v_uv.y * u_Params[4].w;

    float srcW = u_Params[5].x;
    float srcH = u_Params[5].y;
    float dispW = u_Params[5].z;
    float dispH = u_Params[5].w;

    float rx = (u_Params[6].y > 0.5) ? (dispW - dx) : dx;
    float ry = (u_Params[6].z > 0.5) ? (dispH - dy) : dy;
    float rot = u_Params[6].x;

    float sx = rx;
    float sy = ry;
    if (rot > 0.5 && rot < 1.5) {
        sx = ry;
        sy = srcH - rx;
    } else if (rot >= 1.5 && rot < 2.5) {
        sx = srcW - rx;
        sy = srcH - ry;
    } else if (rot >= 2.5) {
        sx = srcW - ry;
        sy = rx;
    }

    float fx = clamp(sx - 0.5, 0.0, max(0.0, srcW - 1.0));
    float fy = clamp(sy - 0.5, 0.0, max(0.0, srcH - 1.0));
    float x0 = floor(fx);
    float y0 = floor(fy);
    float x1 = min(max(0.0, srcW - 1.0), x0 + 1.0);
    float y1 = min(max(0.0, srcH - 1.0), y0 + 1.0);
    float tx = fx - x0;
    float ty = fy - y0;

    float zoom = max(0.05, u_Params[7].x);
    float wx = (zoom > 1.25) ? clamp((tx - 0.5) * zoom + 0.5, 0.0, 1.0) : tx;
    float wy = (zoom > 1.25) ? clamp((ty - 0.5) * zoom + 0.5, 0.0, 1.0) : ty;

    float mode = u_Params[6].w;
    vec3 rgb = u_BgColor;

    if (mode < 0.5) {
        float s = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, 0.0);
        float t = evalCurve(s, u_Params[0]);
        rgb = sampleLut(t);
    } else if (mode < 1.5) {
        float s = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, 0.0);
        float t = evalCurve(evalCurve(s, u_Params[1]), u_Params[0]);
        rgb = sampleLut(t);
    } else if (mode < 2.5) {
        float s = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, srcW, 0.0);
        float t = evalCurve(evalCurve(s, u_Params[2]), u_Params[0]);
        rgb = sampleLut(t);
    } else if (mode < 3.5) {
        float s = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, srcH);
        float t = evalCurve(evalCurve(s, u_Params[3]), u_Params[0]);
        rgb = sampleLut(t);
    } else if (mode < 4.5) {
        float r = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, 0.0);
        float g = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, srcW, 0.0);
        float b = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, srcH);
        float lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        float t = evalCurve(lum, u_Params[0]);
        rgb = sampleLut(t);
    } else {
        float r = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, 0.0);
        float g = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, srcW, 0.0);
        float b = samplePlaneFiltered(x0, x1, wx, y0, y1, wy, 0.0, srcH);
        float tr = evalCurve(evalCurve(r, u_Params[1]), u_Params[0]);
        float tg = evalCurve(evalCurve(g, u_Params[2]), u_Params[0]);
        float tb = evalCurve(evalCurve(b, u_Params[3]), u_Params[0]);
        rgb = vec3(tr, tg, tb);
    }

    float gridAlpha = u_Params[7].y;
    if (gridAlpha > 0.001) {
        float gx = min(fract(dx), 1.0 - fract(dx)) * zoom;
        float gy = min(fract(dy), 1.0 - fract(dy)) * zoom;
        float gMask = 1.0 - clamp(min(gx, gy) - 0.5, 0.0, 1.0);
        rgb = mix(rgb, vec3(1.0, 1.0, 1.0), gMask * gridAlpha);
    }

    gl_FragColor = vec4(rgb, 1.0);
}
)";

[[nodiscard]] GpuFloat4 PackNormalizedTransfer(
    const ChannelTransferParams& tp,
    keel::f32 dataMin,
    keel::f32 dataSpan
) noexcept {
    const keel::f32 invSpan = 1.0f / keel::max(1e-5f, dataSpan);
    const keel::f32 normLo = (tp.Low() - dataMin) * invSpan;
    const keel::f32 normWin = keel::max(1e-6f, tp.window * invSpan);
    const keel::f32 safeGamma = keel::clamp(tp.gamma, 0.05f, 10.0f);
    return GpuFloat4{normLo, 1.0f / normWin, 1.0f / safeGamma, tp.invert ? 1.0f : 0.0f};
}

[[nodiscard]] keel::u64 ComputeImageFingerprint(const ImageViewData& data) noexcept {
    if (data.Empty()) {
        return 0;
    }
    if (data.dataGeneration != 0) {
        return keel::hash_args(data.dataGeneration, data.width, data.height, data.channels, keel::as<keel::u8>(data.format));
    }
    keel::u64 h = keel::hash_args(data.width, data.height, data.channels, keel::as<keel::u8>(data.format), data.sampleCount);
    const keel::usize probes = keel::min<keel::usize>(64, data.sampleCount);
    for (keel::usize i = 0; i < probes; ++i) {
        const keel::usize idx = (i * (data.sampleCount - 1)) / keel::max<keel::usize>(1, probes - 1);
        const keel::f32 v = ReadSampleAsFloat(data, idx);
        const keel::u32 bits = keel::bit_cast<keel::u32>(v);
        keel::hash_append(h, bits);
    }
    return h;
}

/// Forward and inverse coordinate mapping between Source Image (srcW x srcH) and Oriented Display Image (dispW x dispH).
struct OrientedDimensions {
    keel::u32 srcW{0};
    keel::u32 srcH{0};
    keel::u32 dispW{0};
    keel::u32 dispH{0};
    ImageRotation rotation{ImageRotation::Deg0};
    bool flipH{false};
    bool flipV{false};

    static constexpr OrientedDimensions Compute(
        keel::u32 w,
        keel::u32 h,
        ImageRotation rot,
        bool fh,
        bool fv
    ) noexcept {
        const bool swapped = (rot == ImageRotation::Deg90 || rot == ImageRotation::Deg270);
        return OrientedDimensions{
            .srcW = w,
            .srcH = h,
            .dispW = swapped ? h : w,
            .dispH = swapped ? w : h,
            .rotation = rot,
            .flipH = fh,
            .flipV = fv
        };
    }

    /// Maps integer display pixel (dx, dy) in [0..dispW-1]x[0..dispH-1] to source pixel (sx, sy) in [0..srcW-1]x[0..srcH-1].
    constexpr void DisplayToSourcePx(keel::u32 dx, keel::u32 dy, keel::u32& outSx, keel::u32& outSy) const noexcept {
        const keel::u32 rx = flipH ? (dispW - 1 - dx) : dx;
        const keel::u32 ry = flipV ? (dispH - 1 - dy) : dy;
        switch (rotation) {
            case ImageRotation::Deg0:
                outSx = rx;
                outSy = ry;
                break;
            case ImageRotation::Deg90:
                outSx = ry;
                outSy = srcH - 1 - rx;
                break;
            case ImageRotation::Deg180:
                outSx = srcW - 1 - rx;
                outSy = srcH - 1 - ry;
                break;
            case ImageRotation::Deg270:
                outSx = srcW - 1 - ry;
                outSy = rx;
                break;
        }
    }

    /// Maps continuous display coordinates (dx, dy) in [0..dispW]x[0..dispH] to source coordinates (sx, sy).
    [[nodiscard]] constexpr Vec2 DisplayToSourceContinuous(Vec2 d) const noexcept {
        const keel::f32 rx = flipH ? (keel::as<keel::f32>(dispW) - d.x) : d.x;
        const keel::f32 ry = flipV ? (keel::as<keel::f32>(dispH) - d.y) : d.y;
        switch (rotation) {
            case ImageRotation::Deg0:
                return {rx, ry};
            case ImageRotation::Deg90:
                return {ry, keel::as<keel::f32>(srcH) - rx};
            case ImageRotation::Deg180:
                return {keel::as<keel::f32>(srcW) - rx, keel::as<keel::f32>(srcH) - ry};
            case ImageRotation::Deg270:
                return {keel::as<keel::f32>(srcW) - ry, rx};
        }
        return {rx, ry};
    }

    /// Maps continuous source coordinates (sx, sy) in [0..srcW]x[0..srcH] to display coordinates (dx, dy).
    [[nodiscard]] constexpr Vec2 SourceToDisplayContinuous(Vec2 s) const noexcept {
        keel::f32 rx = s.x;
        keel::f32 ry = s.y;
        switch (rotation) {
            case ImageRotation::Deg0:
                rx = s.x;
                ry = s.y;
                break;
            case ImageRotation::Deg90:
                rx = keel::as<keel::f32>(srcH) - s.y;
                ry = s.x;
                break;
            case ImageRotation::Deg180:
                rx = keel::as<keel::f32>(srcW) - s.x;
                ry = keel::as<keel::f32>(srcH) - s.y;
                break;
            case ImageRotation::Deg270:
                rx = s.y;
                ry = keel::as<keel::f32>(srcW) - s.x;
                break;
        }
        const keel::f32 dx = flipH ? (keel::as<keel::f32>(dispW) - rx) : rx;
        const keel::f32 dy = flipV ? (keel::as<keel::f32>(dispH) - ry) : ry;
        return {dx, dy};
    }
};

struct ProfileCrossSection {
    bool active{false};
    bool dragging{false};
    Vec2 startSrc{0.0f, 0.0f};
    Vec2 endSrc{0.0f, 0.0f};
    keel::Array<keel::f32> samplesLum{};
    keel::Array<keel::f32> samplesR{};
    keel::Array<keel::f32> samplesG{};
    keel::Array<keel::f32> samplesB{};
    keel::f32 minVal{0.0f};
    keel::f32 maxVal{0.0f};
    keel::f32 meanVal{0.0f};

    void Recompute(const ImageViewData& data) {
        samplesLum.clear();
        samplesR.clear();
        samplesG.clear();
        samplesB.clear();
        minVal = 0.0f;
        maxVal = 0.0f;
        meanVal = 0.0f;
        if (!active || data.Empty()) {
            return;
        }

        const keel::f32 dx = endSrc.x - startSrc.x;
        const keel::f32 dy = endSrc.y - startSrc.y;
        const keel::f32 dist = keel::hypot(dx, dy);
        const keel::i32 n = keel::clamp(keel::round_i32(dist) + 1, 2, 2048);

        samplesLum.resize(keel::as<keel::usize>(n));
        if (data.channels >= 3) {
            samplesR.resize(keel::as<keel::usize>(n));
            samplesG.resize(keel::as<keel::usize>(n));
            samplesB.resize(keel::as<keel::usize>(n));
        }

        keel::f32 mn = 1e30f;
        keel::f32 mx = -1e30f;
        keel::f64 sum = 0.0;

        for (keel::i32 i = 0; i < n; ++i) {
            const keel::f32 t = (n > 1) ? (keel::as<keel::f32>(i) / keel::as<keel::f32>(n - 1)) : 0.0f;
            const keel::u32 sx = keel::min(data.width - 1, keel::as<keel::u32>(keel::max(0.0f, keel::floor(startSrc.x + t * dx))));
            const keel::u32 sy = keel::min(data.height - 1, keel::as<keel::u32>(keel::max(0.0f, keel::floor(startSrc.y + t * dy))));
            const auto ch = ReadPixelChannels(data, sx, sy);

            if (data.channels == 1) {
                const keel::f32 v = ch[0];
                samplesLum[keel::as<keel::usize>(i)] = v;
                if (v < mn) mn = v;
                if (v > mx) mx = v;
                sum += keel::as<keel::f64>(v);
            } else {
                const keel::f32 lum = ComputeLuminance(ch[0], ch[1], ch[2]);
                samplesLum[keel::as<keel::usize>(i)] = lum;
                samplesR[keel::as<keel::usize>(i)] = ch[0];
                samplesG[keel::as<keel::usize>(i)] = ch[1];
                samplesB[keel::as<keel::usize>(i)] = ch[2];
                mn = keel::min(keel::min(mn, ch[0]), keel::min(ch[1], ch[2]));
                mx = keel::max(keel::max(mx, ch[0]), keel::max(ch[1], ch[2]));
                sum += keel::as<keel::f64>(lum);
            }
        }

        minVal = (mn <= mx) ? mn : 0.0f;
        maxVal = (mn <= mx) ? mx : 0.0f;
        meanVal = keel::as<keel::f32>(sum / keel::as<keel::f64>(n));
    }
};

struct ImageViewInternalState {
    keel::u64 cachedDataFp{0};
    keel::f32 dataMin{0.0f};
    keel::f32 dataMax{65535.0f};
    keel::f32 dataMean{0.0f};
    keel::StaticArray<keel::u32, kHistBins> binsLum{};
    keel::StaticArray<keel::u32, kHistBins> binsR{};
    keel::StaticArray<keel::u32, kHistBins> binsG{};
    keel::StaticArray<keel::u32, kHistBins> binsB{};

    // Cached tone-mapped & oriented ABGR8888 display buffer (used when GPU shaders are unavailable/disabled)
    keel::u64 renderParamsKey{0};
    keel::u64 cachedRenderKey{0};
    keel::u32 displayW{0};
    keel::u32 displayH{0};
    keel::Array<keel::u32> displayAbgr{};

    // Cached source field for GPU shader rendering (Mono: [H x W], RGB: 2x2 quadrant [2H x 2W])
    keel::u64 gpuFieldFp{0};
    keel::u32 gpuFieldRows{0};
    keel::u32 gpuFieldCols{0};
    keel::Array<keel::f32> gpuField{};

    [[nodiscard]] static bool SupportsGpuFieldDimensions(const ImageViewData& data) noexcept {
        if (data.Empty()) {
            return false;
        }
        if (data.channels <= 2u) {
            return data.width <= 4096u && data.height <= 4096u;
        }
        return data.width <= 2048u && data.height <= 2048u;
    }

    void TrimInactiveCaches() noexcept {
        displayAbgr = keel::Array<keel::u32>{};
        gpuField = keel::Array<keel::f32>{};
        renderParamsKey = 0;
        cachedRenderKey = 0;
        gpuFieldFp = 0;
        gpuFieldRows = 0;
        gpuFieldCols = 0;
        displayW = 0;
        displayH = 0;
    }

    // Viewport camera state
    keel::f32 zoom{1.0f};
    Vec2 pan{0.0f, 0.0f};
    bool fitPending{true};
    keel::f32 lastCanvasW{0.0f};
    keel::f32 lastCanvasH{0.0f};
    Rect lastCanvasRect{};
    SidebarMode sidebarMode{SidebarMode::Expanded};
    bool sidebarModeInitialized{false};
    bool panning{false};
    Vec2 panGrabMouse{0.0f, 0.0f};
    Vec2 panGrabStart{0.0f, 0.0f};

    // Direct Ctrl+LMB Window/Level drag state
    bool wlDragging{false};
    Vec2 wlGrabMouse{0.0f, 0.0f};
    keel::f32 wlGrabWindow{1.0f};
    keel::f32 wlGrabLevel{0.5f};

    // Double-click detector
    keel::f64 lastClickTimeSec{-10.0};
    Vec2 lastClickPos{0.0f, 0.0f};

    // RMB Line Profile state
    ProfileCrossSection profile{};

    // Fallback internal params when caller calls the overload without ImageViewParams&
    ImageViewParams internalParams{};

    void EnsureStatsAndHistogram(const ImageViewData& data, ImageViewParams& params) {
        if (data.Empty()) {
            cachedDataFp = 0;
            dataMin = 0.0f;
            dataMax = 1.0f;
            binsLum.fill(0);
            binsR.fill(0);
            binsG.fill(0);
            binsB.fill(0);
            return;
        }

        const keel::u64 fp = ComputeImageFingerprint(data);
        if (fp == cachedDataFp && params.initialized) {
            return;
        }

        const bool firstLoad = (cachedDataFp == 0) || !params.initialized;
        cachedDataFp = fp;

        keel::f32 mn = 1e30f;
        keel::f32 mx = -1e30f;
        keel::f64 sum = 0.0;
        const keel::usize numPixels = keel::as<keel::usize>(data.width) * data.height;
        const keel::u32 chCount = data.channels;

        [[maybe_unused]] auto computeMinMax = [&](auto typeTag) noexcept {
            using T = decltype(typeTag);
            const T* src = static_cast<const T*>(data.rawPixels);
            if (chCount <= 2u) {
                for (keel::usize i = 0; i < numPixels; ++i) {
                    const keel::f32 v = SampleAsFloat(src[i * chCount]);
                    if (keel::is_finite(v)) {
                        if (v < mn) mn = v;
                        if (v > mx) mx = v;
                        sum += keel::as<keel::f64>(v);
                    }
                }
            } else {
                const bool hasG = (chCount >= 2u);
                const bool hasB = (chCount >= 3u);
                for (keel::usize i = 0; i < numPixels; ++i) {
                    const keel::usize base = i * chCount;
                    const keel::f32 r = SampleAsFloat(src[base]);
                    const keel::f32 g = hasG ? SampleAsFloat(src[base + 1u]) : r;
                    const keel::f32 b = hasB ? SampleAsFloat(src[base + 2u]) : r;
                    if (keel::is_finite(r) && keel::is_finite(g) && keel::is_finite(b)) {
                        mn = keel::min(keel::min(mn, r), keel::min(g, b));
                        mx = keel::max(keel::max(mx, r), keel::max(g, b));
                        sum += keel::as<keel::f64>(ComputeLuminance(r, g, b));
                    }
                }
            }
        };

        switch (data.format) {
#if defined(GUIKIT_WITH_HIGHWAY) && GUIKIT_WITH_HIGHWAY
            case ImageSampleFormat::Float32:
                detail::ComputeImageMinMaxSumF32Hwy(static_cast<const keel::f32*>(data.rawPixels), numPixels, chCount, mn, mx, sum);
                break;
            case ImageSampleFormat::UInt16:
                detail::ComputeImageMinMaxSumU16Hwy(static_cast<const keel::u16*>(data.rawPixels), numPixels, chCount, mn, mx, sum);
                break;
            case ImageSampleFormat::UInt8:
                detail::ComputeImageMinMaxSumU8Hwy(static_cast<const keel::u8*>(data.rawPixels), numPixels, chCount, mn, mx, sum);
                break;
#else
            case ImageSampleFormat::Float32: computeMinMax(keel::f32{}); break;
            case ImageSampleFormat::UInt16:  computeMinMax(keel::u16{}); break;
            case ImageSampleFormat::UInt8:   computeMinMax(keel::u8{});  break;
#endif
        }

        if (mn > mx) {
            mn = 0.0f;
            mx = (data.format == ImageSampleFormat::UInt16) ? 65535.0f : 255.0f;
        } else if (mx - mn < 1e-5f) {
            mx = mn + 1.0f;
        }

        dataMin = mn;
        dataMax = mx;
        dataMean = keel::as<keel::f32>(sum / keel::as<keel::f64>(keel::max<keel::usize>(1, numPixels)));

        binsLum.fill(0);
        binsR.fill(0);
        binsG.fill(0);
        binsB.fill(0);

        const keel::f32 scale = keel::as<keel::f32>(kHistBins - 1) / (dataMax - dataMin);
        const keel::f32 maxBinF = keel::as<keel::f32>(kHistBins - 1);
        auto fillBins = [&](auto typeTag) noexcept {
            using T = decltype(typeTag);
            const T* src = static_cast<const T*>(data.rawPixels);
            if (chCount <= 2u) {
                for (keel::usize i = 0; i < numPixels; ++i) {
                    const keel::f32 v = SampleAsFloat(src[i * chCount]);
                    if (keel::is_finite(v)) {
                        const keel::usize bin = keel::as<keel::usize>(keel::clamp((v - dataMin) * scale, 0.0f, maxBinF));
                        binsLum[bin]++;
                    }
                }
            } else {
                const bool hasG = (chCount >= 2u);
                const bool hasB = (chCount >= 3u);
                for (keel::usize i = 0; i < numPixels; ++i) {
                    const keel::usize base = i * chCount;
                    const keel::f32 r = SampleAsFloat(src[base]);
                    const keel::f32 g = hasG ? SampleAsFloat(src[base + 1u]) : r;
                    const keel::f32 b = hasB ? SampleAsFloat(src[base + 2u]) : r;
                    const keel::f32 lum = ComputeLuminance(r, g, b);
                    const keel::usize bL = keel::as<keel::usize>(keel::clamp((lum - dataMin) * scale, 0.0f, maxBinF));
                    const keel::usize bR = keel::as<keel::usize>(keel::clamp((r - dataMin) * scale, 0.0f, maxBinF));
                    const keel::usize bG = keel::as<keel::usize>(keel::clamp((g - dataMin) * scale, 0.0f, maxBinF));
                    const keel::usize bB = keel::as<keel::usize>(keel::clamp((b - dataMin) * scale, 0.0f, maxBinF));
                    binsLum[bL]++;
                    binsR[bR]++;
                    binsG[bG]++;
                    binsB[bB]++;
                }
            }
        };

        switch (data.format) {
            case ImageSampleFormat::Float32: fillBins(keel::f32{}); break;
            case ImageSampleFormat::UInt16:  fillBins(keel::u16{}); break;
            case ImageSampleFormat::UInt8:   fillBins(keel::u8{});  break;
        }

        if (firstLoad) {
            const keel::f32 initMin = (data.format == ImageSampleFormat::UInt8 && params.autoStrength == AutoWindowStrength::Off) ? 0.0f : dataMin;
            const keel::f32 initMax = (data.format == ImageSampleFormat::UInt8 && params.autoStrength == AutoWindowStrength::Off) ? 255.0f : dataMax;
            for (auto& ch : params.channels) {
                ch.ResetToRange(initMin, initMax);
            }
            params.initialized = true;
            fitPending = true;
        }
        if (profile.active) {
            profile.Recompute(data);
        }
    }

    void SyncOrientationAndParamsKey(const ImageViewData& data, const ImageViewParams& params) noexcept {
        if (data.Empty()) {
            displayW = 0;
            displayH = 0;
            renderParamsKey = 0;
            return;
        }
        const OrientedDimensions od = OrientedDimensions::Compute(
            data.width, data.height, params.rotation, params.flipHorizontal, params.flipVertical
        );
        if (displayW != od.dispW || displayH != od.dispH) {
            fitPending = true;
            displayW = od.dispW;
            displayH = od.dispH;
        }
        keel::u64 rKey = keel::hash_args(
            cachedDataFp,
            od.dispW,
            od.dispH,
            keel::as<keel::u8>(params.rotation),
            params.flipHorizontal,
            params.flipVertical,
            keel::as<keel::u8>(params.displayChannel),
            keel::as<keel::u8>(params.colormap)
        );
        for (const auto& ch : params.channels) {
            keel::hash_append(rKey, ch.window, ch.level, ch.gamma, ch.invert);
        }
        renderParamsKey = rKey;
    }

    void EnsureGpuField(const ImageViewData& data) {
        if (!SupportsGpuFieldDimensions(data)) {
            return;
        }
        if (gpuFieldFp == cachedDataFp && !gpuField.empty()) {
            return;
        }
        gpuFieldFp = cachedDataFp;
        const keel::u32 srcW = data.width;
        const keel::u32 srcH = data.height;
        const keel::u32 chCount = data.channels;
        const keel::f32 fillVal = dataMin;

        auto packTyped = [&](auto typeTag) noexcept {
            using T = decltype(typeTag);
            const T* src = static_cast<const T*>(data.rawPixels);
            if (chCount <= 2u) {
                const keel::usize n = keel::as<keel::usize>(srcW) * srcH;
                for (keel::usize i = 0; i < n; ++i) {
                    const keel::f32 v = SampleAsFloat(src[i * chCount]);
                    gpuField[i] = keel::is_finite(v) ? v : fillVal;
                }
            } else {
                const keel::u32 stride = gpuFieldCols;
                for (keel::u32 y = 0; y < srcH; ++y) {
                    keel::f32* dstR = gpuField.data() + keel::as<keel::usize>(y) * stride;
                    keel::f32* dstG = dstR + srcW;
                    keel::f32* dstB = gpuField.data() + keel::as<keel::usize>(y + srcH) * stride;
                    const T* srcRow = src + keel::as<keel::usize>(y) * srcW * chCount;
                    for (keel::u32 x = 0; x < srcW; ++x) {
                        const keel::usize off = keel::as<keel::usize>(x) * chCount;
                        const keel::f32 r = SampleAsFloat(srcRow[off + 0u]);
                        const keel::f32 g = SampleAsFloat(srcRow[off + 1u]);
                        const keel::f32 b = SampleAsFloat(srcRow[off + 2u]);
                        dstR[x] = keel::is_finite(r) ? r : fillVal;
                        dstG[x] = keel::is_finite(g) ? g : fillVal;
                        dstB[x] = keel::is_finite(b) ? b : fillVal;
                    }
                }
            }
        };

        if (chCount <= 2u) {
            gpuFieldRows = srcH;
            gpuFieldCols = srcW;
            gpuField.resize(keel::as<keel::usize>(gpuFieldRows) * gpuFieldCols);
        } else {
            gpuFieldRows = srcH * 2u;
            gpuFieldCols = srcW * 2u;
            gpuField.resize(keel::as<keel::usize>(gpuFieldRows) * gpuFieldCols, fillVal);
        }

        switch (data.format) {
            case ImageSampleFormat::Float32: packTyped(keel::f32{}); break;
            case ImageSampleFormat::UInt16:  packTyped(keel::u16{}); break;
            case ImageSampleFormat::UInt8:   packTyped(keel::u8{});  break;
        }
    }

    void EnsureDisplayPixels(const ImageViewData& data, const ImageViewParams& params) {
        SyncOrientationAndParamsKey(data, params);
        if (data.Empty()) {
            displayAbgr.clear();
            cachedRenderKey = 0;
            return;
        }

        const OrientedDimensions od = OrientedDimensions::Compute(
            data.width, data.height, params.rotation, params.flipHorizontal, params.flipVertical
        );
        const auto pixelCountOpt = keel::checked_mul(keel::as<keel::usize>(od.dispW), keel::as<keel::usize>(od.dispH));
        if (!pixelCountOpt) {
            displayW = 0;
            displayH = 0;
            displayAbgr.clear();
            cachedRenderKey = 0;
            return;
        }
        const keel::usize pixelCount = *pixelCountOpt;

        if (renderParamsKey == cachedRenderKey && displayW == od.dispW && displayH == od.dispH &&
            displayAbgr.size() == pixelCount) {
            return;
        }

        cachedRenderKey = renderParamsKey;
        displayAbgr.resize(pixelCount);

        const keel::f32 minV = dataMin;
        const keel::f32 spanV = keel::max(1e-5f, dataMax - dataMin);
        const keel::f32 invSpanLut = keel::as<keel::f32>(kToneLutSize - 1) / spanV;
        const keel::f32 maxIdxF = keel::as<keel::f32>(kToneLutSize - 1);
        const keel::u32 srcW = data.width;
        const keel::u32 chCount = data.channels;
        const bool isScalarMode = (chCount <= 2u) || (params.displayChannel != ImageDisplayChannel::CompositeRgb);

        if (isScalarMode) {
            const ChannelTransferParams* activeTp = &params.channels[0];
            if (chCount >= 3u) {
                if (params.displayChannel == ImageDisplayChannel::RedOnly) activeTp = &params.channels[1];
                else if (params.displayChannel == ImageDisplayChannel::GreenOnly) activeTp = &params.channels[2];
                else if (params.displayChannel == ImageDisplayChannel::BlueOnly) activeTp = &params.channels[3];
            }

            const auto& cmapLut = GetColormapLutAbgr(params.colormap, false);
            keel::StaticArray<keel::u32, kToneLutSize> toneAbgrLut{};
            for (keel::usize i = 0; i < kToneLutSize; ++i) {
                const keel::f32 val = minV + (keel::as<keel::f32>(i) / maxIdxF) * spanV;
                keel::f32 t = activeTp->Evaluate(val);
                if (chCount >= 3u && params.displayChannel != ImageDisplayChannel::CompositeRgb &&
                    params.displayChannel != ImageDisplayChannel::LuminanceOnly) {
                    t = params.channels[0].Evaluate(minV + t * spanV);
                }
                const keel::usize cIdx = keel::as<keel::usize>(keel::clamp(keel::round_i32(t * 255.0f), 0, 255));
                toneAbgrLut[i] = cmapLut[cIdx];
            }

            auto fillScalarTyped = [&](auto typeTag) noexcept {
                using T = decltype(typeTag);
                const T* src = static_cast<const T*>(data.rawPixels);
                const ImageDisplayChannel dispCh = params.displayChannel;
#if defined(GUIKIT_WITH_HIGHWAY) && GUIKIT_WITH_HIGHWAY
                // Fast contiguous SIMD row path for unrotated images (supports both normal and flipV)
                if (od.rotation == ImageRotation::Deg0 && !od.flipH) {
                    const keel::u32 mode = (chCount <= 2u) ? 1u
                        : (dispCh == ImageDisplayChannel::RedOnly) ? 1u
                        : (dispCh == ImageDisplayChannel::GreenOnly) ? 2u
                        : (dispCh == ImageDisplayChannel::BlueOnly) ? 3u
                        : 0u;
                    for (keel::u32 dy = 0u; dy < displayH; ++dy) {
                        const keel::u32 sy = od.flipV ? (displayH - 1u - dy) : dy;
                        const T* rowIn = src + keel::as<keel::usize>(sy) * srcW * chCount;
                        keel::u32* rowOut = displayAbgr.data() + keel::as<keel::usize>(dy) * displayW;
                        if (chCount == 1u) {
                            if constexpr (sizeof(T) == sizeof(keel::f32)) {
                                detail::ToneMapScalarF32RowHwy(
                                    reinterpret_cast<const keel::f32*>(rowIn), rowOut, displayW, minV, invSpanLut, maxIdxF, toneAbgrLut.data()
                                );
                            } else if constexpr (sizeof(T) == sizeof(keel::u16)) {
                                detail::ToneMapScalarU16RowHwy(
                                    reinterpret_cast<const keel::u16*>(rowIn), rowOut, displayW, minV, invSpanLut, maxIdxF, toneAbgrLut.data()
                                );
                            } else {
                                detail::ToneMapScalarU8RowHwy(
                                    reinterpret_cast<const keel::u8*>(rowIn), rowOut, displayW, minV, invSpanLut, maxIdxF, toneAbgrLut.data()
                                );
                            }
                        } else {
                            if constexpr (sizeof(T) == sizeof(keel::f32)) {
                                detail::ToneMapMultiChScalarF32RowHwy(
                                    reinterpret_cast<const keel::f32*>(rowIn), chCount, mode, rowOut, displayW, minV, invSpanLut, maxIdxF, toneAbgrLut.data()
                                );
                            } else if constexpr (sizeof(T) == sizeof(keel::u16)) {
                                detail::ToneMapMultiChScalarU16RowHwy(
                                    reinterpret_cast<const keel::u16*>(rowIn), chCount, mode, rowOut, displayW, minV, invSpanLut, maxIdxF, toneAbgrLut.data()
                                );
                            } else {
                                detail::ToneMapMultiChScalarU8RowHwy(
                                    reinterpret_cast<const keel::u8*>(rowIn), chCount, mode, rowOut, displayW, minV, invSpanLut, maxIdxF, toneAbgrLut.data()
                                );
                            }
                        }
                    }
                    return;
                }
#endif
                for (keel::u32 dy = 0; dy < displayH; ++dy) {
                    keel::u32* rowOut = displayAbgr.data() + keel::as<keel::usize>(dy) * displayW;
                    for (keel::u32 dx = 0; dx < displayW; ++dx) {
                        keel::u32 sx = 0, sy = 0;
                        od.DisplayToSourcePx(dx, dy, sx, sy);
                        keel::f32 sample = 0.0f;
                        const keel::usize base = (keel::as<keel::usize>(sy) * srcW + sx) * chCount;
                        if (chCount <= 2u) {
                            sample = SampleAsFloat(src[base]);
                        } else if (dispCh == ImageDisplayChannel::RedOnly) {
                            sample = SampleAsFloat(src[base]);
                        } else if (dispCh == ImageDisplayChannel::GreenOnly) {
                            sample = (chCount >= 2u) ? SampleAsFloat(src[base + 1u]) : SampleAsFloat(src[base]);
                        } else if (dispCh == ImageDisplayChannel::BlueOnly) {
                            sample = (chCount >= 3u) ? SampleAsFloat(src[base + 2u]) : SampleAsFloat(src[base]);
                        } else {
                            const keel::f32 r = SampleAsFloat(src[base]);
                            const keel::f32 g = (chCount >= 2u) ? SampleAsFloat(src[base + 1u]) : r;
                            const keel::f32 b = (chCount >= 3u) ? SampleAsFloat(src[base + 2u]) : r;
                            sample = ComputeLuminance(r, g, b);
                        }
                        const keel::usize lutIdx = keel::as<keel::usize>(keel::clamp((sample - minV) * invSpanLut, 0.0f, maxIdxF));
                        rowOut[dx] = toneAbgrLut[lutIdx];
                    }
                }
            };

            switch (data.format) {
                case ImageSampleFormat::Float32: fillScalarTyped(keel::f32{}); break;
                case ImageSampleFormat::UInt16:  fillScalarTyped(keel::u16{}); break;
                case ImageSampleFormat::UInt8:   fillScalarTyped(keel::u8{});  break;
            }
        } else {
            keel::StaticArray<keel::u8, kToneLutSize> lutR{};
            keel::StaticArray<keel::u8, kToneLutSize> lutG{};
            keel::StaticArray<keel::u8, kToneLutSize> lutB{};

            for (keel::usize i = 0; i < kToneLutSize; ++i) {
                const keel::f32 val = minV + (keel::as<keel::f32>(i) / maxIdxF) * spanV;
                const keel::f32 tr = params.channels[0].Evaluate(minV + params.channels[1].Evaluate(val) * spanV);
                const keel::f32 tg = params.channels[0].Evaluate(minV + params.channels[2].Evaluate(val) * spanV);
                const keel::f32 tb = params.channels[0].Evaluate(minV + params.channels[3].Evaluate(val) * spanV);
                lutR[i] = keel::as<keel::u8>(keel::clamp(keel::round_i32(tr * 255.0f), 0, 255));
                lutG[i] = keel::as<keel::u8>(keel::clamp(keel::round_i32(tg * 255.0f), 0, 255));
                lutB[i] = keel::as<keel::u8>(keel::clamp(keel::round_i32(tb * 255.0f), 0, 255));
            }

            auto fillRgbTyped = [&](auto typeTag) noexcept {
                using T = decltype(typeTag);
                const T* src = static_cast<const T*>(data.rawPixels);
#if defined(GUIKIT_WITH_HIGHWAY) && GUIKIT_WITH_HIGHWAY
                if (chCount >= 3u && od.rotation == ImageRotation::Deg0 && !od.flipH) {
                    keel::StaticArray<keel::u32, kToneLutSize> lutRAlpha{};
                    keel::StaticArray<keel::u32, kToneLutSize> lutGShift8{};
                    keel::StaticArray<keel::u32, kToneLutSize> lutBShift16{};
                    for (keel::usize i = 0; i < kToneLutSize; ++i) {
                        lutRAlpha[i] = 0xFF000000u | keel::as<keel::u32>(lutR[i]);
                        lutGShift8[i] = keel::as<keel::u32>(lutG[i]) << 8u;
                        lutBShift16[i] = keel::as<keel::u32>(lutB[i]) << 16u;
                    }
                    for (keel::u32 dy = 0u; dy < displayH; ++dy) {
                        const keel::u32 sy = od.flipV ? (displayH - 1u - dy) : dy;
                        const T* rowIn = src + keel::as<keel::usize>(sy) * srcW * chCount;
                        keel::u32* rowOut = displayAbgr.data() + keel::as<keel::usize>(dy) * displayW;
                        if constexpr (sizeof(T) == sizeof(keel::f32)) {
                            detail::ToneMapRgbF32RowHwy(
                                reinterpret_cast<const keel::f32*>(rowIn), chCount, rowOut, displayW,
                                minV, invSpanLut, maxIdxF, lutRAlpha.data(), lutGShift8.data(), lutBShift16.data()
                            );
                        } else if constexpr (sizeof(T) == sizeof(keel::u16)) {
                            detail::ToneMapRgbU16RowHwy(
                                reinterpret_cast<const keel::u16*>(rowIn), chCount, rowOut, displayW,
                                minV, invSpanLut, maxIdxF, lutRAlpha.data(), lutGShift8.data(), lutBShift16.data()
                            );
                        } else {
                            detail::ToneMapRgbU8RowHwy(
                                reinterpret_cast<const keel::u8*>(rowIn), chCount, rowOut, displayW,
                                minV, invSpanLut, maxIdxF, lutRAlpha.data(), lutGShift8.data(), lutBShift16.data()
                            );
                        }
                    }
                    return;
                }
#endif
                for (keel::u32 dy = 0; dy < displayH; ++dy) {
                    keel::u32* rowOut = displayAbgr.data() + keel::as<keel::usize>(dy) * displayW;
                    for (keel::u32 dx = 0; dx < displayW; ++dx) {
                        keel::u32 sx = 0, sy = 0;
                        od.DisplayToSourcePx(dx, dy, sx, sy);
                        const keel::usize base = (keel::as<keel::usize>(sy) * srcW + sx) * chCount;
                        const keel::f32 r = SampleAsFloat(src[base]);
                        const keel::f32 g = SampleAsFloat(src[base + 1u]);
                        const keel::f32 b = SampleAsFloat(src[base + 2u]);
                        const keel::usize ir = keel::as<keel::usize>(keel::clamp((r - minV) * invSpanLut, 0.0f, maxIdxF));
                        const keel::usize ig = keel::as<keel::usize>(keel::clamp((g - minV) * invSpanLut, 0.0f, maxIdxF));
                        const keel::usize ib = keel::as<keel::usize>(keel::clamp((b - minV) * invSpanLut, 0.0f, maxIdxF));
                        rowOut[dx] = PackAbgr(Color(lutR[ir], lutG[ig], lutB[ib], 255));
                    }
                }
            };

            switch (data.format) {
                case ImageSampleFormat::Float32: fillRgbTyped(keel::f32{}); break;
                case ImageSampleFormat::UInt16:  fillRgbTyped(keel::u16{}); break;
                case ImageSampleFormat::UInt8:   fillRgbTyped(keel::u8{});  break;
            }
        }
    }
};

struct ViewportLayoutGeom {
    Rect outerRect{};
    Rect canvasRect{};
    Rect statusRect{};
    bool hasStatusBar{false};

    static ViewportLayoutGeom Compute(
        const Rect& box,
        const ImageViewOptions& opts
    ) noexcept {
        ViewportLayoutGeom g{};
        g.outerRect = box;
        constexpr keel::f32 scale = 1.0f;
        g.hasStatusBar = opts.showStatusBar && (box.h >= 90.0f * scale);
        const keel::f32 botH = g.hasStatusBar ? (26.0f * scale) : 0.0f;
        if (g.hasStatusBar) {
            g.statusRect = Rect(box.x + 1.0f, box.Bottom() - botH - 1.0f, keel::max(0.0f, box.w - 2.0f), botH);
        }
        const keel::f32 canvasY = box.y + 1.0f;
        const keel::f32 canvasH = keel::max(16.0f, box.h - 2.0f - botH);
        g.canvasRect = Rect(box.x + 1.0f, canvasY, keel::max(16.0f, box.w - 2.0f), canvasH);
        return g;
    }
};

void FitImageToCanvas(ImageViewInternalState& st, const Rect& canvasRect) noexcept {
    if (st.displayW == 0 || st.displayH == 0 || canvasRect.w <= 4.0f || canvasRect.h <= 4.0f) {
        return;
    }
    const keel::f32 pad = 16.0f;
    const keel::f32 availW = keel::max(16.0f, canvasRect.w - pad * 2.0f);
    const keel::f32 availH = keel::max(16.0f, canvasRect.h - pad * 2.0f);
    const keel::f32 zx = availW / keel::as<keel::f32>(st.displayW);
    const keel::f32 zy = availH / keel::as<keel::f32>(st.displayH);
    st.zoom = keel::clamp(keel::min(zx, zy), 0.05f, 64.0f);
    st.pan.x = (canvasRect.w - keel::as<keel::f32>(st.displayW) * st.zoom) * 0.5f;
    st.pan.y = (canvasRect.h - keel::as<keel::f32>(st.displayH) * st.zoom) * 0.5f;
    st.fitPending = false;
}

void ZoomAroundPoint(ImageViewInternalState& st, const Rect& canvasRect, Vec2 focusScreenPt, keel::f32 newZoom) noexcept {
    newZoom = keel::clamp(newZoom, 0.05f, 64.0f);
    const keel::f32 relX = focusScreenPt.x - canvasRect.x;
    const keel::f32 relY = focusScreenPt.y - canvasRect.y;
    const keel::f32 imgX = (relX - st.pan.x) / keel::max(1e-4f, st.zoom);
    const keel::f32 imgY = (relY - st.pan.y) / keel::max(1e-4f, st.zoom);
    st.zoom = newZoom;
    st.pan.x = relX - imgX * st.zoom;
    st.pan.y = relY - imgY * st.zoom;
    st.fitPending = false;
}

struct ImageViewViewportPayload {
    ImageViewData data{};
    ImageViewParams params{};
    ImageViewOptions opts{};
    ImageViewResponse resp{};
    ImageViewInternalState* state{nullptr};
};

ImageViewResponse RunViewportNode(
    Context& ctx,
    Id id,
    const ImageViewData& data,
    ImageViewParams& params,
    ImageViewInternalState& st,
    const ImageViewOptions& opts,
    bool standaloneElement
) {
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    constexpr keel::f32 scale = 1.0f;

    Response baseRes = ctx.Interact(id);
    ImageViewResponse res{};
    static_cast<Response&>(res) = baseRes;

    const Rect boxRect = baseRes.rect;

    const ViewportLayoutGeom vgeom = ViewportLayoutGeom::Compute(boxRect, opts);
    const Rect cr = vgeom.canvasRect;
    st.lastCanvasRect = cr;

    if (keel::abs(cr.w - st.lastCanvasW) > 2.0f || keel::abs(cr.h - st.lastCanvasH) > 2.0f) {
        st.fitPending = true;
        st.lastCanvasW = cr.w;
        st.lastCanvasH = cr.h;
    }

    if (st.fitPending && cr.w > 32.0f && cr.h > 32.0f && st.displayW > 0 && st.displayH > 0) {
        FitImageToCanvas(st, cr);
    }

    const Vec2 mouse = ctx.GetMousePos();
    const KeyModifiers mods = ctx.GetKeyModifiers();
    const OrientedDimensions od = OrientedDimensions::Compute(
        data.width, data.height, params.rotation, params.flipHorizontal, params.flipVertical
    );

    // 1. Canvas Viewport Interactions (Unified 2-Finger Pinch/Pan, Wheel & Key Zoom, Pan, Ctrl+LMB W/L Drag, Double-Click Fit/100%, RMB Line Profile)
    const bool inCanvas = cr.Contains(mouse);
    if (!effectiveDisabled && !data.Empty()) {
        const ZoomInputResult zr = InteractZoom(ctx, id, cr, st.zoom, {
            .minZoom = 0.05f,
            .maxZoom = 64.0f,
            .defaultZoom = 1.0f,
            .step = 1.15f,
            .mode = ZoomStepMode::Exponential,
            .wheelRequiresPrimary = false,
            .hovered = baseRes.hovered && inCanvas,
            .focused = ctx.IsFocused(id)
        });
        if (zr.activePinch) {
            st.panning = false;
            st.wlDragging = false;
        }
        if (zr.panChanged) {
            st.pan = st.pan + zr.panDelta;
            res.changed = true;
        }
        if (zr.resetTriggered) {
            FitImageToCanvas(st, cr);
            res.changed = true;
        } else if (zr.zoomChanged) {
            ZoomAroundPoint(st, cr, zr.focalPos, zr.zoom);
            res.changed = true;
        }

        // LMB / MMB Press: Double-click Fit/100%, Ctrl+LMB W/L drag, or Pan
        if (baseRes.hovered && inCanvas && ctx.IsMouseClicked()) {
            const keel::f64 nowSec = ctx.GetCurrentTime();
            const keel::f32 clickDist = keel::hypot(mouse.x - st.lastClickPos.x, mouse.y - st.lastClickPos.y);
            if (baseRes.doubleClicked || ((nowSec - st.lastClickTimeSec) < 0.32 && clickDist < 8.0f * scale)) {
                if (keel::abs(st.zoom - 1.0f) < 0.05f) {
                    FitImageToCanvas(st, cr);
                } else {
                    ZoomAroundPoint(st, cr, mouse, 1.0f);
                }
                st.lastClickTimeSec = -10.0;
                st.panning = false;
                st.wlDragging = false;
                res.changed = true;
            } else {
                st.lastClickTimeSec = nowSec;
                st.lastClickPos = mouse;

                if (opts.enableCtrlWlDrag && mods.IsPrimary()) {
                    const keel::usize chIdx = keel::as<keel::usize>(params.activeHistChannel);
                    st.wlDragging = true;
                    st.wlGrabMouse = mouse;
                    st.wlGrabWindow = params.channels[chIdx].window;
                    st.wlGrabLevel = params.channels[chIdx].level;
                } else {
                    st.panning = true;
                    st.panGrabMouse = mouse;
                    st.panGrabStart = st.pan;
                }
            }
        }

        if (baseRes.hovered && inCanvas && ctx.IsMiddleMouseClicked()) {
            st.panning = true;
            st.panGrabMouse = mouse;
            st.panGrabStart = st.pan;
        }

        if (st.wlDragging) {
            if (ctx.IsMouseDown()) {
                ctx.ClaimTouchDrag();
                ctx.SetActiveId(id);
                const keel::usize chIdx = keel::as<keel::usize>(params.activeHistChannel);
                const keel::f32 domainSpan = keel::max(1e-4f, st.dataMax - st.dataMin);
                const keel::f32 sensitivity = (mods.shift ? 0.25f : 1.0f) * (domainSpan / 320.0f);
                const keel::f32 dx = mouse.x - st.wlGrabMouse.x;
                const keel::f32 dy = mouse.y - st.wlGrabMouse.y;
                params.channels[chIdx].window = keel::clamp(st.wlGrabWindow + dx * sensitivity, domainSpan * 0.002f, domainSpan * 2.0f);
                params.channels[chIdx].level  = keel::clamp(st.wlGrabLevel  - dy * sensitivity, st.dataMin, st.dataMax);
                params.autoStrength = AutoWindowStrength::Off;
                res.paramsChanged = true;
                res.changed = true;
                res.pressed = true;
            } else {
                st.wlDragging = false;
                if (ctx.GetActiveId() == id) {
                    ctx.SetActiveId(Id::Null());
                }
            }
        }

        if (st.panning) {
            if (ctx.IsMouseDown() || ctx.IsMiddleMouseDown()) {
                ctx.SetActiveId(id);
                st.pan.x = st.panGrabStart.x + (mouse.x - st.panGrabMouse.x);
                st.pan.y = st.panGrabStart.y + (mouse.y - st.panGrabMouse.y);
                st.fitPending = false;
                res.pressed = true;
            } else {
                st.panning = false;
                if (ctx.GetActiveId() == id) {
                    ctx.SetActiveId(Id::Null());
                }
            }
        }

        // RMB Line Profile Tool
        if (opts.enableLineProfile) {
            auto screenToSourceClamped = [&](Vec2 scrPt) noexcept -> Vec2 {
                const keel::f32 dispX = keel::clamp((scrPt.x - cr.x - st.pan.x) / keel::max(1e-4f, st.zoom), 0.0f, keel::as<keel::f32>(od.dispW));
                const keel::f32 dispY = keel::clamp((scrPt.y - cr.y - st.pan.y) / keel::max(1e-4f, st.zoom), 0.0f, keel::as<keel::f32>(od.dispH));
                const Vec2 srcPt = od.DisplayToSourceContinuous({dispX, dispY});
                return {
                    keel::clamp(srcPt.x, 0.0f, keel::as<keel::f32>( keel::max(1u, data.width) - 1)),
                    keel::clamp(srcPt.y, 0.0f, keel::as<keel::f32>( keel::max(1u, data.height) - 1))
                };
            };

            if (baseRes.hovered && inCanvas && ctx.IsRightMouseClicked()) {
                st.profile.active = true;
                st.profile.dragging = true;
                st.profile.startSrc = screenToSourceClamped(mouse);
                st.profile.endSrc = st.profile.startSrc;
                st.profile.Recompute(data);
                res.changed = true;
            }

            if (st.profile.dragging) {
                if (ctx.IsRightMouseDown()) {
                    ctx.SetActiveId(id);
                    st.profile.endSrc = screenToSourceClamped(mouse);
                    st.profile.Recompute(data);
                    res.pressed = true;
                } else {
                    st.profile.dragging = false;
                    if (ctx.GetActiveId() == id) {
                        ctx.SetActiveId(Id::Null());
                    }
                    if (keel::hypot(st.profile.endSrc.x - st.profile.startSrc.x,
                                   st.profile.endSrc.y - st.profile.startSrc.y) < 1.5f) {
                        // Simple right-click clears the profile overlay
                        st.profile.active = false;
                    }
                }
            }
        }
    } else {
        if (!ctx.IsMouseDown() && !ctx.IsMiddleMouseDown()) {
            st.panning = false;
            st.wlDragging = false;
        }
        if (!ctx.IsRightMouseDown()) {
            st.profile.dragging = false;
        }
    }

    // Sync params key; rebuild CPU display pixels only when GPU shaders are unavailable/disabled
    if (res.paramsChanged) {
        st.SyncOrientationAndParamsKey(data, params);
        const ICanvas* ac = ctx.GetCanvas();
        const bool gpuActive = (ac != nullptr && ac->SupportsGpuShaders() && ImageViewInternalState::SupportsGpuFieldDimensions(data));
        if (!gpuActive) {
            st.EnsureDisplayPixels(data, params);
        }
    }

    // 3. Populate Cursor Pixel Readout & Telemetry
    if (baseRes.hovered && inCanvas && !data.Empty() && st.displayW > 0 && st.displayH > 0) {
        const keel::f32 dispX = (mouse.x - cr.x - st.pan.x) / keel::max(1e-4f, st.zoom);
        const keel::f32 dispY = (mouse.y - cr.y - st.pan.y) / keel::max(1e-4f, st.zoom);
        if (dispX >= 0.0f && dispY >= 0.0f &&
            dispX < keel::as<keel::f32>(st.displayW) && dispY < keel::as<keel::f32>(st.displayH)) {
            keel::u32 sx = 0, sy = 0;
            od.DisplayToSourcePx(keel::as<keel::u32>(dispX), keel::as<keel::u32>(dispY), sx, sy);
            res.cursorInsideImage = true;
            res.cursorImageX = sx;
            res.cursorImageY = sy;
            res.cursorSample = ReadPixelChannels(data, sx, sy);
            res.cursorLuminance = (data.channels == 1)
                ? res.cursorSample[0]
                : ComputeLuminance(res.cursorSample[0], res.cursorSample[1], res.cursorSample[2]);
        }
    }

    res.zoom = st.zoom;
    res.panOffset = st.pan;
    res.dataMin = st.dataMin;
    res.dataMax = st.dataMax;
    res.profileActive = st.profile.active;
    res.profileStartPx = st.profile.startSrc;
    res.profileEndPx = st.profile.endSrc;
    res.profileSampleCount = keel::as<keel::u32>(st.profile.samplesLum.size());
    res.profileMin = st.profile.minVal;
    res.profileMax = st.profile.maxVal;
    res.profileMean = st.profile.meanVal;

    if (baseRes.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, baseRes.rect);
    }

    // 4. Create Scene Graph Node for the Viewport
    Node* node = ctx.CreateNode(NodeType::ImageView, id);
    auto* payload = ctx.AllocPayload<ImageViewViewportPayload>();
    payload->data = data;
    payload->params = params;
    payload->opts = opts;
    payload->opts.tooltip = ctx.AllocText(opts.tooltip);
    payload->resp = res;
    payload->state = &st;
    node->SetPayload(payload);

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = baseRes.hovered;
    node->active = res.pressed;
    node->focused = baseRes.focused;

    const keel::f32 effectiveMinHDp = ResolveEffectiveMinHeightDp(opts);
    const keel::f32 innerMinH = keel::max(96.0f, effectiveMinHDp - (opts.showTopToolbar ? 38.0f : 0.0f));

    if (standaloneElement) {
        ControlSpec ctrlSpec{};
        ctrlSpec.width = opts.width;
        ctrlSpec.defaultWidthMode = SizeMode::Stretch;
        if (opts.height.IsFixed()) {
            ctrlSpec.height = effectiveMinHDp;
        } else if (opts.height.IsStretch()) {
            ctrlSpec.height = opts.height;
        } else {
            ctrlSpec.height = SizeMode::Fit;
        }
        ctrlSpec.minHeight = effectiveMinHDp;
        Control::SetupNode(ctx, node, ctrlSpec);
    } else {
        node->widthMode = SizeMode::Stretch;
        node->flexGrow = 1.0f;
        node->heightMode = SizeMode::Stretch;
        node->minHeight = innerMinH;
        ctx.AdaptChildToContainer(node);
    }

    const bool trackCursorReadout = vgeom.hasStatusBar && res.cursorInsideImage;
    node->visualHash = keel::hash_args(
        node->type,
        st.renderParamsKey,
        st.zoom,
        st.pan.x,
        st.pan.y,
        trackCursorReadout,
        trackCursorReadout ? res.cursorImageX : 0u,
        trackCursorReadout ? res.cursorImageY : 0u,
        st.profile.active,
        st.profile.startSrc.x,
        st.profile.startSrc.y,
        st.profile.endSrc.x,
        st.profile.endSrc.y,
        opts.showStatusBar,
        opts.background,
        opts.border,
        activeSize,
        effectiveDisabled
    );

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* c, const UiTheme& th) noexcept -> Vec2 {
        const auto* p = n->As<ImageViewViewportPayload>();
        if (!p) return {0.0f, 0.0f};
        ImageViewOptions effOpts = p->opts;
        if (n->widthMode == SizeMode::Stretch && !effOpts.width.IsFixed()) {
            effOpts.width = SizeMode::Stretch;
        }
        return detail::ImageView::Measure(p->data, effOpts, n->uiSize, c, th, availableWidth);
    };

    node->renderFn = [](const Node* n, ICanvas& c, const UiTheme& th) noexcept {
        const auto* p = n->As<ImageViewViewportPayload>();
        if (!p || !p->state) return;

        const ImageViewData& d = p->data;
        const ImageViewParams& prm = p->params;
        const ImageViewOptions& o = p->opts;
        const ImageViewResponse& resp = p->resp;
        ImageViewInternalState& s = *p->state;
        constexpr keel::f32 scale = 1.0f;

        const Rect box = n->computedRect;
        if (box.w <= 8.0f || box.h <= 8.0f) return;

        const keel::f32 rad = o.border.radius.has_value() ? *o.border.radius : th.GetRadius(n->uiSize);
        const Color defaultBgOuter = th.palette.surface.WithAlpha(255u);
        const Color bgOuter   = th.ResolveColor(o.background, n->hovered, n->active, n->disabled, defaultBgOuter);
        const Color bgCanvas  = th.palette.inputBackground.WithAlpha(255u);
        const Color barBg     = th.palette.surfaceElevated.WithAlpha(255u);
        const Color borderCol = th.ResolveColor(o.border.color, n->hovered, n->active, n->disabled, th.palette.borderSubtle);
        const keel::f32 borderW   = (o.border.width > 0.0f) ? o.border.width : 1.0f;
        const keel::f32 smallFs = th.GetFontSize(TextRole::LabelSmall) * 0.92f;

        const PixelGrid pg = PixelGrid::From(c);
        c.DrawRoundRect(pg.SnapRect(box), rad, bgOuter, borderCol, pg.StrokeDp(borderW));

        const ViewportLayoutGeom vg = ViewportLayoutGeom::Compute(box, o);
        const Rect cr = vg.canvasRect;
        s.lastCanvasRect = cr;

        if (keel::abs(cr.w - s.lastCanvasW) > 2.0f || keel::abs(cr.h - s.lastCanvasH) > 2.0f) {
            s.fitPending = true;
            s.lastCanvasW = cr.w;
            s.lastCanvasH = cr.h;
        }

        if (s.fitPending && cr.w > 32.0f && cr.h > 32.0f && s.displayW > 0 && s.displayH > 0) {
            FitImageToCanvas(s, cr);
        }

        // 1. Main Image Viewport Area (snapped to physical pixel grid for seam-free GPU/hybrid rendering)
        const Rect snappedCr = pg.SnapRect(cr);
        c.PushClip(snappedCr);
        c.DrawRect(snappedCr, bgCanvas);

        if (!d.Empty() && s.displayW > 0 && s.displayH > 0) {
            const keel::f32 dispWf = keel::as<keel::f32>(s.displayW);
            const keel::f32 dispHf = keel::as<keel::f32>(s.displayH);
            const Rect rawDestRect(
                cr.x + s.pan.x,
                cr.y + s.pan.y,
                dispWf * s.zoom,
                dispHf * s.zoom
            );
            const Rect destRect = pg.SnapRect(rawDestRect);
            const Rect visibleDest = destRect.Intersect(snappedCr);

            bool drawnOnGpu = false;
            if (c.SupportsGpuShaders() && ImageViewInternalState::SupportsGpuFieldDimensions(d)) {
                if (visibleDest.w <= 0.5f || visibleDest.h <= 0.5f) {
                    drawnOnGpu = true; // Panned completely off-viewport
                } else if (destRect.w > 0.5f && destRect.h > 0.5f) {
                    s.EnsureGpuField(d);
                    if (!s.gpuField.empty() && s.gpuFieldRows > 0u && s.gpuFieldCols > 0u) {
                        const keel::f32 spanV = keel::max(1e-5f, s.dataMax - s.dataMin);
                        const keel::f32 invDestW = 1.0f / keel::max(1e-4f, destRect.w);
                        const keel::f32 invDestH = 1.0f / keel::max(1e-4f, destRect.h);
                        const keel::f32 dispX0 = (visibleDest.x - destRect.x) * invDestW * dispWf;
                        const keel::f32 dispY0 = (visibleDest.y - destRect.y) * invDestH * dispHf;
                        const keel::f32 dispSpanX = visibleDest.w * invDestW * dispWf;
                        const keel::f32 dispSpanY = visibleDest.h * invDestH * dispHf;

                        keel::f32 shaderMode = 0.0f; // 0=mono / 2-ch luminance
                        if (d.channels >= 3u) {
                            switch (prm.displayChannel) {
                                case ImageDisplayChannel::RedOnly:       shaderMode = 1.0f; break;
                                case ImageDisplayChannel::GreenOnly:     shaderMode = 2.0f; break;
                                case ImageDisplayChannel::BlueOnly:      shaderMode = 3.0f; break;
                                case ImageDisplayChannel::LuminanceOnly: shaderMode = 4.0f; break;
                                case ImageDisplayChannel::CompositeRgb:  shaderMode = 5.0f; break;
                            }
                        }

                        const keel::f32 gridAlpha = (o.showPixelGridAtHighZoom && s.zoom >= 12.0f)
                            ? (keel::clamp((s.zoom - 10.0f) * 4.0f, 18.0f, 75.0f) / 255.0f)
                            : 0.0f;
                        const keel::f32 effPxZoom = s.zoom * keel::max(0.25f, c.GetScale());

                        GpuShaderPassDesc pass{};
                        pass.widgetId = keel::hash_args(keel::StringRef("ImageView.Gpu"), n->id.value);
                        pass.shader = GpuShaderSource{
                            .shaderId = "guikit.imageview.v1",
                            .glslEs2 = kImageViewFragGlsl
                        };
                        pass.plotRect = visibleDest;
                        pass.clipRect = visibleDest;
                        pass.bgColor = bgCanvas;
                        pass.dataField = keel::MdRef<keel::f32, 2>(s.gpuField.as_ref(), s.gpuFieldRows, s.gpuFieldCols);
                        pass.fullGeneration = (s.cachedDataFp != 0u) ? s.cachedDataFp : 1u;
                        pass.dataNormOffset = s.dataMin;
                        pass.dataNormScale = spanV;
                        pass.colormapId = keel::as<keel::u8>(prm.colormap);
                        pass.lutAbgr256 = GetColormapLutAbgr(prm.colormap, false);
                        pass.params[0] = PackNormalizedTransfer(prm.channels[0], s.dataMin, spanV);
                        pass.params[1] = PackNormalizedTransfer(prm.channels[1], s.dataMin, spanV);
                        pass.params[2] = PackNormalizedTransfer(prm.channels[2], s.dataMin, spanV);
                        pass.params[3] = PackNormalizedTransfer(prm.channels[3], s.dataMin, spanV);
                        pass.params[4] = GpuFloat4{dispX0, dispY0, dispSpanX, dispSpanY};
                        pass.params[5] = GpuFloat4{
                            keel::as<keel::f32>(d.width),
                            keel::as<keel::f32>(d.height),
                            dispWf,
                            dispHf
                        };
                        pass.params[6] = GpuFloat4{
                            keel::as<keel::f32>(keel::as<keel::u8>(prm.rotation)),
                            prm.flipHorizontal ? 1.0f : 0.0f,
                            prm.flipVertical ? 1.0f : 0.0f,
                            shaderMode
                        };
                        pass.params[7] = GpuFloat4{effPxZoom, gridAlpha, 0.0f, 0.0f};
                        drawnOnGpu = c.DrawGpuShaderPass(pass, /*punchHole=*/true);
                    }
                }
            }

            if (!drawnOnGpu) {
                s.EnsureDisplayPixels(d, prm);
                if (!s.displayAbgr.empty()) {
                    const keel::u64 imgTexKey = keel::hash_args(keel::StringRef("ImageView.Display"), n->id.value);
                    c.DrawCachedPixels(imgTexKey, s.cachedRenderKey, {s.displayAbgr, s.displayW, s.displayH}, destRect);
                }
            }

            const keel::f32 unit = pg.UnitStepDp();
            const Color imgBorderCol = th.palette.border.WithAlpha(160u);
            c.DrawRect(Rect(destRect.x - unit, destRect.y - unit, destRect.w + unit * 2.0f, unit), imgBorderCol);
            c.DrawRect(Rect(destRect.x - unit, destRect.Bottom(), destRect.w + unit * 2.0f, unit), imgBorderCol);
            c.DrawRect(Rect(destRect.x - unit, destRect.y, unit, destRect.h), imgBorderCol);
            c.DrawRect(Rect(destRect.Right(), destRect.y, unit, destRect.h), imgBorderCol);

            // High-zoom pixel grid (>= 12x zoom) for CPU fallback (GPU draws it inside the shader)
            const keel::f32 stepX = destRect.w / keel::max(1.0f, dispWf);
            const keel::f32 stepY = destRect.h / keel::max(1.0f, dispHf);
            if (!drawnOnGpu && o.showPixelGridAtHighZoom && s.zoom >= 12.0f) {
                const Color gridCol(255, 255, 255, keel::as<keel::u8>(keel::clamp((s.zoom - 10.0f) * 4.0f, 18.0f, 75.0f)));
                const keel::u32 x0 = keel::as<keel::u32>(keel::max(0.0f, keel::floor((snappedCr.x - destRect.x) / keel::max(1e-4f, stepX))));
                const keel::u32 x1 = keel::min(s.displayW, keel::as<keel::u32>(keel::ceil((snappedCr.Right() - destRect.x) / keel::max(1e-4f, stepX))));
                const keel::u32 y0 = keel::as<keel::u32>(keel::max(0.0f, keel::floor((snappedCr.y - destRect.y) / keel::max(1e-4f, stepY))));
                const keel::u32 y1 = keel::min(s.displayH, keel::as<keel::u32>(keel::ceil((snappedCr.Bottom() - destRect.y) / keel::max(1e-4f, stepY))));

                for (keel::u32 gx = x0; gx <= x1; ++gx) {
                    const keel::f32 sx = destRect.x + keel::as<keel::f32>(gx) * stepX;
                    c.DrawLine({sx, keel::max(snappedCr.y, destRect.y)}, {sx, keel::min(snappedCr.Bottom(), destRect.Bottom())}, gridCol, unit);
                }
                for (keel::u32 gy = y0; gy <= y1; ++gy) {
                    const keel::f32 sy = destRect.y + keel::as<keel::f32>(gy) * stepY;
                    c.DrawLine({keel::max(snappedCr.x, destRect.x), sy}, {keel::min(snappedCr.Right(), destRect.Right()), sy}, gridCol, unit);
                }
            }

            // 3. RMB Cross-Section Line Profile Vector Overlay & Floating Plot
            if (s.profile.active && s.profile.samplesLum.size() >= 2) {
                const OrientedDimensions od = OrientedDimensions::Compute(
                    d.width, d.height, prm.rotation, prm.flipHorizontal, prm.flipVertical
                );
                const Vec2 d0 = od.SourceToDisplayContinuous({s.profile.startSrc.x + 0.5f, s.profile.startSrc.y + 0.5f});
                const Vec2 d1 = od.SourceToDisplayContinuous({s.profile.endSrc.x + 0.5f, s.profile.endSrc.y + 0.5f});
                const Vec2 p0{destRect.x + d0.x * stepX, destRect.y + d0.y * stepY};
                const Vec2 p1{destRect.x + d1.x * stepX, destRect.y + d1.y * stepY};

                c.DrawLine(p0, p1, Color(0, 0, 0, 170), 3.5f);
                c.DrawLine(p0, p1, Color(255, 75, 75, 240), 2.0f);
                const keel::f32 endR = 4.0f * scale;
                c.DrawRoundRect(Rect(p0.x - endR, p0.y - endR, endR * 2.0f, endR * 2.0f), endR, Color(255, 90, 90, 255), Color(15, 23, 42, 255), 1.0f);
                c.DrawRoundRect(Rect(p1.x - endR, p1.y - endR, endR * 2.0f, endR * 2.0f), endR, Color(56, 189, 248, 255), Color(15, 23, 42, 255), 1.0f);

                // Floating Line Profile Graph Panel at bottom of canvas
                const keel::f32 profH = keel::min(124.0f * scale, snappedCr.h * 0.36f);
                const Rect profBox = pg.SnapRect(Rect(
                    snappedCr.x + 10.0f * scale,
                    snappedCr.Bottom() - profH - 10.0f * scale,
                    keel::max(80.0f, snappedCr.w - 20.0f * scale),
                    profH
                ));
                const Color profBg = th.palette.surfaceElevated.WithAlpha(232u);
                const Color profAccent = th.EnsureReadableAccent(th.palette.accent, profBg, 3.0f);
                c.DrawRoundRect(profBox, th.GetRadius(UiSize::Sm), profBg, profAccent.WithAlpha(170u), pg.UnitStepDp());

                const Rect profPlot(
                    profBox.x + 8.0f * scale,
                    profBox.y + 22.0f * scale,
                    keel::max(20.0f, profBox.w - 16.0f * scale),
                    keel::max(16.0f, profBox.h - 28.0f * scale)
                );

                // Header stats inside Profile Box
                char profHdr[128]{};
                const keel::StringRef profHdrStr = keel::format_buf(
                    profHdr,
                    "Line Profile: %zu px  |  Min: %.1f  |  Max: %.1f  |  Mean: %.1f  |  \xCE\x94: %.1f",
                    s.profile.samplesLum.size(),
                    s.profile.minVal,
                    s.profile.maxVal,
                    s.profile.meanVal,
                    s.profile.maxVal - s.profile.minVal
                );
                c.DrawText(profHdrStr, {profBox.x + 10.0f * scale, profBox.y + 5.0f * scale}, smallFs * 0.92f, th.palette.textPrimary);

                // Grid lines inside Profile Plot
                c.DrawLine({profPlot.x, profPlot.y + profPlot.h * 0.5f}, {profPlot.Right(), profPlot.y + profPlot.h * 0.5f}, th.palette.borderSubtle, 1.0f);

                const keel::f32 pMin = s.profile.minVal;
                const keel::f32 pSpan = keel::max(1e-4f, s.profile.maxVal - pMin);

                auto drawProfileTrace = [&](keel::ArrayRef<keel::f32> vec, Color col, keel::f32 strokeW) {
                    if (vec.size() < 2) return;
                    const keel::usize nPts = vec.size();
                    Vec2 prev{};
                    for (keel::usize i = 0; i < nPts; ++i) {
                        const keel::f32 u = keel::as<keel::f32>(i) / keel::as<keel::f32>(nPts - 1);
                        const keel::f32 vNorm = keel::clamp((vec[i] - pMin) / pSpan, 0.0f, 1.0f);
                        const Vec2 pt{
                            profPlot.x + u * profPlot.w,
                            profPlot.Bottom() - vNorm * profPlot.h
                        };
                        if (i > 0) {
                            c.DrawLine(prev, pt, col, strokeW);
                        }
                        prev = pt;
                    }
                };

                if (d.channels >= 3 && prm.displayChannel == ImageDisplayChannel::CompositeRgb) {
                    drawProfileTrace(s.profile.samplesR, Color(248, 113, 113, 215), 1.35f);
                    drawProfileTrace(s.profile.samplesG, Color(74, 222, 128, 215), 1.35f);
                    drawProfileTrace(s.profile.samplesB, Color(96, 165, 250, 215), 1.35f);
                    drawProfileTrace(s.profile.samplesLum, th.palette.textPrimary.WithAlpha(235u), 1.6f);
                } else {
                    drawProfileTrace(s.profile.samplesLum, profAccent.WithAlpha(245u), 1.8f);
                }
            }
        } else {
            c.DrawTextBox("No image loaded", cr, th.GetFontSize(TextRole::BodyMedium), th.palette.textMuted, 0.5f, 0.5f);
        }

        c.PopClip();

        // 4. Bottom Telemetry Status Bar
        if (vg.hasStatusBar) {
            c.PushClip(vg.statusRect);
            c.DrawRect(vg.statusRect, barBg);
            c.DrawLine({vg.statusRect.x, vg.statusRect.y}, {vg.statusRect.Right(), vg.statusRect.y}, borderCol, 1.0f);

            const auto& masterTp = prm.channels[keel::as<keel::usize>(prm.activeHistChannel)];
            char statusLeft[160]{};
            const keel::StringRef statusLeftStr = keel::format_buf(
                statusLeft,
                "%ux%u (%uch)  |  %.0f%%  |  W: %.0f  L: %.0f  \xCE\xB3: %.2f",
                d.width,
                d.height,
                d.channels,
                s.zoom * 100.0f,
                masterTp.window,
                masterTp.level,
                masterTp.gamma
            );
            c.DrawTextBox(
                statusLeftStr,
                Rect(vg.statusRect.x + 8.0f * scale, vg.statusRect.y, vg.statusRect.w * 0.55f, vg.statusRect.h),
                smallFs * 0.90f,
                th.palette.textSecondary,
                0.0f,
                0.5f
            );

            char statusRight[160]{};
            keel::StringRef statusRightStr{};
            if (resp.cursorInsideImage) {
                if (d.channels == 1) {
                    statusRightStr = keel::format_buf(
                        statusRight,
                        "X: %u  Y: %u  |  Val: %.1f",
                        resp.cursorImageX,
                        resp.cursorImageY,
                        resp.cursorSample[0]
                    );
                } else {
                    statusRightStr = keel::format_buf(
                        statusRight,
                        "X: %u  Y: %u  |  R:%.0f G:%.0f B:%.0f  Lum:%.0f",
                        resp.cursorImageX,
                        resp.cursorImageY,
                        resp.cursorSample[0],
                        resp.cursorSample[1],
                        resp.cursorSample[2],
                        resp.cursorLuminance
                    );
                }
            } else {
                statusRightStr = "LMB: Pan  |  Ctrl+LMB: W/L  |  RMB: Line Profile";
            }
            c.DrawTextBox(
                statusRightStr,
                Rect(vg.statusRect.x + vg.statusRect.w * 0.42f, vg.statusRect.y, vg.statusRect.w * 0.58f - 8.0f * scale, vg.statusRect.h),
                smallFs * 0.90f,
                resp.cursorInsideImage ? th.palette.textPrimary : th.palette.textMuted,
                1.0f,
                0.5f
            );
            c.PopClip();
        }
    };

    return res;
}

} // namespace

void detail::ImageView::ApplyQuantileAutoWindow(
    keel::ArrayRef<keel::u32> bins,
    keel::f32 minVal,
    keel::f32 maxVal,
    AutoWindowTarget target,
    AutoWindowStrength strength,
    ChannelTransferParams& ioTransfer
) noexcept {
    const keel::f32 span = keel::max(1e-4f, maxVal - minVal);
    if (bins.empty() || strength == AutoWindowStrength::Off) {
        ioTransfer.SetLowHigh(minVal, maxVal);
        return;
    }

    keel::u64 total = 0;
    for (keel::u32 c : bins) {
        total += c;
    }
    if (total == 0) {
        ioTransfer.SetLowHigh(minVal, maxVal);
        return;
    }

    const keel::f32 tailClip = (strength == AutoWindowStrength::Medium) ? 0.01f : 0.05f;
    const keel::f32 qLow  = (target == AutoWindowTarget::Black || target == AutoWindowTarget::All) ? tailClip : 0.0f;
    const keel::f32 qHigh = (target == AutoWindowTarget::White || target == AutoWindowTarget::All) ? (1.0f - tailClip) : 1.0f;

    auto findQuantileValue = [&](keel::f32 q) noexcept -> keel::f32 {
        if (q <= 0.0f) return minVal;
        if (q >= 1.0f) return maxVal;
        const keel::f64 targetCount = keel::as<keel::f64>(q) * keel::as<keel::f64>(total);
        keel::u64 accum = 0;
        for (keel::usize i = 0; i < bins.size(); ++i) {
            const keel::u64 nextAccum = accum + bins[i];
            if (keel::as<keel::f64>(nextAccum) >= targetCount) {
                const keel::f64 binFraction = (bins[i] > 0)
                    ? ((targetCount - keel::as<keel::f64>(accum)) / keel::as<keel::f64>(bins[i]))
                    : 0.0;
                const keel::f32 norm = (keel::as<keel::f32>(i) + keel::clamp(keel::as<keel::f32>(binFraction), 0.0f, 1.0f)) /
                                   keel::as<keel::f32>(bins.size());
                return minVal + norm * span;
            }
            accum = nextAccum;
        }
        return maxVal;
    };

    const keel::f32 lo = findQuantileValue(qLow);
    const keel::f32 hi = keel::max(lo + span * 0.005f, findQuantileValue(qHigh));
    ioTransfer.SetLowHigh(lo, hi, span * 0.002f);
}

Vec2 detail::ImageView::Measure(
    const ImageViewData& /*data*/,
    const ImageViewOptions& opts,
    UiSize /*size*/,
    ICanvas* /*canvas*/,
    const UiTheme& /*theme*/,
    keel::f32 availableWidth
) noexcept {
    keel::f32 w = 780.0f;
    if (opts.width.IsFixed()) {
        w = opts.width.Dp();
    } else if (opts.width.ResolveMode(SizeMode::Stretch) == SizeMode::Stretch && availableWidth > 0.0f) {
        w = availableWidth;
    }
    const keel::f32 h = ResolveEffectiveMinHeightDp(opts);
    return {w, h};
}

namespace {

ImageViewResponse RunImageViewImpl(
    Context& ctx,
    const ImageViewData& data,
    ImageViewParams* externalParams,
    const ImageViewOptions& opts,
    keel::CallSite loc
) {

    const Id rootId = ctx.MakeChildId(loc);
    auto& st = ctx.GetOrCreatePersistentState<ImageViewInternalState>(rootId);
    ImageViewParams& params = externalParams ? *externalParams : st.internalParams;

    ImageViewOptions optsCopy = opts;

    // 1. Update cached statistics, 256-bin histograms, and active GPU field or CPU display buffer
    st.EnsureStatsAndHistogram(data, params);
    st.SyncOrientationAndParamsKey(data, params);
    const ICanvas* activeCanvas = ctx.GetCanvas();
    const bool useGpuImagePass = (activeCanvas != nullptr &&
                                  activeCanvas->SupportsGpuShaders() &&
                                  ImageViewInternalState::SupportsGpuFieldDimensions(data));
    if (useGpuImagePass) {
        st.EnsureGpuField(data);
        if (!st.displayAbgr.empty()) {
            st.displayAbgr = keel::Array<keel::u32>{};
            st.cachedRenderKey = 0;
        }
    } else {
        st.EnsureDisplayPixels(data, params);
    }

    if (!st.sidebarModeInitialized) {
        st.sidebarModeInitialized = true;
        const bool initCollapsed = (optsCopy.sidebarCollapsed != nullptr)
            ? (*optsCopy.sidebarCollapsed)
            : optsCopy.sidebarInitiallyCollapsed;
        st.sidebarMode = initCollapsed ? SidebarMode::Collapsed : SidebarMode::Expanded;
    } else if (optsCopy.sidebarCollapsed != nullptr) {
        st.sidebarMode = (*optsCopy.sidebarCollapsed) ? SidebarMode::Collapsed : SidebarMode::Expanded;
    }

    if (!optsCopy.showSidebar && !optsCopy.showTopToolbar) {
        return RunViewportNode(ctx, rootId, data, params, st, optsCopy, true);
    }

    // 2. Integrated Workstation Layout (Top Compact Icon Toolbar + Collapsible Tone Sidebar + Viewport)
    bool sidebarChangedParams = false;
    bool toolbarChangedView = false;
    ImageViewResponse viewportRes{};

    auto renderSidebar = [&]() {
        if (!optsCopy.showSidebar) {
            return;
        }
        SidebarOptions sbOpts{
            .side = optsCopy.sidebarOnRight ? SidebarSide::Right : SidebarSide::Left,
            .defaultMode = optsCopy.sidebarInitiallyCollapsed ? SidebarMode::Collapsed : SidebarMode::Expanded,
            .width = optsCopy.sidebarWidth,
            .minWidth = 220.0f,
            .maxWidth = 460.0f,
            .resizable = optsCopy.sidebarCollapsible,
            .allowCollapse = optsCopy.sidebarCollapsible,
            .showToggleButton = optsCopy.sidebarCollapsible,
            .scrollable = true,
            .gap = 8.0f,
            .padding = Padding::All(10.0f),
            .disabled = optsCopy.disabled
        };
        if (auto sidePanel = optsCopy.sidebarCollapsible
                ? guikit::Sidebar(ctx, st.sidebarMode, sbOpts)
                : guikit::Sidebar(ctx, sbOpts)) {
            // --- Section 1: Histogram & Interactive Window/Level ---
            guikit::Text(ctx, ctx.TrOr("guikit.image_view.histogram_wl", "Histogram & Window/Level"), {.role = TextRole::LabelLarge});

            const HistogramData histData = (data.channels >= 3)
                ? HistogramData::Rgb(st.binsLum, st.binsR, st.binsG, st.binsB, st.dataMin, st.dataMax)
                : HistogramData::Mono(st.binsLum, st.dataMin, st.dataMax);

            const keel::usize activeChIdx = (data.channels >= 3)
                ? keel::as<keel::usize>(params.activeHistChannel)
                : 0u;
            ChannelTransferParams& activeTp = params.channels[activeChIdx];

            HistogramOptions histOpts{};
            histOpts.height = 142.0f;
            histOpts.scaleMode = params.histScaleMode;
            histOpts.activeChannel = (data.channels >= 3) ? params.activeHistChannel : HistogramChannel::Master;
            histOpts.colormap = params.colormap;
            histOpts.showChannelPills = (data.channels >= 3);
            histOpts.multiChannelParams = params.channels;
            histOpts.size = UiSize::Sm;
            histOpts.tooltip = ctx.TrOr(
                "guikit.image_view.hist_tooltip",
                "Drag left/right markers for black/white points, center band for level, double-click to reset"
            );

            const HistogramResponse hRes = guikit::Histogram(ctx, histData, activeTp, histOpts);
            if (hRes.channelChanged) {
                params.activeHistChannel = hRes.activeChannel;
            }
            if (hRes.windowLevelChanged) {
                params.autoStrength = AutoWindowStrength::Off;
                sidebarChangedParams = true;
            }

            // Multi-channel isolation selector when image has >= 3 channels
            if (data.channels >= 3) {
                const keel::StaticArray<keel::StringRef, 5> dispChNames = {
                    ctx.TrOr("guikit.image_view.ch_rgb", "Full RGB Composite"),
                    ctx.TrOr("guikit.image_view.ch_red", "Isolate Red Channel"),
                    ctx.TrOr("guikit.image_view.ch_green", "Isolate Green Channel"),
                    ctx.TrOr("guikit.image_view.ch_blue", "Isolate Blue Channel"),
                    ctx.TrOr("guikit.image_view.ch_lum", "Isolate Luminance")
                };
                keel::i32 dispChIdx = keel::as<keel::i32>(params.displayChannel);
                if (auto el = guikit::Element(ctx, {.label = ctx.TrOr("guikit.image_view.view_mode", "View Mode"), .size = UiSize::Sm})) {
                    if (guikit::Select(ctx, dispChIdx, dispChNames, {.size = UiSize::Sm}).changed) {
                        params.displayChannel = keel::from_underlying<ImageDisplayChannel>(dispChIdx);
                        if (params.displayChannel == ImageDisplayChannel::RedOnly) params.activeHistChannel = HistogramChannel::Red;
                        else if (params.displayChannel == ImageDisplayChannel::GreenOnly) params.activeHistChannel = HistogramChannel::Green;
                        else if (params.displayChannel == ImageDisplayChannel::BlueOnly) params.activeHistChannel = HistogramChannel::Blue;
                        else params.activeHistChannel = HistogramChannel::Master;
                        sidebarChangedParams = true;
                    }
                }
            }

            // Window / Level / Gamma sliders for the active channel
            const keel::f32 span = keel::max(1.0f, st.dataMax - st.dataMin);
            const keel::f32 minW = keel::max(0.01f, span * 0.002f);
            ChannelTransferParams& curTp = params.channels[keel::as<keel::usize>((data.channels >= 3) ? params.activeHistChannel : HistogramChannel::Master)];
            const keel::StringRef wlFmt = (span >= 50.0f) ? "%.0f" : "%.2f";

            if (auto el = guikit::Element(ctx, {.label = ctx.TrOr("guikit.image_view.window_w", "W (Window)"), .size = UiSize::Sm})) {
                if (guikit::Slider(ctx, curTp.window, minW, span * 1.5f, {
                    .valueFormat = wlFmt,
                    .showValue = true,
                    .size = UiSize::Sm
                }).changed) {
                    params.autoStrength = AutoWindowStrength::Off;
                    sidebarChangedParams = true;
                }
            }

            if (auto el = guikit::Element(ctx, {.label = ctx.TrOr("guikit.image_view.level_l", "L (Level)"), .size = UiSize::Sm})) {
                if (guikit::Slider(ctx, curTp.level, st.dataMin, st.dataMax, {
                    .valueFormat = wlFmt,
                    .showValue = true,
                    .size = UiSize::Sm
                }).changed) {
                    params.autoStrength = AutoWindowStrength::Off;
                    sidebarChangedParams = true;
                }
            }

            if (auto el = guikit::Element(ctx, {.label = ctx.TrOr("guikit.image_view.gamma", "Gamma"), .size = UiSize::Sm})) {
                if (guikit::Slider(ctx, curTp.gamma, 0.15f, 4.0f, {
                    .valueFormat = "{:.2f}",
                    .step = 0.05,
                    .showValue = true,
                    .size = UiSize::Sm
                }).changed) {
                    sidebarChangedParams = true;
                }
            }

            if (auto invRow = guikit::Row(ctx, {.gap = 8.0f, .align = Alignment::Center})) {
                if (auto el = guikit::Element(ctx, {.label = ctx.TrOr("guikit.image_view.invert", "Invert"), .size = UiSize::Sm})) {
                    if (guikit::Checkbox(ctx, curTp.invert, {.size = UiSize::Sm}).changed) {
                        sidebarChangedParams = true;
                    }
                }
                guikit::Spacer(ctx);
                if (guikit::Button(ctx, {
                    .text = ctx.TrOr("guikit.image_view.reset_wl", "Reset W/L"),
                    .size = UiSize::Sm,
                    .variant = UiVariant::Secondary
                }).clicked) {
                    for (auto& ch : params.channels) {
                        ch.ResetToRange(st.dataMin, st.dataMax);
                    }
                    params.autoStrength = AutoWindowStrength::Off;
                    sidebarChangedParams = true;
                }
            }

            // --- Section 2: Colormap (for 1-channel or isolated channel) ---
            const bool canUseColormap = (data.channels == 1) || (params.displayChannel != ImageDisplayChannel::CompositeRgb);
            {
                keel::i32 cmapIdx = keel::as<keel::i32>(params.colormap);
                if (auto el = guikit::Element(ctx, {
                    .label = ctx.TrOr("guikit.image_view.colormap", "Colormap"),
                    .description = canUseColormap
                        ? keel::StringRef{}
                        : ctx.TrOr("guikit.image_view.colormap_hint", "Select an isolated channel to apply Colormap"),
                    .size = UiSize::Sm,
                    .disabled = !canUseColormap
                })) {
                    if (guikit::Select(ctx, cmapIdx, GetAllColormapNames(), {.size = UiSize::Sm}).changed) {
                        params.colormap = keel::from_underlying<Colormap>(cmapIdx);
                        sidebarChangedParams = true;
                    }
                }
            }

            // --- Section 3: Auto Window (Quantile Clipping) ---
            guikit::Text(ctx, ctx.TrOr("guikit.image_view.auto_window", "Auto Window"), {.role = TextRole::LabelLarge});
            const keel::StaticArray<keel::StringRef, 3> autoTargets = {
                ctx.TrOr("guikit.image_view.black", "Black"),
                ctx.TrOr("guikit.image_view.white", "White"),
                ctx.TrOr("guikit.image_view.all", "All")
            };
            keel::i32 targetIdx = keel::as<keel::i32>(params.autoTarget);
            if (guikit::StepSlider(ctx, targetIdx, autoTargets, {.showValue = false, .size = UiSize::Sm}).changed) {
                const bool autoActive = (params.autoStrength != AutoWindowStrength::Off);
                params.autoTarget = keel::from_underlying<AutoWindowTarget>(targetIdx);
                if (autoActive) {
                    keel::ArrayRef<keel::u32> targetBins = st.binsLum;
                    if (data.channels >= 3) {
                        if (params.activeHistChannel == HistogramChannel::Red) targetBins = st.binsR;
                        else if (params.activeHistChannel == HistogramChannel::Green) targetBins = st.binsG;
                        else if (params.activeHistChannel == HistogramChannel::Blue) targetBins = st.binsB;
                    }
                    detail::ImageView::ApplyQuantileAutoWindow(targetBins, st.dataMin, st.dataMax, params.autoTarget, params.autoStrength, curTp);
                    sidebarChangedParams = true;
                }
            }

            if (auto strRow = guikit::Row(ctx, {.gap = 6.0f})) {
                const keel::StaticArray<keel::StringRef, 3> strengthNames = {
                    ctx.TrOr("guikit.image_view.off", "Off"),
                    ctx.TrOr("guikit.image_view.medium", "Medium"),
                    ctx.TrOr("guikit.image_view.strong", "Strong")
                };
                for (keel::usize i = 0; i < 3; ++i) {
                    const auto sMode = keel::from_underlying<AutoWindowStrength>(i);
                    const bool isSel = (params.autoStrength == sMode);
                    if (guikit::Button(ctx, {
                        .text = strengthNames[i],
                        .size = UiSize::Sm,
                        .width = SizeMode::Stretch,
                        .variant = isSel ? UiVariant::Primary : UiVariant::Secondary
                    }).clicked) {
                        params.autoStrength = sMode;
                        keel::ArrayRef<keel::u32> targetBins = st.binsLum;
                        if (data.channels >= 3) {
                            if (params.activeHistChannel == HistogramChannel::Red) targetBins = st.binsR;
                            else if (params.activeHistChannel == HistogramChannel::Green) targetBins = st.binsG;
                            else if (params.activeHistChannel == HistogramChannel::Blue) targetBins = st.binsB;
                        }
                        detail::ImageView::ApplyQuantileAutoWindow(targetBins, st.dataMin, st.dataMax, params.autoTarget, params.autoStrength, curTp);
                        sidebarChangedParams = true;
                    }
                }
            }

            if (data.channels >= 3) {
                if (guikit::Button(ctx, {
                    .text = ctx.TrOr("guikit.image_view.auto_wb", "Auto White Balance (Per-Channel R/G/B)"),
                    .size = UiSize::Sm,
                    .width = SizeMode::Stretch,
                    .variant = UiVariant::Secondary
                }).clicked) {
                    params.channels[0].ResetToRange(st.dataMin, st.dataMax);
                    const AutoWindowStrength effStr = (params.autoStrength == AutoWindowStrength::Off)
                        ? AutoWindowStrength::Medium
                        : params.autoStrength;
                    detail::ImageView::ApplyQuantileAutoWindow(st.binsR, st.dataMin, st.dataMax, AutoWindowTarget::All, effStr, params.channels[1]);
                    detail::ImageView::ApplyQuantileAutoWindow(st.binsG, st.dataMin, st.dataMax, AutoWindowTarget::All, effStr, params.channels[2]);
                    detail::ImageView::ApplyQuantileAutoWindow(st.binsB, st.dataMin, st.dataMax, AutoWindowTarget::All, effStr, params.channels[3]);
                    sidebarChangedParams = true;
                }
            }

            // --- Section 4: Transform & View ---
            const UiStrings& uiStrs = ctx.GetStrings();
            guikit::Text(ctx, ctx.TrOr("guikit.image_view.transform_view", "Transform & View"), {.role = TextRole::LabelLarge});
            if (auto zRow = guikit::Row(ctx, {.gap = 6.0f, .align = Alignment::Center})) {
                if (guikit::Button(ctx, {.text = uiStrs.fit.empty() ? keel::StringRef("Fit") : uiStrs.fit, .size = UiSize::Sm, .width = SizeMode::Stretch, .variant = UiVariant::Secondary}).clicked) {
                    st.fitPending = true;
                }
                if (guikit::Button(ctx, {.text = "100%", .size = UiSize::Sm, .width = SizeMode::Stretch, .variant = UiVariant::Secondary}).clicked) {
                    st.zoom = 1.0f;
                    st.fitPending = false;
                }
            }

            static constexpr keel::StaticArray<keel::StringRef, 4> kRotLabels = {"0\xC2\xB0", "90\xC2\xB0", "180\xC2\xB0", "270\xC2\xB0"};
            keel::i32 rotIdx = keel::as<keel::i32>(params.rotation);
            if (auto el = guikit::Element(ctx, {.label = ctx.TrOr("guikit.image_view.rotate", "Rotate"), .size = UiSize::Sm})) {
                if (guikit::StepSlider(ctx, rotIdx, kRotLabels, {.showValue = false, .size = UiSize::Sm}).changed) {
                    params.rotation = keel::from_underlying<ImageRotation>(rotIdx);
                    st.fitPending = true;
                    sidebarChangedParams = true;
                }
            }

            if (auto flipRow = guikit::Row(ctx, {.gap = 6.0f})) {
                if (guikit::Button(ctx, {
                    .text = uiStrs.flipHorizontal.empty() ? keel::StringRef("Flip H") : uiStrs.flipHorizontal,
                    .size = UiSize::Sm,
                    .width = SizeMode::Stretch,
                    .variant = params.flipHorizontal ? UiVariant::Primary : UiVariant::Secondary
                }).clicked) {
                    params.flipHorizontal = !params.flipHorizontal;
                    sidebarChangedParams = true;
                }
                if (guikit::Button(ctx, {
                    .text = uiStrs.flipVertical.empty() ? keel::StringRef("Flip V") : uiStrs.flipVertical,
                    .size = UiSize::Sm,
                    .width = SizeMode::Stretch,
                    .variant = params.flipVertical ? UiVariant::Primary : UiVariant::Secondary
                }).clicked) {
                    params.flipVertical = !params.flipVertical;
                    sidebarChangedParams = true;
                }
            }
        }
    };

    const keel::f32 effectiveMinHDp = ResolveEffectiveMinHeightDp(optsCopy);
    const SizeMode resolvedOuterW = Control::ResolveWidthMode(ctx, optsCopy.width, SizeMode::Stretch);
    const AxisSize outerWidth = optsCopy.width.IsAuto() ? AxisSize(resolvedOuterW) : optsCopy.width;
    const AxisSize outerHeight = optsCopy.height.IsFixed()
        ? AxisSize::Fixed(effectiveMinHDp)
        : (optsCopy.height.IsStretch() ? optsCopy.height : AxisSize::Fit());

    if (auto outerCol = guikit::Column(ctx, {
        .gap = 0.0f,
        .align = Alignment::Stretch,
        .width = outerWidth,
        .height = outerHeight,
        .minHeight = effectiveMinHDp
    })) {
        if (Node* cNode = outerCol.GetNode()) {
            if (cNode->parent && cNode->parent->type == NodeType::Element) {
                cNode->widthMode = SizeMode::Stretch;
                cNode->heightMode = SizeMode::Stretch;
                cNode->flexGrow = Control::ResolveFlexGrow(cNode->parent, outerWidth, outerHeight, 1.0f);
            } else {
                if (optsCopy.width.IsFixed()) {
                    cNode->widthMode = SizeMode::Fixed;
                    cNode->fixedWidth = optsCopy.width.Dp();
                } else {
                    cNode->widthMode = resolvedOuterW;
                    cNode->fixedWidth = 0.0f;
                }
                const keel::f32 scaledMinH = effectiveMinHDp;
                cNode->minHeight = scaledMinH;
                if (optsCopy.height.IsFixed()) {
                    cNode->heightMode = SizeMode::Fixed;
                    cNode->fixedHeight = scaledMinH;
                } else if (optsCopy.height.IsStretch()) {
                    cNode->heightMode = SizeMode::Stretch;
                    cNode->fixedHeight = 0.0f;
                } else {
                    cNode->heightMode = SizeMode::Fit;
                    cNode->fixedHeight = 0.0f;
                }
                cNode->flexGrow = Control::ResolveFlexGrow(cNode->parent, outerWidth, outerHeight, 1.0f);
            }
        }

        if (optsCopy.showTopToolbar) {
            const UiSize tbSize = optsCopy.toolbarSize.value_or(UiSize::Sm);
            if (auto tb = guikit::Toolbar(ctx, {
                .style = ToolbarStyle::Header,
                .size = tbSize,
                .disabled = optsCopy.disabled
            })) {
                if (optsCopy.showSidebar && optsCopy.sidebarCollapsible) {
                    const bool sbOpen = (st.sidebarMode != SidebarMode::Collapsed);
                    if (tb.Action({
                        .icon = optsCopy.sidebarOnRight ? Icon::PanelRight() : Icon::PanelLeft(),
                        .active = sbOpen,
                        .square = true,
                        .tooltip = ctx.TrOr("guikit.image_view.toggle_sidebar", "Toggle Tone & Histogram sidebar")
                    }).clicked) {
                        st.sidebarMode = sbOpen ? SidebarMode::Collapsed : SidebarMode::Expanded;
                    }
                    tb.Separator();
                }

                const Rect zRect = (st.lastCanvasRect.w > 16.0f && st.lastCanvasRect.h > 16.0f)
                    ? st.lastCanvasRect
                    : Rect(0.0f, 0.0f, 512.0f, 512.0f);
                const Vec2 centerPt{zRect.x + zRect.w * 0.5f, zRect.y + zRect.h * 0.5f};

                if (tb.Action({
                    .icon = Icon::Expand(),
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.fit_tooltip", "Fit image to viewport")
                }).clicked) {
                    if (st.lastCanvasRect.w > 16.0f && st.lastCanvasRect.h > 16.0f) {
                        FitImageToCanvas(st, st.lastCanvasRect);
                    } else {
                        st.fitPending = true;
                    }
                    toolbarChangedView = true;
                }
                if (tb.Action({
                    .icon = Icon::ZoomActual(),
                    .active = (!st.fitPending && keel::abs(st.zoom - 1.0f) < 0.005f),
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.actual_tooltip", "Actual pixel size (1:1 / 100%)")
                }).clicked) {
                    ZoomAroundPoint(st, zRect, centerPt, 1.0f);
                    toolbarChangedView = true;
                }
                if (tb.Action({
                    .icon = Icon::Minus(),
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.zoom_out", "Zoom out")
                }).clicked) {
                    ZoomAroundPoint(st, zRect, centerPt, st.zoom / 1.25f);
                    toolbarChangedView = true;
                }
                if (tb.Action({
                    .icon = Icon::Plus(),
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.zoom_in", "Zoom in")
                }).clicked) {
                    ZoomAroundPoint(st, zRect, centerPt, st.zoom * 1.25f);
                    toolbarChangedView = true;
                }

                tb.Separator();

                if (tb.Action({
                    .icon = Icon::RotateCw(),
                    .active = (params.rotation != ImageRotation::Deg0),
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.rotate_90", "Rotate 90\xC2\xB0 clockwise")
                }).clicked) {
                    params.rotation = keel::from_underlying<ImageRotation>((keel::as<keel::u8>(params.rotation) + 1u) % 4u);
                    st.fitPending = true;
                    sidebarChangedParams = true;
                }
                if (tb.Action({
                    .icon = Icon::FlipHorizontal(),
                    .active = params.flipHorizontal,
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.flip_h", "Flip horizontally")
                }).clicked) {
                    params.flipHorizontal = !params.flipHorizontal;
                    sidebarChangedParams = true;
                }
                if (tb.Action({
                    .icon = Icon::FlipVertical(),
                    .active = params.flipVertical,
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.flip_v", "Flip vertically")
                }).clicked) {
                    params.flipVertical = !params.flipVertical;
                    sidebarChangedParams = true;
                }

                tb.Separator();

                if (tb.Action({
                    .icon = Icon::Refresh(),
                    .square = true,
                    .tooltip = ctx.TrOr("guikit.image_view.reset_all", "Reset zoom, orientation, and window/level")
                }).clicked) {
                    for (auto& ch : params.channels) {
                        ch.ResetToRange(st.dataMin, st.dataMax);
                    }
                    params.autoStrength = AutoWindowStrength::Off;
                    params.rotation = ImageRotation::Deg0;
                    params.flipHorizontal = false;
                    params.flipVertical = false;
                    st.fitPending = true;
                    sidebarChangedParams = true;
                }

                if (optsCopy.extraToolbarControls) {
                    optsCopy.extraToolbarControls(tb);
                }
            }
        }

        const Id vpId = Id{keel::hash_args(rootId, 0x494D'4756'5001ULL)};
        if (optsCopy.showSidebar) {
            if (auto bodyRow = guikit::Row(ctx, {
                .gap = 0.0f,
                .align = Alignment::Stretch,
                .width = SizeMode::Stretch,
                .height = SizeMode::Stretch
            })) {
                if (!optsCopy.sidebarOnRight) {
                    renderSidebar();
                    if (sidebarChangedParams) {
                        st.SyncOrientationAndParamsKey(data, params);
                        if (!useGpuImagePass) {
                            st.EnsureDisplayPixels(data, params);
                        }
                    }
                    viewportRes = RunViewportNode(ctx, vpId, data, params, st, optsCopy, false);
                } else {
                    viewportRes = RunViewportNode(ctx, vpId, data, params, st, optsCopy, false);
                    renderSidebar();
                    if (sidebarChangedParams) {
                        st.SyncOrientationAndParamsKey(data, params);
                        if (!useGpuImagePass) {
                            st.EnsureDisplayPixels(data, params);
                        }
                    }
                }
            }
        } else {
            if (sidebarChangedParams) {
                st.SyncOrientationAndParamsKey(data, params);
                if (!useGpuImagePass) {
                    st.EnsureDisplayPixels(data, params);
                }
            }
            viewportRes = RunViewportNode(ctx, vpId, data, params, st, optsCopy, false);
        }
    }

    if (optsCopy.sidebarCollapsed != nullptr) {
        *optsCopy.sidebarCollapsed = (st.sidebarMode == SidebarMode::Collapsed);
    }
    if (sidebarChangedParams) {
        viewportRes.paramsChanged = true;
        viewportRes.changed = true;
    }
    if (toolbarChangedView) {
        viewportRes.changed = true;
    }
    return viewportRes;
}

} // namespace

bool detail::ImageView::RenderDisplayAbgr(
    const ImageViewData& data,
    ImageViewParams params,
    keel::Array<keel::u32>& outAbgr,
    keel::u32& outWidth,
    keel::u32& outHeight
) {
    if (data.Empty()) {
        outAbgr.clear();
        outWidth = 0u;
        outHeight = 0u;
        return false;
    }
    ImageViewInternalState st{};
    st.EnsureStatsAndHistogram(data, params);
    st.EnsureDisplayPixels(data, params);
    if (st.displayAbgr.empty() || st.displayW == 0u || st.displayH == 0u) {
        outAbgr.clear();
        outWidth = 0u;
        outHeight = 0u;
        return false;
    }
    outWidth = st.displayW;
    outHeight = st.displayH;
    outAbgr = keel::move(st.displayAbgr);
    return true;
}

ImageViewResponse detail::ImageView::Run(
    Context& ctx,
    const ImageViewData& data,
    const ImageViewOptions& opts,
    keel::CallSite loc
) {
    return RunImageViewImpl(ctx, data, nullptr, opts, loc);
}

ImageViewResponse detail::ImageView::Run(
    Context& ctx,
    const ImageViewData& data,
    ImageViewParams& params,
    const ImageViewOptions& opts,
    keel::CallSite loc
) {
    return RunImageViewImpl(ctx, data, &params, opts, loc);
}

} // namespace guikit
