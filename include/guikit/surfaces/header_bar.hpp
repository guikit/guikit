#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/style/ui_text.hpp"
#include "guikit/surfaces/status_bar.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

class Context;

/// Placement of Minimize / Maximize / Close window control buttons in a `HeaderBar`.
enum class WindowControlsPlacement : keel::u8 {
    Auto = 0, ///< Right on Windows/Linux, Left (traffic lights) on macOS, hidden on WebAssembly
    Right,    ///< Windows / Linux standard right-edge caption buttons
    Left,     ///< macOS-style left-edge circular window buttons
    None      ///< Do not render window control buttons
};

/// Configuration options for `guikit::HeaderBar` (Client-Side Decorations / custom window title bar).
struct HeaderBarOptions {
    UiText title{};                                       ///< Window title text (falls back to host title when empty & `showWindowTitle`)
    UiText subtitle{};                                    ///< Optional secondary subtitle / active project path
    Icon icon{};                                          ///< Optional leading application icon
    bool showWindowTitle{true};                           ///< Display host window title if `title` is empty and `bindToWindow` is true
    bool centerTitle{false};                              ///< Center title across the full bar width regardless of left/right widget widths
    keel::Optional<bool> showWindowControls{keel::kNullOpt}; ///< Render Minimize / Maximize / Close buttons (nullopt = follow `bindToWindow`)
    WindowControlsPlacement controlsPlacement{WindowControlsPlacement::Auto};
    bool bindToWindow{true};                              ///< Route actions to `Context`'s `WindowHostService` and register OS CSD drag regions
    bool allowDrag{true};                                 ///< Allow dragging the window by free space in the header bar
    bool allowDoubleClickMaximize{true};                  ///< Double-clicking free header bar space toggles maximize/restore
    keel::Optional<bool> maximizedOverride{keel::kNullOpt}; ///< Explicit maximized state override (useful for managed frames/previews)
    keel::Optional<bool> focusedOverride{keel::kNullOpt};   ///< Explicit focused state override (useful for managed frames/previews)
    keel::Optional<keel::f32> height{keel::kNullOpt};     ///< Explicit bar height in logical dp (nullopt = theme size ~36–40 dp)
    keel::Optional<keel::f32> gap{keel::kNullOpt};        ///< Horizontal gap between child widgets
    keel::Optional<Padding> padding{keel::kNullOpt};      ///< Internal horizontal/vertical padding
    StateColor background{};
    Border border{.width = 1.0f};                         ///< Bottom 1px hairline divider by default
    UiSize size{UiSize::Md};
    bool disabled{false};
    UiText centerText{};                                  ///< Optional centered context/document label rendered alongside leading `[icon] [title]`
    Icon logo{};                                          ///< Optional wide brand wordmark/logo in the leading title block (tinted with header titleColor when `Icon::Mask`)
    keel::Optional<keel::f32> logoHeight{keel::kNullOpt}; ///< Optional explicit logical height in dp for `logo` (nullopt = auto-sized to ~12–14 dp)
    keel::f32 logoAspect{0.0f};                           ///< Fallback width/height aspect ratio for `logo` when backend canvas does not probe image size
};

/// Configuration options for a chrome caption button inside a `HeaderBar` (e.g. modal `[Pop-out][Expand][Close]`).
struct CaptionButtonOptions {
    WindowControlKind kind{WindowControlKind::Custom};
    Icon icon{};
    UiText tooltip{};
    bool maximized{false};
    bool disabled{false};
};

/// RAII scope guard returned by `guikit::HeaderBar(ui, opts)`.
class [[nodiscard]] HeaderBarScope : public ContainerScope {
public:
    Response response{};
    bool minimizeClicked{false};
    bool maximizeClicked{false};
    bool closeClicked{false};

    HeaderBarScope() noexcept : ContainerScope(nullptr, nullptr) {}

    HeaderBarScope(
        Context* ctx,
        detail::Node* node,
        Response res,
        const HeaderBarOptions& opts,
        WindowControlsPlacement resolvedPlacement,
        bool maximized,
        bool focused,
        bool minClicked,
        bool maxClicked,
        bool clsClicked,
        Id minBtnId,
        Id maxBtnId,
        Id clsBtnId,
        Id titleNodeId,
        bool minHovered,
        bool minPressed,
        bool maxHovered,
        bool maxPressed,
        bool clsHovered,
        bool clsPressed
    ) noexcept
        : ContainerScope(ctx, node)
        , response(res)
        , minimizeClicked(minClicked)
        , maximizeClicked(maxClicked)
        , closeClicked(clsClicked)
        , m_opts(opts)
        , m_placement(resolvedPlacement)
        , m_maximized(maximized)
        , m_focused(focused)
        , m_minBtnId(minBtnId)
        , m_maxBtnId(maxBtnId)
        , m_clsBtnId(clsBtnId)
        , m_titleNodeId(titleNodeId)
        , m_minHovered(minHovered)
        , m_minPressed(minPressed)
        , m_maxHovered(maxHovered)
        , m_maxPressed(maxPressed)
        , m_clsHovered(clsHovered)
        , m_clsPressed(clsPressed)
        , m_activeHeader(node != nullptr) {}

    ~HeaderBarScope() noexcept {
        CloseHeaderBar();
    }

    HeaderBarScope(const HeaderBarScope&) = delete;
    HeaderBarScope& operator=(const HeaderBarScope&) = delete;

    HeaderBarScope(HeaderBarScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , response(other.response)
        , minimizeClicked(other.minimizeClicked)
        , maximizeClicked(other.maximizeClicked)
        , closeClicked(other.closeClicked)
        , m_opts(other.m_opts)
        , m_placement(other.m_placement)
        , m_maximized(other.m_maximized)
        , m_focused(other.m_focused)
        , m_minBtnId(other.m_minBtnId)
        , m_maxBtnId(other.m_maxBtnId)
        , m_clsBtnId(other.m_clsBtnId)
        , m_titleNodeId(other.m_titleNodeId)
        , m_minHovered(other.m_minHovered)
        , m_minPressed(other.m_minPressed)
        , m_maxHovered(other.m_maxHovered)
        , m_maxPressed(other.m_maxPressed)
        , m_clsHovered(other.m_clsHovered)
        , m_clsPressed(other.m_clsPressed)
        , m_captionGroupNode(other.m_captionGroupNode)
        , m_activeHeader(other.m_activeHeader) {
        other.m_captionGroupNode = nullptr;
        other.m_activeHeader = false;
    }

    HeaderBarScope& operator=(HeaderBarScope&& other) noexcept {
        if (this != &other) {
            CloseHeaderBar();
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            minimizeClicked = other.minimizeClicked;
            maximizeClicked = other.maximizeClicked;
            closeClicked = other.closeClicked;
            m_opts = other.m_opts;
            m_placement = other.m_placement;
            m_maximized = other.m_maximized;
            m_focused = other.m_focused;
            m_minBtnId = other.m_minBtnId;
            m_maxBtnId = other.m_maxBtnId;
            m_clsBtnId = other.m_clsBtnId;
            m_titleNodeId = other.m_titleNodeId;
            m_minHovered = other.m_minHovered;
            m_minPressed = other.m_minPressed;
            m_maxHovered = other.m_maxHovered;
            m_maxPressed = other.m_maxPressed;
            m_clsHovered = other.m_clsHovered;
            m_clsPressed = other.m_clsPressed;
            m_captionGroupNode = other.m_captionGroupNode;
            m_activeHeader = other.m_activeHeader;
            other.m_captionGroupNode = nullptr;
            other.m_activeHeader = false;
        }
        return *this;
    }

    /// Renders a passive non-interactive status/metadata segment inside the header bar.
    void Segment(
        const StatusItemOptions& opts,
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Adds a stateless command action button inside the header bar.
    Response Action(
        ToolButtonOptions opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Adds a stateful boolean toggle button inside the header bar.
    Response Toggle(
        bool& active,
        ToolButtonOptions opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Adds a mutually exclusive selector button inside the header bar.
    template <typename T>
    Response Option(
        T& selectedValue,
        keel::TypeIdentity<T> itemValue,
        ToolButtonOptions opts = {},
        keel::CallSite loc = keel::CallSite::current()
    ) {
        const bool isSelected = static_cast<bool>(selectedValue == itemValue);
        opts.active = isSelected;
        if (!opts.style.has_value()) {
            opts.style = isSelected ? ButtonStyle::Default : ButtonStyle::Ghost;
        }
        if (isSelected && opts.variant == UiVariant::Default && !opts.background.HasAny()) {
            opts.variant = UiVariant::Primary;
        }
        Response res = Action(keel::move(opts), loc);
        if (res.clicked && !isSelected) {
            selectedValue = itemValue;
            res.changed = true;
            InvalidateContext();
        }
        return res;
    }

    /// Inserts an elastic horizontal spacer pushing subsequent items toward the right edge.
    void Spacer(keel::f32 flex = 1.0f, keel::CallSite loc = keel::CallSite::current());

    /// Inserts a fixed horizontal gap in logical dp.
    void Gap(keel::f32 dp = 8.0f, keel::CallSite loc = keel::CallSite::current());

    /// Renders a subtle vertical hairline divider inside the header bar.
    void Separator(keel::f32 ratio = 0.55f, keel::CallSite loc = keel::CallSite::current());

    /// Renders a chrome-styled caption button (e.g. modal Pop-out / Maximize / Close) matching native titlebar buttons.
    Response CaptionButton(
        const CaptionButtonOptions& opts,
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Consumes a double-click on free caption/title space of a non-window-bound (modal/embedded) header bar.
    /// Call after emitting all header bar children so child buttons/inputs are excluded from caption hit-testing.
    [[nodiscard]] bool ConsumeCaptionDoubleClick() noexcept;

    [[nodiscard]] constexpr bool IsMaximized() const noexcept { return m_maximized; }
    [[nodiscard]] constexpr bool IsWindowFocused() const noexcept { return m_focused; }
    [[nodiscard]] Id TitleNodeId() const noexcept { return m_titleNodeId; }
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

private:
    void CloseHeaderBar() noexcept;
    void InvalidateContext() noexcept;
    [[nodiscard]] bool IsOnFreeCaptionSpace() const noexcept;

    HeaderBarOptions m_opts{};
    WindowControlsPlacement m_placement{WindowControlsPlacement::Right};
    bool m_maximized{false};
    bool m_focused{true};
    Id m_minBtnId{};
    Id m_maxBtnId{};
    Id m_clsBtnId{};
    Id m_titleNodeId{};
    bool m_minHovered{false};
    bool m_minPressed{false};
    bool m_maxHovered{false};
    bool m_maxPressed{false};
    bool m_clsHovered{false};
    bool m_clsPressed{false};
    detail::Node* m_captionGroupNode{nullptr};
    bool m_activeHeader{false};
};

namespace detail {

class HeaderBar {
public:
    [[nodiscard]] static HeaderBarScope Open(
        Context& ctx,
        const HeaderBarOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static void EmitTrailingControls(
        Context& ctx,
        const UiTheme& theme,
        const HeaderBarOptions& opts,
        WindowControlsPlacement placement,
        bool maximized,
        bool focused,
        Id minBtnId,
        Id maxBtnId,
        Id clsBtnId,
        bool minHovered,
        bool minPressed,
        bool maxHovered,
        bool maxPressed,
        bool clsHovered,
        bool clsPressed
    );
};

} // namespace detail

/// Opens a custom Client-Side Decoration (CSD) window header bar container.
[[nodiscard]] inline HeaderBarScope HeaderBar(
    Context& ui,
    HeaderBarOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::HeaderBar::Open(ui, opts, loc);
}

/// Registers an arbitrary rectangle (in current coordinate space) as a draggable window caption region.
inline void WindowDragArea(Context& ui, Rect localRect) {
    ui.RegisterWindowDragRect(localRect);
}

/// Registers a laid-out widget/container node as a draggable window caption region.
inline void WindowDragArea(Context& ui, Id nodeId) {
    ui.RegisterWindowDragNode(nodeId);
}

} // namespace guikit
