#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/optional.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;
class MenuScope;

/// Character filter mode for single-line InputField editing.
enum class InputFilter : keel::u8 {
    Any = 0,  ///< Accept all characters (default)
    Integer,  ///< Accept optional leading +/- and ASCII digits [0..9]
    Decimal,  ///< Accept optional leading +/-, digits, decimal '.', and optional 'e'/'E' exponent
    Hex,      ///< Accept optional leading '#' or '0x'/'0X' prefix and hexadecimal digits [0-9a-fA-F]
    Digits    ///< Accept only unsigned ASCII digits [0..9]
};

/// Clean configuration options for text InputField widget.
struct InputFieldOptions {
    UiText placeholder{};                                      ///< Placeholder text when empty (e.g. "Enter value...")
    UiAffix prefix{};                                          ///< Leading icon and/or symbol/text inside field on left (e.g. "$", Icon::Search(), {Icon::Search(), "https://"})
    UiAffix suffix{};                                          ///< Trailing symbol/text and/or icon inside field on right (e.g. ":443", {"UTF-8", Icon::Check()})
    UiText valueFormat{};                                      ///< Optional text styling and/or candidate width variants
    keel::Optional<CursorBlinkMode> cursorMode{keel::kNullOpt}; ///< Cursor blink override (inherits context config if nullopt)
    keel::usize maxLength{0};                                  ///< Maximum UTF-8 codepoint count allowed (0 = unlimited)
    InputFilter filter{InputFilter::Any};                      ///< Optional live character filter (Integer, Decimal, Hex)
    bool numericOnly{false};                                   ///< Convenience alias for filter = InputFilter::Decimal when filter == InputFilter::Any
    bool selectAllOnFocus{false};                              ///< Automatically select the entire text buffer when the field gains focus
    bool blurOnSubmit{true};                                   ///< Relinquish focus when Enter/Confirm submits the field (set false for search bars)
    bool blurOnCancel{true};                                   ///< Relinquish focus on Escape/Cancel instead of propagating Cancel to enclosing overlays
    bool showPlaceholderWhenFocused{false};                    ///< Keep placeholder visible behind caret while empty and focused (e.g. search bars & command palettes)
    bool password{false};                                      ///< Masks input characters with '*'
    bool passwordReveal{true};                                 ///< Shows an interactive eye/eye-off toggle button when password is true
    bool clearable{false};                                     ///< Shows an interactive clear ('X') button when non-empty and editable
    bool readOnly{false};                                      ///< Non-editable display mode
    UiText tooltip{};                                          ///< Optional floating tooltip shown on hover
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
    keel::Optional<Padding> padding{keel::kNullOpt};           ///< Optional inner padding override
    bool enableContextMenu{true};                              ///< Enable built-in localized right-click context menu
    keel::FunctionRef<void(MenuScope&)> contextMenu{};         ///< Optional callback appending custom entries to the right-click menu
};

/// Autonomous text InputField widget logic (execution, measuring, and rendering).
namespace detail {

class InputField {
public:
    /// Primary immediate mode entry point for InputField with editable StringSink or display fallback.
    static Response Run(
        Context& ctx,
        keel::StringSink stringValue,
        keel::StringRef displayFallback,
        const InputFieldOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Measures intrinsic dimensions based on content, prefix, suffix, and sizing mode.
    static Vec2 Measure(
        keel::StringRef displayText,
        const InputFieldOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        keel::StringRef displayText,
        const InputFieldOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr,
        keel::f32 availableWidth = 0.0f
    );

    /// Renders the input frame, prefix, suffix, text/placeholder, selection highlight, and cursor.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        keel::StringRef displayText,
        const InputFieldOptions& opts,
        UiSize size,
        bool hovered,
        bool focused,
        keel::usize cursor,
        bool disabled,
        bool cursorVisible,
        keel::f32 cursorWidth,
        const UiTheme& theme,
        keel::usize selStart = 0,
        keel::usize selEnd = 0,
        keel::f32 scrollX = 0.0f,
        bool showClearBtn = false,
        bool clearHovered = false,
        bool showRevealBtn = false,
        bool revealHovered = false,
        bool passwordRevealed = false,
        keel::StringRef imePreedit = {}
    );
};

} // namespace detail

template <keel::WritableString S>
Response InputField(
    Context& ui,
    S& value,
    InputFieldOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::InputField::Run(ui, keel::StringSink(value), keel::StringRef{}, opts, loc);
}

inline Response InputField(
    Context& ui,
    keel::StringRef value,
    InputFieldOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::InputField::Run(ui, nullptr, value, opts, loc);
}

} // namespace guikit
