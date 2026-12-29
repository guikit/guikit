#include "guikit/core/i18n.hpp"

#include "guikit/core/locales/locale_de.hpp"
#include "guikit/core/locales/locale_en.hpp"
#include "guikit/core/locales/locale_fr.hpp"
#include "guikit/core/locales/locale_ru.hpp"
#include "keel/utf8.h"

namespace guikit {

static_assert(ValidateCatalogSchema(detail::locales::kBuiltinEn), "kBuiltinEn contains empty or duplicate keys");
static_assert(ValidateCatalogParity(detail::locales::kBuiltinEn, detail::locales::kBuiltinRu), "kBuiltinRu key set out of sync with kBuiltinEn");
static_assert(ValidateCatalogParity(detail::locales::kBuiltinEn, detail::locales::kBuiltinDe), "kBuiltinDe key set out of sync with kBuiltinEn");
static_assert(ValidateCatalogParity(detail::locales::kBuiltinEn, detail::locales::kBuiltinFr), "kBuiltinFr key set out of sync with kBuiltinEn");

namespace {

[[nodiscard]] constexpr char ToAsciiLower(char c) noexcept {
    return keel::to_ascii_lower(c);
}

[[nodiscard]] constexpr bool StartsWithLangCode(keel::StringRef tag, char c0, char c1) noexcept {
    if (tag.size() < 2u) {
        return false;
    }
    if (ToAsciiLower(tag[0]) != c0 || ToAsciiLower(tag[1]) != c1) {
        return false;
    }
    if (tag.size() == 2u) {
        return true;
    }
    const char sep = tag[2];
    return sep == '-' || sep == '_' || sep == '.';
}

} // namespace

UiStrings UiStrings::Russian() noexcept {
    return detail::locales::MakeUiStringsRu();
}

UiStrings UiStrings::German() noexcept {
    return detail::locales::MakeUiStringsDe();
}

UiStrings UiStrings::French() noexcept {
    return detail::locales::MakeUiStringsFr();
}

const I18nCatalog& GetBuiltinCatalog(BuiltinLocale locale) noexcept {
    static const I18nCatalog s_en(detail::locales::kBuiltinEn);
    static const I18nCatalog s_ru(detail::locales::kBuiltinRu, {}, s_en);
    static const I18nCatalog s_de(detail::locales::kBuiltinDe, {}, s_en);
    static const I18nCatalog s_fr(detail::locales::kBuiltinFr, {}, s_en);

    switch (locale) {
        case BuiltinLocale::Russian: return s_ru;
        case BuiltinLocale::German:  return s_de;
        case BuiltinLocale::French:  return s_fr;
        case BuiltinLocale::English:
        case BuiltinLocale::Count:
        default:                     return s_en;
    }
}

Locale Locale::English(keel::Optional<const I18nCatalog&> appCatalog) noexcept {
    return detail::locales::MakeLocaleEn(appCatalog, GetBuiltinCatalog(BuiltinLocale::English));
}

Locale Locale::Russian(keel::Optional<const I18nCatalog&> appCatalog) noexcept {
    return detail::locales::MakeLocaleRu(appCatalog, GetBuiltinCatalog(BuiltinLocale::Russian));
}

Locale Locale::German(keel::Optional<const I18nCatalog&> appCatalog) noexcept {
    return detail::locales::MakeLocaleDe(appCatalog, GetBuiltinCatalog(BuiltinLocale::German));
}

Locale Locale::French(keel::Optional<const I18nCatalog&> appCatalog) noexcept {
    return detail::locales::MakeLocaleFr(appCatalog, GetBuiltinCatalog(BuiltinLocale::French));
}

Locale Locale::FromBuiltin(BuiltinLocale id, keel::Optional<const I18nCatalog&> appCatalog) noexcept {
    switch (id) {
        case BuiltinLocale::Russian: return Russian(appCatalog);
        case BuiltinLocale::German:  return German(appCatalog);
        case BuiltinLocale::French:  return French(appCatalog);
        case BuiltinLocale::English:
        case BuiltinLocale::Count:
        default:                     return English(appCatalog);
    }
}

Locale Locale::FromTag(keel::StringRef localeTag, keel::Optional<const I18nCatalog&> appCatalog) noexcept {
    if (StartsWithLangCode(localeTag, 'r', 'u') ||
        StartsWithLangCode(localeTag, 'u', 'k') ||
        StartsWithLangCode(localeTag, 'b', 'e')) {
        return Russian(appCatalog);
    }
    if (StartsWithLangCode(localeTag, 'd', 'e')) {
        return German(appCatalog);
    }
    if (StartsWithLangCode(localeTag, 'f', 'r')) {
        return French(appCatalog);
    }
    return English(appCatalog);
}

} // namespace guikit
