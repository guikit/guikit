#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

struct UiTheme;
class Context;

/// Visual surface style of a StatusBar container.
enum class StatusBarStyle : keel::u8 {
    Surface,    ///< Standard subtle system status strip (surface) with a 1px top border
    Header,     ///< Distinct elevated strip (surfaceElevated) with a 1px top border
    Accent      ///< High-contrast primary accent strip (VS Code style)
};

/// Horizontal overflow policy for a StatusBar when segments exceed available width.
enum class StatusBarOverflow : keel::u8 {
    Auto = 0,   ///< Compact icon+text actions to icon-only, then hide lower-priority segments & orphan separators
    Clip        ///< Keep all segments at intrinsic width and clip cleanly to the bar viewport
};

/// Options for configuring a StatusBar container.
struct StatusBarOptions {
    StatusBarStyle style{StatusBarStyle::Surface};
    StatusBarOverflow overflow{StatusBarOverflow::Auto};       ///< Responsive overflow policy when width is constrained
    AxisSize height{};                                         ///< Vertical sizing policy (`Auto` = compact height from theme ~26dp in Md, `Fit`, or fixed `dp`)
    keel::Optional<keel::f32> gap{keel::kNullOpt};             ///< Horizontal gap between status items (nullopt = auto compact gap)
    keel::Optional<Padding> padding{keel::kNullOpt};       ///< Internal bar padding (nullopt = auto compact padding)
    StateColor background{};
    Border border{.width = 1.0f};
    keel::Optional<bool> showResizeGrip{keel::kNullOpt};       ///< Optional bottom-right sizing grip (nullopt = auto in Bevel3D on root resizable windows)
    UiSize size{UiSize::Md};
    bool disabled{false};
};

/// Configuration for a static or interactive segment inside a StatusBar.
struct StatusItemOptions {
    UiText text{};                                      ///< Segment text label (supports .Variants() width reservation)
    Icon icon{};                                        ///< Optional leading vector icon
    Color dotColor{Color::Transparent()};               ///< Optional leading status LED dot color
    StateColor color{};                                 ///< Optional text/icon color override (Default = Secondary)
    UiText badge{};                                     ///< Optional trailing pill badge text
    UiText tooltip{};                                   ///< Optional hover tooltip
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};        ///< Optional minimum segment width in unscaled points
    keel::i8 priority{0};                               ///< Responsive visibility priority (<0 = auxiliary/low, 0 = normal, >0 = pinned/high; higher stays visible longer)
    bool active{false};                                 ///< Highlight state for toggleable status actions
    bool disabled{false};
};

/// Scoped RAII guard for a StatusBar container.
class [[nodiscard]] StatusBarScope : public ContainerScope {
public:
    Response response{};

    StatusBarScope() noexcept : ContainerScope(nullptr, nullptr) {}
    StatusBarScope(Context* ctx, detail::Node* node, Response res, const StatusBarOptions& opts) noexcept
        : ContainerScope(ctx, node), response(res), m_opts(opts) {}

    StatusBarScope(StatusBarScope&&) noexcept = default;
    StatusBarScope& operator=(StatusBarScope&&) noexcept = default;

    /// Renders a passive non-interactive status segment (optional LED dot, icon, text, badge, and tooltip).
    void Segment(
        const StatusItemOptions& opts,
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Renders an interactive clickable status command segment with hover/press feedback.
    Response Action(
        const StatusItemOptions& opts,
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Renders a stateful boolean toggle status segment bound to `active`.
    Response Toggle(
        bool& active,
        StatusItemOptions opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Renders a mutually exclusive status option bound to `selectedValue`.
    template <typename T>
    Response Option(
        T& selectedValue,
        keel::TypeIdentity<T> itemValue,
        StatusItemOptions opts = {},
        keel::CallSite loc = keel::CallSite::current()
    ) {
        opts.active = static_cast<bool>(selectedValue == itemValue);
        Response res = Action(opts, loc);
        if (res.clicked && !(selectedValue == itemValue)) {
            selectedValue = itemValue;
            res.changed = true;
            InvalidateContext();
        }
        return res;
    }

    /// Renders a vertical divider line between status segments.
    void Separator(
        keel::f32 ratio = 0.55f,
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Inserts an elastic horizontal spacer to push subsequent items to the right edge.
    void Spacer(keel::f32 flex = 1.0f, keel::CallSite loc = keel::CallSite::current());

    /// Inserts a fixed horizontal gap in logical dp.
    void Gap(keel::f32 dp = 8.0f, keel::CallSite loc = keel::CallSite::current());

    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

private:
    void InvalidateContext() noexcept;
    StatusBarOptions m_opts{};
};

/// Autonomous immediate mode StatusBar panel component.
namespace detail {

class StatusBar {
public:
    [[nodiscard]] static StatusBarScope Open(
        Context& ctx,
        const StatusBarOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static Response RenderSegment(
        Context& ctx,
        const StatusItemOptions& opts,
        StatusBarStyle barStyle,
        bool interactive,
        keel::CallSite loc = keel::CallSite::current()
    );

    static void Arrange(Node* node, const Rect& availableRect, const UiTheme& theme);
};

} // namespace detail

[[nodiscard]] inline StatusBarScope StatusBar(
    Context& ui,
    StatusBarOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::StatusBar::Open(ui, opts, loc);
}

} // namespace guikit
