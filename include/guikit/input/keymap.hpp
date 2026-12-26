#pragma once

#include "keel/core.h"
#include "keel/error.h"
#include "keel/json/error.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/result.h"
#include "keel/static_array.h"
#include "keel/string.h"
#include "keel/utf8.h"

namespace guikit {

/// Logical key codes for keyboard navigation, shortcuts, and text editing.
enum class Key : keel::u16 {
    None = 0,

    // Editing & Control
    Insert,
    Backspace,
    Delete,
    Enter,
    Escape,
    Tab,
    Space,
    CapsLock,
    PrintScreen,
    Pause,

    // Navigation
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,

    // Letters A..Z (physical key position for layout-independent shortcuts)
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,

    // Top-row Digits 0..9
    Digit0, Digit1, Digit2, Digit3, Digit4,
    Digit5, Digit6, Digit7, Digit8, Digit9,

    // Keypad / Numpad
    Numpad0, Numpad1, Numpad2, Numpad3, Numpad4,
    Numpad5, Numpad6, Numpad7, Numpad8, Numpad9,
    NumpadAdd,
    NumpadSubtract,
    NumpadMultiply,
    NumpadDivide,
    NumpadDecimal,
    NumpadEnter,

    // Punctuation & Symbols
    Minus,
    Equal,
    LeftBracket,
    RightBracket,
    Backslash,
    Semicolon,
    Apostrophe,
    Grave,
    Comma,
    Period,
    Slash,

    // Function Keys F1..F12
    F1, F2, F3, F4, F5, F6,
    F7, F8, F9, F10, F11, F12,

    Count
};

inline constexpr keel::usize kKeyCount = keel::as<keel::usize>(Key::Count);

/// Keyboard modifier flags (`super` maps to `Cmd` on macOS and `Win` / `Super` on Windows & Linux;
/// on WebAssembly, browser `metaKey` is folded into `ctrl` so `KeyChord::Primary` works across all host OSes).
struct KeyModifiers {
    bool ctrl{false};
    bool shift{false};
    bool alt{false};
    bool super{false}; ///< Command (macOS) / Win / Super (Windows & Linux); folded into `ctrl` under WebAssembly

    [[nodiscard]] constexpr bool Any() const noexcept {
        return ctrl || shift || alt || super;
    }

    /// True when the platform primary command modifier is held (`Cmd` on macOS, `Ctrl` on Windows/Linux/Web).
    [[nodiscard]] constexpr bool IsPrimary() const noexcept {
#if defined(__APPLE__)
        return super;
#else
        return ctrl;
#endif
    }

    [[nodiscard]] constexpr bool operator==(const KeyModifiers& other) const noexcept {
        return ctrl == other.ctrl && shift == other.shift && alt == other.alt && super == other.super;
    }
    [[nodiscard]] constexpr bool operator!=(const KeyModifiers& other) const noexcept {
        return !(*this == other);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, KeyModifiers m) noexcept {
        h.add(m.ctrl, m.shift, m.alt, m.super);
    }
};

/// Semantic keyboard actions decoupled from physical key codes.
/// Widgets react to KeyAction rather than hardcoded Key + KeyModifiers combinations.
enum class KeyAction : keel::u8 {
    None = 0,

    // Document & Shell Commands
    New,                ///< Create new document/item (default: Primary+N)
    Open,               ///< Open document/file (default: Primary+O)
    Save,               ///< Save current document (default: Primary+S)
    SaveAs,             ///< Save current document under new path (default: Primary+Shift+S)
    CloseTab,           ///< Close active tab/document (default: Primary+W)
    Rename,             ///< Rename selected item/node (default: F2)
    QuickOpen,          ///< Open quick file/item switcher (default: Primary+P)
    CommandPalette,     ///< Open command palette (default: Primary+K or Primary+Shift+P)
    ToggleDebugBounds,      ///< Toggle developer layout bounds overlay (default: Primary+Shift+B)
    ToggleInspector,        ///< Toggle interactive element inspector (default: Primary+I or Primary+Shift+C)
    ToggleTelemetryHud,     ///< Toggle live performance & hardware diagnostics HUD (default: F12 or Primary+Shift+M)
    ToggleRendererBackend,  ///< Toggle active renderer backend between GPU and CPU (default: F11 or Primary+Shift+R)
    TogglePrimarySidebar,   ///< Toggle primary/left sidebar panel (default: Primary+B)
    ToggleBottomPanel,      ///< Toggle bottom dock/console panel (default: Primary+J)
    ToggleSecondarySidebar, ///< Toggle secondary/right sidebar panel (default: Primary+Alt+B)

    // Clipboard & Selection
    Copy,               ///< Copy selection to clipboard (default: Primary+C)
    Cut,                ///< Cut selection to clipboard (default: Primary+X)
    Paste,              ///< Paste from clipboard (default: Primary+V)
    SelectAll,          ///< Select all content (default: Primary+A)

    // Undo / Redo History
    Undo,               ///< Undo last edit (default: Primary+Z)
    Redo,               ///< Redo last undone edit (default: Primary+Y or Primary+Shift+Z)

    // Cursor Movement
    MoveLeft,           ///< Move cursor left by 1 character (default: Left)
    MoveRight,          ///< Move cursor right by 1 character (default: Right)
    MoveUp,             ///< Move cursor up by 1 line (default: Up)
    MoveDown,           ///< Move cursor down by 1 line (default: Down)
    MoveWordLeft,       ///< Move cursor to previous word boundary (default: Primary+Left)
    MoveWordRight,      ///< Move cursor to next word boundary (default: Primary+Right)
    MoveLineStart,      ///< Move cursor to start of line (default: Home)
    MoveLineEnd,        ///< Move cursor to end of line (default: End)
    MoveDocStart,      ///< Move cursor to start of document (default: Primary+Home)
    MoveDocEnd,        ///< Move cursor to end of document (default: Primary+End)
    MovePageUp,         ///< Move cursor / viewport up by 1 page (default: PageUp)
    MovePageDown,       ///< Move cursor / viewport down by 1 page (default: PageDown)

    // Cursor Selection Extension (Shift + Movement)
    SelectLeft,         ///< Extend selection left by 1 character (default: Shift+Left)
    SelectRight,        ///< Extend selection right by 1 character (default: Shift+Right)
    SelectUp,           ///< Extend selection up by 1 line (default: Shift+Up)
    SelectDown,         ///< Extend selection down by 1 line (default: Shift+Down)
    SelectWordLeft,     ///< Extend selection to previous word boundary (default: Primary+Shift+Left)
    SelectWordRight,    ///< Extend selection to next word boundary (default: Primary+Shift+Right)
    SelectLineStart,    ///< Extend selection to start of line (default: Shift+Home)
    SelectLineEnd,      ///< Extend selection to end of line (default: Shift+End)
    SelectDocStart,     ///< Extend selection to start of document (default: Primary+Shift+Home)
    SelectDocEnd,       ///< Extend selection to end of document (default: Primary+Shift+End)
    SelectPageUp,       ///< Extend selection up by 1 page (default: Shift+PageUp)
    SelectPageDown,     ///< Extend selection down by 1 page (default: Shift+PageDown)

    // Deletion & Editing Primitives
    DeletePrevChar,     ///< Delete character before cursor (default: Backspace)
    DeleteNextChar,     ///< Delete character after cursor (default: Delete)
    DeletePrevWord,     ///< Delete word before cursor (default: Primary+Backspace)
    DeleteNextWord,     ///< Delete word after cursor (default: Primary+Delete)
    Confirm,            ///< Confirm / Submit / Newline (default: Enter / NumpadEnter)
    Cancel,             ///< Cancel / Close overlay / Clear selection (default: Escape)
    Indent,             ///< Indent line/selection or focus next (default: Tab)
    Unindent,           ///< Unindent line/selection or focus prev (default: Shift+Tab)

    // Code Editor Line Operations
    DuplicateLine,      ///< Duplicate current line or select next occurrence (default: Primary+D)
    DeleteLine,         ///< Delete entire current line (default: Primary+Shift+K)
    ToggleComment,      ///< Toggle line comment on selection (default: Primary+/)
    MoveLineUp,         ///< Swap current line with line above (default: Alt+Up)
    MoveLineDown,       ///< Swap current line with line below (default: Alt+Down)
    TriggerSuggest,     ///< Trigger code completion / suggest popup (default: Ctrl+Space)

    // Search & Navigation
    Find,               ///< Open Find bar (default: Primary+F)
    Replace,            ///< Open Find & Replace bar (default: Primary+H)
    FindNext,           ///< Jump to next search match (default: F3)
    FindPrev,           ///< Jump to previous search match (default: Shift+F3)
    GoToLine,           ///< Open Go to Line dialog (default: Primary+G)
    GoToDefinition,     ///< Jump to symbol definition under caret (default: F12)
    NavigateBack,       ///< Navigate back in location history (default: Alt+Left)
    NavigateForward,    ///< Navigate forward in location history (default: Alt+Right)

    // Viewport & Typography Zoom
    ZoomIn,             ///< Increase zoom level (default: Primary+Equal / Primary+NumpadAdd)
    ZoomOut,            ///< Decrease zoom level (default: Primary+Minus / Primary+NumpadSubtract)
    ZoomReset,          ///< Reset zoom level to 100% (default: Primary+Digit0 / Primary+Numpad0)

    // Debugger Controls
    DebugContinue,      ///< Continue execution (default: F5)
    DebugStop,          ///< Stop debugging session (default: Shift+F5)
    DebugStepOver,      ///< Step over current line (default: F10)
    DebugStepInto,      ///< Step into function call (default: F11)
    DebugStepOut,       ///< Step out of current function (default: Shift+F11)
    ToggleBreakpoint,   ///< Toggle breakpoint on current line (default: F9)

    Count
};

namespace detail {

[[nodiscard]] constexpr char AsciiLower(char c) noexcept {
    return keel::to_ascii_lower(c);
}

[[nodiscard]] constexpr bool AsciiEqIgnoreCase(keel::StringRef a, keel::StringRef b) noexcept {
    return keel::ascii_equals_ignore_case(a, b);
}

} // namespace detail

/// Returns the compact UI display label for a `Key` (e.g. `"S"`, `"Esc"`, `"Del"`, `"="`, `"F5"`).
[[nodiscard]] constexpr keel::StringRef KeyName(Key key) noexcept {
    switch (key) {
        case Key::None:           return "";
        case Key::Insert:         return "Ins";
        case Key::Backspace:      return "Backspace";
        case Key::Delete:         return "Del";
        case Key::Enter:          return "Enter";
        case Key::Escape:         return "Esc";
        case Key::Tab:            return "Tab";
        case Key::Space:          return "Space";
        case Key::CapsLock:       return "CapsLock";
        case Key::PrintScreen:    return "PrtSc";
        case Key::Pause:          return "Pause";
        case Key::Left:           return "Left";
        case Key::Right:          return "Right";
        case Key::Up:             return "Up";
        case Key::Down:           return "Down";
        case Key::Home:           return "Home";
        case Key::End:            return "End";
        case Key::PageUp:         return "PgUp";
        case Key::PageDown:       return "PgDn";
        case Key::A:              return "A";
        case Key::B:              return "B";
        case Key::C:              return "C";
        case Key::D:              return "D";
        case Key::E:              return "E";
        case Key::F:              return "F";
        case Key::G:              return "G";
        case Key::H:              return "H";
        case Key::I:              return "I";
        case Key::J:              return "J";
        case Key::K:              return "K";
        case Key::L:              return "L";
        case Key::M:              return "M";
        case Key::N:              return "N";
        case Key::O:              return "O";
        case Key::P:              return "P";
        case Key::Q:              return "Q";
        case Key::R:              return "R";
        case Key::S:              return "S";
        case Key::T:              return "T";
        case Key::U:              return "U";
        case Key::V:              return "V";
        case Key::W:              return "W";
        case Key::X:              return "X";
        case Key::Y:              return "Y";
        case Key::Z:              return "Z";
        case Key::Digit0:         return "0";
        case Key::Digit1:         return "1";
        case Key::Digit2:         return "2";
        case Key::Digit3:         return "3";
        case Key::Digit4:         return "4";
        case Key::Digit5:         return "5";
        case Key::Digit6:         return "6";
        case Key::Digit7:         return "7";
        case Key::Digit8:         return "8";
        case Key::Digit9:         return "9";
        case Key::Numpad0:        return "Num0";
        case Key::Numpad1:        return "Num1";
        case Key::Numpad2:        return "Num2";
        case Key::Numpad3:        return "Num3";
        case Key::Numpad4:        return "Num4";
        case Key::Numpad5:        return "Num5";
        case Key::Numpad6:        return "Num6";
        case Key::Numpad7:        return "Num7";
        case Key::Numpad8:        return "Num8";
        case Key::Numpad9:        return "Num9";
        case Key::NumpadAdd:      return "Num+";
        case Key::NumpadSubtract: return "Num-";
        case Key::NumpadMultiply: return "Num*";
        case Key::NumpadDivide:   return "Num/";
        case Key::NumpadDecimal:  return "Num.";
        case Key::NumpadEnter:    return "NumEnter";
        case Key::Minus:          return "-";
        case Key::Equal:          return "=";
        case Key::LeftBracket:    return "[";
        case Key::RightBracket:   return "]";
        case Key::Backslash:      return "\\";
        case Key::Semicolon:      return ";";
        case Key::Apostrophe:     return "'";
        case Key::Grave:          return "`";
        case Key::Comma:          return ",";
        case Key::Period:         return ".";
        case Key::Slash:          return "/";
        case Key::F1:             return "F1";
        case Key::F2:             return "F2";
        case Key::F3:             return "F3";
        case Key::F4:             return "F4";
        case Key::F5:             return "F5";
        case Key::F6:             return "F6";
        case Key::F7:             return "F7";
        case Key::F8:             return "F8";
        case Key::F9:             return "F9";
        case Key::F10:            return "F10";
        case Key::F11:            return "F11";
        case Key::F12:            return "F12";
        case Key::Count:          break;
    }
    return "";
}

/// Parses a `Key` from its UI or canonical name (case-insensitive, supporting aliases like `"Escape"`, `"Delete"`, `"PageUp"`, `"Equal"`).
[[nodiscard]] constexpr Key ParseKey(keel::StringRef token) noexcept {
    token = token.trim_left();
    while (!token.empty() && (token.back() == ' ' || token.back() == '\t' || token.back() == '\r' || token.back() == '\n')) {
        token.remove_suffix(1);
    }
    if (token.empty()) return Key::None;

    if (token.size() == 1) {
        const char c = token[0];
        if (c >= 'a' && c <= 'z') {
            return keel::from_underlying<Key>(keel::as<keel::u16>(Key::A) + keel::as<keel::u16>(c - 'a'));
        }
        if (c >= 'A' && c <= 'Z') {
            return keel::from_underlying<Key>(keel::as<keel::u16>(Key::A) + keel::as<keel::u16>(c - 'A'));
        }
        if (c >= '0' && c <= '9') {
            return keel::from_underlying<Key>(keel::as<keel::u16>(Key::Digit0) + keel::as<keel::u16>(c - '0'));
        }
        switch (c) {
            case '-':  return Key::Minus;
            case '=':
            case '+':  return Key::Equal;
            case '[':  return Key::LeftBracket;
            case ']':  return Key::RightBracket;
            case '\\': return Key::Backslash;
            case ';':  return Key::Semicolon;
            case '\'': return Key::Apostrophe;
            case '`':  return Key::Grave;
            case ',':  return Key::Comma;
            case '.':  return Key::Period;
            case '/':  return Key::Slash;
            default:   break;
        }
    }

    for (keel::usize i = 1; i < kKeyCount; ++i) {
        const Key k = keel::from_underlying<Key>(keel::as<keel::u16>(i));
        if (detail::AsciiEqIgnoreCase(token, KeyName(k))) {
            return k;
        }
    }

    // Friendly long-form aliases
    if (detail::AsciiEqIgnoreCase(token, "Insert"))         return Key::Insert;
    if (detail::AsciiEqIgnoreCase(token, "Delete"))         return Key::Delete;
    if (detail::AsciiEqIgnoreCase(token, "Return"))         return Key::Enter;
    if (detail::AsciiEqIgnoreCase(token, "Escape"))         return Key::Escape;
    if (detail::AsciiEqIgnoreCase(token, "PrintScreen"))    return Key::PrintScreen;
    if (detail::AsciiEqIgnoreCase(token, "PageUp"))         return Key::PageUp;
    if (detail::AsciiEqIgnoreCase(token, "PageDown"))       return Key::PageDown;
    if (detail::AsciiEqIgnoreCase(token, "Minus"))          return Key::Minus;
    if (detail::AsciiEqIgnoreCase(token, "Equal") ||
        detail::AsciiEqIgnoreCase(token, "Plus"))           return Key::Equal;
    if (detail::AsciiEqIgnoreCase(token, "LeftBracket"))    return Key::LeftBracket;
    if (detail::AsciiEqIgnoreCase(token, "RightBracket"))   return Key::RightBracket;
    if (detail::AsciiEqIgnoreCase(token, "Backslash"))      return Key::Backslash;
    if (detail::AsciiEqIgnoreCase(token, "Semicolon"))      return Key::Semicolon;
    if (detail::AsciiEqIgnoreCase(token, "Apostrophe"))     return Key::Apostrophe;
    if (detail::AsciiEqIgnoreCase(token, "Grave"))          return Key::Grave;
    if (detail::AsciiEqIgnoreCase(token, "Comma"))          return Key::Comma;
    if (detail::AsciiEqIgnoreCase(token, "Period"))         return Key::Period;
    if (detail::AsciiEqIgnoreCase(token, "Slash"))          return Key::Slash;
    if (detail::AsciiEqIgnoreCase(token, "NumpadAdd") ||
        detail::AsciiEqIgnoreCase(token, "NumPlus"))        return Key::NumpadAdd;
    if (detail::AsciiEqIgnoreCase(token, "NumpadSubtract") ||
        detail::AsciiEqIgnoreCase(token, "NumMinus"))       return Key::NumpadSubtract;
    if (detail::AsciiEqIgnoreCase(token, "NumpadMultiply") ||
        detail::AsciiEqIgnoreCase(token, "NumMul"))         return Key::NumpadMultiply;
    if (detail::AsciiEqIgnoreCase(token, "NumpadDivide") ||
        detail::AsciiEqIgnoreCase(token, "NumDiv"))         return Key::NumpadDivide;
    if (detail::AsciiEqIgnoreCase(token, "NumpadDecimal") ||
        detail::AsciiEqIgnoreCase(token, "NumDot") ||
        detail::AsciiEqIgnoreCase(token, "NumDec"))         return Key::NumpadDecimal;
    if (detail::AsciiEqIgnoreCase(token, "NumpadEnter"))    return Key::NumpadEnter;
    if (token.size() == 6 && detail::AsciiEqIgnoreCase(token.substr(0, 5), "Digit") &&
        token[5] >= '0' && token[5] <= '9') {
        return keel::from_underlying<Key>(keel::as<keel::u16>(Key::Digit0) + keel::as<keel::u16>(token[5] - '0'));
    }
    if (token.size() == 7 && detail::AsciiEqIgnoreCase(token.substr(0, 6), "Numpad") &&
        token[6] >= '0' && token[6] <= '9') {
        return keel::from_underlying<Key>(keel::as<keel::u16>(Key::Numpad0) + keel::as<keel::u16>(token[6] - '0'));
    }
    return Key::None;
}

/// Returns the stable identifier string for a `KeyAction` (used in JSON keymap files).
[[nodiscard]] constexpr keel::StringRef KeyActionName(KeyAction action) noexcept {
    switch (action) {
        case KeyAction::None:              return "None";
        case KeyAction::New:               return "New";
        case KeyAction::Open:              return "Open";
        case KeyAction::Save:              return "Save";
        case KeyAction::SaveAs:            return "SaveAs";
        case KeyAction::CloseTab:          return "CloseTab";
        case KeyAction::Rename:            return "Rename";
        case KeyAction::QuickOpen:         return "QuickOpen";
        case KeyAction::CommandPalette:    return "CommandPalette";
        case KeyAction::ToggleDebugBounds:      return "ToggleDebugBounds";
        case KeyAction::ToggleInspector:        return "ToggleInspector";
        case KeyAction::ToggleTelemetryHud:     return "ToggleTelemetryHud";
        case KeyAction::ToggleRendererBackend:  return "ToggleRendererBackend";
        case KeyAction::TogglePrimarySidebar:   return "TogglePrimarySidebar";
        case KeyAction::ToggleBottomPanel:      return "ToggleBottomPanel";
        case KeyAction::ToggleSecondarySidebar: return "ToggleSecondarySidebar";
        case KeyAction::Copy:              return "Copy";
        case KeyAction::Cut:               return "Cut";
        case KeyAction::Paste:             return "Paste";
        case KeyAction::SelectAll:         return "SelectAll";
        case KeyAction::Undo:              return "Undo";
        case KeyAction::Redo:              return "Redo";
        case KeyAction::MoveLeft:          return "MoveLeft";
        case KeyAction::MoveRight:         return "MoveRight";
        case KeyAction::MoveUp:            return "MoveUp";
        case KeyAction::MoveDown:          return "MoveDown";
        case KeyAction::MoveWordLeft:      return "MoveWordLeft";
        case KeyAction::MoveWordRight:     return "MoveWordRight";
        case KeyAction::MoveLineStart:     return "MoveLineStart";
        case KeyAction::MoveLineEnd:       return "MoveLineEnd";
        case KeyAction::MoveDocStart:      return "MoveDocStart";
        case KeyAction::MoveDocEnd:        return "MoveDocEnd";
        case KeyAction::MovePageUp:        return "MovePageUp";
        case KeyAction::MovePageDown:      return "MovePageDown";
        case KeyAction::SelectLeft:        return "SelectLeft";
        case KeyAction::SelectRight:       return "SelectRight";
        case KeyAction::SelectUp:          return "SelectUp";
        case KeyAction::SelectDown:        return "SelectDown";
        case KeyAction::SelectWordLeft:    return "SelectWordLeft";
        case KeyAction::SelectWordRight:   return "SelectWordRight";
        case KeyAction::SelectLineStart:   return "SelectLineStart";
        case KeyAction::SelectLineEnd:     return "SelectLineEnd";
        case KeyAction::SelectDocStart:    return "SelectDocStart";
        case KeyAction::SelectDocEnd:      return "SelectDocEnd";
        case KeyAction::SelectPageUp:      return "SelectPageUp";
        case KeyAction::SelectPageDown:    return "SelectPageDown";
        case KeyAction::DeletePrevChar:    return "DeletePrevChar";
        case KeyAction::DeleteNextChar:    return "DeleteNextChar";
        case KeyAction::DeletePrevWord:    return "DeletePrevWord";
        case KeyAction::DeleteNextWord:    return "DeleteNextWord";
        case KeyAction::Confirm:           return "Confirm";
        case KeyAction::Cancel:            return "Cancel";
        case KeyAction::Indent:            return "Indent";
        case KeyAction::Unindent:          return "Unindent";
        case KeyAction::DuplicateLine:     return "DuplicateLine";
        case KeyAction::DeleteLine:        return "DeleteLine";
        case KeyAction::ToggleComment:     return "ToggleComment";
        case KeyAction::MoveLineUp:        return "MoveLineUp";
        case KeyAction::MoveLineDown:      return "MoveLineDown";
        case KeyAction::TriggerSuggest:    return "TriggerSuggest";
        case KeyAction::Find:              return "Find";
        case KeyAction::Replace:           return "Replace";
        case KeyAction::FindNext:          return "FindNext";
        case KeyAction::FindPrev:          return "FindPrev";
        case KeyAction::GoToLine:          return "GoToLine";
        case KeyAction::GoToDefinition:    return "GoToDefinition";
        case KeyAction::NavigateBack:      return "NavigateBack";
        case KeyAction::NavigateForward:   return "NavigateForward";
        case KeyAction::ZoomIn:            return "ZoomIn";
        case KeyAction::ZoomOut:           return "ZoomOut";
        case KeyAction::ZoomReset:         return "ZoomReset";
        case KeyAction::DebugContinue:     return "DebugContinue";
        case KeyAction::DebugStop:         return "DebugStop";
        case KeyAction::DebugStepOver:     return "DebugStepOver";
        case KeyAction::DebugStepInto:     return "DebugStepInto";
        case KeyAction::DebugStepOut:      return "DebugStepOut";
        case KeyAction::ToggleBreakpoint:  return "ToggleBreakpoint";
        case KeyAction::Count:             break;
    }
    return "None";
}

/// Returns a human-readable UI title for a `KeyAction` (e.g. `"Command Palette"`, `"Save As"`).
[[nodiscard]] constexpr keel::StringRef KeyActionLabel(KeyAction action) noexcept {
    switch (action) {
        case KeyAction::None:              return "None";
        case KeyAction::New:               return "New";
        case KeyAction::Open:              return "Open";
        case KeyAction::Save:              return "Save";
        case KeyAction::SaveAs:            return "Save As";
        case KeyAction::CloseTab:          return "Close Tab";
        case KeyAction::Rename:            return "Rename";
        case KeyAction::QuickOpen:         return "Quick Open";
        case KeyAction::CommandPalette:    return "Command Palette";
        case KeyAction::ToggleDebugBounds:      return "Toggle Layout Bounds";
        case KeyAction::ToggleInspector:        return "Toggle Widget Inspector";
        case KeyAction::ToggleTelemetryHud:     return "Toggle Telemetry HUD";
        case KeyAction::ToggleRendererBackend:  return "Toggle GPU/CPU Renderer";
        case KeyAction::TogglePrimarySidebar:   return "Toggle Primary Sidebar";
        case KeyAction::ToggleBottomPanel:      return "Toggle Bottom Panel";
        case KeyAction::ToggleSecondarySidebar: return "Toggle Secondary Sidebar";
        case KeyAction::Copy:              return "Copy";
        case KeyAction::Cut:               return "Cut";
        case KeyAction::Paste:             return "Paste";
        case KeyAction::SelectAll:         return "Select All";
        case KeyAction::Undo:              return "Undo";
        case KeyAction::Redo:              return "Redo";
        case KeyAction::MoveLeft:          return "Move Left";
        case KeyAction::MoveRight:         return "Move Right";
        case KeyAction::MoveUp:            return "Move Up";
        case KeyAction::MoveDown:          return "Move Down";
        case KeyAction::MoveWordLeft:      return "Move Word Left";
        case KeyAction::MoveWordRight:     return "Move Word Right";
        case KeyAction::MoveLineStart:     return "Move to Line Start";
        case KeyAction::MoveLineEnd:       return "Move to Line End";
        case KeyAction::MoveDocStart:      return "Move to Document Start";
        case KeyAction::MoveDocEnd:        return "Move to Document End";
        case KeyAction::MovePageUp:        return "Page Up";
        case KeyAction::MovePageDown:      return "Page Down";
        case KeyAction::SelectLeft:        return "Select Left";
        case KeyAction::SelectRight:       return "Select Right";
        case KeyAction::SelectUp:          return "Select Up";
        case KeyAction::SelectDown:        return "Select Down";
        case KeyAction::SelectWordLeft:    return "Select Word Left";
        case KeyAction::SelectWordRight:   return "Select Word Right";
        case KeyAction::SelectLineStart:   return "Select to Line Start";
        case KeyAction::SelectLineEnd:     return "Select to Line End";
        case KeyAction::SelectDocStart:    return "Select to Document Start";
        case KeyAction::SelectDocEnd:      return "Select to Document End";
        case KeyAction::SelectPageUp:      return "Select Page Up";
        case KeyAction::SelectPageDown:    return "Select Page Down";
        case KeyAction::DeletePrevChar:    return "Delete Previous Char";
        case KeyAction::DeleteNextChar:    return "Delete Next Char";
        case KeyAction::DeletePrevWord:    return "Delete Previous Word";
        case KeyAction::DeleteNextWord:    return "Delete Next Word";
        case KeyAction::Confirm:           return "Confirm / Submit";
        case KeyAction::Cancel:            return "Cancel / Dismiss";
        case KeyAction::Indent:            return "Indent / Next Focus";
        case KeyAction::Unindent:          return "Unindent / Prev Focus";
        case KeyAction::DuplicateLine:     return "Duplicate Line / Node";
        case KeyAction::DeleteLine:        return "Delete Line";
        case KeyAction::ToggleComment:     return "Toggle Line Comment";
        case KeyAction::MoveLineUp:        return "Move Line Up";
        case KeyAction::MoveLineDown:      return "Move Line Down";
        case KeyAction::TriggerSuggest:    return "Trigger Autocomplete";
        case KeyAction::Find:              return "Find";
        case KeyAction::Replace:           return "Find & Replace";
        case KeyAction::FindNext:          return "Find Next";
        case KeyAction::FindPrev:          return "Find Previous";
        case KeyAction::GoToLine:          return "Go to Line";
        case KeyAction::GoToDefinition:    return "Go to Definition";
        case KeyAction::NavigateBack:      return "Navigate Back";
        case KeyAction::NavigateForward:   return "Navigate Forward";
        case KeyAction::ZoomIn:            return "Zoom In";
        case KeyAction::ZoomOut:           return "Zoom Out";
        case KeyAction::ZoomReset:         return "Reset Zoom";
        case KeyAction::DebugContinue:     return "Debug Continue";
        case KeyAction::DebugStop:         return "Debug Stop";
        case KeyAction::DebugStepOver:     return "Debug Step Over";
        case KeyAction::DebugStepInto:     return "Debug Step Into";
        case KeyAction::DebugStepOut:      return "Debug Step Out";
        case KeyAction::ToggleBreakpoint:  return "Toggle Breakpoint";
        case KeyAction::Count:             break;
    }
    return "None";
}

/// Returns the logical group name for a `KeyAction` (e.g. `"Shell"`, `"Clipboard"`, `"Editor"`, `"Debugger"`).
[[nodiscard]] constexpr keel::StringRef KeyActionCategory(KeyAction action) noexcept {
    switch (action) {
        case KeyAction::New:
        case KeyAction::Open:
        case KeyAction::Save:
        case KeyAction::SaveAs:
        case KeyAction::CloseTab:
        case KeyAction::Rename:
        case KeyAction::QuickOpen:
        case KeyAction::CommandPalette:
        case KeyAction::ToggleDebugBounds:
        case KeyAction::ToggleInspector:
        case KeyAction::ToggleTelemetryHud:
        case KeyAction::ToggleRendererBackend:
        case KeyAction::TogglePrimarySidebar:
        case KeyAction::ToggleBottomPanel:
        case KeyAction::ToggleSecondarySidebar:
            return "Shell";

        case KeyAction::Copy:
        case KeyAction::Cut:
        case KeyAction::Paste:
        case KeyAction::SelectAll:
            return "Clipboard";

        case KeyAction::Undo:
        case KeyAction::Redo:
            return "History";

        case KeyAction::MoveLeft:
        case KeyAction::MoveRight:
        case KeyAction::MoveUp:
        case KeyAction::MoveDown:
        case KeyAction::MoveWordLeft:
        case KeyAction::MoveWordRight:
        case KeyAction::MoveLineStart:
        case KeyAction::MoveLineEnd:
        case KeyAction::MoveDocStart:
        case KeyAction::MoveDocEnd:
        case KeyAction::MovePageUp:
        case KeyAction::MovePageDown:
        case KeyAction::GoToDefinition:
        case KeyAction::NavigateBack:
        case KeyAction::NavigateForward:
            return "Navigation";

        case KeyAction::SelectLeft:
        case KeyAction::SelectRight:
        case KeyAction::SelectUp:
        case KeyAction::SelectDown:
        case KeyAction::SelectWordLeft:
        case KeyAction::SelectWordRight:
        case KeyAction::SelectLineStart:
        case KeyAction::SelectLineEnd:
        case KeyAction::SelectDocStart:
        case KeyAction::SelectDocEnd:
        case KeyAction::SelectPageUp:
        case KeyAction::SelectPageDown:
            return "Selection";

        case KeyAction::DeletePrevChar:
        case KeyAction::DeleteNextChar:
        case KeyAction::DeletePrevWord:
        case KeyAction::DeleteNextWord:
        case KeyAction::Confirm:
        case KeyAction::Cancel:
        case KeyAction::Indent:
        case KeyAction::Unindent:
            return "Editing";

        case KeyAction::DuplicateLine:
        case KeyAction::DeleteLine:
        case KeyAction::ToggleComment:
        case KeyAction::MoveLineUp:
        case KeyAction::MoveLineDown:
        case KeyAction::TriggerSuggest:
            return "Editor";

        case KeyAction::Find:
        case KeyAction::Replace:
        case KeyAction::FindNext:
        case KeyAction::FindPrev:
        case KeyAction::GoToLine:
            return "Search";

        case KeyAction::ZoomIn:
        case KeyAction::ZoomOut:
        case KeyAction::ZoomReset:
            return "Zoom";

        case KeyAction::DebugContinue:
        case KeyAction::DebugStop:
        case KeyAction::DebugStepOver:
        case KeyAction::DebugStepInto:
        case KeyAction::DebugStepOut:
        case KeyAction::ToggleBreakpoint:
            return "Debugger";

        case KeyAction::None:
        case KeyAction::Count:
            break;
    }
    return "Other";
}

/// Parses a `KeyAction` from its identifier name (case-insensitive). Returns `KeyAction::None` if unknown.
[[nodiscard]] constexpr KeyAction ParseKeyAction(keel::StringRef name) noexcept {
    name = name.trim_left();
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t' || name.back() == '\r' || name.back() == '\n')) {
        name.remove_suffix(1);
    }
    if (name.empty()) return KeyAction::None;
    constexpr keel::usize kCount = keel::as<keel::usize>(KeyAction::Count);
    for (keel::usize i = 1; i < kCount; ++i) {
        const KeyAction act = keel::from_underlying<KeyAction>(keel::as<keel::u8>(i));
        if (detail::AsciiEqIgnoreCase(name, KeyActionName(act))) {
            return act;
        }
    }
    return KeyAction::None;
}

/// Represents a single keyboard shortcut chord (Key + exact KeyModifiers).
struct KeyChord {
    Key key{Key::None};
    KeyModifiers mods{};

    constexpr KeyChord() noexcept = default;
    constexpr KeyChord(Key k, KeyModifiers m = {}) noexcept : key(k), mods(m) {}
    constexpr KeyChord(Key k, bool ctrl, bool shift = false, bool alt = false, bool super = false) noexcept
        : key(k), mods{ctrl, shift, alt, super} {}

    /// Platform-adaptive primary command chord (`Cmd` on macOS, `Ctrl` on Windows/Linux/Web).
    [[nodiscard]] static constexpr KeyChord Primary(Key k, bool shift = false, bool alt = false) noexcept {
#if defined(__APPLE__)
        return KeyChord(k, KeyModifiers{.ctrl = false, .shift = shift, .alt = alt, .super = true});
#else
        return KeyChord(k, KeyModifiers{.ctrl = true, .shift = shift, .alt = alt, .super = false});
#endif
    }

    [[nodiscard]] constexpr bool IsValid() const noexcept { return key != Key::None; }

    [[nodiscard]] constexpr bool Matches(Key k, KeyModifiers m) const noexcept {
        return key != Key::None && key == k && mods == m;
    }

    /// Formats this chord as a platform UI badge string (e.g. `"Ctrl+Shift+S"` or `"Cmd+Shift+S"` on macOS; `""` if invalid).
    [[nodiscard]] constexpr keel::FixedString<32> Format() const noexcept {
        keel::FixedString<32> out{};
        if (!IsValid()) return out;
        if (mods.ctrl)  out.append("Ctrl+");
#if defined(__APPLE__)
        if (mods.alt)   out.append("Opt+");
        if (mods.shift) out.append("Shift+");
        if (mods.super) out.append("Cmd+");
#else
        if (mods.alt)   out.append("Alt+");
        if (mods.shift) out.append("Shift+");
        if (mods.super) out.append("Super+");
#endif
        out.append(KeyName(key));
        return out;
    }

    /// Formats this chord into a portable cross-platform string (using `"Primary+"` when only the host primary modifier is used).
    [[nodiscard]] constexpr keel::FixedString<40> ToCanonicalString() const noexcept {
        keel::FixedString<40> out{};
        if (!IsValid()) return out;
#if defined(__APPLE__)
        const bool isPrim = mods.super && !mods.ctrl;
#else
        const bool isPrim = mods.ctrl && !mods.super && key != Key::Space;
#endif
        if (isPrim) {
            out.append("Primary+");
        } else {
            if (mods.ctrl)  out.append("Ctrl+");
            if (mods.super) out.append("Super+");
        }
        if (mods.alt)   out.append("Alt+");
        if (mods.shift) out.append("Shift+");
        out.append(KeyName(key));
        return out;
    }

    /// Parses a chord expression (`"Primary+Shift+P"`, `"CmdOrCtrl+S"`, `"Ctrl+C"`, `"Alt+F4"`, `"F5"`, `"Ctrl++"`, `"Ctrl+Num+"`, or `""`/`"None"` -> unbound).
    /// Returns `kNullOpt` when a modifier or key token is unrecognized.
    [[nodiscard]] static constexpr keel::Optional<KeyChord> Parse(keel::StringRef text) noexcept {
        text = text.trim_left();
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) {
            text.remove_suffix(1);
        }
        if (text.empty() || detail::AsciiEqIgnoreCase(text, "None")) {
            return KeyChord{};
        }

        KeyModifiers parsedMods{};
        bool usePrimary = false;

        for (;;) {
            const keel::usize plusPos = text.find('+');
            if (plusPos == keel::kInvalidIndex || plusPos == 0 || plusPos + 1 >= text.size()) {
                break;
            }
            keel::StringRef modTok = text.substr(0, plusPos).trim_left();
            while (!modTok.empty() && (modTok.back() == ' ' || modTok.back() == '\t')) {
                modTok.remove_suffix(1);
            }
            if (detail::AsciiEqIgnoreCase(modTok, "Primary") ||
                detail::AsciiEqIgnoreCase(modTok, "CmdOrCtrl") ||
                detail::AsciiEqIgnoreCase(modTok, "Mod")) {
                usePrimary = true;
            } else if (detail::AsciiEqIgnoreCase(modTok, "Ctrl") ||
                       detail::AsciiEqIgnoreCase(modTok, "Control")) {
                parsedMods.ctrl = true;
            } else if (detail::AsciiEqIgnoreCase(modTok, "Shift")) {
                parsedMods.shift = true;
            } else if (detail::AsciiEqIgnoreCase(modTok, "Alt") ||
                       detail::AsciiEqIgnoreCase(modTok, "Opt") ||
                       detail::AsciiEqIgnoreCase(modTok, "Option")) {
                parsedMods.alt = true;
            } else if (detail::AsciiEqIgnoreCase(modTok, "Cmd") ||
                       detail::AsciiEqIgnoreCase(modTok, "Command") ||
                       detail::AsciiEqIgnoreCase(modTok, "Super") ||
                       detail::AsciiEqIgnoreCase(modTok, "Meta") ||
                       detail::AsciiEqIgnoreCase(modTok, "Win")) {
                parsedMods.super = true;
            } else {
                // Not a modifier (e.g. "Num+" where '+' is part of the key name)
                break;
            }
            text = text.substr(plusPos + 1);
        }

        keel::StringRef keyTok = text.trim_left();
        while (!keyTok.empty() && (keyTok.back() == ' ' || keyTok.back() == '\t')) {
            keyTok.remove_suffix(1);
        }
        const Key parsedKey = ParseKey(keyTok);
        if (parsedKey == Key::None) {
            return keel::kNullOpt;
        }
        if (usePrimary) {
#if defined(__APPLE__)
            parsedMods.super = true;
#else
            parsedMods.ctrl = true;
#endif
        }
        return KeyChord(parsedKey, parsedMods);
    }

    [[nodiscard]] constexpr bool operator==(const KeyChord& other) const noexcept {
        return key == other.key && mods == other.mods;
    }
    [[nodiscard]] constexpr bool operator!=(const KeyChord& other) const noexcept {
        return !(*this == other);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, KeyChord c) noexcept {
        h.add(c.key, c.mods);
    }
};

/// Primary, secondary, and optional tertiary key chords bound to a semantic KeyAction.
struct KeyBinding {
    KeyChord primary{};
    KeyChord secondary{};
    KeyChord tertiary{};

    [[nodiscard]] constexpr bool Matches(Key k, KeyModifiers m) const noexcept {
        return primary.Matches(k, m) || secondary.Matches(k, m) || tertiary.Matches(k, m);
    }

    [[nodiscard]] constexpr bool HasChord(KeyChord c) const noexcept {
        return c.IsValid() && (primary == c || secondary == c || tertiary == c);
    }

    [[nodiscard]] constexpr bool operator==(const KeyBinding& other) const noexcept = default;
};

/// Centralized, user-configurable keybinding table mapping KeyAction to KeyChords.
class Keymap {
public:
    static constexpr keel::usize kActionCount = keel::as<keel::usize>(KeyAction::Count);

    constexpr Keymap() noexcept = default;

    /// Returns the standard desktop keymap with all default bindings populated.
    [[nodiscard]] static constexpr Keymap Default() noexcept {
        Keymap km;
        // Document & Shell Commands
        km.Bind(KeyAction::New,               KeyChord::Primary(Key::N));
        km.Bind(KeyAction::Open,              KeyChord::Primary(Key::O));
        km.Bind(KeyAction::Save,              KeyChord::Primary(Key::S));
        km.Bind(KeyAction::SaveAs,            KeyChord::Primary(Key::S, true));
        km.Bind(KeyAction::CloseTab,          KeyChord::Primary(Key::W));
        km.Bind(KeyAction::Rename,            KeyChord(Key::F2));
        km.Bind(KeyAction::QuickOpen,         KeyChord::Primary(Key::P));
        km.Bind(KeyAction::CommandPalette,    KeyChord::Primary(Key::K), KeyChord::Primary(Key::P, true));
        km.Bind(KeyAction::ToggleDebugBounds,      KeyChord::Primary(Key::B, true));
        km.Bind(KeyAction::ToggleInspector,        KeyChord::Primary(Key::I), KeyChord::Primary(Key::C, true));
        km.Bind(KeyAction::ToggleTelemetryHud,     KeyChord{Key::F12}, KeyChord::Primary(Key::M, true));
        km.Bind(KeyAction::ToggleRendererBackend,  KeyChord{Key::F11}, KeyChord::Primary(Key::R, true));
        km.Bind(KeyAction::TogglePrimarySidebar,   KeyChord::Primary(Key::B));
        km.Bind(KeyAction::ToggleBottomPanel,      KeyChord::Primary(Key::J));
        km.Bind(KeyAction::ToggleSecondarySidebar, KeyChord::Primary(Key::B, false, true));

        // Clipboard & Selection
        km.Bind(KeyAction::Copy,            KeyChord::Primary(Key::C));
        km.Bind(KeyAction::Cut,             KeyChord::Primary(Key::X));
        km.Bind(KeyAction::Paste,           KeyChord::Primary(Key::V));
        km.Bind(KeyAction::SelectAll,       KeyChord::Primary(Key::A));

        // Undo / Redo
        km.Bind(KeyAction::Undo,            KeyChord::Primary(Key::Z));
        km.Bind(KeyAction::Redo,            KeyChord::Primary(Key::Y), KeyChord::Primary(Key::Z, true));

        // Cursor Movement
        km.Bind(KeyAction::MoveLeft,        KeyChord(Key::Left));
        km.Bind(KeyAction::MoveRight,       KeyChord(Key::Right));
        km.Bind(KeyAction::MoveUp,          KeyChord(Key::Up));
        km.Bind(KeyAction::MoveDown,        KeyChord(Key::Down));
        km.Bind(KeyAction::MoveWordLeft,    KeyChord::Primary(Key::Left));
        km.Bind(KeyAction::MoveWordRight,   KeyChord::Primary(Key::Right));
        km.Bind(KeyAction::MoveLineStart,   KeyChord(Key::Home));
        km.Bind(KeyAction::MoveLineEnd,     KeyChord(Key::End));
        km.Bind(KeyAction::MoveDocStart,    KeyChord::Primary(Key::Home));
        km.Bind(KeyAction::MoveDocEnd,      KeyChord::Primary(Key::End));
        km.Bind(KeyAction::MovePageUp,      KeyChord(Key::PageUp));
        km.Bind(KeyAction::MovePageDown,    KeyChord(Key::PageDown));

        // Cursor Selection Extension
        km.Bind(KeyAction::SelectLeft,      KeyChord(Key::Left, false, true));
        km.Bind(KeyAction::SelectRight,     KeyChord(Key::Right, false, true));
        km.Bind(KeyAction::SelectUp,        KeyChord(Key::Up, false, true));
        km.Bind(KeyAction::SelectDown,      KeyChord(Key::Down, false, true));
        km.Bind(KeyAction::SelectWordLeft,  KeyChord::Primary(Key::Left, true));
        km.Bind(KeyAction::SelectWordRight, KeyChord::Primary(Key::Right, true));
        km.Bind(KeyAction::SelectLineStart, KeyChord(Key::Home, false, true));
        km.Bind(KeyAction::SelectLineEnd,   KeyChord(Key::End, false, true));
        km.Bind(KeyAction::SelectDocStart,  KeyChord::Primary(Key::Home, true));
        km.Bind(KeyAction::SelectDocEnd,    KeyChord::Primary(Key::End, true));
        km.Bind(KeyAction::SelectPageUp,    KeyChord(Key::PageUp, false, true));
        km.Bind(KeyAction::SelectPageDown,  KeyChord(Key::PageDown, false, true));

        // Deletion & Editing Primitives
        km.Bind(KeyAction::DeletePrevChar,  KeyChord(Key::Backspace));
        km.Bind(KeyAction::DeleteNextChar,  KeyChord(Key::Delete));
        km.Bind(KeyAction::DeletePrevWord,  KeyChord::Primary(Key::Backspace));
        km.Bind(KeyAction::DeleteNextWord,  KeyChord::Primary(Key::Delete));
        km.Bind(KeyAction::Confirm,         KeyChord(Key::Enter), KeyChord(Key::NumpadEnter));
        km.Bind(KeyAction::Cancel,          KeyChord(Key::Escape));
        km.Bind(KeyAction::Indent,          KeyChord(Key::Tab));
        km.Bind(KeyAction::Unindent,        KeyChord(Key::Tab, false, true));

        // Code Editor Line Operations
        km.Bind(KeyAction::DuplicateLine,   KeyChord::Primary(Key::D));
        km.Bind(KeyAction::DeleteLine,      KeyChord::Primary(Key::K, true));
        km.Bind(KeyAction::ToggleComment,   KeyChord::Primary(Key::Slash), KeyChord::Primary(Key::NumpadDivide));
        km.Bind(KeyAction::MoveLineUp,      KeyChord(Key::Up, false, false, true));
        km.Bind(KeyAction::MoveLineDown,    KeyChord(Key::Down, false, false, true));
        km.Bind(KeyAction::TriggerSuggest,  KeyChord(Key::Space, true));

        // Search & Navigation
        km.Bind(KeyAction::Find,            KeyChord::Primary(Key::F));
        km.Bind(KeyAction::Replace,         KeyChord::Primary(Key::H));
        km.Bind(KeyAction::FindNext,        KeyChord(Key::F3));
        km.Bind(KeyAction::FindPrev,        KeyChord(Key::F3, false, true));
        km.Bind(KeyAction::GoToLine,        KeyChord::Primary(Key::G));
        km.Bind(KeyAction::GoToDefinition,  KeyChord(Key::F12));
#if defined(__APPLE__)
        km.Bind(KeyAction::NavigateBack,    KeyChord(Key::Minus, true));
        km.Bind(KeyAction::NavigateForward, KeyChord(Key::Minus, true, true));
#else
        km.Bind(KeyAction::NavigateBack,    KeyChord(Key::Left, false, false, true));
        km.Bind(KeyAction::NavigateForward, KeyChord(Key::Right, false, false, true));
#endif

        // Zoom
        km.Bind(
            KeyAction::ZoomIn,
            KeyChord::Primary(Key::Equal),
            KeyChord::Primary(Key::Equal, true),
            KeyChord::Primary(Key::NumpadAdd)
        );
        km.Bind(
            KeyAction::ZoomOut,
            KeyChord::Primary(Key::Minus),
            KeyChord::Primary(Key::Minus, true),
            KeyChord::Primary(Key::NumpadSubtract)
        );
        km.Bind(
            KeyAction::ZoomReset,
            KeyChord::Primary(Key::Digit0),
            KeyChord::Primary(Key::Numpad0)
        );

        // Debugger
        km.Bind(KeyAction::DebugContinue,    KeyChord(Key::F5));
        km.Bind(KeyAction::DebugStop,        KeyChord(Key::F5, false, true));
        km.Bind(KeyAction::DebugStepOver,    KeyChord(Key::F10));
        km.Bind(KeyAction::DebugStepInto,    KeyChord(Key::F11));
        km.Bind(KeyAction::DebugStepOut,     KeyChord(Key::F11, false, true));
        km.Bind(KeyAction::ToggleBreakpoint, KeyChord(Key::F9));

        return km;
    }

    /// Binds a semantic action to a primary (and optional secondary / tertiary) key chord.
    constexpr void Bind(
        KeyAction action,
        KeyChord primary,
        KeyChord secondary = {},
        KeyChord tertiary = {}
    ) noexcept {
        const keel::usize idx = keel::as<keel::usize>(action);
        if (idx > 0 && idx < kActionCount) {
            m_bindings[idx] = KeyBinding{primary, secondary, tertiary};
        }
    }

    /// Binds a semantic action using a full `KeyBinding` value.
    constexpr void SetBinding(KeyAction action, const KeyBinding& binding) noexcept {
        const keel::usize idx = keel::as<keel::usize>(action);
        if (idx > 0 && idx < kActionCount) {
            m_bindings[idx] = binding;
        }
    }

    /// Removes all key bindings for the specified action.
    constexpr void Unbind(KeyAction action) noexcept {
        const keel::usize idx = keel::as<keel::usize>(action);
        if (idx > 0 && idx < kActionCount) {
            m_bindings[idx] = KeyBinding{};
        }
    }

    /// Resets a single action to its standard default binding.
    constexpr void ResetAction(KeyAction action) noexcept {
        const keel::usize idx = keel::as<keel::usize>(action);
        if (idx > 0 && idx < kActionCount) {
            m_bindings[idx] = Default().m_bindings[idx];
        }
    }

    /// Returns the current binding for the specified action.
    [[nodiscard]] constexpr KeyBinding GetBinding(KeyAction action) const noexcept {
        const keel::usize idx = keel::as<keel::usize>(action);
        return (idx > 0 && idx < kActionCount) ? m_bindings[idx] : KeyBinding{};
    }

    /// Returns true if the given (key, mods) event matches the specified semantic action.
    [[nodiscard]] constexpr bool Matches(KeyAction action, Key key, KeyModifiers mods) const noexcept {
        const keel::usize idx = keel::as<keel::usize>(action);
        return (idx > 0 && idx < kActionCount) && m_bindings[idx].Matches(key, mods);
    }

    /// Resolves a physical (key, mods) event against a widget-specific candidate action list (preventing cross-context shadowing).
    [[nodiscard]] constexpr KeyAction ResolveIn(
        Key key,
        KeyModifiers mods,
        keel::ArrayRef<const KeyAction> candidates
    ) const noexcept {
        if (key == Key::None) return KeyAction::None;
        for (const KeyAction act : candidates) {
            if (Matches(act, key, mods)) {
                return act;
            }
        }
        return KeyAction::None;
    }

    /// Resolves a physical (key, mods) event into its first bound KeyAction, or KeyAction::None if unbound.
    [[nodiscard]] constexpr KeyAction Resolve(Key key, KeyModifiers mods) const noexcept {
        if (key == Key::None) return KeyAction::None;
        for (keel::usize i = 1; i < kActionCount; ++i) {
            if (m_bindings[i].Matches(key, mods)) {
                return keel::from_underlying<KeyAction>(i);
            }
        }
        return KeyAction::None;
    }

    /// Returns the first action (other than `ignoreAction`) already bound to `chord`, or `KeyAction::None` if no conflict exists.
    [[nodiscard]] constexpr KeyAction FindConflict(
        KeyChord chord,
        KeyAction ignoreAction = KeyAction::None
    ) const noexcept {
        if (!chord.IsValid()) return KeyAction::None;
        const keel::usize ignoreIdx = keel::as<keel::usize>(ignoreAction);
        for (keel::usize i = 1; i < kActionCount; ++i) {
            if (i == ignoreIdx) continue;
            if (m_bindings[i].HasChord(chord)) {
                return keel::from_underlying<KeyAction>(i);
            }
        }
        return KeyAction::None;
    }

    [[nodiscard]] constexpr bool operator==(const Keymap& other) const noexcept = default;

    // --- Cascading JSON / JSONC Serialization ---

    /// Exports all `KeyAction` bindings to lossless JSON (`"Save": "Primary+S"` or `["Primary+K", "Primary+Shift+P"]`).
    [[nodiscard]] keel::String ToJson(bool pretty = true) const;

    /// Exports a minimal cascading override JSON containing only actions that differ from `Keymap::Default()`.
    /// Round-trips losslessly through `Keymap::FromJson` / `FromJsonWithError`.
    [[nodiscard]] keel::String ToJsonDiff(bool pretty = true) const;

    /// Parses a `Keymap` from JSON or JSONC (`//` and `/* */` comments + trailing commas allowed), cascading over `Keymap::Default()`.
    /// Accepts `"Action": "Primary+S"`, `"Action": ["Primary+K", "Primary+Shift+P"]`, or `"Action": null` / `""` / `[]` to unbind.
    [[nodiscard]] static keel::Result<Keymap, keel::json::JsonError> FromJsonWithError(
        keel::StringRef jsonText
    ) noexcept;

    /// Convenience wrapper around `FromJsonWithError` returning `kNullOpt` on malformed input.
    [[nodiscard]] static keel::Optional<Keymap> FromJson(keel::StringRef jsonText) noexcept;

    /// Loads a cascading `Keymap` JSON / JSONC file from disk with line/column diagnostics.
    [[nodiscard]] static keel::Result<Keymap, keel::json::JsonError> LoadJsonFile(keel::StringRef path) noexcept;

    /// Atomically saves this `Keymap` as UTF-8 JSON to `path` (full dump by default, or minimal diff when `minimalDiff = true`).
    [[nodiscard]] keel::Error SaveJsonFile(
        keel::StringRef path,
        bool pretty = true,
        bool minimalDiff = false
    ) const noexcept;

    /// Loads a cascading `Keymap` JSON / JSONC asset from the virtual `guikit::Assets` registry (Desktop & WASM).
    [[nodiscard]] static keel::Optional<Keymap> LoadJsonAsset(keel::StringRef virtualPath) noexcept;

private:
    keel::StaticArray<KeyBinding, kActionCount> m_bindings{};
};

} // namespace guikit
