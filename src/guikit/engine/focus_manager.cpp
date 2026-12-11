#include "guikit/engine/focus_manager.hpp"

namespace guikit::detail {

namespace {

[[nodiscard]] bool ContainsId(keel::ArrayRef<Id> list, Id target) noexcept {
    for (const Id& id : list) {
        if (id == target) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] keel::usize FindIdIndex(keel::ArrayRef<Id> list, Id target) noexcept {
    for (keel::usize i = 0; i < list.size(); ++i) {
        if (list[i] == target) {
            return i;
        }
    }
    return keel::kInvalidIndex;
}

template <typename T, typename Pred>
void EraseIf(keel::Array<T>& arr, Pred&& pred) noexcept {
    keel::usize writeIdx = 0;
    for (keel::usize i = 0; i < arr.size(); ++i) {
        if (!pred(arr[i])) {
            if (writeIdx != i) {
                arr[writeIdx] = keel::move(arr[i]);
            }
            ++writeIdx;
        }
    }
    arr.resize(writeIdx);
}

} // namespace

void FocusManager::BeginFrame() noexcept {
    m_currFocusableIds.clear();
    m_currModalFocusables.clear();
    m_currFocusOwners.clear();
    m_activeFocusScopes.clear();
}

void FocusManager::CommitFrame() {
    m_prevFocusableIds = keel::move(m_currFocusableIds);
    m_currFocusableIds.clear();
    m_prevModalFocusables = keel::move(m_currModalFocusables);
    m_currModalFocusables.clear();
    m_prevFocusOwners = keel::move(m_currFocusOwners);
    m_currFocusOwners.clear();
    m_activeFocusScopes.clear();
}

void FocusManager::PushFocusOwner(Id ownerId, bool trapTab) {
    m_activeFocusScopes.push_back(FocusScopeSpec{.ownerId = ownerId, .trapTab = trapTab});
}

void FocusManager::PopFocusOwner() noexcept {
    if (!m_activeFocusScopes.empty()) {
        m_activeFocusScopes.pop_back();
    }
}

void FocusManager::BindFocusOwner(Id ownerId, Id focusableId, bool trapTab) {
    if (!ownerId.IsValid() || !focusableId.IsValid()) return;
    for (auto& entry : m_currFocusOwners) {
        if (entry.ownerId == ownerId && entry.focusableId == focusableId) {
            entry.trapTab = entry.trapTab || trapTab;
            return;
        }
    }
    m_currFocusOwners.push_back(FocusOwnerEntry{ownerId, focusableId, trapTab});
}

void FocusManager::RegisterFocusable(Id id, bool disabled, Id activeModalId) {
    if (!id.IsValid() || disabled) return;
    if (!ContainsId(m_currFocusableIds, id)) {
        m_currFocusableIds.push_back(id);
    }
    for (const FocusScopeSpec& scope : m_activeFocusScopes) {
        BindFocusOwner(scope.ownerId, id, scope.trapTab);
    }
    if (activeModalId.IsValid()) {
        for (const auto& entry : m_currModalFocusables) {
            if (entry.modalId == activeModalId && entry.focusableId == id) {
                return;
            }
        }
        m_currModalFocusables.push_back(ModalFocusableEntry{activeModalId, id});
    }
}

void FocusManager::ClearModalFocusables(Id modalId) noexcept {
    if (!modalId.IsValid()) {
        m_currModalFocusables.clear();
        m_prevModalFocusables.clear();
        return;
    }
    EraseIf(m_currModalFocusables, [modalId](const ModalFocusableEntry& e) { return e.modalId == modalId; });
    EraseIf(m_prevModalFocusables, [modalId](const ModalFocusableEntry& e) { return e.modalId == modalId; });
}

Id FocusManager::ComputeNextFocusTarget(Id topModalId, bool reverse) const noexcept {
    // 1. Check if the currently focused widget is inside a local Tab-trapping composite scope
    //    (honoring topModalId when a modal is active above background scopes).
    if (m_focusedId.IsValid() && (!topModalId.IsValid() || IsInsideModal(topModalId, m_focusedId))) {
        Id trapOwnerId = Id::Null();
        for (keel::usize i = m_prevFocusOwners.size(); i > 0u; --i) {
            const FocusOwnerEntry& e = m_prevFocusOwners[i - 1u];
            if (e.focusableId == m_focusedId && e.trapTab && e.ownerId.IsValid()) {
                trapOwnerId = e.ownerId;
                break;
            }
        }
        if (trapOwnerId.IsValid()) {
            keel::SmallArray<Id, 32> trappedFocusables;
            for (const FocusOwnerEntry& e : m_prevFocusOwners) {
                if (e.ownerId == trapOwnerId && (!topModalId.IsValid() || IsInsideModal(topModalId, e.focusableId))) {
                    if (!ContainsId(keel::ArrayRef<Id>(trappedFocusables.data(), trappedFocusables.size()), e.focusableId)) {
                        trappedFocusables.push_back(e.focusableId);
                    }
                }
            }
            if (!trappedFocusables.empty()) {
                const keel::ArrayRef<Id> span(trappedFocusables.data(), trappedFocusables.size());
                const keel::usize curIdx = FindIdIndex(span, m_focusedId);
                const keel::usize n = span.size();
                if (curIdx == keel::kInvalidIndex) {
                    return reverse ? span[n - 1u] : span[0u];
                }
                const keel::usize nextIdx = reverse ? ((curIdx + n - 1u) % n) : ((curIdx + 1u) % n);
                return span[nextIdx];
            }
        }
    }

    // 2. Otherwise trap to active top Modal (if any), or traverse global focusable list.
    keel::SmallArray<Id, 32> topModalFocusables;
    if (topModalId.IsValid()) {
        for (const auto& entry : m_prevModalFocusables) {
            if (entry.modalId == topModalId) {
                topModalFocusables.push_back(entry.focusableId);
            }
        }
    }
    const keel::ArrayRef<Id> activeFocusables = !topModalFocusables.empty()
        ? keel::ArrayRef<Id>(topModalFocusables.data(), topModalFocusables.size())
        : keel::ArrayRef<Id>(m_prevFocusableIds.data(), m_prevFocusableIds.size());
    if (activeFocusables.empty()) {
        return Id::Null();
    }

    const keel::usize curIdx = FindIdIndex(activeFocusables, m_focusedId);
    if (curIdx == keel::kInvalidIndex) {
        return reverse ? activeFocusables[activeFocusables.size() - 1u] : activeFocusables[0u];
    }
    const keel::usize n = activeFocusables.size();
    const keel::usize nextIdx = reverse ? ((curIdx + n - 1u) % n) : ((curIdx + 1u) % n);
    return activeFocusables[nextIdx];
}

bool FocusManager::IsFocusWithin(Id ownerId) const noexcept {
    if (!ownerId.IsValid() || !m_focusedId.IsValid()) {
        return false;
    }
    if (m_focusedId == ownerId) {
        return true;
    }
    for (const FocusOwnerEntry& e : m_currFocusOwners) {
        if (e.ownerId == ownerId && e.focusableId == m_focusedId) {
            return true;
        }
    }
    for (const FocusOwnerEntry& e : m_prevFocusOwners) {
        if (e.ownerId == ownerId && e.focusableId == m_focusedId) {
            return true;
        }
    }
    return false;
}

bool FocusManager::IsInsideModal(Id modalId, Id id) const noexcept {
    if (!modalId.IsValid() || !id.IsValid()) return false;
    for (const auto& entry : m_currModalFocusables) {
        if (entry.modalId == modalId && entry.focusableId == id) {
            return true;
        }
    }
    for (const auto& entry : m_prevModalFocusables) {
        if (entry.modalId == modalId && entry.focusableId == id) {
            return true;
        }
    }
    return false;
}

bool FocusManager::IsInCurrentFocusables(Id id) const noexcept {
    return ContainsId(m_currFocusableIds, id);
}

bool FocusManager::IsInPrevFocusables(Id id) const noexcept {
    return ContainsId(m_prevFocusableIds, id);
}

} // namespace guikit::detail
