#pragma once

#include "guikit/core/i18n.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/chrome_tokens.hpp"
#include "guikit/style/palette.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace keel { class Arena; }

namespace guikit {

class Context;
class IStylePainter;
struct UiTheme;

/// Presentation and lifecycle policy for `Ctrl+F` (`guikit::FindBar` / `guikit::GoToBar`) across widgets.
enum class FindBarMode : keel::u8 {
    Auto          = 0u, ///< Inherit from active `Zone` (defaults to `Overlay`)
    Overlay       = 1u, ///< Floating `AnchoredOverlay` card on `Ctrl+F`, dismissed on `Esc` (IDE style)
    InlineBar     = 2u, ///< Full-width docked toolbar on `Ctrl+F`, dismissed on `Esc` without occluding content (Inspector style)
    PersistentBar = 3u  ///< Always-visible full-width docked search/filter toolbar (`Ctrl+F` focuses, `Esc` clears & blurs)
};

/// Spatial placement policy for `Ctrl+F` (`guikit::FindBar` / `guikit::GoToBar`) across widgets.
/// - For `InlineBar` / `PersistentBar`, any `Top*` value docks at the top and any `Bottom*` value docks at the bottom.
/// - For `Overlay`, all 8 placements (4 corners, top/bottom center, and top/bottom full-width floating bar) are supported.
enum class FindBarPosition : keel::u8 {
    Auto          = 0u, ///< Inherit from active `Zone` (defaults to `TopRight`)
    TopRight      = 1u, ///< `Overlay`: top-right corner      | `Bar`: docked at top
    TopLeft       = 2u, ///< `Overlay`: top-left corner       | `Bar`: docked at top
    TopCenter     = 3u, ///< `Overlay`: top-center pill       | `Bar`: docked at top
    TopStretch    = 4u, ///< `Overlay`: floating top bar      | `Bar`: docked at top
    BottomRight   = 5u, ///< `Overlay`: bottom-right corner   | `Bar`: docked at bottom
    BottomLeft    = 6u, ///< `Overlay`: bottom-left corner    | `Bar`: docked at bottom
    BottomCenter  = 7u, ///< `Overlay`: bottom-center pill    | `Bar`: docked at bottom
    BottomStretch = 8u, ///< `Overlay`: floating bottom bar   | `Bar`: docked at bottom

    Top           = TopRight,    ///< Docked at top (`Bar`) or top-right (`Overlay`)
    Bottom        = BottomRight  ///< Docked at bottom (`Bar`) or bottom-right (`Overlay`)
};

/// Resolved subtree environment inherited down UI nodes (`Context::GetZone()` / `Node::zone`).
struct Zone {
    UiTheme* theme{nullptr};                          ///< Active theme (context theme or arena copy)
    Locale* locale{nullptr};                          ///< Active locale (context locale or arena copy)
    keel::f32 scale{1.0f};                                ///< Accumulated geometric scale (relative to root)
    keel::f32 density{1.0f};                              ///< Accumulated spacing/gap/padding multiplier
    keel::Optional<bool> debugBounds{keel::kNullOpt}; ///< Debug bounding boxes (`kNullOpt` = the context setting)
    keel::Optional<bool> inspectMode{keel::kNullOpt}; ///< DevTools inspector (`kNullOpt` = the context setting)
    SlotHeight slotHeight{SlotHeight::Auto()};        ///< Default `Element` control-slot height policy (`Auto`/`Fit`/`Field`/`Dp`)
    FindBarMode findBarMode{FindBarMode::Overlay};    ///< Default `Ctrl+F` search bar mode for widgets in this subtree
    FindBarPosition findBarPosition{FindBarPosition::TopRight}; ///< Default `Ctrl+F` search bar placement in this subtree
};

[[nodiscard]] constexpr FindBarMode ResolveFindBarMode(FindBarMode localMode, const Zone& zone) noexcept {
    if (localMode != FindBarMode::Auto) {
        return localMode;
    }
    return (zone.findBarMode != FindBarMode::Auto) ? zone.findBarMode : FindBarMode::Overlay;
}

[[nodiscard]] constexpr FindBarMode ResolveFindBarMode(FindBarMode localMode, const Zone* zone) noexcept {
    if (localMode != FindBarMode::Auto) {
        return localMode;
    }
    return (zone != nullptr && zone->findBarMode != FindBarMode::Auto)
        ? zone->findBarMode
        : FindBarMode::Overlay;
}

[[nodiscard]] constexpr FindBarPosition ResolveFindBarPosition(FindBarPosition localPos, const Zone& zone) noexcept {
    if (localPos != FindBarPosition::Auto) {
        return localPos;
    }
    return (zone.findBarPosition != FindBarPosition::Auto) ? zone.findBarPosition : FindBarPosition::TopRight;
}

[[nodiscard]] constexpr FindBarPosition ResolveFindBarPosition(FindBarPosition localPos, const Zone* zone) noexcept {
    if (localPos != FindBarPosition::Auto) {
        return localPos;
    }
    return (zone != nullptr && zone->findBarPosition != FindBarPosition::Auto)
        ? zone->findBarPosition
        : FindBarPosition::TopRight;
}

[[nodiscard]] constexpr bool IsFindBarBottom(FindBarPosition resolvedPos) noexcept {
    return resolvedPos == FindBarPosition::BottomRight ||
           resolvedPos == FindBarPosition::BottomLeft ||
           resolvedPos == FindBarPosition::BottomCenter ||
           resolvedPos == FindBarPosition::BottomStretch;
}

[[nodiscard]] constexpr bool IsFindBarStretchOverlay(FindBarPosition resolvedPos) noexcept {
    return resolvedPos == FindBarPosition::TopStretch ||
           resolvedPos == FindBarPosition::BottomStretch;
}

/// Default fallback zone used when constructing standalone nodes outside a `Context`.
inline constexpr Zone kDefaultZone{};

/// Subtree environment options passed to `ui.Zone({...})`.
/// Anything left unset inherits from the enclosing zone; `scale` and `density` compose multiplicatively.
struct ZoneOptions {
    keel::Optional<const UiTheme&> theme{keel::kNullOpt}; ///< Replaces inherited theme (copied into the frame arena)
    keel::Optional<const Locale&> locale{keel::kNullOpt}; ///< Replaces inherited locale, formats & catalog (copied into the frame arena)
    keel::Optional<const UiStrings&> strings{keel::kNullOpt}; ///< Lightweight subtree `UiStrings` override
    keel::Optional<BuiltinLocale> builtinLocale{keel::kNullOpt}; ///< Lightweight subtree built-in locale override (`English`, `Russian`, `German`, `French`)
    keel::Optional<NumberFormat> numberFormat{keel::kNullOpt}; ///< Lightweight subtree numeric format override (`.` vs `,`, thousands grouping)
    keel::Optional<DateTimeFormat> dateTimeFormat{keel::kNullOpt}; ///< Lightweight subtree calendar/clock format override (`DMY`/`YMD`/`MDY`, separator, 24h/12h)
    keel::Optional<const I18nCatalog&> catalog{keel::kNullOpt};    ///< Optional subtree translation catalog override
    keel::Optional<ThemePreset> preset{keel::kNullOpt};   ///< Lightweight subtree preset override (Nord, Dracula, Industrial, ...)
    keel::Optional<ThemeMode> mode{keel::kNullOpt};       ///< Lightweight subtree Dark/Light flip
    keel::Optional<ChromeStyle> chrome{keel::kNullOpt};    ///< Lightweight subtree structural chrome override (`Modern`, `Fluent`, `Classic3D`, `Brutalist`, `Glass`, `Luminous`, `Terminal`)
    keel::Optional<FillStyle> fillStyle{keel::kNullOpt};   ///< Lightweight subtree semantic fill override (`Solid`, `Soft`, `Outline`, `Gradient`)
    keel::Optional<UiTypeface> typeface{keel::kNullOpt};   ///< Lightweight subtree primary UI typeface override (`Proportional`, `Monospace`)
    keel::Optional<const IStylePainter&> stylePainter{keel::kNullOpt}; ///< Optional subtree custom look-and-feel `IStylePainter` override
    keel::Optional<Color> accent{keel::kNullOpt};         ///< Lightweight subtree brand accent override
    keel::Optional<keel::f32> radiusScale{keel::kNullOpt};///< Lightweight subtree corner radius multiplier
    keel::Optional<keel::f32> shadowIntensity{keel::kNullOpt}; ///< Lightweight subtree elevation shadow strength (0.0 = flat)
    keel::Optional<keel::f32> scale{keel::kNullOpt};          ///< Geometric subtree multiplier (layout, text, strokes, input)
    keel::Optional<keel::f32> density{keel::kNullOpt};        ///< Spacing/gap/padding multiplier for container layouts
    keel::Optional<bool> debugBounds{keel::kNullOpt};     ///< Shows (or hides) debug bounding boxes inside the subtree
    keel::Optional<bool> inspectMode{keel::kNullOpt};     ///< Enables (or disables) the DevTools inspector inside the subtree
    keel::Optional<SlotHeight> slotHeight{keel::kNullOpt};///< Default `Element` control-slot height floor for form fields in the subtree
    keel::Optional<FindBarMode> findBarMode{keel::kNullOpt}; ///< Default `Ctrl+F` search/filter bar mode for widgets in the subtree
    keel::Optional<FindBarPosition> findBarPosition{keel::kNullOpt}; ///< Default `Ctrl+F` search/filter bar placement for widgets in the subtree

    [[nodiscard]] constexpr bool HasThemeOverride() const noexcept {
        return theme.has_value()
            || preset.has_value()
            || mode.has_value()
            || chrome.has_value()
            || fillStyle.has_value()
            || typeface.has_value()
            || stylePainter.has_value()
            || accent.has_value()
            || radiusScale.has_value()
            || shadowIntensity.has_value();
    }

    [[nodiscard]] constexpr bool HasLocaleOverride() const noexcept {
        return locale.has_value()
            || strings.has_value()
            || builtinLocale.has_value()
            || numberFormat.has_value()
            || dateTimeFormat.has_value()
            || catalog.has_value();
    }

    [[nodiscard]] constexpr bool IsEmpty() const noexcept {
        return !HasThemeOverride()
            && !HasLocaleOverride()
            && !scale.has_value()
            && !density.has_value()
            && !debugBounds.has_value()
            && !inspectMode.has_value()
            && !slotHeight.has_value()
            && !findBarMode.has_value()
            && !findBarPosition.has_value();
    }
};

/// Transparent RAII scope guard returned by `ui.Zone(...)` that applies environment overrides
/// (`theme`, `locale`, `scale`, `density`, `slotHeight`, `debugBounds`, `inspectMode`) to widgets and containers in its lexical block
/// without creating a layout node.
class [[nodiscard]] ZoneScope {
public:
    ZoneScope() noexcept = default;
    explicit ZoneScope(Context* ctx) noexcept : m_ctx(ctx) {}
    ~ZoneScope() noexcept;

    ZoneScope(const ZoneScope&) = delete;
    ZoneScope& operator=(const ZoneScope&) = delete;

    ZoneScope(ZoneScope&& other) noexcept : m_ctx(other.m_ctx) {
        other.m_ctx = nullptr;
    }

    ZoneScope& operator=(ZoneScope&& other) noexcept {
        if (this != &other) {
            PopIfNeeded();
            m_ctx = other.m_ctx;
            other.m_ctx = nullptr;
        }
        return *this;
    }

    explicit operator bool() const noexcept { return m_ctx != nullptr; }

private:
    void PopIfNeeded() noexcept;
    Context* m_ctx{nullptr};
};

/// Resolves child zone state from `parent` + `opts` into `arena` (returns `parent` unchanged when `opts.IsEmpty()`).
[[nodiscard]] const Zone* ResolveZone(
    const Zone* parent,
    const ZoneOptions& opts,
    keel::Arena& arena
);

} // namespace guikit
