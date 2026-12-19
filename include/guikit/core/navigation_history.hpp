#pragma once

#include "keel/array.h"
#include "keel/core.h"
#include "keel/string.h"
#include "keel/utf8.h"

namespace guikit {

/// Reusable browser/Explorer-style navigation history combining a linear Back/Forward stack
/// and a deduplicated Most-Recently-Used (MRU) list for address-bar history dropdowns.
class NavigationHistory {
public:
    static constexpr keel::usize kDefaultMaxStack = 64u;
    static constexpr keel::usize kDefaultMaxRecent = 20u;

    explicit NavigationHistory(
        keel::usize maxStack = kDefaultMaxStack,
        keel::usize maxRecent = kDefaultMaxRecent
    ) noexcept
        : m_maxStack(maxStack > 0u ? maxStack : 1u)
        , m_maxRecent(maxRecent > 0u ? maxRecent : 1u)
    {}

    /// Records navigating to `location`: updates Back/Forward stack (truncating forward entries
    /// unless `location` is already the current entry) and moves `location` to the top of MRU.
    void Visit(keel::StringRef location) {
        if (location.empty()) {
            return;
        }
        RecordRecent(location);

        if (!m_stack.empty() && m_stack[m_cursor].as_ref() == location) {
            return;
        }

        if (!m_stack.empty()) {
            while (m_stack.size() > m_cursor + 1u) {
                m_stack.pop_back();
            }
        }

        m_stack.push_back(keel::String::from(location));
        if (m_stack.size() > m_maxStack) {
            const keel::usize drop = m_stack.size() - m_maxStack;
            for (keel::usize i = drop; i < m_stack.size(); ++i) {
                m_stack[i - drop] = keel::move(m_stack[i]);
            }
            for (keel::usize i = 0u; i < drop; ++i) {
                m_stack.pop_back();
            }
        }
        m_cursor = m_stack.size() - 1u;
    }

    [[nodiscard]] bool CanGoBack() const noexcept {
        return !m_stack.empty() && m_cursor > 0u;
    }

    [[nodiscard]] bool CanGoForward() const noexcept {
        return !m_stack.empty() && (m_cursor + 1u) < m_stack.size();
    }

    /// Moves backward one step in the linear stack and returns the new active location (or empty).
    [[nodiscard]] keel::StringRef GoBack() noexcept {
        if (!CanGoBack()) {
            return {};
        }
        --m_cursor;
        return m_stack[m_cursor].as_ref();
    }

    /// Moves forward one step in the linear stack and returns the new active location (or empty).
    [[nodiscard]] keel::StringRef GoForward() noexcept {
        if (!CanGoForward()) {
            return {};
        }
        ++m_cursor;
        return m_stack[m_cursor].as_ref();
    }

    [[nodiscard]] keel::StringRef Current() const noexcept {
        if (m_stack.empty() || m_cursor >= m_stack.size()) {
            return {};
        }
        return m_stack[m_cursor].as_ref();
    }

    /// Returns the deduplicated MRU list (most recent first).
    [[nodiscard]] keel::ArrayRef<keel::String> Recent() const noexcept {
        return m_recent.as_ref();
    }

    /// Replaces the MRU list (e.g. when restoring persisted session state), deduplicating entries.
    void SetRecent(keel::ArrayRef<keel::String> items) {
        m_recent.clear();
        for (keel::usize i = 0u; i < items.size() && m_recent.size() < m_maxRecent; ++i) {
            const keel::StringRef s = items[i].as_ref();
            if (s.empty()) {
                continue;
            }
            bool dup = false;
            for (keel::usize j = 0u; j < m_recent.size(); ++j) {
                if (m_recent[j].as_ref() == s) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                m_recent.push_back(keel::String::from(s));
            }
        }
        if (!m_stack.empty() && m_cursor < m_stack.size()) {
            RecordRecent(m_stack[m_cursor].as_ref());
        }
        ++m_recentRev;
    }

    /// Removes all matching entries (case-insensitive) from the MRU list. Returns true if anything was removed.
    bool RemoveRecent(keel::StringRef location) {
        if (location.empty()) {
            return false;
        }
        bool removed = false;
        keel::usize writeIdx = 0u;
        for (keel::usize i = 0u; i < m_recent.size(); ++i) {
            if (m_recent[i].as_ref() == location ||
                keel::ascii_equals_ignore_case(m_recent[i].as_ref(), location)) {
                removed = true;
            } else {
                if (writeIdx != i) {
                    m_recent[writeIdx] = keel::move(m_recent[i]);
                }
                ++writeIdx;
            }
        }
        while (m_recent.size() > writeIdx) {
            m_recent.pop_back();
        }
        if (removed) {
            ++m_recentRev;
        }
        return removed;
    }

    /// Monotonically incremented whenever the MRU list changes.
    [[nodiscard]] keel::u64 RecentRevision() const noexcept {
        return m_recentRev;
    }

    void Clear() {
        m_stack.clear();
        m_recent.clear();
        m_cursor = 0u;
        ++m_recentRev;
    }

    /// Inserts or promotes `location` to the front of the MRU list without altering the Back/Forward stack.
    void RecordRecent(keel::StringRef location) {
        if (location.empty()) {
            return;
        }
        if (!m_recent.empty() && m_recent[0u].as_ref() == location) {
            return;
        }

        keel::usize existing = m_recent.size();
        for (keel::usize i = 0u; i < m_recent.size(); ++i) {
            if (m_recent[i].as_ref() == location) {
                existing = i;
                break;
            }
        }

        if (existing < m_recent.size()) {
            keel::String moved = keel::move(m_recent[existing]);
            for (keel::usize i = existing; i > 0u; --i) {
                m_recent[i] = keel::move(m_recent[i - 1u]);
            }
            m_recent[0u] = keel::move(moved);
        } else {
            if (m_recent.size() < m_maxRecent) {
                m_recent.push_back(keel::String{});
            }
            for (keel::usize i = m_recent.size() - 1u; i > 0u; --i) {
                m_recent[i] = keel::move(m_recent[i - 1u]);
            }
            m_recent[0u] = keel::String::from(location);
        }
        ++m_recentRev;
    }

private:
    keel::usize m_maxStack = kDefaultMaxStack;
    keel::usize m_maxRecent = kDefaultMaxRecent;
    keel::Array<keel::String> m_stack{};
    keel::usize m_cursor = 0u;
    keel::Array<keel::String> m_recent{};
    keel::u64 m_recentRev = 0u;
};

} // namespace guikit
