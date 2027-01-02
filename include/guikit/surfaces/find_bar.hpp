#pragma once

#include "guikit/context.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/ui_text.hpp"
#include "guikit/style/zone.hpp"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit {

/// Single inline mode toggle inside `guikit::FindBar` (e.g. `Aa`, `ab`, `Hex`, `Txt`).
struct FindBarToggle {
    UiText text{};
    Icon icon{};
    UiText tooltip{};
    bool active{false};
    bool square{true};
    bool disabled{false};
};

/// Dynamic match counter / status readout and navigation button enablement inside `guikit::FindBar`.
struct FindBarStatus {
    UiText text{"0/0"};
    UiVariant variant{UiVariant::Secondary};
    bool canPrev{false};
    bool canNext{false};
    bool canReplace{false};
};

/// Configuration options for `guikit::FindBar(...)` — unified `Ctrl+F` search & filter bar
/// supporting `FindBarMode::Overlay` (IDE floating pill), `FindBarMode::InlineBar` (on-demand docked top toolbar),
/// and `FindBarMode::PersistentBar` (always-visible docked top search/filter toolbar).
struct FindBarOptions {
    FindBarMode mode{FindBarMode::Auto};                ///< `Auto` inherits from `ui.GetZone().findBarMode`
    FindBarPosition position{FindBarPosition::Auto};    ///< `Auto` inherits from `ui.GetZone().findBarPosition`
    bool inFlowContainer{false};                        ///< True when called directly inside a flex `Column` in `InlineBar`/`PersistentBar` mode
    bool showNavButtons{true};                          ///< Show `↑` / `↓` match navigation buttons (`false` for live row-filtering bars)
    bool stretchInputInBar{true};                       ///< Stretch search input across available toolbar width in `InlineBar`/`PersistentBar`

    UiText placeholder{};                               ///< Empty = `ui.GetStrings().findPlaceholder`
    keel::ArrayRef<FindBarToggle> toggles{};            ///< Optional inline mode toggles (`Aa`, `ab`, `Hex`, `Txt`, ...)

    /// Optional same-frame evaluator invoked immediately after query input and toggle clicks
    /// so match count, `Danger` coloring on 0 matches, and `↑`/`↓` enablement update with zero frame lag.
    keel::FunctionRef<FindBarStatus(bool queryChanged, keel::i32 clickedToggleIndex)> evaluateStatus{};
    FindBarStatus status{};
    keel::f32 statusWidthDp{0.0f};                      ///< 0 = automatic (`round(defaultHeight * 2.5f)`)

    // --- Focus & Identity Wiring ---
    Id panelIdOverride{Id::Null()};                     ///< Optional caller-provided panel ID
    Id hostFocusId{Id::Null()};                         ///< Optional host widget ID for `BindFocusOwner` (`IsFocusWithin(hostId)`)
    bool requestFocus{false};                           ///< Focus & select-all the Find `InputField` on this frame
    bool syncEditBuffer{false};                         ///< Synchronize active `TextEdit` buffer with `query`

    // --- Optional Replace Row (`Ctrl+H`) ---
    bool showReplaceToggle{false};                      ///< Show leading chevron button to expand/collapse Replace row
    bool replaceOpen{false};                            ///< Whether the second Replace row is currently expanded
    keel::String* replaceQuery{nullptr};                ///< Mutable Replace string buffer (required when `replaceOpen` is true)
    UiText replacePlaceholder{};                        ///< Empty = `ui.GetStrings().replacePlaceholder`
    bool requestReplaceFocus{false};                    ///< Focus & select-all the Replace `InputField` on this frame
    bool syncReplaceBuffer{false};                      ///< Synchronize active `TextEdit` buffer with `*replaceQuery`

    // --- Geometry & Visuals ---
    Padding hostMargin{8.0f, 8.0f, 10.0f, 8.0f};        ///< Host margins used in `FindBarMode::Overlay` (or inset in self-painted `TopStretch`)
    keel::f32 availableHostWidth{0.0f};                 ///< Optional host width cap (`0` = unconstrained up to `maxPanelWidth`)
    keel::f32 maxPanelWidth{0.0f};                      ///< `0` = `defaultHeight * 14.5f` in `Overlay` mode
    UiSize size{UiSize::Sm};
    bool disabled{false};
};

/// Interaction and node telemetry returned by `guikit::FindBar(...)`.
struct FindBarResult {
    FindBarMode effectiveMode{FindBarMode::Overlay};
    FindBarPosition effectivePosition{FindBarPosition::TopRight};
    Id panelId{Id::Null()};
    Id findInputId{Id::Null()};
    Id replaceInputId{Id::Null()};
    detail::Node* overlayNode{nullptr};
    keel::i32 clickedToggleIndex{-1};
    bool queryChanged{false};
    bool findFocused{false};
    bool replaceFocused{false};
    bool nextRequested{false};
    bool prevRequested{false};
    bool replaceToggleClicked{false};
    bool replaceOneRequested{false};
    bool replaceAllRequested{false};
    bool closeRequested{false};                         ///< Close `×` clicked (never emitted in `PersistentBar` mode)
    bool blurRequested{false};                          ///< `Esc` pressed on an already-empty `PersistentBar` input

    /// Detaches the overlay/bar node from the current frame's layout/render tree for zero-frame-ghost dismissal.
    void DetachFromParent() noexcept;
    static void DetachNode(detail::Node*& ioOverlayNode) noexcept;
};

/// Configuration options for `guikit::GoToBar(...)` — unified `Ctrl+G` jump bar (`Overlay` or `InlineBar`).
struct GoToBarOptions {
    FindBarMode mode{FindBarMode::Auto};                ///< `Auto` inherits from `ui.GetZone().findBarMode` (`PersistentBar` resolves to `InlineBar` for modal jump)
    FindBarPosition position{FindBarPosition::Auto};    ///< `Auto` inherits from `ui.GetZone().findBarPosition`
    bool inFlowContainer{false};                        ///< True when called directly inside a flex `Column` in `InlineBar` mode
    UiText label{};                                     ///< Leading prompt text (e.g. `"Go to Line (1..420):"` or `"Offset:"`)
    UiText placeholder{};                               ///< Input placeholder (e.g. `"0x1A40 or 6720"`)
    InputFilter filter{InputFilter::Any};
    keel::f32 inputWidthDp{0.0f};                       ///< 0 = automatic
    Id panelIdOverride{Id::Null()};
    Id hostFocusId{Id::Null()};
    bool requestFocus{false};
    bool syncEditBuffer{false};
    Padding hostMargin{8.0f, 8.0f, 10.0f, 8.0f};
    keel::f32 availableHostWidth{0.0f};
    keel::f32 maxPanelWidth{0.0f};
    UiSize size{UiSize::Sm};
    bool disabled{false};
};

/// Interaction and node telemetry returned by `guikit::GoToBar(...)`.
struct GoToBarResult {
    FindBarMode effectiveMode{FindBarMode::Overlay};
    FindBarPosition effectivePosition{FindBarPosition::TopRight};
    Id panelId{Id::Null()};
    Id inputId{Id::Null()};
    detail::Node* overlayNode{nullptr};
    bool changed{false};
    bool focused{false};
    bool submitted{false};
    bool closeRequested{false};

    /// Detaches the overlay/bar node from the current frame's layout/render tree for zero-frame-ghost dismissal.
    void DetachFromParent() noexcept;
    static void DetachNode(detail::Node*& ioOverlayNode) noexcept;
};

/// Computes the exact pixel/dp height of an inline `FindBar` (`InlineBar` / `PersistentBar`) so self-painted
/// widgets (`TextArea`, `Console`, `Markdown`) can reserve top viewport space with zero frame lag.
[[nodiscard]] keel::f32 MeasureInlineFindBarHeight(
    const UiTheme& theme,
    ICanvas* canvas,
    UiSize size = UiSize::Sm,
    bool replaceOpen = false
) noexcept;

/// Computes the exact pixel/dp height of an inline `GoToBar` (`InlineBar`).
[[nodiscard]] keel::f32 MeasureInlineGoToBarHeight(
    const UiTheme& theme,
    ICanvas* canvas,
    UiSize size = UiSize::Sm
) noexcept;

FindBarResult FindBar(
    Context& ui,
    keel::String& query,
    const FindBarOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
);

GoToBarResult GoToBar(
    Context& ui,
    keel::String& query,
    const GoToBarOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
);

} // namespace guikit
