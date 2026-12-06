#pragma once

#include "keel/core.h"
#include "keel/math.h"

namespace guikit {

static_assert(sizeof(keel::f32) == 4 && sizeof(keel::f64) == 8, "GuiKit requires 32-bit float and 64-bit double");

/// 2D floating-point vector for layout coordinates, sizes, and offsets.
struct Vec2 {
    keel::f32 x{0.0f};
    keel::f32 y{0.0f};

    constexpr Vec2() noexcept = default;
    constexpr Vec2(keel::f32 inX, keel::f32 inY) noexcept : x(inX), y(inY) {}

    [[nodiscard]] constexpr bool operator==(const Vec2& other) const noexcept {
        return x == other.x && y == other.y;
    }

    [[nodiscard]] constexpr bool operator!=(const Vec2& other) const noexcept {
        return !(*this == other);
    }

    [[nodiscard]] constexpr Vec2 operator+(const Vec2& other) const noexcept {
        return {x + other.x, y + other.y};
    }

    [[nodiscard]] constexpr Vec2 operator-(const Vec2& other) const noexcept {
        return {x - other.x, y - other.y};
    }

    [[nodiscard]] constexpr Vec2 operator*(keel::f32 scalar) const noexcept {
        return {x * scalar, y * scalar};
    }

    [[nodiscard]] constexpr Vec2 operator/(keel::f32 scalar) const noexcept {
        return {x / scalar, y / scalar};
    }

    constexpr Vec2& operator+=(const Vec2& other) noexcept {
        x += other.x;
        y += other.y;
        return *this;
    }

    constexpr Vec2& operator-=(const Vec2& other) noexcept {
        x -= other.x;
        y -= other.y;
        return *this;
    }

    constexpr Vec2& operator*=(keel::f32 scalar) noexcept {
        x *= scalar;
        y *= scalar;
        return *this;
    }

    [[nodiscard]] keel::f32 Length() const noexcept {
        return keel::sqrt(x * x + y * y);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Vec2& v) noexcept {
        h.add(v.x, v.y);
    }
};

/// 2D rectangle defined by top-left position and dimensions.
struct Rect {
    keel::f32 x{0.0f};
    keel::f32 y{0.0f};
    keel::f32 w{0.0f};
    keel::f32 h{0.0f};

    constexpr Rect() noexcept = default;
    constexpr Rect(keel::f32 inX, keel::f32 inY, keel::f32 inW, keel::f32 inH) noexcept
        : x(inX), y(inY), w(inW), h(inH) {}
    constexpr Rect(Vec2 pos, Vec2 size) noexcept
        : x(pos.x), y(pos.y), w(size.x), h(size.y) {}

    [[nodiscard]] constexpr Vec2 Pos() const noexcept { return {x, y}; }
    [[nodiscard]] constexpr Vec2 Size() const noexcept { return {w, h}; }

    [[nodiscard]] constexpr keel::f32 Left() const noexcept { return x; }
    [[nodiscard]] constexpr keel::f32 Top() const noexcept { return y; }
    [[nodiscard]] constexpr keel::f32 Right() const noexcept { return x + w; }
    [[nodiscard]] constexpr keel::f32 Bottom() const noexcept { return y + h; }

    [[nodiscard]] constexpr Vec2 Center() const noexcept {
        return {x + w * 0.5f, y + h * 0.5f};
    }

    [[nodiscard]] constexpr bool Contains(Vec2 pt) const noexcept {
        return w > 0.0f && h > 0.0f && pt.x >= x && pt.x <= (x + w) && pt.y >= y && pt.y <= (y + h);
    }

    [[nodiscard]] constexpr bool Intersects(const Rect& other) const noexcept {
        return x < other.Right() && Right() > other.x &&
               y < other.Bottom() && Bottom() > other.y;
    }

    [[nodiscard]] constexpr Rect Intersect(const Rect& other) const noexcept {
        const keel::f32 nx = keel::max(x, other.x);
        const keel::f32 ny = keel::max(y, other.y);
        const keel::f32 nr = keel::min(Right(), other.Right());
        const keel::f32 nb = keel::min(Bottom(), other.Bottom());
        if (nr <= nx || nb <= ny) {
            return {nx, ny, 0.0f, 0.0f};
        }
        return {nx, ny, nr - nx, nb - ny};
    }

    [[nodiscard]] constexpr Rect Inset(keel::f32 amount) const noexcept {
        return {x + amount, y + amount, keel::max(0.0f, w - 2.0f * amount), keel::max(0.0f, h - 2.0f * amount)};
    }

    [[nodiscard]] constexpr Rect Inset(keel::f32 dx, keel::f32 dy) const noexcept {
        return {x + dx, y + dy, keel::max(0.0f, w - 2.0f * dx), keel::max(0.0f, h - 2.0f * dy)};
    }

    [[nodiscard]] constexpr keel::f32 Area() const noexcept {
        return (w > 0.0f && h > 0.0f) ? (w * h) : 0.0f;
    }

    [[nodiscard]] constexpr Rect Union(const Rect& other) const noexcept {
        if (w <= 0.0f || h <= 0.0f) return other;
        if (other.w <= 0.0f || other.h <= 0.0f) return *this;
        const keel::f32 nx = keel::min(x, other.x);
        const keel::f32 ny = keel::min(y, other.y);
        const keel::f32 nr = keel::max(Right(), other.Right());
        const keel::f32 nb = keel::max(Bottom(), other.Bottom());
        return {nx, ny, nr - nx, nb - ny};
    }

    [[nodiscard]] constexpr bool operator==(const Rect& other) const noexcept {
        return x == other.x && y == other.y && w == other.w && h == other.h;
    }

    [[nodiscard]] constexpr bool operator!=(const Rect& other) const noexcept {
        return !(*this == other);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Rect& r) noexcept {
        h.add(r.x, r.y, r.w, r.h);
    }
};

/// Uniform scale followed by a translation: `p -> p * scale + offset`. Maps a local coordinate space into its
/// parent's (or, composed along a branch, into the frame's). There is no rotation or shear by design: every
/// layout transform in the engine scales about a point.
struct Transform2D {
    keel::f32 scale{1.0f};
    Vec2 offset{0.0f, 0.0f};

    /// Scales by `s` about `origin`, which stays fixed: `origin + (p - origin) * s`.
    [[nodiscard]] static constexpr Transform2D ScaleAbout(Vec2 origin, keel::f32 s) noexcept {
        return Transform2D{s, Vec2{origin.x * (1.0f - s), origin.y * (1.0f - s)}};
    }

    [[nodiscard]] constexpr bool IsIdentity() const noexcept {
        return scale == 1.0f && offset.x == 0.0f && offset.y == 0.0f;
    }

    [[nodiscard]] constexpr Vec2 Apply(Vec2 p) const noexcept {
        return Vec2{p.x * scale + offset.x, p.y * scale + offset.y};
    }
    [[nodiscard]] constexpr Rect Apply(const Rect& r) const noexcept {
        return Rect(r.x * scale + offset.x, r.y * scale + offset.y, r.w * scale, r.h * scale);
    }
    [[nodiscard]] constexpr Vec2 Invert(Vec2 p) const noexcept {
        return Vec2{(p.x - offset.x) / scale, (p.y - offset.y) / scale};
    }
    [[nodiscard]] constexpr Rect Invert(const Rect& r) const noexcept {
        return Rect((r.x - offset.x) / scale, (r.y - offset.y) / scale, r.w / scale, r.h / scale);
    }

    /// The transform that applies `inner` first and then this one (inner space -> this transform's target).
    [[nodiscard]] constexpr Transform2D Then(const Transform2D& inner) const noexcept {
        return Transform2D{scale * inner.scale, Vec2{inner.offset.x * scale + offset.x, inner.offset.y * scale + offset.y}};
    }

    /// The transform that maps this transform's target space back into its source space.
    [[nodiscard]] constexpr Transform2D Inverse() const noexcept {
        return Transform2D{1.0f / scale, Vec2{-offset.x / scale, -offset.y / scale}};
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Transform2D& xf) noexcept {
        h.add(xf.scale, xf.offset);
    }
};

/// Content fitting policy within a target bounding box (Image, Scene, Video).
enum class ObjectFit : keel::u8 {
    Contain,    ///< Scale uniformly to fit entirely inside destination bounds (default)
    Cover,      ///< Scale uniformly to fill destination bounds completely (cropping excess)
    Fill,       ///< Stretch non-uniformly to match destination width and height
    ScaleDown,  ///< Like Contain, but never enlarges above 100% (1:1) natural size
    Original    ///< Keep 1:1 natural dimensions without scaling
};

/// Pure geometric helper computing the fitted destination rectangle for `srcSize` inside `dstRect`.
[[nodiscard]] constexpr Rect ComputeBoxFit(
    ObjectFit fit,
    Vec2 srcSize,
    Rect dstRect,
    keel::f32 alignX = 0.5f,
    keel::f32 alignY = 0.5f
) noexcept {
    if (dstRect.w <= 0.0f || dstRect.h <= 0.0f) {
        return {dstRect.x, dstRect.y, 0.0f, 0.0f};
    }
    if (srcSize.x <= 0.0f || srcSize.y <= 0.0f || fit == ObjectFit::Fill) {
        return dstRect;
    }

    keel::f32 scale = 1.0f;
    const keel::f32 scaleX = dstRect.w / srcSize.x;
    const keel::f32 scaleY = dstRect.h / srcSize.y;

    switch (fit) {
        case ObjectFit::Contain:
            scale = keel::min(scaleX, scaleY);
            break;
        case ObjectFit::Cover:
            scale = keel::max(scaleX, scaleY);
            break;
        case ObjectFit::ScaleDown:
            scale = keel::min(1.0f, keel::min(scaleX, scaleY));
            break;
        case ObjectFit::Original:
            scale = 1.0f;
            break;
        case ObjectFit::Fill:
            return dstRect;
    }

    const keel::f32 outW = srcSize.x * scale;
    const keel::f32 outH = srcSize.y * scale;
    const keel::f32 outX = dstRect.x + (dstRect.w - outW) * alignX;
    const keel::f32 outY = dstRect.y + (dstRect.h - outH) * alignY;
    return {outX, outY, outW, outH};
}

/// Density-independent point unit (dp) wrapper.
struct Dp {
    keel::f32 value{0.0f};

    constexpr explicit Dp(keel::f32 v) noexcept : value(v) {}

    [[nodiscard]] constexpr keel::f32 ToPixels(keel::f32 scaleFactor) const noexcept {
        return keel::round(value * scaleFactor);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, Dp d) noexcept {
        h.add(d.value);
    }
};

namespace literals {
    constexpr Dp operator""_dp(long double v) noexcept {
        return Dp(keel::as<keel::f32>(v));
    }
    constexpr Dp operator""_dp(unsigned long long v) noexcept {
        return Dp(keel::as<keel::f32>(v));
    }
} // namespace literals

} // namespace guikit
