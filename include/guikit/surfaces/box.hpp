#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/state_color.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

struct UiTheme;
class Context;

/// Options for configuring a visual Box container.
struct BoxOptions {
    FlexDirection direction{FlexDirection::Column};      ///< Child flow direction (`Column`, `Row`, or `Wrap`)
    keel::Optional<keel::f32> gap{keel::kNullOpt};        ///< Gap between children on the main axis (nullopt = from theme)
    keel::Optional<keel::f32> runGap{keel::kNullOpt};     ///< Cross-axis line gap when `direction == FlexDirection::Wrap` (nullopt = match `gap`)
    keel::Optional<Padding> padding{keel::kNullOpt};   ///< Container padding (nullopt = zero)
    Alignment align{Alignment::Stretch};                 ///< Cross-axis child alignment (`Stretch`, `Start`, `Center`, `End`)
    Justify justify{Justify::Start};                     ///< Main-axis child justification (`Start`, `Center`, `End`, `SpaceBetween`)
    AxisSize width{SizeMode::Stretch};
    AxisSize height{SizeMode::Fit};
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};
    keel::f32 flexGrow{1.0f};
    StateColor background{};
    Border border{};
    SurfaceRole surface{SurfaceRole::None};         ///< Optional visual surface role (`None`, `Flat`, `Sunken`, `Raised`)
    bool clipChildren{false};
    bool disabled{false};
    bool shell{false}; ///< Opt-in as an application shell container (applies theme.shell windowPadding, panelGap, and child panel framing)
    bool confinePopups{false}; ///< Opt-in virtual viewport boundary that confines portal popups, menus, tooltips, and modals within this Box
};

/// Autonomous immediate mode Box container entry point.
namespace detail {

class Box {
public:
    [[nodiscard]] static ContainerScope Open(
        Context& ctx,
        const BoxOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
};

} // namespace detail

[[nodiscard]] inline ContainerScope Box(
    Context& ui,
    BoxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Box::Open(ui, opts, loc);
}

/// Horizontal flex Box shorthand (`opts.direction = FlexDirection::Row`).
[[nodiscard]] inline ContainerScope HBox(
    Context& ui,
    BoxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.direction = FlexDirection::Row;
    return detail::Box::Open(ui, opts, loc);
}

/// Vertical flex Box shorthand (`opts.direction = FlexDirection::Column`).
[[nodiscard]] inline ContainerScope VBox(
    Context& ui,
    BoxOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.direction = FlexDirection::Column;
    return detail::Box::Open(ui, opts, loc);
}

} // namespace guikit
