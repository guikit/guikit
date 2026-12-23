#pragma once

#include "guikit/backend/null_canvas.hpp"
#include "guikit/context.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/optional.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace guikit {

/// Recorded visible text fragment captured in logical frame coordinates (`dp`) by `TestDriver`.
struct FoundText {
    keel::String text{};
    Rect bounds{};
    keel::f32 fontSize{0.0f};
    Color color{};
    FontStyle fontStyle{FontStyle::Regular};

    [[nodiscard]] keel::StringRef Text() const noexcept { return text.as_ref(); }
};

/// Recorded visible monochrome image-mask draw captured in logical frame coordinates (`dp`) by `TestDriver`.
struct FoundImageMask {
    keel::String source{};
    Rect bounds{};
    Color tint{};
};

/// Headless virtual-framebuffer spy canvas used by `TestDriver`.
/// Maintains an exact frame-space (`dp`) text buffer across full repaints, partial dirty-rect
/// updates, and 0%-CPU idle frames without disabling `Context` dirty-rectangle tracking.
class TestDriverCanvas : public NullCanvas {
public:
    TestDriverCanvas() noexcept = default;
    ~TestDriverCanvas() override = default;

    void Begin(keel::u32 width, keel::u32 height, keel::f32 scale = 1.0f) override;
    void End() override;
    void SetScale(keel::f32 scale) override;
    void PushTransform(const Transform2D& transform) override;
    void PopTransform() override;
    void PushClip(Rect clipRect) override;
    void PopClip() override;
    void Clear(Color color, keel::Optional<Rect> rect = keel::kNullOpt) override;

    void DrawText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) override;
    void DrawTextStyled(
        keel::StringRef text,
        Vec2 pos,
        keel::f32 fontSize,
        Color color,
        FontStyle style,
        keel::f32 angleDeg = 0.0f
    ) override;
    void DrawTextBox(
        keel::StringRef text,
        Rect bounds,
        keel::f32 fontSize,
        Color color,
        keel::f32 alignX = 0.0f,
        keel::f32 alignY = 0.5f
    ) override;
    void DrawTextBoxStyled(
        keel::StringRef text,
        Rect bounds,
        keel::f32 fontSize,
        Color color,
        FontStyle style,
        keel::f32 alignX = 0.0f,
        keel::f32 alignY = 0.5f
    ) override;
    bool DrawImageMask(
        keel::StringRef source,
        Rect destRect,
        Color tint,
        keel::f32 cornerRadius = 0.0f
    ) override;

    [[nodiscard]] keel::ArrayRef<FoundText> GetRenderedTexts() const noexcept { return m_texts; }
    [[nodiscard]] keel::ArrayRef<FoundImageMask> GetRenderedImageMasks() const noexcept { return m_imageMasks; }
    void ResetRenderedTexts() noexcept {
        m_texts.clear();
        m_imageMasks.clear();
    }

private:
    struct DriverTransform {
        keel::f32 scale{1.0f};
        Vec2 offset{0.0f, 0.0f};
    };

    [[nodiscard]] Rect ToFrameDp(Rect localRect) const noexcept;
    [[nodiscard]] Rect CurrentClipDp() const noexcept;
    void RecordTextDp(keel::StringRef text, Rect frameBounds, keel::f32 fontSize, Color color, FontStyle style);

    keel::f32 m_pixelsPerDp{1.0f};
    keel::f32 m_xfScale{1.0f};
    Vec2 m_xfOffset{0.0f, 0.0f};
    Rect m_rootViewportDp{};
    keel::SmallArray<DriverTransform, 8> m_xfStack{};
    keel::SmallArray<Rect, 16> m_clipStackDp{};
    keel::Array<FoundText> m_texts{};
    keel::Array<FoundImageMask> m_imageMasks{};
};

/// Deterministic headless UI automation and integration-test driver over `Context` + `TestDriverCanvas`.
///
/// Supports both **mounted** stateful workflows (`Mount(fn)` -> `Click("Save")`, `TypeText("abc")`,
/// `Drag(from, to)`) and **imperative** per-frame stepping (`StepFrame(fn)` / `Settle(fn)`).
class TestDriver {
public:
    explicit TestDriver(
        Vec2 viewportDp = {1024.0f, 768.0f},
        keel::f32 displayScale = 1.0f,
        keel::f32 rootZoom = 1.0f
    );

    TestDriver(const TestDriver&) = delete;
    TestDriver& operator=(const TestDriver&) = delete;

    // --- Accessors & Viewport Configuration ---
    [[nodiscard]] Context& Ui() noexcept { return m_ui; }
    [[nodiscard]] const Context& Ui() const noexcept { return m_ui; }
    [[nodiscard]] Context& GetContext() noexcept { return m_ui; }
    [[nodiscard]] const Context& GetContext() const noexcept { return m_ui; }

    [[nodiscard]] TestDriverCanvas& Canvas() noexcept { return m_canvas; }
    [[nodiscard]] const TestDriverCanvas& Canvas() const noexcept { return m_canvas; }

    void SetViewport(Vec2 viewportDp, keel::f32 displayScale = 1.0f, keel::f32 rootZoom = 1.0f) noexcept;
    [[nodiscard]] Vec2 GetViewport() const noexcept { return m_viewportDp; }

    // --- Frame Lifecycle & Mounting ---
    /// Binds a persistent UI builder callback and runs `settleFrames` initial frames so layout & hit-test bounds are ready.
    void Mount(keel::Function<void(Context&)> buildFn, keel::u32 settleFrames = 2);

    /// Replaces the bound UI builder callback without stepping a frame.
    void SetBuildCallback(keel::Function<void(Context&)> buildFn) { m_buildFn = keel::move(buildFn); }

    /// Runs a single frame using the mounted callback.
    void StepFrame();

    /// Runs `frames` consecutive frames using the mounted callback (default `2` settles layout + hit-test).
    void Settle(keel::u32 frames = 2);

    /// Runs a single frame with an explicit one-off UI builder callable.
    template <typename BuildFn>
        requires requires(BuildFn&& fn, Context& ctx) { fn(ctx); }
    void StepFrame(BuildFn&& buildFn) {
        const keel::f32 pxFactor = m_displayScale * m_rootZoom;
        m_ui.BeginFrame({m_viewportDp.x * pxFactor, m_viewportDp.y * pxFactor}, m_displayScale, m_rootZoom);
        buildFn(m_ui);
        m_ui.EndFrame(m_canvas);
    }

    /// Runs `frames` consecutive frames with an explicit UI builder callable.
    template <typename BuildFn>
        requires requires(BuildFn&& fn, Context& ctx) { fn(ctx); }
    void Settle(BuildFn&& buildFn, keel::u32 frames = 2) {
        for (keel::u32 i = 0; i < frames; ++i) {
            StepFrame(buildFn);
        }
    }

    // --- Semantic Queries (Logical Frame `dp`) ---
    /// Returns true if an exact visible text string is currently rendered on screen.
    [[nodiscard]] bool Exists(keel::StringRef text) const noexcept;

    /// Returns true if any rendered text contains `substring` (case-sensitive).
    [[nodiscard]] bool ContainsText(keel::StringRef substring) const noexcept;

    /// Counts how many currently visible text runs exactly equal `text`.
    [[nodiscard]] keel::usize CountText(keel::StringRef text) const noexcept;

    /// Finds the logical `dp` bounds of the `occurrence`-th exact match of `text` (or `kNullOpt` if absent).
    [[nodiscard]] keel::Optional<Rect> FindByText(keel::StringRef text, keel::usize occurrence = 0) const noexcept;

    /// Finds the logical `dp` bounds of the first visible text run containing `substring` (or `kNullOpt` if absent).
    [[nodiscard]] keel::Optional<Rect> FindContainingText(keel::StringRef substring, keel::usize occurrence = 0) const noexcept;

    /// Returns the logical `dp` bounds of `text` (or empty `{}` if not found).
    [[nodiscard]] Rect GetBounds(keel::StringRef text, keel::usize occurrence = 0) const noexcept;

    /// Returns the previous-frame logical `dp` bounds of a widget/container by its `Id`.
    [[nodiscard]] Rect GetBounds(Id id) const noexcept;

    /// Returns all currently visible rendered text fragments in logical frame `dp`.
    [[nodiscard]] keel::ArrayRef<FoundText> RenderedTexts() const noexcept { return m_canvas.GetRenderedTexts(); }

    /// Returns all currently visible rendered monochrome image masks in logical frame `dp`.
    [[nodiscard]] keel::ArrayRef<FoundImageMask> RenderedImageMasks() const noexcept { return m_canvas.GetRenderedImageMasks(); }

    // --- High-Level Pointer & Keyboard Simulation ---
    /// Moves the pointer to `posDp` (in logical frame `dp`) and steps 1 frame if mounted.
    void MoveTo(Vec2 posDp);
    bool MoveTo(keel::StringRef text, keel::usize occurrence = 0);

    /// Clicks `button` at `posDp` (move -> press -> frame -> release -> settle).
    void Click(Vec2 posDp, MouseButton button = MouseButton::Left);
    bool Click(keel::StringRef text, keel::usize occurrence = 0);

    /// Convenience right-click helper at `posDp` or on visible `text`.
    void RightClick(Vec2 posDp) { Click(posDp, MouseButton::Right); }
    bool RightClick(keel::StringRef text, keel::usize occurrence = 0);

    /// Performs a rapid double-click at `posDp` or on visible `text`.
    void DoubleClick(Vec2 posDp);
    bool DoubleClick(keel::StringRef text, keel::usize occurrence = 0);

    /// Smoothly drags `button` from `fromDp` to `toDp` across `steps` intermediate move frames, then releases.
    void Drag(Vec2 fromDp, Vec2 toDp, keel::u32 steps = 4, MouseButton button = MouseButton::Left);
    bool Drag(keel::StringRef fromText, keel::StringRef toText, keel::u32 steps = 4);

    /// Delivers UTF-8 text input (`OnTextInput`) and settles if mounted.
    void TypeText(keel::StringRef utf8Text);

    /// Presses and releases `key` with optional `mods` (`OnKeyDown` -> frame -> `OnKeyUp` -> frame).
    void PressKey(Key key, KeyModifiers mods = {});

    /// Fires a keyboard shortcut chord (`PressChord(Key::S, {.ctrl = true})` or `PressChord(KeyChord::Primary(Key::A))`).
    void PressChord(Key key, KeyModifiers mods) { PressKey(key, mods); }
    void PressChord(KeyChord chord);

    /// Scrolls the mouse wheel at `posDp` (or over visible `text`) and settles if mounted.
    void ScrollWheel(Vec2 posDp, keel::f32 dx, keel::f32 dy);
    bool ScrollWheel(keel::StringRef text, keel::f32 dx, keel::f32 dy, keel::usize occurrence = 0);

    /// Advances deterministic `Context` clock by `deltaSeconds` and steps 1 frame if mounted.
    void AdvanceTime(keel::f64 deltaSeconds);

private:
    [[nodiscard]] Vec2 ToPhysicalPx(Vec2 posDp) const noexcept {
        const keel::f32 factor = m_displayScale * m_rootZoom;
        return {posDp.x * factor, posDp.y * factor};
    }

    Context m_ui{};
    TestDriverCanvas m_canvas{};
    keel::Function<void(Context&)> m_buildFn{};
    Vec2 m_viewportDp{1024.0f, 768.0f};
    keel::f32 m_displayScale{1.0f};
    keel::f32 m_rootZoom{1.0f};
};

} // namespace guikit
