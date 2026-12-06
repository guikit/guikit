#include "guikit/input/viewport_input.hpp"
#include "guikit/context.hpp"

namespace guikit {

ZoomInputResult InteractZoom(
    Context& ui,
    Id id,
    Rect viewportRect,
    keel::f32 currentZoom,
    const ZoomInputOptions& opts
) noexcept {
    const keel::f32 lo = keel::min(opts.minZoom, opts.maxZoom);
    const keel::f32 hi = keel::max(opts.minZoom, opts.maxZoom);
    const keel::f32 baseZoom = keel::clamp(currentZoom, lo, hi);

    ZoomInputResult res{
        .prevZoom = baseZoom,
        .zoom = baseZoom,
        .scaleRatio = 1.0f,
        .focalPos = viewportRect.Center()
    };

    // 1. Multi-touch 2-finger pinch-to-zoom + 2-finger midpoint pan
    if (opts.enablePinch && viewportRect.w > 0.0f && viewportRect.h > 0.0f) {
        const PinchGesture pinch = ui.GetPinchGesture();
        if (pinch.active && viewportRect.Contains(pinch.center) && !ui.IsMouseOccluded(id, pinch.center)) {
            res.activePinch = true;
            res.focalPos = pinch.center;
            if (keel::abs(pinch.panDelta.x) > 0.01f || keel::abs(pinch.panDelta.y) > 0.01f) {
                res.panDelta = pinch.panDelta;
                res.panChanged = true;
            }
            if (opts.allowZoom && keel::abs(pinch.scaleFactor - 1.0f) > 0.001f) {
                const keel::f32 rawFactor = opts.invertScale
                    ? (1.0f / keel::max(0.05f, pinch.scaleFactor))
                    : pinch.scaleFactor;
                const keel::f32 nextZoom = keel::clamp(baseZoom * rawFactor, lo, hi);
                if (keel::abs(nextZoom - baseZoom) > 1e-4f) {
                    res.zoom = nextZoom;
                    res.scaleRatio = (baseZoom > 1e-6f) ? (nextZoom / baseZoom) : rawFactor;
                    res.zoomChanged = true;
                }
            }
            ui.ConsumePinchGesture();
            if (opts.claimTouchOnPinch) {
                ui.ClaimTouchDrag();
            }
            ui.RequestRepaint(2);
            return res;
        }
    }

    auto computeDiscreteZoom = [&](keel::f32 signedTicks) noexcept -> keel::f32 {
        const keel::f32 effTicks = opts.invertScale ? -signedTicks : signedTicks;
        if (opts.mode == ZoomStepMode::Exponential) {
            const keel::f32 base = keel::max(1.01f, opts.step);
            return keel::clamp(baseZoom * keel::pow(base, effTicks), lo, hi);
        }
        const keel::f32 safeStep = keel::max(0.01f, opts.step);
        if (keel::abs(effTicks) < 0.95f) {
            // Smooth fractional trackpad / high-res axis scroll: step proportionally without grid snap-back
            return keel::clamp(baseZoom + effTicks * safeStep, lo, hi);
        }
        const keel::f32 wholeTicks = keel::round(effTicks);
        const keel::f32 raw = baseZoom + wholeTicks * safeStep;
        const keel::f32 snapped = opts.snapLinearStep ? (keel::round(raw / safeStep) * safeStep) : raw;
        return keel::clamp(snapped, lo, hi);
    };

    // 2. Mouse wheel zoom (Ctrl/Cmd + Wheel for documents, or plain Wheel for 2D/1D canvases)
    if (opts.allowZoom && opts.enableWheel && opts.hovered) {
        const bool modOk = !opts.wheelRequiresPrimary || ui.GetKeyModifiers().IsPrimary();
        const Vec2 wheel = ui.GetMouseWheel();
        if (modOk && keel::abs(wheel.y) > 1e-3f) {
            res.focalPos = ui.GetMousePos();
            const keel::f32 nextZoom = computeDiscreteZoom(wheel.y);
            if (keel::abs(nextZoom - baseZoom) > 1e-4f) {
                res.zoom = nextZoom;
                res.scaleRatio = (baseZoom > 1e-6f) ? (nextZoom / baseZoom) : 1.0f;
                res.zoomChanged = true;
                ui.RequestRepaint(2);
            }
            ui.ConsumeMouseWheel();
            return res;
        }
    }

    // 3. Keyboard shortcuts (`KeyAction::ZoomIn`, `ZoomOut`, `ZoomReset`)
    if (opts.allowZoom && opts.enableKeyActions && (opts.focused || opts.hovered)) {
        res.focalPos = viewportRect.Center();
        if (ui.ConsumeAction(KeyAction::ZoomIn)) {
            const keel::f32 nextZoom = computeDiscreteZoom(1.0f);
            if (keel::abs(nextZoom - baseZoom) > 1e-4f) {
                res.zoom = nextZoom;
                res.scaleRatio = (baseZoom > 1e-6f) ? (nextZoom / baseZoom) : 1.0f;
                res.zoomChanged = true;
                ui.RequestRepaint(2);
            }
        } else if (ui.ConsumeAction(KeyAction::ZoomOut)) {
            const keel::f32 nextZoom = computeDiscreteZoom(-1.0f);
            if (keel::abs(nextZoom - baseZoom) > 1e-4f) {
                res.zoom = nextZoom;
                res.scaleRatio = (baseZoom > 1e-6f) ? (nextZoom / baseZoom) : 1.0f;
                res.zoomChanged = true;
                ui.RequestRepaint(2);
            }
        } else if (ui.ConsumeAction(KeyAction::ZoomReset)) {
            res.resetTriggered = true;
            const keel::f32 nextZoom = keel::clamp(opts.defaultZoom, lo, hi);
            if (keel::abs(nextZoom - baseZoom) > 1e-4f) {
                res.zoom = nextZoom;
                res.scaleRatio = (baseZoom > 1e-6f) ? (nextZoom / baseZoom) : 1.0f;
                res.zoomChanged = true;
            }
            ui.RequestRepaint(2);
        }
    }

    return res;
}

bool InteractTouchScroll(
    Context& ui,
    Id id,
    Rect viewportRect,
    keel::f64& ioScrollX,
    keel::f64& ioScrollY,
    keel::f64 maxScrollX,
    keel::f64 maxScrollY,
    bool allowX,
    bool allowY
) noexcept {
    if (viewportRect.w <= 0.0f || viewportRect.h <= 0.0f || (!allowX && !allowY)) {
        return false;
    }
    const Vec2 touchDelta = ui.GetTouchScrollDelta();
    if (touchDelta.x == 0.0f && touchDelta.y == 0.0f) {
        return false;
    }
    const Vec2 touchOrigin = ui.GetTouchOriginPos();
    if (!viewportRect.Contains(touchOrigin) || ui.IsMouseOccluded(id, touchOrigin)) {
        return false;
    }

    bool consumedX = false;
    bool consumedY = false;

    if (allowY && maxScrollY > 0.0 && keel::abs(touchDelta.y) > 0.001f) {
        const keel::f64 prevY = ioScrollY;
        const keel::f64 unclampedY = ioScrollY + keel::as<keel::f64>(touchDelta.y);
        ioScrollY = keel::clamp(unclampedY, 0.0, maxScrollY);
        if (keel::abs(ioScrollY - prevY) > 0.01) {
            consumedY = true;
            if (unclampedY < 0.0 || unclampedY > maxScrollY) {
                ui.StopTouchFling(false, true);
            }
        } else if (!ui.IsTouchActive()) {
            ui.StopTouchFling(false, true);
        }
    }

    if (allowX && maxScrollX > 0.0 && keel::abs(touchDelta.x) > 0.001f) {
        const keel::f64 prevX = ioScrollX;
        const keel::f64 unclampedX = ioScrollX + keel::as<keel::f64>(touchDelta.x);
        ioScrollX = keel::clamp(unclampedX, 0.0, maxScrollX);
        if (keel::abs(ioScrollX - prevX) > 0.01) {
            consumedX = true;
            if (unclampedX < 0.0 || unclampedX > maxScrollX) {
                ui.StopTouchFling(true, false);
            }
        } else if (!ui.IsTouchActive()) {
            ui.StopTouchFling(true, false);
        }
    }

    if (consumedX || consumedY) {
        ui.ConsumeTouchScrollDelta(consumedX, consumedY);
        ui.RequestRepaint(2);
        return true;
    }
    return false;
}

bool InteractTouchScroll(
    Context& ui,
    Id id,
    Rect viewportRect,
    keel::f32& ioScrollX,
    keel::f32& ioScrollY,
    keel::f32 maxScrollX,
    keel::f32 maxScrollY,
    bool allowX,
    bool allowY
) noexcept {
    keel::f64 sx = keel::as<keel::f64>(ioScrollX);
    keel::f64 sy = keel::as<keel::f64>(ioScrollY);
    if (!InteractTouchScroll(
            ui,
            id,
            viewportRect,
            sx,
            sy,
            keel::as<keel::f64>(maxScrollX),
            keel::as<keel::f64>(maxScrollY),
            allowX,
            allowY)) {
        return false;
    }
    ioScrollX = keel::as<keel::f32>(sx);
    ioScrollY = keel::as<keel::f32>(sy);
    return true;
}

} // namespace guikit
