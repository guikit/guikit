#pragma once

#include "guikit/context.hpp"
#include "guikit/core/control.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/i18n.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/sink.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;

struct TagItem {
    keel::FixedString<64> text{};
    UiVariant variant{UiVariant::Default};
    Icon icon{};

    constexpr bool operator==(const TagItem& o) const noexcept {
        return text.as_ref() == o.text.as_ref() && variant == o.variant && icon == o.icon;
    }
};

struct TagInputOptions {
    UiText placeholder{};                     ///< Placeholder text shown when empty or in trailing inline input (empty = `UiStrings::tagInputPlaceholder`)
    UiAffix prefix{};                         ///< Optional leading icon/text inside field on left
    UiVariant tagVariant{UiVariant::Primary}; ///< Default visual variant for tag pills
    keel::u32 maxTags{0};                     ///< Maximum allowed tags (0 = unlimited)
    bool allowDuplicates{false};              ///< Whether duplicate tag strings are permitted
    bool splitOnComma{true};                  ///< Commit tag(s) when typing ',' or ';'
    bool splitOnSpace{false};                 ///< Commit tag when typing space ' '
    bool clearable{true};                     ///< Show trailing '×' button to clear all tags
    bool showCounter{false};                  ///< Show tag count badge on the right (e.g. "3" or "3/8")
    bool readOnly{false};                     ///< Non-editable display mode (hides inline input and '×' buttons)
    UiText tooltip{};                         ///< Optional floating tooltip text on hover
    bool disabled{false};                            ///< Interaction suppression
    UiSize size{UiSize::Md};                         ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    AxisSize width{};                                ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or explicit `dp`)
    AxisSize height{};                               ///< Vertical sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};  ///< Optional minimum width in logical dp
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};  ///< Optional maximum width in logical dp
    keel::Optional<keel::f32> minHeight{keel::kNullOpt}; ///< Optional minimum height in logical dp
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt}; ///< Optional maximum height in logical dp
    FieldStyle style{FieldStyle::Default};           ///< Visual field presentation (Default, Filled, Borderless)
    UiVariant status{UiVariant::Default};            ///< Validation / semantic accent status (Default, Success, Warning, Danger, Info)
    StateColor background{};                         ///< Optional background fill override (`{}` = theme default, `StateColor::None()` = transparent)
    Border border{};                                 ///< Optional border width, color, and radius override
};

namespace detail {

class TagInput {
public:
    [[nodiscard]] static Response Run(
        Context& ctx,
        keel::StringListSink tags,
        const TagInputOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    [[nodiscard]] static Response Run(
        Context& ctx,
        keel::ListSink<TagItem> tags,
        const TagInputOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    [[nodiscard]] static Vec2 Measure(
        keel::ArrayRef<keel::StringRef> tags,
        const TagInputOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );

    static void Render(const Node* node, ICanvas& canvas, const UiTheme& theme);
};

} // namespace detail

template <keel::WritableStringList Arr>
Response TagInput(
    Context& ui,
    Arr& tags,
    TagInputOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::TagInput::Run(ui, keel::StringListSink(tags), opts, loc);
}

template <typename Arr>
    requires keel::WritableList<Arr, TagItem>
Response TagInput(
    Context& ui,
    Arr& tags,
    TagInputOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::TagInput::Run(ui, keel::ListSink<TagItem>(tags), opts, loc);
}

} // namespace guikit
