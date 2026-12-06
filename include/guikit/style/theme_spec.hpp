#pragma once

#include "guikit/graphics/color.hpp"
#include "guikit/style/chrome_tokens.hpp"
#include "guikit/style/metrics.hpp"
#include "guikit/style/palette.hpp"
#include "keel/core.h"
#include "keel/error.h"
#include "keel/json/error.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/result.h"
#include "keel/string.h"

namespace guikit {

/// Compact declarative recipe for generating a complete `UiTheme` via `UiTheme::Build(spec)`.
/// Supports seed-based accent/neutral derivation, surface appearance styles, layer contrast,
/// radius/spacing/font/border/shadow/accessibility scaling, syntax scheme selection,
/// and zero-dependency JSON export/import (`ToJson` / `FromJson`).
struct ThemeSpec {
    ThemePreset base{ThemePreset::Dark};                     ///< Starting curated preset (palette + syntax + default chrome)
    keel::Optional<ThemeMode> mode{keel::kNullOpt};          ///< Optional Dark/Light mode override
    keel::Optional<ChromeStyle> chrome{keel::kNullOpt};      ///< Optional structural chrome override (`Modern`, `Fluent`, `Classic3D`, `Brutalist`)
    keel::Optional<FillStyle> fillStyle{keel::kNullOpt};     ///< Optional semantic fill treatment override (`Solid`, `Soft`, `Outline`)
    SyntaxPreset syntaxPreset{SyntaxPreset::Auto};           ///< Independent code editor syntax color scheme (`Auto` = match preset)
    keel::Optional<Color> accent{keel::kNullOpt};    ///< Optional seed brand accent (auto-derives Primary, hover, active, contrast text, focusRing, caret)
    keel::Optional<Color> neutral{keel::kNullOpt};   ///< Optional neutral tint seed blended into surfaces & borders
    keel::Optional<Color> background{keel::kNullOpt};///< Optional direct viewport background color override
    keel::Optional<Color> surface{keel::kNullOpt};   ///< Optional direct card/surface fill color override
    keel::Optional<Color> border{keel::kNullOpt};    ///< Optional direct border color override
    keel::Optional<Color> textPrimary{keel::kNullOpt};///< Optional direct primary text ink color override
    keel::f32 surfaceContrast{1.0f};                 ///< Layer separation contrast multiplier (0.5 = subtle/flat, 1.0 = default, 1.8 = crisp)
    keel::f32 radiusScale{1.0f};                     ///< Corner radius scale (0.0 = sharp, 1.0 = default, 1.6 = soft/pill)
    keel::f32 spacingScale{1.0f};                    ///< Layout spacing & padding density multiplier (0.75..1.4)
    keel::f32 fontScale{1.0f};                       ///< Global typography size multiplier (0.8..1.5)
    keel::f32 lineHeightMultiplier{kDefaultLineHeightMultiplier}; ///< Paragraph / multi-line leading multiplier (1.1..1.8)
    keel::f32 borderScale{1.0f};                     ///< Stroke thickness scale (0.0 = borderless, 1.0 = default, 2.0 = bold)
    keel::f32 shadowIntensity{1.0f};                 ///< Elevation shadow strength (0.0 = flat/no shadows, 1.0 = default, 1.6 = deep)
    keel::f32 focusRingWidth{2.0f};                  ///< Keyboard focus outline thickness in dp (1.0..4.0)
    keel::f32 disabledOpacity{0.50f};                ///< Disabled widget opacity multiplier (0.2..0.8)
    keel::f32 animationScale{1.0f};                  ///< Motion scale (0.0 = reduced motion, 1.0 = default)
    ShellStyle shellStyle{ShellStyle::Docked};       ///< Application chrome framing (`Docked` or `Floating`)
    keel::Optional<Color> success{keel::kNullOpt};   ///< Optional semantic Success color override
    keel::Optional<Color> warning{keel::kNullOpt};   ///< Optional semantic Warning color override
    keel::Optional<Color> danger{keel::kNullOpt};    ///< Optional semantic Danger color override
    keel::Optional<Color> info{keel::kNullOpt};      ///< Optional semantic Info color override
    keel::Optional<ScrollbarChromeStyle> scrollbarChrome{keel::kNullOpt}; ///< Optional scrollbar chrome override (`Modern`, `Flat`, `ClassicBevel`, `Framed`)
    keel::Optional<keel::f32> scrollbarWidth{keel::kNullOpt};             ///< Optional Md scrollbar track width in dp (4..28)
    keel::Optional<SliderThumbShape> sliderThumb{keel::kNullOpt};         ///< Optional slider thumb shape override (`Circle`, `Ring`, `Square`, `Pointer3D`, `Bar`)
    keel::Optional<SliderTrackStyle> sliderTrackStyle{keel::kNullOpt};    ///< Optional slider track fill style (`Filled`, `NeutralGroove`)
    keel::Optional<SliderTickStyle>  sliderTickStyle{keel::kNullOpt};     ///< Optional slider tick mark style (`Dot`, `Line`, `Notch`)
    keel::Optional<SliderTrackCaps>  sliderTrackCaps{keel::kNullOpt};     ///< Optional slider track end-cap shape (`Round`, `Square`)
    keel::Optional<keel::f32>        sliderTrackHeight{keel::kNullOpt};   ///< Optional Md slider track thickness in dp (2..12)
    keel::Optional<keel::f32>        sliderThumbSize{keel::kNullOpt};     ///< Optional Md slider thumb size in dp (10..24)
    WindowCornerStyle                windowCorners{WindowCornerStyle::Auto}; ///< OS window corner preference (`Auto`, `Square`, `Round`, `RoundSmall`)
    keel::Optional<UiTypeface>       typeface{keel::kNullOpt};             ///< Optional UI typeface override (`Proportional`, `Monospace`; default follows chrome)

    /// Serializes this `ThemeSpec` to a human-readable (or compact) JSON object.
    [[nodiscard]] keel::String ToJson(bool pretty = true) const;

    /// Parses a `ThemeSpec` from JSON / JSONC (`//`, `/* */`, trailing commas) with detailed diagnostics.
    [[nodiscard]] static keel::Result<ThemeSpec, keel::json::JsonError> FromJsonWithError(
        keel::StringRef jsonText
    ) noexcept;

    /// Parses a `ThemeSpec` from JSON / JSONC (returns `kNullOpt` on invalid input).
    [[nodiscard]] static keel::Optional<ThemeSpec> FromJson(keel::StringRef json) noexcept;

    /// Loads a `ThemeSpec` from a UTF-8 JSON / JSONC file on disk.
    [[nodiscard]] static keel::Result<ThemeSpec, keel::json::JsonError> LoadJsonFile(keel::StringRef path) noexcept;

    /// Atomically writes this `ThemeSpec` as UTF-8 JSON to `path`.
    [[nodiscard]] keel::Error SaveJsonFile(keel::StringRef path, bool pretty = true) const noexcept;
};

} // namespace guikit
