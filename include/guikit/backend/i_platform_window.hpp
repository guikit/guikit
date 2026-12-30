#pragma once

#include "guikit/backend/i_canvas.hpp"
#include "guikit/backend/system_dialogs.hpp"
#include "guikit/backend/system_theme.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/style/metrics.hpp"
#include "guikit/style/palette.hpp"
#include "keel/array.h"
#include "keel/function.h"
#include "keel/math.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace guikit {

class Context;
class MainWindow;

/// Graphics context API requested from a native platform window surface.
enum class GraphicsApi : keel::u8 {
    None = 0,       ///< Headless, SDL renderer, or CPU framebuffer presentation (no raw GL context required)
    OpenGLES3 = 1,  ///< OpenGL ES 3.0 / WebGL 2.0 context (EGL on Linux/X11/Wayland, WebGL2 on Emscripten)
    OpenGL3 = 2     ///< Desktop OpenGL 3.3+ Core profile context (WGL on Win32)
};

/// Callbacks invoked by an `IPlatformWindow` into its hosting `MainWindow`.
struct WindowHostCallbacks {
    keel::Function<bool()> onCloseRequested;
    /// Invoked when the window backbuffer dimensions change (`width` and `height` are physical framebuffer pixels).
    keel::Function<void(keel::i32 width, keel::i32 height)> onResize;
    keel::Function<void()> onLiveResizeRender;
    /// Invoked by the OS windowing system (e.g. WM_NCHITTEST / SDL_SetWindowHitTest)
    /// with cursor coordinates in local window logical dp (`clientPx / dpiScale`).
    keel::Function<WindowHitRegion(Vec2 logicalPos)> onHitTest;
};

/// Platform-neutral window creation descriptor passed to `IPlatformWindow::Create(...)`.
///
/// All size fields (`width`, `height`, `minWidth`, `minHeight`) specify the window's **client area in logical `dp`**
/// (`1 dp == 1 physical pixel` at `dpiScale == 1.0f` or when `highDpi == false`).
struct PlatformWindowDesc {
    keel::FixedString<128> title{"GuiKit Application"};
    keel::i32 width{1380};     ///< Initial client-area width in logical `dp`
    keel::i32 height{800};     ///< Initial client-area height in logical `dp`
    keel::i32 minWidth{320};   ///< Minimum client-area width in logical `dp`
    keel::i32 minHeight{240};  ///< Minimum client-area height in logical `dp`
    bool resizable{true};
    bool maximized{false};
    bool fullscreen{false};
    bool borderless{false};
    bool customTitleBar{false}; ///< Hide the OS title bar while preserving native frame, shadow, snap & resize (CSD)
    bool highDpi{true};
    bool vsync{true};
    bool gpuShaders{true};
    keel::i32 msaaSamples{0}; ///< Optional multisample anti-aliasing sample count (0 = off, 2, 4, 8)
    GraphicsApi graphicsApi{GraphicsApi::OpenGLES3};
    PixelRef iconPixels{}; ///< Optional initial RGBA8888 window icon (`0xAABBGGRR` / `[R,G,B,A]` bytes)
    bool useDefaultIcon{true}; ///< When `iconPixels` is empty, apply the embedded GuiKit icon if true (`false` disables default icon)
};

/// Function pointer signature for resolving OpenGL / OpenGL ES entry points from a live context.
using GlProcAddressFn = void*(*)(const char* procName);

/// Platform-neutral runtime diagnostics snapshot displayed by the optional `F12` Telemetry HUD.
struct PlatformDiagnostics {
    keel::FixedString<64> platformName{};
    keel::FixedString<64> gpuBackendName{};
    keel::FixedString<64> rendererName{};
    keel::FixedString<32> simdTargetName{};
    keel::FixedString<32> storageDeviceName{};
    keel::FixedString<64> networkEndpoint{};
    keel::FixedString<48> audioBackendName{};
    keel::u32 cpuOnlineCount{1u};
    keel::u32 renderWorkerCount{0u};
    keel::u32 cpuFreqMhz{0u};
    keel::u32 touchpadCount{0u};
    keel::i32 cpuTempC{-1};
    keel::i32 batteryPercent{-1};
    keel::u8 backlightPercent{100u};
    keel::u64 presentCount{0u};
    keel::u64 cursorFlushCount{0u};
    keel::u64 pixelsFlushed{0u};
    keel::u64 gpuSwapCount{0u};
    bool gpu3dActive{false};
    bool hwCursorActive{false};
    bool edidActive{false};
    bool vsyncActive{false};
    bool dataVfsMounted{false};
    bool bootEspMounted{false};
    bool acOnline{true};
};

/// Abstract OS window + native graphics surface contract (SDL3, Win32, X11, Wayland, Emscripten, Headless).
///
/// Single unified platform windowing abstraction across the entire GuiKit ecosystem:
/// decouples OS window lifecycle, input/IME/file-drop dispatch, and swapchain/framebuffer presentation
/// from the 2D rendering canvas (`ICanvas`, e.g. `GlEs3Canvas`, `ThorCanvas`, `SdlCanvas`, `NullCanvas`).
class IPlatformWindow {
public:
    virtual ~IPlatformWindow() = default;

    /// Creates the OS window (and optional GL/ES3 or renderer context) and binds platform callbacks (e.g. clipboard) to `ui`.
    virtual bool Create(const PlatformWindowDesc& desc, Context& ui, WindowHostCallbacks callbacks) = 0;

    /// Releases the native window, graphics context, cursors, and OS handles.
    virtual void Destroy() noexcept = 0;

    /// Polls or sleeps (up to `sleepTimeoutMs`, `-1` for indefinite) for OS events and feeds them into `ui`.
    /// Returns `false` when the window has been closed or the main loop should exit.
    virtual bool PumpEvents(Context& ui, bool reactiveMode, keel::i32 sleepTimeoutMs) = 0;

    /// Thread-safe wakeup that interrupts an idle wait in `PumpEvents()`.
    virtual void WakeUp() noexcept {}

    /// Returns `true` if the host platform requires an inverted callback main loop (e.g. WebAssembly).
    [[nodiscard]] virtual bool UsesMainLoopCallback() const noexcept { return false; }

    /// Starts an inverted main loop, calling `stepFn()` per frame until it returns `false`.
    virtual void RunMainLoopCallback(keel::Function<bool()> stepFn) { keel::unused(stepFn); }

    /// Makes the window's native GL/ES3 context current on the calling thread (no-op for `GraphicsApi::None`).
    virtual bool MakeContextCurrent() noexcept { return true; }

    /// Presents the rendered GPU backbuffer (EGL/WGL swapBuffers; no-op for headless/CPU surfaces).
    virtual void SwapBuffers() noexcept {}

    /// Returns the GL/ES3 procedure loader for the active context, or `nullptr` if no GL context is active.
    [[nodiscard]] virtual GlProcAddressFn GetGlProcAddressFn() const noexcept { return nullptr; }

    /// Returns the underlying native top-level OS window handle (e.g. `HWND` on Win32), or `nullptr`.
    [[nodiscard]] virtual void* GetNativeWindowHandle() const noexcept { return nullptr; }

    /// Optional factory hook allowing a platform window to instantiate its preferred default `ICanvas`
    /// once the native window/renderer is created (e.g. `SdlPlatformWindow` -> `ThorCanvas` or `SdlCanvas`).
    [[nodiscard]] virtual keel::UniquePtr<ICanvas> CreateDefaultCanvas() { return nullptr; }

    /// Optional runtime renderer hot-switch hook: creates an alternate `ICanvas`
    /// (`preferCpu == true` requests a CPU software canvas; `preferCpu == false` requests a direct GPU canvas).
    /// Returns `nullptr` when runtime renderer switching is not supported on this platform window.
    [[nodiscard]] virtual keel::UniquePtr<ICanvas> CreateAlternateCanvas(bool /*preferCpu*/) {
        return nullptr;
    }

    /// Optional hook called when an externally provided `ICanvas` is attached to this window
    /// (e.g. binding `SdlCanvas` to `SDL_Renderer`).
    virtual void AttachCanvas(ICanvas& /*canvas*/) noexcept {}

    /// Optional hook called before the attached `ICanvas` is destroyed so the window can drop any raw pointer to it.
    virtual void DetachCanvas() noexcept {}

    /// Optional hook called when `MainWindow::Initialize()` finishes binding this platform window.
    virtual void OnHostMainWindowBound(MainWindow* /*owner*/) noexcept {}

    /// Optional hook called before `ui.BeginFrame(...)` each frame (e.g. ticking shader caches or clearing renderer).
    virtual void BeginFrameTarget(ICanvas& /*canvas*/, Context& /*ui*/) {}

    /// Optional presentation hook for CPU-framebuffer canvases (`ICanvas::UsesCpuFramebuffer() == true`).
    virtual void PresentCpuFramebuffer(
        const keel::u32* /*pixels*/,
        keel::u32 /*width*/,
        keel::u32 /*height*/,
        keel::u32 /*stride*/,
        SurfacePixelFormat /*format*/,
        keel::ArrayRef<Rect> /*dirtyRects*/,
        bool /*fullRepaint*/,
        ICanvas& /*canvas*/
    ) noexcept {}

    /// Optional presentation hook for direct GPU canvases (`ICanvas::UsesCpuFramebuffer() == false`).
    /// Defaults to calling `SwapBuffers()`.
    virtual void PresentGpuFrame(ICanvas& /*canvas*/) noexcept {
        SwapBuffers();
    }

    /// Optional post-present VSync pacing hook executed after CPU and GPU work timers complete.
    /// Prevents asynchronous swapchain drivers (e.g. Win32 WGL + DWM) from blocking inside
    /// the next frame's CPU command submission.
    virtual void WaitForVBlank() noexcept {}

    /// Returns true if this window hosts a dedicated GPU shader underlay engine (e.g. SDL3 GL shader underlays).
    [[nodiscard]] virtual bool SupportsUnderlayShaders() const noexcept { return false; }

    /// Enables or disables this window's dedicated GPU shader underlay engine.
    virtual void SetUnderlayShadersEnabled(bool /*enabled*/) noexcept {}

    /// Physical backbuffer width in device pixels.
    [[nodiscard]] virtual keel::i32 GetFramebufferWidth() const noexcept = 0;
    /// Physical backbuffer height in device pixels.
    [[nodiscard]] virtual keel::i32 GetFramebufferHeight() const noexcept = 0;
    /// System display scale factor (`physicalPixels / logicalDp`; `1.0f` at 96 DPI or when `highDpi == false`).
    [[nodiscard]] virtual keel::f32 GetDpiScale() const noexcept { return 1.0f; }
    /// Client-area width in logical `dp` (matches the unit of `PlatformWindowDesc::width`).
    [[nodiscard]] virtual keel::i32 GetLogicalWidth() const noexcept {
        const keel::i32 fbW = GetFramebufferWidth();
        if (fbW <= 0) {
            return 0;
        }
        const keel::f32 dpi = GetDpiScale();
        const keel::f32 safeDpi = (dpi > 0.1f) ? dpi : 1.0f;
        return keel::max(1, keel::round_i32(keel::as<keel::f32>(fbW) / safeDpi));
    }
    /// Client-area height in logical `dp` (matches the unit of `PlatformWindowDesc::height`).
    [[nodiscard]] virtual keel::i32 GetLogicalHeight() const noexcept {
        const keel::i32 fbH = GetFramebufferHeight();
        if (fbH <= 0) {
            return 0;
        }
        const keel::f32 dpi = GetDpiScale();
        const keel::f32 safeDpi = (dpi > 0.1f) ? dpi : 1.0f;
        return keel::max(1, keel::round_i32(keel::as<keel::f32>(fbH) / safeDpi));
    }
    [[nodiscard]] virtual keel::f32 GetDisplayPixelsPerMm() const noexcept {
        return (96.0f * GetDpiScale()) / 25.4f;
    }
    [[nodiscard]] virtual bool IsMinimized() const noexcept { return false; }
    [[nodiscard]] virtual bool ShouldRenderFrame() const noexcept { return !IsMinimized(); }
    [[nodiscard]] virtual bool IsLiveResizeFrame() const noexcept { return false; }

    [[nodiscard]] virtual bool IsVsyncEnabled() const noexcept { return true; }
    virtual void SetVsyncEnabled(bool /*enabled*/) noexcept {}

    virtual void SetCursor(CursorType /*cursor*/) noexcept {}
    virtual void SetTextInputActive(bool /*active*/, Rect /*caretRectPx*/) noexcept {}
    virtual void OpenUrl(keel::StringRef /*url*/) const noexcept {}

    // --- Window Management & Client-Side Decorations (CSD) ---
    virtual void SetTitle(keel::StringRef /*title*/) noexcept {}
    virtual void SetWindowIcon(PixelRef /*pixels*/) noexcept {}
    virtual void Minimize() noexcept {}
    virtual void Maximize() noexcept {}
    virtual void Restore() noexcept {}
    virtual void Focus() noexcept {}
    virtual void AllowForegroundTransfer() noexcept {}
    virtual void RequestClose() noexcept {}
    [[nodiscard]] virtual bool IsMaximized() const noexcept { return false; }
    [[nodiscard]] virtual bool IsFocused() const noexcept { return true; }
    [[nodiscard]] virtual bool SupportsCustomTitleBar() const noexcept { return false; }
    /// Returns `true` if the OS/compositor supports native server-side title bars (`SetCustomTitleBar(false)`).
    /// Returns `false` on CSD-only Wayland compositors (e.g. GNOME Mutter without `zxdg_decoration_manager_v1`).
    [[nodiscard]] virtual bool SupportsServerTitleBar() const noexcept { return true; }
    [[nodiscard]] virtual bool IsCustomTitleBar() const noexcept { return false; }
    virtual bool SetCustomTitleBar(bool /*enabled*/) noexcept { return false; }
    virtual void SetWindowCornerStyle(WindowCornerStyle /*style*/) noexcept {}
    virtual void SetWindowBorderColor(keel::Optional<Color> /*color*/) noexcept {}
    virtual void StartSystemMove() noexcept {}
    virtual void StartSystemResize(WindowHitRegion /*edge*/) noexcept {}

    /// Returns `true` when the windowing host supports spawning/managing multiple independent OS windows.
    [[nodiscard]] virtual bool SupportsMultiWindow() const noexcept { return false; }

    /// Returns `true` when the application can programmatically close its top-level OS window.
    [[nodiscard]] virtual bool SupportsWindowClose() const noexcept { return false; }

    /// Returns `true` when the OS/compositor provides external resize borders outside the client area
    /// on Left, Right, and Bottom (e.g. Win32 `WS_THICKFRAME` CSD windows), so `Context::ResolveWindowHitRegion`
    /// only reserves the top interior resize edge (`y < resizeBorderDp`).
    [[nodiscard]] virtual bool HasOuterResizeFrame() const noexcept { return false; }

    /// Returns the thickness in logical `dp` (`physicalPx / dpiScale`) of any OS window border that
    /// composites over the top of the client area in non-maximized CSD mode (e.g. Windows 11
    /// `DWMWA_VISIBLE_FRAME_BORDER_THICKNESS`), or `0.0f` when no top border overlaps the client area.
    [[nodiscard]] virtual keel::f32 GetTopFrameOverlapDp() const noexcept { return 0.0f; }

    // --- Native OS System Dialogs ---
    [[nodiscard]] virtual bool SupportsFileDialogs() const noexcept { return false; }
    virtual FileDialogResult ShowFileDialog(const FileDialogOptions& /*opts*/) {
        return FileDialogResult{.accepted = false, .supported = false, .paths = {}};
    }
    virtual void ShowFileDialogAsync(
        const FileDialogOptions& opts,
        keel::Function<void(FileDialogResult)> onDone
    ) {
        if (onDone) {
            onDone(ShowFileDialog(opts));
        }
    }
    virtual MessageBoxChoice ShowMessageBox(const MessageBoxOptions& /*opts*/) {
        return MessageBoxChoice::Cancel;
    }

    // --- Native Desktop File Manager Integration ---
    [[nodiscard]] virtual bool SupportsFileManagerReveal() const noexcept { return false; }
    virtual bool RevealInFileManager(keel::StringRef /*path*/, bool /*selectItem*/ = true) const noexcept {
        return false;
    }

    // --- Virtual Filesystem Host Transfer (WebAssembly / Sandboxed Hosts) ---
    [[nodiscard]] virtual bool SupportsVirtualFileTransfer() const noexcept { return false; }
    virtual void ImportVirtualFilesAsync(
        keel::StringRef /*destDir*/,
        keel::ArrayRef<FileDialogFilter> /*filters*/,
        bool /*allowMultiple*/,
        keel::Function<void(FileDialogResult)> onDone
    ) {
        if (onDone) {
            onDone(FileDialogResult{.accepted = false, .supported = false, .paths = {}});
        }
    }
    virtual bool DownloadVirtualFileToHost(
        keel::StringRef /*vfsPath*/,
        keel::StringRef /*suggestedName*/ = {}
    ) const {
        return false;
    }
    virtual void SyncVirtualFilesystem() const noexcept {}

    /// Queries the OS/browser preferred color scheme (`ThemeMode::Dark` or `ThemeMode::Light`),
    /// or `keel::kNullOpt` if unavailable or unknown.
    [[nodiscard]] virtual keel::Optional<ThemeMode> QuerySystemTheme() const noexcept { return QueryOsSystemTheme(); }

        /// Human-readable platform identifier (e.g. "SDL3", "Win32 + WGL", "X11 + EGL", "Headless").
    [[nodiscard]] virtual keel::StringRef GetPlatformName() const noexcept = 0;

    /// Populates optional runtime/hardware diagnostics for the `F12` telemetry overlay.
    virtual void QueryPlatformDiagnostics(PlatformDiagnostics& out) const noexcept {
        out.platformName.assign(GetPlatformName());
        out.vsyncActive = IsVsyncEnabled();
    }
};

/// Factory callback that instantiates an `ICanvas` bound to an already-created `IPlatformWindow`
/// (e.g. constructing a `GlEs3Canvas` after the native GL/EGL context is current).
using PlatformCanvasFactory = keel::Function<keel::UniquePtr<ICanvas>(IPlatformWindow& window)>;

/// Default platform registration descriptor populated by a windowing module (`guikit::sdl` or `guikit::native`).
struct PlatformRegistration {
    keel::UniquePtr<IPlatformWindow> (*createWindow)() = nullptr;
    keel::UniquePtr<ICanvas> (*createCanvas)(IPlatformWindow& window) = nullptr;
    GraphicsApi graphicsApi{GraphicsApi::None};
};

/// Returns the active runtime SIMD target name (e.g. "AVX2", "SSE4", "NEON", "RVV", "LSX", "Scalar").
[[nodiscard]] keel::StringRef GetActiveSimdTargetName() noexcept;

/// Registers the default platform window & canvas factory used by `MainWindow` when no explicit window is injected.
void RegisterDefaultPlatform(PlatformRegistration reg) noexcept;

/// Returns the currently registered default platform descriptor.
[[nodiscard]] PlatformRegistration GetDefaultPlatform() noexcept;

} // namespace guikit
