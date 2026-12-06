#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "keel/core.h"
#include "keel/math.h"

namespace guikit {

class Context;

/// Stepping law for discrete mouse-wheel and keyboard (`KeyAction::ZoomIn` / `ZoomOut`) zoom increments.
/// Note: 2-finger touch pinch always scales continuously by `PinchGesture::scaleFactor`.
enum class ZoomStepMode : keel::u8 {
    LinearSnap = 0, ///< Document/text mode: `zoom +/- step`, optionally snapped to `step` multiples (`100% -> 110%`)
    Exponential     ///< Camera/plot mode: `zoom * pow(step, wheelTicks)` (`* 1.15`, smooth across decades)
};

/// Configuration for `InteractZoom(...)`.
struct ZoomInputOptions {
    keel::f32 minZoom{0.5f};
    keel::f32 maxZoom{3.0f};
    keel::f32 defaultZoom{1.0f};
    keel::f32 step{0.10f};            ///< Additive step (`0.10f` = 10%) for `LinearSnap`, or base factor (`1.15f`) for `Exponential`
    ZoomStepMode mode{ZoomStepMode::LinearSnap};
    bool snapLinearStep{true};        ///< Snap `LinearSnap` wheel/shortcut steps to nearest multiple of `step`
    bool wheelRequiresPrimary{true};  ///< True (`Ctrl/Cmd + Wheel`) for scrollable documents; false (plain `Wheel`) for 2D/1D canvases
    bool allowZoom{true};             ///< False keeps 2-finger `panDelta` active while freezing `zoom`
    bool enablePinch{true};           ///< Handle 2-finger touch pinch-to-zoom and midpoint `panDelta`
    bool enableWheel{true};           ///< Handle mouse wheel zoom when `hovered`
    bool enableKeyActions{true};      ///< Handle `KeyAction::ZoomIn`, `ZoomOut`, `ZoomReset` when `focused || hovered`
    bool claimTouchOnPinch{true};     ///< Call `ui.ClaimTouchDrag()` when consuming an active 2-finger pinch
    bool invertScale{false};          ///< Invert zoom direction (for range-fraction parameters where smaller = zoomed in)
    bool hovered{false};              ///< True when pointer is inside the zoomable viewport and unoccluded
    bool focused{false};              ///< True when the owning widget currently holds keyboard focus
};

/// Frame outcome of `InteractZoom(...)`.
struct ZoomInputResult {
    bool activePinch{false};          ///< True if an unoccluded 2-finger gesture was captured over `viewportRect`
    bool zoomChanged{false};          ///< True if `zoom` changed from `prevZoom`
    bool panChanged{false};           ///< True if 2-finger `panDelta` is non-zero
    bool resetTriggered{false};       ///< True if `KeyAction::ZoomReset` fired this frame
    keel::f32 prevZoom{1.0f};
    keel::f32 zoom{1.0f};
    keel::f32 scaleRatio{1.0f};       ///< Applied scale ratio (`zoom / prevZoom`, or raw gesture scale when unclamped)
    Vec2 focalPos{0.0f, 0.0f};        ///< Pinch center, mouse cursor, or `viewportRect.Center()` (in current space)
    Vec2 panDelta{0.0f, 0.0f};        ///< 2-finger midpoint translation delta (in current space)
};

/// Processes unified 2-finger pinch/pan, mouse-wheel zoom, and `KeyAction::ZoomIn/ZoomOut/ZoomReset`
/// for any 2D scene, image viewer, plot, or scrollable text/document viewport.
[[nodiscard]] ZoomInputResult InteractZoom(
    Context& ui,
    Id id,
    Rect viewportRect,
    keel::f32 currentZoom,
    const ZoomInputOptions& opts = {}
) noexcept;

/// Adjusts a 2D camera translation `pan` (relative to `viewportRect.Pos()`) so the world point under
/// `focalPos` (in the same space as `viewportRect`) remains stationary when scaling from `oldZoom` to `newZoom`.
[[nodiscard]] constexpr Vec2 ZoomPanAroundFocal(
    Vec2 pan,
    Rect viewportRect,
    Vec2 focalPos,
    keel::f32 oldZoom,
    keel::f32 newZoom
) noexcept {
    if (oldZoom <= 1e-6f || keel::abs(newZoom - oldZoom) <= 1e-6f) {
        return pan;
    }
    const Vec2 rel = focalPos - viewportRect.Pos();
    const keel::f32 ratio = newZoom / oldZoom;
    return {
        rel.x - (rel.x - pan.x) * ratio,
        rel.y - (rel.y - pan.y) * ratio
    };
}

/// Applies 1D pan (`panPx` in screen pixels across `plotWidthPx`) and focal zoom (`scaleFactor > 1` zooms in,
/// shrinking `[ioMin, ioMax]` around `focalX` relative to `plotLeftPx`) clamped to `[domainMin, domainMax]`.
template <typename T>
constexpr bool ZoomPanInterval1D(
    T& ioMin,
    T& ioMax,
    T domainMin,
    T domainMax,
    T minSpan,
    keel::f32 plotLeftPx,
    keel::f32 plotWidthPx,
    keel::f32 focalX,
    keel::f32 scaleFactor,
    keel::f32 panPx = 0.0f
) noexcept {
    const T fullSpan = keel::max(minSpan, domainMax - domainMin);
    T curSpan = keel::clamp(ioMax - ioMin, minSpan, fullSpan);
    const keel::f32 safeW = keel::max(1.0f, plotWidthPx);
    bool changed = false;

    if (keel::abs(panPx) > 0.01f) {
        const T delta = -static_cast<T>(panPx / safeW) * curSpan;
        T nextMin = ioMin + delta;
        T nextMax = nextMin + curSpan;
        if (nextMin < domainMin) {
            nextMin = domainMin;
            nextMax = nextMin + curSpan;
        }
        if (nextMax > domainMax) {
            nextMax = domainMax;
            nextMin = keel::max(domainMin, nextMax - curSpan);
        }
        if (nextMin != ioMin || nextMax != ioMax) {
            ioMin = nextMin;
            ioMax = nextMax;
            changed = true;
        }
    }

    if (scaleFactor > 0.01f && keel::abs(scaleFactor - 1.0f) > 0.001f) {
        curSpan = keel::clamp(ioMax - ioMin, minSpan, fullSpan);
        const T rel = keel::clamp(static_cast<T>((focalX - plotLeftPx) / safeW), T(0), T(1));
        const T anchor = ioMin + rel * curSpan;
        const T nextSpan = keel::clamp(curSpan / static_cast<T>(scaleFactor), minSpan, fullSpan);
        T nextMin = anchor - rel * nextSpan;
        T nextMax = nextMin + nextSpan;
        if (nextMin < domainMin) {
            nextMin = domainMin;
            nextMax = nextMin + nextSpan;
        }
        if (nextMax > domainMax) {
            nextMax = domainMax;
            nextMin = keel::max(domainMin, nextMax - nextSpan);
        }
        if (nextMin != ioMin || nextMax != ioMax) {
            ioMin = nextMin;
            ioMax = nextMax;
            changed = true;
        }
    }
    return changed;
}

/// Processes 1-finger touch drag-scroll and post-lift kinetic fling for a 2D/1D scrollable viewport (`f64` precision),
/// automatically stopping axis inertia at `[0, maxScroll]` boundaries and requesting repaints when offset changes.
bool InteractTouchScroll(
    Context& ui,
    Id id,
    Rect viewportRect,
    keel::f64& ioScrollX,
    keel::f64& ioScrollY,
    keel::f64 maxScrollX,
    keel::f64 maxScrollY,
    bool allowX = true,
    bool allowY = true
) noexcept;

/// `f32` convenience overload of `InteractTouchScroll(...)`.
bool InteractTouchScroll(
    Context& ui,
    Id id,
    Rect viewportRect,
    keel::f32& ioScrollX,
    keel::f32& ioScrollY,
    keel::f32 maxScrollX,
    keel::f32 maxScrollY,
    bool allowX = true,
    bool allowY = true
) noexcept;

} // namespace guikit
