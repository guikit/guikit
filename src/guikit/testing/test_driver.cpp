#include "guikit/testing/test_driver.hpp"
#include "keel/math.h"

namespace guikit {

// ============================================================================
// TestDriverCanvas
// ============================================================================

void TestDriverCanvas::Begin(keel::u32 width, keel::u32 height, keel::f32 scale) {
    NullCanvas::Begin(width, height, scale);
    m_pixelsPerDp = (scale > 0.0f) ? scale : 1.0f;
    m_xfScale = 1.0f;
    m_xfOffset = {0.0f, 0.0f};
    m_xfStack.clear();
    m_clipStackDp.clear();
    m_rootViewportDp = Rect(
        0.0f,
        0.0f,
        keel::as<keel::f32>(width) / m_pixelsPerDp,
        keel::as<keel::f32>(height) / m_pixelsPerDp
    );
}

void TestDriverCanvas::End() {
    NullCanvas::End();
}

void TestDriverCanvas::SetScale(keel::f32 scale) {
    NullCanvas::SetScale(scale);
    m_pixelsPerDp = (scale > 0.0f) ? scale : 1.0f;
}

void TestDriverCanvas::PushTransform(const Transform2D& transform) {
    NullCanvas::PushTransform(transform);
    m_xfStack.push_back(DriverTransform{.scale = m_xfScale, .offset = m_xfOffset});
    m_xfOffset = {
        m_xfOffset.x + transform.offset.x * m_xfScale,
        m_xfOffset.y + transform.offset.y * m_xfScale
    };
    m_xfScale *= transform.scale;
}

void TestDriverCanvas::PopTransform() {
    NullCanvas::PopTransform();
    if (!m_xfStack.empty()) {
        const DriverTransform prev = m_xfStack.back();
        m_xfStack.pop_back();
        m_xfScale = prev.scale;
        m_xfOffset = prev.offset;
    }
}

Rect TestDriverCanvas::ToFrameDp(Rect localRect) const noexcept {
    return Rect(
        localRect.x * m_xfScale + m_xfOffset.x,
        localRect.y * m_xfScale + m_xfOffset.y,
        localRect.w * m_xfScale,
        localRect.h * m_xfScale
    );
}

Rect TestDriverCanvas::CurrentClipDp() const noexcept {
    return m_clipStackDp.empty() ? m_rootViewportDp : m_clipStackDp.back();
}

void TestDriverCanvas::PushClip(Rect clipRect) {
    NullCanvas::PushClip(clipRect);
    const Rect frameClip = ToFrameDp(clipRect);
    const Rect merged = CurrentClipDp().Intersect(frameClip);
    m_clipStackDp.push_back(merged);
}

void TestDriverCanvas::PopClip() {
    NullCanvas::PopClip();
    if (!m_clipStackDp.empty()) {
        m_clipStackDp.pop_back();
    }
}

void TestDriverCanvas::Clear(Color color, keel::Optional<Rect> rect) {
    NullCanvas::Clear(color, rect);
    const Rect clearRegion = rect.has_value()
        ? CurrentClipDp().Intersect(ToFrameDp(*rect))
        : CurrentClipDp();
    if (clearRegion.w <= 0.0f || clearRegion.h <= 0.0f) {
        return;
    }
    if (clearRegion.x <= 0.5f &&
        clearRegion.y <= 0.5f &&
        clearRegion.Right() >= m_rootViewportDp.w - 0.5f &&
        clearRegion.Bottom() >= m_rootViewportDp.h - 0.5f) {
        m_texts.clear();
        m_imageMasks.clear();
        return;
    }
    keel::usize writeIdx = 0;
    for (keel::usize i = 0; i < m_texts.size(); ++i) {
        if (!clearRegion.Contains(m_texts[i].bounds.Center())) {
            if (writeIdx != i) {
                m_texts[writeIdx] = keel::move(m_texts[i]);
            }
            ++writeIdx;
        }
    }
    while (m_texts.size() > writeIdx) {
        m_texts.pop_back();
    }
    keel::usize maskWriteIdx = 0;
    for (keel::usize i = 0; i < m_imageMasks.size(); ++i) {
        if (!clearRegion.Contains(m_imageMasks[i].bounds.Center())) {
            if (maskWriteIdx != i) {
                m_imageMasks[maskWriteIdx] = keel::move(m_imageMasks[i]);
            }
            ++maskWriteIdx;
        }
    }
    while (m_imageMasks.size() > maskWriteIdx) {
        m_imageMasks.pop_back();
    }
}

void TestDriverCanvas::RecordTextDp(keel::StringRef text, Rect frameBounds, keel::f32 fontSize, Color color, FontStyle style) {
    if (text.empty() || frameBounds.w <= 0.0f || frameBounds.h <= 0.0f) {
        return;
    }
    const Rect clip = CurrentClipDp();
    if (!clip.Contains(frameBounds.Center())) {
        return;
    }
    m_texts.push_back(FoundText{
        .text = keel::String::from(text),
        .bounds = frameBounds,
        .fontSize = fontSize * m_xfScale,
        .color = color,
        .fontStyle = style
    });
}

void TestDriverCanvas::DrawText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) {
    NullCanvas::DrawText(text, pos, fontSize, color);
    const Vec2 sz = MeasureText(text, fontSize);
    RecordTextDp(text, ToFrameDp(Rect(pos.x, pos.y, keel::max(1.0f, sz.x), keel::max(1.0f, sz.y))), fontSize, color, GetDefaultFontStyle());
}

void TestDriverCanvas::DrawTextStyled(
    keel::StringRef text,
    Vec2 pos,
    keel::f32 fontSize,
    Color color,
    FontStyle style,
    keel::f32 angleDeg
) {
    NullCanvas::DrawTextStyled(text, pos, fontSize, color, style, angleDeg);
    const Vec2 sz = MeasureTextStyled(text, fontSize, style);
    RecordTextDp(text, ToFrameDp(Rect(pos.x, pos.y, keel::max(1.0f, sz.x), keel::max(1.0f, sz.y))), fontSize, color, style);
}

void TestDriverCanvas::DrawTextBox(
    keel::StringRef text,
    Rect bounds,
    keel::f32 fontSize,
    Color color,
    keel::f32 alignX,
    keel::f32 alignY
) {
    NullCanvas::DrawTextBox(text, bounds, fontSize, color, alignX, alignY);
    RecordTextDp(text, ToFrameDp(bounds), fontSize, color, GetDefaultFontStyle());
}

void TestDriverCanvas::DrawTextBoxStyled(
    keel::StringRef text,
    Rect bounds,
    keel::f32 fontSize,
    Color color,
    FontStyle style,
    keel::f32 alignX,
    keel::f32 alignY
) {
    NullCanvas::DrawTextBoxStyled(text, bounds, fontSize, color, style, alignX, alignY);
    RecordTextDp(text, ToFrameDp(bounds), fontSize, color, style);
}

bool TestDriverCanvas::DrawImageMask(
    keel::StringRef source,
    Rect destRect,
    Color tint,
    keel::f32 cornerRadius
) {
    if (!NullCanvas::DrawImageMask(source, destRect, tint, cornerRadius)) {
        return false;
    }
    const Rect frameBounds = ToFrameDp(destRect);
    if (CurrentClipDp().Contains(frameBounds.Center())) {
        m_imageMasks.push_back(FoundImageMask{
            .source = keel::String::from(source),
            .bounds = frameBounds,
            .tint = tint
        });
    }
    return true;
}

// ============================================================================
// TestDriver
// ============================================================================

TestDriver::TestDriver(Vec2 viewportDp, keel::f32 displayScale, keel::f32 rootZoom)
    : m_viewportDp(viewportDp)
    , m_displayScale(displayScale > 0.0f ? displayScale : 1.0f)
    , m_rootZoom(rootZoom > 0.0f ? rootZoom : 1.0f) {
    m_ui.SetCurrentTime(0.0);
}

void TestDriver::SetViewport(Vec2 viewportDp, keel::f32 displayScale, keel::f32 rootZoom) noexcept {
    m_viewportDp = viewportDp;
    m_displayScale = (displayScale > 0.0f) ? displayScale : 1.0f;
    m_rootZoom = (rootZoom > 0.0f) ? rootZoom : 1.0f;
    m_ui.InvalidateAll();
}

void TestDriver::Mount(keel::Function<void(Context&)> buildFn, keel::u32 settleFrames) {
    m_buildFn = keel::move(buildFn);
    m_canvas.ResetRenderedTexts();
    m_ui.InvalidateAll();
    Settle(settleFrames);
}

void TestDriver::StepFrame() {
    if (!m_buildFn) {
        return;
    }
    const keel::f32 pxFactor = m_displayScale * m_rootZoom;
    m_ui.BeginFrame({m_viewportDp.x * pxFactor, m_viewportDp.y * pxFactor}, m_displayScale, m_rootZoom);
    m_buildFn(m_ui);
    m_ui.EndFrame(m_canvas);
}

void TestDriver::Settle(keel::u32 frames) {
    for (keel::u32 i = 0; i < frames; ++i) {
        StepFrame();
    }
}

bool TestDriver::Exists(keel::StringRef text) const noexcept {
    return FindByText(text, 0u).has_value();
}

bool TestDriver::ContainsText(keel::StringRef substring) const noexcept {
    return FindContainingText(substring, 0u).has_value();
}

keel::usize TestDriver::CountText(keel::StringRef text) const noexcept {
    keel::usize count = 0;
    for (const FoundText& entry : m_canvas.GetRenderedTexts()) {
        if (entry.Text() == text) {
            ++count;
        }
    }
    return count;
}

keel::Optional<Rect> TestDriver::FindByText(keel::StringRef text, keel::usize occurrence) const noexcept {
    keel::usize seen = 0;
    for (const FoundText& entry : m_canvas.GetRenderedTexts()) {
        if (entry.Text() == text) {
            if (seen == occurrence) {
                return entry.bounds;
            }
            ++seen;
        }
    }
    return keel::kNullOpt;
}

keel::Optional<Rect> TestDriver::FindContainingText(keel::StringRef substring, keel::usize occurrence) const noexcept {
    if (substring.empty()) {
        return keel::kNullOpt;
    }
    keel::usize seen = 0;
    for (const FoundText& entry : m_canvas.GetRenderedTexts()) {
        if (entry.Text().find(substring) != keel::StringRef::npos) {
            if (seen == occurrence) {
                return entry.bounds;
            }
            ++seen;
        }
    }
    return keel::kNullOpt;
}

Rect TestDriver::GetBounds(keel::StringRef text, keel::usize occurrence) const noexcept {
    if (const auto found = FindByText(text, occurrence)) {
        return *found;
    }
    return {};
}

Rect TestDriver::GetBounds(Id id) const noexcept {
    return m_ui.GetPrevFrameBounds(id);
}

void TestDriver::MoveTo(Vec2 posDp) {
    m_ui.OnMouseMove(ToPhysicalPx(posDp));
    if (m_buildFn) {
        StepFrame();
    }
}

bool TestDriver::MoveTo(keel::StringRef text, keel::usize occurrence) {
    const auto found = FindByText(text, occurrence);
    if (!found.has_value()) {
        return false;
    }
    MoveTo(found->Center());
    return true;
}

void TestDriver::Click(Vec2 posDp, MouseButton button) {
    m_ui.AdvanceTime(0.5); // Avoid accidental double-click coalescing across separate Click() calls
    m_ui.OnMouseMove(ToPhysicalPx(posDp));
    m_ui.OnMouseDown(button);
    if (m_buildFn) {
        StepFrame();
    }
    m_ui.OnMouseUp(button);
    if (m_buildFn) {
        Settle(2);
    }
}

bool TestDriver::Click(keel::StringRef text, keel::usize occurrence) {
    const auto found = FindByText(text, occurrence);
    if (!found.has_value()) {
        return false;
    }
    Click(found->Center(), MouseButton::Left);
    return true;
}

bool TestDriver::RightClick(keel::StringRef text, keel::usize occurrence) {
    const auto found = FindByText(text, occurrence);
    if (!found.has_value()) {
        return false;
    }
    Click(found->Center(), MouseButton::Right);
    return true;
}

void TestDriver::DoubleClick(Vec2 posDp) {
    m_ui.AdvanceTime(0.5);
    const Vec2 px = ToPhysicalPx(posDp);
    m_ui.OnMouseMove(px);
    m_ui.OnMouseDown(MouseButton::Left);
    if (m_buildFn) StepFrame();
    m_ui.OnMouseUp(MouseButton::Left);
    if (m_buildFn) StepFrame();

    m_ui.AdvanceTime(0.08); // Within double-click threshold (< 0.30s)
    m_ui.OnMouseDown(MouseButton::Left);
    if (m_buildFn) StepFrame();
    m_ui.OnMouseUp(MouseButton::Left);
    if (m_buildFn) Settle(2);
}

bool TestDriver::DoubleClick(keel::StringRef text, keel::usize occurrence) {
    const auto found = FindByText(text, occurrence);
    if (!found.has_value()) {
        return false;
    }
    DoubleClick(found->Center());
    return true;
}

void TestDriver::Drag(Vec2 fromDp, Vec2 toDp, keel::u32 steps, MouseButton button) {
    m_ui.AdvanceTime(0.5);
    m_ui.OnMouseMove(ToPhysicalPx(fromDp));
    if (m_buildFn) StepFrame();
    m_ui.OnMouseDown(button);
    if (m_buildFn) StepFrame();

    const keel::u32 totalSteps = (steps > 0u) ? steps : 1u;
    for (keel::u32 s = 1; s <= totalSteps; ++s) {
        const keel::f32 t = keel::as<keel::f32>(s) / keel::as<keel::f32>(totalSteps);
        const Vec2 cur{
            keel::lerp(fromDp.x, toDp.x, t),
            keel::lerp(fromDp.y, toDp.y, t)
        };
        m_ui.OnMouseMove(ToPhysicalPx(cur));
        if (m_buildFn) StepFrame();
    }

    m_ui.OnMouseUp(button);
    if (m_buildFn) Settle(2);
}

bool TestDriver::Drag(keel::StringRef fromText, keel::StringRef toText, keel::u32 steps) {
    const auto src = FindByText(fromText, 0u);
    const auto dst = FindByText(toText, 0u);
    if (!src.has_value() || !dst.has_value()) {
        return false;
    }
    Drag(src->Center(), dst->Center(), steps, MouseButton::Left);
    return true;
}

void TestDriver::TypeText(keel::StringRef utf8Text) {
    m_ui.OnTextInput(utf8Text);
    if (m_buildFn) {
        Settle(2);
    }
}

void TestDriver::PressKey(Key key, KeyModifiers mods) {
    m_ui.SetKeyModifiers(mods);
    m_ui.OnKeyDown(key, mods);
    if (m_buildFn) {
        StepFrame();
    }
    m_ui.OnKeyUp(key, mods);
    m_ui.SetKeyModifiers({});
    if (m_buildFn) {
        StepFrame();
    }
}

void TestDriver::PressChord(KeyChord chord) {
    if (!chord.IsValid()) {
        return;
    }
    PressKey(chord.key, chord.mods);
}

void TestDriver::ScrollWheel(Vec2 posDp, keel::f32 dx, keel::f32 dy) {
    m_ui.OnMouseMove(ToPhysicalPx(posDp));
    m_ui.OnMouseWheel(dx, dy);
    if (m_buildFn) {
        Settle(2);
    }
}

bool TestDriver::ScrollWheel(keel::StringRef text, keel::f32 dx, keel::f32 dy, keel::usize occurrence) {
    const auto found = FindByText(text, occurrence);
    if (!found.has_value()) {
        return false;
    }
    ScrollWheel(found->Center(), dx, dy);
    return true;
}

void TestDriver::AdvanceTime(keel::f64 deltaSeconds) {
    m_ui.AdvanceTime(deltaSeconds);
    if (m_buildFn) {
        StepFrame();
    }
}

} // namespace guikit
