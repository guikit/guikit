#pragma once

#include "guikit/core/i18n.hpp"

namespace guikit::detail::locales {

inline constexpr TranslationEntry kBuiltinDe[] = {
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
    {"guikit.shell.bounds_tooltip",          "Layout-Begrenzungsrahmen anzeigen"},
    {"guikit.shell.inspect",                 "Prüfen"},
    {"guikit.shell.inspect_tooltip",         "Interaktiver Widget-Inspektor"},
    {"guikit.shell.engine",                  "Engine"},
    {"guikit.shell.engine_tooltip",          "Engine- & Render-Pipeline-Einstellungen"},
    {"guikit.shell.engine_pipeline",         "Engine-Pipeline"},
    {"guikit.shell.command_palette",         "Befehlspalette"},
    {"guikit.shell.command_palette_tooltip", "Befehlspalette öffnen"},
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
    {"guikit.image_view.rotate",             "Drehen"},
    {"guikit.console.zoom_in",               "Vergrößern"},
    {"guikit.console.zoom_out",              "Verkleinern"},
    {"guikit.console.new_output",            "Neue Ausgabe"},
    {"guikit.editor.go_to_definition",       "Gehe zu Definition"},
    {"guikit.editor.go_to_line",             "Gehe zu Zeile..."},
    {"guikit.editor.toggle_comment",         "Kommentar umschalten"},
    {"guikit.editor.fold_block",             "Block einklappen"},
    {"guikit.editor.unfold_block",           "Block ausklappen"},
    {"guikit.dock.collapse_panel",           "Panel einklappen"},
    {"guikit.dock.collapse_group",           "Gruppe einklappen"},
    {"guikit.dock.expand_panel",             "Panel ausklappen"}
};

[[nodiscard]] constexpr UiStrings MakeUiStringsDe() noexcept {
    UiStrings s{};
    s.selectPlaceholder         = "Auswählen...";
    s.noMatchingItems           = "Keine Treffer";
    s.tagInputPlaceholder       = "Tag hinzufügen...";

    s.treeFilterPlaceholder     = "Baum filtern...";
    s.expandAll                 = "Ausklappen";
    s.expandAllTooltip          = "Alle Zweige ausklappen";
    s.collapseAll               = "Einklappen";
    s.collapseAllTooltip        = "Alle Zweige einklappen";

    s.commandPalettePlaceholder = "Befehl eingeben oder suchen...";
    s.noMatchingCommands        = "Keine passenden Befehle";
    s.commandNavigate           = "Navigieren";
    s.commandExecute            = "Ausführen";
    s.commandClose              = "Schließen";

    s.today                     = "Heute";
    s.now                       = "Jetzt";
    s.done                      = "Fertig";
    s.months = {{
        "Januar", "Februar", "März", "April", "Mai", "Juni",
        "Juli", "August", "September", "Oktober", "November", "Dezember"
    }};
    s.weekdaysShort = {{"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"}};

    s.cut                       = "Ausschneiden";
    s.copy                      = "Kopieren";
    s.copied                    = "Kopiert";
    s.paste                     = "Einfügen";
    s.selectAll                 = "Alles auswählen";
    s.undo                      = "Rückgängig";
    s.redo                      = "Wiederholen";
    s.clear                     = "Löschen";
    s.ok                        = "OK";
    s.cancel                    = "Abbrechen";
    s.findPlaceholder           = "Suchen...";
    s.findInDocumentPlaceholder = "Im Dokument suchen...";
    s.replacePlaceholder        = "Ersetzen...";
    s.replaceAll                = "Alle";
    s.goToLineFormat            = "Gehe zu Zeile (1..{})...";

    s.pageOfFormat              = "Seite {} von {}";

    s.fit                       = "Einpassen";
    s.reset                     = "Zurücksetzen";
    s.flipHorizontal            = "Spiegeln H";
    s.flipVertical              = "Spiegeln V";
    return s;
}

[[nodiscard]] inline Locale MakeLocaleDe(
    keel::Optional<const I18nCatalog&> appCatalog,
    keel::Optional<const I18nCatalog&> builtinCatalog
) noexcept {
    Locale loc{};
    loc.tag = "de-DE";
    loc.displayName = "Deutsch";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = ',', .groupSeparator = '.'};
    loc.dateTime = {.dateOrder = DateOrder::DMY, .dateSeparator = '.', .firstDayMonday = true, .use24Hour = true};
    loc.pluralRule = &PluralRules::English;
    loc.strings = MakeUiStringsDe();
    loc.catalog = appCatalog;
    loc.builtinCatalog = builtinCatalog;
    return loc;
}

} // namespace guikit::detail::locales
