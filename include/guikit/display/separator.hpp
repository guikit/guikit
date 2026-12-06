#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"

namespace guikit {

class Context;
class ICanvas;

/// Configuration options for a horizontal or vertical `Separator` divider line.
struct SeparatorOptions {
    keel::Optional<Orientation> orientation{keel::kNullOpt}; ///< Explicit line orientation (`Horizontal` or `Vertical`; `kNullOpt` = auto perpendicular to container flow)
    keel::f32 extentRatio{0.0f};                             ///< Fractional span along line [0.05..1.0] (0.0 = default full/bar extent)
    keel::f32 thickness{1.0f};                               ///< Stroke thickness in logical dp
    StateColor color{};                                      ///< Optional semantic or custom stroke color override
};

/// Autonomous immediate-mode Separator layout primitive and line renderer.
namespace detail {

class Separator {
public:
    /// Creates a Separator layout node configured via `SeparatorOptions`.
    static void Run(
        Context& ctx,
        const SeparatorOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Creates a Separator layout node that adapts to the current container orientation
    /// (horizontal line in vertical containers, vertical line in horizontal containers),
    /// or uses `lineOrientationOverride` (`Orientation::Horizontal` = horizontal rule,
    /// `Orientation::Vertical` = vertical rule) when explicitly specified.
    static void Run(
        Context& ctx,
        keel::f32 extentRatio,
        Color colorOverride = Color::Transparent(),
        keel::SourceLocation loc = keel::SourceLocation::current(),
        keel::Optional<Orientation> lineOrientationOverride = keel::kNullOpt,
        keel::f32 thickness = 1.0f
    );

    /// Renders a crisp, half-pixel-aligned separator line between `p0` and `p1`.
    static void RenderLine(
        ICanvas& canvas,
        Vec2 p0,
        Vec2 p1,
        Color color,
        keel::f32 thickness = 1.0f
    ) noexcept;

    /// Renders a centered separator line inside `bounds` for the given `orientation`.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        Color color,
        const UiTheme& theme,
        Orientation orientation = Orientation::Horizontal,
        keel::f32 insetRatio = 0.20f,
        keel::f32 thickness = 1.0f
    ) noexcept;
};

} // namespace detail

inline void Separator(
    Context& ui,
    const SeparatorOptions& opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    detail::Separator::Run(ui, opts, loc);
}

} // namespace guikit
