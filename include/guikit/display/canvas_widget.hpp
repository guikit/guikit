#pragma once

#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/core/control.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/input_types.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

/// Configuration options for a custom immediate-mode leaf `CanvasWidget`.
struct CanvasWidgetOptions {
    Vec2 intrinsicSize{120.0f, 80.0f};              ///< Natural fallback content dimensions in logical `dp` when `Fit` is used
    bool focusable{false};                          ///< Register in Tab focus ring and track keyboard focus
    bool clip{true};                                ///< Push `bounds` clip rect on `ICanvas` before invoking the draw callback
    keel::Optional<CursorType> cursor{keel::kNullOpt}; ///< Optional mouse cursor shape applied while hovered
    keel::u64 contentHash{0};                       ///< Caller-provided visual state hash mixed into damage tracking
    bool alwaysDirty{false};                        ///< Force repaint on every frame (for continuous animations)
    UiText tooltip{};                               ///< Optional floating tooltip text on hover
    bool disabled{false};                           ///< Suppress interaction and dim state
    UiSize size{UiSize::Md};                        ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    AxisSize width{};                               ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or explicit `dp`)
    AxisSize height{};                              ///< Vertical sizing policy (`Auto` -> `Fit` via `intrinsicSize.y`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};
};

namespace detail {

class CanvasWidget {
public:
    using DrawThunk = void (*)(const void* fnObj, ICanvas& canvas, Rect bounds, const Response& state, const UiTheme& theme);

    static Response Run(
        Context& ctx,
        const CanvasWidgetOptions& opts,
        DrawThunk thunk,
        const void* fnObj,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
};

} // namespace detail

/// Renders a custom 2D leaf widget directly onto `ICanvas` with full layout, hit-testing, focus, cursor, and dirty-rect integration.
/// Callback signature: `void(ICanvas& canvas, Rect bounds, const Response& state, const UiTheme& theme)`.
template <typename DrawFn>
    requires requires(const keel::Decay<DrawFn>& fn, ICanvas& c, Rect r, const Response& st, const UiTheme& th) {
        fn(c, r, st, th);
    }
inline Response CanvasWidget(
    Context& ui,
    const CanvasWidgetOptions& opts,
    DrawFn&& drawFn,
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    using Fn = keel::Decay<DrawFn>;
    static_assert(
        keel::IsTriviallyDestructible<Fn>,
        "CanvasWidget draw callback must be trivially destructible (capture by reference or POD values) for arena allocation."
    );
    WidgetExecGuard guard(ui);
    const Fn* fnPtr = ui.AllocPayload<Fn>(keel::forward<DrawFn>(drawFn));
    const auto thunk = [](const void* obj, ICanvas& canvas, Rect bounds, const Response& state, const UiTheme& theme) {
        (*static_cast<const Fn*>(obj))(canvas, bounds, state, theme);
    };
    return detail::CanvasWidget::Run(ui, opts, thunk, fnPtr, loc);
}

/// Shorthand `CanvasWidget(ui, drawFn)` using default `CanvasWidgetOptions{}`.
template <typename DrawFn>
    requires requires(const keel::Decay<DrawFn>& fn, ICanvas& c, Rect r, const Response& st, const UiTheme& th) {
        fn(c, r, st, th);
    }
inline Response CanvasWidget(
    Context& ui,
    DrawFn&& drawFn,
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return CanvasWidget(ui, CanvasWidgetOptions{}, keel::forward<DrawFn>(drawFn), loc);
}

/// Shorthand `CanvasWidget(ui, Vec2{width, height}, drawFn, opts)` with explicit logical `dp` dimensions.
template <typename DrawFn>
    requires requires(const keel::Decay<DrawFn>& fn, ICanvas& c, Rect r, const Response& st, const UiTheme& th) {
        fn(c, r, st, th);
    }
inline Response CanvasWidget(
    Context& ui,
    Vec2 size,
    DrawFn&& drawFn,
    CanvasWidgetOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.width = size.x;
    opts.height = size.y;
    opts.intrinsicSize = size;
    return CanvasWidget(ui, opts, keel::forward<DrawFn>(drawFn), loc);
}

/// Attaches a custom background/underlay paint callback onto the currently open container (`Box`, `Card`, `ScrollArea`, etc.),
/// executed after the container's surface fill and before child elements.
/// Callback signature: `void(ICanvas& canvas, Rect bounds, const UiTheme& theme)`.
template <typename DrawFn>
    requires requires(const keel::Decay<DrawFn>& fn, ICanvas& c, Rect r, const UiTheme& th) {
        fn(c, r, th);
    }
inline void CanvasUnderlay(
    Context& ui,
    DrawFn&& drawFn,
    keel::u64 contentHash = 0
) {
    using Fn = keel::Decay<DrawFn>;
    static_assert(
        keel::IsTriviallyDestructible<Fn>,
        "CanvasUnderlay callback must be trivially destructible for arena allocation."
    );
    detail::Node* container = ui.GetCurrentContainer();
    if (!container) return;
    const Fn* fnPtr = ui.AllocPayload<Fn>(keel::forward<DrawFn>(drawFn));
    const auto thunk = [](const void* obj, ICanvas& canvas, Rect bounds, const UiTheme& theme) {
        (*static_cast<const Fn*>(obj))(canvas, bounds, theme);
    };
    ui.AttachContainerUnderlay(container, thunk, fnPtr, contentHash);
}

/// Attaches a custom foreground/overlay paint callback onto the currently open container (`Box`, `Card`, `ScrollArea`, etc.),
/// executed after children and after the container's border frame.
/// Callback signature: `void(ICanvas& canvas, Rect bounds, const UiTheme& theme)`.
template <typename DrawFn>
    requires requires(const keel::Decay<DrawFn>& fn, ICanvas& c, Rect r, const UiTheme& th) {
        fn(c, r, th);
    }
inline void CanvasOverlay(
    Context& ui,
    DrawFn&& drawFn,
    keel::u64 contentHash = 0
) {
    using Fn = keel::Decay<DrawFn>;
    static_assert(
        keel::IsTriviallyDestructible<Fn>,
        "CanvasOverlay callback must be trivially destructible for arena allocation."
    );
    detail::Node* container = ui.GetCurrentContainer();
    if (!container) return;
    const Fn* fnPtr = ui.AllocPayload<Fn>(keel::forward<DrawFn>(drawFn));
    const auto thunk = [](const void* obj, ICanvas& canvas, Rect bounds, const UiTheme& theme) {
        (*static_cast<const Fn*>(obj))(canvas, bounds, theme);
    };
    ui.AttachContainerOverlay(container, thunk, fnPtr, contentHash);
}

} // namespace guikit
