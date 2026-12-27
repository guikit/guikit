#include "guikit/app/shell_controls.hpp"

#include "guikit/layout/element.hpp"
#include "guikit/display/separator.hpp"
#include "guikit/surfaces/card.hpp"
#include "guikit/overlays/popover.hpp"
#include "guikit/display/heading.hpp"
#include "guikit/fields/select.hpp"
#include "guikit/controls/slider.hpp"
#include "guikit/controls/switch.hpp"

namespace guikit {

ShellControls::ShellControls(keel::i32 initialIdleHeartbeatMs) noexcept {
    for (keel::usize i = 0; i < MainWindow::kHeartbeatMsValues.size(); ++i) {
        if (MainWindow::kHeartbeatMsValues[i] == initialIdleHeartbeatMs) {
            m_heartbeatIndex = i;
            break;
        }
    }
}

void ShellControls::SetCommandPaletteOpen(MainWindow& win, bool open) noexcept {
    if (m_commandPaletteOpen != open) {
        m_commandPaletteOpen = open;
        win.GetUi().InvalidateAll();
    }
}

bool ShellControls::RenderSidebarCycleButton(
    MainWindow& win,
    ToolbarScope& tb,
    SidebarMode& mode,
    keel::StringRef label,
    keel::StringRef sidebarTitle,
    const Icon& icon
) {
    Context& ui = win.GetUi();
    const keel::StringRef effLabel = (label == "Nav") ? ui.TrOr("guikit.shell.nav", "Nav") : label;
    const keel::StringRef effTitle = (sidebarTitle == "Navigation Sidebar")
        ? ui.TrOr("guikit.shell.nav_sidebar", "Navigation Sidebar")
        : sidebarTitle;

    const ButtonStyle btnStyle = (mode == SidebarMode::Collapsed)
        ? ButtonStyle::Ghost
        : ButtonStyle::Default;
    const UiVariant btnVariant = (mode == SidebarMode::Expanded)
        ? UiVariant::Primary
        : (mode == SidebarMode::Compact)
            ? UiVariant::Info
            : UiVariant::Default;

    const keel::StringRef tooltip = (mode == SidebarMode::Expanded)
        ? ui.Format(ui.TrOr("guikit.shell.sidebar_expanded_cycle", "{0}: Expanded (Click for Compact Icons, Right-click to Collapse)"), effTitle)
        : (mode == SidebarMode::Compact)
            ? ui.Format(ui.TrOr("guikit.shell.sidebar_compact_cycle", "{0}: Compact Icons (Click to Collapse, Right-click to Expand)"), effTitle)
            : ui.Format(ui.TrOr("guikit.shell.sidebar_collapsed_cycle", "{0}: Collapsed (Click to Expand)"), effTitle);

    const auto btn = tb.Action({
        .text = effLabel,
        .icon = icon,
        .active = (mode != SidebarMode::Collapsed),
        .tooltip = tooltip,
        .style = btnStyle,
        .variant = btnVariant
    });

    if (btn.clicked) {
        if (mode == SidebarMode::Expanded) {
            mode = SidebarMode::Compact;
        } else if (mode == SidebarMode::Compact) {
            mode = SidebarMode::Collapsed;
        } else {
            mode = SidebarMode::Expanded;
        }
        ui.InvalidateAll();
        return true;
    }
    if (btn.rightClicked) {
        mode = (mode == SidebarMode::Collapsed)
            ? SidebarMode::Expanded
            : SidebarMode::Collapsed;
        ui.InvalidateAll();
        return true;
    }
    return false;
}

bool ShellControls::RenderSidebarToggle(
    MainWindow& win,
    ToolbarScope& tb,
    SidebarMode& mode,
    keel::StringRef label,
    keel::StringRef sidebarTitle,
    const Icon& icon
) {
    Context& ui = win.GetUi();
    const keel::StringRef effLabel = (label == "Inspector") ? ui.TrOr("guikit.shell.inspector", "Inspector") : label;
    const keel::StringRef effTitle = (sidebarTitle == "Inspector Sidebar")
        ? ui.TrOr("guikit.shell.inspector_sidebar", "Inspector Sidebar")
        : sidebarTitle;
    bool visible = (mode != SidebarMode::Collapsed);
    const keel::StringRef tooltip = visible
        ? ui.Format(ui.TrOr("guikit.shell.sidebar_expanded_toggle", "{0}: Expanded (Click to Collapse)"), effTitle)
        : ui.Format(ui.TrOr("guikit.shell.sidebar_collapsed_toggle", "{0}: Collapsed (Click to Expand)"), effTitle);

    if (tb.Toggle(visible, {
        .text = effLabel,
        .icon = icon,
        .tooltip = tooltip,
        .variant = UiVariant::Primary
    }).changed) {
        mode = visible ? SidebarMode::Expanded : SidebarMode::Collapsed;
        ui.InvalidateAll();
        return true;
    }
    return false;
}

void ShellControls::RenderThemeControls(MainWindow& win, ToolbarScope& tb, bool showShellStyle) {
    keel::unused(tb);
    Context& ui = win.GetUi();

    keel::usize scaleIdx = win.GetShellScaleIndex();
    if (guikit::Select(ui, scaleIdx, MainWindow::kScaleLabels, {.size = UiSize::Sm, .width = 96.0f}).changed) {
        win.SetShellScaleIndex(scaleIdx);
    }

    keel::usize presetIndex = keel::as<keel::usize>(win.GetShellThemePreset());
    if (presetIndex >= kThemePresetCount) {
        presetIndex = 0u;
    }
    if (guikit::Select(ui, presetIndex, kThemePresetNames, {.size = UiSize::Sm, .width = 160.0f}).changed) {
        win.SetShellThemePreset(keel::from_underlying<ThemePreset>(presetIndex));
    }

    if (showShellStyle) {
        static constexpr keel::StaticArray<keel::StringRef, 2> kShellLabels = {{
            "Docked",
            "Floating"
        }};
        keel::usize shellIdx = win.IsShellFloating() ? 1u : 0u;
        if (guikit::Select(ui, shellIdx, kShellLabels, {
            .tooltip = ui.TrOr("guikit.shell.shell_frame_tooltip", "Application Shell Frame (Docked vs Floating)"),
            .size = UiSize::Sm,
            .width = 112.0f
        }).changed) {
            win.SetShellFloating(shellIdx == 1u);
        }
    }
}

void ShellControls::RenderDebugControls(MainWindow& win, ToolbarScope& tb) {
    Context& ui = win.GetUi();
    bool boundsActive = ui.IsDebugBounds();
    if (tb.Toggle(boundsActive, {
        .text = ui.TrOr("guikit.shell.bounds", "Bounds"),
        .icon = boundsActive ? Icon::Eye() : Icon::EyeOff(),
        .tooltip = ui.FormatTooltip(
            ui.TrOr("guikit.shell.bounds_tooltip", "Show Layout Bounding Boxes"),
            KeyAction::ToggleDebugBounds
        ),
        .variant = UiVariant::Info
    }).changed) {
        ui.SetDebugBounds(boundsActive);
    }

    bool inspectActive = ui.IsInspectMode();
    if (tb.Toggle(inspectActive, {
        .text = ui.TrOr("guikit.shell.inspect", "Inspect"),
        .icon = Icon::Search(),
        .tooltip = ui.FormatTooltip(
            ui.TrOr("guikit.shell.inspect_tooltip", "Interactive Widget Inspector"),
            KeyAction::ToggleInspector
        ),
        .variant = UiVariant::Warning
    }).changed) {
        ui.SetInspectMode(inspectActive);
    }
}

void ShellControls::RenderEngineControls(MainWindow& win, ToolbarScope& tb) {
    Context& ui = win.GetUi();
    static constexpr keel::StaticArray<keel::StringRef, 5> kHeartbeatShortLabels = {{
        "Off",
        "4 Hz (250 ms)",
        "2 Hz (500 ms)",
        "1 Hz (1000 ms)",
        "0.5 Hz (2000 ms)"
    }};

    const Response engineBtn = tb.Toggle(m_enginePopoverOpen, {
        .text = ui.TrOr("guikit.shell.engine", "Engine"),
        .icon = Icon::ChevronDown(),
        .iconPlacement = Placement::Trailing,
        .tooltip = ui.TrOr("guikit.shell.engine_tooltip", "Engine & Render Pipeline Settings")
    });

    if (auto pop = guikit::Popover(ui, m_enginePopoverOpen, {
        .anchorRect = engineBtn.rect
    })) {
        if (auto card = guikit::Card(ui, {
            .gap = 8.0f,
            .padding = Padding::All(14.0f),
            .width = 308.0f,
            .surface = SurfaceRole::Raised
        })) {
            guikit::Heading(ui, {
                .label = ui.TrOr("guikit.shell.engine_pipeline", "Engine Pipeline"),
                .level = HeadingLevel::H5,
                .separator = HeadingSeparator::Bottom
            });

            bool gpuEnabled = win.IsGpuShadersEnabled();
            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.gpu_shaders", "GPU Shaders"),
                .description = ui.TrOr("guikit.shell.gpu_shaders_desc", "Hardware shader underlays"),
                .layout = ElementLayout::Leading,
                .disabled = !win.IsGpuShadersAvailable()
            })) {
                if (guikit::Switch(ui, gpuEnabled, {.size = UiSize::Sm})) {
                    win.SetGpuShadersEnabled(gpuEnabled);
                }
            }

            bool vsync = win.IsVsyncEnabled();
            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.vsync", "VSync"),
                .description = ui.TrOr("guikit.shell.vsync_desc", "Synchronize swap interval"),
                .layout = ElementLayout::Leading
            })) {
                if (guikit::Switch(ui, vsync, {.size = UiSize::Sm})) {
                    win.SetVsyncEnabled(vsync);
                }
            }

            bool reactive = win.IsReactiveMode();
            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.reactive_sleep", "Reactive Loop"),
                .description = ui.TrOr("guikit.shell.reactive_sleep_desc", "Idle sleep at 0% CPU"),
                .layout = ElementLayout::Leading
            })) {
                if (guikit::Switch(ui, reactive, {.size = UiSize::Sm})) {
                    win.SetReactiveMode(reactive);
                }
            }

            const bool dirtyAvailable = win.IsDirtyRectAvailable();
            bool dirtyActive = dirtyAvailable && ui.IsDirtyRectEnabled();
            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.dirty_rects", "Dirty-Rect Raster"),
                .description = dirtyAvailable
                    ? ui.TrOr("guikit.shell.dirty_rects_desc_on", "Disjoint partial redraws")
                    : ui.TrOr("guikit.shell.dirty_rects_desc_off", "CPU framebuffer only (GPU swapchain)"),
                .layout = ElementLayout::Leading,
                .disabled = !dirtyAvailable
            })) {
                if (guikit::Switch(ui, dirtyActive, {.size = UiSize::Sm})) {
                    ui.SetDirtyRectEnabled(dirtyActive);
                    if (!dirtyActive) {
                        ui.InvalidateAll();
                    }
                }
            }

            bool liveResizeActive = ui.IsLiveResizeEnabled();
            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.live_resize", "Live Window Resize"),
                .description = ui.TrOr("guikit.shell.live_resize_desc", "Reflow while dragging edge"),
                .layout = ElementLayout::Leading
            })) {
                if (guikit::Switch(ui, liveResizeActive, {.size = UiSize::Sm})) {
                    ui.SetLiveResize(liveResizeActive);
                }
            }

            const bool csdSupported = win.SupportsCustomTitleBar();
            const bool ssdSupported = win.SupportsServerTitleBar();
            const bool canToggleCsd = csdSupported && ssdSupported;
            bool customHeader = csdSupported && win.IsCustomTitleBar();
            const keel::StringRef csdDesc = !csdSupported
                ? ui.TrOr("guikit.shell.csd_unavailable", "Unavailable on this platform")
                : (!ssdSupported
                    ? ui.TrOr("guikit.shell.csd_required", "Required by compositor (CSD-only)")
                    : ui.TrOr("guikit.shell.csd_desc", "Client-Side Decorations (CSD)"));
            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.custom_title_bar", "Custom HeaderBar"),
                .description = csdDesc,
                .layout = ElementLayout::Leading,
                .disabled = !canToggleCsd
            })) {
                if (guikit::Switch(ui, customHeader, {.size = UiSize::Sm})) {
                    keel::discard(win.SetCustomTitleBar(customHeader));
                }
            }

            guikit::Separator(ui);

            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.idle_heartbeat", "Idle Heartbeat"),
                .layout = ElementLayout::Leading,
                .disabled = !win.IsReactiveMode()
            })) {
                keel::usize hbIdx = m_heartbeatIndex;
                if (guikit::Select(ui, hbIdx, kHeartbeatShortLabels, {.size = UiSize::Sm, .width = 128.0f})) {
                    m_heartbeatIndex = hbIdx % MainWindow::kHeartbeatMsValues.size();
                    ui.SetIdleHeartbeatMs(MainWindow::kHeartbeatMsValues[m_heartbeatIndex]);
                }
            }

            guikit::Separator(ui);

            ICanvas& canvas = win.GetCanvas();
            guikit::Heading(ui, {
                .label = ui.TrOr("guikit.shell.typography", "Text Rendering"),
                .badge = {canvas.GetTextEngineName(), StateColor::Primary()},
                .level = HeadingLevel::H5
            });

            static constexpr keel::StaticArray<keel::StringRef, 4> kSmoothingLabels = {{
                "Auto",
                "Grayscale",
                "Subpixel RGB",
                "Subpixel BGR"
            }};
            static constexpr keel::StaticArray<keel::StringRef, 4> kHintingLabels = {{
                "None",
                "Light",
                "Normal",
                "Auto"
            }};

            TextRenderSettings textCfg = win.GetTextRenderSettings();
            const bool supportsHinting = canvas.SupportsFontHinting();
            bool textChanged = false;

            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.font_smoothing", "Smoothing"),
                .layout = ElementLayout::Leading
            })) {
                keel::usize smoothIdx = keel::as<keel::usize>(textCfg.smoothing);
                if (guikit::Select(ui, smoothIdx, kSmoothingLabels, {.size = UiSize::Sm, .width = 128.0f})) {
                    textCfg.smoothing = keel::from_underlying<FontSmoothing>(smoothIdx % kSmoothingLabels.size());
                    textChanged = true;
                }
            }

            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.font_hinting", "Hinting"),
                .layout = ElementLayout::Leading,
                .disabled = !supportsHinting
            })) {
                keel::usize hintIdx = keel::as<keel::usize>(textCfg.hinting);
                if (guikit::Select(ui, hintIdx, kHintingLabels, {.disabled = !supportsHinting, .size = UiSize::Sm, .width = 128.0f})) {
                    textCfg.hinting = keel::from_underlying<FontHinting>(hintIdx % kHintingLabels.size());
                    textChanged = true;
                }
            }

            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.gamma_blending", "Gamma Blending"),
                .description = ui.TrOr("guikit.shell.gamma_blending_desc", "Linear sRGB text compositing"),
                .layout = ElementLayout::Leading
            })) {
                if (guikit::Switch(ui, textCfg.gammaCorrectBlending, {.size = UiSize::Sm})) {
                    textChanged = true;
                }
            }

            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.contrast", "Contrast"),
                .layout = ElementLayout::Leading
            })) {
                if (guikit::Slider(ui, textCfg.contrast, 0.6f, 1.8f, {
                    .valueFormat = "{:.2f}",
                    .size = UiSize::Sm,
                    .width = 136.0f
                })) {
                    textChanged = true;
                }
            }

            if (auto el = guikit::Element(ui, {
                .label = ui.TrOr("guikit.shell.stem_darkening", "Stem Darkening"),
                .layout = ElementLayout::Leading
            })) {
                if (guikit::Slider(ui, textCfg.stemDarkening, 0.0f, 0.45f, {
                    .valueFormat = "{:.2f}",
                    .size = UiSize::Sm,
                    .width = 136.0f
                })) {
                    textChanged = true;
                }
            }

            if (textChanged) {
                win.SetTextRenderSettings(textCfg);
            }
        }
    }
}

void ShellControls::RenderTelemetryStatus(MainWindow& win, StatusBarScope& sb, bool gpuSceneActive) {
    Context& ui = win.GetUi();
    const UiTheme& theme = win.GetShellTheme();
    const FrameMetrics& metrics = win.GetMetrics();
    if (win.IsGpuShadersAvailable()) {
        const keel::StringRef gpuActiveLbl = ui.TrOr("guikit.shell.gpu_active", "GPU Shaders: Active");
        const keel::StringRef gpuReadyLbl  = ui.TrOr("guikit.shell.gpu_ready", "GPU Shaders: Ready");
        sb.Segment({
            .text = {
                gpuSceneActive ? gpuActiveLbl : gpuReadyLbl,
                {gpuActiveLbl, gpuReadyLbl}
            },
            .dotColor = gpuSceneActive
                ? theme.GetSemanticAccent(UiVariant::Success)
                : theme.GetSemanticAccent(UiVariant::Info),
            .color = gpuSceneActive ? StateColor::Success() : StateColor::Info(),
            .priority = -1
        });
    } else {
        sb.Segment({
            .text = ui.TrOr("guikit.shell.gpu_cpu_fallback", "GPU Shaders: CPU Fallback"),
            .dotColor = theme.GetSemanticAccent(UiVariant::Warning),
            .color = StateColor::Warning(),
            .priority = -1
        });
    }

    sb.Separator();
    sb.Segment({
        .text = {metrics.GetFpsString(), {"0 FPS (Idle)", "999 FPS"}},
        .color = StateColor::Secondary(),
        .priority = -2
    });
    sb.Separator();
    sb.Segment({
        .text = {metrics.GetCpuString(), {"CPU: 99.99 ms (100.0%)"}},
        .color = StateColor::Secondary(),
        .priority = -3
    });
    sb.Separator();
    sb.Segment({
        .text = {metrics.GetGpuString(), {"GPU: 99.99 ms (100% budget)"}},
        .color = StateColor::Secondary(),
        .priority = -4
    });
    sb.Separator();
    sb.Segment({
        .text = {metrics.GetRamString(), {"RAM: 9999.9 MB"}},
        .color = StateColor::Secondary(),
        .priority = -5
    });

    PlatformDiagnostics diag{};
    if (const IPlatformWindow* pw = win.GetPlatformWindow()) {
        pw->QueryPlatformDiagnostics(diag);
    }
    if (diag.cpuTempC >= 0) {
        sb.Separator();
        sb.Segment({
            .text = ui.Format("TEMP: {} C", diag.cpuTempC),
            .color = StateColor::Secondary(),
            .priority = -6
        });
    }
    if (!diag.networkEndpoint.empty()) {
        sb.Separator();
        sb.Segment({
            .text = ui.Format("NET: {}", diag.networkEndpoint.as_ref()),
            .color = StateColor::Info(),
            .priority = -7
        });
    }
}

CommandPaletteResponse ShellControls::RenderCommandPalette(
    MainWindow& win,
    StatusBarScope& sb,
    keel::ArrayRef<CommandPaletteItem> items,
    UiText placeholder
) {
    Context& ui = win.GetUi();
    if (!ui.HasModalAboveCurrentScope() && ui.ConsumeAction(KeyAction::CommandPalette)) {
        m_commandPaletteOpen = !m_commandPaletteOpen;
        ui.InvalidateAll();
    }
    if (sb.Action({
        .text = ui.TrOr("guikit.shell.command_palette", "Command Palette"),
        .icon = Icon::Search(),
        .tooltip = ui.FormatTooltip(
            ui.TrOr("guikit.shell.command_palette_tooltip", "Open Global Command Palette"),
            KeyAction::CommandPalette
        ),
        .active = m_commandPaletteOpen
    }).clicked) {
        m_commandPaletteOpen = true;
        ui.InvalidateAll();
    }
    const UiText effPlaceholder = (placeholder.text == "Jump to screen or run command...")
        ? UiText{ui.GetStrings().commandPalettePlaceholder}
        : placeholder;
    return guikit::CommandPalette(ui, m_commandPaletteOpen, items, {.placeholder = effPlaceholder});
}

} // namespace guikit
