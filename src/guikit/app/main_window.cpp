#include "guikit/app/main_window.hpp"

#include "guikit/app/automation.hpp"
#include "guikit/backend/i_html_surface_provider.hpp"
#include "guikit/backend/null_canvas.hpp"
#include "guikit/core/assets.hpp"
#include "guikit/graphics/graphics_simd.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/surfaces/card.hpp"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/math.h"
#include "keel/time.h"
#if !defined(KEEL_FREESTANDING)
#include "keel/thread_pool.h"
#endif

namespace guikit {

namespace {

PlatformRegistration g_defaultPlatform{};
IHtmlSurfaceProvider* g_defaultHtmlSurfaceProvider{nullptr};

} // namespace

void RegisterDefaultPlatform(PlatformRegistration reg) noexcept {
    g_defaultPlatform = reg;
}

void SetDefaultHtmlSurfaceProvider(IHtmlSurfaceProvider* provider) noexcept {
    g_defaultHtmlSurfaceProvider = provider;
}

IHtmlSurfaceProvider* GetDefaultHtmlSurfaceProvider() noexcept {
    return g_defaultHtmlSurfaceProvider;
}

keel::StringRef GetActiveSimdTargetName() noexcept {
    return detail::GetActiveHighwayTargetName();
}

PlatformRegistration GetDefaultPlatform() noexcept {
    return g_defaultPlatform;
}

MainWindow::MainWindow(
    MainWindowConfig config,
    keel::UniquePtr<IPlatformWindow> window,
    keel::UniquePtr<ICanvas> canvas,
    GraphicsApi graphicsApi
)
    : m_config(keel::move(config))
    , m_restoredLogicalWidth(keel::max(1, m_config.width))
    , m_restoredLogicalHeight(keel::max(1, m_config.height))
    , m_window(keel::move(window))
    , m_canvas(keel::move(canvas))
    , m_graphicsApi(graphicsApi)
    , m_hasExplicitWindow(m_window != nullptr)
    , m_shellTheme(m_config.initialTheme.has_value()
                   ? *m_config.initialTheme
                   : (m_config.initialThemePreset.has_value()
                      ? UiTheme::FromPreset(*m_config.initialThemePreset)
                      : (m_config.initialThemeMode == ThemeMode::Light
                         ? UiTheme::Light()
                         : UiTheme::Dark())))
    , m_shellLightMode(m_shellTheme.mode == ThemeMode::Light)
    , m_shellFloating(m_config.initialTheme.has_value()
                      ? (m_shellTheme.shellStyle == ShellStyle::Floating)
                      : (m_config.initialShellStyle == ShellStyle::Floating))
    , m_reactiveMode(m_config.reactiveMode)
    , m_gpuShadersEnabled(m_config.gpuShaders) {
    if (!m_config.initialTheme.has_value()) {
        m_shellTheme.SetShellStyle(m_config.initialShellStyle);
    }
    if (!m_config.iconPixels.Empty()) {
        AdoptIconPixels(m_config.iconPixels);
    } else {
        m_config.iconPixels = {};
    }
    m_ui.SetDensity(m_config.initialDensity);
    if (m_config.initialLocale.has_value()) {
        m_ui.SetLocale(*m_config.initialLocale);
        m_hasExplicitLocale = true;
    }
    m_ui.SetOpenUrlCallback([this](keel::StringRef url) { OpenUrl(url); });
    SetShellScale(m_config.initialScale);
}

void MainWindow::AdoptIconPixels(PixelRef pixels) {
    m_ownedIconPixels.clear();
    if (pixels.Empty()) {
        m_config.iconPixels = {};
        return;
    }
    m_ownedIconPixels.append(pixels.Flat());
    m_config.iconPixels = PixelRef(m_ownedIconPixels.as_ref(), pixels.Width(), pixels.Height());
}

MainWindow::MainWindow(
    MainWindowConfig config,
    keel::UniquePtr<IPlatformWindow> window,
    PlatformCanvasFactory canvasFactory,
    GraphicsApi graphicsApi
)
    : MainWindow(keel::move(config), keel::move(window), keel::UniquePtr<ICanvas>{}, graphicsApi) {
    m_canvasFactory = keel::move(canvasFactory);
}

MainWindow::~MainWindow() {
    ReleaseResources();
}

bool MainWindow::Initialize() {
    if (m_initialized) {
        return true;
    }

    PlatformRegistration reg = GetDefaultPlatform();
    if (!m_window) {
        if (reg.createWindow == nullptr) {
            keel::eprintln("guikit::MainWindow::Initialize() failed: no default IPlatformWindow registered or provided.");
            return false;
        }
        m_window = reg.createWindow();
        if (!m_window) {
            keel::eprintln("guikit::MainWindow::Initialize() failed: default platform window factory returned null.");
            return false;
        }
        if (!m_hasExplicitWindow) {
            m_graphicsApi = reg.graphicsApi;
            if (!m_canvas && !m_canvasFactory && reg.createCanvas != nullptr) {
                auto createFn = reg.createCanvas;
                m_canvasFactory = [createFn](IPlatformWindow& w) -> keel::UniquePtr<ICanvas> {
                    return createFn(w);
                };
            }
        }
    }

    m_ui.SetTheme(m_shellTheme);
    m_ui.SetClearColor(m_shellTheme.palette.background);
    m_ui.SetIdleHeartbeatMs(m_config.idleHeartbeatMs);

    WindowHostCallbacks hostCallbacks{
        .onCloseRequested = [this]() -> bool {
            SyncRestoredLogicalSize();
            if (OnCloseRequested()) {
                m_running = false;
                return true;
            }
            return false;
        },
        .onResize = [this](keel::i32 w, keel::i32 h) {
            SyncRestoredLogicalSize();
            OnResize(w, h);
        },
        .onLiveResizeRender = [this]() {
            RenderFrame();
        },
        .onHitTest = [this](Vec2 logicalPos) -> WindowHitRegion {
            const keel::f32 zoom = (m_ui.GetRootZoom() > 0.01f) ? m_ui.GetRootZoom() : 1.0f;
            return m_ui.ResolveWindowHitRegion({logicalPos.x / zoom, logicalPos.y / zoom});
        }
    };

    PlatformWindowDesc desc{};
    desc.title = m_config.title;
    desc.width = m_config.width;
    desc.height = m_config.height;
    desc.minWidth = m_config.minWidth;
    desc.minHeight = m_config.minHeight;
    desc.resizable = m_config.resizable;
    desc.maximized = m_config.maximized;
    desc.fullscreen = m_config.fullscreen;
    desc.borderless = m_config.borderless;
    desc.customTitleBar = m_config.customTitleBar;
    desc.highDpi = m_config.highDpi;
    desc.vsync = m_config.vsync;
    desc.gpuShaders = m_config.gpuShaders;
    desc.msaaSamples = m_config.msaaSamples;
    desc.graphicsApi = m_graphicsApi;
    desc.useDefaultIcon = false;

    keel::Array<keel::u32> decodedIconPixels;
    if (!m_config.iconPixels.Empty()) {
        desc.iconPixels = m_config.iconPixels;
    } else if (!m_config.iconAsset.empty()) {
        if (const auto asset = Assets::Find(m_config.iconAsset.as_ref()); asset && !asset->Empty()) {
            keel::u32 iconW = 0u;
            keel::u32 iconH = 0u;
            if (DecodeImageFromMemory(asset->Bytes(), iconW, iconH, decodedIconPixels) &&
                iconW > 0u && iconH > 0u) {
                desc.iconPixels = PixelRef(decodedIconPixels.as_ref(), iconW, iconH);
            }
        }
    }

    if (!m_window->Create(desc, m_ui, keel::move(hostCallbacks))) {
        return false;
    }
    m_window->OnHostMainWindowBound(this);
    SyncRestoredLogicalSize();

    m_ui.SetWindowHostService(WindowHostService{
        .setTitle = [this](keel::StringRef title) { SetTitle(title); },
        .getTitle = [this]() -> keel::String { return keel::String::from(m_config.title.as_ref()); },
        .setWindowIcon = [this](PixelRef pixels) { SetWindowIcon(pixels); },
        .minimize = [this]() { Minimize(); },
        .maximize = [this]() { Maximize(); },
        .restore = [this]() { Restore(); },
        .requestClose = [this]() {
            if (m_window) {
                m_window->RequestClose();
            } else if (OnCloseRequested()) {
                m_running = false;
            }
        },
        .isMaximized = [this]() -> bool { return IsMaximized(); },
        .isFocused = [this]() -> bool { return IsFocused(); },
        .supportsCustomTitleBar = [this]() -> bool { return SupportsCustomTitleBar(); },
        .supportsServerTitleBar = [this]() -> bool { return SupportsServerTitleBar(); },
        .isCustomTitleBar = [this]() -> bool { return IsCustomTitleBar(); },
        .setCustomTitleBar = [this](bool enabled) -> bool { return SetCustomTitleBar(enabled); },
        .isResizable = [this]() -> bool { return m_config.resizable; },
        .hasOuterResizeFrame = [this]() -> bool { return m_window && m_window->HasOuterResizeFrame(); },
        .getTopFrameOverlapDp = [this]() -> keel::f32 { return m_window ? m_window->GetTopFrameOverlapDp() : 0.0f; },
        .startSystemMove = [this]() {
            if (m_window) {
                m_window->StartSystemMove();
            }
        },
        .startSystemResize = [this](WindowHitRegion edge) {
            if (m_window) {
                m_window->StartSystemResize(edge);
            }
        },
        .supportsFileDialogs = [this]() -> bool { return m_window && m_window->SupportsFileDialogs(); },
        .supportsMultiWindow = [this]() -> bool { return SupportsMultiWindow(); },
        .supportsWindowClose = [this]() -> bool { return SupportsWindowClose(); },
        .showFileDialog = [this](const FileDialogOptions& opts) -> FileDialogResult {
            return ShowFileDialog(opts);
        },
        .showFileDialogAsync = [this](const FileDialogOptions& opts, keel::Function<void(FileDialogResult)> onDone) {
            ShowFileDialogAsync(opts, keel::move(onDone));
        },
        .showMessageBox = [this](const MessageBoxOptions& opts) -> MessageBoxChoice {
            return ShowMessageBox(opts);
        },
        .supportsFileManagerReveal = [this]() -> bool {
            return SupportsFileManagerReveal();
        },
        .revealInFileManager = [this](keel::StringRef path, bool selectItem) -> bool {
            return RevealInFileManager(path, selectItem);
        },
        .supportsVirtualFileTransfer = [this]() -> bool {
            return SupportsVirtualFileTransfer();
        },
        .importVirtualFilesAsync = [this](
            keel::StringRef destDir,
            keel::ArrayRef<FileDialogFilter> filters,
            bool allowMultiple,
            keel::Function<void(FileDialogResult)> onDone
        ) {
            ImportVirtualFilesAsync(destDir, filters, allowMultiple, keel::move(onDone));
        },
        .downloadVirtualFileToHost = [this](keel::StringRef vfsPath, keel::StringRef suggestedName) -> bool {
            return DownloadVirtualFileToHost(vfsPath, suggestedName);
        },
        .syncVirtualFilesystem = [this]() {
            SyncVirtualFilesystem();
        }
    });

    if (!m_window->MakeContextCurrent()) {
        m_window->Destroy();
        return false;
    }

    if (!m_canvas) {
        if (m_canvasFactory) {
            m_canvas = m_canvasFactory(*m_window);
        } else if (m_config.canvasFactory != nullptr) {
            m_canvas = m_config.canvasFactory(true);
        } else if (auto defaultCanvas = m_window->CreateDefaultCanvas()) {
            m_canvas = keel::move(defaultCanvas);
        } else {
            m_canvas = CreateVectorCanvas(true);
        }
    }
    if (!m_canvas) {
        m_canvas = keel::make_unique<NullCanvas>();
    }

    m_window->AttachCanvas(*m_canvas);
    m_gpuShadersEnabled = m_config.gpuShaders;
    m_window->SetUnderlayShadersEnabled(m_gpuShadersEnabled);
    const bool effectiveGpuShaders = m_gpuShadersEnabled &&
        (m_window->SupportsUnderlayShaders() || m_canvas->SupportsGpuShaders());
    m_canvas->SetGpuShadersEnabled(effectiveGpuShaders || m_gpuShadersEnabled);

    if (!m_canvas->UsesCpuFramebuffer()) {
        // Double/triple-buffered GPU swapchains do not preserve backbuffer contents across SwapBuffers()
        m_ui.SetDirtyRectEnabled(false);
    }

    m_canvas->SetTextRenderSettings(m_config.textRender);

    if (m_config.followSystemTheme &&
        !m_config.initialTheme.has_value() &&
        !m_config.initialThemePreset.has_value()) {
        if (const keel::Optional<ThemeMode> sysTheme = QuerySystemTheme(); sysTheme.has_value()) {
            SetShellLightMode(*sysTheme == ThemeMode::Light);
        }
    }

    if (m_config.followSystemLocale && !m_hasExplicitLocale) {
        if (const auto sysLocale = QueryOsLocaleTag(); sysLocale.has_value()) {
            m_ui.SetLocale(Locale::FromTag(sysLocale->as_ref()));
        }
    }

    m_initialized = true;
    m_running = true;
    OnInit();

    // Synchronize m_shellTheme if OnInit() customized m_ui.GetTheme() directly
    const UiTheme& postInitTheme = m_ui.GetTheme();
    if (postInitTheme.preset != m_shellTheme.preset ||
        postInitTheme.mode != m_shellTheme.mode ||
        postInitTheme.shellStyle != m_shellTheme.shellStyle ||
        postInitTheme.palette.background != m_shellTheme.palette.background ||
        postInitTheme.palette.surface != m_shellTheme.palette.surface ||
        postInitTheme.palette.accent != m_shellTheme.palette.accent) {
        m_shellTheme = postInitTheme;
        m_shellLightMode = (m_shellTheme.mode == ThemeMode::Light);
        m_shellFloating = (m_shellTheme.shellStyle == ShellStyle::Floating);
    }
    SyncWindowFrameAppearance();
    return true;
}

void MainWindow::Shutdown() noexcept {
    if (!m_initialized) {
        return;
    }
    SyncRestoredLogicalSize();
    m_running = false;
    OnShutdown();
    ReleaseResources();
}

void MainWindow::ReleaseResources() noexcept {
    if (!m_initialized) {
        return;
    }
    SyncRestoredLogicalSize();
    m_running = false;
    m_ui.SetWindowHostService(WindowHostService{});
    m_ui.SetClipboardCallbacks({}, {});
    m_ui.ClearCanvas();
    m_initialized = false;
    m_cpuFramebuffer.clear();
    m_fbWidth = 0;
    m_fbHeight = 0;
    if (m_window) {
        keel::discard(m_window->MakeContextCurrent());
        m_window->DetachCanvas();
    }
    m_canvas.reset();
    if (m_window) {
        m_window->Destroy();
    }
}

bool MainWindow::StepFrame() {
    if (!m_initialized || !m_running || !m_window) {
        return false;
    }
    const bool minimized = m_window->IsMinimized();
    const bool effectiveReactive = m_reactiveMode || minimized;
    const keel::i32 sleepTimeoutMs = m_ui.GetRecommendedSleepTimeoutMs();
    const keel::i32 effectiveTimeout = minimized
        ? ((sleepTimeoutMs < 0) ? sleepTimeoutMs : keel::max(sleepTimeoutMs, 250))
        : sleepTimeoutMs;

    const bool maySleepReactive = effectiveReactive && (effectiveTimeout != 0) && !m_ui.NeedsRepaint();
    const keel::u64 pumpStartNs = maySleepReactive ? keel::monotonic_ns() : 0ULL;
    if (!m_window->PumpEvents(m_ui, effectiveReactive, effectiveTimeout)) {
        m_running = false;
        return false;
    }
    if (maySleepReactive) {
        const keel::u64 pumpEndNs = keel::monotonic_ns();
        if (pumpEndNs > pumpStartNs + 1000000ULL) {
            m_metrics.NoteReactiveSleep(pumpEndNs - pumpStartNs);
        }
    }
    if (m_automation) {
        m_automation->DrainQueuedOnUiThread();
    }
    if (!m_running) {
        return false;
    }
    if (m_window->ShouldRenderFrame()) {
        SyncRestoredLogicalSize();
        RenderFrame();
    }
    return m_running;
}

keel::i32 MainWindow::Run(RenderCallback renderCallback) {
    m_renderCallback = keel::move(renderCallback);
    return Run();
}

keel::i32 MainWindow::Run() {
    if (!Initialize()) {
        return 1;
    }

    if (m_window->UsesMainLoopCallback()) {
        m_window->RunMainLoopCallback([this]() -> bool {
            if (!StepFrame()) {
                Shutdown();
                return false;
            }
            return true;
        });
        return 0;
    }

    while (StepFrame()) {
    }

    Shutdown();
    return 0;
}

void MainWindow::OnRender(Context& ui) {
    if (m_renderCallback) {
        m_renderCallback(ui);
    }
}

void MainWindow::PrepareFrameTarget() {
    if (!m_window || !m_canvas) {
        return;
    }
    m_ui.BindCanvas(m_canvas.get());
    keel::discard(m_window->MakeContextCurrent());
    m_window->BeginFrameTarget(*m_canvas, m_ui);

    if (!m_canvas->UsesCpuFramebuffer()) {
        return;
    }

    const keel::i32 w = m_window->GetFramebufferWidth();
    const keel::i32 h = m_window->GetFramebufferHeight();
    if (w <= 0 || h <= 0) {
        return;
    }
    const auto uw = keel::as<keel::u32>(w);
    const auto uh = keel::as<keel::u32>(h);
    if (uw != m_fbWidth || uh != m_fbHeight || m_cpuFramebuffer.size() != keel::as<keel::usize>(uw) * uh) {
        m_fbWidth = uw;
        m_fbHeight = uh;
        m_cpuFramebuffer.resize(keel::as<keel::usize>(uw) * uh, 0u);
        m_ui.InvalidateAll();
    }
    m_canvas->SetTarget(m_cpuFramebuffer.data(), m_fbWidth, m_fbHeight, m_fbWidth);
}

void MainWindow::PresentFrame(bool forcePresent) {
    if (!m_window || !m_canvas) {
        return;
    }
    if (!forcePresent && !m_ui.HasDirtyDamage() && !m_canvas->HasActiveGpuPasses()) {
        return;
    }

    m_metrics.MarkGpuStart();
    if (m_canvas->UsesCpuFramebuffer()) {
        if (!m_cpuFramebuffer.empty() && m_fbWidth > 0 && m_fbHeight > 0) {
            m_window->PresentCpuFramebuffer(
                m_cpuFramebuffer.data(),
                m_fbWidth,
                m_fbHeight,
                m_fbWidth,
                m_canvas->GetPixelFormat(),
                m_ui.GetDirtyRects(),
                m_ui.IsFullRepaint(),
                *m_canvas
            );
        }
        m_metrics.MarkGpuDone();
    } else {
        m_window->PresentGpuFrame(*m_canvas);
        m_metrics.MarkGpuDone(m_canvas->GetLastGpuFrameTimeMs());
    }
    m_metrics.MarkFramePresented();
}

void MainWindow::PaceFrame(keel::f64 elapsedMs, bool presented) noexcept {
#ifndef __EMSCRIPTEN__
    if (IsVsyncEnabled()) {
        return;
    }
    const keel::f64 targetFps = keel::max(1.0, keel::as<keel::f64>(m_config.targetFps));
    const keel::f64 targetMs = 1000.0 / targetFps;
    if (elapsedMs + 1.0 < targetMs) {
        const keel::f64 sleepMs = presented
            ? (targetMs - elapsedMs)
            : keel::min(4.0, targetMs - elapsedMs);
        if (sleepMs > 0.5) {
            keel::sleep_us(keel::as<keel::u64>((sleepMs - 0.5) * 1000.0));
        }
    }
#else
    keel::unused(elapsedMs);
    keel::unused(presented);
#endif
}

void MainWindow::RenderFrame() {
    if (m_inRenderFrame || !m_window || !m_canvas) {
        return;
    }
    if (m_pendingRendererToggle) {
        m_pendingRendererToggle = false;
        keel::discard(ApplyRendererBackendToggle());
    }
    const keel::i32 winW = m_window->GetFramebufferWidth();
    const keel::i32 winH = m_window->GetFramebufferHeight();
    if (winW <= 0 || winH <= 0) {
        return;
    }

    m_inRenderFrame = true;
    struct FrameGuard {
        bool& flag;
        ~FrameGuard() { flag = false; }
    } frameGuard{m_inRenderFrame};

    PrepareFrameTarget();

    if (m_automation) {
        m_ui.SetAutomationCaptureEnabled(m_automation->PrepareFrameCapture());
    }

    const keel::u64 frameWorkStartNs = keel::monotonic_ns();
    m_metrics.BeginFrame();

    m_ui.BeginFrame({keel::as<keel::f32>(winW), keel::as<keel::f32>(winH)}, GetDpiScale(), GetShellScale());
    {
        const ShellStyle activeShellStyle = m_shellFloating ? ShellStyle::Floating : ShellStyle::Docked;
        if (m_shellTheme.GetShellStyle() != activeShellStyle) {
            m_shellTheme.SetShellStyle(activeShellStyle);
            m_ui.SetTheme(m_shellTheme);
        }

        const bool wantCsdWindowFrame =
            m_window != nullptr &&
            m_window->IsCustomTitleBar() &&
            !m_window->IsMaximized() &&
            !m_config.fullscreen &&
            m_shellTheme.Painter().GetChromeMetrics(m_shellTheme).csdWindowFrame;

        auto renderShellBody = [&]() {
            if (m_config.autoShellScope) {
                if (auto mainCol = guikit::Column(m_ui, {})) {
                    OnRender(m_ui);
                }
            } else {
                OnRender(m_ui);
            }
            if (m_filePickerModal.IsOpen()) {
                m_filePickerModal.Render(m_ui, [this](FileDialogResult res) {
                    auto cb = keel::move(m_filePickerCallback);
                    m_filePickerCallback = {};
                    if (cb) {
                        cb(keel::move(res));
                    }
                    m_ui.RequestRepaint(2);
                });
            }
        };

        if (wantCsdWindowFrame) {
            const keel::f32 csdInsetDp = m_shellTheme.Painter().GetSurfaceFrameInset(
                m_shellTheme, SurfaceRole::Window, 1.0f, false
            );
            m_ui.RegisterWindowFrameInset(csdInsetDp);
            if (auto winFrame = guikit::Card(m_ui, {
                .gap = 0.0f,
                .padding = Padding::All(0.0f),
                .width = SizeMode::Stretch,
                .height = SizeMode::Stretch,
                .border = Border{.width = 1.0f, .radius = 0.0f},
                .surface = SurfaceRole::Window,
                .active = m_window->IsFocused(),
                .clipChildren = true
            })) {
                renderShellBody();
            }
        } else {
            renderShellBody();
        }

        // Resolve closed MenuBar / CommandPalette deferred accelerators before shell-level fallback shortcuts
        m_ui.DispatchDeferredAccelerators();

        if (m_config.scaleShortcuts) {
            if (m_ui.ConsumeAction(KeyAction::ZoomIn)) {
                StepShellScale(+1);
            } else if (m_ui.ConsumeAction(KeyAction::ZoomOut)) {
                StepShellScale(-1);
            } else if (m_ui.ConsumeAction(KeyAction::ZoomReset)) {
                SetShellScale(1.0f);
            }
        }
        if (m_config.debugShortcuts) {
            if (m_ui.ConsumeAction(KeyAction::ToggleInspector)) {
                m_ui.SetInspectMode(!m_ui.IsInspectMode());
            } else if (m_ui.ConsumeAction(KeyAction::ToggleDebugBounds)) {
                m_ui.SetDebugBounds(!m_ui.IsDebugBounds());
            } else if (m_ui.ConsumeAction(KeyAction::ToggleTelemetryHud)) {
                SetTelemetryHudVisible(!m_telemetryHudVisible);
            } else if (m_ui.ConsumeAction(KeyAction::ToggleRendererBackend)) {
                keel::discard(ToggleRendererBackend());
            }
        }
    }
    bool hudInvalidatedThisFrame = false;
    if (m_telemetryHudVisible) {
        PlatformDiagnostics diag{};
        m_window->QueryPlatformDiagnostics(diag);
#if !defined(KEEL_FREESTANDING)
        if (diag.cpuOnlineCount <= 1u) {
            diag.cpuOnlineCount = keel::max<keel::u32>(1u, keel::hardware_concurrency());
        }
#endif
        if (diag.simdTargetName.empty()) {
            diag.simdTargetName.assign(detail::GetActiveHighwayTargetName());
        }
        if (diag.rendererName.empty()) {
            const keel::StringRef backendName = m_canvas->GetBackendName();
            if (!backendName.empty()) {
                diag.rendererName.assign(backendName);
            } else {
                diag.rendererName.assign(m_canvas->UsesCpuFramebuffer() ? "SwCanvas (CPU)" : "GlEs3Canvas (GPU)");
            }
        }
        if (diag.gpuBackendName.empty()) {
            diag.gpuBackendName.assign(m_canvas->UsesCpuFramebuffer() ? "Software" : "OpenGL/ES3");
        }
        if (!m_canvas->UsesCpuFramebuffer()) {
            diag.gpu3dActive = true;
        }

        const Vec2 logicalSize = m_ui.GetViewportSize() / keel::max(0.1f, m_ui.GetPixelsPerDp());
        const keel::f32 hudW = 304.0f;
        const bool hasNetOrLaptop =
            !diag.networkEndpoint.empty() || !diag.audioBackendName.empty() ||
            diag.cpuTempC >= 0 || diag.batteryPercent >= 0 || diag.touchpadCount > 0u;
        const keel::f32 hudH = hasNetOrLaptop ? 202.0f : 174.0f;
        const Rect hudRect(keel::max(8.0f, logicalSize.x - hudW - 12.0f), 42.0f, hudW, hudH);
        const Rect prevHudRect = m_lastHudRect;
        const bool hudMoved = (prevHudRect.w > 0.0f && prevHudRect.h > 0.0f) &&
                              (keel::abs(prevHudRect.x - hudRect.x) > 0.5f ||
                               keel::abs(prevHudRect.y - hudRect.y) > 0.5f ||
                               keel::abs(prevHudRect.w - hudRect.w) > 0.5f ||
                               keel::abs(prevHudRect.h - hudRect.h) > 0.5f);
        m_lastHudRect = hudRect;

        const keel::i32 fbW = m_window->GetFramebufferWidth();
        const keel::i32 fbH = m_window->GetFramebufferHeight();
        const keel::f32 dpi = GetDpiScale();
        const keel::f32 fps = m_metrics.GetFps();
        const keel::f32 cpuMs = m_metrics.GetCpuTimeMs();
        const keel::f32 gpuMs = m_metrics.GetGpuTimeMs();
        const keel::f32 ramMb = m_metrics.GetRamUsageMb();
        const keel::u32 lastDirtyCount = m_lastSceneDirtyCount;
        const bool lastFull = m_lastSceneFullRepaint;
        const keel::StaticArray<keel::f32, 60> hist = m_hudCpuMsHistory;
        const keel::usize histHead = m_hudHistoryHead;
        const keel::usize histCount = m_hudHistoryCount;

        // Separate immediate structural changes from 4 Hz (250 ms) throttled metric refreshes
        // to eliminate period-2 dirty-rect / early-startup metric oscillation.
        const keel::u64 structuralHash = keel::hash_args(
            keel::round_i32(hudRect.x),
            keel::round_i32(hudRect.y),
            fbW, fbH, keel::round_i32(dpi * 100.0f),
            diag.hwCursorActive, diag.vsyncActive, diag.dataVfsMounted,
            diag.storageDeviceName.as_ref(),
            diag.gpuBackendName.as_ref(), diag.simdTargetName.as_ref()
        );
        const keel::u64 metricHash = keel::hash_args(
            keel::round_i32(fps * 10.0f),
            keel::round_i32(cpuMs * 100.0f),
            keel::round_i32(gpuMs * 100.0f),
            keel::round_i32(ramMb * 10.0f)
        );
        const bool structuralChanged = hudMoved || (structuralHash != m_lastHudVisualHash);
        const bool metricRefreshDue = (metricHash != m_lastHudMetricHash) &&
                                      (m_lastHudRefreshNs == 0u ||
                                       (frameWorkStartNs > m_lastHudRefreshNs &&
                                        (frameWorkStartNs - m_lastHudRefreshNs) >= 250000000ULL));
        if (structuralChanged || metricRefreshDue) {
            m_lastHudVisualHash = structuralHash;
            m_lastHudMetricHash = metricHash;
            m_lastHudRefreshNs = frameWorkStartNs;
            if (hudMoved) {
                m_ui.InvalidateDamageRectQuiet(prevHudRect);
            }
            m_ui.InvalidateDamageRectQuiet(hudRect);
            hudInvalidatedThisFrame = true;
        }

        m_ui.RegisterBoundedOverlay(hudRect, [hudRect, diag, fbW, fbH, logicalSize, dpi, fps, cpuMs, gpuMs, ramMb, lastDirtyCount, lastFull, hist, histHead, histCount](ICanvas& c) {
            const Color bg(10, 15, 24, 232);
            const Color border(56, 189, 248, 170);
            const Color labelCol(148, 163, 184, 255);
            const Color valCol(241, 245, 249, 255);
            const Color accentCol(56, 189, 248, 255);
            const Color okCol(74, 222, 128, 255);
            const Color warnCol(251, 191, 36, 255);

            c.DrawRoundRect(hudRect, 6.0f, bg, border, 1.2f);
            const keel::f32 x = hudRect.x + 10.0f;
            const keel::f32 w = hudRect.w - 20.0f;
            keel::f32 y = hudRect.y + 8.0f;

            c.DrawText("TELEMETRY HUD  [F12]", {x, y}, 10.5f, accentCol);
            char fpsBuf[48];
            const keel::StringRef fpsRef = keel::format_buf(fpsBuf, "%.1f FPS  |  RAM %.1f MB", fps, ramMb);
            const keel::f32 fpsW = c.MeasureText(fpsRef, 10.0f).x;
            c.DrawText(fpsRef, {hudRect.Right() - 10.0f - fpsW, y}, 10.0f, (fps >= 50.0f || fps <= 0.1f) ? okCol : warnCol);
            y += 16.0f;

            char timingBuf[96];
            c.DrawText(keel::format_buf(timingBuf, "CPU: %.2f ms   GPU: %.2f ms", cpuMs, gpuMs), {x, y}, 10.0f, valCol);
            y += 15.0f;

            // 60-sample CPU frame-time sparkline with 16.6 ms reference line
            const Rect chartR(x, y, w, 30.0f);
            c.DrawRoundRect(chartR, 3.0f, Color(15, 23, 42, 220), Color(51, 65, 85, 160), 1.0f);
            const keel::f32 maxMs = 25.0f;
            const keel::f32 refY = chartR.Bottom() - (16.6f / maxMs) * (chartR.h - 4.0f) - 2.0f;
            c.DrawLine({chartR.x + 2.0f, refY}, {chartR.Right() - 2.0f, refY}, warnCol.WithAlpha(110), 1.0f);
            const keel::f32 barW = (chartR.w - 4.0f) / 60.0f;
            const keel::usize startSlot = (histHead + 60u - histCount) % 60u;
            for (keel::usize i = 0u; i < histCount; ++i) {
                const keel::f32 ms = hist[(startSlot + i) % 60u];
                const keel::f32 bh = keel::clamp(ms / maxMs, 0.04f, 1.0f) * (chartR.h - 4.0f);
                const Color bc = (ms > 16.6f) ? Color(244, 63, 94, 230) : accentCol.WithAlpha(210);
                c.DrawRect(Rect(chartR.x + 2.0f + keel::as<keel::f32>(i) * barW, chartR.Bottom() - 2.0f - bh, keel::max(1.0f, barW - 1.0f), bh), bc);
            }
            y += 37.0f;

            char lineBuf[128];
            c.DrawText(keel::format_buf(lineBuf, "Platform: %s", diag.platformName.as_ref()), {x, y}, 9.5f, labelCol); y += 14.0f;
            c.DrawText(keel::format_buf(lineBuf, "GPU: %s  (%s)", diag.gpuBackendName.as_ref(), diag.gpu3dActive ? "3D" : "2D/CPU"), {x, y}, 9.5f, valCol); y += 14.0f;
            c.DrawText(keel::format_buf(lineBuf, "Render: %s  |  SIMD: %s", diag.rendererName.as_ref(), diag.simdTargetName.as_ref()), {x, y}, 9.5f, okCol); y += 14.0f;
            c.DrawText(keel::format_buf(lineBuf, "SMP: %u cpu / %u workers  |  VSync: %s", diag.cpuOnlineCount, diag.renderWorkerCount, diag.vsyncActive ? "ON" : "OFF"), {x, y}, 9.5f, labelCol); y += 14.0f;
            c.DrawText(keel::format_buf(lineBuf, "FB: %dx%d px  (%.0fx%.0f dp @ %.0f%%)", fbW, fbH, logicalSize.x, logicalSize.y, dpi * 100.0f), {x, y}, 9.5f, labelCol); y += 14.0f;
            char vfsBuf[64];
            const keel::StringRef vfsRef = diag.dataVfsMounted
                ? (diag.storageDeviceName.empty()
                    ? keel::StringRef("/data")
                    : keel::format_buf(vfsBuf, "/data (%s)", diag.storageDeviceName.as_ref()))
                : keel::StringRef("none");
            if (lastFull) {
                c.DrawText(keel::format_buf(lineBuf, "Damage: FULL  |  HWCur: %s  |  VFS: %s", diag.hwCursorActive ? "ON" : "SW", vfsRef), {x, y}, 9.5f, valCol);
            } else {
                c.DrawText(keel::format_buf(lineBuf, "Damage: %u rects  |  HWCur: %s  |  VFS: %s", lastDirtyCount, diag.hwCursorActive ? "ON" : "SW", vfsRef), {x, y}, 9.5f, valCol);
            }
            y += 14.0f;
            const keel::f64 flushedMpx = keel::as<keel::f64>(diag.pixelsFlushed) / 1000000.0;
            c.DrawText(keel::format_buf(lineBuf, "Presents: %llu  |  WC: %.1f MPx  |  Swaps: %llu",
                                        diag.presentCount,
                                        flushedMpx,
                                        diag.gpuSwapCount),
                       {x, y}, 9.5f, labelCol);
            if (!diag.networkEndpoint.empty() || !diag.audioBackendName.empty() ||
                diag.cpuTempC >= 0 || diag.batteryPercent >= 0 || diag.touchpadCount > 0u) {
                y += 14.0f;
                const keel::StringRef netRef = diag.networkEndpoint.empty()
                    ? keel::StringRef("offline")
                    : diag.networkEndpoint.as_ref();
                const keel::StringRef audRef = diag.audioBackendName.empty()
                    ? keel::StringRef("none")
                    : diag.audioBackendName.as_ref();
                c.DrawText(keel::format_buf(lineBuf, "DBG: %s  |  Audio: %s  |  PTP: %u%s",
                                            netRef, audRef, diag.touchpadCount,
                                            diag.bootEspMounted ? "  |  ESP" : ""),
                           {x, y}, 9.5f, accentCol);
                y += 14.0f;
                c.DrawText(keel::format_buf(lineBuf, "CPU: %u MHz / %d C  |  BAT: %d%% %s  |  BL: %u%%",
                                            diag.cpuFreqMhz, diag.cpuTempC, diag.batteryPercent,
                                            diag.acOnline ? "AC" : "BAT",
                                            keel::as<keel::u32>(diag.backlightPercent)),
                           {x, y}, 9.5f, valCol);
            }
        });
    }
    if (!IsDirtyRectAvailable() && m_ui.IsDirtyRectEnabled()) {
        m_ui.SetDirtyRectEnabled(false);
    }
    m_ui.EndFrame(*m_canvas);
    if (m_automation) {
        m_automation->OnFrameEnded(m_ui, *m_canvas);
    }
    if (m_ui.HasDirtyDamage()) {
        const bool full = m_ui.IsFullRepaint();
        const keel::u32 rawRects = keel::as<keel::u32>(m_ui.GetDirtyRects().size());
        if (full) {
            m_lastSceneFullRepaint = true;
            m_lastSceneDirtyCount = rawRects;
        } else if (!hudInvalidatedThisFrame) {
            m_lastSceneFullRepaint = false;
            m_lastSceneDirtyCount = rawRects;
        } else if (rawRects > 1u) {
            m_lastSceneFullRepaint = false;
            m_lastSceneDirtyCount = rawRects - 1u;
        }
    }
    m_window->SetCursor(m_ui.GetCursor());
    {
        const keel::f32 pxPerDp = m_ui.GetPixelsPerDp();
        const Rect imeLogical = m_ui.GetImeTargetRect();
        const Rect imePx(
            imeLogical.x * pxPerDp,
            imeLogical.y * pxPerDp,
            imeLogical.w * pxPerDp,
            imeLogical.h * pxPerDp
        );
        m_window->SetTextInputActive(m_ui.WantsTextInput(), imePx);
    }
    m_metrics.MarkCpuDone();

    const bool shouldPresent = m_ui.HasDirtyDamage() || !m_reactiveMode;
    if (shouldPresent) {
        PresentFrame(!m_reactiveMode);
        if (IsVsyncEnabled() && !m_canvas->UsesCpuFramebuffer() && !m_window->IsLiveResizeFrame()) {
            m_window->WaitForVBlank();
        }
    }

    if (shouldPresent && !IsVsyncEnabled() && !m_reactiveMode) {
        const keel::u64 frameEndNs = keel::monotonic_ns();
        const keel::f64 frameElapsedMs = (frameEndNs > frameWorkStartNs)
            ? (keel::as<keel::f64>(frameEndNs - frameWorkStartNs) * 1e-6)
            : 0.0;
        PaceFrame(frameElapsedMs, true);
    }

    m_metrics.EndFrame(keel::max(1.0f, m_config.targetFps));
    if (shouldPresent) {
        m_hudCpuMsHistory[m_hudHistoryHead] = m_metrics.GetCpuTimeMs();
        m_hudHistoryHead = (m_hudHistoryHead + 1u) % 60u;
        if (m_hudHistoryCount < 60u) {
            ++m_hudHistoryCount;
        }
    }

    if (!shouldPresent && m_ui.NeedsRepaint()) {
        const keel::u64 frameEndNs = keel::monotonic_ns();
        const keel::f64 frameElapsedMs = (frameEndNs > frameWorkStartNs)
            ? (keel::as<keel::f64>(frameEndNs - frameWorkStartNs) * 1e-6)
            : 0.0;
        PaceFrame(frameElapsedMs, false);
    }
}

void MainWindow::WakeUp() noexcept {
    if (m_window) {
        m_window->WakeUp();
    }
}

void MainWindow::SetTelemetryHudVisible(bool visible) noexcept {
    if (m_telemetryHudVisible == visible) return;
    m_telemetryHudVisible = visible;
    m_lastHudVisualHash = 0u;
    m_lastHudMetricHash = 0u;
    m_lastHudRefreshNs = 0u;
    if (m_lastHudRect.w > 0.0f && m_lastHudRect.h > 0.0f) {
        m_ui.InvalidateRect(m_lastHudRect);
    } else {
        m_ui.InvalidateAll();
    }
    m_ui.RequestRepaint(2);
    WakeUp();
}

bool MainWindow::ToggleRendererBackend() {
    if (!m_initialized || !m_window || !m_canvas) {
        return false;
    }
    if (m_inRenderFrame) {
        m_pendingRendererToggle = true;
        m_ui.RequestRepaint(2);
        WakeUp();
        return true;
    }
    return ApplyRendererBackendToggle();
}

bool MainWindow::ApplyRendererBackendToggle() {
    if (!m_initialized || !m_window || !m_canvas) {
        return false;
    }
    const bool wantCpu = !m_canvas->UsesCpuFramebuffer();
    keel::discard(m_window->MakeContextCurrent());
    auto nextCanvas = m_window->CreateAlternateCanvas(wantCpu);
    if (!nextCanvas) {
        return false;
    }
    const TextRenderSettings prevText = m_canvas->GetTextRenderSettings();
    m_ui.ClearCanvas();
    m_window->DetachCanvas();
    m_canvas = keel::move(nextCanvas);
    m_window->AttachCanvas(*m_canvas);
    m_canvas->SetTextRenderSettings(prevText);
    const bool effectiveGpuShaders = m_gpuShadersEnabled &&
        (m_window->SupportsUnderlayShaders() || m_canvas->SupportsGpuShaders());
    m_canvas->SetGpuShadersEnabled(effectiveGpuShaders || m_gpuShadersEnabled);
    m_ui.SetDirtyRectEnabled(m_canvas->UsesCpuFramebuffer());
    if (!m_canvas->UsesCpuFramebuffer()) {
        m_cpuFramebuffer.clear();
        m_fbWidth = 0;
        m_fbHeight = 0;
    }
    m_lastHudVisualHash = 0u;
    m_lastHudMetricHash = 0u;
    m_lastHudRefreshNs = 0u;
    m_ui.InvalidateAll();
    m_ui.RequestRepaint(2);
    WakeUp();
    return true;
}

void MainWindow::OpenUrl(keel::StringRef url) const noexcept {
    if (m_window) {
        m_window->OpenUrl(url);
    }
}

ICanvas& MainWindow::GetCanvas() noexcept {
    if (!m_canvas) {
        m_canvas = keel::make_unique<NullCanvas>();
    }
    return *m_canvas;
}

const ICanvas& MainWindow::GetCanvas() const noexcept {
    return const_cast<MainWindow*>(this)->GetCanvas();
}

void MainWindow::SyncRestoredLogicalSize() noexcept {
    if (!m_window || m_window->IsMinimized() || m_window->IsMaximized() || m_config.fullscreen) {
        return;
    }
    const keel::i32 lw = m_window->GetLogicalWidth();
    const keel::i32 lh = m_window->GetLogicalHeight();
    if (lw > 0 && lh > 0) {
        m_restoredLogicalWidth = lw;
        m_restoredLogicalHeight = lh;
    }
}

keel::i32 MainWindow::GetFramebufferWidth() const noexcept {
    return m_window ? m_window->GetFramebufferWidth() : keel::max(1, m_config.width);
}

keel::i32 MainWindow::GetFramebufferHeight() const noexcept {
    return m_window ? m_window->GetFramebufferHeight() : keel::max(1, m_config.height);
}

keel::i32 MainWindow::GetWidth() const noexcept {
    return GetFramebufferWidth();
}

keel::i32 MainWindow::GetHeight() const noexcept {
    return GetFramebufferHeight();
}

keel::i32 MainWindow::GetLogicalWidth() const noexcept {
    if (m_window) {
        const keel::i32 lw = m_window->GetLogicalWidth();
        if (lw > 0) {
            return lw;
        }
    }
    return m_restoredLogicalWidth;
}

keel::i32 MainWindow::GetLogicalHeight() const noexcept {
    if (m_window) {
        const keel::i32 lh = m_window->GetLogicalHeight();
        if (lh > 0) {
            return lh;
        }
    }
    return m_restoredLogicalHeight;
}

keel::f32 MainWindow::GetDpiScale() const noexcept {
    return m_window ? m_window->GetDpiScale() : 1.0f;
}

keel::f32 MainWindow::GetDisplayPixelsPerMm() const noexcept {
    return m_window ? m_window->GetDisplayPixelsPerMm() : (96.0f / 25.4f);
}

bool MainWindow::IsLiveResizeFrame() const noexcept {
    return m_window && m_window->IsLiveResizeFrame();
}

bool MainWindow::IsMinimized() const noexcept {
    return m_window && m_window->IsMinimized();
}

bool MainWindow::IsVsyncEnabled() const noexcept {
    return m_window ? m_window->IsVsyncEnabled() : m_config.vsync;
}

void MainWindow::SetVsyncEnabled(bool enabled) noexcept {
    m_config.vsync = enabled;
    if (m_window) {
        m_window->SetVsyncEnabled(enabled);
    }
}

void MainWindow::SetReactiveMode(bool enabled) noexcept {
    m_reactiveMode = enabled;
    if (!m_reactiveMode) {
        m_ui.InvalidateAll();
    }
}

bool MainWindow::IsGpuShadersEnabled() const noexcept {
    return m_gpuShadersEnabled && IsGpuShadersAvailable();
}

bool MainWindow::IsGpuShadersAvailable() const noexcept {
    const bool underlay = m_window && m_window->SupportsUnderlayShaders();
    const bool direct = m_canvas && !m_canvas->UsesCpuFramebuffer() && m_canvas->SupportsGpuShaders();
    const bool cpuWithUnderlay = m_canvas && m_canvas->UsesCpuFramebuffer() && underlay;
    const bool canvasCap = m_canvas && m_canvas->SupportsGpuShaders();
    return underlay || direct || cpuWithUnderlay || canvasCap;
}

bool MainWindow::IsDirtyRectAvailable() const noexcept {
    return m_canvas && m_canvas->UsesCpuFramebuffer();
}

GuiAutomationEngine& MainWindow::GetAutomation() {
    if (!m_automation) {
        m_automation = keel::make_unique<GuiAutomationEngine>(*this);
    }
    return *m_automation;
}

bool MainWindow::ReadFramebufferRgba(keel::Array<keel::u32>& outRgba, keel::u32& outW, keel::u32& outH) {
    outW = 0u;
    outH = 0u;
    if (!m_canvas || !m_window) return false;
    const keel::i32 fw = m_window->GetFramebufferWidth();
    const keel::i32 fh = m_window->GetFramebufferHeight();
    if (fw <= 0 || fh <= 0) return false;
    outW = keel::as<keel::u32>(fw);
    outH = keel::as<keel::u32>(fh);
    const keel::usize count = keel::as<keel::usize>(outW) * keel::as<keel::usize>(outH);
    outRgba.resize(count, 0u);
    if (m_canvas->ReadPixelsRgba(0u, 0u, outW, outH, outRgba.as_mut_ref())) {
        return true;
    }
    if (!m_cpuFramebuffer.empty() && m_fbWidth == outW && m_fbHeight == outH && m_cpuFramebuffer.size() >= count) {
        for (keel::usize i = 0u; i < count; ++i) {
            outRgba[i] = m_cpuFramebuffer[i];
        }
        return true;
    }
    outRgba.clear();
    outW = 0u;
    outH = 0u;
    return false;
}

void MainWindow::SetGpuShadersEnabled(bool enabled) noexcept {
    m_config.gpuShaders = enabled;
    m_gpuShadersEnabled = enabled;
    if (m_window) {
        m_window->SetUnderlayShadersEnabled(enabled);
    }
    if (m_canvas) {
        m_canvas->SetGpuShadersEnabled(enabled);
    }
    m_ui.InvalidateAll();
    m_ui.RequestRepaint(2);
}

const TextRenderSettings& MainWindow::GetTextRenderSettings() const noexcept {
    if (m_canvas) {
        return m_canvas->GetTextRenderSettings();
    }
    return m_config.textRender;
}

void MainWindow::SetTextRenderSettings(const TextRenderSettings& settings) noexcept {
    m_config.textRender = settings;
    if (m_canvas) {
        m_canvas->SetTextRenderSettings(settings);
    }
    m_ui.InvalidateAll();
    m_ui.RequestRepaint(2);
}

void MainWindow::SetLocale(const Locale& locale) noexcept {
    m_hasExplicitLocale = true;
    m_ui.SetLocale(locale);
}

bool MainWindow::AddFallbackFontFile(keel::StringRef path) {
    if (!m_canvas || path.empty()) {
        return false;
    }
    if (const auto asset = Assets::Find(path); asset && !asset->Empty()) {
        const bool ok = m_canvas->AddFallbackFontMemory(asset->Bytes(), /*copyData=*/false);
        if (ok) {
            m_ui.InvalidateAll();
            m_ui.RequestRepaint(2);
        }
        return ok;
    }
    auto fileRes = keel::fs_read_file(path);
    if (!fileRes || fileRes->empty()) {
        return false;
    }
    const bool ok = m_canvas->AddFallbackFontMemory(fileRes->as_ref(), /*copyData=*/true);
    if (ok) {
        m_ui.InvalidateAll();
        m_ui.RequestRepaint(2);
    }
    return ok;
}

bool MainWindow::AddFallbackFontMemory(keel::ArrayRef<keel::u8> data, bool copyData) {
    if (!m_canvas || data.empty()) {
        return false;
    }
    const bool ok = m_canvas->AddFallbackFontMemory(data, copyData);
    if (ok) {
        m_ui.InvalidateAll();
        m_ui.RequestRepaint(2);
    }
    return ok;
}

void MainWindow::ClearFallbackFonts() noexcept {
    if (m_canvas) {
        m_canvas->ClearFallbackFonts();
        m_ui.InvalidateAll();
        m_ui.RequestRepaint(2);
    }
}

void MainWindow::SyncWindowFrameAppearance() noexcept {
    if (!m_window) {
        return;
    }
    const WindowCornerStyle style = m_shellTheme.ResolveWindowCorners(m_windowCornerOverride);
    m_window->SetWindowCornerStyle(style);
    const bool csdOwnsFrame = m_window->IsCustomTitleBar() &&
        m_shellTheme.Painter().GetChromeMetrics(m_shellTheme).csdWindowFrame;
    m_window->SetWindowBorderColor(
        csdOwnsFrame
            ? keel::Optional<Color>(Color::Transparent())
            : keel::Optional<Color>(m_shellTheme.palette.border)
    );
}

void MainWindow::SetShellTheme(const UiTheme& theme) noexcept {
    m_shellTheme = theme;
    m_shellLightMode = (m_shellTheme.mode == ThemeMode::Light);
    m_shellFloating = (m_shellTheme.shellStyle == ShellStyle::Floating);
    m_ui.SetTheme(m_shellTheme);
    m_ui.SetClearColor(m_shellTheme.palette.background);
    SyncWindowFrameAppearance();
    m_ui.InvalidateAll();
}

void MainWindow::SetShellThemePreset(ThemePreset preset) noexcept {
    const ShellStyle prevShell = m_shellTheme.shellStyle;
    const SyntaxPreset prevSyntax = m_shellTheme.syntaxPreset;
    m_shellTheme = UiTheme::FromPreset(preset);
    m_shellTheme.SetShellStyle(prevShell);
    if (prevSyntax != SyntaxPreset::Auto) {
        m_shellTheme.SetSyntaxPreset(prevSyntax);
    }
    m_shellLightMode = (m_shellTheme.mode == ThemeMode::Light);
    m_ui.SetTheme(m_shellTheme);
    m_ui.SetClearColor(m_shellTheme.palette.background);
    SyncWindowFrameAppearance();
    m_ui.InvalidateAll();
}

void MainWindow::SetShellSyntaxPreset(SyntaxPreset preset) noexcept {
    m_shellTheme.SetSyntaxPreset(preset);
    m_ui.SetTheme(m_shellTheme);
    m_ui.InvalidateAll();
}

keel::Optional<ThemeMode> MainWindow::QuerySystemTheme() const noexcept {
    if (m_window) {
        if (const auto mode = m_window->QuerySystemTheme(); mode.has_value()) {
            return mode;
        }
    }
    return QueryOsSystemTheme();
}

void MainWindow::SetShellLightMode(bool lightMode) noexcept {
    const SyntaxPreset prevSyntax = m_shellTheme.syntaxPreset;
    m_shellLightMode = lightMode;
    m_shellTheme.SetMode(m_shellLightMode ? ThemeMode::Light : ThemeMode::Dark);
    if (prevSyntax != SyntaxPreset::Auto) {
        m_shellTheme.SetSyntaxPreset(prevSyntax);
    }
    m_ui.SetTheme(m_shellTheme);
    m_ui.SetClearColor(m_shellTheme.palette.background);
    SyncWindowFrameAppearance();
    m_ui.InvalidateAll();
}

void MainWindow::SetShellFloating(bool floating) noexcept {
    m_shellFloating = floating;
    m_shellTheme.SetShellStyle(m_shellFloating ? ShellStyle::Floating : ShellStyle::Docked);
    m_ui.SetTheme(m_shellTheme);
    SyncWindowFrameAppearance();
    m_ui.InvalidateAll();
}

void MainWindow::SetShellScale(keel::f32 scale) noexcept {
    keel::usize bestIdx = 0;
    keel::f32 bestDiff = keel::Limits<keel::f32>::kMax;
    for (keel::usize i = 0; i < kScaleValues.size(); ++i) {
        const keel::f32 d = keel::abs(kScaleValues[i] - scale);
        if (d < bestDiff) {
            bestDiff = d;
            bestIdx = i;
        }
    }
    SetShellScaleIndex(bestIdx);
}

void MainWindow::SetShellScaleIndex(keel::usize index) noexcept {
    m_shellScaleIndex = keel::min(index, kScaleValues.size() - 1);
    m_shellScale = kScaleValues[m_shellScaleIndex];
    m_ui.InvalidateAll();
}

void MainWindow::StepShellScale(keel::i32 steps) noexcept {
    const keel::i64 maxIdx = keel::as<keel::i64>(kScaleValues.size()) - 1;
    const keel::i64 target = keel::clamp(keel::as<keel::i64>(m_shellScaleIndex) + steps, keel::i64{0}, maxIdx);
    SetShellScaleIndex(keel::as<keel::usize>(target));
}

void MainWindow::SetTitle(keel::StringRef title) noexcept {
    m_config.title = keel::FixedString<128>(title);
    if (m_window) {
        m_window->SetTitle(title);
    }
    m_ui.InvalidateAll();
}

void MainWindow::SetWindowIcon(PixelRef pixels) {
    AdoptIconPixels(pixels);
    if (m_window && !m_config.iconPixels.Empty()) {
        m_window->SetWindowIcon(m_config.iconPixels);
    }
}

bool MainWindow::SetWindowIconAsset(keel::StringRef assetPath) {
    m_config.iconAsset.assign(assetPath);
    m_ownedIconPixels.clear();
    m_config.iconPixels = {};
    if (assetPath.empty()) {
        return false;
    }
    const auto asset = Assets::Find(m_config.iconAsset.as_ref());
    if (!asset || asset->Empty()) {
        return false;
    }
    keel::u32 iconW = 0u;
    keel::u32 iconH = 0u;
    keel::Array<keel::u32> rgba;
    if (!DecodeImageFromMemory(asset->Bytes(), iconW, iconH, rgba) || iconW == 0u || iconH == 0u) {
        return false;
    }
    if (m_window) {
        m_window->SetWindowIcon(PixelRef(rgba.as_ref(), iconW, iconH));
    }
    return true;
}

void MainWindow::Minimize() noexcept {
    if (m_window) {
        m_window->Minimize();
    }
}

void MainWindow::Maximize() noexcept {
    if (m_window) {
        m_window->Maximize();
        m_ui.InvalidateAll();
    }
}

void MainWindow::Restore() noexcept {
    if (m_window) {
        m_window->Restore();
        m_ui.InvalidateAll();
    }
}

void MainWindow::Focus() noexcept {
    if (m_window) {
        m_window->Focus();
        m_ui.InvalidateAll();
    }
}

void MainWindow::AllowForegroundTransfer() noexcept {
    if (m_window) {
        m_window->AllowForegroundTransfer();
    }
}

bool MainWindow::IsMaximized() const noexcept {
    return m_window ? m_window->IsMaximized() : false;
}

bool MainWindow::IsFocused() const noexcept {
    return m_window ? m_window->IsFocused() : true;
}

bool MainWindow::SupportsCustomTitleBar() const noexcept {
    return m_window ? m_window->SupportsCustomTitleBar() : false;
}

bool MainWindow::SupportsServerTitleBar() const noexcept {
    return m_window ? m_window->SupportsServerTitleBar() : true;
}

bool MainWindow::IsCustomTitleBar() const noexcept {
    return m_window ? m_window->IsCustomTitleBar() : m_config.customTitleBar;
}

bool MainWindow::SetCustomTitleBar(bool enabled) noexcept {
    if (!m_window) {
        m_config.customTitleBar = enabled;
        return true;
    }
    if (!m_window->SetCustomTitleBar(enabled)) {
        return false;
    }
    m_config.customTitleBar = m_window->IsCustomTitleBar();
    SyncWindowFrameAppearance();
    m_ui.InvalidateAll();
    m_ui.RequestRepaint(2);
    return true;
}

void MainWindow::SetWindowCornerStyle(WindowCornerStyle style) noexcept {
    m_windowCornerOverride = (style == WindowCornerStyle::Auto)
        ? keel::Optional<WindowCornerStyle>(keel::kNullOpt)
        : keel::Optional<WindowCornerStyle>(style);
    SyncWindowFrameAppearance();
}

WindowCornerStyle MainWindow::GetWindowCornerStyle() const noexcept {
    return m_windowCornerOverride.value_or(m_shellTheme.shell.windowCorners);
}

FileDialogResult MainWindow::ShowFileDialog(const FileDialogOptions& opts) {
    if (!m_window) {
        return FileDialogResult{.accepted = false, .supported = false, .paths = {}};
    }
    FileDialogResult res = m_window->ShowFileDialog(opts);
    m_ui.ResetMouseButtonsAfterModalDialog();
    return res;
}

void MainWindow::ShowFileDialogAsync(
    const FileDialogOptions& opts,
    keel::Function<void(FileDialogResult)> onDone
) {
    if (m_window && m_window->SupportsFileDialogs()) {
        m_window->ShowFileDialogAsync(opts, keel::move(onDone));
        return;
    }
    if (m_filePickerCallback) {
        auto prev = keel::move(m_filePickerCallback);
        m_filePickerCallback = {};
        prev(FileDialogResult{.accepted = false, .supported = true, .paths = {}});
    }
    m_filePickerCallback = keel::move(onDone);
    FileDialogOptions effectiveOpts = opts;
    if (effectiveOpts.rootBoundary.empty() && !m_ui.GetVirtualFsRootBoundary().empty()) {
        effectiveOpts.rootBoundary = m_ui.GetVirtualFsRootBoundary();
    }
    if (!effectiveOpts.showHiddenFiles && m_ui.GetVirtualFsShowHiddenFiles()) {
        effectiveOpts.showHiddenFiles = true;
    }
    m_filePickerModal.Open(effectiveOpts);
    m_ui.RequestRepaint(2);
}

void MainWindow::SetVirtualFsRootBoundary(keel::StringRef rootBoundary) {
    m_ui.SetVirtualFsRootBoundary(rootBoundary);
}

MessageBoxChoice MainWindow::ShowMessageBox(const MessageBoxOptions& opts) {
    if (!m_window) {
        return MessageBoxChoice::Cancel;
    }
    const MessageBoxChoice choice = m_window->ShowMessageBox(opts);
    m_ui.ResetMouseButtonsAfterModalDialog();
    return choice;
}

bool MainWindow::SupportsMultiWindow() const noexcept {
    return m_window && m_window->SupportsMultiWindow();
}

bool MainWindow::SupportsWindowClose() const noexcept {
    return m_window && m_window->SupportsWindowClose();
}

bool MainWindow::SupportsFileManagerReveal() const noexcept {
    return m_window && m_window->SupportsFileManagerReveal();
}

bool MainWindow::RevealInFileManager(keel::StringRef path, bool selectItem) const noexcept {
    if (!m_window || path.empty()) {
        return false;
    }
    return m_window->RevealInFileManager(path, selectItem);
}

bool MainWindow::SupportsVirtualFileTransfer() const noexcept {
    return m_window && m_window->SupportsVirtualFileTransfer();
}

void MainWindow::ImportVirtualFilesAsync(
    keel::StringRef destDir,
    keel::ArrayRef<FileDialogFilter> filters,
    bool allowMultiple,
    keel::Function<void(FileDialogResult)> onDone
) {
    if (!m_window) {
        if (onDone) {
            onDone(FileDialogResult{.accepted = false, .supported = false, .paths = {}});
        }
        return;
    }
    m_window->ImportVirtualFilesAsync(destDir, filters, allowMultiple, keel::move(onDone));
}

bool MainWindow::DownloadVirtualFileToHost(keel::StringRef vfsPath, keel::StringRef suggestedName) const {
    if (!m_window || vfsPath.empty()) {
        return false;
    }
    return m_window->DownloadVirtualFileToHost(vfsPath, suggestedName);
}

void MainWindow::SyncVirtualFilesystem() const noexcept {
    if (m_window) {
        m_window->SyncVirtualFilesystem();
    }
}

keel::i32 RunWindows(keel::ArrayRef<MainWindow*> windows) {
    if (windows.empty()) {
        return 0;
    }
    for (MainWindow* win : windows) {
        if (win && !win->Initialize()) {
            for (MainWindow* started : windows) {
                if (started && started->IsRunning()) {
                    started->Shutdown();
                }
            }
            return 1;
        }
    }

    bool anyAlive = true;
    while (anyAlive) {
        anyAlive = false;
        for (MainWindow* win : windows) {
            if (!win || !win->IsRunning()) {
                continue;
            }
            if (win->StepFrame()) {
                anyAlive = true;
            } else {
                win->Shutdown();
            }
        }
    }

    for (MainWindow* win : windows) {
        if (win) {
            win->Shutdown();
        }
    }
    return 0;
}

} // namespace guikit
