#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

/// Semantic visual variants for colors, states, and emphasis across all widgets.
enum class UiVariant : keel::u8 {
    Default,    ///< Neutral base styling
    Primary,    ///< Primary brand/call-to-action color
    Secondary,  ///< Outline / subtle secondary action
    Success,    ///< Positive / confirmation / success (green)
    Warning,    ///< Caution / alert (amber)
    Danger,     ///< Destructive / emergency / error (red)
    Info,       ///< Informational / accent (blue/cyan)
    Ghost,      ///< Transparent background with hover highlighting
    Muted       ///< Subdued / secondary styling (slate-400)
};

/// Visual emphasis style for buttons and action triggers (`actions/`).
enum class ButtonStyle : keel::u8 {
    Default = 0, ///< Standard neutral/semantic button following the active theme's `FillStyle` & `ChromeStyle`
    Solid,       ///< Saturated semantic emphasis fill with contrasting foreground ink
    Soft,        ///< Tonal tinted surface with matching semantic accent ink
    Outline,     ///< Transparent fill with crisp semantic border and tinted hover state
    Ghost        ///< Borderless transparent trigger revealing chrome on hover/active (toolbars, chrome icons)
};

/// Visual presentation style for text and selection input fields (`fields/`).
enum class FieldStyle : keel::u8 {
    Default = 0, ///< Theme-driven input well (outlined, bottom-accent, sunken 3D, or brutalist)
    Filled,      ///< Soft tinted surface fill with subtle hover/focus accent
    Borderless   ///< Minimal inline input well (no resting outline; subtle focus indicator)
};

/// Visual presentation style for tab strips (`TabBar` and `DockArea`).
enum class TabBarStyle : keel::u8 {
    Underline,  ///< Classic desktop/IDE style: transparent tab background with an accent bottom indicator line
    Pill,       ///< Segmented capsule style: active tab has a rounded background fill
    Card,       ///< Outlined card tabs docked to baseline (open bottom on active tab)
    Folder      ///< Browser/editor folder tabs with angled/tapered shoulders and top accent line
};

/// Universal relative placement for companion elements (e.g. icons or value readouts inside controls).
enum class Placement : keel::u8 {
    Leading,    ///< Placed before primary element (left / start)
    Trailing,   ///< Placed after primary element (right / end)
    Top,        ///< Placed above primary element
    Bottom,     ///< Placed below primary element
    Thumb       ///< Placed dynamically above the interactive thumb/handle (e.g. Slider)
};

/// Placement of an `Element`'s label and description relative to its control slot.
enum class ElementLayout : keel::u8 {
    Stacked,   ///< Label on top, control slot in middle, Description on bottom
    Top,       ///< Label and Description stacked above control slot
    Bottom,    ///< Label and Description stacked below control slot
    Leading,   ///< Label and Description leading (left of) control slot (`Label ... [Control]`)
    Trailing   ///< Label and Description trailing (right of) control slot (`[Control] Label`)
};

/// Returns true if `layout` arranges text and control horizontally side-by-side (`Leading` or `Trailing`).
[[nodiscard]] constexpr bool IsInlineElementLayout(ElementLayout layout) noexcept {
    return layout == ElementLayout::Leading || layout == ElementLayout::Trailing;
}

/// Semantic heading hierarchy level for `Heading` and document typography (`H1`–`H6`, independent of `UiSize`).
enum class HeadingLevel : keel::u8 {
    H1 = 0, ///< Primary page / document title (`UiTheme::GetHeading(HeadingLevel::H1)`)
    H2 = 1, ///< Major section heading (`UiTheme::GetHeading(HeadingLevel::H2)`)
    H3 = 2, ///< Subsection / card heading (`UiTheme::GetHeading(HeadingLevel::H3)`, default)
    H4 = 3, ///< Group / panel heading (`UiTheme::GetHeading(HeadingLevel::H4)`)
    H5 = 4, ///< Sub-group / minor heading (`UiTheme::GetHeading(HeadingLevel::H5)`)
    H6 = 5  ///< Caption / overline heading (`UiTheme::GetHeading(HeadingLevel::H6)`)
};

/// Built-in separator placement for Heading.
enum class HeadingSeparator : keel::u8 {
    None = 0,
    Bottom,   ///< Horizontal separator line underneath the heading
    Trailing  ///< Inline horizontal separator line flanking/trailing the label bar
};

/// Unified visual surface role shared across `surfaces/`, `overlays/`, `views/`, `Node`, and `IStylePainter`.
enum class SurfaceRole : keel::u8 {
    None = 0,       ///< Transparent layout container without surface chrome
    Flat,           ///< Standard card / panel backdrop (etched 3D groove in Classic3D, 1px hairline in Modern/Fluent)
    Sunken,         ///< Recessed well / input tray / list / table / tree container (sunken 3D in Classic3D)
    Raised,         ///< Elevated card / floating dialog / modal surface (shadow in Modern/Fluent, raised 3D in Classic3D, hard shadow in Brutalist)
    Popup,          ///< Floating dropdown / context menu / toast / command palette overlay
    DockEdge,       ///< Application shell dock panel (1-sided seam divider in Docked mode, full frame in Floating mode)
    Window          ///< Top-level CSD window / modal window outer frame (4dp raised 3D WS_THICKFRAME in Classic3D)
};

/// Edge orientation of a `SurfaceRole::DockEdge` seam (for Sidebar, Toolbar, MenuBar, BottomPanel, StatusBar).
enum class DockSeam : keel::u8 {
    None = 0,
    Left,
    Right,
    Top,
    Bottom
};

/// Elevation levels for theme-controlled drop shadows.
enum class Elevation : keel::u8 {
    None = 0, ///< Flat (no shadow)
    Sm   = 1, ///< Subtle lift (tooltips, readouts, inline callouts)
    Md   = 2, ///< Cards, dropdown selects, popovers
    Lg   = 3  ///< Context menus, date pickers, command palettes, toasts
};

/// Theme-resolved drop shadow parameters passed to `ICanvas::DrawShadow`.
struct ShadowStyle {
    keel::f32 blur{0.0f};
    Vec2 offset{0.0f, 0.0f};
    Color color{0, 0, 0, 0};

    [[nodiscard]] constexpr bool IsVisible() const noexcept {
        return color.a > 0u && (blur > 0.0f || offset.x != 0.0f || offset.y != 0.0f);
    }

    [[nodiscard]] constexpr ShadowStyle Scaled(keel::f32 geomScale) const noexcept {
        return ShadowStyle{blur * geomScale, {offset.x * geomScale, offset.y * geomScale}, color};
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const ShadowStyle& s) noexcept {
        h.add(s.blur, s.offset, s.color);
    }
};

/// Semantic theme token tag carried by `StateColor` presets so `UiTheme` can resolve Light/Dark palette variants.
enum class StateColorToken : keel::u8 {
    Custom = 0,
    Primary,
    Secondary,
    Success,
    Warning,
    Danger,
    Info,
    Ghost,
    Muted,
    TextPrimary,
    TextSecondary,
    TextMuted,
    Surface
};

/// Per-state color specification for frames, borders, backgrounds, controls, and text.
/// Pure C++20 aggregate supporting designated initializers (`{.normal = ..., .hover = ...}`)
/// as well as semantic preset constants (`StateColor::Danger()`, `StateColor::Warning()`, etc.).
struct StateColor {
    keel::Optional<Color> normal{keel::kNullOpt};   ///< Idle / resting / unchecked state color
    keel::Optional<Color> hover{keel::kNullOpt};    ///< Mouse-hovered state color
    keel::Optional<Color> active{keel::kNullOpt};   ///< Pressed / checked / focused / filled state color
    keel::Optional<Color> disabled{keel::kNullOpt}; ///< Disabled state color
    StateColorToken token{StateColorToken::Custom}; ///< Optional semantic theme token resolved via UiTheme
    keel::u8 surfaceTint{255};                       ///< Surface mix weight (255 = pure color, 0 = pure theme surface)
    keel::u8 alphaScale{255};                        ///< Post-resolve alpha multiplier (255 = 100% opacity, 0 = 0% opacity)
    keel::u16 gradientAngleDeg{135u};                ///< Clockwise CSS linear gradient angle in degrees [0..359]
    keel::u8 gradientFlags{0u};                      ///< Bit 0: enabled, Bit 1: radial, Bit 2: semantic auto, Bit 3: explicit stops in normal/hover(end)/active(mid)

    static constexpr keel::u8 kGradEnabled      = 1u << 0;
    static constexpr keel::u8 kGradRadial       = 1u << 1;
    static constexpr keel::u8 kGradSemanticAuto = 1u << 2;
    static constexpr keel::u8 kGradExplicitEnd  = 1u << 3;
    static constexpr keel::u8 kGradHasMid       = 1u << 4;

    [[nodiscard]] constexpr bool HasGradient() const noexcept {
        return (gradientFlags & kGradEnabled) != 0u;
    }

    [[nodiscard]] constexpr bool IsRadialGradient() const noexcept {
        return (gradientFlags & kGradRadial) != 0u;
    }

    [[nodiscard]] constexpr bool IsAutoGradient() const noexcept {
        return (gradientFlags & kGradSemanticAuto) != 0u;
    }

    [[nodiscard]] constexpr bool HasExplicitGradientStops() const noexcept {
        return (gradientFlags & kGradExplicitEnd) != 0u && normal.has_value() && hover.has_value();
    }

    [[nodiscard]] constexpr Color GradientStartColor() const noexcept {
        return normal.value_or(Color::Transparent());
    }

    [[nodiscard]] constexpr Color GradientEndColor() const noexcept {
        return hover.value_or(normal.value_or(Color::Transparent()));
    }

    [[nodiscard]] constexpr keel::Optional<Color> GradientMidColor() const noexcept {
        return ((gradientFlags & kGradHasMid) != 0u) ? active : keel::kNullOpt;
    }

    [[nodiscard]] constexpr bool HasAny() const noexcept {
        return token != StateColorToken::Custom
            || normal.has_value()
            || hover.has_value()
            || active.has_value()
            || disabled.has_value()
            || HasGradient();
    }

    /// Converts this semantic or custom `StateColor` into a palette-harmonized hue-shifted gradient.
    [[nodiscard]] constexpr StateColor AsGradient(keel::f32 angleDeg = 135.0f) const noexcept {
        StateColor copy = *this;
        keel::i32 deg = keel::round_i32(angleDeg) % 360;
        if (deg < 0) deg += 360;
        copy.gradientAngleDeg = keel::as<keel::u16>(deg);
        copy.gradientFlags = keel::as<keel::u8>(kGradEnabled | kGradSemanticAuto);
        return copy;
    }

    /// Constructs a 2-stop linear gradient `StateColor` usable on any button, toolbar, card, box, sidebar, or border.
    [[nodiscard]] static constexpr StateColor LinearGradient(
        Color start,
        Color end,
        keel::f32 angleDeg = 135.0f
    ) noexcept {
        keel::i32 deg = keel::round_i32(angleDeg) % 360;
        if (deg < 0) deg += 360;
        StateColor sc{};
        sc.normal = start;
        sc.hover = end;
        sc.gradientAngleDeg = keel::as<keel::u16>(deg);
        sc.gradientFlags = keel::as<keel::u8>(kGradEnabled | kGradExplicitEnd);
        return sc;
    }

    /// Constructs a 3-stop linear gradient `StateColor` usable on any button, toolbar, card, box, sidebar, or border.
    [[nodiscard]] static constexpr StateColor LinearGradient3(
        Color start,
        Color mid,
        Color end,
        keel::f32 angleDeg = 135.0f
    ) noexcept {
        keel::i32 deg = keel::round_i32(angleDeg) % 360;
        if (deg < 0) deg += 360;
        StateColor sc{};
        sc.normal = start;
        sc.hover = end;
        sc.active = mid;
        sc.gradientAngleDeg = keel::as<keel::u16>(deg);
        sc.gradientFlags = keel::as<keel::u8>(kGradEnabled | kGradExplicitEnd | kGradHasMid);
        return sc;
    }

    /// Constructs a 2-stop radial gradient `StateColor` centered in the widget bounds.
    [[nodiscard]] static constexpr StateColor RadialGradient(
        Color centerColor,
        Color edgeColor
    ) noexcept {
        StateColor sc{};
        sc.normal = centerColor;
        sc.hover = edgeColor;
        sc.gradientAngleDeg = 0u;
        sc.gradientFlags = keel::as<keel::u8>(kGradEnabled | kGradRadial | kGradExplicitEnd);
        return sc;
    }

    /// Mixes this semantic/custom color onto the theme's opaque `surface` palette token (`0.0f` = pure surface, `1.0f` = full accent).
    /// Produces an opaque tonal surface (callout/well backdrop) that adapts automatically to both Light and Dark themes.
    [[nodiscard]] constexpr StateColor Tinted(keel::f32 amount = 0.14f) const noexcept {
        StateColor copy = *this;
        const keel::f32 clamped = keel::clamp(amount, 0.0f, 1.0f);
        copy.surfaceTint = keel::as<keel::u8>(clamped * 255.0f + 0.5f);
        return copy;
    }

    /// Scales the resolved alpha channel across all interaction states (`0.0f` = transparent, `1.0f` = unchanged) while keeping theme reactivity.
    [[nodiscard]] constexpr StateColor WithAlphaF(keel::f32 factor) const noexcept {
        StateColor copy = *this;
        const keel::f32 clamped = keel::clamp(factor, 0.0f, 1.0f);
        copy.alphaScale = keel::as<keel::u8>(clamped * 255.0f + 0.5f);
        return copy;
    }

    /// Scales the resolved alpha channel using an 8-bit multiplier (`0..255`).
    [[nodiscard]] constexpr StateColor WithAlpha(keel::u8 alpha) const noexcept {
        StateColor copy = *this;
        copy.alphaScale = alpha;
        return copy;
    }

    [[nodiscard]] constexpr bool IsTinted() const noexcept {
        return surfaceTint < 255;
    }

    [[nodiscard]] constexpr keel::f32 GetTint() const noexcept {
        return keel::as<keel::f32>(surfaceTint) / 255.0f;
    }

    [[nodiscard]] constexpr bool HasAlphaScale() const noexcept {
        return alphaScale < 255;
    }

    [[nodiscard]] constexpr keel::f32 GetAlphaF() const noexcept {
        return keel::as<keel::f32>(alphaScale) / 255.0f;
    }

    [[nodiscard]] static constexpr Color BrightenColor(Color c) noexcept {
        return Color(
            keel::as<keel::u8>(keel::min(255, keel::as<keel::i32>(c.r) + (255 - keel::as<keel::i32>(c.r)) / 5)),
            keel::as<keel::u8>(keel::min(255, keel::as<keel::i32>(c.g) + (255 - keel::as<keel::i32>(c.g)) / 5)),
            keel::as<keel::u8>(keel::min(255, keel::as<keel::i32>(c.b) + (255 - keel::as<keel::i32>(c.b)) / 5)),
            c.a
        );
    }

    [[nodiscard]] static constexpr Color DarkenColor(Color c) noexcept {
        return Color(
            keel::as<keel::u8>((keel::as<keel::i32>(c.r) * 82) / 100),
            keel::as<keel::u8>((keel::as<keel::i32>(c.g) * 82) / 100),
            keel::as<keel::u8>((keel::as<keel::i32>(c.b) * 82) / 100),
            c.a
        );
    }

    /// Resolves the effective color for the given interaction state, falling back to `fallback*` colors when a state is nullopt.
    [[nodiscard]] constexpr Color Resolve(
        bool isHovered,
        bool isActive,
        bool isDisabled,
        Color fallbackNormal,
        Color fallbackHover,
        Color fallbackActive,
        Color fallbackDisabled
    ) const noexcept {
        auto applyScale = [this](Color c) constexpr noexcept -> Color {
            return (alphaScale < 255 && HasAny()) ? c.ScaleAlpha(alphaScale) : c;
        };
        if (HasExplicitGradientStops()) {
            const Color base = GradientMidColor().value_or(Color::Lerp(GradientStartColor(), GradientEndColor(), 0.5f));
            if (isDisabled) return applyScale(base.WithAlphaF(0.40f));
            if (isActive)   return applyScale(DarkenColor(base));
            if (isHovered)  return applyScale(BrightenColor(base));
            return applyScale(base);
        }
        if (isDisabled) {
            if (disabled.has_value()) return applyScale(*disabled);
            if (normal.has_value()) return applyScale(normal->WithAlphaF(0.40f));
            return fallbackDisabled;
        }
        if (isActive) {
            if (active.has_value()) return applyScale(*active);
            if (hover.has_value()) return applyScale(*hover);
            if (normal.has_value()) return applyScale(DarkenColor(*normal));
            return fallbackActive;
        }
        if (isHovered) {
            if (hover.has_value()) return applyScale(*hover);
            if (normal.has_value()) return applyScale(BrightenColor(*normal));
            return fallbackHover;
        }
        return normal.has_value() ? applyScale(*normal) : fallbackNormal;
    }

    [[nodiscard]] constexpr Color Resolve(
        bool isHovered,
        bool isActive,
        bool isDisabled,
        Color fallback
    ) const noexcept {
        return Resolve(
            isHovered,
            isActive,
            isDisabled,
            fallback,
            fallback,
            fallback,
            fallback.WithAlphaF(0.40f)
        );
    }

    // --- Semantic Preset Constants ---
    [[nodiscard]] static constexpr StateColor Default() noexcept {
        return {};
    }
    [[nodiscard]] static constexpr StateColor ResolveAccent(const StateColor& color, UiVariant variant) noexcept {
        return color.HasAny() ? color : FromVariant(variant);
    }
    [[nodiscard]] static constexpr StateColor FromColor(Color base) noexcept {
        return {
            .normal   = base,
            .hover    = BrightenColor(base),
            .active   = DarkenColor(base),
            .disabled = base.WithAlphaF(0.40f)
        };
    }
    [[nodiscard]] static constexpr StateColor Primary() noexcept {
        return {
            .normal   = Color::Hex(0x3B82F6FF), // Blue-500
            .hover    = Color::Hex(0x60A5FAFF), // Blue-400
            .active   = Color::Hex(0x2563EBFF), // Blue-600
            .disabled = Color::Hex(0x3B82F666),
            .token    = StateColorToken::Primary
        };
    }
    [[nodiscard]] static constexpr StateColor Secondary() noexcept {
        return {
            .normal   = Color::Hex(0x475569FF), // Slate-600
            .hover    = Color::Hex(0x64748BFF), // Slate-500
            .active   = Color::Hex(0x334155FF), // Slate-700
            .disabled = Color::Hex(0x47556966),
            .token    = StateColorToken::Secondary
        };
    }
    [[nodiscard]] static constexpr StateColor Success() noexcept {
        return {
            .normal   = Color::Hex(0x10B981FF), // Emerald-500
            .hover    = Color::Hex(0x34D399FF), // Emerald-400
            .active   = Color::Hex(0x059669FF), // Emerald-600
            .disabled = Color::Hex(0x10B98166),
            .token    = StateColorToken::Success
        };
    }
    [[nodiscard]] static constexpr StateColor Warning() noexcept {
        return {
            .normal   = Color::Hex(0xF59E0BFF), // Amber-500
            .hover    = Color::Hex(0xFBBF24FF), // Amber-400
            .active   = Color::Hex(0xD97706FF), // Amber-600
            .disabled = Color::Hex(0xF59E0B66),
            .token    = StateColorToken::Warning
        };
    }
    [[nodiscard]] static constexpr StateColor Danger() noexcept {
        return {
            .normal   = Color::Hex(0xEF4444FF), // Red-500
            .hover    = Color::Hex(0xF87171FF), // Red-400
            .active   = Color::Hex(0xDC2626FF), // Red-600
            .disabled = Color::Hex(0xEF444466),
            .token    = StateColorToken::Danger
        };
    }
    [[nodiscard]] static constexpr StateColor Info() noexcept {
        return {
            .normal   = Color::Hex(0x06B6D4FF), // Cyan-500
            .hover    = Color::Hex(0x22D3EEFF), // Cyan-400
            .active   = Color::Hex(0x0891B2FF), // Cyan-600
            .disabled = Color::Hex(0x06B6D466),
            .token    = StateColorToken::Info
        };
    }
    [[nodiscard]] static constexpr StateColor Ghost() noexcept {
        return {
            .normal   = Color::Hex(0x00000000),
            .hover    = Color::Hex(0x64748B38),
            .active   = Color::Hex(0x64748B58),
            .disabled = Color::Hex(0x00000000),
            .token    = StateColorToken::Ghost
        };
    }
    [[nodiscard]] static constexpr StateColor Muted() noexcept {
        return {
            .normal   = Color::Hex(0x64748BFF), // Slate-500
            .hover    = Color::Hex(0x94A3B8FF), // Slate-400
            .active   = Color::Hex(0x475569FF), // Slate-600
            .disabled = Color::Hex(0x64748B66),
            .token    = StateColorToken::Muted
        };
    }
    [[nodiscard]] static constexpr StateColor TextPrimary() noexcept {
        return {
            .normal   = Color::Hex(0xF8FAFCFF), // Slate-50
            .hover    = Color::Hex(0xFFFFFFFF),
            .active   = Color::Hex(0xE2E8F0FF),
            .disabled = Color::Hex(0xF8FAFC66),
            .token    = StateColorToken::TextPrimary
        };
    }
    [[nodiscard]] static constexpr StateColor TextSecondary() noexcept {
        return {
            .normal   = Color::Hex(0x94A3B8FF), // Slate-400
            .hover    = Color::Hex(0xCBD5E1FF), // Slate-300
            .active   = Color::Hex(0x64748BFF), // Slate-500
            .disabled = Color::Hex(0x94A3B866),
            .token    = StateColorToken::TextSecondary
        };
    }
    [[nodiscard]] static constexpr StateColor TextMuted() noexcept {
        return {
            .normal   = Color::Hex(0x64748BFF), // Slate-500
            .hover    = Color::Hex(0x94A3B8FF), // Slate-400
            .active   = Color::Hex(0x475569FF), // Slate-600
            .disabled = Color::Hex(0x64748B66),
            .token    = StateColorToken::TextMuted
        };
    }
    [[nodiscard]] static constexpr StateColor FromVariant(UiVariant v) noexcept {
        switch (v) {
            case UiVariant::Default:   return Default();
            case UiVariant::Primary:   return Primary();
            case UiVariant::Secondary: return Secondary();
            case UiVariant::Success:   return Success();
            case UiVariant::Warning:   return Warning();
            case UiVariant::Danger:    return Danger();
            case UiVariant::Info:      return Info();
            case UiVariant::Ghost:     return Ghost();
            case UiVariant::Muted:     return Muted();
        }
        return Default();
    }
    [[nodiscard]] static constexpr StateColor FromTextVariant(UiVariant v) noexcept {
        switch (v) {
            case UiVariant::Default:   return Default();
            case UiVariant::Primary:   return Primary();
            case UiVariant::Secondary:
            case UiVariant::Muted:     return TextSecondary();
            case UiVariant::Success:   return Success();
            case UiVariant::Warning:   return Warning();
            case UiVariant::Danger:    return Danger();
            case UiVariant::Info:      return Info();
            case UiVariant::Ghost:     return TextMuted();
        }
        return Default();
    }

    [[nodiscard]] constexpr bool IsNone() const noexcept {
        if (!HasAny() || token != StateColorToken::Custom) return false;
        if (normal.has_value() && normal->a > 0) return false;
        if (hover.has_value() && hover->a > 0) return false;
        if (active.has_value() && active->a > 0) return false;
        if (disabled.has_value() && disabled->a > 0) return false;
        return true;
    }

    [[nodiscard]] constexpr bool IsSurface() const noexcept {
        return token == StateColorToken::Surface;
    }

    /// Resolves whether a background fill is enabled for a widget whose default background state is `defaultEnabled`.
    /// - `StateColor::None()` (all specified states transparent) -> `false`
    /// - `StateColor::Default()` (`{}`) -> `defaultEnabled`
    /// - `StateColor::Surface()` or any custom/semantic color -> `true`
    [[nodiscard]] constexpr bool IsBackgroundEnabled(bool defaultEnabled = false) const noexcept {
        if (!HasAny()) {
            return defaultEnabled;
        }
        return !IsNone();
    }

    [[nodiscard]] static constexpr StateColor None() noexcept {
        return {
            .normal   = Color::Transparent(),
            .hover    = Color::Transparent(),
            .active   = Color::Transparent(),
            .disabled = Color::Transparent()
        };
    }

    [[nodiscard]] static constexpr StateColor Surface() noexcept {
        return {
            .normal   = Color::Hex(0x111722FF),
            .hover    = Color::Hex(0x1A2232FF),
            .active   = Color::Hex(0x232E42FF),
            .disabled = Color::Hex(0x11172266),
            .token    = StateColorToken::Surface
        };
    }

    [[nodiscard]] constexpr bool operator==(const StateColor& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const StateColor& sc) noexcept {
        h.add(
            sc.normal,
            sc.hover,
            sc.active,
            sc.disabled,
            sc.token,
            sc.surfaceTint,
            sc.alphaScale,
            sc.gradientAngleDeg,
            sc.gradientFlags
        );
    }
};

/// Unified border and corner radius specification for Elements, Headings, and Controls.
/// Pure C++20 aggregate supporting designated initializers (`{.width = 1.0f, .radius = 8.0f, .color = StateColor::Danger()}`)
/// as well as concise positional initialization (`{1.0f}`) and static factory presets.
struct Border {
    keel::f32 width{0.0f};                           ///< Stroke thickness in points (0.0f = none / theme default)
    keel::Optional<keel::f32> radius{keel::kNullOpt}; ///< Corner radius override in points (nullopt = theme radius)
    StateColor color{};                          ///< Per-state border stroke color (normal, hover, active, disabled)

    [[nodiscard]] constexpr bool HasStroke() const noexcept {
        return width > 0.0f;
    }

    [[nodiscard]] constexpr bool HasExplicitStroke() const noexcept {
        return color.HasAny() || width > 1.5f;
    }

    [[nodiscard]] constexpr bool HasAny() const noexcept {
        return width > 0.0f || radius.has_value() || color.HasAny();
    }

    [[nodiscard]] static constexpr Border None() noexcept {
        return {};
    }

    [[nodiscard]] static constexpr Border Solid(
        keel::f32 w = 1.0f,
        StateColor col = {},
        keel::Optional<keel::f32> r = keel::kNullOpt
    ) noexcept {
        return {w, r, col};
    }

    [[nodiscard]] static constexpr Border Rounded(keel::f32 r) noexcept {
        return {0.0f, r, {}};
    }

    [[nodiscard]] constexpr bool operator==(const Border& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const Border& b) noexcept {
        h.add(b.width, b.radius, b.color);
    }
};

/// Section divider specification for `Heading`.
/// Supports implicit construction from `HeadingSeparator` (`.separator = HeadingSeparator::Bottom`)
/// as well as custom stroke color and thickness (`.separator = {HeadingSeparator::Bottom, StateColor::Primary(), 1.5f}`).
struct HeadingDivider {
    HeadingSeparator placement{HeadingSeparator::None}; ///< Divider placement (None, Bottom, or Trailing)
    StateColor color{};                                 ///< Per-state divider stroke color (default = theme borderSubtle)
    keel::f32 width{1.0f};                                  ///< Divider stroke thickness in points (<= 0.0f = disabled)

    constexpr HeadingDivider() noexcept = default;
    constexpr HeadingDivider(
        HeadingSeparator inPlacement,
        StateColor inColor = {},
        keel::f32 inWidth = 1.0f
    ) noexcept
        : placement(inPlacement), color(inColor), width(inWidth) {}

    [[nodiscard]] constexpr bool IsEnabled() const noexcept {
        return placement != HeadingSeparator::None && width > 0.0f;
    }

    [[nodiscard]] static constexpr HeadingDivider None() noexcept {
        return {};
    }

    [[nodiscard]] static constexpr HeadingDivider Bottom(StateColor col = {}, keel::f32 w = 1.0f) noexcept {
        return {HeadingSeparator::Bottom, col, w};
    }

    [[nodiscard]] static constexpr HeadingDivider Trailing(StateColor col = {}, keel::f32 w = 1.0f) noexcept {
        return {HeadingSeparator::Trailing, col, w};
    }

    [[nodiscard]] constexpr bool operator==(const HeadingDivider& other) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(HeadingSeparator sep) const noexcept {
        return placement == sep;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const HeadingDivider& d) noexcept {
        h.add(d.placement, d.color, d.width);
    }
};

} // namespace guikit
