#pragma once

#include "keel/core.h"
#include "keel/hash.h"
#include "keel/hash_map.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/static_array.h"
#include "keel/string.h"

namespace guikit {

/// Script layout direction associated with a `Locale`.
/// Note: GuiKit v1 layouts render LTR scripts natively (Latin, Cyrillic, Greek, CJK via fallback fonts);
/// `Rtl` is carried as locale metadata for forward-compatible API contracts.
enum class TextDirection : keel::u8 {
    Ltr = 0,
    Rtl = 1
};

/// Structured calendar date and clock time value (`year`, `month` [1..12], `day` [1..31], 24h clock).
struct DateTime {
    keel::i32 year{2026};
    keel::i32 month{10};  ///< Month [1..12]
    keel::i32 day{20};    ///< Day [1..31]
    keel::i32 hour{14};   ///< Hour [0..23]
    keel::i32 minute{30}; ///< Minute [0..59]
    keel::i32 second{0};  ///< Second [0..59]

    /// Returns the current local system date and time.
    [[nodiscard]] static DateTime Today() noexcept;

    [[nodiscard]] constexpr bool operator==(const DateTime&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const DateTime& dt) noexcept {
        h.add(dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
    }
};

/// Component ordering for numeric calendar dates.
enum class DateOrder : keel::u8 {
    YMD = 0, ///< ISO 8601 (`2026-12-03`)
    DMY = 1, ///< Day-Month-Year (`03.12.2026` / `03/12/2026`)
    MDY = 2  ///< Month-Day-Year (`12/03/2026`)
};

/// Regional calendar & clock formatting conventions carried by a `Locale`.
struct DateTimeFormat {
    DateOrder dateOrder{DateOrder::YMD};
    char dateSeparator{'-'};
    bool firstDayMonday{true};
    bool use24Hour{true};

    [[nodiscard]] constexpr bool operator==(const DateTimeFormat&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const DateTimeFormat& fmt) noexcept {
        h.add(fmt.dateOrder, fmt.dateSeparator, fmt.firstDayMonday, fmt.use24Hour);
    }
};

/// Regional numeric formatting conventions carried by a `Locale`.
struct NumberFormat {
    char decimalSeparator{'.'};
    char groupSeparator{'\0'}; ///< Optional integer thousands separator (`' '`, `','`, `'.'`, `'\''`, or `'\0'`)

    [[nodiscard]] constexpr bool operator==(const NumberFormat&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, NumberFormat fmt) noexcept {
        h.add(fmt.decimalSeparator, fmt.groupSeparator);
    }
};

/// CLDR cardinal plural categories used by `PluralRuleFn` and `I18nCatalog`.
enum class PluralCategory : keel::u8 {
    Zero  = 0,
    One   = 1,
    Two   = 2,
    Few   = 3,
    Many  = 4,
    Other = 5,
    Count = 6
};

/// Pure function mapping an integer count to a CLDR `PluralCategory`.
using PluralRuleFn = PluralCategory (*)(keel::i64 count) noexcept;

/// Built-in zero-dependency CLDR cardinal plural rule functions for major language families.
namespace PluralRules {

/// Germanic, Romance, Greek (`en`, `de`, `es`, `it`, `nl`, `sv`, `no`, `da`, `el`): `|n| == 1 -> One`, else `Other`.
[[nodiscard]] constexpr PluralCategory English(keel::i64 n) noexcept {
    const keel::i64 absN = (n < 0) ? -n : n;
    return (absN == 1) ? PluralCategory::One : PluralCategory::Other;
}

/// French & Brazilian Portuguese (`fr`, `pt-BR`): `|n| == 0 || |n| == 1 -> One`, else `Other`.
[[nodiscard]] constexpr PluralCategory French(keel::i64 n) noexcept {
    const keel::i64 absN = (n < 0) ? -n : n;
    return (absN == 0 || absN == 1) ? PluralCategory::One : PluralCategory::Other;
}

/// East & South Slavic (`ru`, `uk`, `be`, `sr`, `hr`, `bs`):
/// `mod10 == 1 && mod100 != 11 -> One`; `mod10 in 2..4 && mod100 not in 12..14 -> Few`; else `Many`.
[[nodiscard]] constexpr PluralCategory EastSlavic(keel::i64 n) noexcept {
    const keel::i64 absN = (n < 0) ? -n : n;
    const keel::i64 mod10 = absN % 10;
    const keel::i64 mod100 = absN % 100;
    if (mod10 == 1 && mod100 != 11) {
        return PluralCategory::One;
    }
    if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) {
        return PluralCategory::Few;
    }
    return PluralCategory::Many;
}

/// Polish (`pl`): `1 -> One`; `mod10 in 2..4 && mod100 not in 12..14 -> Few`; else `Many`.
[[nodiscard]] constexpr PluralCategory Polish(keel::i64 n) noexcept {
    const keel::i64 absN = (n < 0) ? -n : n;
    if (absN == 1) {
        return PluralCategory::One;
    }
    const keel::i64 mod10 = absN % 10;
    const keel::i64 mod100 = absN % 100;
    if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) {
        return PluralCategory::Few;
    }
    return PluralCategory::Many;
}

/// Czech & Slovak (`cs`, `sk`): `1 -> One`; `2..4 -> Few`; else `Other`.
[[nodiscard]] constexpr PluralCategory Czech(keel::i64 n) noexcept {
    const keel::i64 absN = (n < 0) ? -n : n;
    if (absN == 1) {
        return PluralCategory::One;
    }
    if (absN >= 2 && absN <= 4) {
        return PluralCategory::Few;
    }
    return PluralCategory::Other;
}

/// East Asian & Turkic (`zh`, `ja`, `ko`, `tr`, `vi`): always `Other`.
[[nodiscard]] constexpr PluralCategory Invariant(keel::i64 /*n*/) noexcept {
    return PluralCategory::Other;
}

} // namespace PluralRules

/// Centralized POD localization table for universal built-in widget verbs, placeholders, and calendar names.
/// Composite widget labels (e.g. `ImageView`, `ShellControls`, external modules) resolve through `Locale` catalogs.
struct UiStrings {
    // Select / MultiSelect / TagInput
    keel::StringRef selectPlaceholder{"Select..."};
    keel::StringRef noMatchingItems{"No matching items"};
    keel::StringRef tagInputPlaceholder{"Add tag..."};

    // TreeView
    keel::StringRef treeFilterPlaceholder{"Filter tree..."};
    keel::StringRef expandAll{"Expand"};
    keel::StringRef expandAllTooltip{"Expand all tree branches"};
    keel::StringRef collapseAll{"Collapse"};
    keel::StringRef collapseAllTooltip{"Collapse all tree branches"};

    // CommandPalette
    keel::StringRef commandPalettePlaceholder{"Type a command or search..."};
    keel::StringRef noMatchingCommands{"No matching commands"};
    keel::StringRef commandNavigate{"Navigate"};
    keel::StringRef commandExecute{"Execute"};
    keel::StringRef commandClose{"Close"};

    // DatePicker
    keel::StringRef today{"Today"};
    keel::StringRef now{"Now"};
    keel::StringRef done{"Done"};
    keel::StringRef am{"AM"};
    keel::StringRef pm{"PM"};
    /// Short time unit suffixes ordered `[hour, minute, second]`.
    keel::StaticArray<keel::StringRef, 3> timeUnitsShort{{"h", "m", "s"}};
    keel::StaticArray<keel::StringRef, 12> months{{
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    }};
    /// Short weekday headers ordered `[Sunday .. Saturday]`.
    keel::StaticArray<keel::StringRef, 7> weekdaysShort{{
        "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"
    }};

    // Universal Editing & Dialog Verbs (InputField, TextArea, CodeEditor, Markdown)
    keel::StringRef cut{"Cut"};
    keel::StringRef copy{"Copy"};
    keel::StringRef copied{"Copied"};
    keel::StringRef paste{"Paste"};
    keel::StringRef selectAll{"Select All"};
    keel::StringRef undo{"Undo"};
    keel::StringRef redo{"Redo"};
    keel::StringRef clear{"Clear"};
    keel::StringRef ok{"OK"};
    keel::StringRef cancel{"Cancel"};
    keel::StringRef findPlaceholder{"Find..."};
    keel::StringRef findInDocumentPlaceholder{"Find in document..."};
    keel::StringRef replacePlaceholder{"Replace..."};
    keel::StringRef replaceAll{"All"};
    keel::StringRef goToLineFormat{"Go to Line (1..{})..."};

    // Pagination
    keel::StringRef pageOfFormat{"Page {} of {}"};

    // Scene & ImageView HUD / Toolbar
    keel::StringRef fit{"Fit"};
    keel::StringRef reset{"Reset"};
    keel::StringRef flipHorizontal{"Flip H"};
    keel::StringRef flipVertical{"Flip V"};

    [[nodiscard]] static constexpr UiStrings English() noexcept { return UiStrings{}; }
    [[nodiscard]] static UiStrings Russian() noexcept;
    [[nodiscard]] static UiStrings German() noexcept;
    [[nodiscard]] static UiStrings French() noexcept;

    [[nodiscard]] constexpr bool operator==(const UiStrings&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const UiStrings& s) noexcept {
        h.add(
            s.selectPlaceholder,
            s.noMatchingItems,
            s.tagInputPlaceholder,
            s.treeFilterPlaceholder,
            s.expandAll,
            s.expandAllTooltip,
            s.collapseAll,
            s.collapseAllTooltip,
            s.commandPalettePlaceholder,
            s.noMatchingCommands,
            s.commandNavigate,
            s.commandExecute,
            s.commandClose,
            s.today,
            s.now,
            s.done,
            s.am,
            s.pm,
            s.timeUnitsShort,
            s.months,
            s.weekdaysShort,
            s.cut,
            s.copy,
            s.copied,
            s.paste,
            s.selectAll,
            s.undo,
            s.redo,
            s.clear,
            s.ok,
            s.cancel,
            s.findPlaceholder,
            s.findInDocumentPlaceholder,
            s.replacePlaceholder,
            s.replaceAll,
            s.goToLineFormat,
            s.pageOfFormat,
            s.fit,
            s.reset,
            s.flipHorizontal,
            s.flipVertical
        );
    }
};

/// Static compile-time singular translation record (`key` + optional disambiguation `context` -> `value`).
struct TranslationEntry {
    keel::StringRef key{};
    keel::StringRef value{};
    keel::StringRef context{};

    [[nodiscard]] constexpr bool operator==(const TranslationEntry&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const TranslationEntry& e) noexcept {
        h.add(e.key, e.value, e.context);
    }
};

/// CLDR plural form strings for a single pluralized message key (`other` serves as universal fallback).
struct PluralForms {
    keel::StringRef zero{};
    keel::StringRef one{};
    keel::StringRef two{};
    keel::StringRef few{};
    keel::StringRef many{};
    keel::StringRef other{};

    [[nodiscard]] constexpr keel::StringRef Resolve(PluralCategory category) const noexcept {
        switch (category) {
            case PluralCategory::Zero:  if (!zero.empty())  return zero;  break;
            case PluralCategory::One:   if (!one.empty())   return one;   break;
            case PluralCategory::Two:   if (!two.empty())   return two;   break;
            case PluralCategory::Few:   if (!few.empty())   return few;   break;
            case PluralCategory::Many:  if (!many.empty())  return many;  break;
            case PluralCategory::Other: if (!other.empty()) return other; break;
            case PluralCategory::Count: break;
        }
        if (!other.empty()) return other;
        if (!many.empty())  return many;
        if (!few.empty())   return few;
        if (!one.empty())   return one;
        if (!two.empty())   return two;
        return zero;
    }

    [[nodiscard]] constexpr bool Empty() const noexcept {
        return zero.empty() && one.empty() && two.empty() && few.empty() && many.empty() && other.empty();
    }

    [[nodiscard]] constexpr bool operator==(const PluralForms&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const PluralForms& f) noexcept {
        h.add(f.zero, f.one, f.two, f.few, f.many, f.other);
    }
};

/// Static compile-time pluralized translation record.
struct PluralEntry {
    keel::StringRef key{};
    PluralForms forms{};
    keel::StringRef context{};

    [[nodiscard]] constexpr bool operator==(const PluralEntry&) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const PluralEntry& e) noexcept {
        h.add(e.key, e.forms, e.context);
    }
};

namespace detail {

struct FormatPlaceholderInfo {
    bool valid{true};
    keel::u64 positionalMask{0u};
    keel::u32 autoCount{0u};
};

[[nodiscard]] constexpr FormatPlaceholderInfo AnalyzeFormatPlaceholders(keel::StringRef str) noexcept {
    FormatPlaceholderInfo info{};
    keel::usize i = 0u;
    while (i < str.size()) {
        const char c = str[i];
        if (c == '{') {
            if (i + 1u < str.size() && str[i + 1u] == '{') {
                i += 2u;
                continue;
            }
            const keel::usize start = i + 1u;
            keel::usize close = start;
            while (close < str.size() && str[close] != '}') {
                if (str[close] == '{') {
                    info.valid = false;
                    return info;
                }
                ++close;
            }
            if (close >= str.size()) {
                info.valid = false;
                return info;
            }
            const keel::StringRef inner = str.substr(start, close - start);
            if (inner.empty() || inner[0] == ':') {
                ++info.autoCount;
            } else if (inner[0] >= '0' && inner[0] <= '9') {
                keel::u32 idx = 0u;
                keel::usize p = 0u;
                while (p < inner.size() && inner[p] >= '0' && inner[p] <= '9') {
                    idx = idx * 10u + keel::as<keel::u32>(inner[p] - '0');
                    if (idx >= 64u) {
                        info.valid = false;
                        return info;
                    }
                    ++p;
                }
                if (p == inner.size() || inner[p] == ':') {
                    info.positionalMask |= (keel::u64{1u} << idx);
                } else {
                    info.valid = false;
                    return info;
                }
            }
            i = close + 1u;
        } else if (c == '}') {
            if (i + 1u < str.size() && str[i + 1u] == '}') {
                i += 2u;
                continue;
            }
            info.valid = false;
            return info;
        } else {
            ++i;
        }
    }
    if (info.autoCount > 0u && info.positionalMask != 0u) {
        info.valid = false;
    }
    return info;
}

struct PluralPlaceholderSummary {
    bool valid{true};
    keel::u64 positionalMask{0u};
    keel::u32 maxAutoCount{0u};
};

[[nodiscard]] constexpr PluralPlaceholderSummary AnalyzePluralFormsPlaceholders(const PluralForms& forms) noexcept {
    PluralPlaceholderSummary sum{};
    const keel::StringRef all[6] = {forms.zero, forms.one, forms.two, forms.few, forms.many, forms.other};
    for (const keel::StringRef s : all) {
        if (s.empty()) {
            continue;
        }
        const FormatPlaceholderInfo fi = AnalyzeFormatPlaceholders(s);
        if (!fi.valid) {
            sum.valid = false;
            return sum;
        }
        if ((fi.autoCount > 0u && sum.positionalMask != 0u) ||
            (fi.positionalMask != 0u && sum.maxAutoCount > 0u)) {
            sum.valid = false;
            return sum;
        }
        sum.positionalMask |= fi.positionalMask;
        if (fi.autoCount > sum.maxAutoCount) {
            sum.maxAutoCount = fi.autoCount;
        }
    }
    return sum;
}

} // namespace detail

/// Compile-time validator checking that a static singular catalog has non-empty keys/values,
/// syntactically balanced format placeholders, and zero duplicate `(context, key)` entries.
[[nodiscard]] constexpr bool ValidateCatalogSchema(keel::ArrayRef<TranslationEntry> entries) noexcept {
    for (keel::usize i = 0u; i < entries.size(); ++i) {
        if (entries[i].key.empty() || entries[i].value.empty()) {
            return false;
        }
        if (!detail::AnalyzeFormatPlaceholders(entries[i].value).valid) {
            return false;
        }
        for (keel::usize j = i + 1u; j < entries.size(); ++j) {
            if (entries[i].key == entries[j].key && entries[i].context == entries[j].context) {
                return false;
            }
        }
    }
    return true;
}

/// Compile-time validator checking that `target` matches `reference` in length, ordering, `(context, key)` pairs,
/// and format placeholder arity (`{0}`, `{1}`, `{}`), with non-empty translated values.
[[nodiscard]] constexpr bool ValidateCatalogParity(
    keel::ArrayRef<TranslationEntry> reference,
    keel::ArrayRef<TranslationEntry> target
) noexcept {
    if (reference.size() != target.size()) {
        return false;
    }
    for (keel::usize i = 0u; i < reference.size(); ++i) {
        if (reference[i].key != target[i].key ||
            reference[i].context != target[i].context ||
            target[i].value.empty()) {
            return false;
        }
        const detail::FormatPlaceholderInfo refFmt = detail::AnalyzeFormatPlaceholders(reference[i].value);
        const detail::FormatPlaceholderInfo tgtFmt = detail::AnalyzeFormatPlaceholders(target[i].value);
        if (!refFmt.valid || !tgtFmt.valid ||
            tgtFmt.positionalMask != refFmt.positionalMask ||
            tgtFmt.autoCount != refFmt.autoCount) {
            return false;
        }
    }
    return true;
}

/// Compile-time validator checking that a static plural catalog has non-empty keys/forms,
/// syntactically balanced format placeholders, and zero duplicate `(context, key)` entries.
[[nodiscard]] constexpr bool ValidatePluralCatalogSchema(keel::ArrayRef<PluralEntry> entries) noexcept {
    for (keel::usize i = 0u; i < entries.size(); ++i) {
        if (entries[i].key.empty() || entries[i].forms.Empty()) {
            return false;
        }
        if (!detail::AnalyzePluralFormsPlaceholders(entries[i].forms).valid) {
            return false;
        }
        for (keel::usize j = i + 1u; j < entries.size(); ++j) {
            if (entries[i].key == entries[j].key && entries[i].context == entries[j].context) {
                return false;
            }
        }
    }
    return true;
}

/// Compile-time validator checking that `target` plural catalog matches `reference` in length, ordering, `(context, key)`,
/// and compatible format placeholder bounds across all CLDR plural forms.
[[nodiscard]] constexpr bool ValidatePluralCatalogParity(
    keel::ArrayRef<PluralEntry> reference,
    keel::ArrayRef<PluralEntry> target
) noexcept {
    if (reference.size() != target.size()) {
        return false;
    }
    for (keel::usize i = 0u; i < reference.size(); ++i) {
        if (reference[i].key != target[i].key ||
            reference[i].context != target[i].context ||
            target[i].forms.Empty()) {
            return false;
        }
        const detail::PluralPlaceholderSummary refSum = detail::AnalyzePluralFormsPlaceholders(reference[i].forms);
        const detail::PluralPlaceholderSummary tgtSum = detail::AnalyzePluralFormsPlaceholders(target[i].forms);
        if (!refSum.valid || !tgtSum.valid ||
            (tgtSum.positionalMask & ~refSum.positionalMask) != 0u ||
            tgtSum.maxAutoCount > refSum.maxAutoCount) {
            return false;
        }
        if ((refSum.positionalMask != 0u && tgtSum.maxAutoCount > 0u) ||
            (refSum.maxAutoCount > 0u && tgtSum.positionalMask != 0u)) {
            return false;
        }
    }
    return true;
}

/// O(1) translation catalog supporting zero-allocation `constexpr` tables, runtime owned entries,
/// nested/flat UTF-8 JSON loading (including plural objects and `"ctx|key"` contexts), and fallback chains.
class I18nCatalog {
public:
    I18nCatalog() noexcept = default;
    explicit I18nCatalog(
        keel::ArrayRef<TranslationEntry> staticEntries,
        keel::ArrayRef<PluralEntry> staticPlurals = {},
        keel::Optional<const I18nCatalog&> fallback = keel::kNullOpt
    );

    /// Replaces the non-owning static translation slices (zero string copies; entries must outlive this catalog).
    void SetStaticEntries(
        keel::ArrayRef<TranslationEntry> entries,
        keel::ArrayRef<PluralEntry> plurals = {}
    );

    /// Inserts or updates a runtime owned singular translation entry.
    void Set(keel::StringRef key, keel::StringRef value, keel::StringRef context = {});

    /// Inserts or updates a runtime owned pluralized translation entry.
    void SetPlural(keel::StringRef key, const PluralForms& forms, keel::StringRef context = {});

    /// Parses a UTF-8 JSON object into runtime owned entries:
    /// - Flat or nested string values (`{"menu": {"open": "Open"}}` -> key `"menu.open"`),
    /// - Context-qualified keys (`"menu|Open": "Открыть"` -> context `"menu"`, key `"Open"`),
    /// - Plural objects (`{"files": {"one": "{0} file", "other": "{0} files"}}`).
    /// Returns `true` on valid JSON object syntax; existing entries not overwritten remain intact.
    bool LoadJson(keel::StringRef jsonText);

    /// Clears all runtime owned entries (keeps optional `fallback` pointer unless cleared separately).
    void Clear() noexcept;

    /// Attaches an optional fallback catalog queried when a key is absent in this catalog.
    void SetFallback(keel::Optional<const I18nCatalog&> fallback = keel::kNullOpt) noexcept;
    [[nodiscard]] keel::Optional<const I18nCatalog&> GetFallback() const noexcept {
        return m_fallback ? keel::Optional<const I18nCatalog&>(*m_fallback) : keel::kNullOpt;
    }

    /// Monotonically increasing revision bumped on any mutation (enables automatic UI invalidation).
    [[nodiscard]] keel::u64 GetRevision() const noexcept;

    /// Looks up a singular translation in this catalog (and its fallback chain), or `keel::kNullOpt` if missing.
    [[nodiscard]] keel::Optional<keel::StringRef> Find(
        keel::StringRef key,
        keel::StringRef context = {}
    ) const noexcept;

    /// Looks up a pluralized translation form for `count` using `rule`, falling back to singular `Find(...)`.
    [[nodiscard]] keel::Optional<keel::StringRef> FindPlural(
        keel::StringRef key,
        keel::i64 count,
        PluralRuleFn rule,
        keel::StringRef context = {}
    ) const noexcept;

    [[nodiscard]] keel::usize SingularCount() const noexcept;
    [[nodiscard]] keel::usize PluralCount() const noexcept;

private:
    struct CatalogKeyRef {
        keel::StringRef context{};
        keel::StringRef key{};

        [[nodiscard]] constexpr bool operator==(const CatalogKeyRef&) const noexcept = default;

        template <typename H>
        constexpr void keel_hash(H& h) const noexcept {
            h.add(context, key);
        }
    };

    struct OwnedCatalogKey {
        keel::String context;
        keel::String key;

        [[nodiscard]] bool operator==(const OwnedCatalogKey& other) const noexcept {
            return context.as_ref() == other.context.as_ref() && key.as_ref() == other.key.as_ref();
        }
    };

    struct OwnedKeyHash {
        [[nodiscard]] keel::u64 operator()(const OwnedCatalogKey& k) const noexcept {
            return keel::hash_args(k.context.as_ref(), k.key.as_ref());
        }
        [[nodiscard]] keel::u64 operator()(CatalogKeyRef k) const noexcept {
            return keel::hash_args(k.context, k.key);
        }
    };

    struct OwnedKeyEqual {
        [[nodiscard]] bool operator()(const OwnedCatalogKey& a, const OwnedCatalogKey& b) const noexcept {
            return a == b;
        }
        [[nodiscard]] bool operator()(const OwnedCatalogKey& a, CatalogKeyRef b) const noexcept {
            return a.context.as_ref() == b.context && a.key.as_ref() == b.key;
        }
    };

    struct OwnedPluralForms {
        keel::String zero;
        keel::String one;
        keel::String two;
        keel::String few;
        keel::String many;
        keel::String other;

        [[nodiscard]] PluralForms AsForms() const noexcept {
            return PluralForms{
                .zero  = zero.as_ref(),
                .one   = one.as_ref(),
                .two   = two.as_ref(),
                .few   = few.as_ref(),
                .many  = many.as_ref(),
                .other = other.as_ref()
            };
        }
    };

    [[nodiscard]] keel::Optional<keel::StringRef> FindDepth(
        keel::StringRef key,
        keel::StringRef context,
        keel::u32 depth
    ) const noexcept;

    [[nodiscard]] keel::Optional<keel::StringRef> FindPluralDepth(
        keel::StringRef key,
        keel::i64 count,
        PluralRuleFn rule,
        keel::StringRef context,
        keel::u32 depth
    ) const noexcept;

    keel::ArrayRef<PluralEntry> m_staticPlurals{};
    keel::HashMap<CatalogKeyRef, keel::StringRef> m_staticMap;
    keel::HashMap<CatalogKeyRef, keel::usize> m_staticPluralMap;

    keel::HashMap<OwnedCatalogKey, keel::String, OwnedKeyHash, OwnedKeyEqual> m_ownedMap;
    keel::HashMap<OwnedCatalogKey, OwnedPluralForms, OwnedKeyHash, OwnedKeyEqual> m_ownedPluralMap;

    const I18nCatalog* m_fallback{nullptr};
    keel::u64 m_revision{1u};
};

/// Curated built-in locales shipping zero-dependency `UiStrings`, regional formats, plural rules,
/// and composite widget catalogs (`"guikit.*"`), covered out-of-the-box by GuiKit's embedded Roboto font.
enum class BuiltinLocale : keel::u8 {
    English = 0, ///< `en-US` (English, `.` decimal, `MM/DD/YYYY`, Sunday first, 24h)
    Russian = 1, ///< `ru-RU` (Русский, `,` decimal, `DD.MM.YYYY`, Monday first, East Slavic plurals)
    German  = 2, ///< `de-DE` (Deutsch, `,` decimal, `DD.MM.YYYY`, Monday first)
    French  = 3, ///< `fr-FR` (Français, `,` decimal, `DD/MM/YYYY`, Monday first, French plurals)
    Count   = 4
};

/// Returns the shared static built-in `"guikit.*"` widget catalog for `locale`.
[[nodiscard]] const I18nCatalog& GetBuiltinCatalog(BuiltinLocale locale) noexcept;

/// Complete localization bundle inherited through `Context` and `ui.Zone({.locale = ...})`:
/// combines language metadata, `NumberFormat`, `DateTimeFormat`, CLDR `PluralRuleFn`, `UiStrings`,
/// an optional application `I18nCatalog`, and the framework's built-in `"guikit.*"` fallback catalog.
struct Locale {
    keel::FixedString<16> tag{"en-US"};
    keel::FixedString<32> displayName{"English"};
    TextDirection direction{TextDirection::Ltr};
    NumberFormat number{};
    DateTimeFormat dateTime{};
    PluralRuleFn pluralRule{&PluralRules::English};
    UiStrings strings{};
    keel::Optional<const I18nCatalog&> catalog{keel::kNullOpt};        ///< Optional user/application catalog (queried first)
    keel::Optional<const I18nCatalog&> builtinCatalog{keel::kNullOpt}; ///< Optional framework catalog for `"guikit.*"` keys (queried second)

    [[nodiscard]] static Locale English(keel::Optional<const I18nCatalog&> appCatalog = keel::kNullOpt) noexcept;
    [[nodiscard]] static Locale Russian(keel::Optional<const I18nCatalog&> appCatalog = keel::kNullOpt) noexcept;
    [[nodiscard]] static Locale German(keel::Optional<const I18nCatalog&> appCatalog = keel::kNullOpt) noexcept;
    [[nodiscard]] static Locale French(keel::Optional<const I18nCatalog&> appCatalog = keel::kNullOpt) noexcept;
    [[nodiscard]] static Locale FromBuiltin(BuiltinLocale id, keel::Optional<const I18nCatalog&> appCatalog = keel::kNullOpt) noexcept;
    /// Resolves the closest built-in `Locale` from a BCP-47 / POSIX tag (e.g. `"ru"`, `"ru-RU"`, `"de_DE.UTF-8"`, `"fr-CA"`),
    /// defaulting to `Locale::English(appCatalog)` when unrecognized.
    [[nodiscard]] static Locale FromTag(keel::StringRef localeTag, keel::Optional<const I18nCatalog&> appCatalog = keel::kNullOpt) noexcept;

    /// Computes a lightweight fingerprint covering tag, regional formats, strings, and active catalog revisions.
    [[nodiscard]] keel::u64 Fingerprint() const noexcept;

    /// Resolves a singular message from `catalog` -> `builtinCatalog`, or `fallback` when absent.
    [[nodiscard]] keel::StringRef TranslateOr(
        keel::StringRef key,
        keel::StringRef fallback,
        keel::StringRef context = {}
    ) const noexcept;

    /// Resolves a pluralized message template for `count` from `catalog` -> `builtinCatalog`, or `fallback` when absent.
    [[nodiscard]] keel::StringRef TranslatePluralOr(
        keel::StringRef key,
        keel::i64 count,
        keel::StringRef fallback,
        keel::StringRef context = {}
    ) const noexcept;

    template <typename H>
    friend void keel_hash(H& h, const Locale& l) noexcept {
        h.add(l.Fingerprint());
    }
};

/// Queries the host OS / browser preferred UI locale tag in normalized BCP-47 form (e.g. `"ru-RU"`, `"en-US"`),
/// or `keel::kNullOpt` when unavailable. Zero link-time OS library dependencies.
[[nodiscard]] keel::Optional<keel::FixedString<32>> QueryOsLocaleTag() noexcept;

/// Post-processes a formatted numeric buffer in-place by replacing ASCII decimal points (`digit.digit`)
/// with `nf.decimalSeparator`. Safe on strings containing trailing/leading units (e.g. `"-6.5 dB"` -> `"-6,5 dB"`).
void ApplyNumberFormatInPlace(char* buf, keel::usize len, const NumberFormat& nf) noexcept;

/// Formats a floating-point number with `decimals` fractional digits and optional `nf.decimalSeparator` / `groupSeparator`.
[[nodiscard]] keel::usize FormatLocalizedNumber(
    char* outBuf,
    keel::usize bufCap,
    keel::f64 value,
    keel::i32 decimals,
    const NumberFormat& nf
) noexcept;

/// Formats a calendar date and/or clock time into `outBuf` honoring `dtf` (`DateOrder`, `dateSeparator`, `use24Hour`).
[[nodiscard]] keel::usize FormatLocalizedDateTime(
    char* outBuf,
    keel::usize bufCap,
    keel::i32 year,
    keel::i32 month,
    keel::i32 day,
    keel::i32 hour,
    keel::i32 minute,
    keel::i32 second,
    bool includeDate,
    bool includeTime,
    bool includeSeconds,
    const DateTimeFormat& dtf,
    keel::StringRef amLabel = "AM",
    keel::StringRef pmLabel = "PM"
) noexcept;

} // namespace guikit
