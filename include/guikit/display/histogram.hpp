#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/colormap.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/math.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/static_array.h"

namespace guikit {

class Context;
class ICanvas;

/// Vertical bin-height scaling law for the Histogram widget.
enum class HistogramScaleMode : keel::u8 {
    Sqrt = 0,       ///< Square-root scaling sqrt(bin) / max(sqrt(bin)): highlights minor peaks alongside dominant background
    Logarithmic,    ///< Logarithmic scaling log(1 + bin) / log(1 + max(bin)) for extreme dynamic range
    Linear          ///< Linear proportional scaling bin / max(bin)
};

/// Active channel target for multi-channel (RGB + Luminance) histogram inspection and editing.
enum class HistogramChannel : keel::u8 {
    Master = 0,     ///< Intensity (for 1-channel) or Master RGB / Luminance linked adjustment (for 3/4-channel)
    Red    = 1,     ///< Red channel independent window/level/gamma
    Green  = 2,     ///< Green channel independent window/level/gamma
    Blue   = 3      ///< Blue channel independent window/level/gamma
};

/// Window / Level / Gamma tonal transfer parameters for a single channel or master curve.
struct ChannelTransferParams {
    keel::f32 window{65535.0f}; ///< Width of the active tonal window (high - low)
    keel::f32 level{32767.5f};  ///< Center of the active tonal window (0.5 * (low + high))
    keel::f32 gamma{1.0f};      ///< Midtone gamma exponent (0.10 .. 5.00; 1.0 = linear)
    bool invert{false};     ///< True to invert output slope (1.0 - t)

    [[nodiscard]] constexpr keel::f32 Low() const noexcept {
        return level - window * 0.5f;
    }

    [[nodiscard]] constexpr keel::f32 High() const noexcept {
        return level + window * 0.5f;
    }

    constexpr void SetLowHigh(keel::f32 lo, keel::f32 hi, keel::f32 minSpan = 1e-4f) noexcept {
        if (hi < lo + minSpan) {
            hi = lo + minSpan;
        }
        window = hi - lo;
        level = 0.5f * (lo + hi);
    }

    constexpr void ResetToRange(keel::f32 minVal, keel::f32 maxVal) noexcept {
        const keel::f32 span = keel::max(1e-4f, maxVal - minVal);
        window = span;
        level = minVal + span * 0.5f;
        gamma = 1.0f;
        invert = false;
    }

    /// Evaluates normalized output intensity [0.0, 1.0] for an input sample `val`.
    [[nodiscard]] keel::f32 Evaluate(keel::f32 val) const noexcept {
        const keel::f32 lo = Low();
        const keel::f32 span = keel::max(1e-5f, window);
        keel::f32 t = keel::clamp((val - lo) / span, 0.0f, 1.0f);
        const keel::f32 safeGamma = keel::clamp(gamma, 0.05f, 10.0f);
        if (keel::abs(safeGamma - 1.0f) > 1e-3f) {
            t = keel::pow(t, 1.0f / safeGamma);
        }
        if (invert) {
            t = 1.0f - t;
        }
        return t;
    }
};

/// Input bin distribution descriptor for single-channel (Intensity) or multi-channel (RGB + Luminance) histograms.
struct HistogramData {
    keel::u32 channelCount{1};                   ///< 1 = monochrome intensity, 3 = RGB + Luminance
    keel::ArrayRef<keel::u32> binsLum{};         ///< Primary intensity (1ch) or Luminance (3ch) bins
    keel::ArrayRef<keel::u32> binsR{};           ///< Red channel bins (when channelCount >= 3)
    keel::ArrayRef<keel::u32> binsG{};           ///< Green channel bins (when channelCount >= 3)
    keel::ArrayRef<keel::u32> binsB{};           ///< Blue channel bins (when channelCount >= 3)
    keel::f32 minValue{0.0f};                       ///< Minimum physical/intensity value corresponding to bin 0
    keel::f32 maxValue{65535.0f};                   ///< Maximum physical/intensity value corresponding to last bin

    [[nodiscard]] static constexpr HistogramData Mono(
        keel::ArrayRef<keel::u32> bins,
        keel::f32 minVal = 0.0f,
        keel::f32 maxVal = 65535.0f
    ) noexcept {
        return HistogramData{
            .channelCount = 1,
            .binsLum = bins,
            .minValue = minVal,
            .maxValue = maxVal
        };
    }

    [[nodiscard]] static constexpr HistogramData Rgb(
        keel::ArrayRef<keel::u32> lum,
        keel::ArrayRef<keel::u32> r,
        keel::ArrayRef<keel::u32> g,
        keel::ArrayRef<keel::u32> b,
        keel::f32 minVal = 0.0f,
        keel::f32 maxVal = 255.0f
    ) noexcept {
        return HistogramData{
            .channelCount = 3,
            .binsLum = lum,
            .binsR = r,
            .binsG = g,
            .binsB = b,
            .minValue = minVal,
            .maxValue = maxVal
        };
    }
};

/// Configuration options for the interactive `guikit::Histogram` widget.
struct HistogramOptions {
    // --- Histogram Visualization & Interaction ---
    HistogramScaleMode scaleMode{HistogramScaleMode::Sqrt};
    HistogramChannel activeChannel{HistogramChannel::Master};
    Colormap colormap{Colormap::Grayscale};     ///< Colormap strip shown in 1-channel mode
    bool showColorbar{true};                    ///< Show bottom gradient strip
    bool showTransferCurve{true};               ///< Show tonal transfer response line/curve inside [low, high]
    bool showChannelPills{true};                ///< Show interactive [RGB | R | G | B] pills when channelCount >= 3
    bool showRangeReadout{true};                ///< Show [low .. high] numerical range overlay
    bool interactive{true};                     ///< Allow dragging low/high handles and window band

    /// Optional per-channel transfer parameters (indices 1..3 = R, G, B) for multi-curve overlay in Master RGB view.
    keel::Optional<keel::StaticArray<ChannelTransferParams, 4>> multiChannelParams{keel::kNullOpt};

    // --- State, Geometry & Visuals ---
    UiText tooltip{};
    bool disabled{false};
    UiSize size{UiSize::Md};
    AxisSize width{};                     ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or `Fixed(dp)`)
    AxisSize height{SizeMode::Fit};       ///< Vertical sizing policy (`Fit` -> 136 dp default, `Stretch`, or `Fixed(dp)`)
    keel::Optional<keel::f32> minHeight{keel::kNullOpt}; ///< Minimum fallback height (nullopt = 96 dp)
    StateColor background{};
    Border border{};
};

/// Extended telemetry and interaction response returned by `guikit::Histogram`.
struct HistogramResponse : public Response {
    bool windowLevelChanged{false};             ///< True when window or level was modified by user drag or reset
    bool channelChanged{false};                 ///< True when activeChannel was switched via header pills
    HistogramChannel activeChannel{HistogramChannel::Master};
    keel::f32 window{65535.0f};
    keel::f32 level{32767.5f};
    keel::f32 lowValue{0.0f};
    keel::f32 highValue{65535.0f};

    keel::i32 hoveredBin{-1};                         ///< Bin index [0..N-1] under cursor, or -1 if not hovered
    keel::f32 hoveredValue{0.0f};                   ///< Physical intensity value at cursor X
    keel::u32 hoveredCount{0};                   ///< Sample count in hoveredBin for the active channel
};

/// Autonomous interactive Histogram & Window/Level transfer curve widget.
namespace detail {

class Histogram {
public:
    static Vec2 Measure(
        const HistogramData& data,
        const HistogramOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    ) noexcept;

    static HistogramResponse Run(
        Context& ctx,
        const HistogramData& data,
        ChannelTransferParams& transfer,
        const HistogramOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );
};

} // namespace detail

inline HistogramResponse Histogram(
    Context& ui,
    const HistogramData& data,
    ChannelTransferParams& transfer,
    const HistogramOptions& opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Histogram::Run(ui, data, transfer, opts, loc);
}

} // namespace guikit
