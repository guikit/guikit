#pragma once

#include "guikit/app/automation_types.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/backend/system_dialogs.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/engine/damage_tracker.hpp"
#include "guikit/engine/debug_inspector.hpp"
#include "guikit/input/drag_drop.hpp"
#include "guikit/engine/focus_manager.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/engine/hit_test_tree.hpp"
#include "guikit/core/i18n.hpp"
#include "guikit/core/id.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/input/keymap.hpp"
#include "guikit/engine/node.hpp"
#include "guikit/engine/overlay_manager.hpp"
#include "guikit/core/response.hpp"
#include "guikit/engine/state_store.hpp"
#include "guikit/text/text_buffer.hpp"
#include "guikit/style/zone.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/draw_list.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/graphics/pixel_ref.hpp"
#include "guikit/style/palette.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/arena.h"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/function.h"
#include "keel/hash_map.h"
#include "keel/math.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace guikit {

class Context;

/// Operation mode for OS/in-app file-list clipboard entries (`Copy` vs `Cut`).
enum class FileClipboardOp : keel::u8 {
    None = 0u,
    Copy = 1u,
    Cut = 2u,
};

/// Move-only file-list clipboard payload (orthogonal to text clipboard).
struct FileClipboardData {
    FileClipboardOp op = FileClipboardOp::None;
    keel::Array<keel::String> paths{};

    void Clear() noexcept {
        op = FileClipboardOp::None;
        paths.clear();
    }
    [[nodiscard]] bool HasFiles() const noexcept {
        return op != FileClipboardOp::None && !paths.empty();
    }
    void SetSingle(FileClipboardOp nextOp, keel::StringRef path);
    [[nodiscard]] keel::StringRef FirstPath() const noexcept {
        return paths.empty() ? keel::StringRef{} : paths[0u].as_ref();
    }
    [[nodiscard]] FileClipboardData Clone() const;
    [[nodiscard]] bool Equals(const FileClipboardData& other) const noexcept;
    [[nodiscard]] bool IsCutTarget(keel::StringRef normPath) const noexcept;
};

/// Optional host-window & OS dialog service bound to a `Context` by `MainWindow` (or tests).
struct WindowHostService {
    keel::Function<void(keel::StringRef)> setTitle{};
    keel::Function<keel::String()> getTitle{};
    keel::Function<void(PixelRef)> setWindowIcon{};
    keel::Function<void()> minimize{};
    keel::Function<void()> maximize{};
    keel::Function<void()> restore{};
    keel::Function<void()> requestClose{};
    keel::Function<bool()> isMaximized{};
    keel::Function<bool()> isFocused{};
    keel::Function<bool()> supportsCustomTitleBar{};
    keel::Function<bool()> supportsServerTitleBar{};
    keel::Function<bool()> isCustomTitleBar{};
    keel::Function<bool(bool)> setCustomTitleBar{};
    keel::Function<bool()> isResizable{};
    keel::Function<bool()> hasOuterResizeFrame{};
    keel::Function<keel::f32()> getTopFrameOverlapDp{};
    keel::Function<void()> startSystemMove{};
    keel::Function<void(WindowHitRegion)> startSystemResize{};
    keel::Function<bool()> supportsFileDialogs{};
    keel::Function<bool()> supportsMultiWindow{};
    keel::Function<bool()> supportsWindowClose{};
    keel::Function<FileDialogResult(const FileDialogOptions&)> showFileDialog{};
    keel::Function<void(const FileDialogOptions&, keel::Function<void(FileDialogResult)>)> showFileDialogAsync{};
    keel::Function<MessageBoxChoice(const MessageBoxOptions&)> showMessageBox{};
    keel::Function<bool()> supportsFileManagerReveal{};
    keel::Function<bool(keel::StringRef, bool)> revealInFileManager{};
    keel::Function<bool()> supportsVirtualFileTransfer{};
    keel::Function<void(keel::StringRef, keel::ArrayRef<FileDialogFilter>, bool, keel::Function<void(FileDialogResult)>)> importVirtualFilesAsync{};
    keel::Function<bool(keel::StringRef, keel::StringRef)> downloadVirtualFileToHost{};
    keel::Function<void()> syncVirtualFilesystem{};
};

/// Primary immediate mode context coordinating input, layout, and rendering.
class Context {
public:
    Context();
    ~Context();

    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    // =========================================================================
    /// @name Public Application & Host API
    /// Frame lifecycle, input routing, themes, localization, zones, ID scopes,
    /// arena formatting, keyboard/mouse queries, clipboard, and time control.
    /// @{
    // =========================================================================

    // --- Frame Lifecycle ---
    /// Starts a frame and enters its root zone.
    ///
    /// `viewportSize` is in physical framebuffer pixels. The frame's single dp -> pixel factor is
    /// `displayScale * rootZoom`: `displayScale` is the OS / monitor scale and `rootZoom` is the user's UI zoom
    /// (the shell zoom). Layout, hit-testing and widget code work in dp and the canvas applies the factor
    /// uniformly, so text, strokes, spacing and input always scale together. A container with
    /// `.scale = ui.ScaleForZoom(z)` renders at `z` of `displayScale` and therefore does not follow `rootZoom`.
    void BeginFrame(Vec2 viewportSize, keel::f32 displayScale = 1.0f, keel::f32 rootZoom = 1.0f);
    void EndFrame(ICanvas& canvas);

    // --- Input Handling ---
    /// `pos` is in physical framebuffer pixels (same space as `BeginFrame`'s `viewportSize`);
    /// it is divided by the frame's pixels-per-dp factor to produce the dp mouse position, and is
    /// re-derived when that factor changes so the pointer stays under the cursor after a zoom.
    void OnMouseMove(Vec2 pos);
    void OnMouseDown(MouseButton button);
    void OnMouseUp(MouseButton button);
    void OnTextInput(keel::StringRef utf8Text);
    void OnTextComposition(keel::StringRef preeditText, keel::usize cursor = 0, keel::usize selectionLength = 0);
    void OnTextCompositionEnd(keel::StringRef committedText = {});
    void OnKeyDown(Key key, KeyModifiers mods = {});
    void OnKeyUp(Key key, KeyModifiers mods = {}) noexcept;
    void OnFocusLost() noexcept;
    void OnMouseWheel(keel::f32 x, keel::f32 y);
    void OnFilesDropped(keel::ArrayRef<keel::StringRef> paths, Vec2 posPx);

    // --- Touch & Mobile Gesture Handling ---
    /// Standard finger drag threshold (`8.0 dp`) distinguishing taps/long-presses from kinetic scrolling.
    static constexpr keel::f32 kTouchSlopDp = 8.0f;
    /// Standard stationary touch hold duration (`0.50 s`) triggering a synthetic right-click (`ContextMenu`).
    static constexpr keel::f64 kLongPressDelaySec = 0.50;
    /// Maximum tracked simultaneous touch pointers.
    static constexpr keel::usize kMaxTouchPoints = 8u;

    /// Touch pointer press (`posPx` in physical framebuffer pixels, matching `OnMouseMove`).
    void OnTouchDown(keel::i64 pointerId, Vec2 posPx);
    /// Touch pointer motion (`posPx` in physical framebuffer pixels).
    void OnTouchMove(keel::i64 pointerId, Vec2 posPx);
    /// Touch pointer lift (`posPx` in physical framebuffer pixels).
    void OnTouchUp(keel::i64 pointerId, Vec2 posPx);
    /// Cancels all active touch pointers and pending gestures (e.g. OS gesture / background transition).
    void OnTouchCancel() noexcept;

    [[nodiscard]] keel::usize GetActiveTouchCount() const noexcept { return m_touchPoints.size(); }
    [[nodiscard]] bool IsTouchActive() const noexcept { return !m_touchPoints.empty(); }
    [[nodiscard]] bool IsTouchPanning() const noexcept { return m_touchPanning; }

    /// Marks the active touch sequence as owned by a continuous drag control (Slider, Knob, Sash, Scrollbar thumb, etc.),
    /// suppressing parent container touch drag-scroll and long-press context menu triggers.
    void ClaimTouchDrag() noexcept;

    /// Returns pending 1-finger drag + kinetic fling scroll delta in the current coordinate space (`dp`).
    /// Positive `.y` means scroll down (finger swiped upward).
    [[nodiscard]] Vec2 GetTouchScrollDelta() const noexcept;
    /// Origin point of the active touch scroll / kinetic fling gesture in the current coordinate space (`dp`).
    [[nodiscard]] Vec2 GetTouchOriginPos() const noexcept { return CurrentSpace().Invert(m_touchAnchorPosDp); }
    /// Consumes horizontal and/or vertical touch scroll delta for this frame.
    void ConsumeTouchScrollDelta(bool horizontal = true, bool vertical = true) noexcept;
    /// Stops any ongoing post-release kinetic fling velocity along the specified axes.
    void StopTouchFling(bool horizontal = true, bool vertical = true) noexcept;

    /// Returns the active 2-finger pinch-to-zoom and pan gesture in the current coordinate space.
    [[nodiscard]] PinchGesture GetPinchGesture() const noexcept;
    /// Consumes the current frame's pinch pan/scale delta.
    void ConsumePinchGesture() noexcept;

    // --- Mobile / Display Safe Area & Soft Keyboard Occlusion Insets ---
    /// Sets display safe-area insets (camera notch, status bar, rounded corners, gesture bar) in root logical `dp`.
    void SetSafeAreaInsets(Padding insets) noexcept;
    [[nodiscard]] Padding GetSafeAreaInsets() const noexcept { return m_safeAreaInsets; }

    /// Sets bottom occlusion height of the on-screen software keyboard (IME) in root logical `dp` (`0` = hidden).
    void SetKeyboardOcclusionHeight(keel::f32 heightDp) noexcept;
    [[nodiscard]] keel::f32 GetKeyboardOcclusionHeight() const noexcept { return m_keyboardOcclusionHeight; }

    // --- IME Composition & OS File Drop Queries ---
    [[nodiscard]] const ImeCompositionState& GetImeComposition() const noexcept { return m_ime; }
    [[nodiscard]] bool IsImeComposing() const noexcept { return m_ime.active && !m_ime.text.empty(); }
    void SetImeTargetRect(Rect rect) noexcept { m_imeTargetRect = CurrentSpace().Apply(rect); }
    [[nodiscard]] Rect GetImeTargetRect() const noexcept { return m_imeTargetRect; }
    [[nodiscard]] bool WantsTextInput() const noexcept {
        const Id foc = m_focus.GetFocusedId();
        if (!foc.IsValid()) return false;
        return (m_editState.id == foc && !m_editState.readOnly) ||
               (m_customTextEditId == foc && !m_customTextEditReadOnly);
    }

    [[nodiscard]] bool HasDroppedFiles() const noexcept { return !m_droppedFiles.empty(); }
    [[nodiscard]] keel::ArrayRef<keel::String> GetDroppedFiles() const noexcept { return m_droppedFiles; }
    [[nodiscard]] Vec2 GetDroppedFilesPos() const noexcept { return CurrentSpace().Invert(m_droppedFilesPos); }
    void ConsumeDroppedFiles() noexcept { m_droppedFiles.clear(); }

    /// Sets the requested OS mouse cursor shape for the current frame.
    void SetCursor(CursorType cursor) noexcept { m_cursor = cursor; }

    /// Returns the OS mouse cursor shape requested during the current frame.
    [[nodiscard]] CursorType GetCursor() const noexcept { return m_cursor; }

    // --- Reactive Repaint & Idle Management ---
    /// Request the event loop to repaint a given number of frames (e.g. 3 frames to settle hover/click).
    void RequestRepaint(keel::i32 frames = 3) noexcept;

    /// Returns the number of pending repaint frames left in the counter.
    [[nodiscard]] keel::i32 GetRepaintFramesLeft() const noexcept { return m_repaintFrames; }

    /// Returns true if the UI requires a repaint (pending frames, mouse held down, or active edit/popup).
    [[nodiscard]] bool NeedsRepaint() const noexcept;

    /// Sets the idle heartbeat interval in milliseconds (e.g. 500ms). Set to -1 or 0 to disable periodic heartbeat (deep sleep).
    void SetIdleHeartbeatMs(keel::i32 timeoutMs) noexcept { m_idleHeartbeatMs = timeoutMs; }

    /// Returns the configured idle heartbeat interval in milliseconds.
    [[nodiscard]] keel::i32 GetIdleHeartbeatMs() const noexcept { return m_idleHeartbeatMs; }

    /// Recommended timeout in milliseconds for SDL_WaitEventTimeout in reactive mode.
    [[nodiscard]] keel::i32 GetRecommendedSleepTimeoutMs() const noexcept;

    // --- Dirty Rect & Damage Tracking ---
    /// Enables or disables dirty damage rect tracking (enabled by default).
    void SetDirtyRectEnabled(bool enabled) noexcept { m_damage.SetDirtyRectEnabled(enabled); }

    /// Returns whether dirty damage rect tracking is currently enabled.
    [[nodiscard]] bool IsDirtyRectEnabled() const noexcept { return m_damage.IsDirtyRectEnabled(); }

    // --- Window Live Resize Policy ---
    /// Enables or disables live UI reflow and redraw during interactive OS window border dragging (enabled by default).
    /// When false (deferred resize), the UI updates after the OS resize gesture step completes.
    void SetLiveResize(bool enabled) noexcept { m_liveResizeEnabled = enabled; }

    /// Returns whether live window resize is currently enabled.
    [[nodiscard]] bool IsLiveResizeEnabled() const noexcept { return m_liveResizeEnabled; }

    /// Sets the active color theme mode (Dark or Light) and adapts clear color & palette.
    void SetThemeMode(ThemeMode mode) noexcept;

    /// Returns the active theme mode (respects active `ui.Zone(...)` theme overrides).
    [[nodiscard]] ThemeMode GetThemeMode() const noexcept { return GetTheme().mode; }

    /// Returns true if dark mode is active in the current zone.
    [[nodiscard]] bool IsDarkMode() const noexcept { return GetTheme().mode == ThemeMode::Dark; }

    /// Returns the active theme palette tokens (respects active `ui.Zone(...)` theme overrides).
    [[nodiscard]] const ThemePalette& GetThemePalette() const noexcept { return GetTheme().palette; }

    /// Sets the full UI theme (palette, variants, metrics, typography, etc.).
    void SetTheme(const UiTheme& theme) noexcept {
        const keel::u64 prevFp = m_theme.Fingerprint();
        m_theme = theme;
        m_clearColor = m_theme.palette.background;
        if (m_theme.Fingerprint() != prevFp) {
            InvalidateAll();
        }
    }

    /// Returns the active UI theme: the root theme, or the theme of the innermost container zone that replaced it.
    [[nodiscard]] const UiTheme& GetTheme() const noexcept {
        const UiTheme* zt = GetZone()->theme;
        return (zt != nullptr) ? *zt : m_theme;
    }
    [[nodiscard]] UiTheme& GetTheme() noexcept {
        UiTheme* zt = GetZone()->theme;
        return (zt != nullptr) ? *zt : m_theme;
    }

    /// Sets the active clear color used by EndFrame when clearing dirty damage regions.
    void SetClearColor(Color color) noexcept { m_clearColor = color; }

    /// Returns the current clear color.
    [[nodiscard]] Color GetClearColor() const noexcept { return m_clearColor; }

    /// Sets the root layout spacing/padding density multiplier (1.0f = standard).
    void SetDensity(keel::f32 density) noexcept {
        m_rootDensity = (density > 0.0f) ? density : 1.0f;
        m_rootZone.density = m_rootDensity;
        InvalidateAll();
    }

    /// Returns the active spacing/padding density multiplier in the current container zone.
    [[nodiscard]] keel::f32 GetDensity() const noexcept {
        return GetZone()->density;
    }

    // --- Developer Debug & Inspector Tools ---
    /// Sets whether 1px color-coded debug bounding boxes and padding overlays are rendered.
    void SetDebugBounds(bool enabled) noexcept;
    [[nodiscard]] bool IsDebugBounds() const noexcept { return m_inspector.IsDebugBounds(); }

    /// Sets whether the interactive element inspector (Chrome DevTools style) is active.
    void SetInspectMode(bool enabled) noexcept;
    [[nodiscard]] bool IsInspectMode() const noexcept { return m_inspector.IsInspectMode(); }

    /// Returns true if this frame produced any visual damage requiring rasterization / blitting.
    [[nodiscard]] bool HasDirtyDamage() const noexcept { return m_damage.HasDirtyDamage(); }

    /// Returns true if the entire frame required a full repaint (e.g. window resize or tab switch).
    [[nodiscard]] bool IsFullRepaint() const noexcept { return m_damage.IsFullRepaint(); }

    /// Returns the active bounding rectangle of the dirty damage region for this frame (in logical points).
    [[nodiscard]] Rect GetDirtyRect() const noexcept { return m_damage.GetDirtyRect(); }

    /// Returns the list of mutually disjoint dirty damage rectangles for this frame (in logical points).
    [[nodiscard]] keel::ArrayRef<Rect> GetDirtyRects() const noexcept { return m_damage.GetDirtyRects(); }

    /// Returns the active bounding rectangle of the dirty damage region in physical pixels for GPU blitting.
    [[nodiscard]] Rect GetPhysicalDirtyRect() const noexcept {
        return m_damage.GetPhysicalDirtyRect(m_pixelsPerDp);
    }

    /// OS / monitor scale of this frame (100% = 1.0), as passed to `BeginFrame`.
    [[nodiscard]] keel::f32 GetDisplayScale() const noexcept { return m_displayScale; }

    /// User UI zoom of the frame's root zone (the shell zoom), as passed to `BeginFrame`.
    [[nodiscard]] keel::f32 GetRootZoom() const noexcept { return m_rootZoom; }

    /// The frame's single dp -> pixel factor: `GetDisplayScale() * GetRootZoom()`.
    [[nodiscard]] keel::f32 GetPixelsPerDp() const noexcept { return m_pixelsPerDp; }

    /// The `.scale` a container opened in the current space needs so that its content renders at `zoom` relative
    /// to the display scale, independent of the root (shell) zoom and of any scaled ancestor.
    [[nodiscard]] keel::f32 ScaleForZoom(keel::f32 zoom) const noexcept { return zoom / (m_rootZoom * GetZone()->scale); }

    /// Coordinate spaces: a container with a scale gives its subtree a local coordinate system. Layout, widget code
    /// and every coordinate this API takes or returns (mouse position, previous-frame bounds, tooltip anchors, popup
    /// and overlay rects, damage rects) are in the space of the innermost open container; hit testing and damage
    /// tracking happen in frame space. This is the transform from the current space to frame space.
    [[nodiscard]] Transform2D CurrentSpace() const noexcept;

    /// The transform from the space a node was laid out in (its own local space) to frame space, as of the
    /// previous frame. Identity for nodes outside any scaled container.
    [[nodiscard]] Transform2D GetNodeSpace(Id id) const noexcept;

    /// Returns the current logical viewport size used for layout.
    [[nodiscard]] Vec2 GetLogicalViewport() const noexcept {
        return m_viewportSize / m_pixelsPerDp;
    }

    /// Returns the active popup/overlay viewport rectangle, inset by safe-area/IME bounds and intersected with any enclosing clipping Box container.
    [[nodiscard]] Rect GetPopupViewportRect() const noexcept;

    /// Returns the full-bleed modal backdrop rectangle (intersected only with `confinePopups` containers, not safe-area insets).
    [[nodiscard]] Rect GetModalBackdropRect() const noexcept;

    /// Explicitly forces the next frame to perform a full screen redraw.
    void InvalidateAll() noexcept;

    /// Explicitly invalidates a rectangular region to be repainted in the next frame.
    void InvalidateRect(Rect rect) noexcept;

    /// Replaces the root `Locale` (strings, plural rules, number/date formats, and catalog) and triggers a redraw.
    void SetLocale(const Locale& locale) noexcept {
        const keel::u64 prevFp = m_locale.Fingerprint();
        m_locale = locale;
        if (!m_locale.builtinCatalog.has_value()) {
            m_locale.builtinCatalog = GetBuiltinCatalog(BuiltinLocale::English);
        }
        if (m_locale.Fingerprint() != prevFp) {
            InvalidateAll();
            RequestRepaint(2);
        }
    }

    /// Returns the active `Locale` for the current `Zone` (or the root `Context` locale when not overridden).
    [[nodiscard]] const Locale& GetLocale() const noexcept {
        const guikit::Zone* z = GetZone();
        return (z != nullptr && z->locale != nullptr) ? *z->locale : m_locale;
    }

    /// Replaces the root UI localization table and marks the frame dirty if any string changed.
    void SetStrings(const UiStrings& strings) noexcept {
        if (m_locale.strings != strings) {
            m_locale.strings = strings;
            InvalidateAll();
        }
    }

    /// Returns the active UI localization table (zone-aware) used by built-in widget placeholders, buttons, and labels.
    [[nodiscard]] const UiStrings& GetStrings() const noexcept { return GetLocale().strings; }

    // --- Environment Zone & Identity Scope Wrappers ---
    /// Opens a transparent environment scope overriding `theme`, `locale`, `scale`, `density`, `slotHeight`, `debugBounds`, or `inspectMode`.
    [[nodiscard]] ZoneScope Zone(const ZoneOptions& opts = {});
    /// Convenience overload opening a transparent environment scope with an inline `Locale` (safe with temporaries).
    [[nodiscard]] ZoneScope Zone(const Locale& locale);

    void PushZone(const ZoneOptions& opts);
    void PopZone() noexcept;

    /// Internal RAII guard pushing an already-resolved `Zone` onto `m_zoneStack` during post-layout execution.
    class ScopedResolvedZone {
    public:
        ScopedResolvedZone(Context& ctx, const guikit::Zone* zone) noexcept
            : m_ctx(&ctx), m_prevDepth(ctx.m_zoneStack.size()) {
            if (zone != nullptr) {
                ctx.m_zoneStack.push_back(zone);
                if (ctx.m_lastCanvas != nullptr) {
                    ctx.m_lastCanvas->SetDefaultFontStyle(ctx.GetTheme().DefaultFontStyle());
                }
            }
        }
        ~ScopedResolvedZone() noexcept {
            if (m_ctx != nullptr) {
                while (m_ctx->m_zoneStack.size() > m_prevDepth) {
                    m_ctx->m_zoneStack.pop_back();
                }
                if (m_ctx->m_lastCanvas != nullptr) {
                    m_ctx->m_lastCanvas->SetDefaultFontStyle(m_ctx->GetTheme().DefaultFontStyle());
                }
            }
        }
        ScopedResolvedZone(const ScopedResolvedZone&) = delete;
        ScopedResolvedZone& operator=(const ScopedResolvedZone&) = delete;
    private:
        Context* m_ctx{nullptr};
        keel::usize m_prevDepth{0};
    };

    /// Opens a transparent RAII identity scope mixing a stable key into all descendant widget IDs
    /// (prevents focus/state shifts when inserting, removing, or reordering dynamic list items).
    [[nodiscard]] ScopedId IdScope(keel::StringRef key);
    [[nodiscard]] ScopedId IdScope(keel::u64 key);
    [[nodiscard]] ScopedId IdScope(keel::i64 key);
    template <typename T>
        requires(keel::IsIntegral<T> && !keel::IsSame<T, bool> && !keel::IsSame<T, keel::u64> && !keel::IsSame<T, keel::i64>)
    [[nodiscard]] ScopedId IdScope(T key) {
        if constexpr (keel::IsSigned<T>) {
            return IdScope(keel::as<keel::i64>(key));
        } else {
            return IdScope(keel::as<keel::u64>(key));
        }
    }
    [[nodiscard]] ScopedId IdScope(const void* ptr);

    void PushId(keel::StringRef key);
    void PushId(keel::u64 key);
    void PushId(keel::i64 key);
    template <typename T>
        requires(keel::IsIntegral<T> && !keel::IsSame<T, bool> && !keel::IsSame<T, keel::u64> && !keel::IsSame<T, keel::i64>)
    void PushId(T key) {
        if constexpr (keel::IsSigned<T>) {
            PushId(keel::as<keel::i64>(key));
        } else {
            PushId(keel::as<keel::u64>(key));
        }
    }
    void PushId(const void* ptr);
    void PopId() noexcept;

    [[nodiscard]] const guikit::Zone* GetZone() const noexcept {
        if (!m_zoneStack.empty() && m_zoneStack.back() != nullptr) {
            return m_zoneStack.back();
        }
        if (!m_containerStack.empty() && m_containerStack.back() != nullptr) {
            return m_containerStack.back()->zone;
        }
        return &m_rootZone;
    }

    [[nodiscard]] bool IsDisabled() const noexcept {
        return (!m_containerStack.empty() && m_containerStack.back() != nullptr && m_containerStack.back()->disabled) || m_rowDisabled;
    }

    // --- String & Formatting Services ---
    [[nodiscard]] keel::StringRef String(keel::StringRef text);
    [[nodiscard]] keel::StringRef AllocString(keel::StringRef text);
    [[nodiscard]] UiText AllocText(UiText t) {
        if (!t.text.empty()) {
            t.text = AllocString(t.text);
        }
        if (!t.variants.empty()) {
            const keel::usize count = t.variants.size();
            auto* arr = m_arena.alloc_array<keel::StringRef>(count);
            keel::usize i = 0;
            for (keel::StringRef v : t.variants) {
                arr[i++] = v.empty() ? keel::StringRef{} : AllocString(v);
            }
            t.variants = keel::ArrayRef<keel::StringRef>(arr, count);
        }
        return t;
    }

    [[nodiscard]] Icon AllocIcon(Icon ic) {
        if (!ic.GetPath().empty()) {
            return ic.WithPath(AllocString(ic.GetPath()));
        }
        return ic;
    }

    [[nodiscard]] UiAffix AllocAffix(UiAffix a) {
        a.text = AllocText(a.text);
        a.icon = AllocIcon(a.icon);
        return a;
    }

    template <typename... Args>
    [[nodiscard]] keel::StringRef Format(keel::StringRef fmt, const Args&... args) {
        return keel::format_arena(m_arena, fmt, args...);
    }

    // --- Internationalization (i18n) & Regional Formatting Services ---

    /// Looks up `key` in the active `Locale` catalog (zone-aware); returns `key` if absent. Zero frame allocations.
    [[nodiscard]] keel::StringRef Tr(keel::StringRef key) const noexcept {
        return GetLocale().TranslateOr(key, key);
    }

    /// Translates `key` and formats positional (`{0}`, `{1}`) or sequential (`{}`) arguments into the frame arena.
    template <typename Arg0, typename... Args>
    [[nodiscard]] keel::StringRef Tr(keel::StringRef key, const Arg0& arg0, const Args&... args) {
        return keel::format_arena(m_arena, GetLocale().TranslateOr(key, key), arg0, args...);
    }

    /// Looks up `key` in the active `Locale` catalog, returning `fallback` when absent. Zero frame allocations.
    [[nodiscard]] keel::StringRef TrOr(keel::StringRef key, keel::StringRef fallback) const noexcept {
        return GetLocale().TranslateOr(key, fallback);
    }

    /// Looks up `key` (or `fallback`) and formats arguments into the frame arena.
    template <typename Arg0, typename... Args>
    [[nodiscard]] keel::StringRef TrOr(
        keel::StringRef key,
        keel::StringRef fallback,
        const Arg0& arg0,
        const Args&... args
    ) {
        return keel::format_arena(m_arena, GetLocale().TranslateOr(key, fallback), arg0, args...);
    }

    /// Context-disambiguated translation lookup (e.g. `ui.TrCtx("menu", "Open")` vs `ui.TrCtx("status", "Open")`).
    [[nodiscard]] keel::StringRef TrCtx(keel::StringRef context, keel::StringRef key) const noexcept {
        return GetLocale().TranslateOr(key, key, context);
    }

    /// Context-disambiguated translation with formatted arguments in the frame arena.
    template <typename Arg0, typename... Args>
    [[nodiscard]] keel::StringRef TrCtx(
        keel::StringRef context,
        keel::StringRef key,
        const Arg0& arg0,
        const Args&... args
    ) {
        return keel::format_arena(m_arena, GetLocale().TranslateOr(key, key, context), arg0, args...);
    }

    /// Resolves the CLDR plural form of `key` for `count` in the active `Locale` and formats `{0} = count` in the arena.
    [[nodiscard]] keel::StringRef TrPlural(keel::StringRef key, keel::i64 count) {
        return keel::format_arena(m_arena, GetLocale().TranslatePluralOr(key, count, key), count);
    }

    /// Resolves the CLDR plural form of `key` for `count` and formats custom positional arguments `{0}`, `{1}`, ...
    template <typename Arg0, typename... Args>
    [[nodiscard]] keel::StringRef TrPlural(
        keel::StringRef key,
        keel::i64 count,
        const Arg0& arg0,
        const Args&... args
    ) {
        return keel::format_arena(m_arena, GetLocale().TranslatePluralOr(key, count, key), arg0, args...);
    }

    /// Formats a floating-point number into the frame arena using the active `Locale`'s `NumberFormat`.
    [[nodiscard]] keel::StringRef FormatNumber(keel::f64 value, keel::i32 decimals = 2);

    /// Formats a calendar `DateTime` (date only) into the frame arena using the active `Locale`'s `DateTimeFormat`.
    [[nodiscard]] keel::StringRef FormatDate(const DateTime& dt);

    /// Formats a `DateTime` (clock time only) into the frame arena using the active `Locale`'s `DateTimeFormat`.
    [[nodiscard]] keel::StringRef FormatTime(const DateTime& dt, bool showSeconds = false);

    /// Formats a `DateTime` (date + clock time) into the frame arena using the active `Locale`'s `DateTimeFormat`.
    [[nodiscard]] keel::StringRef FormatDateTime(const DateTime& dt, bool showSeconds = false);

    /// @}

    // =========================================================================
    /// @name Custom Widget Authoring & Internal Engine Plumbing
    /// Low-level node graph construction, container stack, focus/overlay/modal
    /// coordination, text edit buffer plumbing, and persistent state storage.
    /// Application code should use free widget functions (`guikit::Button`, etc.)
    /// rather than calling these engine primitives directly.
    /// @{
    // =========================================================================

    // --- Core Engine Services for Widgets ---
    Id MakeChildId(keel::CallSite site);
    Id MakeChildIdForParent(Id parentId, keel::CallSite site);
    /// Computes the exact `Id` that the next `MakeChildId(site)` call in the current container/IdScope will produce without advancing its occurrence counter.
    [[nodiscard]] Id PeekNextChildId(keel::CallSite site) const noexcept;
    Response Interact(Id id);
    detail::Node* CreateNode(detail::NodeType type, Id id, bool disabled = false);

    /// Allocates and constructs arbitrary widget payload data in the per-frame scratch arena.
    template <typename T, typename... Args>
    [[nodiscard]] T* AllocPayload(Args&&... args) {
        return m_arena.create<T>(keel::forward<Args>(args)...);
    }

    [[nodiscard]] keel::Arena& GetArena() noexcept { return m_arena; }

    /// Optional per-node arena-backed surface gradients (zero bytes added to `sizeof(Node)`).
    struct NodeGradients {
        const Gradient* bg{nullptr};
        const Gradient* border{nullptr};
    };

    /// Attaches resolved background/border gradients from `StateColor` onto a container `node` for the current frame.
    /// Fast no-op when neither `StateColor` specifies a gradient.
    void ApplySurfaceGradients(
        detail::Node* node,
        const UiTheme& theme,
        const StateColor& bg,
        const StateColor& border,
        bool hovered = false,
        bool active = false,
        bool disabled = false
    );

    [[nodiscard]] NodeGradients GetNodeGradients(const detail::Node* node) const noexcept;

    /// Optional per-node arena-backed custom container underlay/overlay paint hooks (zero bytes added to `sizeof(Node)`).
    using CustomContainerPaintThunk = void (*)(const void* fnObj, ICanvas& canvas, Rect bounds, const UiTheme& theme);
    struct NodeCustomPaint {
        CustomContainerPaintThunk underlayThunk{nullptr};
        const void* underlayObj{nullptr};
        CustomContainerPaintThunk overlayThunk{nullptr};
        const void* overlayObj{nullptr};
    };

    void AttachContainerUnderlay(detail::Node* node, CustomContainerPaintThunk thunk, const void* fnObj, keel::u64 contentHash = 0);
    void AttachContainerOverlay(detail::Node* node, CustomContainerPaintThunk thunk, const void* fnObj, keel::u64 contentHash = 0);
    [[nodiscard]] NodeCustomPaint GetNodeCustomPaint(const detail::Node* node) const noexcept;

    void AdaptChildToContainer(detail::Node* node);
    [[nodiscard]] Rect GetPrevFrameBounds(Id id) const;
    [[nodiscard]] Rect GetPrevUnclippedBounds(Id id) const;
    [[nodiscard]] Rect GetParentPrevFrameBounds() const;

    // --- Internal Hierarchy & Scope Management ---
    /// Makes `node` the innermost container. Its children inherit its resolved zone and disabled state,
    /// and `PopContainer()` restores the enclosing container.
    void PushContainer(detail::Node* node);

    void PopContainer(detail::Node* node);

    /// Number of open containers, including the frame's root container.
    [[nodiscard]] keel::usize GetContainerDepth() const noexcept { return m_containerStack.size(); }

    /// Converts scaled outer sizing fields into parent units and pushes `node` onto the container stack.
    void FinishContainer(detail::Node* node) {
        if (node != nullptr) {
            node->SetOuterScale(node->GetRelativeScale());
        }
        PushContainer(node);
    }

    [[nodiscard]] detail::Node* GetCurrentContainer() const noexcept {
        return m_containerStack.empty() ? nullptr : m_containerStack.back();
    }

    // Imperative actions requested from Response
    void RequestFocus(Id id, FocusReason reason = FocusReason::Auto);
    [[nodiscard]] Id GetFocusedId() const noexcept { return m_focus.GetFocusedId(); }
    [[nodiscard]] InputModality GetInputModality() const noexcept { return m_focus.GetInputModality(); }
    [[nodiscard]] bool IsFocused(Id id) const noexcept;
    /// Returns true when `id` itself is focused OR any focusable descendant registered inside `ScopedFocusOwner(id)` is focused.
    [[nodiscard]] bool IsFocusWithin(Id id) const noexcept;
    /// Returns true when `id` has focus AND the focus ring should be drawn (`:focus-visible` semantics:
    /// true for keyboard navigation, false after mouse/pointer click on non-text controls).
    [[nodiscard]] bool IsFocusVisible(Id id) const noexcept {
        return m_focus.IsFocusVisible() && IsFocused(id);
    }
    void PushFocusOwner(Id ownerId, bool trapTab = false);
    void PopFocusOwner() noexcept;
    void BindFocusOwner(Id ownerId, Id focusableId, bool trapTab = false) {
        m_focus.BindFocusOwner(ownerId, focusableId, trapTab);
    }
    class [[nodiscard]] FocusOwnerScope {
    public:
        FocusOwnerScope(Context& ctx, Id ownerId, bool trapTab = false)
            : m_ctx(&ctx) {
            ctx.PushFocusOwner(ownerId, trapTab);
        }
        FocusOwnerScope(FocusOwnerScope&& other) noexcept
            : m_ctx(other.m_ctx) {
            other.m_ctx = nullptr;
        }
        FocusOwnerScope(const FocusOwnerScope&) = delete;
        FocusOwnerScope& operator=(const FocusOwnerScope&) = delete;
        FocusOwnerScope& operator=(FocusOwnerScope&&) = delete;
        ~FocusOwnerScope() noexcept {
            if (m_ctx) {
                m_ctx->PopFocusOwner();
            }
        }
    private:
        Context* m_ctx{nullptr};
    };
    [[nodiscard]] FocusOwnerScope ScopedFocusOwner(Id ownerId, bool trapTab = false) {
        return FocusOwnerScope(*this, ownerId, trapTab);
    }
    [[nodiscard]] bool HasActiveTextEdit(Id id) const noexcept { return m_editState.id == id && id.IsValid(); }
    void ClearFocus() noexcept {
        if (m_editState.id == m_focus.GetFocusedId()) {
            FlushActiveEditHistory();
            m_editState.id = Id::Null();
        }
        if (m_customTextEditId == m_focus.GetFocusedId()) {
            m_customTextEditId = Id::Null();
        }
        m_focus.SetFocusedId(Id::Null());
        m_focus.SetFocusVisible(false);
    }

    [[nodiscard]] Id GetActiveId() const noexcept { return m_focus.GetActiveId(); }
    void SetActiveId(Id id) noexcept { m_focus.SetActiveId(id); }
    /// @name Automation & Remote Inspection Hooks (zero overhead when disabled)
    /// @{
    void SetAutomationCaptureEnabled(bool enabled) noexcept { m_automationCapture = enabled; }
    [[nodiscard]] bool IsAutomationCaptureEnabled() const noexcept { return m_automationCapture; }

    void RecordAutomationLabel(Id id, keel::StringRef label) {
        if (m_automationCapture) RecordAutomationLabelSlow(id, label);
    }
    void RecordAutomationBool(Id id, bool val) {
        if (m_automationCapture) RecordAutomationBoolSlow(id, val);
    }
    void RecordAutomationInt(Id id, keel::i64 val, keel::i64 minV = 0, keel::i64 maxV = 0) {
        if (m_automationCapture) RecordAutomationIntSlow(id, val, minV, maxV);
    }
    void RecordAutomationFloat(Id id, keel::f64 val, keel::f64 minV = 0.0, keel::f64 maxV = 0.0) {
        if (m_automationCapture) RecordAutomationFloatSlow(id, val, minV, maxV);
    }
    void RecordAutomationText(Id id, keel::StringRef text) {
        if (m_automationCapture) RecordAutomationTextSlow(id, text);
    }
    void RecordAutomationExtra(Id id, keel::StringRef extra) {
        if (m_automationCapture) RecordAutomationExtraSlow(id, extra);
    }

    void EnqueueAutomationAction(PendingAutomationAction action);
    void ClearPendingAutomationActions() noexcept { m_pendingAutomationActions.clear(); }
    [[nodiscard]] bool HasPendingAutomationActions() const noexcept { return !m_pendingAutomationActions.empty(); }

    [[nodiscard]] bool ConsumeAutomationFloat(Id id, keel::f32& ioVal, keel::f32 minV, keel::f32 maxV) noexcept;
    [[nodiscard]] bool ConsumeAutomationFloat(Id id, keel::f64& ioVal, keel::f64 minV, keel::f64 maxV) noexcept;
    [[nodiscard]] bool ConsumeAutomationInt(Id id, keel::i32& ioVal, keel::i32 minV, keel::i32 maxV) noexcept;
    [[nodiscard]] bool ConsumeAutomationInt(Id id, keel::usize& ioVal, keel::usize minV, keel::usize maxV) noexcept;
    [[nodiscard]] bool ConsumeAutomationBool(Id id, bool& ioVal) noexcept;
    [[nodiscard]] bool ConsumeAutomationText(Id id, keel::String& ioText) noexcept;
    [[nodiscard]] bool ConsumeAutomationText(Id id, keel::StringSink sink) noexcept;

    using EndFrameHookFn = void(*)(Context& ctx, ICanvas& canvas, void* userCtx);
    void SetEndFrameHook(EndFrameHookFn fn, void* userCtx) noexcept {
        m_endFrameHook = fn;
        m_endFrameHookCtx = userCtx;
    }

    /// Replays the already-solved frame tree and active overlays onto `altCanvas` without invoking `OnRender`.
    void ReplayCurrentFrameToCanvas(ICanvas& altCanvas);

    /// Serializes the current solved frame tree, hit-test visibility, metrics, and layout anomalies to JSON.
    void BuildAutomationSnapshotJson(
        keel::String& outJson,
        const AutomationSnapshotOptions& opts,
        const AutomationHostSnapshotInfo& hostInfo
    ) const;

    /// Queries nodes in the current solved frame tree matching `selector`.
    void QueryAutomationNodes(
        const AutomationSelector& selector,
        keel::Array<AutomationNodeHit>& outHits
    ) const;
    void QueryAutomationAnomaliesJson(keel::String& outJson) const;

    /// Adjusts the scroll offset of the given scroll container node (clamped to `[0 .. maxScroll]`).
    bool ScrollContainerToReveal(Id scrollId, Rect targetRectDp) noexcept;
    /// @}

    [[nodiscard]] keel::u64 GetFrameIndex() const noexcept { return m_frameIndex; }
    [[nodiscard]] keel::usize GetCustomStateCount() const noexcept { return m_stateStore.Size(); }

    // --- Internal Type-Safe Drag-and-Drop & Last-Item Tracking ---
    [[nodiscard]] bool IsDraggingPayload() const noexcept { return m_dragDrop.IsDragging(); }
    void CancelDrag() noexcept {
        m_dragDrop.Cancel();
        InvalidateAll();
        RequestRepaint(2);
    }
    [[nodiscard]] detail::DragDropManager& GetDragDropManager() noexcept { return m_dragDrop; }
    [[nodiscard]] const detail::DragDropManager& GetDragDropManager() const noexcept { return m_dragDrop; }
    void SetLastItem(Id id, Rect rect) noexcept {
        m_lastItemId = id;
        m_lastItemRect = rect;
    }
    [[nodiscard]] Id GetLastItemId() const noexcept { return m_lastItemId; }
    [[nodiscard]] Rect GetLastItemRect() const noexcept { return m_lastItemRect; }

    /// Enables or disables recording frame draw commands into the arena-backed `DrawList` before `ICanvas::Submit`.
    void SetDrawListEnabled(bool enabled) noexcept { m_drawListEnabled = enabled; }
    [[nodiscard]] bool IsDrawListEnabled() const noexcept { return m_drawListEnabled; }
    [[nodiscard]] const DrawList& GetLastDrawList() const noexcept { return m_drawList; }
    [[nodiscard]] ICanvas* GetCanvas() const noexcept {
        if (m_lastCanvas != nullptr) {
            m_lastCanvas->SetDefaultFontStyle(GetTheme().DefaultFontStyle());
        }
        return m_lastCanvas;
    }
    void BindCanvas(ICanvas* canvas) noexcept { m_lastCanvas = canvas; }
    void ClearCanvas() noexcept { m_lastCanvas = nullptr; }

    // --- Clipboard & Host Services ---
    using ClipboardGetFn = keel::Function<keel::String()>;
    using ClipboardSetFn = keel::Function<void(keel::StringRef)>;
    using FileClipboardGetFn = keel::Function<FileClipboardData()>;
    using FileClipboardSetFn = keel::Function<void(const FileClipboardData&)>;
    using OpenUrlFn = keel::Function<void(keel::StringRef)>;

    void SetClipboardCallbacks(ClipboardGetFn getFn, ClipboardSetFn setFn);
    void SetClipboardText(keel::StringRef text);
    [[nodiscard]] keel::String GetClipboardText() const;

    void SetFileClipboardCallbacks(FileClipboardGetFn getFn, FileClipboardSetFn setFn);
    void SetClipboardFiles(FileClipboardOp op, keel::ArrayRef<keel::String> paths);
    void SetClipboardFile(FileClipboardOp op, keel::StringRef path);
    void ClearClipboardFiles();
    [[nodiscard]] FileClipboardData GetClipboardFiles() const;
    [[nodiscard]] bool HasClipboardFiles() const;
    [[nodiscard]] bool HasFileClipboardCallbacks() const noexcept { return m_fileClipboardGetFn ? true : false; }

    void SetOpenUrlCallback(OpenUrlFn fn) { m_openUrlFn = keel::move(fn); }
    void OpenUrl(keel::StringRef url) const {
        if (!url.empty() && m_openUrlFn) {
            m_openUrlFn(url);
        }
    }

    /// Binds OS window-control and native dialog callbacks (called automatically by `MainWindow`).
    void SetWindowHostService(WindowHostService service) { m_windowHost = keel::move(service); }
    [[nodiscard]] const WindowHostService& GetWindowHostService() const noexcept { return m_windowHost; }

    /// Configures an optional virtual filesystem sandbox root boundary (e.g. `"/home/user"` on WebAssembly)
    /// automatically injected into `ShowFileDialog*` / `ShowFileDialogAsync` when `opts.rootBoundary` is empty.
    void SetVirtualFsRootBoundary(keel::StringRef rootBoundary);
    [[nodiscard]] keel::StringRef GetVirtualFsRootBoundary() const noexcept { return m_virtualFsRootBoundary.as_ref(); }
    void SetVirtualFsShowHiddenFiles(bool show) noexcept { m_virtualFsShowHiddenFiles = show; }
    [[nodiscard]] bool GetVirtualFsShowHiddenFiles() const noexcept { return m_virtualFsShowHiddenFiles; }

    /// Registers a rectangle in the current coordinate space as a window caption/drag area for CSD hit-testing.
    void RegisterWindowDragRect(Rect rect);
    /// Registers a layout node whose laid-out bounds become a window caption/drag area at end of frame.
    void RegisterWindowDragNode(Id nodeId);
    /// Registers an explicit rectangle for a semantic window control button (`MinimizeButton`/`MaximizeButton`/`CloseButton`).
    void RegisterWindowControlRect(WindowHitRegion region, Rect rect);
    /// Registers a layout node whose laid-out bounds map to a semantic window control button at end of frame.
    void RegisterWindowControlNode(WindowHitRegion region, Id nodeId);
    /// Registers the client-drawn outer CSD window frame thickness in logical dp (used for resize hit-testing & overlap suppression).
    void RegisterWindowFrameInset(keel::f32 insetDp) noexcept { m_currWindowFrameInsetDp = keel::max(0.0f, insetDp); }
    [[nodiscard]] keel::f32 GetActiveWindowFrameInsetDp() const noexcept { return m_currWindowFrameInsetDp; }
    [[nodiscard]] keel::f32 GetPrevWindowFrameInsetDp() const noexcept { return m_prevWindowFrameInsetDp; }

    /// Resolves the OS CSD hit-test region at `logicalPos` (`clientPx / dpiScale`) using host resizable/maximized state.
    [[nodiscard]] WindowHitRegion ResolveWindowHitRegion(Vec2 logicalPos, keel::f32 resizeBorderDp = 6.0f) const noexcept;
    /// Resolves the OS CSD hit-test region at `logicalPos` with explicit `resizable` and `maximized` flags.
    [[nodiscard]] WindowHitRegion ResolveWindowHitRegion(
        Vec2 logicalPos,
        bool resizable,
        bool maximized,
        keel::f32 resizeBorderDp = 6.0f,
        bool outerResizeFrame = false
    ) const noexcept;

    /// Clears held mouse button state after a blocking native OS modal dialog returns (prevents stuck button press).
    void ResetMouseButtonsAfterModalDialog() noexcept;

    keel::StringRef EnsureTextEdit(
        Id id,
        keel::StringRef initialText,
        bool multiline = false,
        bool readOnly = false
    );

    keel::StringRef GetOrStartTextEdit(
        Id id,
        keel::StringRef initialText,
        keel::usize& outCursor,
        bool& outChanged,
        bool& outSubmitted,
        bool multiline = false
    );

    keel::StringRef GetOrStartTextEdit(
        Id id,
        keel::StringRef initialText,
        keel::usize& outCursor,
        keel::usize& outSelectionAnchor,
        bool& outChanged,
        bool& outSubmitted,
        bool multiline = false,
        bool readOnly = false
    );

    void SetTextEditBuffer(Id id, keel::StringRef text);
    void SetTextEditCursor(Id id, keel::usize cursor, keel::usize selectionAnchor) noexcept;
    void SetTextEditAutoClose(
        Id id,
        bool enabled,
        bool allowSingleQuotes = true,
        bool suppressPostfixQuotes = false
    ) noexcept;
    void SetTextEditBehavior(Id id, bool blurOnSubmit, bool blurOnCancel) noexcept;
    void SetTextEditIndentation(Id id, keel::u8 tabSize, bool insertSpaces) noexcept;
    void ApplyTextEditChange(Id id, keel::StringRef newText, keel::usize newCursor, keel::usize newSelectionAnchor);
    bool UndoTextEdit(Id id);
    bool RedoTextEdit(Id id);
    [[nodiscard]] bool CanUndoTextEdit(Id id) const noexcept;
    [[nodiscard]] bool CanRedoTextEdit(Id id) const noexcept;
    [[nodiscard]] keel::usize GetTextEditCursor(Id id) const noexcept {
        return (m_editState.id == id && id.IsValid()) ? m_editState.cursor : 0;
    }
    void SetSuspendDirectEditInput(bool suspend) noexcept { m_suspendDirectEditInput = suspend; }
    /// Registers a custom zero-copy text editor (e.g. TextDocument-backed TextArea or WYSIWYG MarkdownEditor)
    /// as the active text input owner for IME activation, blink scheduling, and Tab capture without cloning into TextBuffer.
    void RegisterCustomTextEdit(Id id, bool multiline, bool readOnly) noexcept;
    [[nodiscard]] bool GetTextEditSelection(Id id, keel::usize& outStart, keel::usize& outEnd) const noexcept;
    [[nodiscard]] keel::usize GetTextEditAnchor(Id id) const noexcept {
        return (m_editState.id == id && id.IsValid()) ? m_editState.selectionAnchor : 0;
    }

    // --- Cursor Configuration & State ---
    void SetCursorConfig(const CursorConfig& config) noexcept { m_cursorConfig = config; }
    [[nodiscard]] const CursorConfig& GetCursorConfig() const noexcept { return m_cursorConfig; }
    [[nodiscard]] bool IsCursorVisible(keel::Optional<CursorBlinkMode> modeOverride = keel::kNullOpt) const noexcept;
    void ResetCursorBlink() noexcept;

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif
    // --- Deterministic Time Control (for unit tests / animations) ---
    void SetCurrentTime(keel::f64 timeSeconds) noexcept;
    void AdvanceTime(keel::f64 deltaSeconds) noexcept;
    [[nodiscard]] keel::f64 GetCurrentTime() const noexcept { return m_currentTimeSec; }
    [[nodiscard]] keel::f64 GetCurrentTimeSec() const noexcept { return m_currentTimeSec; }

    // --- Popup, Tooltip, Modal & Overlay Management ---
    void RegisterEndFrameHook(detail::EndFrameHook hook) { m_overlays.RegisterEndFrameHook(hook); }

    /// Registers a per-frame callback invoked during `EndFrame` right after layout arrangement and
    /// post-layout widget updates (such as deferred `Scene` paint callbacks), before hit-tree commit and rendering.
    /// Preserves the active container scope, coordinate `Transform2D` space, `Zone` (`theme`, `locale`, `scale`, `density`),
    /// and `IdScope` at registration time.
    template <typename F>
        requires requires(keel::Decay<F>& f) { f(); }
    void OnAfterLayout(F&& fn) {
        using Decayed = keel::Decay<F>;
        if constexpr (keel::IsPointer<Decayed>) {
            if (!fn) return;
        } else if constexpr (requires(const Decayed& f) { f.operator bool(); }) {
            if (!static_cast<bool>(fn)) return;
        }
        Decayed* stored = m_arena.create<Decayed>(keel::forward<F>(fn));
        m_postLayoutCallbacks.push_back(PostLayoutCallback{
            .ctx = stored,
            .zone = GetZone(),
            .container = m_containerStack.empty() ? nullptr : m_containerStack.back(),
            .idSeed = m_idStack.empty() ? 0u : m_idStack.back(),
            .hasIdSeed = !m_idStack.empty(),
            .invoke = +[](void* p) { (*static_cast<Decayed*>(p))(); },
            .destroy = nullptr  // owned by m_arena DtorNode
        });
    }
    void OpenPopup(Id id, Rect bounds, Rect anchorRect = Rect{}, Id portalId = Id::Null());
    void AddOpenPopupRect(Rect bounds);
    void ClosePopup();
    void DismissTransientOverlays();
    [[nodiscard]] bool HasOpenTransientOverlay() const noexcept;
    [[nodiscard]] bool IsPopupOpen(Id id) const noexcept { return m_overlays.IsPopupOpen(id); }
    [[nodiscard]] bool WasPopupDismissedThisFrame() const noexcept { return m_overlays.WasPopupDismissedThisFrame(); }
    [[nodiscard]] bool HasChildPopupOpenOrDismissed(Id popoverId) const noexcept {
        return m_overlays.HasChildPopupOpenOrDismissed(popoverId);
    }
    [[nodiscard]] Id GetOpenPopupId() const noexcept { return m_overlays.GetOpenPopupId(); }
    [[nodiscard]] Id GetOpenPopupPortalId() const noexcept { return m_overlays.GetOpenPopupPortalId(); }
    [[nodiscard]] Rect GetOpenPopupRect() const noexcept { return CurrentSpace().Invert(m_overlays.GetOpenPopupRect()); }
    [[nodiscard]] bool IsPointInOpenPopup(Vec2 framePos) const noexcept;
    void SetOpenPopupVisualHash(keel::u64 hash) noexcept { m_overlays.SetOpenPopupVisualHash(hash); }
    template <typename F>
        requires requires(keel::Decay<F>& f, ICanvas& c) { f(c); }
    void RegisterOverlay(F&& drawFn, OverlayLayer layer = OverlayLayer::Popup) {
        using Decayed = keel::Decay<F>;
        if constexpr (keel::IsPointer<Decayed>) {
            if (!drawFn) return;
        } else if constexpr (requires(const Decayed& f) { f.operator bool(); }) {
            if (!static_cast<bool>(drawFn)) return;
        }
        Decayed* stored = m_arena.create<Decayed>(keel::forward<F>(drawFn));
        m_overlays.AddOverlayPass(detail::OverlayPass{
            .ctx = stored,
            .invoke = +[](void* p, ICanvas& c) { (*static_cast<Decayed*>(p))(c); },
            .destroy = nullptr,  // owned by m_arena DtorNode
            .clipRect = PopupViewportInFrame(),
            .space = CurrentSpace(),
            .layer = layer,
            .defaultFontStyle = GetTheme().DefaultFontStyle()
        });
    }
    template <typename F>
        requires requires(keel::Decay<F>& f, ICanvas& c) { f(c); }
    void RegisterBoundedOverlay(Rect frameClipRect, F&& drawFn, OverlayLayer layer = OverlayLayer::Notification) {
        using Decayed = keel::Decay<F>;
        if constexpr (keel::IsPointer<Decayed>) {
            if (!drawFn) return;
        } else if constexpr (requires(const Decayed& f) { f.operator bool(); }) {
            if (!static_cast<bool>(drawFn)) return;
        }
        Decayed* stored = m_arena.create<Decayed>(keel::forward<F>(drawFn));
        m_overlays.AddOverlayPass(detail::OverlayPass{
            .ctx = stored,
            .invoke = +[](void* p, ICanvas& c) { (*static_cast<Decayed*>(p))(c); },
            .destroy = nullptr,
            .clipRect = frameClipRect,
            .space = Transform2D{},
            .layer = layer,
            .defaultFontStyle = GetTheme().DefaultFontStyle()
        });
    }
    void InvalidateDamageRectQuiet(Rect frameRect) noexcept;
    void MarkModalOverlayActive() noexcept { m_overlays.MarkModalOverlayActive(); }
    void RegisterOverlayHitRegion(Id id, Rect rect, OverlayLayer layer = OverlayLayer::Popup);
    template <typename F>
        requires requires(keel::Decay<F>& f) { f(); }
    void RegisterOverlayHitBuilder(F&& builderFn) {
        using Decayed = keel::Decay<F>;
        if constexpr (keel::IsPointer<Decayed> || requires(const Decayed& f) { static_cast<bool>(f); }) {
            if (!static_cast<bool>(builderFn)) return;
        }
        Decayed* stored = m_arena.create<Decayed>(keel::forward<F>(builderFn));
        m_overlays.AddOverlayHitBuilder(detail::OverlayHitBuilder{
            .ctx = stored,
            .invoke = +[](void* p) { (*static_cast<Decayed*>(p))(); },
            .destroy = nullptr,  // owned by m_arena DtorNode
            .space = CurrentSpace(),
            .scopeZLayer = CurrentScopeZLayer(),
            .ownerPortalId = CurrentPortalId()
        });
    }
    /// RAII scope guard that enters an overlay's hit-testing context at `layer` and restores the previous context on exit.
    class [[nodiscard]] OverlayHitCheckScope {
    public:
        OverlayHitCheckScope(Context& ctx, Id id, OverlayLayer layer = OverlayLayer::Popup) noexcept
            : m_ctx(&ctx)
            , m_prevId(ctx.m_activeOverlayHitCheckId)
            , m_prevLayer(ctx.m_activeOverlayHitCheckLayer) {
            ctx.m_activeOverlayHitCheckId = id;
            ctx.m_activeOverlayHitCheckLayer = layer;
        }
        OverlayHitCheckScope(OverlayHitCheckScope&& other) noexcept
            : m_ctx(other.m_ctx)
            , m_prevId(other.m_prevId)
            , m_prevLayer(other.m_prevLayer) {
            other.m_ctx = nullptr;
        }
        OverlayHitCheckScope(const OverlayHitCheckScope&) = delete;
        OverlayHitCheckScope& operator=(const OverlayHitCheckScope&) = delete;
        OverlayHitCheckScope& operator=(OverlayHitCheckScope&&) = delete;
        ~OverlayHitCheckScope() noexcept {
            if (m_ctx) {
                m_ctx->m_activeOverlayHitCheckId = m_prevId;
                m_ctx->m_activeOverlayHitCheckLayer = m_prevLayer;
            }
        }
    private:
        Context* m_ctx{nullptr};
        Id m_prevId{Id::Null()};
        OverlayLayer m_prevLayer{OverlayLayer::Popup};
    };

    [[nodiscard]] OverlayHitCheckScope ScopedOverlayHitCheck(
        Id id,
        OverlayLayer layer = OverlayLayer::Popup
    ) noexcept {
        return OverlayHitCheckScope(*this, id, layer);
    }
    void BeginWidgetExecution() noexcept { ++m_widgetExecDepth; }
    void EndWidgetExecution() noexcept { if (m_widgetExecDepth > 0) --m_widgetExecDepth; }
    [[nodiscard]] bool IsMouseOccluded(Id id, Vec2 pos) const noexcept;
    /// Returns true if any overlay/portal strictly above `layer` (or another blocking overlay on `layer`) occludes `pos`.
    [[nodiscard]] bool IsOverlayOccluded(
        Id id,
        Vec2 pos,
        OverlayLayer layer = OverlayLayer::Panel
    ) const noexcept {
        return IsOverlayOccludedInFrame(id, CurrentSpace().Apply(pos), layer);
    }
    [[nodiscard]] bool IsRectHovered(Id id, const Rect& rect) const noexcept;
    [[nodiscard]] bool IsMouseBlockedForCurrentScope() const noexcept;
    void SetTooltip(UiText tooltip, Rect anchorRect);
    /// Tooltip requested during the current frame (empty if none).
    [[nodiscard]] const UiText& GetActiveTooltip() const noexcept { return m_overlays.GetActiveTooltip(); }
    void RegisterFocusable(Id id, bool disabled = false);

    void BeginModalScope(Id id, Rect backdropRect) noexcept;
    void EndModalScope(bool stillOpen = true, Id id = Id::Null()) noexcept;
    void ClearModalBlock(Id id = Id::Null()) noexcept;

    void BeginPopoverScope(Id id) noexcept;
    void EndPopoverScope(bool stillOpen = true, Id id = Id::Null()) noexcept;
    void ClearPopoverBlock(Id id) noexcept;
    [[nodiscard]] bool HasPrevFramePopover(Id id) const noexcept;
    [[nodiscard]] bool HasOpenPopover() const noexcept { return m_overlays.HasAnyPrevFramePopover() || m_overlays.IsInPopoverScope(); }
    [[nodiscard]] bool WasPopoverDismissRequestedThisFrame() const noexcept { return m_dismissPopoversThisFrame; }
    [[nodiscard]] bool IsTopPopover(Id id) const noexcept;

    [[nodiscard]] bool IsInModalScope() const noexcept { return m_overlays.IsInModalScope(); }
    [[nodiscard]] Id GetPrevFrameModalId() const noexcept { return m_overlays.GetPrevFrameModalId(); }
    [[nodiscard]] bool HasPrevFrameModal(Id id) const noexcept;
    [[nodiscard]] bool IsTopModal(Id id) const noexcept;
    [[nodiscard]] bool HasModalAboveCurrentScope() const noexcept;
    [[nodiscard]] bool HasPrevFramePopoverOver(Id modalId) const noexcept;

    /// `pos` is in the current space.
    [[nodiscard]] bool IsModalBlocking(Vec2 pos) const noexcept { return IsModalBlockingInFrame(CurrentSpace().Apply(pos)); }

    /// Frame-space variant used by the context's own hit testing.
    [[nodiscard]] bool IsModalBlockingInFrame(Vec2 pos, Id exemptModalId = Id::Null()) const noexcept;

    /// Returns true if an open `Popover` sits above the current scope and covers `pos` (in current space).
    [[nodiscard]] bool IsPopoverBlocking(Vec2 pos) const noexcept { return IsPopoverBlockingInFrame(CurrentSpace().Apply(pos)); }

    /// Frame-space variant used by the context's own hit testing.
    [[nodiscard]] bool IsPopoverBlockingInFrame(Vec2 pos, Id ownerPortalOverride = Id::Null()) const noexcept;

    // --- Input Queries & Consumption ---
    /// Mouse position in the current space (see `CurrentSpace()`).
    [[nodiscard]] Vec2 GetMousePos() const noexcept { return CurrentSpace().Invert(m_mousePos); }
    /// Mouse position at the moment the left button was pressed (stable even if the cursor moved later in the same frame).
    [[nodiscard]] Vec2 GetMousePressPos() const noexcept { return CurrentSpace().Invert(m_mousePressPos); }

    [[nodiscard]] bool IsMouseDown(MouseButton button = MouseButton::Left) const noexcept {
        const auto idx = keel::as<keel::usize>(button);
        return idx < kMouseButtonCount && m_mouseDownButtons[idx] && !IsMouseBlockedForCurrentScope();
    }
    [[nodiscard]] bool IsMouseClicked(MouseButton button = MouseButton::Left) const noexcept {
        const auto idx = keel::as<keel::usize>(button);
        return idx < kMouseButtonCount && m_mouseClickedButtons[idx] && !IsMouseBlockedForCurrentScope();
    }
    [[nodiscard]] bool IsMouseReleased(MouseButton button = MouseButton::Left) const noexcept {
        const auto idx = keel::as<keel::usize>(button);
        return idx < kMouseButtonCount && m_mouseReleasedButtons[idx];
    }
    [[nodiscard]] bool IsMouseDoubleClicked() const noexcept { return m_mouseDoubleClicked && !IsMouseBlockedForCurrentScope(); }

    [[nodiscard]] bool IsRightMouseDown() const noexcept { return IsMouseDown(MouseButton::Right); }
    [[nodiscard]] bool IsRightMouseClicked() const noexcept { return IsMouseClicked(MouseButton::Right); }
    [[nodiscard]] bool IsRightMouseReleased() const noexcept { return IsMouseReleased(MouseButton::Right); }
    [[nodiscard]] bool IsMiddleMouseDown() const noexcept { return IsMouseDown(MouseButton::Middle); }
    [[nodiscard]] bool IsMiddleMouseClicked() const noexcept { return IsMouseClicked(MouseButton::Middle); }
    [[nodiscard]] bool IsMiddleMouseReleased() const noexcept { return IsMouseReleased(MouseButton::Middle); }

    void ConsumeMouseClick() noexcept {
        m_mouseClickedButtons = {};
        m_mouseReleasedButtons = {};
        m_mouseDoubleClicked = false;
    }

    [[nodiscard]] bool IsKeyDown(Key key) const noexcept {
        const auto idx = keel::as<keel::usize>(key);
        return idx > 0u && idx < kKeyCount && m_keyDown[idx];
    }
    [[nodiscard]] bool IsKeyPressed(Key key) const noexcept {
        const auto idx = keel::as<keel::usize>(key);
        return idx > 0u && idx < kKeyCount && m_keyPressed[idx];
    }
    [[nodiscard]] bool IsKeyReleased(Key key) const noexcept {
        const auto idx = keel::as<keel::usize>(key);
        return idx > 0u && idx < kKeyCount && m_keyReleased[idx];
    }

    /// Standard maximum interval in seconds between two clicks to qualify as a double-click.
    static constexpr keel::f64 kDoubleClickThresholdSec = 0.45;

    void SetKeyModifiers(KeyModifiers mods) noexcept { m_keyMods = mods; }
    [[nodiscard]] KeyModifiers GetKeyModifiers() const noexcept { return m_keyMods; }
    [[nodiscard]] Vec2 GetViewportSize() const noexcept { return m_viewportSize; }
    [[nodiscard]] Vec2 GetMouseWheel() const noexcept {
        return IsMouseBlockedForCurrentScope() ? Vec2{0.0f, 0.0f} : m_mouseWheel;
    }
    void ConsumeMouseWheel() noexcept { m_mouseWheel = {0.0f, 0.0f}; }
    bool ConsumeKey(Key key);
    bool ConsumeKey(Key key, KeyModifiers& outMods);
    bool ConsumeNextKey(Key& outKey, KeyModifiers& outMods) noexcept;
    void ProcessPendingKeys(keel::FunctionRef<bool(Key, KeyModifiers)> handler);
    bool ConsumeShortcut(KeyChord chord);

    // --- Semantic Keymap & Action Routing ---
    [[nodiscard]] Keymap& GetKeymap() noexcept { return m_keymap; }
    [[nodiscard]] const Keymap& GetKeymap() const noexcept { return m_keymap; }
    void SetKeymap(const Keymap& keymap) noexcept { m_keymap = keymap; InvalidateAll(); }
    void BindAction(KeyAction action, KeyChord primary, KeyChord secondary = {}, KeyChord tertiary = {}) noexcept {
        m_keymap.Bind(action, primary, secondary, tertiary);
        InvalidateAll();
    }
    [[nodiscard]] bool MatchesAction(KeyAction action, Key key, KeyModifiers mods) const noexcept {
        return m_keymap.Matches(action, key, mods);
    }
    [[nodiscard]] KeyAction ResolveAction(Key key, KeyModifiers mods) const noexcept {
        return m_keymap.Resolve(key, mods);
    }
    [[nodiscard]] KeyAction ResolveActionIn(
        Key key,
        KeyModifiers mods,
        keel::ArrayRef<const KeyAction> candidates
    ) const noexcept {
        return m_keymap.ResolveIn(key, mods, candidates);
    }
    bool ConsumeAction(KeyAction action);

    /// Formats `chord` as a platform UI badge string (`"Ctrl+S"` / `"Cmd+S"`) in the per-frame arena (`""` if invalid).
    [[nodiscard]] keel::StringRef ChordShortcut(KeyChord chord);

    /// Formats the active primary binding for `action` from `GetKeymap()` in the per-frame arena (`""` if unbound).
    [[nodiscard]] keel::StringRef ActionShortcut(KeyAction action);

    /// Appends `" (<shortcut>)"` to `label` in the per-frame arena when `action` has a bound chord (or returns `label` if unbound).
    [[nodiscard]] keel::StringRef FormatTooltip(keel::StringRef label, KeyAction action);

    /// Appends `" (<shortcut>)"` to `label` in the per-frame arena when `chord` is valid (or returns `label` if invalid).
    [[nodiscard]] keel::StringRef FormatTooltip(keel::StringRef label, KeyChord chord);

    // --- Deferred Menu & Command Accelerators (Focus-Priority Aware) ---
    [[nodiscard]] bool ShouldProbeAccelerators() const noexcept;
    void RegisterDeferredAccelerator(Id itemId, KeyAction action, KeyChord chord);
    [[nodiscard]] bool ConsumeLatchedAccelerator(Id itemId) noexcept;
    void DispatchDeferredAccelerators();

    /// Suppresses `Tab` / `Shift+Tab` focus traversal and clears pending character text input for interactive key-chord recorders.
    void RequestKeyCapture() noexcept;

    [[nodiscard]] keel::Array<keel::String> ConsumePendingTextInput();
    void ScrollToId(Id id);

    // --- Generic Persistent State Storage ---
    /// Typed state storage across frames for widgets by deterministic Id and Type (garbage-collected if unused for 600+ frames).
    template <typename T>
    [[nodiscard]] T& GetOrCreateState(Id id, T defaultVal = T{}) {
        return m_stateStore.GetOrCreate<T>(id, keel::move(defaultVal), m_frameIndex, m_currentTimeSec, false);
    }

    /// Long-lived typed state storage that survives tab switches, collapsed trees, and hidden panels without 600-frame eviction.
    template <typename T>
    [[nodiscard]] T& GetOrCreatePersistentState(Id id, T defaultVal = T{}) {
        return m_stateStore.GetOrCreate<T>(id, keel::move(defaultVal), m_frameIndex, m_currentTimeSec, true);
    }

    /// Finds persistent typed state associated with a unique widget Id, or nullptr if not found.
    template <typename T>
    [[nodiscard]] const T* FindState(Id id) const {
        return m_stateStore.Find<T>(id);
    }

    template <typename T>
    [[nodiscard]] T* FindMutableState(Id id) {
        return m_stateStore.FindMutable<T>(id, m_frameIndex, m_currentTimeSec);
    }

    /// @}

private:
    friend class TableScope;
    friend class TableRowScope;
    friend class detail::TextBuffer;

    // Frame-space variants used by the context's own hit testing and damage tracking
    [[nodiscard]] keel::u8 CurrentScopeZLayer() const noexcept;
    [[nodiscard]] Id CurrentPortalId() const noexcept;
    [[nodiscard]] bool IsMouseOccludedInFrame(Id id, Vec2 framePos) const noexcept;
    [[nodiscard]] bool IsOverlayOccludedInFrame(Id id, Vec2 framePos, OverlayLayer layer) const noexcept;
    [[nodiscard]] Rect PopupViewportInFrame() const noexcept;
    [[nodiscard]] Rect ModalBackdropInFrame() const noexcept;
    void AutoScrollFocusedForKeyboard() noexcept;
    void InvalidateFrameRect(Rect frameRect) noexcept;

    [[nodiscard]] bool PushRowDisabled(bool disabled) noexcept {
        const bool prev = m_rowDisabled;
        m_rowDisabled = prev || disabled;
        return prev;
    }
    void PopRowDisabled(bool prevDisabled) noexcept {
        m_rowDisabled = prevDisabled;
    }

    void FlushActiveEditHistory() noexcept;
    [[nodiscard]] bool IsDirectEditAllowed() const noexcept;
    void RenderNodeRecursive(detail::Node* node, ICanvas& canvas, const Rect& dirtyRect, const UiTheme& parentTheme);
    void RenderModalsRecursive(detail::Node* node, ICanvas& canvas, const Rect& dirtyRect, const UiTheme& parentTheme);
    bool UpdateScrollAreasRecursive(detail::Node* node);

    // Core decomposed subsystems
    detail::StateStore m_stateStore;
    detail::DamageTracker m_damage;
    detail::HitTestTree m_hitTree;
    detail::OverlayManager m_overlays;
    detail::FocusManager m_focus;
    detail::DebugInspector m_inspector;
    detail::DragDropManager m_dragDrop;
    Id m_lastItemId{Id::Null()};
    Rect m_lastItemRect{};

    UiTheme m_theme{UiTheme::Dark()};
    Locale m_locale{};
    Color m_clearColor{11, 15, 25, 255}; // Tailwind Slate-950 #0B0F19
    bool m_liveResizeEnabled{true};
    bool m_drawListEnabled{true};

    keel::Arena m_arena;
    DrawList m_drawList;
    guikit::Zone m_rootZone{&m_theme, &m_locale, 1.0f, 1.0f};
    keel::SmallArray<const guikit::Zone*, 16> m_zoneStack;
    keel::SmallArray<keel::u64, 16> m_idStack;
    keel::SmallArray<detail::Node*, 16> m_containerStack;
    keel::f32 m_rootDensity{1.0f};
    bool m_rowDisabled{false};
    detail::Node* m_root{nullptr};
    ICanvas* m_lastCanvas{nullptr};

    Vec2 m_viewportSize{800.0f, 600.0f};
    keel::f32 m_displayScale{1.0f};
    keel::f32 m_rootZoom{1.0f};
    keel::f32 m_pixelsPerDp{1.0f}; ///< m_displayScale * m_rootZoom
    Padding m_safeAreaInsets{};
    keel::f32 m_keyboardOcclusionHeight{0.0f};

    // Time & Cursor animation state
    void SyncAutoClock() noexcept;
    CursorConfig m_cursorConfig{};
    keel::u64 m_startTimeNs{0};
    keel::f64 m_currentTimeSec{0.0};
    keel::f64 m_lastInputTimeSec{0.0};
    bool m_manualTime{false};

    // Input state
    [[nodiscard]] bool AnyMouseDownRaw() const noexcept {
        for (bool down : m_mouseDownButtons) {
            if (down) return true;
        }
        return false;
    }
    [[nodiscard]] bool AnyMouseClickedRaw() const noexcept {
        for (bool clicked : m_mouseClickedButtons) {
            if (clicked) return true;
        }
        return false;
    }

    Vec2 m_mousePos{-10000.0f, -10000.0f};        ///< dp
    Vec2 m_mousePosPx{-10000.0f, -10000.0f};      ///< physical pixels, source of truth across scale changes
    Vec2 m_mousePressPos{-10000.0f, -10000.0f};   ///< dp at last left-button press
    Vec2 m_mousePressPosPx{-10000.0f, -10000.0f}; ///< physical pixels at last left-button press
    keel::StaticArray<bool, kMouseButtonCount> m_mouseDownButtons{};
    keel::StaticArray<bool, kMouseButtonCount> m_mouseClickedButtons{};
    keel::StaticArray<bool, kMouseButtonCount> m_mouseReleasedButtons{};
    bool m_mouseDoubleClicked{false};
    keel::f64 m_lastClickTimeSec{-1.0};
    Vec2 m_lastClickPos{-10000.0f, -10000.0f};
    Vec2 m_mouseWheel{0.0f, 0.0f};
    KeyModifiers m_keyMods{};
    keel::StaticArray<bool, kKeyCount> m_keyDown{};
    keel::StaticArray<bool, kKeyCount> m_keyPressed{};
    keel::StaticArray<bool, kKeyCount> m_keyReleased{};
    Keymap m_keymap{Keymap::Default()};
    keel::i32 m_repaintFrames{3};
    keel::i32 m_idleHeartbeatMs{500};

    // Multi-touch, kinetic fling, pinch-to-zoom & long-press state
    struct TouchPoint {
        keel::i64 id{0};
        Vec2 posPx{0.0f, 0.0f};
        Vec2 startPosPx{0.0f, 0.0f};
    };
    keel::SmallArray<TouchPoint, kMaxTouchPoints> m_touchPoints{};
    keel::i64 m_touchPrimaryId{0};
    Vec2 m_touchAnchorPosPx{-10000.0f, -10000.0f};
    Vec2 m_touchAnchorPosDp{-10000.0f, -10000.0f};
    Vec2 m_touchScrollDeltaDp{0.0f, 0.0f};
    Vec2 m_touchVelocityDp{0.0f, 0.0f};
    Vec2 m_touchFlingVelDp{0.0f, 0.0f};
    keel::f64 m_lastTouchMoveSec{0.0};
    keel::f64 m_lastFlingStepSec{0.0};
    keel::f64 m_longPressStartSec{0.0};
    Vec2 m_pinchPrevCenterPx{0.0f, 0.0f};
    keel::f32 m_pinchPrevDistPx{0.0f};
    Vec2 m_pinchCenterDp{0.0f, 0.0f};
    Vec2 m_pinchPanDeltaDp{0.0f, 0.0f};
    keel::f32 m_pinchScaleAccum{1.0f};
    bool m_touchPanning{false};
    bool m_touchDragClaimed{false};
    bool m_touchSuppressClick{false};
    bool m_touchReleaseHoverResetPending{false};
    bool m_longPressPending{false};

    // Clipboard & host state
    ClipboardGetFn m_clipboardGetFn{};
    ClipboardSetFn m_clipboardSetFn{};
    FileClipboardGetFn m_fileClipboardGetFn{};
    FileClipboardSetFn m_fileClipboardSetFn{};
    OpenUrlFn m_openUrlFn{};
    WindowHostService m_windowHost{};
    keel::String m_virtualFsRootBoundary{};
    bool m_virtualFsShowHiddenFiles = false;
    keel::String m_clipboardText{};
    FileClipboardData m_clipboardFiles{};
    CursorType m_cursor{CursorType::Default};

    // Per-frame & retained Client-Side Decoration (CSD) window drag and control regions
    struct WindowControlRect {
        WindowHitRegion region{WindowHitRegion::Client};
        Rect rect{};
    };
    struct WindowControlNodeRef {
        WindowHitRegion region{WindowHitRegion::Client};
        Id nodeId{Id::Null()};
    };
    keel::SmallArray<Rect, 8> m_currWindowDragRects;
    keel::SmallArray<Id, 8> m_currWindowDragNodes;
    keel::SmallArray<Rect, 8> m_prevWindowDragRects;
    keel::SmallArray<WindowControlRect, 6> m_currWindowControlRects;
    keel::SmallArray<WindowControlNodeRef, 6> m_currWindowControlNodes;
    keel::SmallArray<WindowControlRect, 6> m_prevWindowControlRegions;
    keel::f32 m_currWindowFrameInsetDp{0.0f};
    keel::f32 m_prevWindowFrameInsetDp{0.0f};

    // Active text editing buffer, diff undo/redo histories, IME & OS file drop state
    detail::TextBuffer m_editState;
    Id m_customTextEditId{Id::Null()};
    bool m_customTextEditMultiline{false};
    bool m_customTextEditReadOnly{false};
    keel::HashMap<Id, detail::TextEditHistory> m_editHistories;
    ImeCompositionState m_ime;
    Rect m_imeTargetRect{0.0f, 0.0f, 0.0f, 0.0f};
    keel::Array<keel::String> m_droppedFiles;
    Vec2 m_droppedFilesPos{0.0f, 0.0f};
    bool m_suspendDirectEditInput{false};

    struct QueuedKeyEvent {
        Key key;
        KeyModifiers mods;
    };
    struct DeferredAccelerator {
        Id itemId{Id::Null()};
        KeyAction action{KeyAction::None};
        KeyChord chord{};
    };
    keel::Array<keel::String> m_pendingTextInput;
    keel::Array<QueuedKeyEvent> m_pendingKeyEvents;
    keel::SmallArray<DeferredAccelerator, 32> m_registeredAccelerators;
    Id m_latchedAcceleratorId{Id::Null()};
    bool m_latchedAcceleratorConsumed{false};
    bool m_acceleratorsDispatchedThisFrame{false};
    bool m_captureKeysNextFrame{false};
    bool m_dismissPopoversRequested{false};
    bool m_dismissPopoversThisFrame{false};

    // Active overlay hit-builder / scope tracking
    enum class FramePhase : keel::u8 {
        Idle = 0,
        Building,
        PostLayout,
        Rendering
    };
    [[nodiscard]] bool IsFocusBlockedByOverlay(Id queryId, Id focusedId) const noexcept;
    FramePhase m_framePhase{FramePhase::Idle};
    const Transform2D* m_spaceOverride{nullptr};
    bool m_runningOverlayHitBuilder{false};
    keel::u8 m_overlayBuilderZLayer{0};
    Id m_overlayBuilderPortalId{Id::Null()};
    Id m_activeOverlayHitCheckId{Id::Null()};
    OverlayLayer m_activeOverlayHitCheckLayer{OverlayLayer::Popup};
    keel::i32 m_widgetExecDepth{0};

    struct PostLayoutCallback {
        void* ctx{nullptr};
        const guikit::Zone* zone{nullptr};
        detail::Node* container{nullptr};
        keel::u64 idSeed{0};
        bool hasIdSeed{false};
        void (*invoke)(void*){nullptr};
        void (*destroy)(void*) noexcept {nullptr};
    };
    void ClearPostLayoutCallbacks() noexcept;
    keel::SmallArray<PostLayoutCallback, 4> m_postLayoutCallbacks;

    keel::HashMap<keel::u64, keel::u32> m_childIdCounts;
    keel::HashMap<const detail::Node*, NodeGradients> m_nodeGradients;
    keel::HashMap<const detail::Node*, NodeCustomPaint> m_nodeCustomPaint;
    keel::u64 m_frameIndex{0};

    void RecordAutomationLabelSlow(Id id, keel::StringRef label);
    void RecordAutomationBoolSlow(Id id, bool val);
    void RecordAutomationIntSlow(Id id, keel::i64 val, keel::i64 minV, keel::i64 maxV);
    void RecordAutomationFloatSlow(Id id, keel::f64 val, keel::f64 minV, keel::f64 maxV);
    void RecordAutomationTextSlow(Id id, keel::StringRef text);
    void RecordAutomationExtraSlow(Id id, keel::StringRef extra);
    bool m_automationCapture{false};
    keel::HashMap<Id, AutomationWidgetMeta> m_automationMeta;
    keel::Array<PendingAutomationAction> m_pendingAutomationActions;
    EndFrameHookFn m_endFrameHook{nullptr};
    void* m_endFrameHookCtx{nullptr};
    bool m_lastEndFrameHasTooltip{false};
    bool m_lastEndFrameDebugBounds{false};
    bool m_lastEndFrameInspectMode{false};
};

/// RAII scope guard marking active widget execution (used by free-function widget entry points).
class WidgetExecGuard {
public:
    explicit WidgetExecGuard(Context& ui) noexcept : m_ui(ui) { m_ui.BeginWidgetExecution(); }
    ~WidgetExecGuard() noexcept { m_ui.EndWidgetExecution(); }
    WidgetExecGuard(const WidgetExecGuard&) = delete;
    WidgetExecGuard& operator=(const WidgetExecGuard&) = delete;
private:
    Context& m_ui;
};

} // namespace guikit
