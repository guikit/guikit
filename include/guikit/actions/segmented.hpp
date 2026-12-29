#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;

/// Individual segment item definition for Segmented control widget.
struct SegmentedItem {
    UiText text{};                                 ///< Segment label text (can be empty for icon-only segment)
    Icon icon{};                                   ///< Optional vector icon inside segment
    Placement iconPlacement{Placement::Leading};   ///< Icon position relative to text (Leading, Trailing, Top, Bottom)
    UiText tooltip{};                              ///< Optional per-segment tooltip on hover
    bool disabled{false};                          ///< Whether this individual segment is non-interactive and dimmed
    UiText badge{};                                ///< Optional trailing pill badge after text (e.g. count or alert indicator)
    UiText compactText{};                          ///< Optional shorter segment label used by Toolbar AutoCompact
};

/// Clean configuration options for Segmented control (button group / multi-segment switch) widget.
struct SegmentedOptions {
    bool equalWidth{true};   ///< Give all segments equal width (true) or size each segment to its content (false)
    bool showDividers{true}; ///< Render subtle vertical hairlines between unselected adjacent segments
    UiText tooltip{};        ///< Optional control-level floating tooltip on hover
    bool disabled{false};                            ///< Interaction suppression
    UiSize size{UiSize::Md};                         ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    AxisSize width{};                                ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or explicit `dp`)
    AxisSize height{};                               ///< Vertical sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};  ///< Optional minimum width in logical dp
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};  ///< Optional maximum width in logical dp
    keel::Optional<keel::f32> minHeight{keel::kNullOpt}; ///< Optional minimum height in logical dp
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt}; ///< Optional maximum height in logical dp
    UiVariant variant{UiVariant::Default};           ///< Semantic active segment variant (`Default` = theme accent tint, `Primary`, `Success`, `Warning`, `Danger`, `Info`)
    StateColor color{};                              ///< Optional custom active segment fill override
    StateColor background{};                         ///< Optional outer track background override (`{}` = theme default, `StateColor::None()` = transparent)
    Border border{};                                 ///< Optional border width, color, and radius override
    keel::u8 columns{0};                             ///< Fixed column count for multi-row matrix layout (`0` = single row, or auto-wrap when `wrap` is true)
    bool wrap{false};                                ///< Wrap segments onto multiple rows when `columns == 0` and items exceed available width
};

/// Autonomous Segmented control widget logic (execution, measuring, and rendering).
namespace detail {

class Segmented {
public:
    /// Primary immediate mode entry point for single-select Segmented control with rich SegmentedItem elements.
    static Response Run(
        Context& ctx,
        keel::usize* selectedIndex,
        keel::i32* selectedIntIndex,
        keel::u32* selectedMask,
        keel::ArrayRef<SegmentedItem> items,
        const SegmentedOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Convenience immediate mode entry point for Segmented control with plain StringRef items.
    static Response Run(
        Context& ctx,
        keel::usize* selectedIndex,
        keel::i32* selectedIntIndex,
        keel::u32* selectedMask,
        keel::ArrayRef<keel::StringRef> items,
        const SegmentedOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Measures intrinsic dimensions of the segmented control based on segment items, icons, and sizing mode.
    static Vec2 Measure(
        keel::ArrayRef<SegmentedItem> items,
        const SegmentedOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        keel::ArrayRef<SegmentedItem> items,
        const SegmentedOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr,
        keel::f32 availableWidth = 0.0f
    );

    /// Renders the segmented control track, dividers, active segment pills, icons, and labels.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        keel::ArrayRef<SegmentedItem> items,
        keel::usize selectedIndex,
        keel::u32 selectedMask,
        bool multiSelect,
        keel::i32 hoveredSegment,
        keel::i32 pressedSegment,
        const SegmentedOptions& opts,
        UiSize size,
        bool disabled,
        const UiTheme& theme,
        bool focused = false
    );
};

} // namespace detail

template <keel::IndexLike IndexT>
    requires (!keel::IsConst<IndexT>)
Response Segmented(
    Context& ui,
    IndexT& selectedIndex,
    keel::ArrayRef<SegmentedItem> items,
    SegmentedOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    if constexpr (keel::IsSame<keel::Decay<IndexT>, keel::usize>) {
        return detail::Segmented::Run(ui, &selectedIndex, nullptr, nullptr, items, opts, loc);
    } else {
        keel::i32 idx = keel::as<keel::i32>(selectedIndex);
        Response r = detail::Segmented::Run(ui, nullptr, &idx, nullptr, items, opts, loc);
        if (r.changed && idx >= 0) {
            selectedIndex = keel::from_index<IndexT>(idx);
        }
        return r;
    }
}

template <keel::IndexLike IndexT>
    requires (!keel::IsConst<IndexT>)
Response Segmented(
    Context& ui,
    IndexT& selectedIndex,
    keel::ArrayRef<keel::StringRef> items,
    SegmentedOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    if constexpr (keel::IsSame<keel::Decay<IndexT>, keel::usize>) {
        return detail::Segmented::Run(ui, &selectedIndex, nullptr, nullptr, items, opts, loc);
    } else {
        keel::i32 idx = keel::as<keel::i32>(selectedIndex);
        Response r = detail::Segmented::Run(ui, nullptr, &idx, nullptr, items, opts, loc);
        if (r.changed && idx >= 0) {
            selectedIndex = keel::from_index<IndexT>(idx);
        }
        return r;
    }
}

inline Response SegmentedMask(
    Context& ui,
    keel::u32& selectedMask,
    keel::ArrayRef<SegmentedItem> items,
    SegmentedOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Segmented::Run(ui, nullptr, nullptr, &selectedMask, items, opts, loc);
}

inline Response SegmentedMask(
    Context& ui,
    keel::u32& selectedMask,
    keel::ArrayRef<keel::StringRef> items,
    SegmentedOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Segmented::Run(ui, nullptr, nullptr, &selectedMask, items, opts, loc);
}

} // namespace guikit
