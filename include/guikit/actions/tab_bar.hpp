#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/control.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sinks.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {

class Context;
class ICanvas;

/// Definition of an individual tab item.
struct TabItem {
    UiText text{};
    Icon icon{};
    UiText badge{};
    UiText tooltip{};
    UiVariant variant{UiVariant::Default};
    bool closable{false};   ///< Show an interactive close ('X') button on the trailing side of the tab
    bool disabled{false};
};

/// Response returned by TabBar::Run, extending Response with closed-tab notification.
struct TabBarResponse : Response {
    keel::Optional<keel::usize> closedIndex{keel::kNullOpt}; ///< Index of the tab whose close ('X') button was clicked this frame
};

/// Configuration options for TabBar widget.
struct TabBarOptions {
    TabBarStyle style{TabBarStyle::Underline};
    bool showSeparator{true};   ///< In Underline/Card/Folder styles: draws a 1px baseline line under tabs
    bool fullWidth{false};      ///< Stretch tabs equally to fill available container width
    bool scrollable{true};      ///< Enable horizontal scrolling with arrows when tabs overflow
    bool wrap{false};           ///< Wrap tabs onto multiple rows instead of scrolling horizontally when overflowing
    bool disabled{false};       ///< Disable interaction across the entire TabBar
    keel::Optional<keel::f32> gap{keel::kNullOpt};    ///< Gap between consecutive tab items (nullopt = from theme)
    keel::Optional<keel::f32> runGap{keel::kNullOpt}; ///< Vertical gap between wrapped tab rows when `wrap` is true (nullopt = match gap)
    keel::Optional<Padding> padding{keel::kNullOpt};   ///< Container padding around tabs (nullopt = auto based on style)
    UiSize size{UiSize::Md};                     ///< Component size scale
    UiVariant variant{UiVariant::Default};       ///< Default semantic accent variant for active tab indicator / pill (overridden by `TabItem::variant`)
    StateColor color{};                          ///< Optional custom accent color override for active tab indicator / pill
    StateColor background{};                     ///< Optional background fill color for the tab bar
    Border border{};                             ///< Optional border configuration (color, width, radius)
};

/// Compact action button options for trailing or leading controls inside `TabBarScope`.
struct TabBarActionOptions {
    UiText text{};
    UiText tooltip{};
    Icon icon{};
    UiVariant variant{UiVariant::Default};
    ButtonStyle style{ButtonStyle::Ghost};
    bool square{false};
    bool active{false};
    bool disabled{false};
    keel::Optional<UiSize> size{keel::kNullOpt}; ///< Optional size override (nullopt = inherit TabBarOptions::size)
};

class TabBarScope;
class TabContentScope;

/// RAII scope returned by `TabBarScope::Tab(...)` when declaring inline scoped tabs (`if (auto tab = bar.Tab("General")) { ... }`).
/// Evaluates to `true` strictly for the currently active tab (`O(0)` culling of inactive tab contents).
class [[nodiscard]] TabContentScope : public ContainerScope {
public:
    Response response{};
    bool closed{false}; ///< True when the user clicked the closable ('X') button on this tab

    TabContentScope() noexcept : ContainerScope(nullptr, nullptr) {}
    TabContentScope(Context* ctx, detail::Node* bodyNode, Response res, bool wasClosed = false) noexcept
        : ContainerScope(ctx, bodyNode), response(res), closed(wasClosed) {}

    TabContentScope(TabContentScope&&) noexcept = default;
    TabContentScope& operator=(TabContentScope&&) noexcept = default;

    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }
};

/// Autonomous TabBar widget logic (execution, measuring, and rendering).
namespace detail {

class TabBar {
public:
    /// Opens an RAII TabBar scope supporting `Items()`, `Action()`, and declarative `Tab("Label", {...})` panes.
    [[nodiscard]] static TabBarScope Open(
        Context& ctx,
        const TabBarOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Renders a single declarative tab inside `TabBarScope` and pushes the shared body pane when active.
    [[nodiscard]] static TabContentScope RunScopedTab(
        TabBarScope& bar,
        UiText label,
        TabItem item,
        keel::SourceLocation loc
    );

    /// Primary immediate mode entry point for TabBar widget.
    static TabBarResponse Run(
        Context& ctx,
        keel::i32& activeIndex,
        keel::ArrayRef<TabItem> tabs,
        const TabBarOptions& opts,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Renders the scrollable tab strip inside an open `TabBarScope` (baseline is owned by the outer bar).
    static TabBarResponse RunStrip(
        Context& ctx,
        keel::i32& activeIndex,
        keel::ArrayRef<TabItem> tabs,
        const TabBarOptions& opts,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Renders a compact trailing/leading action button inside an open `TabBarScope`.
    static Response ActionButton(
        Context& ctx,
        const TabBarActionOptions& opts,
        const TabBarOptions& barOpts,
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Measures intrinsic dimensions of a single tab item.
    static Vec2 MeasureTab(
        const TabItem& item,
        const TabBarOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme
    );
    static Vec2 MeasureTab(
        const TabItem& item,
        const TabBarOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr
    );

    /// Renders a single tab item according to style, selection, hover, and disabled state.
    static void RenderTab(
        ICanvas& canvas,
        Rect bounds,
        const TabItem& item,
        const TabBarOptions& opts,
        UiSize size,
        bool active,
        bool hovered,
        bool pressed,
        bool disabled,
        const UiTheme& theme,
        bool focused = false,
        bool closeHovered = false
    );
};

} // namespace detail

/// RAII scope returned by `guikit::TabBar(ui, opts)` for composing a full-width tab header
/// with a unified baseline, scrollable tab strip (`Items()`), and leading/trailing controls (`Action()`, widgets).
class [[nodiscard]] TabBarScope : public ContainerScope {
public:
    Response response{};

    TabBarScope() noexcept : ContainerScope(nullptr, nullptr) {}
    TabBarScope(Context* ctx, detail::Node* node, Response res, const TabBarOptions& opts) noexcept
        : ContainerScope(ctx, node), response(res), m_opts(opts) {}

    /// Renders the interactive tab strip inside this TabBar header, stretching to keep trailing controls pinned right.
    template <IndexLike IndexT>
        requires (!keel::IsConst<IndexT>)
    TabBarResponse Items(
        IndexT& activeIndex,
        keel::ArrayRef<TabItem> tabs,
        keel::SourceLocation loc = keel::SourceLocation::current()
    ) {
        if (!m_ctx) return TabBarResponse{};
        WidgetExecGuard guard(*m_ctx);
        keel::i32 idx = keel::as<keel::i32>(activeIndex);
        TabBarResponse r = detail::TabBar::RunStrip(*m_ctx, idx, tabs, m_opts, loc);
        if (r.changed && idx >= 0) {
            activeIndex = detail::FromIndexLike<IndexT>(idx);
        }
        return r;
    }

    /// Adds a compact trailing/leading action button (inheriting `TabBarOptions::size` and defaulting to `ButtonStyle::Ghost`).
    Response Action(
        TabBarActionOptions opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Declares a tab item and opens its content pane when active (`if (auto tab = bar.Tab("General")) { ... }`).
    [[nodiscard]] TabContentScope Tab(
        UiText label,
        TabItem item = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    ) {
        return detail::TabBar::RunScopedTab(*this, keel::move(label), keel::move(item), loc);
    }

    /// Returns the currently active tab index when using declarative `bar.Tab(...)`.
    [[nodiscard]] keel::i32 ActiveIndex() const noexcept { return m_activeTabIdx; }

    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

    /// Explicitly closes this tab bar scope early (safe and idempotent).
    void Close() noexcept {
        FinalizeScopedBar();
        ContainerScope::Close();
    }

    ~TabBarScope() noexcept {
        FinalizeScopedBar();
    }

    TabBarScope(TabBarScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , response(other.response)
        , m_opts(other.m_opts)
        , m_headerNode(other.m_headerNode)
        , m_bodyNode(other.m_bodyNode)
        , m_tabOrdinal(other.m_tabOrdinal)
        , m_activeTabIdx(other.m_activeTabIdx)
        , m_bodyEmitted(other.m_bodyEmitted)
        , m_extIndexPtr(other.m_extIndexPtr)
        , m_writeBackFn(other.m_writeBackFn) {
        other.m_headerNode = nullptr;
        other.m_bodyNode = nullptr;
        other.m_extIndexPtr = nullptr;
        other.m_writeBackFn = nullptr;
    }

    TabBarScope& operator=(TabBarScope&& other) noexcept {
        if (this != &other) {
            FinalizeScopedBar();
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            m_opts = other.m_opts;
            m_headerNode = other.m_headerNode;
            m_bodyNode = other.m_bodyNode;
            m_tabOrdinal = other.m_tabOrdinal;
            m_activeTabIdx = other.m_activeTabIdx;
            m_bodyEmitted = other.m_bodyEmitted;
            m_extIndexPtr = other.m_extIndexPtr;
            m_writeBackFn = other.m_writeBackFn;
            other.m_headerNode = nullptr;
            other.m_bodyNode = nullptr;
            other.m_extIndexPtr = nullptr;
            other.m_writeBackFn = nullptr;
        }
        return *this;
    }

    template <IndexLike IndexT>
        requires (!keel::IsConst<IndexT>)
    void BindExternalIndex(IndexT& activeIndex) noexcept {
        m_activeTabIdx = keel::as<keel::i32>(activeIndex);
        m_extIndexPtr = &activeIndex;
        m_writeBackFn = [](void* ptr, keel::i32 val) noexcept {
            if (ptr && val >= 0) {
                *static_cast<IndexT*>(ptr) = detail::FromIndexLike<IndexT>(val);
            }
        };
    }

private:
    friend class detail::TabBar;

    void PopHeaderScope() noexcept;

    void FinalizeScopedBar() noexcept {
        if (m_extIndexPtr && m_writeBackFn) {
            m_writeBackFn(m_extIndexPtr, m_activeTabIdx);
            m_extIndexPtr = nullptr;
            m_writeBackFn = nullptr;
        }
        PopHeaderScope();
    }

    TabBarOptions m_opts{};
    detail::Node* m_headerNode{nullptr};
    detail::Node* m_bodyNode{nullptr};
    keel::u32 m_tabOrdinal{0};
    keel::i32 m_activeTabIdx{0};
    bool m_bodyEmitted{false};
    void* m_extIndexPtr{nullptr};
    void (*m_writeBackFn)(void*, keel::i32) noexcept{nullptr};
};

[[nodiscard]] inline TabBarScope TabBar(
    Context& ui,
    TabBarOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::TabBar::Open(ui, opts, loc);
}

/// Opens a state-bound `TabBarScope` (`if (auto bar = guikit::TabBar(ui, activeTab, opts)) { if (auto t = bar.Tab("A")) ... }`).
template <IndexLike IndexT>
    requires (!keel::IsConst<IndexT>)
[[nodiscard]] inline TabBarScope TabBar(
    Context& ui,
    IndexT& activeIndex,
    TabBarOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    TabBarScope scope = detail::TabBar::Open(ui, opts, loc);
    scope.BindExternalIndex(activeIndex);
    return scope;
}

template <IndexLike IndexT>
    requires (!keel::IsConst<IndexT>)
TabBarResponse TabBar(
    Context& ui,
    IndexT& activeIndex,
    keel::ArrayRef<TabItem> tabs,
    TabBarOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    keel::i32 idx = keel::as<keel::i32>(activeIndex);
    TabBarResponse r = detail::TabBar::Run(ui, idx, tabs, opts, loc);
    if (r.changed && idx >= 0) activeIndex = detail::FromIndexLike<IndexT>(idx);
    return r;
}

} // namespace guikit
