#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/overlays/context_menu.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {
namespace detail {
class ContextMenu;
class MenuBar;
}

class Context;
class ICanvas;

/// Visual surface style for a desktop `MenuBar`.
enum class MenuBarStyle : keel::u8 {
    Header = 0, ///< Flush edge-to-edge top strip with 1px bottom divider (classic IDE/desktop window bar)
    Surface,    ///< Rounded surface bar with 1px border (for embedding inside panels/cards)
    Compact     ///< Ultra-compact flush strip (tighter vertical height)
};

/// Horizontal overflow policy for a desktop `MenuBar` when menus exceed available width.
enum class MenuBarOverflow : keel::u8 {
    Auto = 0,   ///< Move overflowing top-level menus into a trailing `»` dropdown submenu
    Clip        ///< Keep all triggers on the bar and clip cleanly to the bar viewport
};

/// Configuration options for `guikit::MenuBar(...)`.
struct MenuBarOptions {
    MenuBarStyle style{MenuBarStyle::Header};
    MenuBarOverflow overflow{MenuBarOverflow::Auto};
    UiSize size{UiSize::Sm};
    keel::Optional<keel::f32> gap{2.0f};
    keel::Optional<Padding> padding{keel::kNullOpt};
    StateColor background{};
    Border border{};
    bool disabled{false};
};

/// RAII scope returned by `guikit::MenuBar(...)`.
/// Hosts top-level menus with hover-scrubbing, keyboard Left/Right switching, `Spacer`, and `Separator`.
class [[nodiscard]] MenuBarScope : public ContainerScope {
public:
    Response response{};

    MenuBarScope() noexcept : ContainerScope(nullptr, nullptr) {}
    ~MenuBarScope();

    MenuBarScope(const MenuBarScope&) = delete;
    MenuBarScope& operator=(const MenuBarScope&) = delete;

    MenuBarScope(MenuBarScope&& other) noexcept;
    MenuBarScope& operator=(MenuBarScope&& other) noexcept;

    /// Adds a top-level menu trigger and returns an RAII `MenuScope` (`if (auto file = mb.Menu("File")) { ... }`).
    [[nodiscard]] MenuScope Menu(
        UiText label,
        ContextMenuOptions menuOpts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Adds a top-level menu trigger backed by a declarative `ContextMenuItem` array (supporting `children` submenus).
    ContextMenuResponse Menu(
        UiText label,
        keel::ArrayRef<ContextMenuItem> items,
        ContextMenuOptions menuOpts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Adds an elastic spacer pushing subsequent widgets/badges to the trailing edge of the MenuBar.
    void Spacer(keel::f32 flex = 1.0f, keel::SourceLocation loc = keel::SourceLocation::current());

    /// Adds a fixed horizontal gap in logical dp.
    void Gap(keel::f32 dp = 8.0f, keel::SourceLocation loc = keel::SourceLocation::current());

    /// Adds a subtle vertical divider line between menu groups or trailing widgets.
    void Separator(keel::f32 ratio = 0.55f, keel::SourceLocation loc = keel::SourceLocation::current());

    /// Returns true if any menu in this MenuBar is currently expanded.
    [[nodiscard]] bool IsAnyMenuOpen() const noexcept;

    /// Imperatively closes any currently open menu in this MenuBar.
    void CloseMenu() noexcept;

    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

private:
    friend class detail::MenuBar;

    MenuBarScope(Context* ctx, detail::Node* node, Id barId, const MenuBarOptions& opts, Response res) noexcept;
    void FinishBarIfNeeded() noexcept;
    void RecordOverflowMenuWidth(keel::i32 idx, UiText label) noexcept;
    void EnsureOverflowSlot(const ContextMenuOptions& sampleOpts, keel::SourceLocation loc);

    struct TriggerResult {
        Id popupId{Id::Null()};
        Rect triggerRect{};
        bool isOpen{false};
    };
    TriggerResult RunMenuTrigger(UiText label, bool itemDisabled, keel::SourceLocation loc);

    Id m_barId{Id::Null()};
    MenuBarOptions m_opts{};
    keel::i32 m_menuCount{0};
    keel::i32 m_visibleLimit{1024};
    keel::i32 m_prevVisibleMenusSnapshot{0};
    keel::i32 m_horizNavRequest{0};
    keel::i32 m_activeMenuIdx{-1};
    bool m_hadOpenMenuAtStart{false};
    bool m_triggerClicked{false};
    bool m_openedScopeThisFrame{false};
    bool m_openSlotClosedByChild{false};
    bool m_overflowEmitted{false};
    bool m_prevHasOverflowSnapshot{false};
    bool m_seenSpacer{false};
    bool m_activeBar{false};
    MenuScope m_overflowMenu{};
};

/// Autonomous desktop MenuBar container.
namespace detail {

class MenuBar {
public:
    [[nodiscard]] static MenuBarScope Open(
        Context& ctx,
        MenuBarOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
};

} // namespace detail

[[nodiscard]] inline MenuBarScope MenuBar(
    Context& ui,
    MenuBarOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::MenuBar::Open(ui, opts, loc);
}

} // namespace guikit
