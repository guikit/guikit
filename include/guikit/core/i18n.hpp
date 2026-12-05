#pragma once

#include "keel/array.h"
#include "keel/core.h"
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
};

/// Static compile-time singular translation record (`key` + optional disambiguation `context` -> `value`).
struct TranslationEntry {
    keel::StringRef key{};
    keel::StringRef value{};
    keel::StringRef context{};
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
};

/// Static compile-time pluralized translation record.
struct PluralEntry {
    keel::StringRef key{};
    PluralForms forms{};
    keel::StringRef context{};
};

/// O(1) translation catalog supporting zero-allocation `constexpr` tables, runtime owned entries,
/// nested/flat UTF-8 JSON loading (including plural objects and `"ctx|key"` contexts), and fallback chains.
class I18nCatalog {
public:
    I18nCatalog() noexcept = default;
    explicit I18nCatalog(
        keel::ArrayRef<TranslationEntry> staticEntries,
        keel::ArrayRef<PluralEntry> staticPlurals = {},
        const I18nCatalog* fallback = nullptr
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
    void SetFallback(const I18nCatalog* fallback) noexcept;
    [[nodiscard]] const I18nCatalog* GetFallback() const noexcept { return m_fallback; }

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

    [[nodiscard]] keel::usize SingularCount() const noexcept { return m_staticMap.size() + m_ownedMap.size(); }
    [[nodiscard]] keel::usize PluralCount() const noexcept { return m_staticPluralMap.size() + m_ownedPluralMap.size(); }

private:
    struct OwnedSingular {
        keel::String key;
        keel::String context;
        keel::String value;
    };

    struct OwnedPlural {
        keel::String key;
        keel::String context;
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

    keel::ArrayRef<TranslationEntry> m_staticEntries{};
    keel::ArrayRef<PluralEntry> m_staticPlurals{};
    keel::HashMap<keel::u64, keel::usize> m_staticMap;
    keel::HashMap<keel::u64, keel::usize> m_staticPluralMap;

    keel::Array<OwnedSingular> m_ownedEntries;
    keel::Array<OwnedPlural> m_ownedPlurals;
    keel::HashMap<keel::u64, keel::usize> m_ownedMap;
    keel::HashMap<keel::u64, keel::usize> m_ownedPluralMap;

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
    const I18nCatalog* catalog{nullptr};        ///< Optional user/application catalog (queried first)
    const I18nCatalog* builtinCatalog{nullptr}; ///< Optional framework catalog for `"guikit.*"` keys (queried second)

    [[nodiscard]] static Locale English(const I18nCatalog* appCatalog = nullptr) noexcept;
    [[nodiscard]] static Locale Russian(const I18nCatalog* appCatalog = nullptr) noexcept;
    [[nodiscard]] static Locale German(const I18nCatalog* appCatalog = nullptr) noexcept;
    [[nodiscard]] static Locale French(const I18nCatalog* appCatalog = nullptr) noexcept;
    [[nodiscard]] static Locale FromBuiltin(BuiltinLocale id, const I18nCatalog* appCatalog = nullptr) noexcept;
    /// Resolves the closest built-in `Locale` from a BCP-47 / POSIX tag (e.g. `"ru"`, `"ru-RU"`, `"de_DE.UTF-8"`, `"fr-CA"`),
    /// defaulting to `Locale::English(appCatalog)` when unrecognized.
    [[nodiscard]] static Locale FromTag(keel::StringRef localeTag, const I18nCatalog* appCatalog = nullptr) noexcept;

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
