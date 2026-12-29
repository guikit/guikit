#pragma once

#include "guikit/core/i18n.hpp"

namespace guikit::detail::locales {

inline constexpr TranslationEntry kBuiltinEn[] = {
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
    {"guikit.shell.bounds_tooltip",          "Show Layout Bounding Boxes"},
    {"guikit.shell.inspect",                 "Inspect"},
    {"guikit.shell.inspect_tooltip",         "Interactive Widget Inspector"},
    {"guikit.shell.engine",                  "Engine"},
    {"guikit.shell.engine_tooltip",          "Engine & Render Pipeline Settings"},
    {"guikit.shell.engine_pipeline",         "Engine Pipeline"},
    {"guikit.shell.command_palette",         "Command Palette"},
    {"guikit.shell.command_palette_tooltip", "Open Global Command Palette"},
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
    {"guikit.image_view.rotate",             "Rotate"},
    {"guikit.console.zoom_in",               "Zoom In"},
    {"guikit.console.zoom_out",              "Zoom Out"},
    {"guikit.console.new_output",            "New output"},
    {"guikit.editor.go_to_definition",       "Go to Definition"},
    {"guikit.editor.go_to_line",             "Go to Line..."},
    {"guikit.editor.toggle_comment",         "Toggle Comment"},
    {"guikit.editor.fold_block",             "Fold Block"},
    {"guikit.editor.unfold_block",           "Unfold Block"},
    {"guikit.dock.collapse_panel",           "Collapse panel"},
    {"guikit.dock.collapse_group",           "Collapse group"},
    {"guikit.dock.expand_panel",             "Expand panel"}
};

[[nodiscard]] inline Locale MakeLocaleEn(
    keel::Optional<const I18nCatalog&> appCatalog,
    keel::Optional<const I18nCatalog&> builtinCatalog
) noexcept {
    Locale loc{};
    loc.tag = "en-US";
    loc.displayName = "English";
    loc.direction = TextDirection::Ltr;
    loc.number = {.decimalSeparator = '.', .groupSeparator = ','};
    loc.dateTime = {.dateOrder = DateOrder::MDY, .dateSeparator = '/', .firstDayMonday = false, .use24Hour = true};
    loc.pluralRule = &PluralRules::English;
    loc.strings = UiStrings::English();
    loc.catalog = appCatalog;
    loc.builtinCatalog = builtinCatalog;
    return loc;
}

} // namespace guikit::detail::locales
