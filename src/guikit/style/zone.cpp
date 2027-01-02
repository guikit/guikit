#include "guikit/style/zone.hpp"
#include "guikit/style/theme.hpp"
#include "keel/arena.h"

namespace guikit {

const Zone* ResolveZone(
    const Zone* parent,
    const ZoneOptions& opts,
    keel::Arena& arena
) {
    const Zone* base = (parent != nullptr) ? parent : &kDefaultZone;
    if (opts.IsEmpty()) {
        return base;
    }
    Zone* resolved = arena.create<Zone>(*base);
    if (opts.HasThemeOverride()) {
        UiTheme* arenaTheme = nullptr;
        if (opts.theme.has_value()) {
            arenaTheme = arena.create<UiTheme>(*opts.theme);
        } else if (opts.preset.has_value()) {
            arenaTheme = arena.create<UiTheme>(UiTheme::FromPreset(*opts.preset));
            if (base->theme != nullptr) {
                arenaTheme->SetShellStyle(base->theme->shellStyle);
            }
        } else if (base->theme != nullptr) {
            arenaTheme = arena.create<UiTheme>(*base->theme);
        } else {
            arenaTheme = arena.create<UiTheme>(UiTheme::Dark());
        }

        if (opts.preset.has_value() && opts.theme.has_value()) {
            arenaTheme->SetPreset(*opts.preset);
        }
        if (opts.mode.has_value() && arenaTheme->mode != *opts.mode) {
            arenaTheme->SetMode(*opts.mode);
        }
        if (opts.accent.has_value()) {
            arenaTheme->SetAccent(*opts.accent);
        }
        if (opts.chrome.has_value()) {
            arenaTheme->SetChromeStyle(*opts.chrome);
        }
        if (opts.fillStyle.has_value()) {
            arenaTheme->SetFillStyle(*opts.fillStyle);
        }
        if (opts.radiusScale.has_value()) {
            arenaTheme->SetRadiusScale(*opts.radiusScale);
        }
        if (opts.shadowIntensity.has_value()) {
            arenaTheme->SetShadowIntensity(*opts.shadowIntensity);
        }
        if (opts.typeface.has_value()) {
            arenaTheme->SetTypeface(*opts.typeface);
        }
        if (opts.stylePainter.has_value()) {
            arenaTheme->SetStylePainter(&*opts.stylePainter);
        }
        resolved->theme = arenaTheme;
    }
    if (opts.HasLocaleOverride()) {
        Locale* arenaLocale = nullptr;
        if (opts.locale.has_value()) {
            arenaLocale = arena.create<Locale>(*opts.locale);
        } else if (opts.builtinLocale.has_value()) {
            const keel::Optional<const I18nCatalog&> inheritedCat =
                (base->locale != nullptr) ? base->locale->catalog : keel::kNullOpt;
            arenaLocale = arena.create<Locale>(Locale::FromBuiltin(*opts.builtinLocale, inheritedCat));
        } else if (base->locale != nullptr) {
            arenaLocale = arena.create<Locale>(*base->locale);
        } else {
            arenaLocale = arena.create<Locale>();
        }
        if (opts.catalog.has_value()) {
            arenaLocale->catalog = opts.catalog;
        }
        if (!arenaLocale->builtinCatalog.has_value()) {
            arenaLocale->builtinCatalog = GetBuiltinCatalog(BuiltinLocale::English);
        }
        if (opts.strings.has_value()) {
            arenaLocale->strings = *opts.strings;
        }
        if (opts.numberFormat.has_value()) {
            arenaLocale->number = *opts.numberFormat;
        }
        if (opts.dateTimeFormat.has_value()) {
            arenaLocale->dateTime = *opts.dateTimeFormat;
        }
        resolved->locale = arenaLocale;
    }
    if (opts.scale.has_value() && *opts.scale > 0.0f) {
        resolved->scale *= (*opts.scale);
    }
    if (opts.density.has_value() && *opts.density > 0.0f) {
        resolved->density *= (*opts.density);
    }
    if (opts.debugBounds.has_value()) {
        resolved->debugBounds = opts.debugBounds;
    }
    if (opts.inspectMode.has_value()) {
        resolved->inspectMode = opts.inspectMode;
    }
    if (opts.slotHeight.has_value() && !opts.slotHeight->IsAuto()) {
        resolved->slotHeight = *opts.slotHeight;
    }
    if (opts.findBarMode.has_value() && *opts.findBarMode != FindBarMode::Auto) {
        resolved->findBarMode = *opts.findBarMode;
    }
    if (opts.findBarPosition.has_value() && *opts.findBarPosition != FindBarPosition::Auto) {
        resolved->findBarPosition = *opts.findBarPosition;
    }
    return resolved;
}

} // namespace guikit
