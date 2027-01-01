#pragma once

#include "guikit/actions/breadcrumb.hpp"
#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/sink.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;

/// Single interactive segment in an `AddressBar` breadcrumb trail.
struct AddressBarSegment {
    UiText text{};
    Icon icon{};
    UiText tooltip{};
    bool openChildrenOnClick{false}; ///< Clicking the segment opens its `>` child menu (e.g. virtual root like "Workspace")
    bool disabled{false};            ///< Renders segment and its trailing `>` separator as muted/non-interactive
};

/// Owned entry populated on demand for `AddressBar` child/sibling (`>`) and autocomplete dropdown menus.
struct AddressBarEntry {
    keel::String text{};
    keel::String value{};    ///< Optional canonical value (defaults to `text` when empty)
    keel::String tabValue{}; ///< Optional text inserted on `Tab` autocomplete (defaults to `value` / `text`)
    keel::String suffix{};   ///< Optional muted right-aligned metadata (e.g. "3x3 double")
    Icon icon{};
    bool active{false};      ///< Highlights entry as the currently active child/sibling
};

/// Non-owning history entry passed to `AddressBar` for the trailing `▾` history dropdown.
struct AddressBarHistoryItem {
    UiText text{};
    Icon icon{};
};

/// Lazy callback invoked once when the user opens a child/sibling menu on the separator after `segmentIndex`.
using AddressBarChildrenCallback = keel::Function<void(
    keel::usize segmentIndex,
    keel::Array<AddressBarEntry>& outEntries
)>;

/// Lazy callback invoked while editing text in `AddressBar` to populate autocomplete suggestions.
using AddressBarCompleteCallback = keel::Function<void(
    keel::StringRef query,
    keel::Array<AddressBarEntry>& outCompletions
)>;

/// Optional interactive callbacks for `guikit::AddressBar`.
struct AddressBarCallbacks {
    AddressBarChildrenCallback onChildren{};
    AddressBarCompleteCallback onComplete{};
};

/// Configuration options for `guikit::AddressBar`.
struct AddressBarOptions {
    Icon leadingIcon{};                                          ///< Optional leading icon inside the field (e.g. Folder)
    UiText placeholder{};                                        ///< Placeholder shown in edit mode when text is empty
    UiText emptyChildrenText{};                                  ///< Shown inside an empty child/sibling dropdown
    BreadcrumbSeparator separator{BreadcrumbSeparator::Chevron}; ///< Separator glyph between segments
    bool editable{true};                                         ///< Clicking empty trailing space switches to inline text input
    bool showTrailingSeparator{false};                           ///< Render a trailing separator chevron after the last segment
    keel::u32 maxVisiblePopupItems{10u};                         ///< Max visible rows before scrolling in dropdown popups
    keel::u64 completionRevision{0u};                            ///< Bump to refresh open/active autocomplete asynchronously
    UiText tooltip{};                                            ///< Optional tooltip on hover
    bool disabled{false};                                        ///< Interaction suppression
    UiSize size{UiSize::Md};                                     ///< Control size token (`Xs`..`Xl`)
    AxisSize width{};                                            ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or explicit `dp`)
    AxisSize height{};                                           ///< Vertical sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};
    FieldStyle style{FieldStyle::Default};                       ///< Visual field presentation (Default, Filled, Borderless)
    UiVariant status{UiVariant::Default};                        ///< Semantic status accent
    StateColor background{};                                     ///< Optional background fill override
    Border border{};                                             ///< Optional border override
};

/// Structured interaction result returned by `guikit::AddressBar`.
struct AddressBarResult {
    Response response{};
    keel::Optional<keel::usize> clickedSegment{};  ///< Set when user clicked breadcrumb segment `i` (or hidden ancestor `i` from `...`)
    keel::Optional<keel::usize> selectedHistory{}; ///< Set when user selected history item `k` from the `▾` dropdown
    keel::Optional<keel::usize> childSegment{};    ///< Parent segment index when user selected an item from its `>` chevron dropdown
    keel::StringRef selectedChildText{};           ///< Arena-backed display text of chosen child entry (valid for current frame)
    keel::StringRef selectedChildValue{};          ///< Arena-backed canonical value of chosen child entry (valid for current frame)
    bool submittedText{false};                     ///< True when user edited text inline and pressed Enter
    bool isEditing{false};                         ///< True while currently in inline text edit mode

    [[nodiscard]] explicit operator bool() const noexcept {
        return response.changed || submittedText ||
               clickedSegment.has_value() || selectedHistory.has_value() || childSegment.has_value();
    }
};

namespace detail {

class AddressBar {
public:
    static AddressBarResult Run(
        Context& ctx,
        keel::StringSink text,
        keel::ArrayRef<AddressBarSegment> segments,
        keel::ArrayRef<AddressBarHistoryItem> history,
        const AddressBarCallbacks& callbacks,
        const AddressBarOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static Vec2 Measure(
        const AddressBarOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme
    );
};

} // namespace detail

/// Interactive breadcrumb + inline text-edit + history/child/autocomplete dropdown address bar widget.
template <keel::WritableString S>
AddressBarResult AddressBar(
    Context& ui,
    S& text,
    keel::ArrayRef<AddressBarSegment> segments,
    keel::ArrayRef<AddressBarHistoryItem> history,
    AddressBarCallbacks callbacks,
    AddressBarOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::AddressBar::Run(ui, keel::StringSink(text), segments, history, callbacks, opts, loc);
}

/// Interactive breadcrumb + inline text-edit + history/child dropdown address bar widget.
template <keel::WritableString S>
AddressBarResult AddressBar(
    Context& ui,
    S& text,
    keel::ArrayRef<AddressBarSegment> segments,
    keel::ArrayRef<AddressBarHistoryItem> history = {},
    AddressBarChildrenCallback onChildren = {},
    AddressBarOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    AddressBarCallbacks cbs{};
    cbs.onChildren = keel::move(onChildren);
    return detail::AddressBar::Run(ui, keel::StringSink(text), segments, history, cbs, opts, loc);
}

/// Convenience overload accepting plain `StringRef` history entries.
template <keel::WritableString S>
AddressBarResult AddressBar(
    Context& ui,
    S& text,
    keel::ArrayRef<AddressBarSegment> segments,
    keel::ArrayRef<keel::StringRef> history,
    AddressBarChildrenCallback onChildren = {},
    AddressBarOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    AddressBarHistoryItem* items = history.empty()
        ? nullptr
        : ui.GetArena().create_array<AddressBarHistoryItem>(history.size());
    for (keel::usize i = 0u; i < history.size(); ++i) {
        items[i] = AddressBarHistoryItem{.text = history[i], .icon = opts.leadingIcon};
    }
    AddressBarCallbacks cbs{};
    cbs.onChildren = keel::move(onChildren);
    return detail::AddressBar::Run(
        ui,
        keel::StringSink(text),
        segments,
        keel::ArrayRef<AddressBarHistoryItem>(items, history.size()),
        cbs,
        opts,
        loc
    );
}

} // namespace guikit
