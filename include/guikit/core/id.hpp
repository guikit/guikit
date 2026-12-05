#pragma once

#include "keel/core.h"
#include "keel/hash.h"
#include "keel/ref.h"

namespace guikit {

class Context;

/// 64-bit unique widget identifier generated automatically without manual string tags.
struct Id {
    keel::u64 value{0};

    constexpr Id() noexcept = default;
    constexpr explicit Id(keel::u64 inValue) noexcept : value(inValue) {}

    [[nodiscard]] static constexpr Id Null() noexcept { return Id{0}; }
    [[nodiscard]] constexpr bool IsValid() const noexcept { return value != 0; }

    [[nodiscard]] constexpr bool operator==(const Id& other) const noexcept = default;
    [[nodiscard]] constexpr bool operator<(const Id& other) const noexcept { return value < other.value; }
    [[nodiscard]] constexpr bool operator<=(const Id& other) const noexcept { return value <= other.value; }
    [[nodiscard]] constexpr bool operator>(const Id& other) const noexcept { return value > other.value; }
    [[nodiscard]] constexpr bool operator>=(const Id& other) const noexcept { return value >= other.value; }

    template <typename H>
    friend constexpr void keel_hash(H& h, Id id) noexcept {
        h.add(id.value);
    }
};

namespace detail {

[[nodiscard]] inline constexpr keel::u64 HashCallsiteWithFileHash(
    Id parentId,
    keel::u64 fileHash,
    keel::u32 line,
    keel::u32 column
) noexcept {
    keel::u64 hash = keel::kFnv1aOffsetBasis;
    if (parentId.IsValid()) {
        hash = keel::fnv1a64_int(parentId.value, hash);
    }
    hash = keel::fnv1a64_int(fileHash, hash);
    hash = keel::fnv1a64_int(keel::as<keel::u64>(line), hash);
    hash = keel::fnv1a64_int(keel::as<keel::u64>(column), hash);
    return hash;
}

[[nodiscard]] inline constexpr Id FinalizeCallsiteId(
    keel::u64 callsiteHash,
    keel::u32 occurrenceIndex
) noexcept {
    keel::u64 hash = keel::fnv1a64_int(keel::as<keel::u64>(occurrenceIndex), callsiteHash);
    if (hash == 0) {
        hash = 1;
    }
    return Id{hash};
}

} // namespace detail

/// Generates an automatic ID combining source location, occurrence index, and optional parent ID.
[[nodiscard]] inline constexpr Id MakeId(
    keel::u32 childIndex,
    keel::SourceLocation loc = keel::SourceLocation::current(),
    Id parentId = Id::Null()
) noexcept {
    const keel::u64 fileHash = keel::fnv1a64(keel::StringRef(loc.file_name()));
    const keel::u64 callsiteHash = detail::HashCallsiteWithFileHash(
        parentId, fileHash, loc.line(), loc.column()
    );
    return detail::FinalizeCallsiteId(callsiteHash, childIndex);
}

/// Transparent RAII scope guard returned by `ui.IdScope(...)` that mixes an explicit stable key
/// (string, integer, or pointer) into all descendant widget IDs without creating a layout node.
class [[nodiscard]] ScopedId {
public:
    ScopedId() noexcept = default;
    explicit ScopedId(Context* ctx) noexcept : m_ctx(ctx) {}
    ~ScopedId() noexcept;

    ScopedId(const ScopedId&) = delete;
    ScopedId& operator=(const ScopedId&) = delete;

    ScopedId(ScopedId&& other) noexcept : m_ctx(other.m_ctx) {
        other.m_ctx = nullptr;
    }

    ScopedId& operator=(ScopedId&& other) noexcept {
        if (this != &other) {
            PopIfNeeded();
            m_ctx = other.m_ctx;
            other.m_ctx = nullptr;
        }
        return *this;
    }

    explicit operator bool() const noexcept { return m_ctx != nullptr; }

private:
    void PopIfNeeded() noexcept;
    Context* m_ctx{nullptr};
};

} // namespace guikit

// Fast single-integer hash specialization for guikit::Id in keel::HashMap / keel::HashSet
template <>
struct keel::Hash<guikit::Id> {
    [[nodiscard]] constexpr keel::u64 operator()(const guikit::Id& id) const noexcept {
        return keel::hash_u64(id.value);
    }
};
