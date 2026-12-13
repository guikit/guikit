#pragma once

#include "guikit/actions/button.hpp"
#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

class Context;
class ICanvas;
struct UiTheme;

/// Preferred edge alignment of a floating `Popover` relative to its trigger `anchorRect`.
enum class PopoverPlacement : keel::u8 {
    Auto = 0,     ///< Chooses BottomStart/BottomEnd based on trigger horizontal position, flipping above if clipped
    BottomStart,  ///< Below anchor, left edges aligned
    BottomEnd,    ///< Below anchor, right edges aligned
    TopStart,     ///< Above anchor, left edges aligned
    TopEnd,       ///< Above anchor, right edges aligned
    Overlay       ///< Placed directly over anchorRect (top-left aligned), ideal for inline editors
};

/// Configuration options for a non-modal out-of-flow `Popover` portal anchored to `anchorRect`.
/// Popover does not render a surface card or style children; place a `guikit::Card(...)`, `guikit::Box(...)`, or widget inside it.
struct PopoverOptions {
    Rect anchorRect{};                                  ///< Trigger bounds in current coordinates
    PopoverPlacement placement{PopoverPlacement::Auto}; ///< Preferred placement relative to anchorRect
    keel::f32 offset{6.0f};                                 ///< Gap in logical dp between anchorRect and popover bounds
    keel::Optional<Rect> viewport{keel::kNullOpt};      ///< Explicit confining bounds (nullopt = active popup viewport)
    bool closeOnClickOutside{true};                     ///< Dismiss when clicking outside both popover content and anchorRect
    bool closeOnEscape{true};                           ///< Dismiss when pressing Escape (if no child dropdown popup is open)
    bool consumeOutsideClick{false};                    ///< If true, consumes the mouse click that closes the popover
};

/// RAII scope guard returned by `guikit::Popover(...)`.
class [[nodiscard]] PopoverScope : public ContainerScope {
public:
    Response response{};
    bool closedByUser{false}; ///< True on the frame the popover was dismissed by outside click or Escape

    PopoverScope() noexcept : ContainerScope(nullptr, nullptr) {}

    PopoverScope(
        Context* ctx,
        detail::Node* node,
        bool* openPtr,
        Response res,
        bool closed = false
    ) noexcept
        : ContainerScope(ctx, node)
        , response(res)
        , closedByUser(closed)
        , m_openPtr(openPtr)
        , m_activePopover(node != nullptr) {}

    ~PopoverScope() noexcept;

    PopoverScope(const PopoverScope&) = delete;
    PopoverScope& operator=(const PopoverScope&) = delete;

    PopoverScope(PopoverScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , response(other.response)
        , closedByUser(other.closedByUser)
        , m_openPtr(other.m_openPtr)
        , m_activePopover(other.m_activePopover) {
        other.m_openPtr = nullptr;
        other.m_activePopover = false;
    }

    PopoverScope& operator=(PopoverScope&& other) noexcept {
        if (this != &other) {
            EndPopoverIfNeeded();
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            closedByUser = other.closedByUser;
            m_openPtr = other.m_openPtr;
            m_activePopover = other.m_activePopover;
            other.m_openPtr = nullptr;
            other.m_activePopover = false;
        }
        return *this;
    }

    /// Returns the portal interaction response snapshot for this popover frame.
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

    /// Imperatively closes the popover from inside its scope (e.g. when a confirmation action is clicked).
    void Close() noexcept;

private:
    void EndPopoverIfNeeded() noexcept;

    bool* m_openPtr{nullptr};
    bool m_activePopover{false};
};

/// Out-of-flow non-modal floating portal anchored to a trigger rectangle.
namespace detail {

class Popover {
public:
    [[nodiscard]] static PopoverScope Open(
        Context& ctx,
        bool& open,
        const PopoverOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Autonomous button trigger that owns its open/anchor state in `StateStore` and opens a `PopoverScope`.
    [[nodiscard]] static PopoverScope OpenButton(
        Context& ctx,
        ButtonOptions triggerOpts,
        PopoverOptions popoverOpts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    static Vec2 Measure(
        const Node* node,
        keel::f32 availableWidth,
        ICanvas* canvas,
        const UiTheme& theme
    );

    static void Arrange(
        Node* node,
        const Rect& availableRect,
        const UiTheme& theme
    );

    /// Computes final popover bounding rect anchored to `opts.anchorRect` inside the confining viewport.
    [[nodiscard]] static Rect ResolvePopoverRect(
        const Node* node,
        keel::f32 resolvedWidth,
        keel::f32 resolvedHeight,
        const Rect& fallbackViewport
    ) noexcept;
};

} // namespace detail

[[nodiscard]] inline PopoverScope Popover(
    Context& ui,
    bool& open,
    const PopoverOptions& opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Popover::Open(ui, open, opts, loc);
}

/// Renders a trigger button and opens an attached non-modal `PopoverScope` when clicked.
/// Open state and `anchorRect` are managed autonomously in `StateStore`.
[[nodiscard]] inline PopoverScope PopoverButton(
    Context& ui,
    ButtonOptions triggerOpts,
    PopoverOptions popoverOpts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Popover::OpenButton(ui, keel::move(triggerOpts), keel::move(popoverOpts), loc);
}

template <typename TextT>
    requires (keel::IsConstructible<UiText, TextT> && !keel::IsSame<keel::RemoveCvRef<TextT>, ButtonOptions>)
[[nodiscard]] inline PopoverScope PopoverButton(
    Context& ui,
    TextT&& text,
    ButtonOptions triggerOpts = {},
    PopoverOptions popoverOpts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    triggerOpts.text = UiText(keel::forward<TextT>(text));
    return detail::Popover::OpenButton(ui, keel::move(triggerOpts), keel::move(popoverOpts), loc);
}

} // namespace guikit
