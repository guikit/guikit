#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

struct UiTheme;
class Context;

/// Options for configuring a visual Card surface container.
struct CardOptions {
    FlexDirection direction{FlexDirection::Column};     ///< Child flow direction (`Column`, `Row`, or `Wrap`)
    keel::Optional<keel::f32> gap{keel::kNullOpt};        ///< Gap between child elements inside card (nullopt = from theme)
    keel::Optional<keel::f32> runGap{keel::kNullOpt};     ///< Cross-axis line gap when `direction == FlexDirection::Wrap` (nullopt = match `gap`)
    keel::Optional<Padding> padding{keel::kNullOpt};   ///< Card padding (nullopt = auto from theme)
    Alignment align{Alignment::Stretch};                ///< Cross-axis child alignment (`Stretch`, `Start`, `Center`, `End`)
    Justify justify{Justify::Start};                    ///< Main-axis child justification (`Start`, `Center`, `End`, `SpaceBetween`)
    AxisSize width{SizeMode::Stretch};
    AxisSize height{SizeMode::Fit};
    keel::Optional<keel::f32> minWidth{keel::kNullOpt}; ///< Minimum card width constraint (nullopt = auto content intrinsic)
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};
    keel::f32 flexGrow{1.0f};
    StateColor background{};
    Border border{.width = 1.0f};
    SurfaceRole surface{SurfaceRole::Flat};         ///< Surface role (`Flat`, `Sunken`, `Raised`, `Popup`)
    UiText title{};                                 ///< Optional caption notched into the top border (group box / fieldset legend; centered `══ Title ══` in `ChromeStyle::Terminal`)
    bool active{false};                             ///< Highlights `title` caption when this card is the active panel (e.g. inverted accent caption in `ChromeStyle::Terminal`)
    bool clipChildren{true};                        ///< Clip children to prevent content bleeding outside rounded card
    bool disabled{false};
};

/// Autonomous immediate mode Card surface container entry point.
namespace detail {

class Card {
public:
    [[nodiscard]] static ContainerScope Open(
        Context& ctx,
        const CardOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
};

} // namespace detail

[[nodiscard]] inline ContainerScope Card(
    Context& ui,
    CardOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Card::Open(ui, opts, loc);
}

} // namespace guikit
