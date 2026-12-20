#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/function.h"

namespace guikit {

class ICanvas;

/// Configuration options for the unified `EmptyState` display primitive.
struct EmptyStateOptions {
    UiText title{};
    UiText description{};
    Icon icon{};
    UiText actionLabel{};
    keel::FunctionRef<void()> onAction{};
    UiVariant actionVariant{UiVariant::Primary};
    UiSize size{UiSize::Sm};
    Padding padding{Padding::All(16.0f)};
    AxisSize width{SizeMode::Stretch};
    AxisSize height{SizeMode::Stretch};
};

namespace detail {

class EmptyState {
public:
    /// Immediate-mode passive centered empty-state layout container.
    static Response Run(
        Context& ctx,
        const EmptyStateOptions& opts,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Canvas paint mode for virtualized views (`Table`, `DataGrid`).
    static void Paint(
        ICanvas& canvas,
        Rect bounds,
        const UiTheme& theme,
        const UiText& text,
        bool disabled = false
    );
};

} // namespace detail

/// Renders a centered, word-wrapped empty-state placeholder with optional icon, description, and action button.
inline Response EmptyState(
    Context& ui,
    const EmptyStateOptions& opts,
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::EmptyState::Run(ui, opts, loc);
}

/// Convenience overload rendering a centered, word-wrapped empty-state message with optional overrides.
inline Response EmptyState(
    Context& ui,
    UiText title,
    EmptyStateOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.title = keel::move(title);
    return EmptyState(ui, opts, loc);
}

/// Convenience helper for painting an empty-state message directly onto an `ICanvas`.
inline void PaintEmptyState(
    ICanvas& canvas,
    Rect bounds,
    const UiTheme& theme,
    const UiText& text,
    bool disabled = false
) {
    detail::EmptyState::Paint(canvas, bounds, theme, text, disabled);
}

} // namespace guikit
