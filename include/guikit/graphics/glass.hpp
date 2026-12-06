#pragma once

#include "guikit/graphics/color.hpp"
#include "keel/core.h"

namespace guikit {

/// Declarative backdrop-blur & refractive glass parameters for `ICanvas::DrawGlassRect`.
/// Palette-pure: tint, borderColor, and rimColor are derived from the active `ThemePalette` / `BevelPalette`.
struct GlassParams {
    Color tint{0, 0, 0, 0};             ///< Translucent surface tint from ThemePalette / VariantColors
    keel::f32 blurRadius{14.0f};        ///< Backdrop blur radius in logical dp
    keel::f32 refraction{0.35f};        ///< SDF-edge lens refraction strength [0..1]
    keel::f32 dispersion{0.20f};        ///< Subtle RGB chromatic dispersion on edge [0..1]
    keel::f32 rimLight{0.45f};          ///< Directional top-left specular rim highlight [0..1]
    keel::f32 saturation{1.20f};        ///< Backdrop saturation boost to prevent muddy gray blur
    keel::f32 frost{0.75f};             ///< Balance between sharp refracted backdrop (0) and frosted blur (1)
    keel::f32 borderWidth{1.0f};        ///< Hairline glass outline width in logical dp
    Color borderColor{0, 0, 0, 0};      ///< Outline stroke color derived from ThemePalette
    Color rimColor{255, 255, 255, 255}; ///< Specular edge highlight color derived from BevelPalette
    Color tintEnd{0, 0, 0, 0};          ///< Optional second tint stop (a > 0 enables directional gradient glass tint)
    keel::f32 tintAngleDeg{135.0f};     ///< Clockwise CSS angle in degrees for linear gradient tint & border
    Color borderColorEnd{0, 0, 0, 0};   ///< Optional second border stop (a > 0 enables luminous directional border)
    bool tintRadial{false};             ///< True to evaluate tint->tintEnd as a centered radial glass gradient

    template <typename H>
    friend constexpr void keel_hash(H& h, const GlassParams& g) noexcept {
        h.add(
            g.tint,
            g.blurRadius,
            g.refraction,
            g.dispersion,
            g.rimLight,
            g.saturation,
            g.frost,
            g.borderWidth,
            g.borderColor,
            g.rimColor,
            g.tintEnd,
            g.tintAngleDeg,
            g.borderColorEnd,
            g.tintRadial
        );
    }
};

} // namespace guikit
