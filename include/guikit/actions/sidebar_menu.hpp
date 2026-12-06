#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/control.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {

class Context;
class ICanvas;

/// Visual presentation style for SidebarMenu items.
enum class SidebarMenuStyle : keel::u8 {
    Pill,       ///< Full rounded capsule highlight for the active item
    Indicator   ///< Subtle tinted background with a vertical accent bar on the left edge
};

/// Definition of an individual navigation item in a SidebarMenu.
struct SidebarMenuItem {
    UiText text{};                                      ///< Item label text (default role: LabelLarge)
    Icon icon{};                                        ///< Optional leading icon
    UiText badge{};                                     ///< Optional trailing badge/counter (default role: LabelSmall)
    UiText section{};                                   ///< Optional section heading above this item (used in span overload)
    UiText tooltip{};                                   ///< Optional floating tooltip (defaults to item.text when menu is collapsed)
    UiVariant variant{UiVariant::Default};              ///< Optional per-item semantic accent variant (`Default` = inherit menu variant)
    StateColor color{};                                 ///< Optional per-item custom highlight color override (empty = inherit menu color)
    bool active{false};                                 ///< Whether this item is currently selected/active
    bool disabled{false};
};

/// Configuration options for SidebarMenu widget.
struct SidebarMenuOptions {
    SidebarMenuStyle style{SidebarMenuStyle::Pill};
    bool collapsed{false};                          ///< Compact icon-only rail mode (hides text, badges, and section titles)
    UiVariant variant{UiVariant::Default};          ///< Default semantic highlight variant for active items (`Default` = theme Primary)
    StateColor color{};                             ///< Optional custom highlight color override for active items
    keel::Optional<keel::f32> gap{4.0f};            ///< Vertical gap between consecutive menu items
    keel::f32 sectionGap{8.0f};                     ///< Extra top spacing before a non-first Section header
    AxisSize width{};                               ///< Horizontal sizing policy (`Auto` -> `Stretch` when expanded, `Fit` when collapsed, or fixed `dp`)
    Border border{};                                ///< Optional item border / corner rounding radius override
    UiSize size{UiSize::Md};                        ///< Component size scale
    bool disabled{false};
};

/// RAII scope for building a SidebarMenu declaratively with sections, options, actions, toggles, separators, and spacers.
class [[nodiscard]] SidebarMenuScope : public ContainerScope {
public:
    Response response{};

    SidebarMenuScope() noexcept : ContainerScope(nullptr, nullptr) {}
    SidebarMenuScope(Context* ctx, detail::Node* node, Response res, const SidebarMenuOptions& opts) noexcept
        : ContainerScope(ctx, node), response(res), m_opts(opts) {}

    /// Adds a section header (with automatic top spacing when preceded by other items).
    void Section(
        UiText title,
        bool separator = true,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Adds a stateless clickable navigation/command action item and returns its interaction Response.
    Response Action(
        const SidebarMenuItem& item,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Adds a stateful boolean toggle item bound to `active`.
    Response Toggle(
        bool& active,
        SidebarMenuItem item,
        keel::SourceLocation loc = keel::SourceLocation::current()
    ) {
        item.active = active;
        Response res = Action(item, loc);
        if (res.clicked) {
            active = !active;
            res.changed = true;
            InvalidateContext();
        }
        return res;
    }

    /// Adds a mutually exclusive navigation option bound to `selectedValue` (enum, int, size_t, etc.).
    template <typename T>
    Response Option(
        T& selectedValue,
        keel::TypeIdentity<T> itemValue,
        SidebarMenuItem item,
        keel::SourceLocation loc = keel::SourceLocation::current()
    ) {
        item.active = static_cast<bool>(selectedValue == itemValue);
        Response res = Action(item, loc);
        if (res.clicked && !(selectedValue == itemValue)) {
            selectedValue = itemValue;
            res.changed = true;
            InvalidateContext();
        }
        return res;
    }

    /// Adds a horizontal separator line between menu groups.
    void Separator(keel::f32 ratio = 0.55f, keel::SourceLocation loc = keel::SourceLocation::current());

    /// Adds a vertical expanding spacer pushing subsequent items to the bottom of the menu.
    void Spacer(keel::f32 flex = 1.0f, keel::SourceLocation loc = keel::SourceLocation::current());

    /// Adds a fixed vertical gap in logical dp.
    void Gap(keel::f32 dp = 8.0f, keel::SourceLocation loc = keel::SourceLocation::current());

    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

private:
    void InvalidateContext() noexcept;
    SidebarMenuOptions m_opts{};
};

/// Autonomous SidebarMenu widget logic (scope opening, span execution, item measuring, and rendering).
namespace detail {

class SidebarMenu {
public:
    /// Opens an immediate-mode RAII scope for adding Section(), Item(), Separator(), and Spacer().
    [[nodiscard]] static SidebarMenuScope Open(
        Context& ctx,
        const SidebarMenuOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Primary immediate-mode span entry point (renders all items and updates activeIndex on selection).
    static Response Run(
        Context& ctx,
        keel::i32& activeIndex,
        keel::ArrayRef<SidebarMenuItem> items,
        const SidebarMenuOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Renders a single standalone SidebarMenuItem inside the current container.
    static Response Item(
        Context& ctx,
        const SidebarMenuItem& item,
        const SidebarMenuOptions& menuOpts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Measures intrinsic dimensions of a single sidebar menu item.
    static Vec2 MeasureItem(
        const SidebarMenuItem& item,
        const SidebarMenuOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme
    );
    static Vec2 MeasureItem(
        const SidebarMenuItem& item,
        const SidebarMenuOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr
    );

    /// Renders a single sidebar menu item according to style, active selection, hover, and disabled state.
    static void RenderItem(
        ICanvas& canvas,
        Rect bounds,
        const SidebarMenuItem& item,
        const SidebarMenuOptions& opts,
        UiSize size,
        bool hovered,
        bool pressed,
        bool disabled,
        const UiTheme& theme,
        bool focused = false
    );
};

} // namespace detail

[[nodiscard]] inline SidebarMenuScope SidebarMenu(
    Context& ui,
    SidebarMenuOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::SidebarMenu::Open(ui, opts, loc);
}

template <keel::IndexLike IndexT>
    requires (!keel::IsConst<IndexT>)
Response SidebarMenu(
    Context& ui,
    IndexT& activeIndex,
    keel::ArrayRef<SidebarMenuItem> items,
    SidebarMenuOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    keel::i32 idx = keel::as<keel::i32>(activeIndex);
    Response r = detail::SidebarMenu::Run(ui, idx, items, opts, loc);
    if (r.changed && idx >= 0) activeIndex = keel::from_index<IndexT>(idx);
    return r;
}

} // namespace guikit
