#pragma once

#include "guikit/backend/i_platform_window.hpp"
#include "guikit/backend/vector_backend.hpp"
#include "guikit/context.hpp"
#include "guikit/core/frame_metrics.hpp"
#include "guikit/core/i18n.hpp"
#include "guikit/overlays/file_picker_modal.hpp"
#include "keel/array.h"
#include "keel/core.h"

namespace guikit {

/// Configuration options for initializing a `guikit::MainWindow` application host.
///
/// All window dimension fields (`width`, `height`, `minWidth`, `minHeight`) are specified in **logical `dp`**
/// of the client area (`1 dp == 1 physical pixel` at `100%` display scale or when `highDpi == false`),
/// matching `GetLogicalWidth()` / `GetLogicalHeight()` and `GetRestoredLogicalWidth()` / `GetRestoredLogicalHeight()`.
struct MainWindowConfig {
    keel::FixedString<128> title{"GuiKit Application"};
    keel::i32 width = 1380;     ///< Initial client-area width in logical `dp`
    keel::i32 height = 800;     ///< Initial client-area height in logical `dp`
    keel::i32 minWidth = 320;   ///< Minimum client-area width in logical `dp`
    keel::i32 minHeight = 240;  ///< Minimum client-area height in logical `dp`
    bool resizable = true;
    bool maximized = false;
    bool fullscreen = false;
    bool borderless = false;
    bool customTitleBar = false; ///< Hide OS title bar while preserving native frame, shadow, snap & resize (CSD)
    bool highDpi = true;
    bool vsync = true;
    bool reactiveMode = true;
    bool gpuShaders = true;
    keel::i32 msaaSamples = 0;  ///< Optional default framebuffer MSAA sample count (0 = off, 4 = 4x MSAA)
    bool debugShortcuts = true; ///< Enables Ctrl+I / Ctrl+Shift+C (Inspect) and Ctrl+Shift+B (Bounds)
    bool scaleShortcuts = true; ///< Enables Ctrl+Plus / Ctrl+Minus / Ctrl+0 UI shell scaling
    bool autoShellScope = true; ///< Wraps OnRender() in a root Column with shellTheme (shell zoom is always frame-wide)
    keel::i32 idleHeartbeatMs = 500;  ///< Periodic wakeup interval in reactive mode (-1 to disable)
    keel::f32 targetFps = 60.0f;      ///< Target frame rate for telemetry budget and non-VSync frame pacing
    keel::f32 initialScale = 1.0f;    ///< Initial shell UI scale, snapped to the nearest `MainWindow::kScaleValues` preset
    ThemeMode initialThemeMode = ThemeMode::Dark;
    keel::Optional<ThemePreset> initialThemePreset = keel::kNullOpt; ///< Optional curated theme preset (overrides `initialThemeMode`)
    bool followSystemTheme = false; ///< If true (and `initialTheme` / `initialThemePreset` are unset), adopts OS dark/light theme on startup
    keel::f32 initialDensity = 1.0f; ///< Initial layout gap/padding density multiplier (1.0f = standard)
    ShellStyle initialShellStyle = ShellStyle::Docked;
    keel::Optional<UiTheme> initialTheme = keel::kNullOpt; ///< Optional complete initial theme override
    keel::Optional<Locale> initialLocale = keel::kNullOpt; ///< Optional initial UI locale (`Locale::Russian()`, etc.)
    bool followSystemLocale = false; ///< If true (and `initialLocale` is unset), adopts host OS / browser locale on startup
    TextRenderSettings textRender{};                       ///< Initial text anti-aliasing, hinting, gamma & contrast settings
    VectorCanvasFactory canvasFactory = nullptr;           ///< Optional per-window custom `ICanvas` factory override
    PixelRef iconPixels{};                                      ///< Optional initial RGBA8888 window icon (copied into `MainWindow` on construction; takes precedence over `iconAsset`)
    keel::FixedString<128> iconAsset{"assets/guikit-icon-inter850-1024.png"}; ///< Embedded/registered asset path for default window icon (empty `""` to disable)
};

class GuiAutomationEngine;

/// Platform-agnostic window and application loop host for GuiKit applications.
/// Lives in `guikit::core` with zero OS, windowing, or widget dependencies.
/// Composes a single `IPlatformWindow` + `ICanvas` directly (supports both single-window `Run()`
/// and multi-window cooperative `Initialize()` / `StepFrame()` / `Shutdown()` hosting).
class MainWindow {
public:
    using RenderCallback = keel::Function<void(Context& ui)>;

    explicit MainWindow(
        MainWindowConfig config = {},
        keel::UniquePtr<IPlatformWindow> window = nullptr,
        keel::UniquePtr<ICanvas> canvas = nullptr,
        GraphicsApi graphicsApi = GraphicsApi::None
    );

    MainWindow(
        MainWindowConfig config,
        keel::UniquePtr<IPlatformWindow> window,
        PlatformCanvasFactory canvasFactory,
        GraphicsApi graphicsApi = GraphicsApi::OpenGLES3
    );

    virtual ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    /// Initializes the OS window, graphics context, canvas, and calls `OnInit()`.
    /// Enables cooperative multi-window loops via `StepFrame()` + `Shutdown()`.
    bool Initialize();

    /// Pumps OS events and renders one frame if needed. Returns `false` when the window has closed.
    bool StepFrame();

    /// Releases the canvas, framebuffer, and OS window after calling `OnShutdown()`.
    void Shutdown() noexcept;

    /// Initializes the window and enters the main application loop until closed.
    keel::i32 Run();

    /// Convenience overload that runs the main loop using the provided per-frame `renderCallback`.
    keel::i32 Run(RenderCallback renderCallback);

    /// Sets the per-frame render callback (useful before `Initialize()` / `StepFrame()`).
    void SetRenderCallback(RenderCallback renderCallback) noexcept {
        m_renderCallback = keel::move(renderCallback);
    }

    /// Requests the window loop to terminate cleanly at the end of the current step.
    void Close() noexcept { m_running = false; }

    /// Returns true while the window is initialized and running.
    [[nodiscard]] bool IsRunning() const noexcept { return m_initialized && m_running; }

    /// Thread-safe wakeup signal: interrupts reactive idle sleep immediately so a new frame is rendered.
    void WakeUp() noexcept;

    /// Opens an external URL in the user's default system browser via the active `IPlatformWindow`.
    void OpenUrl(keel::StringRef url) const noexcept;

    /// Window management & native OS dialog convenience helpers.
    void SetTitle(keel::StringRef title) noexcept;
    [[nodiscard]] keel::StringRef GetTitle() const noexcept { return m_config.title.as_ref(); }
    void SetWindowIcon(PixelRef pixels);
    bool SetWindowIconAsset(keel::StringRef assetPath);
    void Minimize() noexcept;
    void Maximize() noexcept;
    void Restore() noexcept;
    void Focus() noexcept;
    void AllowForegroundTransfer() noexcept;
    [[nodiscard]] bool IsMaximized() const noexcept;
    [[nodiscard]] bool IsFocused() const noexcept;
    [[nodiscard]] bool SupportsCustomTitleBar() const noexcept;
    [[nodiscard]] bool SupportsServerTitleBar() const noexcept;
    [[nodiscard]] bool SupportsMultiWindow() const noexcept;
    [[nodiscard]] bool SupportsWindowClose() const noexcept;
    [[nodiscard]] bool IsCustomTitleBar() const noexcept;
    bool SetCustomTitleBar(bool enabled) noexcept;
    void SetWindowCornerStyle(WindowCornerStyle style) noexcept;
    [[nodiscard]] WindowCornerStyle GetWindowCornerStyle() const noexcept;
    [[nodiscard]] FileDialogResult ShowFileDialog(const FileDialogOptions& opts);
    void ShowFileDialogAsync(const FileDialogOptions& opts, keel::Function<void(FileDialogResult)> onDone);
    [[nodiscard]] MessageBoxChoice ShowMessageBox(const MessageBoxOptions& opts);
    [[nodiscard]] bool SupportsFileManagerReveal() const noexcept;
    bool RevealInFileManager(keel::StringRef path, bool selectItem = true) const noexcept;
    [[nodiscard]] bool SupportsVirtualFileTransfer() const noexcept;
    void ImportVirtualFilesAsync(
        keel::StringRef destDir,
        keel::ArrayRef<FileDialogFilter> filters,
        bool allowMultiple,
        keel::Function<void(FileDialogResult)> onDone
    );
    bool DownloadVirtualFileToHost(keel::StringRef vfsPath, keel::StringRef suggestedName = {}) const;
    void SyncVirtualFilesystem() const noexcept;
    void SetVirtualFsRootBoundary(keel::StringRef rootBoundary);
    [[nodiscard]] keel::StringRef GetVirtualFsRootBoundary() const noexcept { return m_ui.GetVirtualFsRootBoundary(); }

    // =========================================================================
    // Subsystems & State Accessors
    // =========================================================================

    [[nodiscard]] Context& GetUi() noexcept { return m_ui; }
    [[nodiscard]] const Context& GetUi() const noexcept { return m_ui; }

    [[nodiscard]] IPlatformWindow* GetPlatformWindow() noexcept { return m_window.get(); }
    [[nodiscard]] const IPlatformWindow* GetPlatformWindow() const noexcept { return m_window.get(); }

    [[nodiscard]] ICanvas& GetCanvas() noexcept;
    [[nodiscard]] const ICanvas& GetCanvas() const noexcept;

    [[nodiscard]] const FrameMetrics& GetMetrics() const noexcept { return m_metrics; }
    [[nodiscard]] const MainWindowConfig& GetConfig() const noexcept { return m_config; }

    /// Physical backbuffer width in device pixels (alias for `GetFramebufferWidth()`).
    [[nodiscard]] keel::i32 GetWidth() const noexcept;
    /// Physical backbuffer height in device pixels (alias for `GetFramebufferHeight()`).
    [[nodiscard]] keel::i32 GetHeight() const noexcept;
    /// Physical backbuffer width in device pixels.
    [[nodiscard]] keel::i32 GetFramebufferWidth() const noexcept;
    /// Physical backbuffer height in device pixels.
    [[nodiscard]] keel::i32 GetFramebufferHeight() const noexcept;
    /// Current client-area width in logical `dp` (symmetric with `MainWindowConfig::width`).
    [[nodiscard]] keel::i32 GetLogicalWidth() const noexcept;
    /// Current client-area height in logical `dp` (symmetric with `MainWindowConfig::height`).
    [[nodiscard]] keel::i32 GetLogicalHeight() const noexcept;
    /// Last non-minimized, non-maximized, non-fullscreen client-area width in logical `dp` (ideal for persisting window size).
    [[nodiscard]] keel::i32 GetRestoredLogicalWidth() const noexcept { return m_restoredLogicalWidth; }
    /// Last non-minimized, non-maximized, non-fullscreen client-area height in logical `dp` (ideal for persisting window size).
    [[nodiscard]] keel::i32 GetRestoredLogicalHeight() const noexcept { return m_restoredLogicalHeight; }
    [[nodiscard]] keel::f32 GetDpiScale() const noexcept;
    [[nodiscard]] keel::f32 GetDisplayPixelsPerMm() const noexcept;
    [[nodiscard]] bool IsLiveResizeFrame() const noexcept;
    [[nodiscard]] bool IsMinimized() const noexcept;

    // =========================================================================
    // Engine & Shell Runtime Controls
    // =========================================================================

    [[nodiscard]] bool IsVsyncEnabled() const noexcept;
    void SetVsyncEnabled(bool enabled) noexcept;

    [[nodiscard]] bool IsReactiveMode() const noexcept { return m_reactiveMode; }
    void SetReactiveMode(bool enabled) noexcept;

    [[nodiscard]] bool IsGpuShadersEnabled() const noexcept;
    [[nodiscard]] bool IsGpuShadersAvailable() const noexcept;
    void SetGpuShadersEnabled(bool enabled) noexcept;

    [[nodiscard]] bool IsTelemetryHudVisible() const noexcept { return m_telemetryHudVisible; }
    void SetTelemetryHudVisible(bool visible) noexcept;

    /// Switches between GPU and CPU renderers via `IPlatformWindow::CreateAlternateCanvas(...)`.
    /// When invoked mid-frame (e.g. from `F11` / `Primary+Shift+R`), the switch is deferred safely
    /// until the start of the next frame.
    bool ToggleRendererBackend();

    /// Returns true when the active canvas owns a persistent CPU framebuffer safe for partial dirty-rect redraws.
    [[nodiscard]] bool IsDirtyRectAvailable() const noexcept;

    /// Returns (lazily creating on first access) the JSON-RPC 2.0 automation & remote-debug engine for this window.
    [[nodiscard]] GuiAutomationEngine& GetAutomation();
    [[nodiscard]] GuiAutomationEngine* FindAutomation() noexcept { return m_automation.get(); }

    /// Forces one synchronous UI frame render (used by `GuiAutomationEngine` / `GuiTestHarness`).
    void StepRenderFrameNow() { RenderFrame(); }

    /// Reads the active canvas or CPU framebuffer pixels as top-left straight-alpha RGBA8888.
    [[nodiscard]] bool ReadFramebufferRgba(keel::Array<keel::u32>& outRgba, keel::u32& outW, keel::u32& outH);

    [[nodiscard]] const TextRenderSettings& GetTextRenderSettings() const noexcept;
    void SetTextRenderSettings(const TextRenderSettings& settings) noexcept;

    /// Replaces the root application `Locale` (strings, regional number/date formats, plural rules, and catalog).
    void SetLocale(const Locale& locale) noexcept;
    [[nodiscard]] const Locale& GetLocale() const noexcept { return m_ui.GetLocale(); }

    /// Appends a fallback font (`.ttf`, `.ttc`, `.otf`) from `Assets` or filesystem for CJK / extended scripts.
    bool AddFallbackFontFile(keel::StringRef path);
    /// Appends a fallback font directly from memory for CJK / extended scripts.
    bool AddFallbackFontMemory(keel::ArrayRef<keel::u8> data, bool copyData = true);
    /// Clears all registered fallback fonts on the active canvas.
    void ClearFallbackFonts() noexcept;

    [[nodiscard]] UiTheme& GetShellTheme() noexcept { return m_shellTheme; }
    [[nodiscard]] const UiTheme& GetShellTheme() const noexcept { return m_shellTheme; }
    void SetShellTheme(const UiTheme& theme) noexcept;

    [[nodiscard]] ThemePreset GetShellThemePreset() const noexcept { return m_shellTheme.preset; }
    void SetShellThemePreset(ThemePreset preset) noexcept;

    [[nodiscard]] SyntaxPreset GetShellSyntaxPreset() const noexcept { return m_shellTheme.syntaxPreset; }
    void SetShellSyntaxPreset(SyntaxPreset preset) noexcept;

    [[nodiscard]] keel::Optional<ThemeMode> QuerySystemTheme() const noexcept;

    [[nodiscard]] bool IsShellLightMode() const noexcept { return m_shellLightMode; }
    void SetShellLightMode(bool lightMode) noexcept;

    [[nodiscard]] bool IsShellFloating() const noexcept { return m_shellFloating; }
    void SetShellFloating(bool floating) noexcept;

    /// Shell UI scale is always one of `kScaleValues`.
    [[nodiscard]] keel::f32 GetShellScale() const noexcept { return m_shellScale; }
    /// Snaps `scale` to the nearest `kScaleValues` preset.
    void SetShellScale(keel::f32 scale) noexcept;
    [[nodiscard]] keel::usize GetShellScaleIndex() const noexcept { return m_shellScaleIndex; }
    void SetShellScaleIndex(keel::usize index) noexcept;
    /// Moves `steps` presets up (positive) or down (negative), clamped to the preset range.
    void StepShellScale(keel::i32 steps) noexcept;

    static constexpr keel::StaticArray<keel::f32, 7> kScaleValues = {{0.75f, 0.9f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f}};
    static constexpr keel::StaticArray<keel::StringRef, 7> kScaleLabels = {{
        "75%",
        "90%",
        "100%",
        "125%",
        "150%",
        "175%",
        "200%"
    }};

    static constexpr keel::StaticArray<keel::i32, 5> kHeartbeatMsValues = {{-1, 250, 500, 1000, 2000}};
    static constexpr keel::StaticArray<keel::StringRef, 5> kHeartbeatLabels = {{
        "Heartbeat: Off",
        "Heartbeat: 4 Hz",
        "Heartbeat: 2 Hz",
        "Heartbeat: 1 Hz",
        "Heartbeat: 0.5 Hz"
    }};

protected:
    /// Called once after the `IPlatformWindow`, `ICanvas`, and `Context` have been initialized.
    virtual void OnInit() {}

    /// Called every frame to construct the immediate-mode UI tree.
    virtual void OnRender(Context& ui);

    /// Called when the window physical backbuffer dimensions change (`width` and `height` are device pixels).
    virtual void OnResize(keel::i32 width, keel::i32 height) {
        keel::unused(width);
        keel::unused(height);
    }

    /// Called when the user or OS requests the window to close.
    /// Return `true` to allow closing, or `false` to veto and keep the window open.
    virtual bool OnCloseRequested() { return true; }

    /// Called once before the window and GPU resources are destroyed.
    virtual void OnShutdown() {}

private:
    void ReleaseResources() noexcept;
    bool ApplyRendererBackendToggle();
    void PrepareFrameTarget();
    void PresentFrame(bool forcePresent);
    void PaceFrame(keel::f64 elapsedMs, bool presented) noexcept;
    void RenderFrame();
    void SyncWindowFrameAppearance() noexcept;
    void SyncRestoredLogicalSize() noexcept;
    void AdoptIconPixels(PixelRef pixels);

    MainWindowConfig m_config;
    keel::i32 m_restoredLogicalWidth{1380};
    keel::i32 m_restoredLogicalHeight{800};
    keel::Array<keel::u32> m_ownedIconPixels;
    keel::UniquePtr<IPlatformWindow> m_window;
    PlatformCanvasFactory m_canvasFactory;
    keel::UniquePtr<ICanvas> m_canvas;
    GraphicsApi m_graphicsApi{GraphicsApi::None};
    bool m_hasExplicitWindow{false};
    RenderCallback m_renderCallback;

    Context m_ui;
    FrameMetrics m_metrics;

    keel::Array<keel::u32> m_cpuFramebuffer;
    keel::u32 m_fbWidth{0};
    keel::u32 m_fbHeight{0};

    UiTheme m_shellTheme = UiTheme::Dark();
    keel::Optional<WindowCornerStyle> m_windowCornerOverride{keel::kNullOpt};
    bool m_shellLightMode = false;
    bool m_shellFloating = false;
    keel::f32 m_shellScale = 1.0f;
    keel::usize m_shellScaleIndex = 2; // kScaleValues[2] == 1.0f

    bool m_initialized = false;
    bool m_running = false;
    bool m_reactiveMode = true;
    bool m_gpuShadersEnabled = true;
    bool m_hasExplicitLocale = false;
    bool m_inRenderFrame = false;
    bool m_pendingRendererToggle = false;
    bool m_telemetryHudVisible = false;
    keel::StaticArray<keel::f32, 60> m_hudCpuMsHistory{};
    keel::usize m_hudHistoryHead = 0u;
    keel::usize m_hudHistoryCount = 0u;
    keel::u32 m_lastSceneDirtyCount = 0u;
    bool m_lastSceneFullRepaint = true;
    keel::u64 m_lastHudVisualHash = 0u;
    keel::u64 m_lastHudMetricHash = 0u;
    keel::u64 m_lastHudRefreshNs = 0u;
    Rect m_lastHudRect{};
    FilePickerModal m_filePickerModal{};
    keel::Function<void(FileDialogResult)> m_filePickerCallback{};
    keel::UniquePtr<GuiAutomationEngine> m_automation{};
};

/// Cooperative multi-window event & render loop: initializes all provided `MainWindow` instances
/// and steps them until every window has closed.
keel::i32 RunWindows(keel::ArrayRef<MainWindow*> windows);

} // namespace guikit
