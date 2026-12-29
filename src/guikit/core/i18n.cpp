#include "guikit/core/i18n.hpp"

#include "keel/format.h"
#include "keel/hash.h"
#include "keel/json.h"
#include "keel/math.h"
#include "keel/number.h"
#include "keel/sysinfo.h"
#include "keel/time.h"

namespace guikit {

DateTime DateTime::Today() noexcept {
    const keel::CalendarTime now = keel::local_time();
    return DateTime{
        .year   = now.year,
        .month  = now.month,
        .day    = now.day,
        .hour   = now.hour,
        .minute = now.minute,
        .second = now.second
    };
}

namespace {

void SplitInlineContextKey(
    keel::StringRef rawKey,
    keel::StringRef& outContext,
    keel::StringRef& outKey
) noexcept {
    const keel::usize barPos = rawKey.find('|');
    if (barPos != keel::StringRef::npos && barPos > 0u && (barPos + 1u) < rawKey.size()) {
        outContext = rawKey.substr(0u, barPos);
        outKey = rawKey.substr(barPos + 1u);
    } else {
        outContext = {};
        outKey = rawKey;
    }
}

[[nodiscard]] bool IsPluralFieldName(keel::StringRef name, PluralCategory& outCat) noexcept {
    if (name == "zero")  { outCat = PluralCategory::Zero;  return true; }
    if (name == "one")   { outCat = PluralCategory::One;   return true; }
    if (name == "two")   { outCat = PluralCategory::Two;   return true; }
    if (name == "few")   { outCat = PluralCategory::Few;   return true; }
    if (name == "many")  { outCat = PluralCategory::Many;  return true; }
    if (name == "other") { outCat = PluralCategory::Other; return true; }
    return false;
}

[[nodiscard]] bool TryExtractPluralObject(keel::json::ObjectView obj, PluralForms& outForms) noexcept {
    if (obj.empty()) {
        return false;
    }
    outForms = {};
    for (const keel::json::MemberView member : obj) {
        PluralCategory cat = PluralCategory::Other;
        if (!IsPluralFieldName(member.key, cat)) {
            return false;
        }
        const auto strVal = member.value.as_str();
        if (!strVal.has_value()) {
            return false;
        }
        switch (cat) {
            case PluralCategory::Zero:  outForms.zero  = *strVal; break;
            case PluralCategory::One:   outForms.one   = *strVal; break;
            case PluralCategory::Two:   outForms.two   = *strVal; break;
            case PluralCategory::Few:   outForms.few   = *strVal; break;
            case PluralCategory::Many:  outForms.many  = *strVal; break;
            case PluralCategory::Other: outForms.other = *strVal; break;
            case PluralCategory::Count: break;
        }
    }
    return !outForms.Empty();
}

void PopulateCatalogFromJsonObject(
    keel::json::ObjectView obj,
    keel::StringRef prefix,
    I18nCatalog& catalog,
    keel::u32 depth
) {
    if (depth > 16u) {
        return;
    }
    for (const keel::json::MemberView member : obj) {
        if (member.key.empty()) {
            continue;
        }
        keel::SmallString<128> fullKey;
        if (prefix.empty()) {
            fullKey.assign(member.key);
        } else {
            fullKey.reserve(prefix.size() + 1u + member.key.size());
            fullKey.append(prefix);
            fullKey.push_back('.');
            fullKey.append(member.key);
        }

        if (const auto strVal = member.value.as_str(); strVal.has_value()) {
            keel::StringRef ctxRef{};
            keel::StringRef keyRef{};
            SplitInlineContextKey(fullKey.as_ref(), ctxRef, keyRef);
            catalog.Set(keyRef, *strVal, ctxRef);
        } else if (const auto childObj = member.value.as_object(); childObj.has_value()) {
            PluralForms pForms{};
            if (TryExtractPluralObject(*childObj, pForms)) {
                keel::StringRef ctxRef{};
                keel::StringRef keyRef{};
                SplitInlineContextKey(fullKey.as_ref(), ctxRef, keyRef);
                catalog.SetPlural(keyRef, pForms, ctxRef);
            } else {
                PopulateCatalogFromJsonObject(*childObj, fullKey.as_ref(), catalog, depth + 1u);
            }
        }
    }
}

} // namespace

// ============================================================================
// I18nCatalog
// ============================================================================

I18nCatalog::I18nCatalog(
    keel::ArrayRef<TranslationEntry> staticEntries,
    keel::ArrayRef<PluralEntry> staticPlurals,
    keel::Optional<const I18nCatalog&> fallback
)
    : m_fallback(fallback ? &*fallback : nullptr) {
    SetStaticEntries(staticEntries, staticPlurals);
}

void I18nCatalog::SetStaticEntries(
    keel::ArrayRef<TranslationEntry> entries,
    keel::ArrayRef<PluralEntry> plurals
) {
    m_staticPlurals = plurals;
    m_staticMap.clear();
    m_staticPluralMap.clear();

    if (!entries.empty()) {
        m_staticMap.reserve(entries.size());
        for (const TranslationEntry& entry : entries) {
            if (!entry.key.empty()) {
                m_staticMap.put(CatalogKeyRef{entry.context, entry.key}, entry.value);
            }
        }
    }
    if (!plurals.empty()) {
        m_staticPluralMap.reserve(plurals.size());
        for (keel::usize i = 0u; i < plurals.size(); ++i) {
            if (!plurals[i].key.empty()) {
                m_staticPluralMap.put(CatalogKeyRef{plurals[i].context, plurals[i].key}, i);
            }
        }
    }
    ++m_revision;
}

void I18nCatalog::Set(keel::StringRef key, keel::StringRef value, keel::StringRef context) {
    if (key.empty()) {
        return;
    }
    if (keel::String* existing = m_ownedMap.get(CatalogKeyRef{context, key})) {
        *existing = keel::String::from(value);
        ++m_revision;
        return;
    }
    m_ownedMap.put(
        OwnedCatalogKey{.context = keel::String::from(context), .key = keel::String::from(key)},
        keel::String::from(value)
    );
    ++m_revision;
}

void I18nCatalog::SetPlural(keel::StringRef key, const PluralForms& forms, keel::StringRef context) {
    if (key.empty() || forms.Empty()) {
        return;
    }
    auto assignForms = [&](OwnedPluralForms& dst) {
        dst.zero  = keel::String::from(forms.zero);
        dst.one   = keel::String::from(forms.one);
        dst.two   = keel::String::from(forms.two);
        dst.few   = keel::String::from(forms.few);
        dst.many  = keel::String::from(forms.many);
        dst.other = keel::String::from(forms.other);
    };

    if (OwnedPluralForms* existing = m_ownedPluralMap.get(CatalogKeyRef{context, key})) {
        assignForms(*existing);
        ++m_revision;
        return;
    }
    OwnedPluralForms created{};
    assignForms(created);
    m_ownedPluralMap.put(
        OwnedCatalogKey{.context = keel::String::from(context), .key = keel::String::from(key)},
        keel::move(created)
    );
    ++m_revision;
}

bool I18nCatalog::LoadJson(keel::StringRef jsonText) {
    if (jsonText.size() >= 3u &&
        keel::as<keel::u8>(jsonText[0]) == 0xEFu &&
        keel::as<keel::u8>(jsonText[1]) == 0xBBu &&
        keel::as<keel::u8>(jsonText[2]) == 0xBFu) {
        jsonText = jsonText.substr(3u);
    }
    keel::json::ParseOptions opts{};
    opts.allow_comments = true;
    opts.allow_trailing_commas = true;
    const auto docRes = keel::json::parse(jsonText, opts);
    if (!docRes) {
        return false;
    }
    const auto rootObj = docRes->root().as_object();
    if (!rootObj.has_value()) {
        return false;
    }
    PopulateCatalogFromJsonObject(*rootObj, {}, *this, 0u);
    return true;
}

void I18nCatalog::Clear() noexcept {
    m_ownedMap.clear();
    m_ownedPluralMap.clear();
    ++m_revision;
}

void I18nCatalog::SetFallback(keel::Optional<const I18nCatalog&> fallback) noexcept {
    const I18nCatalog* fbPtr = fallback ? &*fallback : nullptr;
    if (m_fallback != fbPtr) {
        m_fallback = fbPtr;
        ++m_revision;
    }
}

keel::u64 I18nCatalog::GetRevision() const noexcept {
    keel::u64 rev = m_revision;
    const I18nCatalog* fb = m_fallback;
    for (keel::u32 depth = 0u; fb != nullptr && depth < 8u; ++depth) {
        keel::hash_append(rev, fb->m_revision);
        fb = fb->m_fallback;
    }
    return rev;
}

keel::Optional<keel::StringRef> I18nCatalog::Find(
    keel::StringRef key,
    keel::StringRef context
) const noexcept {
    return FindDepth(key, context, 0u);
}

keel::Optional<keel::StringRef> I18nCatalog::FindDepth(
    keel::StringRef key,
    keel::StringRef context,
    keel::u32 depth
) const noexcept {
    if (key.empty() || depth > 8u) {
        return keel::kNullOpt;
    }
    const CatalogKeyRef lookup{context, key};

    if (const keel::String* ownedVal = m_ownedMap.get(lookup)) {
        return ownedVal->as_ref();
    }
    if (const keel::StringRef* staticVal = m_staticMap.get(lookup)) {
        return *staticVal;
    }
    if (m_fallback != nullptr && m_fallback != this) {
        return m_fallback->FindDepth(key, context, depth + 1u);
    }
    return keel::kNullOpt;
}

keel::Optional<keel::StringRef> I18nCatalog::FindPlural(
    keel::StringRef key,
    keel::i64 count,
    PluralRuleFn rule,
    keel::StringRef context
) const noexcept {
    return FindPluralDepth(key, count, rule, context, 0u);
}

keel::Optional<keel::StringRef> I18nCatalog::FindPluralDepth(
    keel::StringRef key,
    keel::i64 count,
    PluralRuleFn rule,
    keel::StringRef context,
    keel::u32 depth
) const noexcept {
    if (key.empty() || depth > 8u) {
        return keel::kNullOpt;
    }
    const PluralCategory cat = (rule != nullptr) ? rule(count) : PluralRules::English(count);
    const CatalogKeyRef lookup{context, key};

    if (const OwnedPluralForms* ownedForms = m_ownedPluralMap.get(lookup)) {
        const keel::StringRef resolved = ownedForms->AsForms().Resolve(cat);
        if (!resolved.empty()) {
            return resolved;
        }
    }
    if (const keel::usize* staticIdx = m_staticPluralMap.get(lookup)) {
        const keel::StringRef resolved = m_staticPlurals[*staticIdx].forms.Resolve(cat);
        if (!resolved.empty()) {
            return resolved;
        }
    }

    if (const auto singular = FindDepth(key, context, 8u); singular.has_value()) {
        return singular;
    }
    if (m_fallback != nullptr && m_fallback != this) {
        return m_fallback->FindPluralDepth(key, count, rule, context, depth + 1u);
    }
    return keel::kNullOpt;
}

keel::usize I18nCatalog::SingularCount() const noexcept {
    if (m_ownedMap.empty()) {
        return m_staticMap.size();
    }
    if (m_staticMap.empty()) {
        return m_ownedMap.size();
    }
    keel::usize total = m_staticMap.size();
    for (const OwnedCatalogKey& k : m_ownedMap.keys()) {
        if (!m_staticMap.contains(CatalogKeyRef{k.context.as_ref(), k.key.as_ref()})) {
            ++total;
        }
    }
    return total;
}

keel::usize I18nCatalog::PluralCount() const noexcept {
    if (m_ownedPluralMap.empty()) {
        return m_staticPluralMap.size();
    }
    if (m_staticPluralMap.empty()) {
        return m_ownedPluralMap.size();
    }
    keel::usize total = m_staticPluralMap.size();
    for (const OwnedCatalogKey& k : m_ownedPluralMap.keys()) {
        if (!m_staticPluralMap.contains(CatalogKeyRef{k.context.as_ref(), k.key.as_ref()})) {
            ++total;
        }
    }
    return total;
}

// ============================================================================
// Locale
// ============================================================================

keel::u64 Locale::Fingerprint() const noexcept {
    constexpr keel::u64 kLocaleFingerprintSeed = keel::hash_args("guikit::Locale");
    keel::u64 h = keel::hash_args(
        kLocaleFingerprintSeed,
        tag,
        direction,
        number,
        dateTime,
        reinterpret_cast<keel::usize>(pluralRule),
        strings
    );
    if (catalog.has_value()) {
        keel::hash_append(h, &*catalog, catalog->GetRevision());
    }
    if (builtinCatalog.has_value()) {
        keel::hash_append(h, &*builtinCatalog, builtinCatalog->GetRevision());
    }
    return keel::hash_u64(h);
}

keel::StringRef Locale::TranslateOr(
    keel::StringRef key,
    keel::StringRef fallback,
    keel::StringRef context
) const noexcept {
    if (catalog.has_value()) {
        if (const auto found = catalog->Find(key, context); found.has_value()) {
            return *found;
        }
    }
    if (builtinCatalog.has_value() && (!catalog.has_value() || &*builtinCatalog != &*catalog)) {
        if (const auto found = builtinCatalog->Find(key, context); found.has_value()) {
            return *found;
        }
    }
    return fallback;
}

keel::StringRef Locale::TranslatePluralOr(
    keel::StringRef key,
    keel::i64 count,
    keel::StringRef fallback,
    keel::StringRef context
) const noexcept {
    const PluralRuleFn effRule = (pluralRule != nullptr) ? pluralRule : &PluralRules::English;
    if (catalog.has_value()) {
        if (const auto found = catalog->FindPlural(key, count, effRule, context); found.has_value()) {
            return *found;
        }
    }
    if (builtinCatalog.has_value() && (!catalog.has_value() || &*builtinCatalog != &*catalog)) {
        if (const auto found = builtinCatalog->FindPlural(key, count, effRule, context); found.has_value()) {
            return *found;
        }
    }
    return fallback;
}

// ============================================================================
// OS Locale Detection & Regional Number / Date-Time Formatting
// ============================================================================

keel::Optional<keel::FixedString<32>> QueryOsLocaleTag() noexcept {
    return keel::sys_ui_locale_bcp47();
}

void ApplyNumberFormatInPlace(char* buf, keel::usize len, const NumberFormat& nf) noexcept {
    if (!buf || len < 3u || nf.decimalSeparator == '.' || nf.decimalSeparator == '\0') {
        return;
    }
    for (keel::usize i = 1u; i + 1u < len; ++i) {
        if (buf[i] == '.' &&
            buf[i - 1u] >= '0' && buf[i - 1u] <= '9' &&
            buf[i + 1u] >= '0' && buf[i + 1u] <= '9') {
            buf[i] = nf.decimalSeparator;
        }
    }
}

keel::usize FormatLocalizedNumber(
    char* outBuf,
    keel::usize bufCap,
    keel::f64 value,
    keel::i32 decimals,
    const NumberFormat& nf
) noexcept {
    if (!outBuf || bufCap == 0u) {
        return 0u;
    }
    const keel::i32 clampedDec = keel::clamp(decimals, 0, 9);
    const keel::NumberSeparators sep{
        .decimal = (nf.decimalSeparator != '\0') ? nf.decimalSeparator : '.',
        .group   = nf.groupSeparator
    };
    const keel::usize n = keel::format_f64_grouped(value, clampedDec, sep, outBuf, bufCap - 1u);
    outBuf[n] = '\0';
    return n;
}

keel::usize FormatLocalizedDateTime(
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
    keel::StringRef amLabel,
    keel::StringRef pmLabel
) noexcept {
    if (!outBuf || bufCap == 0u) {
        return 0u;
    }
    const char sep = (dtf.dateSeparator != '\0') ? dtf.dateSeparator : '-';
    char datePart[32]{};
    keel::usize dateLen = 0u;
    if (includeDate) {
        switch (dtf.dateOrder) {
            case DateOrder::DMY:
                dateLen = keel::format_buf(datePart, sizeof(datePart), "{:02}{}{:02}{}{:04}", day, sep, month, sep, year);
                break;
            case DateOrder::MDY:
                dateLen = keel::format_buf(datePart, sizeof(datePart), "{:02}{}{:02}{}{:04}", month, sep, day, sep, year);
                break;
            case DateOrder::YMD:
            default:
                dateLen = keel::format_buf(datePart, sizeof(datePart), "{:04}{}{:02}{}{:02}", year, sep, month, sep, day);
                break;
        }
    }

    char timePart[40]{};
    keel::usize timeLen = 0u;
    if (includeTime) {
        if (dtf.use24Hour) {
            timeLen = includeSeconds
                ? keel::format_buf(timePart, sizeof(timePart), "{:02}:{:02}:{:02}", hour, minute, second)
                : keel::format_buf(timePart, sizeof(timePart), "{:02}:{:02}", hour, minute);
        } else {
            const bool isPm = (hour >= 12);
            keel::i32 h12 = hour % 12;
            if (h12 == 0) h12 = 12;
            const keel::StringRef effAm = amLabel.empty() ? keel::StringRef("AM") : amLabel;
            const keel::StringRef effPm = pmLabel.empty() ? keel::StringRef("PM") : pmLabel;
            const keel::StringRef amPm = isPm ? effPm : effAm;
            timeLen = includeSeconds
                ? keel::format_buf(timePart, sizeof(timePart), "{:02}:{:02}:{:02} {}", h12, minute, second, amPm)
                : keel::format_buf(timePart, sizeof(timePart), "{:02}:{:02} {}", h12, minute, amPm);
        }
    }

    if (includeDate && includeTime) {
        return keel::format_buf(
            outBuf, bufCap, "{} {}",
            keel::StringRef(datePart, dateLen),
            keel::StringRef(timePart, timeLen)
        );
    }
    if (includeDate) {
        return keel::format_buf(outBuf, bufCap, "{}", keel::StringRef(datePart, dateLen));
    }
    if (includeTime) {
        return keel::format_buf(outBuf, bufCap, "{}", keel::StringRef(timePart, timeLen));
    }
    outBuf[0] = '\0';
    return 0u;
}

} // namespace guikit
