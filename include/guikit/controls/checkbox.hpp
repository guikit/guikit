#pragma once

#include "guikit/context.hpp"
#include "guikit/core/control.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

class Context;
class ICanvas;

/// Clean configuration options for Checkbox widget.
struct CheckboxOptions {
    bool indeterminate{false}; ///< Tri-state / partial check (horizontal dash)
    UiText tooltip{};          ///< Optional floating tooltip text on hover
    bool disabled{false};      ///< Interaction suppression
    UiSize size{UiSize::Md};   ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    UiVariant variant{UiVariant::Default}; ///< Semantic accent variant (`Default` = theme accent, `Primary`, `Success`, `Warning`, `Danger`, `Info`)
    StateColor color{};        ///< Per-state semantic accent color override
};
static_assert(sizeof(CheckboxOptions) <= 384, "CheckboxOptions must stay compact");

/// Autonomous Checkbox widget logic (execution, measuring, and rendering).
namespace detail {

class Checkbox {
public:
    /// Primary immediate mode entry point for Checkbox widget with state pointer and options.
    static Response Run(
        Context& ctx,
        bool* value,
        bool checkedState,
        const CheckboxOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Inline labeled Checkbox (`[x] Label` with clickable label text via `ElementLayout::Trailing`).
    static Response RunLabeled(
        Context& ctx,
        UiText label,
        bool* value,
        bool checkedState,
        const CheckboxOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Measures intrinsic dimensions based on box size, gap, and label text.
    static Vec2 Measure(
        const CheckboxOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        const CheckboxOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr,
        keel::f32 availableWidth = 0.0f
    );

    /// Renders the checkbox square, checkmark/dash, and optional label text.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        bool checked,
        const CheckboxOptions& opts,
        UiSize size,
        bool hovered,
        bool pressed,
        bool disabled,
        const UiTheme& theme,
        bool focused = false
    );
};

} // namespace detail

inline Response Checkbox(
    Context& ui,
    bool& value,
    CheckboxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Checkbox::Run(ui, &value, value, opts, loc);
}

inline Response Checkbox(
    Context& ui,
    const bool& checked,
    CheckboxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Checkbox::Run(ui, nullptr, checked, opts, loc);
}

inline Response Checkbox(
    Context& ui,
    UiText label,
    bool& value,
    CheckboxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Checkbox::RunLabeled(ui, keel::move(label), &value, value, opts, loc);
}

inline Response Checkbox(
    Context& ui,
    UiText label,
    const bool& checked,
    CheckboxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Checkbox::RunLabeled(ui, keel::move(label), nullptr, checked, opts, loc);
}

Response Checkbox(Context& ui, const bool*, CheckboxOptions = {}, keel::SourceLocation = keel::SourceLocation::current()) = delete;
Response Checkbox(Context& ui, UiText, const bool*, CheckboxOptions = {}, keel::SourceLocation = keel::SourceLocation::current()) = delete;

} // namespace guikit
