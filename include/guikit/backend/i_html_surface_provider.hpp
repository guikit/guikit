#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/graphics/pixel_ref.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/input/keymap.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit {

/// Pointer action delivered to an offscreen `IHtmlSurfaceProvider` surface.
enum class HtmlPointerAction : keel::u8 {
    Move = 0,
    Down,
    Up,
    Leave
};

/// Kind of incoming JavaScript -> host event produced by a `uihtml` surface.
enum class HtmlIncomingEventKind : keel::u8 {
    HtmlEvent = 0,   ///< `htmlComponent.sendEventToMATLAB(name, data)`
    DataChanged = 1  ///< `htmlComponent.Data = next`
};

/// Single queued JavaScript -> host message drained from an `IHtmlSurfaceProvider`.
struct HtmlIncomingEvent {
    HtmlIncomingEventKind kind{HtmlIncomingEventKind::HtmlEvent};
    keel::String name{};
    keel::String dataJson{};
};

/// Windowless texture-backed HTML/CSS/JS surface provider interface.
///
/// Renders HTML documents offscreen into CPU-readable `ABGR8888` pixel buffers (`PixelRef`)
/// composited directly through `ICanvas::DrawCachedPixels(...)` with zero child OS windows
/// overlapping the host OpenGL/GLES client area.
class IHtmlSurfaceProvider {
public:
    virtual ~IHtmlSurfaceProvider() = default;

    /// Returns `true` if the system WebView runtime is initialized and ready to render HTML textures.
    [[nodiscard]] virtual bool IsAvailable() const noexcept = 0;

    /// Optionally binds the top-level native host window handle (e.g. `HWND` on Win32).
    virtual void BindHostWindow(void* nativeWindowHandle) noexcept { keel::unused(nativeWindowHandle); }

    /// Registers an optional reactive wakeup callback invoked when async WebView messages or frame captures arrive.
    virtual void SetWakeCallback(keel::Function<void()> wakeFn) { keel::unused(wakeFn); }

    /// Pumps non-blocking pending captures and timers on the UI thread.
    virtual void Tick() {}

    /// Creates or updates offscreen surface `surfaceId` (`widthPx x heightPx` physical pixels at `dpiScale`)
    /// and navigates to `resolvedHtmlSource` (local `.html` path, `http(s)://` URL, or inline `<...>` HTML).
    virtual void SyncSurface(
        keel::u64 surfaceId,
        keel::StringRef resolvedHtmlSource,
        keel::u32 widthPx,
        keel::u32 heightPx,
        keel::f32 dpiScale
    ) = 0;

    /// Synchronizes `htmlComponent.Data` JSON payload on `surfaceId` when changed from the host side.
    virtual void SetDataJson(keel::u64 surfaceId, keel::StringRef dataJson) = 0;

    /// Delivers an outgoing `sendEventToHTMLSource` event (`seq` deduplicated per `surfaceId`).
    virtual void PostEventToHtml(
        keel::u64 surfaceId,
        keel::u64 seq,
        keel::StringRef eventName,
        keel::StringRef dataJson
    ) = 0;

    /// Forwards local surface pointer input (`localPosPx` in `[0..widthPx, 0..heightPx]`).
    virtual void SendPointer(
        keel::u64 surfaceId,
        HtmlPointerAction action,
        Vec2 localPosPx,
        MouseButton button = MouseButton::Left
    ) = 0;

    /// Forwards mouse wheel delta (`wheelDelta.y > 0` = scroll up) at `localPosPx`.
    virtual void SendWheel(keel::u64 surfaceId, Vec2 localPosPx, Vec2 wheelDelta) = 0;

    /// Forwards keyboard press/release and UTF-8 text input while focused.
    virtual void SendKey(keel::u64 surfaceId, Key key, KeyModifiers mods, bool pressed) = 0;
    virtual void SendText(keel::u64 surfaceId, keel::StringRef utf8Text) = 0;

    /// Drains incoming JavaScript -> host events for `surfaceId`.
    virtual void DrainIncomingEvents(keel::u64 surfaceId, keel::Array<HtmlIncomingEvent>& outEvents) = 0;

    /// Returns the latest rendered `ABGR8888` pixel buffer and monotonic `outFrameGeneration` for `surfaceId`.
    [[nodiscard]] virtual bool ReadPixelsAbgr(
        keel::u64 surfaceId,
        PixelRef& outPixels,
        keel::u64& outFrameGeneration
    ) const noexcept = 0;

    /// Returns `true` while any surface has an active render/capture settle pass in flight.
    [[nodiscard]] virtual bool HasPendingFrames() const noexcept { return false; }

    /// Releases offscreen resources for `surfaceId` (or all surfaces when `surfaceId == 0`).
    virtual void ReleaseSurface(keel::u64 surfaceId) noexcept = 0;

    /// Releases all offscreen surfaces belonging to figure `figIdHigh32` (`(surfaceId >> 32) == figIdHigh32`).
    virtual void ReleaseFigureSurfaces(keel::u32 figIdHigh32) noexcept { keel::unused(figIdHigh32); }
};

/// Registers or clears the process-default `IHtmlSurfaceProvider` consumed by `UiFigurePresenter`.
void SetDefaultHtmlSurfaceProvider(IHtmlSurfaceProvider* provider) noexcept;

/// Returns the registered process-default `IHtmlSurfaceProvider`, or `nullptr` when none is active.
[[nodiscard]] IHtmlSurfaceProvider* GetDefaultHtmlSurfaceProvider() noexcept;

} // namespace guikit
