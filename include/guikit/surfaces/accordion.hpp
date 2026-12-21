#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/optional.h"

namespace guikit {

class Context;
class ICanvas;

/// Configuration options for an Accordion collapsible section panel.
struct AccordionOptions {
    UiText label{};                                 ///< Primary header title text
    UiText description{};                           ///< Optional secondary subtitle below header title
    Icon icon{};                                    ///< Optional vector icon before header title
    UiText badge{};                                 ///< Optional pill badge at the trailing side of the header
    UiText tooltip{};                               ///< Optional hover tooltip text for the header
    bool defaultOpen{true};                         ///< Initial open state when state is managed by Context
    bool closable{false};                           ///< Show trailing close ('x') button; sets AccordionScope::closeClicked on click without toggling open state
    UiText closeTooltip{};                          ///< Optional hover tooltip for the close button (defaults to "Close" when empty and closable is true)
    Placement chevronPlacement{Placement::Leading}; ///< Chevron position: Leading (left of label/icon) or Trailing (far right)
    keel::Optional<keel::f32> gap{keel::kNullOpt};         ///< Vertical gap between children inside expanded body (nullopt = from theme)
    keel::Optional<Padding> padding{keel::kNullOpt};   ///< Padding around expanded body children (nullopt = default top/bottom spacing)
    StateColor background{};                        ///< Per-state header backdrop color (Default = subtle surface bar, None = transparent, Surface/Primary/... = custom)
    Border border{};                                ///< Header border stroke & corner radius
    UiSize size{UiSize::Md};                        ///< Header height and typography size
    bool disabled{false};                           ///< Whether the accordion header and its children are disabled
};

/// RAII scope returned by `guikit::Accordion(...)`.
/// Evaluates to `true` (`operator bool()`) ONLY when the accordion section is expanded (`open == true`),
/// skipping execution of all child widgets inside the `if` body when collapsed.
class [[nodiscard]] AccordionScope : public ContainerScope {
public:
    Response response{};
    bool closeClicked{false}; ///< True on the frame the trailing close ('x') button was clicked

    AccordionScope() noexcept : ContainerScope(nullptr, nullptr), m_open(false) {}
    AccordionScope(Context* ctx, detail::Node* bodyNode, Response res, bool isOpen, bool isCloseClicked = false) noexcept
        : ContainerScope(ctx, bodyNode), response(res), closeClicked(isCloseClicked), m_open(isOpen) {}

    AccordionScope(AccordionScope&& other) noexcept
        : ContainerScope(keel::move(other)), response(other.response), closeClicked(other.closeClicked), m_open(other.m_open) {
        other.closeClicked = false;
        other.m_open = false;
    }

    AccordionScope& operator=(AccordionScope&& other) noexcept {
        if (this != &other) {
            ContainerScope::operator=(keel::move(other));
            response = other.response;
            closeClicked = other.closeClicked;
            m_open = other.m_open;
            other.closeClicked = false;
            other.m_open = false;
        }
        return *this;
    }

    /// Evaluates to true ONLY when the accordion section is open, skipping body execution when collapsed.
    [[nodiscard]] explicit constexpr operator bool() const noexcept {
        return m_open && m_node != nullptr;
    }

    [[nodiscard]] constexpr bool IsOpen() const noexcept { return m_open; }
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }

private:
    bool m_open{false};
};

/// Autonomous immediate-mode Accordion collapsible section container.
namespace detail {

class Accordion {
public:
    [[nodiscard]] static AccordionScope Open(
        Context& ctx,
        const AccordionOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    ) {
        return Open(ctx, nullptr, opts, loc);
    }

    [[nodiscard]] static AccordionScope Open(
        Context& ctx,
        bool* externalOpen,
        const AccordionOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    [[nodiscard]] static Vec2 MeasureHeader(
        const AccordionOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme
    ) noexcept;

    [[nodiscard]] static Rect ComputeCloseButtonRect(
        Rect bounds,
        const AccordionOptions& opts,
        UiSize size,
        const UiTheme& theme
    ) noexcept;

    static void RenderHeader(
        ICanvas& canvas,
        Rect bounds,
        const AccordionOptions& opts,
        UiSize size,
        bool open,
        bool hovered,
        bool pressed,
        bool disabled,
        const UiTheme& theme,
        bool closeHovered = false,
        bool closePressed = false
    ) noexcept;
};

} // namespace detail

[[nodiscard]] inline AccordionScope Accordion(
    Context& ui,
    AccordionOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::Accordion::Open(ui, nullptr, opts, loc);
}

[[nodiscard]] inline AccordionScope Accordion(
    Context& ui,
    keel::StringRef label,
    AccordionOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    opts.label.text = label;
    return detail::Accordion::Open(ui, nullptr, opts, loc);
}

[[nodiscard]] inline AccordionScope Accordion(
    Context& ui,
    bool& open,
    AccordionOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return detail::Accordion::Open(ui, &open, opts, loc);
}

template <typename T>
    requires requires(const T& a, const T& b) { static_cast<bool>(a == b); }
[[nodiscard]] AccordionScope Accordion(
    Context& ui,
    keel::Optional<T>& activeValue,
    keel::TypeIdentity<T> sectionValue,
    AccordionOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    bool isOpen = activeValue.has_value() && static_cast<bool>(*activeValue == sectionValue);
    auto scope = detail::Accordion::Open(ui, &isOpen, opts, loc);
    if (scope.response.changed) {
        if (isOpen) {
            activeValue = sectionValue;
        } else {
            activeValue = keel::kNullOpt;
        }
    }
    return scope;
}

template <typename T>
    requires (!keel::IsConst<T> && !keel::IsSame<keel::Decay<T>, bool> &&
              requires(const T& a, const T& b) { static_cast<bool>(a == b); })
[[nodiscard]] AccordionScope Accordion(
    Context& ui,
    T& activeValue,
    keel::TypeIdentity<T> sectionValue,
    AccordionOptions opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    bool isOpen = static_cast<bool>(activeValue == sectionValue);
    auto scope = detail::Accordion::Open(ui, &isOpen, opts, loc);
    if (scope.response.changed && isOpen) {
        activeValue = sectionValue;
    }
    return scope;
}

} // namespace guikit
