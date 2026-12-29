#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

class Context;
class ICanvas;

/// Clean configuration options for a Button widget.
struct ButtonOptions {
    UiText text{};                                  ///< Text inside the button capsule
    UiText badge{};                                 ///< Optional pill badge inside the button capsule
    Icon icon{};                                    ///< Icon inside the button capsule
    Placement iconPlacement{Placement::Leading};
    Alignment align{Alignment::Center};                     ///< Content horizontal alignment inside button capsule (Start, Center, End)
    bool active{false};
    bool loading{false};                            ///< Renders an animated vector spinner and suppresses click activation
    bool square{false};                             ///< Force square (defaultHeight x defaultHeight) button geometry
    bool focusable{true};                           ///< Allow keyboard Tab focus and focus-on-click (set false for auxiliary toolbar buttons)
    keel::Optional<Color> iconColor{keel::kNullOpt}; ///< Optional custom icon tint override
    Icon trailingIcon{};                            ///< Optional trailing icon (e.g. ChevronDown in MenuButton or arrow indicator)
    UiText tooltip{};                               ///< Optional floating tooltip text on hover
    bool disabled{false};
    UiSize size{UiSize::Md};                        ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    AxisSize width{};                               ///< Horizontal sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    AxisSize height{};                              ///< Vertical sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt}; ///< Optional minimum width in logical dp
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt}; ///< Optional maximum width in logical dp
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};///< Optional minimum height in logical dp
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};///< Optional maximum height in logical dp
    ButtonStyle style{ButtonStyle::Default};        ///< Visual emphasis style (`Default`, `Solid`, `Soft`, `Outline`, `Ghost`)
    UiVariant variant{UiVariant::Default};          ///< Semantic tone (`Default`, `Primary`, `Success`, `Warning`, `Danger`, `Info`)
    StateColor background{};                        ///< Optional low-level background fill override (`{}` = theme default, `StateColor::None()` = transparent)
    Border border{};                                ///< Optional low-level border width, color, and radius override
    UiText compactText{};                           ///< Optional shorter label used by Toolbar AutoCompact before icon collapse
    Icon compactIcon{};                             ///< Optional icon used when a text-only button collapses to icon-only in Toolbar AutoCompact
    bool collapsible{true};                         ///< Allow Toolbar AutoCompact to shorten/collapse this button when space is tight
};

/// Autonomous Button widget logic (execution, measuring, and rendering).
namespace detail {

/// Theme-resolved color tokens for button chrome (shared by `Button`, `SplitButton`, and `Toolbar::SplitButton`).
struct ButtonResolvedColors {
    Color restBg{Color::Transparent()};
    Color hoverBg{Color::Transparent()};
    Color activeBg{Color::Transparent()};
    Color bg{Color::Transparent()};
    Color textCol{Color::Transparent()};
    Color borderCol{Color::Transparent()};
    keel::f32 borderW{0.0f};
    bool isGhost{false};
};

class Button {
public:
    /// Resolves semantic button chrome colors across all 5 `ButtonStyle` variants, overrides, focus, and disabled state.
    [[nodiscard]] static ButtonResolvedColors ResolveColors(
        const ButtonOptions& opts,
        const UiTheme& theme,
        bool hovered,
        bool pressed,
        bool disabled,
        bool focused = false
    ) noexcept;

    /// Primary immediate mode entry point for Button widget.
    static Response Run(
        Context& ctx,
        const ButtonOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Returns true if `node` is a `NodeType::Button` rendered with transparent ghost styling.
    [[nodiscard]] static bool IsGhostNode(const Node* node) noexcept;

    /// Measures intrinsic dimensions based on content (icon + label + padding for current UiSize).
    static Vec2 Measure(const ButtonOptions& opts, UiSize size, ICanvas* canvas, const UiTheme& theme, keel::f32 availableWidth = 0.0f);
    static Vec2 Measure(const ButtonOptions& opts, UiSize size, ICanvas* canvas = nullptr, keel::f32 availableWidth = 0.0f);

    /// Renders the button into its allocated bounds according to interaction and disabled state.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        const ButtonOptions& opts,
        UiSize size,
        bool hovered,
        bool pressed,
        bool disabled,
        const UiTheme& theme,
        bool focused = false,
        keel::f32 loadingPhase = 0.0f
    );
};

} // namespace detail

inline Response Button(
    Context& ui,
    ButtonOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Button::Run(ui, opts, loc);
}

/// Ergonomic shorthand: `guikit::Button(ui, "Save", {.variant = UiVariant::Primary})`.
template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, ButtonOptions>)
inline Response Button(
    Context& ui,
    TextT&& text,
    ButtonOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    opts.text = UiText(keel::forward<TextT>(text));
    return detail::Button::Run(ui, opts, loc);
}

} // namespace guikit
