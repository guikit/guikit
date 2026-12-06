#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"

namespace guikit {

class Context;
class ICanvas;

/// Compact 3-byte configuration options for Text widget based purely on design tokens.
struct TextOptions {
    TextRole role{TextRole::BodyMedium};
    UiVariant variant{UiVariant::Default};
    Alignment align{Alignment::Start};
};
static_assert(sizeof(TextOptions) == 3, "TextOptions must remain exactly 3 bytes");

/// Autonomous Text widget logic (execution, measuring, and rendering).
namespace detail {

class Text {
public:
    /// Primary immediate mode entry point for Text widget.
    static Response Run(
        Context& ctx,
        UiText label,
        const TextOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Measures intrinsic dimensions based on text content and typography metrics.
    static Vec2 Measure(
        const UiText& label,
        const TextOptions& opts,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        const UiText& label,
        const TextOptions& opts,
        ICanvas* canvas = nullptr,
        keel::f32 availableWidth = 0.0f
    );

    /// Renders text into allocated bounds with alignment, wrapping/truncation, and semantic color.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        const UiText& label,
        const TextOptions& opts,
        bool hovered,
        bool disabled,
        const UiTheme& theme
    );
};

} // namespace detail

inline Response Text(
    Context& ui,
    UiText label,
    TextOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Text::Run(ui, label, opts, loc);
}

} // namespace guikit
