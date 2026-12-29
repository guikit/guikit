#pragma once

#include "guikit/core/i18n.hpp"

namespace guikit::detail::locales {

inline constexpr TranslationEntry kBuiltinFr[] = {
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
    {"guikit.shell.bounds_tooltip",          "Afficher les cadres de mise en page"},
    {"guikit.shell.inspect",                 "Inspecter"},
    {"guikit.shell.inspect_tooltip",         "Inspecteur de widgets interactif"},
    {"guikit.shell.engine",                  "Moteur"},
    {"guikit.shell.engine_tooltip",          "Paramètres du moteur et du pipeline"},
    {"guikit.shell.engine_pipeline",         "Pipeline du moteur"},
    {"guikit.shell.command_palette",         "Palette de commandes"},
    {"guikit.shell.command_palette_tooltip", "Ouvrir la palette de commandes"},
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
    {"guikit.image_view.rotate",             "Rotation"},
    {"guikit.console.zoom_in",               "Zoom avant"},
    {"guikit.console.zoom_out",              "Zoom arrière"},
    {"guikit.console.new_output",            "Nouvelle sortie"},
    {"guikit.editor.go_to_definition",       "Aller à la définition"},
    {"guikit.editor.go_to_line",             "Aller à la ligne..."},
    {"guikit.editor.toggle_comment",         "Basculer le commentaire"},
    {"guikit.editor.fold_block",             "Replier le bloc"},
    {"guikit.editor.unfold_block",           "Déplier le bloc"},
    {"guikit.dock.collapse_panel",           "Réduire le panneau"},
    {"guikit.dock.collapse_group",           "Réduire le groupe"},
    {"guikit.dock.expand_panel",             "Développer le panneau"}
};

[[nodiscard]] constexpr UiStrings MakeUiStringsFr() noexcept {
    UiStrings s{};
    s.selectPlaceholder         = "Sélectionner...";
    s.noMatchingItems           = "Aucun élément correspondant";
    s.tagInputPlaceholder       = "Ajouter un tag...";

    s.treeFilterPlaceholder     = "Filtrer l'arborescence...";
    s.expandAll                 = "Développer";
    s.expandAllTooltip          = "Développer toutes les branches";
    s.collapseAll               = "Réduire";
    s.collapseAllTooltip        = "Réduire toutes les branches";

    s.commandPalettePlaceholder = "Saisir une commande ou rechercher...";
    s.noMatchingCommands        = "Aucune commande correspondante";
    s.commandNavigate           = "Naviguer";
    s.commandExecute            = "Exécuter";
    s.commandClose              = "Fermer";

    s.today                     = "Aujourd'hui";
    s.now                       = "Maintenant";
    s.done                      = "Terminé";
    s.months = {{
        "Janvier", "Février", "Mars", "Avril", "Mai", "Juin",
        "Juillet", "Août", "Septembre", "Octobre", "Novembre", "Décembre"
    }};
    s.weekdaysShort = {{"Di", "Lu", "Ma", "Me", "Je", "Ve", "Sa"}};

    s.cut                       = "Couper";
    s.copy                      = "Copier";
    s.copied                    = "Copié";
    s.paste                     = "Coller";
    s.selectAll                 = "Tout sélectionner";
    s.undo                      = "Annuler";
    s.redo                      = "Rétablir";
    s.clear                     = "Effacer";
    s.ok                        = "OK";
    s.cancel                    = "Annuler";
    s.findPlaceholder           = "Rechercher...";
    s.findInDocumentPlaceholder = "Rechercher dans le document...";
    s.replacePlaceholder        = "Remplacer...";
    s.replaceAll                = "Tout";
    s.goToLineFormat            = "Aller à la ligne (1..{})...";

    s.pageOfFormat              = "Page {} sur {}";

    s.fit                       = "Ajuster";
    s.reset                     = "Réinitialiser";
    s.flipHorizontal            = "Miroir H";
    s.flipVertical              = "Miroir V";
    return s;
}

[[nodiscard]] inline Locale MakeLocaleFr(
    keel::Optional<const I18nCatalog&> appCatalog,
    keel::Optional<const I18nCatalog&> builtinCatalog
) noexcept {
    Locale loc{};
    loc.tag = "fr-FR";
    loc.displayName = "Français";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = ',', .groupSeparator = ' '};
    loc.dateTime = {.dateOrder = DateOrder::DMY, .dateSeparator = '/', .firstDayMonday = true, .use24Hour = true};
    loc.pluralRule = &PluralRules::French;
    loc.strings = MakeUiStringsFr();
    loc.catalog = appCatalog;
    loc.builtinCatalog = builtinCatalog;
    return loc;
}

} // namespace guikit::detail::locales
