#pragma once

#include "guikit/core/i18n.hpp"

namespace guikit::detail::locales {

inline constexpr TranslationEntry kBuiltinRu[] = {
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
    {"guikit.shell.bounds_tooltip",          "Показать границы вёрстки"},
    {"guikit.shell.inspect",                 "Инспект"},
    {"guikit.shell.inspect_tooltip",         "Интерактивный инспектор виджетов"},
    {"guikit.shell.engine",                  "Движок"},
    {"guikit.shell.engine_tooltip",          "Настройки рендеринга и конвейера кадров"},
    {"guikit.shell.engine_pipeline",         "Конвейер движка"},
    {"guikit.shell.command_palette",         "Палитра команд"},
    {"guikit.shell.command_palette_tooltip", "Открыть палитру команд"},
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
    {"guikit.image_view.rotate",             "Поворот"},
    {"guikit.console.zoom_in",               "Увеличить масштаб"},
    {"guikit.console.zoom_out",              "Уменьшить масштаб"},
    {"guikit.console.new_output",            "Новый вывод"},
    {"guikit.editor.go_to_definition",       "Перейти к определению"},
    {"guikit.editor.go_to_line",             "Перейти к строке..."},
    {"guikit.editor.toggle_comment",         "Переключить комментарий"},
    {"guikit.editor.fold_block",             "Свернуть блок"},
    {"guikit.editor.unfold_block",           "Развернуть блок"},
    {"guikit.dock.collapse_panel",           "Свернуть панель"},
    {"guikit.dock.collapse_group",           "Свернуть группу"},
    {"guikit.dock.expand_panel",             "Развернуть панель"}
};

[[nodiscard]] constexpr UiStrings MakeUiStringsRu() noexcept {
    UiStrings s{};
    s.selectPlaceholder         = "Выберите...";
    s.noMatchingItems           = "Ничего не найдено";
    s.tagInputPlaceholder       = "Добавить тег...";

    s.treeFilterPlaceholder     = "Фильтр дерева...";
    s.expandAll                 = "Развернуть";
    s.expandAllTooltip          = "Развернуть все узлы дерева";
    s.collapseAll               = "Свернуть";
    s.collapseAllTooltip        = "Свернуть все узлы дерева";

    s.commandPalettePlaceholder = "Введите команду или поиск...";
    s.noMatchingCommands        = "Команды не найдены";
    s.commandNavigate           = "Навигация";
    s.commandExecute            = "Выполнить";
    s.commandClose              = "Закрыть";

    s.today                     = "Сегодня";
    s.now                       = "Сейчас";
    s.done                      = "Готово";
    s.timeUnitsShort            = {{"ч", "м", "с"}};
    s.months = {{
        "Январь", "Февраль", "Март", "Апрель", "Май", "Июнь",
        "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"
    }};
    s.weekdaysShort = {{"Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб"}};

    s.cut                       = "Вырезать";
    s.copy                      = "Копировать";
    s.copied                    = "Скопировано";
    s.paste                     = "Вставить";
    s.selectAll                 = "Выделить всё";
    s.undo                      = "Отменить";
    s.redo                      = "Повторить";
    s.clear                     = "Очистить";
    s.ok                        = "ОК";
    s.cancel                    = "Отмена";
    s.findPlaceholder           = "Найти...";
    s.findInDocumentPlaceholder = "Поиск по документу...";
    s.replacePlaceholder        = "Заменить...";
    s.replaceAll                = "Все";
    s.goToLineFormat            = "Перейти к строке (1..{})...";

    s.pageOfFormat              = "Стр. {} из {}";

    s.fit                       = "Вписать";
    s.reset                     = "Сброс";
    s.flipHorizontal            = "Отраз. Г";
    s.flipVertical              = "Отраз. В";
    return s;
}

[[nodiscard]] inline Locale MakeLocaleRu(
    keel::Optional<const I18nCatalog&> appCatalog,
    keel::Optional<const I18nCatalog&> builtinCatalog
) noexcept {
    Locale loc{};
    loc.tag = "ru-RU";
    loc.displayName = "Русский";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = ',', .groupSeparator = ' '};
    loc.dateTime = {.dateOrder = DateOrder::DMY, .dateSeparator = '.', .firstDayMonday = true, .use24Hour = true};
    loc.pluralRule = &PluralRules::EastSlavic;
    loc.strings = MakeUiStringsRu();
    loc.catalog = appCatalog;
    loc.builtinCatalog = builtinCatalog;
    return loc;
}

} // namespace guikit::detail::locales
