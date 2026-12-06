#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"

namespace guikit {

class Context;
namespace detail { struct Node; }

/// RAII Scope guard for hierarchical layout and visual containers.
class [[nodiscard]] ContainerScope {
public:
    ContainerScope(Context* ctx, detail::Node* node) noexcept
        : m_ctx(ctx), m_node(node) {}

    ~ContainerScope();

    ContainerScope(const ContainerScope&) = delete;
    ContainerScope& operator=(const ContainerScope&) = delete;

    ContainerScope(ContainerScope&& other) noexcept
        : m_ctx(other.m_ctx), m_node(other.m_node) {
        other.m_ctx = nullptr;
        other.m_node = nullptr;
    }

    ContainerScope& operator=(ContainerScope&& other) noexcept;

    /// Explicitly closes this container scope early (safe and idempotent).
    void Close() noexcept;

    /// Evaluates to true allowing `if (auto row = guikit::Row()) { ... }` syntax.
    [[nodiscard]] explicit constexpr operator bool() const noexcept {
        return m_node != nullptr;
    }

    [[nodiscard]] detail::Node* GetNode() const noexcept {
        return m_node;
    }

    /// Returns the unique layout node ID of this container (or `Id::Null()` when inactive).
    [[nodiscard]] Id GetId() const noexcept;

    /// Returns the measured scrollable content extent of this container (`{0, 0}` if non-scrollable).
    [[nodiscard]] Vec2 GetScrollContentSize() const noexcept;

    /// Returns the container's previous-frame layout bounds in current container coordinates.
    [[nodiscard]] Rect GetBounds() const noexcept;

    /// Returns true if the pointer hovers over the container without being occluded by overlays.
    [[nodiscard]] bool IsHovered() const noexcept;

    /// Returns a passive `Response` snapshot for this container (`rect`, `hovered`, `clicked`, `rightClicked`, `doubleClicked`).
    /// Safe to query after child widgets without overwriting child active/hover state.
    [[nodiscard]] Response GetResponse() const noexcept;

    struct ResponseArrowProxy {
        Response response{};
        [[nodiscard]] const Response* operator->() const noexcept { return &response; }
    };

    /// Arrow access to this container's `Response` snapshot (`scope->rect`, `scope->hovered`, `scope->rightClicked`).
    [[nodiscard]] ResponseArrowProxy operator->() const noexcept {
        return ResponseArrowProxy{GetResponse()};
    }

protected:
    Context* m_ctx{nullptr};
    detail::Node* m_node{nullptr};
};

} // namespace guikit
