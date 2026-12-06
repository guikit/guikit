#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/i18n.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/sink.h"
#include "keel/static_array.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;

/// Individual item definition for Select dropdown widget.
struct SelectItem {
    UiText text{};           ///< Primary item label text (default role: LabelMedium)
    UiAffix prefix{};        ///< Optional leading icon and/or text on the left of this item
    UiAffix suffix{};        ///< Optional trailing text and/or icon on the right of this item
    bool disabled{false};    ///< Whether this item is non-selectable and dimmed
};

/// Clean configuration options for Select, ComboBox, and Autocomplete control widgets.
struct SelectOptions {
    UiText placeholder{};                                      ///< Placeholder text when no item is selected or input is empty (empty = `UiStrings::selectPlaceholder`)
    UiText emptyText{};                                        ///< Text displayed inside popup when search filter yields no matches (empty = `UiStrings::noMatchingItems`)
    UiAffix prefix{};                                          ///< Optional default leading icon/text inside closed field
    UiAffix suffix{};                                          ///< Optional default trailing text/icon inside closed field
    keel::Optional<keel::u32> maxVisibleItems{keel::kNullOpt}; ///< Optional limit on visible items count before scrolling
    Alignment align{Alignment::Start};                                 ///< Content horizontal alignment inside closed select box (Start, Center, End)
    bool searchable{false};                                    ///< Enable live keyboard search/filtering of dropdown items (ComboBox mode)
    bool editable{false};                                      ///< Enable free-form text input with dropdown suggestions (Autocomplete mode)
    bool clearable{false};                                     ///< Show interactive clear (X) button when a selection or text is present
    keel::Optional<CursorBlinkMode> cursorMode{keel::kNullOpt}; ///< Optional override for text cursor blink mode in searchable/editable modes
    UiText tooltip{};                                          ///< Optional floating tooltip text on hover
    bool disabled{false};                                      ///< Interaction suppression
    UiSize size{UiSize::Md};                                   ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    AxisSize width{};                                          ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or explicit `dp`)
    AxisSize height{};                                         ///< Vertical sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};            ///< Optional minimum width in logical dp
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};            ///< Optional maximum width in logical dp
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};           ///< Optional minimum height in logical dp
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};           ///< Optional maximum height in logical dp
    FieldStyle style{FieldStyle::Default};                     ///< Visual field presentation (Default, Filled, Borderless)
    UiVariant status{UiVariant::Default};                      ///< Validation / semantic accent status (Default, Success, Warning, Danger, Info)
    StateColor background{};                                   ///< Optional background fill override (`{}` = theme default, `StateColor::None()` = transparent)
    Border border{};                                           ///< Optional border width, color, and radius override
};

/// Autonomous Select (dropdown combo box) widget logic.
namespace detail {

class Select {
public:
    /// Primary immediate mode entry point for Select with rich SelectItem elements.
    static Response Run(
        Context& ctx,
        keel::usize* selectedIndex,
        keel::i32* selectedIntIndex,
        keel::StringSink selectedString,
        keel::StringRef* selectedStringView,
        keel::ArrayRef<SelectItem> items,
        const SelectOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Convenience immediate mode entry point for Select with plain StringRef items.
    static Response Run(
        Context& ctx,
        keel::usize* selectedIndex,
        keel::i32* selectedIntIndex,
        keel::StringSink selectedString,
        keel::StringRef* selectedStringView,
        keel::ArrayRef<keel::StringRef> items,
        const SelectOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Multi-selection immediate mode entry point with plain StringRef items.
    [[nodiscard]] static Response RunMulti(
        Context& ctx,
        keel::IndexListSink selectedIndices,
        keel::ArrayRef<keel::StringRef> items,
        const SelectOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Multi-selection immediate mode entry point with rich SelectItem elements.
    [[nodiscard]] static Response RunMulti(
        Context& ctx,
        keel::IndexListSink selectedIndices,
        keel::ArrayRef<SelectItem> items,
        const SelectOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Measures intrinsic dimensions based on content, label, and placement.
    static Vec2 Measure(
        const SelectOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        const SelectOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr,
        keel::f32 availableWidth = 0.0f
    );

    /// Computes the exact bounding box for the closed select field within overall bounds.
    static Rect GetBoxRect(
        Rect bounds,
        const SelectOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme
    );

    /// Renders the closed select frame with active text, prefix/suffix affixes, clear button, and chevron.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        UiText currentText,
        const SelectOptions& opts,
        UiSize size,
        bool hovered,
        bool open,
        bool disabled,
        const UiTheme& theme,
        bool focused = false,
        bool isEditing = false,
        keel::usize cursor = 0,
        bool cursorVisible = false,
        keel::f32 cursorWidth = 1.5f,
        keel::usize selStart = 0,
        keel::usize selEnd = 0,
        keel::f32 scrollX = 0.0f,
        bool showClearBtn = false,
        bool clearHovered = false,
        bool chevronHovered = false
    );

    /// Renders the floating popup menu containing rich SelectItem dropdown items.
    static void RenderPopup(
        ICanvas& canvas,
        Rect popupRect,
        keel::ArrayRef<SelectItem> items,
        keel::usize selectedIndex,
        keel::i32 hoveredIndex,
        const SelectOptions& opts,
        UiSize size,
        const UiTheme& theme,
        keel::f32 scrollY = 0.0f,
        bool scrollbarHovered = false,
        bool scrollbarActive = false,
        keel::StringRef highlightQuery = {}
    );

    /// Convenience overload rendering popup menu from plain StringRef items.
    static void RenderPopup(
        ICanvas& canvas,
        Rect popupRect,
        keel::ArrayRef<keel::StringRef> items,
        keel::usize selectedIndex,
        keel::i32 hoveredIndex,
        const SelectOptions& opts,
        UiSize size,
        const UiTheme& theme,
        keel::f32 scrollY = 0.0f,
        bool scrollbarHovered = false,
        bool scrollbarActive = false,
        keel::StringRef highlightQuery = {}
    );
};

} // namespace detail

/// Zero-header concept for non-const duck-typed string_view-like targets (e.g. external `std::string_view`).
template <typename SV>
concept MutableForeignStringView =
    !keel::IsConst<keel::RemoveReference<SV>> &&
    !keel::IsSame<keel::RemoveCvRef<SV>, keel::StringRef> &&
    !keel::WritableString<SV> &&
    keel::IsTriviallyCopyable<keel::RemoveCvRef<SV>> &&
    requires(SV& sv, const char* d, keel::usize n) {
        typename keel::RemoveCvRef<SV>::traits_type;
        { sv.data() } -> keel::detail::ConvertibleTo<const char*>;
        { sv.size() } -> keel::detail::ConvertibleTo<keel::usize>;
        sv = keel::RemoveCvRef<SV>(d, n);
    };

template <typename T>
concept SelectTarget =
    !keel::IsConst<keel::RemoveReference<T>> &&
    (keel::IndexLike<T> ||
     keel::WritableString<T> ||
     keel::IsSame<keel::RemoveCvRef<T>, keel::StringRef> ||
     MutableForeignStringView<T>);

template <SelectTarget T>
Response Select(
    Context& ui,
    T& selected,
    keel::ArrayRef<SelectItem> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    if constexpr (keel::IsSame<keel::Decay<T>, keel::usize>) {
        return detail::Select::Run(ui, &selected, nullptr, nullptr, nullptr, items, opts, loc);
    } else if constexpr (keel::IsSame<keel::Decay<T>, keel::i32>) {
        return detail::Select::Run(ui, nullptr, &selected, nullptr, nullptr, items, opts, loc);
    } else if constexpr (keel::IndexLike<T>) {
        constexpr bool isSignedIndex = []() constexpr {
            if constexpr (keel::IsEnum<keel::Decay<T>>) {
                return keel::IsSigned<keel::UnderlyingType<keel::Decay<T>>>;
            } else {
                return keel::IsSigned<keel::Decay<T>>;
            }
        }();
        if constexpr (isSignedIndex) {
            keel::i32 idx = keel::as<keel::i32>(selected);
            Response r = detail::Select::Run(ui, nullptr, &idx, nullptr, nullptr, items, opts, loc);
            if (r.changed) {
                selected = keel::from_index<T>(idx);
            }
            return r;
        } else {
            keel::usize idx = keel::as<keel::usize>(selected);
            Response r = detail::Select::Run(ui, &idx, nullptr, nullptr, nullptr, items, opts, loc);
            if (r.changed) {
                selected = keel::from_index<T>(idx);
            }
            return r;
        }
    } else if constexpr (keel::WritableString<T>) {
        return detail::Select::Run(ui, nullptr, nullptr, keel::StringSink(selected), nullptr, items, opts, loc);
    } else if constexpr (keel::IsSame<keel::RemoveCvRef<T>, keel::StringRef>) {
        return detail::Select::Run(ui, nullptr, nullptr, nullptr, &selected, items, opts, loc);
    } else {
        static_assert(MutableForeignStringView<T>);
        keel::StringRef sr(selected.data(), keel::as<keel::usize>(selected.size()));
        Response r = detail::Select::Run(ui, nullptr, nullptr, nullptr, &sr, items, opts, loc);
        if (r.changed) {
            selected = keel::RemoveCvRef<T>(sr.data(), sr.size());
        }
        return r;
    }
}

template <SelectTarget T>
Response Select(
    Context& ui,
    T& selected,
    keel::ArrayRef<keel::StringRef> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    if constexpr (keel::IsSame<keel::Decay<T>, keel::usize>) {
        return detail::Select::Run(ui, &selected, nullptr, nullptr, nullptr, items, opts, loc);
    } else if constexpr (keel::IsSame<keel::Decay<T>, keel::i32>) {
        return detail::Select::Run(ui, nullptr, &selected, nullptr, nullptr, items, opts, loc);
    } else if constexpr (keel::IndexLike<T>) {
        constexpr bool isSignedIndex = []() constexpr {
            if constexpr (keel::IsEnum<keel::Decay<T>>) {
                return keel::IsSigned<keel::UnderlyingType<keel::Decay<T>>>;
            } else {
                return keel::IsSigned<keel::Decay<T>>;
            }
        }();
        if constexpr (isSignedIndex) {
            keel::i32 idx = keel::as<keel::i32>(selected);
            Response r = detail::Select::Run(ui, nullptr, &idx, nullptr, nullptr, items, opts, loc);
            if (r.changed) {
                selected = keel::from_index<T>(idx);
            }
            return r;
        } else {
            keel::usize idx = keel::as<keel::usize>(selected);
            Response r = detail::Select::Run(ui, &idx, nullptr, nullptr, nullptr, items, opts, loc);
            if (r.changed) {
                selected = keel::from_index<T>(idx);
            }
            return r;
        }
    } else if constexpr (keel::WritableString<T>) {
        return detail::Select::Run(ui, nullptr, nullptr, keel::StringSink(selected), nullptr, items, opts, loc);
    } else if constexpr (keel::IsSame<keel::RemoveCvRef<T>, keel::StringRef>) {
        return detail::Select::Run(ui, nullptr, nullptr, nullptr, &selected, items, opts, loc);
    } else {
        static_assert(MutableForeignStringView<T>);
        keel::StringRef sr(selected.data(), keel::as<keel::usize>(selected.size()));
        Response r = detail::Select::Run(ui, nullptr, nullptr, nullptr, &sr, items, opts, loc);
        if (r.changed) {
            selected = keel::RemoveCvRef<T>(sr.data(), sr.size());
        }
        return r;
    }
}

template <SelectTarget T>
Response ComboBox(
    Context& ui,
    T& selected,
    keel::ArrayRef<SelectItem> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.searchable = true;
    return guikit::Select(ui, selected, items, keel::move(opts), loc);
}

template <SelectTarget T>
Response ComboBox(
    Context& ui,
    T& selected,
    keel::ArrayRef<keel::StringRef> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.searchable = true;
    return guikit::Select(ui, selected, items, keel::move(opts), loc);
}

template <keel::WritableString S>
Response Autocomplete(
    Context& ui,
    S& value,
    keel::ArrayRef<SelectItem> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.searchable = true;
    opts.editable = true;
    return guikit::Select(ui, value, items, keel::move(opts), loc);
}

template <keel::WritableString S>
Response Autocomplete(
    Context& ui,
    S& value,
    keel::ArrayRef<keel::StringRef> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    opts.searchable = true;
    opts.editable = true;
    return guikit::Select(ui, value, items, keel::move(opts), loc);
}

template <keel::WritableIndexList Arr>
Response MultiSelect(
    Context& ui,
    Arr& selectedIndices,
    keel::ArrayRef<SelectItem> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Select::RunMulti(ui, keel::IndexListSink(selectedIndices), items, opts, loc);
}

template <keel::WritableIndexList Arr>
Response MultiSelect(
    Context& ui,
    Arr& selectedIndices,
    keel::ArrayRef<keel::StringRef> items,
    SelectOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Select::RunMulti(ui, keel::IndexListSink(selectedIndices), items, opts, loc);
}

} // namespace guikit
