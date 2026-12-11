#pragma once

#include "guikit/core/id.hpp"
#include "guikit/input/input_types.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/small_array.h"

namespace guikit {

namespace detail {

/// Records a focusable widget owned by a specific Modal dialog for modal focus trapping.
struct ModalFocusableEntry {
    Id modalId{Id::Null()};
    Id focusableId{Id::Null()};
};

/// Active composite focus scope pushed onto `Context`'s focus-owner stack.
struct FocusScopeSpec {
    Id ownerId{Id::Null()};
    bool trapTab{false};
};

/// Records a focusable widget owned by a composite parent widget (`FocusWithin` & optional local `Tab` trap).
struct FocusOwnerEntry {
    Id ownerId{Id::Null()};
    Id focusableId{Id::Null()};
    bool trapTab{false};
};

/// Manages hover, active, keyboard focus, input modality, focus-visible semantics,
/// Tab/Shift-Tab focus traversal, composite `FocusWithin`, and modal/local focus trapping.
class FocusManager {
public:
    FocusManager() = default;
    ~FocusManager() = default;

    void BeginFrame() noexcept;
    void CommitFrame();

    void PushFocusOwner(Id ownerId, bool trapTab = false);
    void PopFocusOwner() noexcept;
    void ClearActiveFocusOwners() noexcept { m_activeFocusScopes.clear(); }

    void RegisterFocusable(Id id, bool disabled, Id activeModalId);

    /// Explicitly binds `focusableId` to composite `ownerId` in the current frame (useful when pre-focusing
    /// a deterministic child ID before the child widget itself executes).
    void BindFocusOwner(Id ownerId, Id focusableId, bool trapTab = false);

    void ClearModalFocusables(Id modalId) noexcept;

    /// Computes the next (or previous, when `reverse == true`) focusable ID within the active scope
    /// (trapped to an innermost `trapTab` focus owner or `topModalId` when applicable).
    [[nodiscard]] Id ComputeNextFocusTarget(Id topModalId, bool reverse) const noexcept;

    /// Checks whether `m_focusedId` equals `ownerId` or belongs to any focusable owned by `ownerId`.
    [[nodiscard]] bool IsFocusWithin(Id ownerId) const noexcept;

    /// Checks whether `id` was registered as focusable inside `topModalId` in the current/committed frame.
    [[nodiscard]] bool IsInsideModal(Id modalId, Id id) const noexcept;

    /// Returns true if `id` is present in the current-frame focusable list.
    [[nodiscard]] bool IsInCurrentFocusables(Id id) const noexcept;

    /// Returns true if `id` is present in the previous/committed focusable list.
    [[nodiscard]] bool IsInPrevFocusables(Id id) const noexcept;

    [[nodiscard]] Id GetHoveredId() const noexcept { return m_hoveredId; }
    void SetHoveredId(Id id) noexcept { m_hoveredId = id; }

    [[nodiscard]] Id GetActiveId() const noexcept { return m_activeId; }
    void SetActiveId(Id id) noexcept { m_activeId = id; }

    [[nodiscard]] Id GetFocusedId() const noexcept { return m_focusedId; }
    void SetFocusedId(Id id) noexcept { m_focusedId = id; }

    [[nodiscard]] InputModality GetInputModality() const noexcept { return m_inputModality; }
    void SetInputModality(InputModality modality) noexcept { m_inputModality = modality; }

    [[nodiscard]] bool IsFocusVisible() const noexcept { return m_focusVisible; }
    void SetFocusVisible(bool visible) noexcept { m_focusVisible = visible; }

    [[nodiscard]] Id GetSavedFocusBeforeModal() const noexcept { return m_savedFocusBeforeModal; }
    void SetSavedFocusBeforeModal(Id id) noexcept { m_savedFocusBeforeModal = id; }

    [[nodiscard]] keel::ArrayRef<Id> GetPrevFocusableIds() const noexcept { return m_prevFocusableIds; }
    [[nodiscard]] keel::ArrayRef<ModalFocusableEntry> GetPrevModalFocusables() const noexcept { return m_prevModalFocusables; }

private:
    Id m_hoveredId{Id::Null()};
    Id m_activeId{Id::Null()};
    Id m_focusedId{Id::Null()};
    Id m_savedFocusBeforeModal{Id::Null()};
    InputModality m_inputModality{InputModality::Pointer};
    bool m_focusVisible{false};
    keel::Array<Id> m_prevFocusableIds;
    keel::Array<Id> m_currFocusableIds;
    keel::Array<ModalFocusableEntry> m_prevModalFocusables;
    keel::Array<ModalFocusableEntry> m_currModalFocusables;
    keel::Array<FocusOwnerEntry> m_prevFocusOwners;
    keel::Array<FocusOwnerEntry> m_currFocusOwners;
    keel::Array<FocusScopeSpec> m_activeFocusScopes;
};

} // namespace detail

} // namespace guikit
