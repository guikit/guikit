#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/display/histogram.hpp"
#include "guikit/graphics/colormap.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/static_array.h"

namespace guikit {

class Context;
class ICanvas;
class ToolbarScope;

/// Pixel sample data type for `ImageViewData`.
enum class ImageSampleFormat : keel::u8 {
    Float32 = 0,    ///< 32-bit floating-point intensity or RGB[A] samples
    UInt16,         ///< 16-bit unsigned integer (e.g. 12/14/16-bit radiograph, thermal, scientific CMOS)
    UInt8           ///< 8-bit unsigned integer (0..255)
};

/// Which tail(s) of the intensity distribution are clipped by quantile Auto Window.
enum class AutoWindowTarget : keel::u8 {
    Black = 0,      ///< Clip only the low (black) tail quantile
    White,          ///< Clip only the high (white) tail quantile
    All             ///< Clip both low and high tails symmetrically
};

/// Quantile clipping strength for Auto Window.
enum class AutoWindowStrength : keel::u8 {
    Off = 0,        ///< 0% tail clip (full [min, max] dynamic range)
    Medium,         ///< 1.0% tail clip (removes outlier hot/dead pixels and stretches contrast)
    Strong          ///< 5.0% tail clip (aggressive contrast expansion)
};

/// Orthogonal rotation angle applied to the displayed image.
enum class ImageRotation : keel::u8 {
    Deg0 = 0,
    Deg90,
    Deg180,
    Deg270
};

/// Channel isolation mode when viewing a multi-channel (RGB/RGBA) image.
enum class ImageDisplayChannel : keel::u8 {
    CompositeRgb = 0, ///< Full multi-channel RGB color composite
    RedOnly,          ///< Isolate Red channel (allows Colormap pseudo-coloring)
    GreenOnly,        ///< Isolate Green channel (allows Colormap pseudo-coloring)
    BlueOnly,         ///< Isolate Blue channel (allows Colormap pseudo-coloring)
    LuminanceOnly     ///< Isolate perceptual Luminance 0.2126*R + 0.7152*G + 0.0722*B (allows Colormap)
};

/// Non-owning descriptor for a 1-, 3-, or 4-channel image buffer passed to `guikit::ImageView`.
struct ImageViewData {
    const void* rawPixels{nullptr};
    keel::usize sampleCount{0};
    keel::u32 width{0};
    keel::u32 height{0};
    keel::u32 channels{1};                       ///< 1 (Mono), 3 (RGB), or 4 (RGBA)
    ImageSampleFormat format{ImageSampleFormat::Float32};
    keel::u64 dataGeneration{0};                 ///< Optional generation counter; 0 = auto-hash

    [[nodiscard]] bool Empty() const noexcept {
        if (!rawPixels || width == 0 || height == 0 || channels == 0) {
            return true;
        }
        keel::usize px = 0;
        if constexpr (sizeof(keel::usize) < sizeof(keel::u64)) {
            if (!keel::detail::checked_mul_usize(width, height, px)) {
                return true;
            }
        } else {
            px = keel::as<keel::usize>(width) * keel::as<keel::usize>(height);
        }
        keel::usize required = 0;
        if (!keel::detail::checked_mul_usize(px, channels, required)) {
            return true;
        }
        return sampleCount < required;
    }

    [[nodiscard]] static ImageViewData FromFloat(
        keel::ArrayRef<keel::f32> pixels,
        keel::u32 w,
        keel::u32 h,
        keel::u32 ch = 1,
        keel::u64 gen = 0
    ) noexcept {
        return ImageViewData{
            .rawPixels = pixels.data(),
            .sampleCount = pixels.size(),
            .width = w,
            .height = h,
            .channels = ch,
            .format = ImageSampleFormat::Float32,
            .dataGeneration = gen
        };
    }

    [[nodiscard]] static ImageViewData FromFloat(keel::MdRef<keel::f32, 2> pixels, keel::u64 gen = 0) noexcept {
        return FromFloat(
            pixels.flat(),
            keel::as<keel::u32>(pixels.extent(1)),
            keel::as<keel::u32>(pixels.extent(0)),
            1u,
            gen
        );
    }

    [[nodiscard]] static ImageViewData FromFloat(keel::MdRef<keel::f32, 3> pixels, keel::u64 gen = 0) noexcept {
        return FromFloat(
            pixels.flat(),
            keel::as<keel::u32>(pixels.extent(1)),
            keel::as<keel::u32>(pixels.extent(0)),
            keel::as<keel::u32>(pixels.extent(2)),
            gen
        );
    }

    [[nodiscard]] static ImageViewData FromU16(
        keel::ArrayRef<keel::u16> pixels,
        keel::u32 w,
        keel::u32 h,
        keel::u32 ch = 1,
        keel::u64 gen = 0
    ) noexcept {
        return ImageViewData{
            .rawPixels = pixels.data(),
            .sampleCount = pixels.size(),
            .width = w,
            .height = h,
            .channels = ch,
            .format = ImageSampleFormat::UInt16,
            .dataGeneration = gen
        };
    }

    [[nodiscard]] static ImageViewData FromU16(keel::MdRef<keel::u16, 2> pixels, keel::u64 gen = 0) noexcept {
        return FromU16(
            pixels.flat(),
            keel::as<keel::u32>(pixels.extent(1)),
            keel::as<keel::u32>(pixels.extent(0)),
            1u,
            gen
        );
    }

    [[nodiscard]] static ImageViewData FromU16(keel::MdRef<keel::u16, 3> pixels, keel::u64 gen = 0) noexcept {
        return FromU16(
            pixels.flat(),
            keel::as<keel::u32>(pixels.extent(1)),
            keel::as<keel::u32>(pixels.extent(0)),
            keel::as<keel::u32>(pixels.extent(2)),
            gen
        );
    }

    [[nodiscard]] static ImageViewData FromU8(
        keel::ArrayRef<keel::u8> pixels,
        keel::u32 w,
        keel::u32 h,
        keel::u32 ch = 3,
        keel::u64 gen = 0
    ) noexcept {
        return ImageViewData{
            .rawPixels = pixels.data(),
            .sampleCount = pixels.size(),
            .width = w,
            .height = h,
            .channels = ch,
            .format = ImageSampleFormat::UInt8,
            .dataGeneration = gen
        };
    }

    [[nodiscard]] static ImageViewData FromU8(keel::MdRef<keel::u8, 2> pixels, keel::u64 gen = 0) noexcept {
        return FromU8(
            pixels.flat(),
            keel::as<keel::u32>(pixels.extent(1)),
            keel::as<keel::u32>(pixels.extent(0)),
            1u,
            gen
        );
    }

    [[nodiscard]] static ImageViewData FromU8(keel::MdRef<keel::u8, 3> pixels, keel::u64 gen = 0) noexcept {
        return FromU8(
            pixels.flat(),
            keel::as<keel::u32>(pixels.extent(1)),
            keel::as<keel::u32>(pixels.extent(0)),
            keel::as<keel::u32>(pixels.extent(2)),
            gen
        );
    }
};

/// Interactive state and tonal parameters for `guikit::ImageView` (can be persisted by caller or managed internally).
struct ImageViewParams {
    /// Per-channel Window/Level/Gamma/Invert: [0] = Master/Mono, [1] = Red, [2] = Green, [3] = Blue.
    keel::StaticArray<ChannelTransferParams, 4> channels{};
    bool initialized{false};

    HistogramChannel activeHistChannel{HistogramChannel::Master};
    HistogramScaleMode histScaleMode{HistogramScaleMode::Sqrt};
    ImageDisplayChannel displayChannel{ImageDisplayChannel::CompositeRgb};
    Colormap colormap{Colormap::Grayscale};

    AutoWindowTarget autoTarget{AutoWindowTarget::All};
    AutoWindowStrength autoStrength{AutoWindowStrength::Off};

    ImageRotation rotation{ImageRotation::Deg0};
    bool flipHorizontal{false};
    bool flipVertical{false};
};

/// Configuration options for the `guikit::ImageView` widget.
struct ImageViewOptions {
    // --- Workstation Layout & Features ---
    bool showSidebar{true};                 ///< Enable built-in control sidebar (Histogram, W/L, Colormap, Auto Window, Transform)
    bool sidebarCollapsible{true};          ///< Allow collapsing/resizing the sidebar via edge handle & toolbar toggle button
    bool sidebarInitiallyCollapsed{false};  ///< Initial collapsed state for the collapsible Tone & Histogram sidebar
    bool* sidebarCollapsed{nullptr};        ///< Optional two-way bound collapsed state for the Tone & Histogram sidebar
    bool sidebarOnRight{false};             ///< False = Sidebar on Left (drs-xview style); True = Sidebar on Right
    keel::f32 sidebarWidth{300.0f};         ///< Default width of the built-in sidebar in logical points
    bool showTopToolbar{true};              ///< Show compact icon `guikit::Toolbar` at top of viewer
    keel::Optional<UiSize> toolbarSize{keel::kNullOpt}; ///< Size token for top toolbar (nullopt = UiSize::Sm)
    keel::FunctionRef<void(ToolbarScope&)> extraToolbarControls{}; ///< Optional caller slot appended inside the top Toolbar
    bool showStatusBar{true};               ///< Show bottom telemetry bar (X, Y, Raw pixel values, Zoom, W/L)
    bool showPixelGridAtHighZoom{true}; ///< Draw pixel boundary grid when zoom >= 1200%
    bool enableLineProfile{true};       ///< Enable RMB cross-section Line Profile measurement tool
    bool enableCtrlWlDrag{true};        ///< Enable Ctrl + LMB drag on viewport for direct Window/Level adjustment

    // --- State, Geometry & Visuals ---
    UiText tooltip{};
    bool disabled{false};
    UiSize size{UiSize::Md};
    AxisSize width{};                     ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or `Fixed(dp)`)
    AxisSize height{SizeMode::Fit};       ///< Vertical sizing policy (`Fit` -> 620 dp default, `Stretch`, or `Fixed(dp)`)
    keel::Optional<keel::f32> minHeight{keel::kNullOpt}; ///< Minimum fallback height (nullopt = 360 dp)
    StateColor background{};
    Border border{};
};

/// Telemetry and interaction response returned by `guikit::ImageView`.
struct ImageViewResponse : public Response {
    bool paramsChanged{false};          ///< True if Window/Level/Gamma/Colormap/Transform changed this frame
    keel::f32 zoom{1.0f};                   ///< Current viewport zoom factor (1.0 = 100%)
    Vec2 panOffset{0.0f, 0.0f};         ///< Current pan offset in screen pixels

    bool cursorInsideImage{false};      ///< True when mouse cursor is over a valid source image pixel
    keel::u32 cursorImageX{0};           ///< Source image X coordinate [0 .. width-1]
    keel::u32 cursorImageY{0};           ///< Source image Y coordinate [0 .. height-1]
    keel::StaticArray<keel::f32, 4> cursorSample{}; ///< Raw sample values under cursor (ch 0..3)
    keel::f32 cursorLuminance{0.0f};        ///< Raw intensity (1ch) or luminance (3ch) under cursor

    bool profileActive{false};          ///< True when a cross-section RMB line profile is active
    Vec2 profileStartPx{0.0f, 0.0f};    ///< Line profile start in source image coordinates
    Vec2 profileEndPx{0.0f, 0.0f};      ///< Line profile end in source image coordinates
    keel::u32 profileSampleCount{0};     ///< Number of samples along the cross-section
    keel::f32 profileMin{0.0f};
    keel::f32 profileMax{0.0f};
    keel::f32 profileMean{0.0f};

    keel::f32 dataMin{0.0f};                ///< Minimum sample value in the image
    keel::f32 dataMax{65535.0f};            ///< Maximum sample value in the image
};

/// Production-ready single-channel (16-bit/float radiograph/scientific) and multi-channel (RGB) Image Viewer.
namespace detail {

class ImageView {
public:
    static Vec2 Measure(
        const ImageViewData& data,
        const ImageViewOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    ) noexcept;

    static ImageViewResponse Run(
        Context& ctx,
        const ImageViewData& data,
        ImageViewParams& params,
        const ImageViewOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static ImageViewResponse Run(
        Context& ctx,
        const ImageViewData& data,
        const ImageViewOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    /// Computes quantile-based Auto Window on a 256-bin histogram distribution.
    static void ApplyQuantileAutoWindow(
        keel::ArrayRef<keel::u32> bins,
        keel::f32 minVal,
        keel::f32 maxVal,
        AutoWindowTarget target,
        AutoWindowStrength strength,
        ChannelTransferParams& ioTransfer
    ) noexcept;

    /// Tone-maps `data` using `params` (Window/Level, Gamma, Colormap, Rotation, Flip) into an `ABGR8888` buffer.
    [[nodiscard]] static bool RenderDisplayAbgr(
        const ImageViewData& data,
        ImageViewParams params,
        keel::Array<keel::u32>& outAbgr,
        keel::u32& outWidth,
        keel::u32& outHeight
    );
};

} // namespace detail

inline ImageViewResponse ImageView(
    Context& ui,
    const ImageViewData& data,
    ImageViewParams& params,
    const ImageViewOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::ImageView::Run(ui, data, params, opts, loc);
}

inline ImageViewResponse ImageView(
    Context& ui,
    const ImageViewData& data,
    const ImageViewOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::ImageView::Run(ui, data, opts, loc);
}

} // namespace guikit
