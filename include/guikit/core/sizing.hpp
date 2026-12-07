#pragma once

#include "guikit/core/geometry.hpp"
#include "keel/core.h"
#include "keel/math.h"
#include "keel/ref.h"

namespace guikit {

/// Universal 1D/2D orientation for layout and components (ScrollArea, Splitter, Slider, Separator).
enum class Orientation : keel::u8 {
    Vertical,
    Horizontal,
    Both
};

/// Universal conditional visibility policy (Scrollbars, ClearButtons, Headers, Legends).
enum class VisibilityPolicy : keel::u8 {
    Auto,    ///< Context-dependent / shown when needed (e.g. on overflow, content presence, hover)
    Always,  ///< Unconditionally shown
    Never    ///< Suppressed / never rendered
};

/// Non-allocating 16-byte view wrapper for candidate text strings used in dynamic layout sizing.
class KEEL_LIFETIME_POINTER TextVariants {
public:
    constexpr TextVariants() noexcept = default;

    constexpr TextVariants(std::initializer_list<keel::StringRef> list KEEL_LIFETIMEBOUND) noexcept
        : m_span(list) {}

    constexpr TextVariants(keel::ArrayRef<keel::StringRef> s) noexcept
        : m_span(s) {}

    template <typename R>
        requires(!keel::IsSame<keel::Decay<R>, TextVariants> &&
                 !keel::IsSame<keel::Decay<R>, keel::ArrayRef<keel::StringRef>> &&
                 requires(const R& r) { keel::ArrayRef<keel::StringRef>(r); })
    constexpr TextVariants(const R& range) noexcept
        : m_span(range) {}

    [[nodiscard]] constexpr auto begin() const noexcept { return m_span.begin(); }
    [[nodiscard]] constexpr auto end() const noexcept { return m_span.end(); }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_span.empty(); }
    [[nodiscard]] constexpr keel::usize size() const noexcept { return m_span.size(); }
    [[nodiscard]] constexpr keel::ArrayRef<keel::StringRef> span() const noexcept { return m_span; }

    [[nodiscard]] constexpr bool operator==(const TextVariants& other) const noexcept {
        return m_span == other.m_span;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, TextVariants tv) noexcept {
        h.add(tv.m_span);
    }

private:
    keel::ArrayRef<keel::StringRef> m_span{};
};
static_assert(sizeof(TextVariants) == 2 * sizeof(void*), "TextVariants must remain 2 * sizeof(void*) bytes");

/// Universal control size token (`None`, `Xs`, `Sm`, `Md`, `Lg`, `Xl`), explicit target height in `dp`,
/// or factor relative to the theme's `Md` baseline (`UiSize::Factor(1.25f)`).
struct UiSize {
    enum class Preset : keel::u8 {
        None = 0, ///< Zero / unpadded / no gap / square corners
        Xs,       ///< Extra Small (compact toolbars, inline badges, dense data tables)
        Sm,       ///< Small (secondary panels, compact forms)
        Md,       ///< Medium (standard default controls across the engine)
        Lg,       ///< Large (prominent action bars, touch-friendly interfaces)
        Xl,       ///< Extra Large (hero actions, emergency stops, kiosk displays)
        Dp,       ///< Custom target baseline height in logical dp
        Factor    ///< Custom multiplier relative to the theme's `Md` baseline
    };

private:
    static constexpr keel::i32 kPresetCount = 6;
    static constexpr keel::f32 kFixedScale = 1024.0f;
    static constexpr keel::f32 kMaxCustomVal = 1000000.0f;

    keel::i32 m_encoded{keel::as<keel::i32>(Preset::Md)};

    constexpr explicit UiSize(keel::i32 encoded) noexcept : m_encoded(encoded) {}

    [[nodiscard]] static constexpr keel::i32 EncodeDp(keel::f32 dp) noexcept {
        if (!(dp > 0.0f)) return keel::as<keel::i32>(Preset::None);
        const keel::f32 clamped = (dp > kMaxCustomVal) ? kMaxCustomVal : dp;
        return kPresetCount + keel::as<keel::i32>(clamped * kFixedScale + 0.5f);
    }

    [[nodiscard]] static constexpr keel::i32 EncodeFactor(keel::f32 factor) noexcept {
        if (!(factor > 0.0f)) return keel::as<keel::i32>(Preset::Md);
        const keel::f32 clamped = (factor > kMaxCustomVal) ? kMaxCustomVal : factor;
        const keel::i32 q = keel::as<keel::i32>(clamped * kFixedScale + 0.5f);
        return -keel::max<keel::i32>(1, q);
    }

public:
    constexpr UiSize() noexcept = default;

    constexpr UiSize(keel::f32 dp) noexcept : m_encoded(EncodeDp(dp)) {}
    constexpr UiSize(::guikit::Dp dp) noexcept : m_encoded(EncodeDp(dp.value)) {}

    [[nodiscard]] static constexpr UiSize Dp(keel::f32 dp) noexcept { return UiSize(EncodeDp(dp)); }
    [[nodiscard]] static constexpr UiSize Factor(keel::f32 factor) noexcept { return UiSize(EncodeFactor(factor)); }

    static const UiSize None;
    static const UiSize Xs;
    static const UiSize Sm;
    static const UiSize Md;
    static const UiSize Lg;
    static const UiSize Xl;

    [[nodiscard]] constexpr Preset GetPreset() const noexcept {
        if (m_encoded >= 0 && m_encoded < kPresetCount) {
            return keel::from_underlying<Preset>(m_encoded);
        }
        return (m_encoded < 0) ? Preset::Factor : Preset::Dp;
    }

    [[nodiscard]] constexpr bool IsNone() const noexcept { return m_encoded == keel::as<keel::i32>(Preset::None); }
    [[nodiscard]] constexpr bool IsPreset() const noexcept { return m_encoded >= 0 && m_encoded < kPresetCount; }
    [[nodiscard]] constexpr bool IsDp() const noexcept { return m_encoded >= kPresetCount; }
    [[nodiscard]] constexpr bool IsFactor() const noexcept { return m_encoded < 0; }
    [[nodiscard]] constexpr bool IsCustom() const noexcept { return !IsPreset(); }

    [[nodiscard]] constexpr keel::f32 CustomValue() const noexcept {
        if (m_encoded >= kPresetCount) {
            return keel::as<keel::f32>(m_encoded - kPresetCount) / kFixedScale;
        }
        if (m_encoded < 0) {
            return keel::as<keel::f32>(-m_encoded) / kFixedScale;
        }
        return 0.0f;
    }

    [[nodiscard]] constexpr keel::usize TableIndex() const noexcept {
        return IsPreset() ? keel::as<keel::usize>(m_encoded) : keel::as<keel::usize>(Preset::Md);
    }

    [[nodiscard]] constexpr keel::f32 ResolveFactor(keel::f32 mdHeightDp) const noexcept {
        if (m_encoded >= kPresetCount) {
            const keel::f32 targetDp = keel::as<keel::f32>(m_encoded - kPresetCount) / kFixedScale;
            return (mdHeightDp > 0.0f) ? (targetDp / mdHeightDp) : 1.0f;
        }
        if (m_encoded < 0) {
            return keel::as<keel::f32>(-m_encoded) / kFixedScale;
        }
        return 1.0f;
    }

    [[nodiscard]] constexpr keel::i32 Encoded() const noexcept { return m_encoded; }
    [[nodiscard]] static constexpr UiSize FromEncoded(keel::i32 raw) noexcept { return UiSize(raw); }

    [[nodiscard]] constexpr bool operator==(const UiSize& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, UiSize s) noexcept {
        h.add(s.m_encoded);
    }
};

inline constexpr UiSize UiSize::None{keel::as<keel::i32>(UiSize::Preset::None)};
inline constexpr UiSize UiSize::Xs{keel::as<keel::i32>(UiSize::Preset::Xs)};
inline constexpr UiSize UiSize::Sm{keel::as<keel::i32>(UiSize::Preset::Sm)};
inline constexpr UiSize UiSize::Md{keel::as<keel::i32>(UiSize::Preset::Md)};
inline constexpr UiSize UiSize::Lg{keel::as<keel::i32>(UiSize::Preset::Lg)};
inline constexpr UiSize UiSize::Xl{keel::as<keel::i32>(UiSize::Preset::Xl)};
static_assert(sizeof(UiSize) == 4, "UiSize must remain 4 bytes");

/// Direction of primary layout axis.
enum class FlexDirection : keel::u8 {
    Row,    ///< Children laid out horizontally from left to right
    Column, ///< Children laid out vertically from top to bottom
    Wrap,   ///< Children laid out horizontally and wrapped to subsequent lines upon overflow
    Grid    ///< 12-column responsive grid with automatic line wrapping
};

/// Sizing policy along an axis.
enum class SizeMode : keel::u8 {
    Stretch,    ///< Expands to fill available space allocated by parent container
    Fit,        ///< Shrinks to hug content / intrinsic child sizes
    Fixed       ///< Explicit dimension in points
};

/// Unified layout sizing policy along a single axis (`width` or `height`).
///
/// Combines symbolic sizing modes (`Auto`, `Fit`, `Stretch`) and explicit dimensions in logical `dp` (`Fixed`)
/// into a single 8-byte value type so mutually exclusive policies cannot conflict:
/// - `AxisSize::Auto()` / `{}`: contextual default resolved by the widget or container
/// - `SizeMode::Fit` / `AxisSize::Fit()`: shrink-wraps intrinsic content
/// - `SizeMode::Stretch` / `AxisSize::Stretch(weight = 1.0f)`: expands to fill available parent space (with optional proportional flex weight)
/// - `180.0f` / `AxisSize::Fixed(180.0f)`: exact dimension in logical `dp` (`> 0.0f`)
struct AxisSize {
    enum class Kind : keel::u8 {
        Auto = 0,
        Stretch,
        Fit,
        Fixed
    };

private:
    keel::f32 m_value{0.0f}; ///< Fixed dimension in dp (when `Fixed`) or proportional flex weight (when `Stretch`)
    Kind m_kind{Kind::Auto};

    constexpr AxisSize(Kind kind, keel::f32 value) noexcept : m_value(value), m_kind(kind) {}

public:
    constexpr AxisSize() noexcept = default;

    constexpr AxisSize(SizeMode mode) noexcept
        : m_value(mode == SizeMode::Stretch ? 1.0f : 0.0f),
          m_kind(mode == SizeMode::Stretch ? Kind::Stretch : Kind::Fit) {}

    constexpr AxisSize(::guikit::Dp dp) noexcept
        : m_value(dp.value > 0.0f ? dp.value : 0.0f),
          m_kind(dp.value > 0.0f ? Kind::Fixed : Kind::Auto) {}

    template <typename T>
        requires ((keel::IsFloatingPoint<keel::RemoveCvRef<T>> || keel::IsIntegral<keel::RemoveCvRef<T>>) &&
                  !keel::IsSame<keel::RemoveCvRef<T>, bool> &&
                  !keel::IsSame<keel::RemoveCvRef<T>, char>)
    constexpr AxisSize(T dp) noexcept
        : m_value(dp > keel::as<T>(0) ? keel::as<keel::f32>(dp) : 0.0f),
          m_kind(dp > keel::as<T>(0) ? Kind::Fixed : Kind::Auto) {}

    [[nodiscard]] static constexpr AxisSize Auto() noexcept { return {}; }
    [[nodiscard]] static constexpr AxisSize Fit() noexcept { return AxisSize(Kind::Fit, 0.0f); }
    [[nodiscard]] static constexpr AxisSize Stretch(keel::f32 weight = 1.0f) noexcept {
        return AxisSize(Kind::Stretch, (weight > 0.0f) ? weight : 1.0f);
    }
    [[nodiscard]] static constexpr AxisSize Fixed(keel::f32 dp) noexcept {
        return (dp > 0.0f) ? AxisSize(Kind::Fixed, dp) : AxisSize{};
    }
    [[nodiscard]] static constexpr AxisSize Fixed(::guikit::Dp dp) noexcept {
        return Fixed(dp.value);
    }

    [[nodiscard]] constexpr Kind GetKind() const noexcept { return m_kind; }
    [[nodiscard]] constexpr bool IsAuto() const noexcept { return m_kind == Kind::Auto; }
    [[nodiscard]] constexpr bool IsFit() const noexcept { return m_kind == Kind::Fit; }
    [[nodiscard]] constexpr bool IsStretch() const noexcept { return m_kind == Kind::Stretch; }
    [[nodiscard]] constexpr bool IsFixed() const noexcept { return m_kind == Kind::Fixed; }
    [[nodiscard]] constexpr keel::f32 Dp() const noexcept { return (m_kind == Kind::Fixed) ? m_value : 0.0f; }
    [[nodiscard]] constexpr keel::f32 StretchWeight() const noexcept {
        return (m_kind == Kind::Stretch && m_value > 0.0f) ? m_value : 1.0f;
    }
    [[nodiscard]] constexpr bool HasCustomStretchWeight() const noexcept {
        return m_kind == Kind::Stretch && m_value > 0.0f && m_value != 1.0f;
    }

    [[nodiscard]] constexpr SizeMode ResolveMode(SizeMode autoDefault) const noexcept {
        switch (m_kind) {
            case Kind::Auto:    return autoDefault;
            case Kind::Stretch: return SizeMode::Stretch;
            case Kind::Fit:     return SizeMode::Fit;
            case Kind::Fixed:   return SizeMode::Fixed;
        }
        return autoDefault;
    }

    [[nodiscard]] constexpr bool operator==(const AxisSize& other) const noexcept {
        return m_kind == other.m_kind && m_value == other.m_value;
    }
    [[nodiscard]] constexpr bool operator==(SizeMode mode) const noexcept {
        if (mode == SizeMode::Stretch) return m_kind == Kind::Stretch;
        if (mode == SizeMode::Fit) return m_kind == Kind::Fit;
        return m_kind == Kind::Fixed;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, AxisSize s) noexcept {
        h.add(s.m_kind, s.Dp(), s.StretchWeight());
    }
};
static_assert(sizeof(AxisSize) == 8, "AxisSize must remain compact (8 bytes)");

/// Control-slot vertical sizing floor for `Element` form fields (`Auto`, `Fit`, `Field`, or explicit `Dp`).
///
/// - `SlotHeight::Auto()` / `{}`: inherits from the enclosing `Zone::slotHeight` (defaults to `Fit`)
/// - `SlotHeight::Fit()`: uses the hosted control's natural intrinsic height (e.g. ~20dp for `Switch`/`Checkbox`)
/// - `SlotHeight::Field()`: enforces a minimum slot height equal to `theme.GetInputField(size).defaultHeight`,
///   giving uniform vertical row rhythm in `Leading`/`Trailing` inspectors and vertically centering compact controls
///   against adjacent inputs in horizontal `Stacked` form rows
/// - `SlotHeight::Dp(val)`: explicit minimum control-slot height in logical `dp`
struct SlotHeight {
    enum class Kind : keel::u8 {
        Auto = 0,
        Fit,
        Field,
        Fixed
    };

private:
    keel::f32 m_dp{0.0f};
    Kind m_kind{Kind::Auto};

    constexpr SlotHeight(Kind kind, keel::f32 dp = 0.0f) noexcept : m_dp(dp), m_kind(kind) {}

public:
    constexpr SlotHeight() noexcept = default;

    constexpr SlotHeight(::guikit::Dp dp) noexcept
        : m_dp(dp.value > 0.0f ? dp.value : 0.0f),
          m_kind(dp.value > 0.0f ? Kind::Fixed : Kind::Auto) {}

    [[nodiscard]] static constexpr SlotHeight Auto() noexcept { return {}; }
    [[nodiscard]] static constexpr SlotHeight Fit() noexcept { return SlotHeight(Kind::Fit); }
    [[nodiscard]] static constexpr SlotHeight Field() noexcept { return SlotHeight(Kind::Field); }
    [[nodiscard]] static constexpr SlotHeight Dp(keel::f32 dp) noexcept {
        return (dp > 0.0f) ? SlotHeight(Kind::Fixed, dp) : SlotHeight{};
    }
    [[nodiscard]] static constexpr SlotHeight Dp(::guikit::Dp dp) noexcept {
        return Dp(dp.value);
    }

    [[nodiscard]] constexpr Kind GetKind() const noexcept { return m_kind; }
    [[nodiscard]] constexpr bool IsAuto() const noexcept { return m_kind == Kind::Auto; }
    [[nodiscard]] constexpr bool IsFit() const noexcept { return m_kind == Kind::Fit; }
    [[nodiscard]] constexpr bool IsField() const noexcept { return m_kind == Kind::Field; }
    [[nodiscard]] constexpr bool IsFixed() const noexcept { return m_kind == Kind::Fixed; }
    [[nodiscard]] constexpr keel::f32 ValueDp() const noexcept { return (m_kind == Kind::Fixed) ? m_dp : 0.0f; }

    [[nodiscard]] constexpr SlotHeight Resolve(SlotHeight inherited) const noexcept {
        if (m_kind != Kind::Auto) return *this;
        return inherited.IsAuto() ? Fit() : inherited;
    }

    [[nodiscard]] constexpr bool operator==(const SlotHeight& other) const noexcept {
        return m_kind == other.m_kind && m_dp == other.m_dp;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, SlotHeight s) noexcept {
        h.add(s.m_kind, s.ValueDp());
    }
};
static_assert(sizeof(SlotHeight) == 8, "SlotHeight must remain compact (8 bytes)");

/// Alignment along the cross axis (perpendicular to FlexDirection) or horizontal content axis.
enum class Alignment : keel::u8 {
    Start,      ///< Align to start of axis (Top in Row, Left in Column)
    Center,     ///< Center along axis
    End,        ///< Align to end of axis (Bottom in Row, Right in Column)
    Stretch     ///< Stretch to fill full cross-axis dimension
};

/// Distribution along the main axis (parallel to FlexDirection) when space is not fully stretched.
enum class Justify : keel::u8 {
    Start,          ///< Pack children at start of main axis
    Center,         ///< Center children along main axis
    End,            ///< Pack children at end of main axis
    SpaceBetween    ///< Distribute items evenly; first item at start, last at end
};

/// Inset margins or internal padding on 4 sides, supporting both explicit pixel insets and semantic design tokens.
struct Padding {
    static constexpr keel::f32 kTokenSentinel = -3.402823466e+38f;

    keel::f32 left{0.0f};
    keel::f32 top{0.0f};
    keel::f32 right{0.0f};
    keel::f32 bottom{0.0f};

    constexpr Padding() noexcept = default;

    /// Uniform explicit pixel padding on all 4 sides.
    constexpr Padding(keel::f32 all) noexcept
        : left(all), top(all), right(all), bottom(all) {}

    /// Uniform explicit dp padding on all 4 sides.
    constexpr Padding(::guikit::Dp all) noexcept
        : left(all.value), top(all.value), right(all.value), bottom(all.value) {}

    /// Explicit pixel padding on 4 individual sides.
    constexpr Padding(keel::f32 l, keel::f32 t, keel::f32 r, keel::f32 b) noexcept
        : left(l), top(t), right(r), bottom(b) {}

    /// Explicit dp padding on 4 individual sides.
    constexpr Padding(::guikit::Dp l, ::guikit::Dp t, ::guikit::Dp r, ::guikit::Dp b) noexcept
        : left(l.value), top(t.value), right(r.value), bottom(b.value) {}

    /// Semantic design token padding dynamically resolved via UiTheme and UI density scale.
    constexpr Padding(UiSize size) noexcept
        : left(kTokenSentinel)
        , top(keel::as<keel::f32>(keel::as<keel::u8>(size.GetPreset())))
        , right(size.IsCustom() ? size.CustomValue() : kTokenSentinel)
        , bottom(kTokenSentinel) {}

    [[nodiscard]] static constexpr Padding All(keel::f32 val) noexcept {
        return Padding(val);
    }

    [[nodiscard]] static constexpr Padding All(::guikit::Dp val) noexcept {
        return Padding(val.value);
    }

    [[nodiscard]] static constexpr Padding Symmetric(keel::f32 horizontal, keel::f32 vertical) noexcept {
        return Padding(horizontal, vertical, horizontal, vertical);
    }

    [[nodiscard]] static constexpr Padding Symmetric(::guikit::Dp horizontal, ::guikit::Dp vertical) noexcept {
        return Padding(horizontal.value, vertical.value, horizontal.value, vertical.value);
    }

    [[nodiscard]] constexpr Padding ScaledBy(keel::f32 factor) const noexcept {
        return IsToken() ? *this : Padding(left * factor, top * factor, right * factor, bottom * factor);
    }

    [[nodiscard]] constexpr bool IsToken() const noexcept {
        return left == kTokenSentinel && bottom == kTokenSentinel;
    }

    [[nodiscard]] constexpr UiSize GetToken() const noexcept {
        if (!IsToken()) return UiSize::None;
        const auto preset = keel::from_underlying<UiSize::Preset>(keel::as<keel::u8>(top));
        switch (preset) {
            case UiSize::Preset::None:   return UiSize::None;
            case UiSize::Preset::Xs:     return UiSize::Xs;
            case UiSize::Preset::Sm:     return UiSize::Sm;
            case UiSize::Preset::Md:     return UiSize::Md;
            case UiSize::Preset::Lg:     return UiSize::Lg;
            case UiSize::Preset::Xl:     return UiSize::Xl;
            case UiSize::Preset::Dp:     return UiSize::Dp(right);
            case UiSize::Preset::Factor: return UiSize::Factor(right);
        }
        return UiSize::None;
    }

    [[nodiscard]] constexpr keel::f32 Horizontal() const noexcept {
        return IsToken() ? 0.0f : (left + right);
    }

    [[nodiscard]] constexpr keel::f32 Vertical() const noexcept {
        return IsToken() ? 0.0f : (top + bottom);
    }

    [[nodiscard]] constexpr bool operator==(const Padding& other) const noexcept {
        if (IsToken() || other.IsToken()) {
            return IsToken() == other.IsToken() && GetToken() == other.GetToken();
        }
        return left == other.left && top == other.top && right == other.right && bottom == other.bottom;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Padding& p) noexcept {
        if (p.IsToken()) {
            h.add(true, p.GetToken());
        } else {
            h.add(false, p.left, p.top, p.right, p.bottom);
        }
    }
};

static_assert(sizeof(Padding) == 16, "Padding must remain exactly 16 bytes for cache line layout");

} // namespace guikit
