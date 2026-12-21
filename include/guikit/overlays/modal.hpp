#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

class Context;
class ICanvas;
struct UiTheme;

/// Semantic skinning role of a `Modal` portal in themes that define a distinct dialog `overlayPalette` (e.g. `ThemePreset::Commander`).
enum class ModalRole : keel::u8 {
    Dialog = 0u, ///< Compact prompt / confirmation dialog; uses `UiTheme::MakeOverlayTheme()` when `overlayPalette` is set
    Window = 1u  ///< Workbench surface / inspector / shell overlay; preserves the active window theme 1:1 with standalone windows
};

/// Configuration options for the out-of-flow `Modal` overlay portal (backdrop, input/focus isolation, placement).
/// Modal does not render a surface card or style children; place a `guikit::Card(...)`, `guikit::Box(...)`, or widget inside it.
struct ModalOptions {
    keel::f32 backdropOpacity{0.55f};                        ///< Dimmed backdrop alpha (0.0..1.0) when `backdropColor` is unset
    keel::Optional<Color> backdropColor{keel::kNullOpt}; ///< Explicit backdrop fill override
    bool closeOnBackdrop{true};                          ///< Dismiss modal when clicking backdrop outside modal content
    bool closeOnEscape{true};                            ///< Dismiss modal when pressing Escape
    bool confineToParent{false};                         ///< Anchor and clip backdrop inside current parent container instead of full viewport
    Padding padding{};                                   ///< Explicit inset between backdrop bounds and modal content
    Alignment align{Alignment::Center};                  ///< Horizontal placement of child content within padded backdrop bounds
    Alignment verticalAlign{Alignment::Center};          ///< Vertical placement of child content within padded backdrop bounds
    ModalRole role{ModalRole::Dialog};                   ///< Semantic role controlling whether the theme's dialog `overlayPalette` applies
};

/// RAII scope guard returned by `guikit::Modal(...)`.
class [[nodiscard]] ModalScope : public ContainerScope {
public:
    Response response{};
    bool closedByUser{false}; ///< True on the frame the modal was dismissed via backdrop click or Escape

    ModalScope() noexcept : ContainerScope(nullptr, nullptr) {}

    ModalScope(
        Context* ctx,
        detail::Node* node,
        bool* openPtr,
        Response res,
        bool closed = false,
        bool pushedOverlayZone = false
    ) noexcept
        : ContainerScope(ctx, node)
        , response(res)
        , closedByUser(closed)
        , m_openPtr(openPtr)
        , m_activeModal(node != nullptr)
        , m_pushedOverlayZone(pushedOverlayZone) {}

    ~ModalScope() noexcept;

    ModalScope(const ModalScope&) = delete;
    ModalScope& operator=(const ModalScope&) = delete;

    ModalScope(ModalScope&& other) noexcept
        : ContainerScope(keel::move(other))
        , response(other.response)
        , closedByUser(other.closedByUser)
        , m_openPtr(other.m_openPtr)
        , m_activeModal(other.m_activeModal)
        , m_pushedOverlayZone(other.m_pushedOverlayZone) {
        other.m_openPtr = nullptr;
        other.m_activeModal = false;
        other.m_pushedOverlayZone = false;
    }

    ModalScope& operator=(ModalScope&& other) noexcept {
        if (this != &other) {
            EndModalIfNeeded();
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            closedByUser = other.closedByUser;
            m_openPtr = other.m_openPtr;
            m_activeModal = other.m_activeModal;
            m_pushedOverlayZone = other.m_pushedOverlayZone;
            other.m_openPtr = nullptr;
            other.m_activeModal = false;
            other.m_pushedOverlayZone = false;
        }
        return *this;
    }

    /// Returns the portal interaction response snapshot for this modal frame.
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

    /// Imperatively closes the modal from inside its scope (e.g. when a Confirm/Cancel button is clicked).
    void Close() noexcept;

private:
    void EndModalIfNeeded() noexcept;

    bool* m_openPtr{nullptr};
    bool m_activeModal{false};
    bool m_pushedOverlayZone{false}; ///< True when content renders inside `UiTheme::MakeOverlayTheme()` (theme has `overlayPalette`)
};

/// Out-of-flow modal overlay host with backdrop dimming and focus/input isolation.
namespace detail {

class Modal {
public:
    [[nodiscard]] static ModalScope Open(
        Context& ctx,
        bool& open,
        const ModalOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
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

    static void Render(
        const Node* node,
        ICanvas& canvas,
        const UiTheme& theme
    );

    /// Returns the backdrop rectangle in the modal's local coordinate space.
    [[nodiscard]] static Rect GetBackdropRect(const Node* node) noexcept;
};

} // namespace detail

[[nodiscard]] inline ModalScope Modal(
    Context& ui,
    bool& open,
    const ModalOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::Modal::Open(ui, open, opts, loc);
}

} // namespace guikit
