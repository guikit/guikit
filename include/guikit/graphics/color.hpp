#pragma once

#include "guikit/core/geometry.hpp"
#include "keel/core.h"
#include "keel/math.h"
#include "keel/static_array.h"

namespace guikit {

/// 32-bit RGBA color with linear blending utilities.
struct Color {
    keel::u8 r{0};
    keel::u8 g{0};
    keel::u8 b{0};
    keel::u8 a{255};

    constexpr Color() noexcept = default;
    constexpr Color(keel::u8 inR, keel::u8 inG, keel::u8 inB, keel::u8 inA = 255) noexcept
        : r(inR), g(inG), b(inB), a(inA) {}

    /// Pack as little-endian 32-bit integer (ABGR in memory / 0xAABBGGRR).
    [[nodiscard]] constexpr keel::u32 ToUint32() const noexcept {
        return (keel::as<keel::u32>(a) << 24) |
               (keel::as<keel::u32>(b) << 16) |
               (keel::as<keel::u32>(g) << 8) |
               keel::as<keel::u32>(r);
    }

    [[nodiscard]] constexpr bool operator==(const Color& other) const noexcept {
        return r == other.r && g == other.g && b == other.b && a == other.a;
    }

    [[nodiscard]] constexpr bool operator!=(const Color& other) const noexcept {
        return !(*this == other);
    }

    /// Construct from hexadecimal value (0xRRGGBBAA or 0xRRGGBB).
    [[nodiscard]] static constexpr Color Hex(keel::u32 hex, bool hasAlpha = true) noexcept {
        if (hasAlpha) {
            return {
                keel::as<keel::u8>((hex >> 24) & 0xFF),
                keel::as<keel::u8>((hex >> 16) & 0xFF),
                keel::as<keel::u8>((hex >> 8) & 0xFF),
                keel::as<keel::u8>(hex & 0xFF)
            };
        }
        return {
            keel::as<keel::u8>((hex >> 16) & 0xFF),
            keel::as<keel::u8>((hex >> 8) & 0xFF),
            keel::as<keel::u8>(hex & 0xFF),
            255
        };
    }

    [[nodiscard]] static constexpr Color Rgba(keel::u8 r, keel::u8 g, keel::u8 b, keel::u8 a = 255) noexcept {
        return {r, g, b, a};
    }

    [[nodiscard]] static constexpr Color Transparent() noexcept {
        return {0, 0, 0, 0};
    }

    /// Default high-contrast dark ink (`#0F172A` Slate-900) for text/markers over bright fills.
    [[nodiscard]] static constexpr Color DefaultDarkInk() noexcept {
        return {15, 23, 42, 255};
    }

    /// Default high-contrast light ink (`#FFFFFF` White) for text/markers over dark fills.
    [[nodiscard]] static constexpr Color DefaultLightInk() noexcept {
        return {255, 255, 255, 255};
    }

    [[nodiscard]] constexpr Color WithAlpha(keel::u8 newAlpha) const noexcept {
        return {r, g, b, newAlpha};
    }

    [[nodiscard]] constexpr Color WithAlphaF(keel::f32 factor) const noexcept {
        const keel::f32 clamped = keel::clamp(factor, 0.0f, 1.0f);
        return {r, g, b, keel::as<keel::u8>(keel::as<keel::f32>(a) * clamped)};
    }

    [[nodiscard]] constexpr Color ScaleAlpha(keel::u8 scale) const noexcept {
        if (scale == 255) return *this;
        return {
            r,
            g,
            b,
            keel::as<keel::u8>((keel::as<keel::u32>(a) * keel::as<keel::u32>(scale) + 127u) / 255u)
        };
    }

    [[nodiscard]] static constexpr Color Mix255(Color base, Color accent, keel::u8 weight) noexcept {
        const keel::u32 w = weight;
        const keel::u32 inv = 255u - w;
        return {
            keel::as<keel::u8>((keel::as<keel::u32>(base.r) * inv + keel::as<keel::u32>(accent.r) * w + 127u) / 255u),
            keel::as<keel::u8>((keel::as<keel::u32>(base.g) * inv + keel::as<keel::u32>(accent.g) * w + 127u) / 255u),
            keel::as<keel::u8>((keel::as<keel::u32>(base.b) * inv + keel::as<keel::u32>(accent.b) * w + 127u) / 255u),
            keel::as<keel::u8>((keel::as<keel::u32>(base.a) * inv + keel::as<keel::u32>(accent.a) * w + 127u) / 255u)
        };
    }

    [[nodiscard]] static constexpr Color Lerp(Color a, Color b, keel::f32 t) noexcept {
        const keel::f32 f = keel::clamp(t, 0.0f, 1.0f);
        auto lerpCh = [f](keel::u8 u0, keel::u8 u1) constexpr noexcept -> keel::u8 {
            const keel::f32 v0 = keel::as<keel::f32>(u0);
            const keel::f32 v1 = keel::as<keel::f32>(u1);
            return keel::as<keel::u8>(v0 + f * (v1 - v0));
        };
        return {
            lerpCh(a.r, b.r),
            lerpCh(a.g, b.g),
            lerpCh(a.b, b.b),
            lerpCh(a.a, b.a)
        };
    }

    /// Relative luminance in [0..1] per WCAG 2.1 (fast constexpr sRGB-to-linear transfer).
    [[nodiscard]] constexpr keel::f32 RelativeLuminance() const noexcept {
        auto toLin = [](keel::u8 ch) constexpr noexcept -> keel::f32 {
            const keel::f32 c = keel::as<keel::f32>(ch) / 255.0f;
            return (c <= 0.04045f)
                ? (c / 12.92f)
                : (c * (c * (c * 0.305306011f + 0.682171111f) + 0.012522878f));
        };
        return 0.2126f * toLin(r) + 0.7152f * toLin(g) + 0.0722f * toLin(b);
    }

    /// Returns true if WCAG 2.1 relative luminance is below `threshold` (default `0.25f` dark-surface convention).
    [[nodiscard]] constexpr bool IsDarkSurface(keel::f32 threshold = 0.25f) const noexcept {
        return RelativeLuminance() < threshold;
    }

    /// WCAG 2.1 contrast ratio in [1.0 .. 21.0] (AA >= 4.5, AAA >= 7.0).
    [[nodiscard]] static constexpr keel::f32 ContrastRatio(Color a, Color b) noexcept {
        const keel::f32 la = a.RelativeLuminance();
        const keel::f32 lb = b.RelativeLuminance();
        const keel::f32 hi = (la > lb) ? la : lb;
        const keel::f32 lo = (la > lb) ? lb : la;
        return (hi + 0.05f) / (lo + 0.05f);
    }

    /// Picks whichever ink (`darkInk` or `lightInk`) maximizes WCAG contrast against `bg`.
    [[nodiscard]] static constexpr Color BestTextColor(
        Color bg,
        Color darkInk = DefaultDarkInk(),
        Color lightInk = DefaultLightInk()
    ) noexcept {
        return (ContrastRatio(bg, darkInk) >= ContrastRatio(bg, lightInk)) ? darkInk : lightInk;
    }

    /// Converts RGB to HSL (`h` in [0..360), `s` and `l` in [0..1]).
    constexpr void ToHsl(keel::f32& outH, keel::f32& outS, keel::f32& outL) const noexcept {
        const keel::f32 rf = keel::as<keel::f32>(r) / 255.0f;
        const keel::f32 gf = keel::as<keel::f32>(g) / 255.0f;
        const keel::f32 bf = keel::as<keel::f32>(b) / 255.0f;
        const keel::f32 cMax = keel::max(rf, keel::max(gf, bf));
        const keel::f32 cMin = keel::min(rf, keel::min(gf, bf));
        const keel::f32 delta = cMax - cMin;

        outL = 0.5f * (cMax + cMin);
        if (delta <= 1.0e-5f) {
            outH = 0.0f;
            outS = 0.0f;
            return;
        }
        outS = delta / (1.0f - keel::abs(2.0f * outL - 1.0f));
        if (cMax == rf) {
            outH = 60.0f * ((gf - bf) / delta);
            if (outH < 0.0f) outH += 360.0f;
        } else if (cMax == gf) {
            outH = 60.0f * ((bf - rf) / delta + 2.0f);
        } else {
            outH = 60.0f * ((rf - gf) / delta + 4.0f);
        }
    }

    /// Constructs a Color from HSL (`h` in degrees, `s` and `l` in [0..1], `alpha` in [0..255]).
    [[nodiscard]] static constexpr Color FromHsl(
        keel::f32 h,
        keel::f32 s,
        keel::f32 l,
        keel::u8 alpha = 255
    ) noexcept {
        s = keel::clamp(s, 0.0f, 1.0f);
        l = keel::clamp(l, 0.0f, 1.0f);
        while (h < 0.0f) h += 360.0f;
        while (h >= 360.0f) h -= 360.0f;

        const keel::f32 c = (1.0f - keel::abs(2.0f * l - 1.0f)) * s;
        const keel::f32 h60 = h / 60.0f;
        const keel::f32 hMod2 = h60 - 2.0f * keel::as<keel::f32>(keel::as<keel::i32>(h60 * 0.5f));
        const keel::f32 x = c * (1.0f - keel::abs(hMod2 - 1.0f));
        const keel::f32 m = l - 0.5f * c;

        keel::f32 rf = 0.0f, gf = 0.0f, bf = 0.0f;
        if (h < 60.0f)       { rf = c; gf = x; bf = 0.0f; }
        else if (h < 120.0f) { rf = x; gf = c; bf = 0.0f; }
        else if (h < 180.0f) { rf = 0.0f; gf = c; bf = x; }
        else if (h < 240.0f) { rf = 0.0f; gf = x; bf = c; }
        else if (h < 300.0f) { rf = x; gf = 0.0f; bf = c; }
        else                 { rf = c; gf = 0.0f; bf = x; }

        auto toU8 = [](keel::f32 v) constexpr noexcept -> keel::u8 {
            return keel::as<keel::u8>(keel::clamp(keel::round_i32(v * 255.0f), 0, 255));
        };
        return {toU8(rf + m), toU8(gf + m), toU8(bf + m), alpha};
    }

    /// Shifts HSL lightness by `deltaL` (positive = lighter, negative = darker) while preserving hue & saturation.
    [[nodiscard]] constexpr Color ShiftLightness(keel::f32 deltaL) const noexcept {
        keel::f32 h = 0.0f, s = 0.0f, l = 0.0f;
        ToHsl(h, s, l);
        return FromHsl(h, s, keel::clamp(l + deltaL, 0.0f, 1.0f), a);
    }

    /// Shifts HSL hue by `deltaDeg` degrees, with optional saturation & lightness adjustments.
    [[nodiscard]] constexpr Color ShiftHue(
        keel::f32 deltaDeg,
        keel::f32 deltaS = 0.0f,
        keel::f32 deltaL = 0.0f
    ) const noexcept {
        keel::f32 h = 0.0f, s = 0.0f, l = 0.0f;
        ToHsl(h, s, l);
        return FromHsl(
            h + deltaDeg,
            keel::clamp(s + deltaS, 0.0f, 1.0f),
            keel::clamp(l + deltaL, 0.0f, 1.0f),
            a
        );
    }

    [[nodiscard]] constexpr Color Lighten(keel::f32 amount) const noexcept {
        return ShiftLightness(keel::clamp(amount, 0.0f, 1.0f));
    }

    [[nodiscard]] constexpr Color Darken(keel::f32 amount) const noexcept {
        return ShiftLightness(-keel::clamp(amount, 0.0f, 1.0f));
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, Color c) noexcept {
        h.add(c.ToUint32());
    }
};

/// Gradient geometry kind for `Gradient` and `ICanvas::DrawGradientRoundRect`.
enum class GradientKind : keel::u8 {
    Linear = 0, ///< Directional linear gradient from normalized `start` to `end` inside the target rect
    Radial      ///< Radial gradient centered at normalized `start` with normalized radius `end.x`
};

/// Single color stop along a normalized `[0..1]` gradient ramp.
struct GradientStop {
    keel::f32 offset{0.0f};
    Color     color{0, 0, 0, 0};

    template <typename H>
    friend constexpr void keel_hash(H& h, const GradientStop& s) noexcept {
        h.add(s.offset, s.color);
    }
};

/// Zero-heap POD gradient specification (Linear or Radial, up to 4 stops, normalized `[0..1]` rect coordinates).
struct Gradient {
    GradientKind kind{GradientKind::Linear};
    Vec2 start{0.0f, 0.0f};
    Vec2 end{1.0f, 1.0f};
    keel::StaticArray<GradientStop, 4> stops{};
    keel::u8 stopCount{0u};

    [[nodiscard]] constexpr bool IsValid() const noexcept {
        return stopCount >= 2u;
    }

    [[nodiscard]] constexpr bool HasVisibleColor() const noexcept {
        if (stopCount < 2u) return false;
        for (keel::u8 i = 0u; i < stopCount && i < 4u; ++i) {
            if (stops[i].color.a > 0u) return true;
        }
        return false;
    }

    /// Computes normalized `start` and `end` endpoints for CSS-style clockwise angle in degrees
    /// (`0` = bottom->top, `90` = left->right, `135` = top-left->bottom-right, `180` = top->bottom).
    static inline void EndpointsFromAngle(keel::f32 angleDeg, Vec2& outStart, Vec2& outEnd) noexcept {
        const keel::f32 rad = keel::deg_to_rad(angleDeg);
        const keel::f32 dx = keel::sin(rad);
        const keel::f32 dy = -keel::cos(rad);
        const keel::f32 maxAxis = keel::max(keel::abs(dx), keel::abs(dy));
        const keel::f32 halfSpan = (maxAxis > 1.0e-5f) ? (0.5f / maxAxis) : 0.5f;
        outStart = Vec2{0.5f - dx * halfSpan, 0.5f - dy * halfSpan};
        outEnd   = Vec2{0.5f + dx * halfSpan, 0.5f + dy * halfSpan};
    }

    [[nodiscard]] static constexpr Gradient LinearPoints(Color c0, Color c1, Vec2 p0, Vec2 p1) noexcept {
        Gradient g{};
        g.kind = GradientKind::Linear;
        g.start = p0;
        g.end = p1;
        g.stops[0] = GradientStop{0.0f, c0};
        g.stops[1] = GradientStop{1.0f, c1};
        g.stopCount = 2u;
        return g;
    }

    [[nodiscard]] static inline Gradient Linear(Color c0, Color c1, keel::f32 angleDeg = 135.0f) noexcept {
        Vec2 p0{};
        Vec2 p1{};
        EndpointsFromAngle(angleDeg, p0, p1);
        return LinearPoints(c0, c1, p0, p1);
    }

    [[nodiscard]] static inline Gradient Linear3(
        Color c0,
        Color c1,
        Color c2,
        keel::f32 angleDeg = 135.0f,
        keel::f32 midOffset = 0.5f
    ) noexcept {
        Gradient g{};
        g.kind = GradientKind::Linear;
        EndpointsFromAngle(angleDeg, g.start, g.end);
        g.stops[0] = GradientStop{0.0f, c0};
        g.stops[1] = GradientStop{keel::clamp(midOffset, 0.05f, 0.95f), c1};
        g.stops[2] = GradientStop{1.0f, c2};
        g.stopCount = 3u;
        return g;
    }

    [[nodiscard]] static constexpr Gradient Radial(
        Color centerColor,
        Color edgeColor,
        Vec2 center = Vec2{0.5f, 0.5f},
        keel::f32 radius = 1.0f
    ) noexcept {
        Gradient g{};
        g.kind = GradientKind::Radial;
        g.start = center;
        g.end = Vec2{keel::max(0.05f, radius), 0.0f};
        g.stops[0] = GradientStop{0.0f, centerColor};
        g.stops[1] = GradientStop{1.0f, edgeColor};
        g.stopCount = 2u;
        return g;
    }

    [[nodiscard]] static constexpr Gradient Radial3(
        Color c0,
        Color c1,
        Color c2,
        Vec2 center = Vec2{0.5f, 0.5f},
        keel::f32 radius = 1.0f,
        keel::f32 midOffset = 0.5f
    ) noexcept {
        Gradient g{};
        g.kind = GradientKind::Radial;
        g.start = center;
        g.end = Vec2{keel::max(0.05f, radius), 0.0f};
        g.stops[0] = GradientStop{0.0f, c0};
        g.stops[1] = GradientStop{keel::clamp(midOffset, 0.05f, 0.95f), c1};
        g.stops[2] = GradientStop{1.0f, c2};
        g.stopCount = 3u;
        return g;
    }

    /// Evaluates the gradient at normalized position `t` in `[0..1]`.
    [[nodiscard]] constexpr Color Sample(keel::f32 t) const noexcept {
        if (stopCount == 0u) return Color::Transparent();
        if (stopCount == 1u) return stops[0].color;
        const keel::u8 n = (stopCount > 4u) ? 4u : stopCount;
        const keel::f32 ct = keel::clamp(t, 0.0f, 1.0f);
        if (ct <= stops[0].offset) return stops[0].color;
        for (keel::u8 i = 1u; i < n; ++i) {
            if (ct <= stops[i].offset) {
                const keel::f32 span = stops[i].offset - stops[i - 1u].offset;
                const keel::f32 localT = (span > 1.0e-5f) ? ((ct - stops[i - 1u].offset) / span) : 1.0f;
                return Color::Lerp(stops[i - 1u].color, stops[i].color, localT);
            }
        }
        return stops[n - 1u].color;
    }

    /// Representative midpoint color for solid fallback renderers and WCAG contrast estimation.
    [[nodiscard]] constexpr Color AverageColor() const noexcept {
        return Sample(0.5f);
    }

    [[nodiscard]] constexpr Gradient WithAlphaF(keel::f32 factor) const noexcept {
        Gradient out = *this;
        const keel::u8 n = (out.stopCount > 4u) ? 4u : out.stopCount;
        for (keel::u8 i = 0u; i < n; ++i) {
            out.stops[i].color = out.stops[i].color.WithAlphaF(factor);
        }
        return out;
    }

    [[nodiscard]] constexpr Gradient ScaleAlpha(keel::u8 factor) const noexcept {
        if (factor == 255u) return *this;
        Gradient out = *this;
        const keel::u8 n = (out.stopCount > 4u) ? 4u : out.stopCount;
        for (keel::u8 i = 0u; i < n; ++i) {
            out.stops[i].color = out.stops[i].color.ScaleAlpha(factor);
        }
        return out;
    }

    /// Adjusts all stops for hover / active / disabled interaction states.
    [[nodiscard]] constexpr Gradient AdjustedForState(
        bool hovered,
        bool active,
        bool disabled,
        keel::f32 disabledOpacity = 0.45f
    ) const noexcept {
        Gradient out = *this;
        const keel::u8 n = (out.stopCount > 4u) ? 4u : out.stopCount;
        for (keel::u8 i = 0u; i < n; ++i) {
            Color c = out.stops[i].color;
            if (disabled) {
                c = c.WithAlphaF(disabledOpacity);
            } else if (active) {
                c = c.ShiftLightness(-0.07f);
            } else if (hovered) {
                c = c.ShiftLightness(0.06f);
            }
            out.stops[i].color = c;
        }
        return out;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Gradient& g) noexcept {
        const keel::u8 n = (g.stopCount > 4u) ? 4u : g.stopCount;
        h.add(g.kind, g.start, g.end, n);
        for (keel::u8 i = 0u; i < n; ++i) {
            h.add(g.stops[i]);
        }
    }
};

} // namespace guikit
