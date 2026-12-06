#pragma once

#include "guikit/core/geometry.hpp"
#include "keel/core.h"

namespace guikit {

/// Standard system mouse cursor shapes requested by interactive widgets and resize handles.
enum class CursorType : keel::u8 {
    Default = 0,
    Pointer,
    Text,
    Crosshair,
    Move,
    Grab,
    Grabbing,
    ResizeEW,
    ResizeNS,
    ResizeNWSE,
    ResizeNESW,
    ResizeRow,
    ResizeCol,
    Wait,
    Progress,
    NotAllowed,
    ZoomIn,
    ZoomOut,
    Hidden,
    Count
};

inline constexpr keel::usize kCursorTypeCount = keel::as<keel::usize>(CursorType::Count);

/// Logical mouse buttons supported by `Context` and `IPlatformWindow`.
enum class MouseButton : keel::u8 {
    Left = 0,
    Middle = 1,
    Right = 2,
    Back = 3,
    Forward = 4,
    Count = 5
};

inline constexpr keel::usize kMouseButtonCount = keel::as<keel::usize>(MouseButton::Count);

/// Last active interaction modality driving `:focus-visible` indicator behavior.
enum class InputModality : keel::u8 {
    Pointer = 0,  ///< Mouse / touch interaction (suppresses focus rings on non-text controls)
    Keyboard      ///< Keyboard navigation (Tab / Arrows / Space / Enter — shows focus rings)
};

/// Cause of a focus transition (following W3C `:focus-visible`, WinUI 3, and React Aria semantics).
enum class FocusReason : keel::u8 {
    Auto = 0,     ///< Inherits the current `InputModality` (`Pointer` vs `Keyboard`)
    Pointer,      ///< Focused via mouse / touch click (logical focus only; no ring on non-text controls)
    Keyboard,     ///< Focused via keyboard navigation (shows focus ring)
    Programmatic  ///< Focused imperatively by application code (inherits current modality)
};

/// Visual blinking mode for input caret / cursor.
enum class CursorBlinkMode : keel::u8 {
    Blinking,  ///< Standard alternating visibility (~1 Hz)
    Solid,     ///< Always visible while focused (reduced motion / industrial UI)
    Hidden     ///< Never rendered
};

/// Timing and geometry configuration for text input cursor.
struct CursorConfig {
    CursorBlinkMode mode{CursorBlinkMode::Blinking};
    keel::f32 blinkPeriod{1.06f};   ///< Full cycle duration in seconds (530ms on, 530ms off)
    keel::f32 width{1.5f};          ///< Caret line width in pixels

    template <typename H>
    friend constexpr void keel_hash(H& h, const CursorConfig& c) noexcept {
        h.add(c.mode, c.blinkPeriod, c.width);
    }
};

/// Active 2-finger pinch-to-zoom and pan gesture reported in the caller's coordinate space.
struct PinchGesture {
    bool active{false};          ///< True while 2 or more touch pointers are active
    Vec2 center{0.0f, 0.0f};     ///< Midpoint between the two primary touch pointers (in current space)
    Vec2 panDelta{0.0f, 0.0f};   ///< Frame-to-frame midpoint translation delta (in current space)
    keel::f32 scaleFactor{1.0f}; ///< Frame-to-frame distance ratio (`currDist / prevDist`; `1.0f` = no zoom delta)
};

} // namespace guikit
