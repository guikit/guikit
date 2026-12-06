#pragma once

#include "keel/core.h"
#include "keel/ref.h"

namespace guikit {

namespace detail {
template <typename T>
struct TypeIdentityImpl {
    using Type = T;
};
} // namespace detail

/// Non-deduced context alias (`TypeIdentity<T>`) allowing mixed literal bounds/options with typed variables.
template <typename T>
using TypeIdentity = typename detail::TypeIdentityImpl<T>::Type;

/// Concept matching any integral or enum index type except `bool`.
template <typename T>
concept IndexLike = (keel::IsIntegral<keel::RemoveCvRef<T>> || keel::IsEnum<keel::RemoveCvRef<T>>) &&
                    !keel::IsSame<keel::RemoveCvRef<T>, bool>;

namespace detail {
template <typename To, typename From>
[[nodiscard]] constexpr keel::Decay<To> FromIndexLike(From val) noexcept {
    if constexpr (keel::IsEnum<keel::Decay<To>>) {
        return keel::from_underlying<keel::Decay<To>>(val);
    } else {
        return keel::as<keel::Decay<To>>(val);
    }
}
} // namespace detail

/// Concept matching any dynamic `size_t` list (`keel::Array<size_t>`, `keel::SmallArray<size_t, N>`,
/// `keel::FixedArray<size_t, N>`, or external `std::vector<size_t>`) without including STL headers.
template <typename C>
concept WritableIndexList =
    !keel::IsConst<C> &&
    requires(C& c, const C& cc, keel::usize v) {
        { c.data() } -> keel::SameAs<keel::usize*>;
        { cc.data() } -> keel::SameAs<const keel::usize*>;
        { cc.size() } -> keel::SameAs<keel::usize>;
        c.push_back(v);
        c.pop_back();
        c.clear();
    };

/// Non-owning optional mutable value binding for widget option structs (replaces raw `T*` state pointers).
/// Implicitly constructible from a mutable lvalue `T&` or `{}` / `nullptr` when unbound; rejects rvalues.
template <typename T>
class ValueSink {
public:
    constexpr ValueSink() noexcept = default;
    constexpr ValueSink(decltype(nullptr)) noexcept {}
    constexpr ValueSink(T& ref KEEL_LIFETIMEBOUND) noexcept : m_ptr(&ref) {}
    ValueSink(T&&) = delete;
    ValueSink(const T&&) = delete;

    constexpr ValueSink(const ValueSink&) noexcept = default;
    constexpr ValueSink& operator=(const ValueSink&) noexcept = default;

    [[nodiscard]] constexpr bool has_target() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_ptr != nullptr; }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return m_ptr == nullptr; }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return m_ptr != nullptr; }

    [[nodiscard]] constexpr T& get() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }
    [[nodiscard]] constexpr T value_or(T fallback) const noexcept {
        return m_ptr ? *m_ptr : fallback;
    }
    constexpr void set(const T& val) const noexcept {
        if (m_ptr) *m_ptr = val;
    }
    [[nodiscard]] constexpr T* ptr() const noexcept { return m_ptr; }
    [[nodiscard]] constexpr T& operator*() const noexcept {
        KEEL_ASSERT(m_ptr != nullptr);
        return *m_ptr;
    }

private:
    T* m_ptr{nullptr};
};

/// Non-owning type-erased mutable adapter over a dynamic `size_t` list (`MultiSelect`, `TableOptions::selectedRows`, `TextAreaOptions::breakpoints`).
class IndexListSink {
public:
    struct Ops {
        keel::MutArrayRef<keel::usize> (*view_fn)(void* obj) noexcept;
        void (*push_fn)(void* obj, keel::usize val);
        void (*erase_at_fn)(void* obj, keel::usize idx);
        void (*clear_fn)(void* obj);
    };

    constexpr IndexListSink() noexcept = default;
    constexpr IndexListSink(decltype(nullptr)) noexcept {}
    constexpr IndexListSink(const IndexListSink&) noexcept = default;
    constexpr IndexListSink& operator=(const IndexListSink&) noexcept = default;

    template <WritableIndexList C>
        requires(!keel::IsConst<C> && !keel::IsSame<keel::Decay<C>, IndexListSink>)
    constexpr IndexListSink(C& c KEEL_LIFETIMEBOUND) noexcept
        : m_obj(&c), m_ops(&ops_for<C>()) {}

    template <WritableIndexList C>
        requires(!keel::IsReference<C> && !keel::IsSame<keel::Decay<C>, IndexListSink>)
    IndexListSink(C&&) = delete;

    [[nodiscard]] constexpr bool has_target() const noexcept { return m_obj != nullptr && m_ops != nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return has_target(); }
    [[nodiscard]] constexpr bool operator==(decltype(nullptr)) const noexcept { return !has_target(); }
    [[nodiscard]] constexpr bool operator!=(decltype(nullptr)) const noexcept { return has_target(); }

    [[nodiscard]] keel::ArrayRef<keel::usize> as_ref() const noexcept {
        if (!has_target()) return {};
        const keel::MutArrayRef<keel::usize> m = m_ops->view_fn(m_obj);
        return keel::ArrayRef<keel::usize>(m.data(), m.size());
    }

    [[nodiscard]] keel::MutArrayRef<keel::usize> as_mut_ref() const noexcept {
        return has_target() ? m_ops->view_fn(m_obj) : keel::MutArrayRef<keel::usize>{};
    }

    [[nodiscard]] keel::usize size() const noexcept { return as_ref().size(); }
    [[nodiscard]] bool empty() const noexcept { return as_ref().empty(); }
    [[nodiscard]] const keel::usize* begin() const noexcept { return as_ref().begin(); }
    [[nodiscard]] const keel::usize* end() const noexcept { return as_ref().end(); }
    [[nodiscard]] keel::usize& operator[](keel::usize i) const noexcept { return as_mut_ref()[i]; }

    void push_back(keel::usize val) const {
        if (has_target()) m_ops->push_fn(m_obj, val);
    }

    void erase_at(keel::usize idx) const {
        if (has_target()) m_ops->erase_at_fn(m_obj, idx);
    }

    void clear() const {
        if (has_target()) m_ops->clear_fn(m_obj);
    }

private:
    template <WritableIndexList C>
    static const Ops& ops_for() noexcept {
        static constexpr Ops kOps{
            +[](void* obj) noexcept -> keel::MutArrayRef<keel::usize> {
                auto& c = *static_cast<C*>(obj);
                return keel::MutArrayRef<keel::usize>(c.data(), c.size());
            },
            +[](void* obj, keel::usize val) {
                auto& c = *static_cast<C*>(obj);
                if constexpr (requires(const C& cc) { cc.full(); }) {
                    if (c.full()) return;
                }
                c.push_back(val);
            },
            +[](void* obj, keel::usize idx) {
                auto& c = *static_cast<C*>(obj);
                const keel::usize n = c.size();
                if (idx >= n) return;
                keel::usize* p = c.data();
                for (keel::usize i = idx + 1; i < n; ++i) {
                    p[i - 1] = p[i];
                }
                c.pop_back();
            },
            +[](void* obj) { static_cast<C*>(obj)->clear(); },
        };
        return kOps;
    }

    void* m_obj{nullptr};
    const Ops* m_ops{nullptr};
};

} // namespace guikit
