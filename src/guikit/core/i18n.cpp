#include "guikit/core/i18n.hpp"

#include "keel/format.h"
#include "keel/hash.h"
#include "keel/json.h"
#include "keel/math.h"
#include "keel/number.h"
#include "keel/time.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "keel/dynlib.h"
#else
#include "keel/env.h"
#endif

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

[[nodiscard]] keel::u64 HashContextAndKey(keel::StringRef context, keel::StringRef key) noexcept {
    static constexpr keel::u64 kSepSeed = 0x9E3779B97F4A7C15ULL;
    const keel::u64 hCtx = keel::hash_bytes(context.data(), context.size(), 0u);
    return keel::hash_bytes(key.data(), key.size(), hCtx ^ kSepSeed);
}

[[nodiscard]] constexpr char ToAsciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? keel::as<char>(c + ('a' - 'A')) : c;
}

[[nodiscard]] bool StartsWithLangCode(keel::StringRef tag, char c0, char c1) noexcept {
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

[[nodiscard]] keel::u64 HashStrField(keel::StringRef s, keel::u64 seed) noexcept {
    const keel::usize len = s.size();
    seed = keel::hash_bytes(&len, sizeof(len), seed);
    return len > 0u ? keel::hash_bytes(s.data(), len, seed) : seed;
}

[[nodiscard]] keel::u64 HashUiStrings(const UiStrings& s, keel::u64 h) noexcept {
    h = HashStrField(s.selectPlaceholder, h);
    h = HashStrField(s.noMatchingItems, h);
    h = HashStrField(s.tagInputPlaceholder, h);
    h = HashStrField(s.treeFilterPlaceholder, h);
    h = HashStrField(s.expandAll, h);
    h = HashStrField(s.expandAllTooltip, h);
    h = HashStrField(s.collapseAll, h);
    h = HashStrField(s.collapseAllTooltip, h);
    h = HashStrField(s.commandPalettePlaceholder, h);
    h = HashStrField(s.noMatchingCommands, h);
    h = HashStrField(s.commandNavigate, h);
    h = HashStrField(s.commandExecute, h);
    h = HashStrField(s.commandClose, h);
    h = HashStrField(s.today, h);
    h = HashStrField(s.now, h);
    h = HashStrField(s.done, h);
    h = HashStrField(s.am, h);
    h = HashStrField(s.pm, h);
    for (const keel::StringRef u : s.timeUnitsShort) {
        h = HashStrField(u, h);
    }
    for (const keel::StringRef m : s.months) {
        h = HashStrField(m, h);
    }
    for (const keel::StringRef w : s.weekdaysShort) {
        h = HashStrField(w, h);
    }
    h = HashStrField(s.cut, h);
    h = HashStrField(s.copy, h);
    h = HashStrField(s.copied, h);
    h = HashStrField(s.paste, h);
    h = HashStrField(s.selectAll, h);
    h = HashStrField(s.undo, h);
    h = HashStrField(s.redo, h);
    h = HashStrField(s.clear, h);
    h = HashStrField(s.ok, h);
    h = HashStrField(s.cancel, h);
    h = HashStrField(s.findPlaceholder, h);
    h = HashStrField(s.findInDocumentPlaceholder, h);
    h = HashStrField(s.replacePlaceholder, h);
    h = HashStrField(s.replaceAll, h);
    h = HashStrField(s.goToLineFormat, h);
    h = HashStrField(s.pageOfFormat, h);
    h = HashStrField(s.fit, h);
    h = HashStrField(s.reset, h);
    h = HashStrField(s.flipHorizontal, h);
    h = HashStrField(s.flipVertical, h);
    return h;
}

// ============================================================================
// Built-in Static Widget Catalogs ("guikit.*")
// ============================================================================

static constexpr TranslationEntry kBuiltinEn[] = {
    {"guikit.shell.nav",                     "Nav"},
    {"guikit.shell.nav_sidebar",             "Navigation Sidebar"},
    {"guikit.shell.inspector",               "Inspector"},
    {"guikit.shell.inspector_sidebar",       "Inspector Sidebar"},
    {"guikit.shell.sidebar_expanded_cycle",  "{0}: Expanded (Click for Compact Icons, Right-click to Collapse)"},
    {"guikit.shell.sidebar_compact_cycle",   "{0}: Compact Icons (Click to Collapse, Right-click to Expand)"},
    {"guikit.shell.sidebar_collapsed_cycle", "{0}: Collapsed (Click to Expand)"},
    {"guikit.shell.sidebar_expanded_toggle", "{0}: Expanded (Click to Collapse)"},
    {"guikit.shell.sidebar_collapsed_toggle","{0}: Collapsed (Click to Expand)"},
    {"guikit.shell.bounds",                  "Bounds"},
    {"guikit.shell.bounds_tooltip",          "Show Layout Bounding Boxes (Ctrl+B)"},
    {"guikit.shell.inspect",                 "Inspect"},
    {"guikit.shell.inspect_tooltip",         "Interactive Widget Inspector (Ctrl+I)"},
    {"guikit.shell.engine",                  "Engine"},
    {"guikit.shell.engine_tooltip",          "Engine & Render Pipeline Settings"},
    {"guikit.shell.engine_pipeline",         "Engine Pipeline"},
    {"guikit.shell.command_palette",         "Command Palette"},
    {"guikit.shell.command_palette_tooltip", "Open Global Command Palette (Ctrl+K)"},
    {"guikit.shell.docked",                  "Docked"},
    {"guikit.shell.floating",                "Floating"},
    {"guikit.shell.shell_frame_tooltip",     "Application Shell Frame (Docked vs Floating)"},
    {"guikit.shell.gpu_active",              "GPU Shaders: Active"},
    {"guikit.shell.gpu_ready",               "GPU Shaders: Ready"},
    {"guikit.shell.gpu_paused",              "GPU Shaders: Paused"},
    {"guikit.shell.gpu_cpu_fallback",        "GPU Shaders: CPU Fallback"},
    {"guikit.shell.gpu_shaders",             "GPU Shaders"},
    {"guikit.shell.gpu_shaders_desc",        "Hardware shader underlays"},
    {"guikit.shell.vsync",                   "VSync"},
    {"guikit.shell.vsync_desc",              "Synchronize swap interval"},
    {"guikit.shell.reactive_sleep",          "Reactive Loop"},
    {"guikit.shell.reactive_sleep_desc",     "Idle sleep at 0% CPU"},
    {"guikit.shell.dirty_rects",             "Dirty-Rect Raster"},
    {"guikit.shell.dirty_rects_desc_on",     "Disjoint partial redraws"},
    {"guikit.shell.dirty_rects_desc_off",    "CPU framebuffer only (GPU swapchain)"},
    {"guikit.shell.live_resize",             "Live Window Resize"},
    {"guikit.shell.live_resize_desc",        "Reflow while dragging edge"},
    {"guikit.shell.custom_title_bar",        "Custom HeaderBar"},
    {"guikit.shell.csd_unavailable",         "Unavailable on this platform"},
    {"guikit.shell.csd_required",            "Required by compositor (CSD-only)"},
    {"guikit.shell.csd_desc",                "Client-Side Decorations (CSD)"},
    {"guikit.shell.idle_heartbeat",          "Idle Heartbeat"},
    {"guikit.shell.typography",              "Text Rendering"},
    {"guikit.shell.font_smoothing",          "Smoothing"},
    {"guikit.shell.font_hinting",            "Hinting"},
    {"guikit.shell.gamma_blending",          "Gamma Blending"},
    {"guikit.shell.gamma_blending_desc",     "Linear sRGB text compositing"},
    {"guikit.shell.contrast",                "Contrast"},
    {"guikit.shell.stem_darkening",          "Stem Darkening"},

    {"guikit.image_view.histogram_wl",       "Histogram & Window/Level"},
    {"guikit.image_view.hist_tooltip",       "Drag left/right markers for black/white points, center band for level, double-click to reset"},
    {"guikit.image_view.view_mode",          "View Mode"},
    {"guikit.image_view.ch_rgb",             "Full RGB Composite"},
    {"guikit.image_view.ch_red",             "Isolate Red Channel"},
    {"guikit.image_view.ch_green",           "Isolate Green Channel"},
    {"guikit.image_view.ch_blue",            "Isolate Blue Channel"},
    {"guikit.image_view.ch_lum",             "Isolate Luminance"},
    {"guikit.image_view.window_w",           "W (Window)"},
    {"guikit.image_view.level_l",            "L (Level)"},
    {"guikit.image_view.gamma",              "Gamma"},
    {"guikit.image_view.invert",             "Invert"},
    {"guikit.image_view.reset_wl",           "Reset W/L"},
    {"guikit.image_view.colormap",           "Colormap"},
    {"guikit.image_view.colormap_hint",      "Select an isolated channel to apply Colormap"},
    {"guikit.image_view.auto_window",        "Auto Window"},
    {"guikit.image_view.black",              "Black"},
    {"guikit.image_view.white",              "White"},
    {"guikit.image_view.all",                "All"},
    {"guikit.image_view.off",                "Off"},
    {"guikit.image_view.medium",             "Medium"},
    {"guikit.image_view.strong",             "Strong"},
    {"guikit.image_view.auto_wb",            "Auto White Balance (Per-Channel R/G/B)"},
    {"guikit.image_view.transform_view",     "Transform & View"},
    {"guikit.image_view.rotate",             "Rotate"}
};

static constexpr TranslationEntry kBuiltinRu[] = {
    {"guikit.shell.nav",                     "Нав"},
    {"guikit.shell.nav_sidebar",             "Панель навигации"},
    {"guikit.shell.inspector",               "Инспектор"},
    {"guikit.shell.inspector_sidebar",       "Панель инспектора"},
    {"guikit.shell.sidebar_expanded_cycle",  "{0}: Развёрнута (ЛКМ — иконки, ПКМ — скрыть)"},
    {"guikit.shell.sidebar_compact_cycle",   "{0}: Иконки (ЛКМ — скрыть, ПКМ — развернуть)"},
    {"guikit.shell.sidebar_collapsed_cycle", "{0}: Скрыта (ЛКМ — развернуть)"},
    {"guikit.shell.sidebar_expanded_toggle", "{0}: Развёрнута (ЛКМ — скрыть)"},
    {"guikit.shell.sidebar_collapsed_toggle","{0}: Скрыта (ЛКМ — развернуть)"},
    {"guikit.shell.bounds",                  "Границы"},
    {"guikit.shell.bounds_tooltip",          "Показать границы вёрстки (Ctrl+B)"},
    {"guikit.shell.inspect",                 "Инспект"},
    {"guikit.shell.inspect_tooltip",         "Интерактивный инспектор виджетов (Ctrl+I)"},
    {"guikit.shell.engine",                  "Движок"},
    {"guikit.shell.engine_tooltip",          "Настройки рендеринга и конвейера кадров"},
    {"guikit.shell.engine_pipeline",         "Конвейер движка"},
    {"guikit.shell.command_palette",         "Палитра команд"},
    {"guikit.shell.command_palette_tooltip", "Открыть палитру команд (Ctrl+K)"},
    {"guikit.shell.docked",                  "Стыковка"},
    {"guikit.shell.floating",                "Плавающий"},
    {"guikit.shell.shell_frame_tooltip",     "Каркас оболочки (Стыковка / Плавающий)"},
    {"guikit.shell.gpu_active",              "GPU-шейдеры: Активны"},
    {"guikit.shell.gpu_ready",               "GPU-шейдеры: Готовы"},
    {"guikit.shell.gpu_paused",              "GPU-шейдеры: Пауза"},
    {"guikit.shell.gpu_cpu_fallback",        "GPU-шейдеры: CPU-режим"},
    {"guikit.shell.gpu_shaders",             "GPU-шейдеры"},
    {"guikit.shell.gpu_shaders_desc",        "Аппаратные шейдерные подложки"},
    {"guikit.shell.vsync",                   "VSync"},
    {"guikit.shell.vsync_desc",              "Синхронизация кадровой развёртки"},
    {"guikit.shell.reactive_sleep",          "Реактивный цикл"},
    {"guikit.shell.reactive_sleep_desc",     "Сон при простое (0% CPU)"},
    {"guikit.shell.dirty_rects",             "Dirty-Rect растр"},
    {"guikit.shell.dirty_rects_desc_on",     "Частичная перерисовка изменённых зон"},
    {"guikit.shell.dirty_rects_desc_off",    "Только для CPU-кадрового буфера"},
    {"guikit.shell.live_resize",             "Живой ресайз окна"},
    {"guikit.shell.live_resize_desc",        "Перерисовка при перетаскивании края"},
    {"guikit.shell.custom_title_bar",        "Свой заголовок (CSD)"},
    {"guikit.shell.csd_unavailable",         "Недоступно на этой платформе"},
    {"guikit.shell.csd_required",            "Обязательно в композиторе (CSD)"},
    {"guikit.shell.csd_desc",                "Клиентские декорации окна (CSD)"},
    {"guikit.shell.idle_heartbeat",          "Пульс в простое"},
    {"guikit.shell.typography",              "Рендеринг текста"},
    {"guikit.shell.font_smoothing",          "Сглаживание"},
    {"guikit.shell.font_hinting",            "Хинтинг"},
    {"guikit.shell.gamma_blending",          "Гамма-смешивание"},
    {"guikit.shell.gamma_blending_desc",     "Линейное sRGB-композитирование текста"},
    {"guikit.shell.contrast",                "Контраст"},
    {"guikit.shell.stem_darkening",          "Усиление штрихов"},

    {"guikit.image_view.histogram_wl",       "Гистограмма и окно/уровень"},
    {"guikit.image_view.hist_tooltip",       "Потяните левый/правый маркер для точки чёрного/белого, центр — уровень, двойной клик — сброс"},
    {"guikit.image_view.view_mode",          "Режим канала"},
    {"guikit.image_view.ch_rgb",             "Полный композит RGB"},
    {"guikit.image_view.ch_red",             "Только красный канал"},
    {"guikit.image_view.ch_green",           "Только зелёный канал"},
    {"guikit.image_view.ch_blue",            "Только синий канал"},
    {"guikit.image_view.ch_lum",             "Только яркость (Luminance)"},
    {"guikit.image_view.window_w",           "W (Ширина окна)"},
    {"guikit.image_view.level_l",            "L (Уровень)"},
    {"guikit.image_view.gamma",              "Гамма"},
    {"guikit.image_view.invert",             "Инверсия"},
    {"guikit.image_view.reset_wl",           "Сброс W/L"},
    {"guikit.image_view.colormap",           "Палитра"},
    {"guikit.image_view.colormap_hint",      "Выберите отдельный канал для палитры"},
    {"guikit.image_view.auto_window",        "Автоокно"},
    {"guikit.image_view.black",              "Чёрный"},
    {"guikit.image_view.white",              "Белый"},
    {"guikit.image_view.all",                "Все"},
    {"guikit.image_view.off",                "Выкл"},
    {"guikit.image_view.medium",             "Средне"},
    {"guikit.image_view.strong",             "Сильно"},
    {"guikit.image_view.auto_wb",            "Автобаланс белого (по каналам R/G/B)"},
    {"guikit.image_view.transform_view",     "Трансформация и вид"},
    {"guikit.image_view.rotate",             "Поворот"}
};

static constexpr TranslationEntry kBuiltinDe[] = {
    {"guikit.shell.nav",                     "Nav"},
    {"guikit.shell.nav_sidebar",             "Navigationsleiste"},
    {"guikit.shell.inspector",               "Inspektor"},
    {"guikit.shell.inspector_sidebar",       "Inspektor-Leiste"},
    {"guikit.shell.sidebar_expanded_cycle",  "{0}: Erweitert (Klick für Icons, Rechtsklick zum Einklappen)"},
    {"guikit.shell.sidebar_compact_cycle",   "{0}: Kompakt-Icons (Klick zum Einklappen, Rechtsklick zum Erweitern)"},
    {"guikit.shell.sidebar_collapsed_cycle", "{0}: Eingeklappt (Klick zum Erweitern)"},
    {"guikit.shell.sidebar_expanded_toggle", "{0}: Erweitert (Klick zum Einklappen)"},
    {"guikit.shell.sidebar_collapsed_toggle","{0}: Eingeklappt (Klick zum Erweitern)"},
    {"guikit.shell.bounds",                  "Grenzen"},
    {"guikit.shell.bounds_tooltip",          "Layout-Begrenzungsrahmen anzeigen (Ctrl+B)"},
    {"guikit.shell.inspect",                 "Prüfen"},
    {"guikit.shell.inspect_tooltip",         "Interaktiver Widget-Inspektor (Ctrl+I)"},
    {"guikit.shell.engine",                  "Engine"},
    {"guikit.shell.engine_tooltip",          "Engine- & Render-Pipeline-Einstellungen"},
    {"guikit.shell.engine_pipeline",         "Engine-Pipeline"},
    {"guikit.shell.command_palette",         "Befehlspalette"},
    {"guikit.shell.command_palette_tooltip", "Befehlspalette öffnen (Ctrl+K)"},
    {"guikit.shell.docked",                  "Angedockt"},
    {"guikit.shell.floating",                "Schwebend"},
    {"guikit.shell.shell_frame_tooltip",     "Anwendungsrahmen (Angedockt vs. Schwebend)"},
    {"guikit.shell.gpu_active",              "GPU-Shader: Aktiv"},
    {"guikit.shell.gpu_ready",               "GPU-Shader: Bereit"},
    {"guikit.shell.gpu_paused",              "GPU-Shader: Pausiert"},
    {"guikit.shell.gpu_cpu_fallback",        "GPU-Shader: CPU-Fallback"},
    {"guikit.shell.gpu_shaders",             "GPU-Shader"},
    {"guikit.shell.gpu_shaders_desc",        "Hardware-Shader-Unterlagen"},
    {"guikit.shell.vsync",                   "VSync"},
    {"guikit.shell.vsync_desc",              "Swap-Intervall synchronisieren"},
    {"guikit.shell.reactive_sleep",          "Reaktiver Loop"},
    {"guikit.shell.reactive_sleep_desc",     "Ruhezustand bei 0% CPU"},
    {"guikit.shell.dirty_rects",             "Dirty-Rect-Raster"},
    {"guikit.shell.dirty_rects_desc_on",     "Partielle Neuzeichnung"},
    {"guikit.shell.dirty_rects_desc_off",    "Nur CPU-Framebuffer (GPU-Swapchain)"},
    {"guikit.shell.live_resize",             "Live-Fenstergröße"},
    {"guikit.shell.live_resize_desc",        "Reflow beim Ziehen der Kante"},
    {"guikit.shell.custom_title_bar",        "Eigene Kopfleiste (CSD)"},
    {"guikit.shell.csd_unavailable",         "Auf dieser Plattform nicht verfügbar"},
    {"guikit.shell.csd_required",            "Vom Compositor erzwungen (nur CSD)"},
    {"guikit.shell.csd_desc",                "Clientseitige Fensterdekoration (CSD)"},
    {"guikit.shell.idle_heartbeat",          "Ruhe-Heartbeat"},
    {"guikit.shell.typography",              "Text-Rendering"},
    {"guikit.shell.font_smoothing",          "Glättung"},
    {"guikit.shell.font_hinting",            "Hinting"},
    {"guikit.shell.gamma_blending",          "Gamma-Blending"},
    {"guikit.shell.gamma_blending_desc",     "Lineares sRGB-Text-Compositing"},
    {"guikit.shell.contrast",                "Kontrast"},
    {"guikit.shell.stem_darkening",          "Stammverdunkelung"},

    {"guikit.image_view.histogram_wl",       "Histogramm & Fenster/Pegel"},
    {"guikit.image_view.hist_tooltip",       "Marker links/rechts für Schwarz-/Weißpunkt ziehen, Mitte für Pegel, Doppelklick zum Zurücksetzen"},
    {"guikit.image_view.view_mode",          "Ansichtsmodus"},
    {"guikit.image_view.ch_rgb",             "Vollständiges RGB-Komposit"},
    {"guikit.image_view.ch_red",             "Rotkanal isolieren"},
    {"guikit.image_view.ch_green",           "Grünkanal isolieren"},
    {"guikit.image_view.ch_blue",            "Blaukanal isolieren"},
    {"guikit.image_view.ch_lum",             "Luminanz isolieren"},
    {"guikit.image_view.window_w",           "W (Fenster)"},
    {"guikit.image_view.level_l",            "L (Pegel)"},
    {"guikit.image_view.gamma",              "Gamma"},
    {"guikit.image_view.invert",             "Invertieren"},
    {"guikit.image_view.reset_wl",           "W/L zurücksetzen"},
    {"guikit.image_view.colormap",           "Farbskala"},
    {"guikit.image_view.colormap_hint",      "Einzelkanal wählen, um Farbskala anzuwenden"},
    {"guikit.image_view.auto_window",        "Auto-Fenster"},
    {"guikit.image_view.black",              "Schwarz"},
    {"guikit.image_view.white",              "Weiß"},
    {"guikit.image_view.all",                "Alle"},
    {"guikit.image_view.off",                "Aus"},
    {"guikit.image_view.medium",             "Mittel"},
    {"guikit.image_view.strong",             "Stark"},
    {"guikit.image_view.auto_wb",            "Auto-Weißabgleich (pro R/G/B-Kanal)"},
    {"guikit.image_view.transform_view",     "Transformation & Ansicht"},
    {"guikit.image_view.rotate",             "Drehen"}
};

static constexpr TranslationEntry kBuiltinFr[] = {
    {"guikit.shell.nav",                     "Nav"},
    {"guikit.shell.nav_sidebar",             "Barre de navigation"},
    {"guikit.shell.inspector",               "Inspecteur"},
    {"guikit.shell.inspector_sidebar",       "Panneau inspecteur"},
    {"guikit.shell.sidebar_expanded_cycle",  "{0} : Déployé (Clic : icônes, Clic droit : masquer)"},
    {"guikit.shell.sidebar_compact_cycle",   "{0} : Icônes (Clic : masquer, Clic droit : déployer)"},
    {"guikit.shell.sidebar_collapsed_cycle", "{0} : Masqué (Clic : déployer)"},
    {"guikit.shell.sidebar_expanded_toggle", "{0} : Déployé (Clic : masquer)"},
    {"guikit.shell.sidebar_collapsed_toggle","{0} : Masqué (Clic : déployer)"},
    {"guikit.shell.bounds",                  "Contours"},
    {"guikit.shell.bounds_tooltip",          "Afficher les cadres de mise en page (Ctrl+B)"},
    {"guikit.shell.inspect",                 "Inspecter"},
    {"guikit.shell.inspect_tooltip",         "Inspecteur de widgets interactif (Ctrl+I)"},
    {"guikit.shell.engine",                  "Moteur"},
    {"guikit.shell.engine_tooltip",          "Paramètres du moteur et du pipeline"},
    {"guikit.shell.engine_pipeline",         "Pipeline du moteur"},
    {"guikit.shell.command_palette",         "Palette de commandes"},
    {"guikit.shell.command_palette_tooltip", "Ouvrir la palette de commandes (Ctrl+K)"},
    {"guikit.shell.docked",                  "Ancré"},
    {"guikit.shell.floating",                "Flottant"},
    {"guikit.shell.shell_frame_tooltip",     "Cadre d'application (Ancré ou Flottant)"},
    {"guikit.shell.gpu_active",              "Shaders GPU : Actifs"},
    {"guikit.shell.gpu_ready",               "Shaders GPU : Prêts"},
    {"guikit.shell.gpu_paused",              "Shaders GPU : Pause"},
    {"guikit.shell.gpu_cpu_fallback",        "Shaders GPU : Repli CPU"},
    {"guikit.shell.gpu_shaders",             "Shaders GPU"},
    {"guikit.shell.gpu_shaders_desc",        "Sous-couches shaders matérielles"},
    {"guikit.shell.vsync",                   "VSync"},
    {"guikit.shell.vsync_desc",              "Synchroniser l'intervalle d'affichage"},
    {"guikit.shell.reactive_sleep",          "Boucle réactive"},
    {"guikit.shell.reactive_sleep_desc",     "Veille à 0 % CPU au repos"},
    {"guikit.shell.dirty_rects",             "Rendu Dirty-Rect"},
    {"guikit.shell.dirty_rects_desc_on",     "Redessin partiel disjoint"},
    {"guikit.shell.dirty_rects_desc_off",    "Tampon CPU uniquement (swapchain GPU)"},
    {"guikit.shell.live_resize",             "Redimensionnement direct"},
    {"guikit.shell.live_resize_desc",        "Mise en page continue pendant le tirage"},
    {"guikit.shell.custom_title_bar",        "Barre d'en-tête CSD"},
    {"guikit.shell.csd_unavailable",         "Indisponible sur cette plateforme"},
    {"guikit.shell.csd_required",            "Imposé par le compositeur (CSD)"},
    {"guikit.shell.csd_desc",                "Décorations côté client (CSD)"},
    {"guikit.shell.idle_heartbeat",          "Battement au repos"},
    {"guikit.shell.typography",              "Rendu du texte"},
    {"guikit.shell.font_smoothing",          "Lissage"},
    {"guikit.shell.font_hinting",            "Hinting"},
    {"guikit.shell.gamma_blending",          "Fusion gamma"},
    {"guikit.shell.gamma_blending_desc",     "Composition linéaire sRGB du texte"},
    {"guikit.shell.contrast",                "Contraste"},
    {"guikit.shell.stem_darkening",          "Épaississement des fûts"},

    {"guikit.image_view.histogram_wl",       "Histogramme & Fenêtre/Niveau"},
    {"guikit.image_view.hist_tooltip",       "Faites glisser les repères noir/blanc, le centre pour le niveau, double-cliquez pour réinitialiser"},
    {"guikit.image_view.view_mode",          "Mode d'affichage"},
    {"guikit.image_view.ch_rgb",             "Composite RVB complet"},
    {"guikit.image_view.ch_red",             "Isoler le canal rouge"},
    {"guikit.image_view.ch_green",           "Isoler le canal vert"},
    {"guikit.image_view.ch_blue",            "Isoler le canal bleu"},
    {"guikit.image_view.ch_lum",             "Isoler la luminance"},
    {"guikit.image_view.window_w",           "F (Fenêtre)"},
    {"guikit.image_view.level_l",            "N (Niveau)"},
    {"guikit.image_view.gamma",              "Gamma"},
    {"guikit.image_view.invert",             "Inverser"},
    {"guikit.image_view.reset_wl",           "Réinit. F/N"},
    {"guikit.image_view.colormap",           "Palette"},
    {"guikit.image_view.colormap_hint",      "Sélectionnez un canal isolé pour la palette"},
    {"guikit.image_view.auto_window",        "Fenêtre auto"},
    {"guikit.image_view.black",              "Noir"},
    {"guikit.image_view.white",              "Blanc"},
    {"guikit.image_view.all",                "Tout"},
    {"guikit.image_view.off",                "Arrêt"},
    {"guikit.image_view.medium",             "Moyen"},
    {"guikit.image_view.strong",             "Fort"},
    {"guikit.image_view.auto_wb",            "Balance des blancs auto (par canal R/V/B)"},
    {"guikit.image_view.transform_view",     "Transformation & Vue"},
    {"guikit.image_view.rotate",             "Rotation"}
};

#if defined(__EMSCRIPTEN__)
EM_JS(keel::i32, guikit_js_query_locale_tag, (char* outBuf, keel::i32 maxLen), {
    if (typeof navigator === "undefined") return 0;
    var lang = navigator.language || (navigator.languages && navigator.languages[0]) || "";
    if (!lang || typeof lang !== "string") return 0;
    var bytes = new TextEncoder().encode(lang);
    var n = Math.min(bytes.length, maxLen - 1);
    if (n <= 0) return 0;
    HEAPU8.set(bytes.subarray(0, n), outBuf);
    HEAPU8[outBuf + n] = 0;
    return n;
});
#endif

[[nodiscard]] keel::Optional<keel::FixedString<32>> NormalizePosixOrBcp47Tag(keel::StringRef raw) noexcept {
    // Strip leading whitespace
    while (!raw.empty() && (raw[0] == ' ' || raw[0] == '\t')) {
        raw = raw.substr(1u);
    }
    // Strip encoding / modifier suffix (e.g. "ru_RU.UTF-8@euro" -> "ru_RU")
    const keel::usize dotPos = raw.find('.');
    if (dotPos != keel::StringRef::npos) {
        raw = raw.substr(0u, dotPos);
    }
    const keel::usize atPos = raw.find('@');
    if (atPos != keel::StringRef::npos) {
        raw = raw.substr(0u, atPos);
    }
    // If colon-separated list (`LANGUAGE=de_DE:en_US`), keep primary entry
    const keel::usize colonPos = raw.find(':');
    if (colonPos != keel::StringRef::npos) {
        raw = raw.substr(0u, colonPos);
    }
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\r' || raw.back() == '\n')) {
        raw = raw.substr(0u, raw.size() - 1u);
    }
    if (raw.size() < 2u || raw == "C" || raw == "c" || raw == "POSIX" || raw == "posix") {
        return keel::kNullOpt;
    }
    char norm[32]{};
    const keel::usize len = keel::min<keel::usize>(raw.size(), 31u);
    for (keel::usize i = 0u; i < len; ++i) {
        norm[i] = (raw[i] == '_') ? '-' : raw[i];
    }
    norm[len] = '\0';
    return keel::FixedString<32>(keel::StringRef(norm, len));
}

} // namespace

// ============================================================================
// UiStrings Built-in Presets
// ============================================================================

UiStrings UiStrings::Russian() noexcept {
    UiStrings s{};
    s.selectPlaceholder        = "Выберите...";
    s.noMatchingItems          = "Ничего не найдено";
    s.tagInputPlaceholder      = "Добавить тег...";

    s.treeFilterPlaceholder    = "Фильтр дерева...";
    s.expandAll                = "Развернуть";
    s.expandAllTooltip         = "Развернуть все узлы дерева";
    s.collapseAll              = "Свернуть";
    s.collapseAllTooltip       = "Свернуть все узлы дерева";

    s.commandPalettePlaceholder = "Введите команду или поиск...";
    s.noMatchingCommands       = "Команды не найдены";
    s.commandNavigate          = "Навигация";
    s.commandExecute           = "Выполнить";
    s.commandClose             = "Закрыть";

    s.today                    = "Сегодня";
    s.now                      = "Сейчас";
    s.done                     = "Готово";
    s.timeUnitsShort           = {{"ч", "м", "с"}};
    s.months = {{
        "Январь", "Февраль", "Март", "Апрель", "Май", "Июнь",
        "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"
    }};
    s.weekdaysShort = {{"Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб"}};

    s.cut                      = "Вырезать";
    s.copy                     = "Копировать";
    s.copied                   = "Скопировано";
    s.paste                    = "Вставить";
    s.selectAll                = "Выделить всё";
    s.undo                     = "Отменить";
    s.redo                     = "Повторить";
    s.clear                    = "Очистить";
    s.ok                       = "ОК";
    s.cancel                   = "Отмена";
    s.findPlaceholder          = "Найти...";
    s.findInDocumentPlaceholder = "Поиск по документу...";
    s.replacePlaceholder       = "Заменить...";
    s.replaceAll               = "Все";
    s.goToLineFormat           = "Перейти к строке (1..{})...";

    s.pageOfFormat             = "Стр. {} из {}";

    s.fit                      = "Вписать";
    s.reset                    = "Сброс";
    s.flipHorizontal           = "Отраз. Г";
    s.flipVertical             = "Отраз. В";
    return s;
}

UiStrings UiStrings::German() noexcept {
    UiStrings s{};
    s.selectPlaceholder        = "Auswählen...";
    s.noMatchingItems          = "Keine Treffer";
    s.tagInputPlaceholder      = "Tag hinzufügen...";

    s.treeFilterPlaceholder    = "Baum filtern...";
    s.expandAll                = "Ausklappen";
    s.expandAllTooltip         = "Alle Zweige ausklappen";
    s.collapseAll              = "Einklappen";
    s.collapseAllTooltip       = "Alle Zweige einklappen";

    s.commandPalettePlaceholder = "Befehl eingeben oder suchen...";
    s.noMatchingCommands       = "Keine passenden Befehle";
    s.commandNavigate          = "Navigieren";
    s.commandExecute           = "Ausführen";
    s.commandClose             = "Schließen";

    s.today                    = "Heute";
    s.now                      = "Jetzt";
    s.done                     = "Fertig";
    s.months = {{
        "Januar", "Februar", "März", "April", "Mai", "Juni",
        "Juli", "August", "September", "Oktober", "November", "Dezember"
    }};
    s.weekdaysShort = {{"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"}};

    s.cut                      = "Ausschneiden";
    s.copy                     = "Kopieren";
    s.copied                   = "Kopiert";
    s.paste                    = "Einfügen";
    s.selectAll                = "Alles auswählen";
    s.undo                     = "Rückgängig";
    s.redo                     = "Wiederholen";
    s.clear                    = "Löschen";
    s.ok                       = "OK";
    s.cancel                   = "Abbrechen";
    s.findPlaceholder          = "Suchen...";
    s.findInDocumentPlaceholder = "Im Dokument suchen...";
    s.replacePlaceholder       = "Ersetzen...";
    s.replaceAll               = "Alle";
    s.goToLineFormat           = "Gehe zu Zeile (1..{})...";

    s.pageOfFormat             = "Seite {} von {}";

    s.fit                      = "Einpassen";
    s.reset                    = "Zurücksetzen";
    s.flipHorizontal           = "Spiegeln H";
    s.flipVertical             = "Spiegeln V";
    return s;
}

UiStrings UiStrings::French() noexcept {
    UiStrings s{};
    s.selectPlaceholder        = "Sélectionner...";
    s.noMatchingItems          = "Aucun élément correspondant";
    s.tagInputPlaceholder      = "Ajouter un tag...";

    s.treeFilterPlaceholder    = "Filtrer l'arborescence...";
    s.expandAll                = "Développer";
    s.expandAllTooltip         = "Développer toutes les branches";
    s.collapseAll              = "Réduire";
    s.collapseAllTooltip       = "Réduire toutes les branches";

    s.commandPalettePlaceholder = "Saisir une commande ou rechercher...";
    s.noMatchingCommands       = "Aucune commande correspondante";
    s.commandNavigate          = "Naviguer";
    s.commandExecute           = "Exécuter";
    s.commandClose             = "Fermer";

    s.today                    = "Aujourd'hui";
    s.now                      = "Maintenant";
    s.done                     = "Terminé";
    s.months = {{
        "Janvier", "Février", "Mars", "Avril", "Mai", "Juin",
        "Juillet", "Août", "Septembre", "Octobre", "Novembre", "Décembre"
    }};
    s.weekdaysShort = {{"Di", "Lu", "Ma", "Me", "Je", "Ve", "Sa"}};

    s.cut                      = "Couper";
    s.copy                     = "Copier";
    s.copied                   = "Copié";
    s.paste                    = "Coller";
    s.selectAll                = "Tout sélectionner";
    s.undo                     = "Annuler";
    s.redo                     = "Rétablir";
    s.clear                    = "Effacer";
    s.ok                       = "OK";
    s.cancel                   = "Annuler";
    s.findPlaceholder          = "Rechercher...";
    s.findInDocumentPlaceholder = "Rechercher dans le document...";
    s.replacePlaceholder       = "Remplacer...";
    s.replaceAll               = "Tout";
    s.goToLineFormat           = "Aller à la ligne (1..{})...";

    s.pageOfFormat             = "Page {} sur {}";

    s.fit                      = "Ajuster";
    s.reset                    = "Réinitialiser";
    s.flipHorizontal           = "Miroir H";
    s.flipVertical             = "Miroir V";
    return s;
}

// ============================================================================
// I18nCatalog
// ============================================================================

I18nCatalog::I18nCatalog(
    keel::ArrayRef<TranslationEntry> staticEntries,
    keel::ArrayRef<PluralEntry> staticPlurals,
    const I18nCatalog* fallback
)
    : m_fallback(fallback) {
    SetStaticEntries(staticEntries, staticPlurals);
}

void I18nCatalog::SetStaticEntries(
    keel::ArrayRef<TranslationEntry> entries,
    keel::ArrayRef<PluralEntry> plurals
) {
    m_staticEntries = entries;
    m_staticPlurals = plurals;
    m_staticMap.clear();
    m_staticPluralMap.clear();

    if (!entries.empty()) {
        m_staticMap.reserve(entries.size());
        for (keel::usize i = 0u; i < entries.size(); ++i) {
            m_staticMap.put(HashContextAndKey(entries[i].context, entries[i].key), i);
        }
    }
    if (!plurals.empty()) {
        m_staticPluralMap.reserve(plurals.size());
        for (keel::usize i = 0u; i < plurals.size(); ++i) {
            m_staticPluralMap.put(HashContextAndKey(plurals[i].context, plurals[i].key), i);
        }
    }
    ++m_revision;
}

void I18nCatalog::Set(keel::StringRef key, keel::StringRef value, keel::StringRef context) {
    if (key.empty()) {
        return;
    }
    const keel::u64 h = HashContextAndKey(context, key);
    if (const keel::usize* existingIdx = m_ownedMap.get(h)) {
        OwnedSingular& entry = m_ownedEntries[*existingIdx];
        if (entry.key.as_ref() == key && entry.context.as_ref() == context) {
            entry.value = keel::String::from(value);
            ++m_revision;
            return;
        }
    }
    for (keel::usize i = 0u; i < m_ownedEntries.size(); ++i) {
        if (m_ownedEntries[i].key.as_ref() == key && m_ownedEntries[i].context.as_ref() == context) {
            m_ownedEntries[i].value = keel::String::from(value);
            ++m_revision;
            return;
        }
    }
    const keel::usize newIdx = m_ownedEntries.size();
    m_ownedEntries.push_back(OwnedSingular{
        .key     = keel::String::from(key),
        .context = keel::String::from(context),
        .value   = keel::String::from(value)
    });
    m_ownedMap.put(h, newIdx);
    ++m_revision;
}

void I18nCatalog::SetPlural(keel::StringRef key, const PluralForms& forms, keel::StringRef context) {
    if (key.empty() || forms.Empty()) {
        return;
    }
    const keel::u64 h = HashContextAndKey(context, key);
    auto assignForms = [&](OwnedPlural& dst) {
        dst.zero  = keel::String::from(forms.zero);
        dst.one   = keel::String::from(forms.one);
        dst.two   = keel::String::from(forms.two);
        dst.few   = keel::String::from(forms.few);
        dst.many  = keel::String::from(forms.many);
        dst.other = keel::String::from(forms.other);
    };

    if (const keel::usize* existingIdx = m_ownedPluralMap.get(h)) {
        OwnedPlural& entry = m_ownedPlurals[*existingIdx];
        if (entry.key.as_ref() == key && entry.context.as_ref() == context) {
            assignForms(entry);
            ++m_revision;
            return;
        }
    }
    for (keel::usize i = 0u; i < m_ownedPlurals.size(); ++i) {
        if (m_ownedPlurals[i].key.as_ref() == key && m_ownedPlurals[i].context.as_ref() == context) {
            assignForms(m_ownedPlurals[i]);
            ++m_revision;
            return;
        }
    }
    OwnedPlural created{};
    created.key = keel::String::from(key);
    created.context = keel::String::from(context);
    assignForms(created);
    const keel::usize newIdx = m_ownedPlurals.size();
    m_ownedPlurals.push_back(keel::move(created));
    m_ownedPluralMap.put(h, newIdx);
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
    m_ownedEntries.clear();
    m_ownedPlurals.clear();
    m_ownedMap.clear();
    m_ownedPluralMap.clear();
    ++m_revision;
}

void I18nCatalog::SetFallback(const I18nCatalog* fallback) noexcept {
    if (m_fallback != fallback) {
        m_fallback = fallback;
        ++m_revision;
    }
}

keel::u64 I18nCatalog::GetRevision() const noexcept {
    keel::u64 rev = m_revision;
    const I18nCatalog* fb = m_fallback;
    for (keel::u32 depth = 0u; fb != nullptr && depth < 8u; ++depth) {
        rev = keel::hash_bytes(&fb->m_revision, sizeof(fb->m_revision), rev);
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
    const keel::u64 h = HashContextAndKey(context, key);

    if (const keel::usize* ownedIdx = m_ownedMap.get(h)) {
        const OwnedSingular& e = m_ownedEntries[*ownedIdx];
        if (e.key.as_ref() == key && e.context.as_ref() == context) {
            return e.value.as_ref();
        }
        for (const OwnedSingular& item : m_ownedEntries) {
            if (item.key.as_ref() == key && item.context.as_ref() == context) {
                return item.value.as_ref();
            }
        }
    }

    if (const keel::usize* staticIdx = m_staticMap.get(h)) {
        const TranslationEntry& e = m_staticEntries[*staticIdx];
        if (e.key == key && e.context == context) {
            return e.value;
        }
        for (const TranslationEntry& item : m_staticEntries) {
            if (item.key == key && item.context == context) {
                return item.value;
            }
        }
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
    const keel::u64 h = HashContextAndKey(context, key);

    if (const keel::usize* ownedIdx = m_ownedPluralMap.get(h)) {
        const OwnedPlural& e = m_ownedPlurals[*ownedIdx];
        if (e.key.as_ref() == key && e.context.as_ref() == context) {
            const keel::StringRef resolved = e.AsForms().Resolve(cat);
            if (!resolved.empty()) {
                return resolved;
            }
        } else {
            for (const OwnedPlural& item : m_ownedPlurals) {
                if (item.key.as_ref() == key && item.context.as_ref() == context) {
                    const keel::StringRef resolved = item.AsForms().Resolve(cat);
                    if (!resolved.empty()) {
                        return resolved;
                    }
                }
            }
        }
    }

    if (const keel::usize* staticIdx = m_staticPluralMap.get(h)) {
        const PluralEntry& e = m_staticPlurals[*staticIdx];
        if (e.key == key && e.context == context) {
            const keel::StringRef resolved = e.forms.Resolve(cat);
            if (!resolved.empty()) {
                return resolved;
            }
        } else {
            for (const PluralEntry& item : m_staticPlurals) {
                if (item.key == key && item.context == context) {
                    const keel::StringRef resolved = item.forms.Resolve(cat);
                    if (!resolved.empty()) {
                        return resolved;
                    }
                }
            }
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

const I18nCatalog& GetBuiltinCatalog(BuiltinLocale locale) noexcept {
    static const I18nCatalog s_en(kBuiltinEn);
    static const I18nCatalog s_ru(kBuiltinRu, {}, &s_en);
    static const I18nCatalog s_de(kBuiltinDe, {}, &s_en);
    static const I18nCatalog s_fr(kBuiltinFr, {}, &s_en);

    switch (locale) {
        case BuiltinLocale::Russian: return s_ru;
        case BuiltinLocale::German:  return s_de;
        case BuiltinLocale::French:  return s_fr;
        case BuiltinLocale::English:
        case BuiltinLocale::Count:
        default:                     return s_en;
    }
}

// ============================================================================
// Locale
// ============================================================================

Locale Locale::English(const I18nCatalog* appCatalog) noexcept {
    Locale loc{};
    loc.tag = "en-US";
    loc.displayName = "English";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = '.', .groupSeparator = ','};
    loc.dateTime = {.dateOrder = DateOrder::MDY, .dateSeparator = '/', .firstDayMonday = false, .use24Hour = true};
    loc.pluralRule = &PluralRules::English;
    loc.strings = UiStrings::English();
    loc.catalog = appCatalog;
    loc.builtinCatalog = &GetBuiltinCatalog(BuiltinLocale::English);
    return loc;
}

Locale Locale::Russian(const I18nCatalog* appCatalog) noexcept {
    Locale loc{};
    loc.tag = "ru-RU";
    loc.displayName = "Русский";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = ',', .groupSeparator = ' '};
    loc.dateTime = {.dateOrder = DateOrder::DMY, .dateSeparator = '.', .firstDayMonday = true, .use24Hour = true};
    loc.pluralRule = &PluralRules::EastSlavic;
    loc.strings = UiStrings::Russian();
    loc.catalog = appCatalog;
    loc.builtinCatalog = &GetBuiltinCatalog(BuiltinLocale::Russian);
    return loc;
}

Locale Locale::German(const I18nCatalog* appCatalog) noexcept {
    Locale loc{};
    loc.tag = "de-DE";
    loc.displayName = "Deutsch";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = ',', .groupSeparator = '.'};
    loc.dateTime = {.dateOrder = DateOrder::DMY, .dateSeparator = '.', .firstDayMonday = true, .use24Hour = true};
    loc.pluralRule = &PluralRules::English;
    loc.strings = UiStrings::German();
    loc.catalog = appCatalog;
    loc.builtinCatalog = &GetBuiltinCatalog(BuiltinLocale::German);
    return loc;
}

Locale Locale::French(const I18nCatalog* appCatalog) noexcept {
    Locale loc{};
    loc.tag = "fr-FR";
    loc.displayName = "Français";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = ',', .groupSeparator = ' '};
    loc.dateTime = {.dateOrder = DateOrder::DMY, .dateSeparator = '/', .firstDayMonday = true, .use24Hour = true};
    loc.pluralRule = &PluralRules::French;
    loc.strings = UiStrings::French();
    loc.catalog = appCatalog;
    loc.builtinCatalog = &GetBuiltinCatalog(BuiltinLocale::French);
    return loc;
}

Locale Locale::FromBuiltin(BuiltinLocale id, const I18nCatalog* appCatalog) noexcept {
    switch (id) {
        case BuiltinLocale::Russian: return Russian(appCatalog);
        case BuiltinLocale::German:  return German(appCatalog);
        case BuiltinLocale::French:  return French(appCatalog);
        case BuiltinLocale::English:
        case BuiltinLocale::Count:
        default:                     return English(appCatalog);
    }
}

Locale Locale::FromTag(keel::StringRef localeTag, const I18nCatalog* appCatalog) noexcept {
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

keel::u64 Locale::Fingerprint() const noexcept {
    keel::u64 h = keel::hash_bytes(tag.data(), tag.size(), 0x4C4F43414C453031ULL);
    h = keel::hash_bytes(&direction, sizeof(direction), h);
    h = keel::hash_bytes(&number, sizeof(number), h);
    h = keel::hash_bytes(&dateTime, sizeof(dateTime), h);
    const keel::usize ruleAddr = reinterpret_cast<keel::usize>(pluralRule);
    h = keel::hash_bytes(&ruleAddr, sizeof(ruleAddr), h);
    h = HashUiStrings(strings, h);
    if (catalog != nullptr) {
        const keel::usize catAddr = reinterpret_cast<keel::usize>(catalog);
        const keel::u64 catRev = catalog->GetRevision();
        h = keel::hash_bytes(&catAddr, sizeof(catAddr), h);
        h = keel::hash_bytes(&catRev, sizeof(catRev), h);
    }
    if (builtinCatalog != nullptr) {
        const keel::usize bAddr = reinterpret_cast<keel::usize>(builtinCatalog);
        const keel::u64 bRev = builtinCatalog->GetRevision();
        h = keel::hash_bytes(&bAddr, sizeof(bAddr), h);
        h = keel::hash_bytes(&bRev, sizeof(bRev), h);
    }
    return h;
}

keel::StringRef Locale::TranslateOr(
    keel::StringRef key,
    keel::StringRef fallback,
    keel::StringRef context
) const noexcept {
    if (catalog != nullptr) {
        if (const auto found = catalog->Find(key, context); found.has_value()) {
            return *found;
        }
    }
    if (builtinCatalog != nullptr && builtinCatalog != catalog) {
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
    if (catalog != nullptr) {
        if (const auto found = catalog->FindPlural(key, count, effRule, context); found.has_value()) {
            return *found;
        }
    }
    if (builtinCatalog != nullptr && builtinCatalog != catalog) {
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
#if defined(__EMSCRIPTEN__)
    char buf[32]{};
    const keel::i32 len = guikit_js_query_locale_tag(buf, keel::as<keel::i32>(sizeof(buf)));
    if (len > 0) {
        return NormalizePosixOrBcp47Tag(keel::StringRef(buf, keel::as<keel::usize>(len)));
    }
    return keel::kNullOpt;

#elif defined(_WIN32)
    using PfnGetUserDefaultLocaleName = int(WINAPI*)(LPWSTR, int); // keel-lint: ignore
    if (HMODULE kernel32 = ::GetModuleHandleW(L"kernel32.dll")) {
        void* rawSym = reinterpret_cast<void*>(::GetProcAddress(kernel32, "GetUserDefaultLocaleName"));
        PfnGetUserDefaultLocaleName getLocaleName = nullptr;
        if (rawSym != nullptr) {
            keel::mem_copy(&getLocaleName, &rawSym, sizeof(getLocaleName));
        }
        if (getLocaleName != nullptr) {
            wchar_t wbuf[85]{};
            const int wlen = getLocaleName(wbuf, 85); // keel-lint: ignore
            if (wlen > 1) {
                char utf8[64]{};
                const int n = ::WideCharToMultiByte( // keel-lint: ignore
                    CP_UTF8, 0, wbuf, wlen - 1, utf8, 63, nullptr, nullptr
                );
                if (n > 0) {
                    utf8[n] = '\0';
                    return NormalizePosixOrBcp47Tag(keel::StringRef(utf8, keel::as<keel::usize>(n)));
                }
            }
        }
    }
    return keel::kNullOpt;

#else
    static constexpr keel::StaticArray<keel::StringRef, 4> kEnvVars = {{
        "LC_ALL", "LC_MESSAGES", "LANGUAGE", "LANG"
    }};
    for (const keel::StringRef varName : kEnvVars) {
        if (const auto val = keel::env_get(varName); val.has_value() && !val->empty()) {
            if (const auto norm = NormalizePosixOrBcp47Tag(val->as_ref()); norm.has_value()) {
                return norm;
            }
        }
    }
    return keel::kNullOpt;
#endif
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
    char fmtSpec[16]{};
    (void)keel::format_buf(fmtSpec, sizeof(fmtSpec), "{{:.{}f}}", clampedDec);

    char rawBuf[96]{};
    const keel::usize rawLen = keel::format_buf(rawBuf, sizeof(rawBuf), keel::StringRef(fmtSpec), value);
    if (rawLen == 0u) {
        outBuf[0] = '\0';
        return 0u;
    }

    const char decSep = (nf.decimalSeparator != '\0') ? nf.decimalSeparator : '.';
    const char grpSep = nf.groupSeparator;

    // Locate integer digit range [intStart .. intEnd)
    keel::usize intStart = 0u;
    if (rawBuf[0] == '-' || rawBuf[0] == '+') {
        intStart = 1u;
    }
    keel::usize dotPos = rawLen;
    for (keel::usize i = intStart; i < rawLen; ++i) {
        if (rawBuf[i] == '.') {
            dotPos = i;
            break;
        }
        if (rawBuf[i] < '0' || rawBuf[i] > '9') {
            // Non-standard output (`nan`, `inf`): copy verbatim
            const keel::usize copyLen = keel::min(rawLen, bufCap - 1u);
            keel::mem_copy(outBuf, rawBuf, copyLen);
            outBuf[copyLen] = '\0';
            return copyLen;
        }
    }

    const keel::usize intDigits = dotPos - intStart;
    keel::usize outPos = 0u;
    auto pushCh = [&](char c) noexcept {
        if (outPos + 1u < bufCap) {
            outBuf[outPos++] = c;
        }
    };

    if (intStart == 1u) {
        pushCh(rawBuf[0]);
    }
    for (keel::usize i = 0u; i < intDigits; ++i) {
        if (i > 0u && grpSep != '\0' && ((intDigits - i) % 3u) == 0u) {
            pushCh(grpSep);
        }
        pushCh(rawBuf[intStart + i]);
    }
    if (dotPos < rawLen) {
        pushCh(decSep);
        for (keel::usize i = dotPos + 1u; i < rawLen; ++i) {
            pushCh(rawBuf[i]);
        }
    }
    outBuf[outPos] = '\0';
    return outPos;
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
