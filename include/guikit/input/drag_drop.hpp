#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/core/response.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;
struct UiTheme;

/// Spatial region of a drop target hovered by the pointer.
enum class DropZone : keel::u8 {
    None = 0,
    Inside, ///< Center/full body of target (drop into folder, container, or slot)
    Before, ///< Upper edge of target row (insert above / before item)
    After   ///< Lower edge of target row (insert below / after item)
};

/// Partitioning policy used by `BeginDropTarget` to resolve `DropZone` from pointer Y position.
enum class DropZones : keel::u8 {
    InsideOnly = 0,  ///< Entire target rectangle resolves to `DropZone::Inside`
    ReorderOnly,     ///< Upper 50% -> `DropZone::Before`, lower 50% -> `DropZone::After`
    ReorderAndInside ///< Top 25% -> `Before`, middle 50% -> `Inside`, bottom 25% -> `After`
};

/// Configuration options for `guikit::BeginDragSource`.
struct DragSourceOptions {
    Id sourceId{Id::Null()}; ///< Explicit source ID (`Null` = last interacted widget/row or enclosing container)
    Rect sourceRect{};       ///< Explicit hit bounds in current space (empty = auto-resolved from `sourceId`)
    UiText preview{};        ///< Text rendered inside the floating drag ghost pill
    Icon icon{};             ///< Optional leading icon inside the floating drag ghost pill
    keel::f32 thresholdDp{4.0f}; ///< Pointer movement threshold in `dp` before drag activates
    bool disabled{false};
};

/// Configuration options for `guikit::BeginDropTarget`.
struct DropTargetOptions {
    Rect targetRect{};                     ///< Explicit drop bounds in current space (empty = enclosing container or last item)
    DropZones zones{DropZones::InsideOnly}; ///< Spatial zone partitioning mode (`InsideOnly`, `ReorderOnly`, `ReorderAndInside`)
    bool highlight{true};                  ///< Automatically draw accent insertion line (`Before`/`After`) or outline (`Inside`)
    bool disabled{false};
};

namespace detail {
inline constexpr keel::usize kMaxDragPayloadAlignment = 16u;

struct alignas(kMaxDragPayloadAlignment) DragPayloadBlock {
    keel::u8 bytes[kMaxDragPayloadAlignment]{};
};
} // namespace detail

/// RAII scope returned by `guikit::BeginDragSource`. Evaluates to `true` while dragging from this source.
class [[nodiscard]] DragSourceScope {
public:
    constexpr DragSourceScope() noexcept = default;
    constexpr DragSourceScope(Context* ctx, bool active) noexcept
        : m_ctx(ctx), m_active(active) {}

    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_active; }
    [[nodiscard]] constexpr bool IsDragging() const noexcept { return m_active; }

    /// Attaches a trivially copyable typed payload (and optional disambiguating `tag`) to the active drag operation.
    template <typename T>
    void SetPayload(const T& value, keel::StringRef tag = {}) {
        using D = keel::Decay<T>;
        static_assert(keel::IsTriviallyCopyable<D>, "Drag-and-Drop payload type T must be trivially copyable.");
        static_assert(alignof(D) <= detail::kMaxDragPayloadAlignment, "Drag-and-Drop payload alignment must not exceed 16 bytes.");
        SetRawPayload(&value, sizeof(D), keel::type_id<D>(), tag);
    }

private:
    void SetRawPayload(const void* data, keel::usize size, keel::TypeId type, keel::StringRef tag);

    Context* m_ctx{nullptr};
    bool m_active{false};
};

/// RAII scope returned by `guikit::BeginDropTarget`. Evaluates to `true` while an active drag hovers or drops on this target.
class [[nodiscard]] DropTargetScope {
public:
    constexpr DropTargetScope() noexcept = default;
    constexpr DropTargetScope(
        Context* ctx,
        Rect frameRect,
        DropZone zone,
        bool hovered,
        bool released,
        bool highlight
    ) noexcept
        : m_ctx(ctx)
        , m_frameRect(frameRect)
        , m_zone(zone)
        , m_hovered(hovered)
        , m_released(released)
        , m_highlight(highlight) {}

    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_hovered || m_released; }
    [[nodiscard]] constexpr DropZone Zone() const noexcept { return m_zone; }
    [[nodiscard]] constexpr bool IsHovered() const noexcept { return m_hovered; }
    [[nodiscard]] constexpr bool IsReleased() const noexcept { return m_released; }

    /// Inspects the dragged payload while hovering (without requiring mouse release) and marks this target valid if matched.
    template <typename T>
    [[nodiscard]] const keel::Decay<T>* PeekPayload(keel::StringRef tag = {}) noexcept {
        using D = keel::Decay<T>;
        static_assert(keel::IsTriviallyCopyable<D>, "Drag-and-Drop payload type T must be trivially copyable.");
        static_assert(alignof(D) <= detail::kMaxDragPayloadAlignment, "Drag-and-Drop payload alignment must not exceed 16 bytes.");
        return static_cast<const D*>(PeekRawPayload(keel::type_id<D>(), sizeof(D), tag));
    }

    /// Accepts and returns the typed payload on the frame the mouse button is released over this target
    /// (while also advertising valid hover highlight & cursor before release).
    template <typename T>
    [[nodiscard]] const keel::Decay<T>* AcceptPayload(keel::StringRef tag = {}) noexcept {
        using D = keel::Decay<T>;
        static_assert(keel::IsTriviallyCopyable<D>, "Drag-and-Drop payload type T must be trivially copyable.");
        static_assert(alignof(D) <= detail::kMaxDragPayloadAlignment, "Drag-and-Drop payload alignment must not exceed 16 bytes.");
        return static_cast<const D*>(AcceptRawPayload(keel::type_id<D>(), sizeof(D), tag));
    }

    /// Explicitly marks this target invalid for the current drag (switches cursor to `NotAllowed` and suppresses highlight).
    void Reject() noexcept;

private:
    const void* PeekRawPayload(keel::TypeId expectedType, keel::usize expectedSize, keel::StringRef expectedTag) noexcept;
    const void* AcceptRawPayload(keel::TypeId expectedType, keel::usize expectedSize, keel::StringRef expectedTag) noexcept;

    Context* m_ctx{nullptr};
    Rect m_frameRect{};
    DropZone m_zone{DropZone::None};
    bool m_hovered{false};
    bool m_released{false};
    bool m_highlight{true};
};

namespace detail {

/// Internal state manager owned by `Context` for zero-STL type-safe Drag-and-Drop.
class DragDropManager {
public:
    void BeginFrame(bool leftDown, bool leftClicked, bool leftReleased, Vec2 mousePos, Vec2 pressPos) noexcept;
    void FinalizeFrame(Context& ctx);
    void Cancel() noexcept;

    [[nodiscard]] bool IsDragging() const noexcept { return m_active && !m_canceled; }
    [[nodiscard]] bool IsReleasing() const noexcept { return m_releasingThisFrame && !m_canceled; }
    [[nodiscard]] bool SuppressClickRelease() const noexcept { return m_active || m_releasingThisFrame || m_suppressReleaseClick; }

    [[nodiscard]] DragSourceScope BeginSource(Context& ctx, const DragSourceOptions& opts);
    [[nodiscard]] DropTargetScope BeginTarget(Context& ctx, const DropTargetOptions& opts);

    void SetPayload(const void* data, keel::usize size, keel::TypeId type, keel::StringRef tag);
    [[nodiscard]] const void* MatchPayload(
        keel::TypeId expectedType,
        keel::usize expectedSize,
        keel::StringRef expectedTag,
        Rect frameTargetRect,
        DropZone zone,
        bool highlight,
        bool consumeOnRelease
    ) noexcept;
    void RejectTarget() noexcept;

private:
    void ResetAll() noexcept;

    Id m_armedSourceId{Id::Null()};
    Id m_activeSourceId{Id::Null()};
    Vec2 m_pressPos{0.0f, 0.0f};
    bool m_active{false};
    bool m_releasingThisFrame{false};
    bool m_suppressReleaseClick{false};
    bool m_canceled{false};
    bool m_dropConsumed{false};

    keel::TypeId m_payloadType{};
    keel::usize m_payloadSize{0};
    bool m_hasPayload{false};
    keel::SmallArray<DragPayloadBlock, 8> m_payloadBlocks{};
    keel::SmallString<64> m_payloadTag{};
    keel::SmallString<128> m_previewText{};
    StateColor m_previewColor{};
    Icon m_previewIcon{};
    keel::SmallString<128> m_previewIconPath{};

    bool m_targetAcceptedThisFrame{false};
    bool m_targetRejectedThisFrame{false};
    bool m_hoveredHighlight{false};
    Rect m_hoveredTargetRect{};
    DropZone m_hoveredZone{DropZone::None};
    bool m_wasVisualActiveLastFrame{false};
};

} // namespace detail

/// Starts a drag source attached to the last interacted widget/row (or enclosing container).
[[nodiscard]] DragSourceScope BeginDragSource(
    Context& ui,
    const DragSourceOptions& opts = {}
);

/// Starts a drag source explicitly bound to `target` (`Button`, `TreeItem`, `TableRow`, `Tag`, `CanvasWidget`, etc.).
[[nodiscard]] DragSourceScope BeginDragSource(
    Context& ui,
    const Response& target,
    DragSourceOptions opts = {}
);

/// Starts a drop target attached to the currently open container (or explicit `opts.targetRect`).
[[nodiscard]] DropTargetScope BeginDropTarget(
    Context& ui,
    const DropTargetOptions& opts = {}
);

/// Starts a drop target explicitly bound to `target`'s rectangle (`Button`, `TreeItem`, `TableRow`, `Card`, etc.).
[[nodiscard]] DropTargetScope BeginDropTarget(
    Context& ui,
    const Response& target,
    DropTargetOptions opts = {}
);

} // namespace guikit
