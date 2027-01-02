#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/text/text_document.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/font_style.hpp"
#include "guikit/style/palette.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/syntax.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function_ref.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/sink.h"
#include "keel/string.h"

namespace guikit {

class Context;
class ICanvas;
class MenuScope;

/// Resolves `DiagnosticUnderlineStyle::Auto` through `palette->GetDiagnosticStyle(sev).underline`
/// (or semantic defaults: `Wavy` for Error/Warning/Info, `Dotted` for Hint, `Dashed` for CallSite).
[[nodiscard]] constexpr DiagnosticUnderlineStyle ResolveDiagnosticUnderlineStyle(
    DiagnosticUnderlineStyle style,
    DiagnosticSeverity sev,
    keel::Optional<const SyntaxPalette&> palette = keel::kNullOpt
) noexcept {
    if (style != DiagnosticUnderlineStyle::Auto) {
        return style;
    }
    if (palette.has_value()) {
        const DiagnosticUnderlineStyle palStyle = palette->GetDiagnosticStyle(sev).underline;
        if (palStyle != DiagnosticUnderlineStyle::Auto) {
            return palStyle;
        }
    }
    switch (sev) {
        case DiagnosticSeverity::Hint:     return DiagnosticUnderlineStyle::Dotted;
        case DiagnosticSeverity::CallSite: return DiagnosticUnderlineStyle::Dashed;
        case DiagnosticSeverity::Error:
        case DiagnosticSeverity::Warning:
        case DiagnosticSeverity::Info:
        default:                           return DiagnosticUnderlineStyle::Wavy;
    }
}

/// Represents an inline compiler, static analyzer, runtime, or call-stack diagnostic marker.
struct CodeDiagnostic {
    keel::usize line{1};                                        ///< 1-based start line number
    keel::u32 startCol{0};                                      ///< 0-based start column byte offset (0 = first non-whitespace char unless `hasColumn` is true)
    keel::u32 endCol{0};                                        ///< 0-based end column byte offset (0 = auto-infer lexical token via `SyntaxConfig` when `hasColumn || startCol > 0`, else trimmed code line)
    DiagnosticSeverity severity{DiagnosticSeverity::Error};     ///< Semantic category (Error, Warning, Info, Hint, CallSite)
    keel::StringRef message{};                                  ///< Diagnostic message displayed in hover tooltip & status bar
    keel::StringRef code{};                                     ///< Optional diagnostic identifier (e.g. "C2065", "MLINT", "CallSite")
    keel::StringRef anchor{};                                   ///< Optional source code substring anchor for automatic line/column tracking
    keel::usize endLine{0};                                     ///< Optional 1-based inclusive end line for multi-line LSP ranges (0 = single-line on `line`)
    bool hasColumn{false};                                      ///< True when `startCol` is an explicit column (disambiguates point diagnostic at column 0 from whole-line diagnostic)
    DiagnosticUnderlineStyle underline{DiagnosticUnderlineStyle::Auto}; ///< Optional per-diagnostic underline override (`Auto` inherits `SyntaxPalette`)
    StateColor color{};                                         ///< Optional per-diagnostic color override (`Default()` inherits `SyntaxPalette` / `UiTheme`)

    /// Creates a point/token diagnostic whose `[startCol, endCol)` token span is resolved automatically by `CodeEditor`'s active `SyntaxConfig`.
    [[nodiscard]] static constexpr CodeDiagnostic AtToken(
        keel::usize line1Based,
        keel::u32 startCol0Based,
        DiagnosticSeverity sev,
        keel::StringRef msg,
        keel::StringRef diagCode = {}
    ) noexcept {
        CodeDiagnostic d{};
        d.line = line1Based;
        d.startCol = startCol0Based;
        d.endCol = 0u;
        d.severity = sev;
        d.message = msg;
        d.code = diagCode;
        d.hasColumn = true;
        return d;
    }

    /// Creates a whole-line diagnostic underlining executable code on `line1Based` (excluding leading indentation and trailing comments).
    [[nodiscard]] static constexpr CodeDiagnostic WholeLine(
        keel::usize line1Based,
        DiagnosticSeverity sev,
        keel::StringRef msg,
        keel::StringRef diagCode = {}
    ) noexcept {
        CodeDiagnostic d{};
        d.line = line1Based;
        d.severity = sev;
        d.message = msg;
        d.code = diagCode;
        return d;
    }

    /// Returns a copy with an explicit inline underline style (`Wavy`, `Dashed`, `Dotted`, `Solid`, `None`).
    [[nodiscard]] constexpr CodeDiagnostic WithUnderline(DiagnosticUnderlineStyle style) const noexcept {
        CodeDiagnostic copy = *this;
        copy.underline = style;
        return copy;
    }

    /// Returns a copy with a theme-aware (`StateColor::Primary()`) or explicit (`StateColor::FromColor(...)`) color override.
    [[nodiscard]] constexpr CodeDiagnostic WithColor(const StateColor& customColor) const noexcept {
        CodeDiagnostic copy = *this;
        copy.color = customColor;
        return copy;
    }
};

/// Represents an inline debugger variable value annotation rendered at the end of a source line.
struct CodeInlineValue {
    keel::usize line{1};                                        ///< 1-based line number
    keel::StringRef text{};                                     ///< Inline readout text (e.g. "N = 1024 | snr = +24.8 dB")
    UiVariant variant{UiVariant::Info};                         ///< Semantic accent variant for the inline readout
    keel::StringRef anchor{};                                   ///< Optional source code substring anchor for automatic line tracking
};

/// Represents a live variable in the debugger scope for interactive hover DataTip inspection.
struct CodeDebugVar {
    keel::StringRef name{};                                     ///< Variable / symbol identifier in source code
    keel::StringRef value{};                                    ///< Live value text (e.g. "[64x1 complex double] peak = 1.00")
    keel::StringRef type{};                                     ///< Optional type description (e.g. "Eigen::VectorXcf")
};

/// Debugger control actions triggered via keyboard shortcuts (F5/F9/F10/F11) or floating debug toolbar.
enum class CodeDebugAction : keel::u8 {
    None = 0,
    Continue,           ///< F5 or Continue/Resume button
    StepOver,           ///< F10 or Step Over button
    StepInto,           ///< F11 or Step Into button
    StepOut,            ///< Shift+F11 or Step Out button
    Restart,            ///< Restart debugging session button
    Stop,               ///< Shift+F5 or Stop debugging button
    ToggleBreakpoint    ///< F9 or click in breakpoint gutter
};

/// Placement of the breakpoint / execution-marker column relative to line numbers in the code gutter.
enum class BreakpointPlacement : keel::u8 {
    BeforeLineNumbers = 0, ///< Classic IDE layout (VS Code / CLion): `[•/▶] [Line#] [Fold]`
    AfterLineNumbers       ///< MATLAB-style layout: `[Line#] [•/▶] [Fold]`
};

/// Vertical scroll indicator mode for `TextArea` / `CodeEditor`.
enum class EditorScrollbarMode : keel::u8 {
    Standard = 0, ///< Classic vertical scrollbar with overview ruler markers
    Minimap = 1   ///< Scrollable syntax-colored code preview replacing the vertical scrollbar (falls back to `Standard` when pane width < 280dp)
};

/// Semantic badge category for `CodeCompletionItem` in `CodeEditor` / `TextArea`.
enum class CodeCompletionKind : keel::u8 {
    Text = 0,     ///< Generic identifier / text token
    Keyword,      ///< Language keyword (`kw`)
    Function,     ///< Function / method (`fn`)
    Type,         ///< Struct / class / enum / type (`type`)
    Variable,     ///< Local variable / parameter / field (`var`)
    Constant,     ///< Constant / enumerator / macro (`const`)
    Property,     ///< Member property / attribute (`prop`)
    Snippet       ///< Code template / snippet (`snip`)
};

/// Structured completion candidate for `TextAreaController::SetCompletions`.
struct CodeCompletionItem {
    keel::StringRef label{};                           ///< Display name shown in the completion list
    keel::StringRef insertText{};                      ///< Replacement text inserted on accept (empty = uses `label`)
    keel::StringRef detail{};                          ///< Optional right-aligned type/signature hint
    CodeCompletionKind kind{CodeCompletionKind::Text}; ///< Semantic badge category
};

/// Optional per-viewport controller for `TextArea` / `CodeEditor`.
///
/// Cleanly decouples UI viewport directives & state (navigation, selection, scroll, focus, zoom,
/// overlays, code-folding state, and caret autocomplete) from the pure `TextDocument` data model.
/// Supports:
/// - **Split Views**: bind two `CodeEditor` widgets to the same `TextDocument&` with independent `CodeEditorController` instances.
/// - **IDE Tab Switching**: store `{TextDocument doc; CodeEditorController view;}` per tab to preserve cursor, scroll, zoom, and folds automatically.
/// - **All Overloads**: works identically with `TextDocument&`, `const TextDocument&`, `WritableString&`, and `StringRef`.
/// - **Zero-Lag Post-Layout Directives**: calling `NavigateTo(...)`, `RequestFocus()`, or `SetCompletions(...)` *after* `CodeEditor(...)`
///   in the same frame (e.g. on a `ConsoleResponse::locationClicked` event) reconciles during `OnAfterLayout` before rendering.
class TextAreaController {
public:
    static constexpr keel::f32 kMinZoom = 0.50f;
    static constexpr keel::f32 kMaxZoom = 3.00f;
    static constexpr keel::f32 kZoomStep = 0.10f;

    TextAreaController() = default;
    TextAreaController(const TextAreaController&) = delete;
    TextAreaController& operator=(const TextAreaController&) = delete;
    TextAreaController(TextAreaController&& other) noexcept;
    TextAreaController& operator=(TextAreaController&& other) noexcept;

    // ── Navigation, Selection & Scroll Directives ───────────────────────────

    /// Moves the caret to 1-based `(line, column)`, clears selection, unfolds any collapsed region hiding `line`, and scrolls it into view.
    void NavigateTo(keel::usize line1Based, keel::usize column1Based = 1u) noexcept;

    /// Selects the byte range `[anchorByte -> cursorByte]`, unfolds any collapsed region hiding `cursorByte`, and scrolls `cursorByte` into view.
    void SelectRange(keel::usize anchorByte, keel::usize cursorByte) noexcept;

    /// Scrolls 1-based `line` into view (unfolding any collapsed region hiding it) without moving the caret.
    void RevealLine(keel::usize line1Based, bool centerInViewport = true) noexcept;

    /// Explicitly sets horizontal and vertical scroll offsets in logical `dp` (`f64` precision for 1M+ line / 10 MB files).
    void SetScroll(keel::f64 scrollX, keel::f64 scrollY) noexcept;

    void ScrollToTop() noexcept { SetScroll(0.0, 0.0); }
    void ScrollToBottom() noexcept;

    // ── Focus, Zoom & Overlay Directives ────────────────────────────────────

    void RequestFocus() noexcept { ++m_focusEpoch; }

    void SetZoom(keel::f32 zoomFactor) noexcept;
    [[nodiscard]] keel::f32 Zoom() const noexcept { return m_zoom; }

    void OpenFind(keel::StringRef query = {});
    void OpenReplace(keel::StringRef findQuery = {}, keel::StringRef replaceWith = {});
    void OpenGoToLine();
    void CloseOverlays() noexcept;

    // ── Code Folding Directives & Queries ───────────────────────────────────

    /// Collapses the foldable block starting at 1-based `line1Based`.
    void FoldLine(keel::usize line1Based);

    /// Unfolds the collapsed block starting at 1-based `line1Based`.
    void UnfoldLine(keel::usize line1Based) noexcept;

    /// Unfolds all collapsed blocks in this view.
    void UnfoldAll() noexcept;

    /// Returns 0-based start line indices of currently collapsed fold regions in this view.
    [[nodiscard]] keel::ArrayRef<keel::usize> FoldedLines() const noexcept { return m_foldedLines.as_ref(); }

    // ── Caret Autocomplete Popup (`Ctrl+Space` / Trigger Character) ─────────

    /// Supplies structured completion candidates replacing `[replaceStartByte, replaceEndByte)` in the active buffer.
    /// - If `items.size() == 1`, immediately applies the single candidate in place and clears completions.
    /// - If `items.size() > 1`, opens an interactive completion popup anchored at the replacement token.
    void SetCompletions(
        keel::ArrayRef<CodeCompletionItem> items,
        keel::usize replaceStartByte,
        keel::usize replaceEndByte
    );
    void SetCompletions(
        keel::ArrayRef<keel::StringRef> candidates,
        keel::usize replaceStartByte,
        keel::usize replaceEndByte
    );
    void SetCompletions(
        keel::ArrayRef<keel::String> candidates,
        keel::usize replaceStartByte,
        keel::usize replaceEndByte
    );
    void ClearCompletions() noexcept;

    [[nodiscard]] bool HasCompletions() const noexcept { return !m_completions.empty(); }
    [[nodiscard]] keel::ArrayRef<CodeCompletionItem> Completions() const noexcept { return m_completions.as_ref(); }

    // ── Live View Telemetry (Synchronized Each Frame) ───────────────────────

    [[nodiscard]] keel::usize CursorOffset() const noexcept { return m_cursor; }
    [[nodiscard]] keel::usize SelectionAnchor() const noexcept { return m_anchor; }
    [[nodiscard]] keel::usize CursorLine() const noexcept { return m_cursorLine; }
    [[nodiscard]] keel::usize CursorColumn() const noexcept { return m_cursorColumn; }
    [[nodiscard]] keel::f64 ScrollX() const noexcept { return m_scrollX; }
    [[nodiscard]] keel::f64 ScrollY() const noexcept { return m_scrollY; }
    [[nodiscard]] keel::f64 MaxScrollY() const noexcept { return m_maxScrollY; }
    [[nodiscard]] bool IsSearchOpen() const noexcept { return m_searchOpen; }

private:
    enum class NavKind : keel::u8 {
        None = 0,
        LineCol = 1,
        ByteRange = 2
    };

    enum class OverlayCmd : keel::u8 {
        None = 0,
        OpenFind = 1,
        OpenReplace = 2,
        OpenGoToLine = 3,
        CloseAll = 4
    };

    friend struct TextAreaControllerAccess;

    // Live view snapshot (restored on tab switch when controller instance changes)
    bool m_hasSnapshot{false};
    keel::usize m_cursor{0u};
    keel::usize m_anchor{0u};
    keel::usize m_cursorLine{1u};
    keel::usize m_cursorColumn{1u};
    keel::f64 m_scrollX{0.0};
    keel::f64 m_scrollY{0.0};
    keel::f64 m_maxScrollY{0.0};
    keel::f32 m_zoom{1.0f};
    bool m_hasExplicitZoom{false};
    bool m_searchOpen{false};
    keel::Array<keel::usize> m_foldedLines{};

    // Pending directive epochs & arguments
    keel::u64 m_navEpoch{0u};
    NavKind m_navKind{NavKind::None};
    keel::usize m_navLine1{1u};
    keel::usize m_navCol1{1u};
    keel::usize m_navAnchorByte{0u};
    keel::usize m_navCursorByte{0u};

    keel::u64 m_revealEpoch{0u};
    keel::usize m_revealLine1{1u};
    bool m_revealCenter{true};

    keel::u64 m_scrollEpoch{0u};
    keel::f64 m_reqScrollX{0.0};
    keel::f64 m_reqScrollY{0.0};
    bool m_scrollBottom{false};

    keel::u64 m_focusEpoch{0u};
    keel::u64 m_zoomEpoch{0u};
    keel::u64 m_foldEpoch{0u};

    keel::u64 m_overlayEpoch{0u};
    OverlayCmd m_overlayCmd{OverlayCmd::None};
    keel::String m_overlayQuery{};
    keel::String m_overlayReplace{};

    keel::u64 m_savedNavEpoch{0u};
    keel::u64 m_savedRevealEpoch{0u};
    keel::u64 m_savedScrollEpoch{0u};
    keel::u64 m_savedFocusEpoch{0u};
    keel::u64 m_savedZoomEpoch{0u};
    keel::u64 m_savedFoldEpoch{0u};
    keel::u64 m_savedOverlayEpoch{0u};

    struct OwnedCompletion {
        keel::String label{};
        keel::String insertText{};
        keel::String detail{};
        CodeCompletionKind kind{CodeCompletionKind::Text};
    };
    void RebuildCompletionViews();

    keel::Array<OwnedCompletion> m_ownedCompletions{};
    keel::Array<CodeCompletionItem> m_completions{};
    keel::usize m_compReplaceStart{0u};
    keel::usize m_compReplaceEnd{0u};
    keel::u64 m_compRevision{0u};
};

using CodeEditorController = TextAreaController;

/// Extended response returned by `TextArea` / `CodeEditor` with live cursor, search, completion, scroll, and debugger telemetry.
struct TextAreaResponse : Response {
    keel::usize cursorLine{1};                                  ///< 1-based current cursor line number
    keel::usize cursorColumn{1};                                ///< 1-based current cursor byte column number
    keel::usize totalLines{1};                                  ///< Total number of logical lines in document
    keel::usize cursorOffset{0};                                ///< 0-based byte offset of the caret
    keel::usize selectionStart{0};                              ///< 0-based byte start of active selection
    keel::usize selectionEnd{0};                                ///< 0-based byte end of active selection
    keel::usize searchMatchCount{0};                            ///< Total number of active Find matches
    keel::usize activeSearchMatch{0};                           ///< 1-based index of active Find match (0 if none)
    bool searchOpen{false};                                     ///< True when the inline Find / Replace bar is open
    bool completionRequested{false};                            ///< True when `Ctrl+Space` was pressed to request completions at caret
    keel::usize completionCursor{0};                            ///< Byte offset of the caret when completion was requested
    keel::StringRef completionPrefix{};                         ///< Arena-allocated identifier prefix preceding `completionCursor`
    bool definitionRequested{false};                            ///< True when Go to Definition was triggered (`F12`, context menu, or `Primary+Click`)
    keel::usize definitionLine{0};                              ///< 1-based line of the symbol for which definition was requested
    keel::usize definitionColumn{0};                            ///< 1-based byte column of the start of `definitionSymbol`
    keel::usize definitionOffset{0};                            ///< 0-based byte offset of the start of `definitionSymbol`
    keel::StringRef definitionSymbol{};                         ///< Arena-allocated atomic identifier token at the trigger site
    CodeDebugAction debugAction{CodeDebugAction::None};         ///< Debugger action triggered during this frame
    keel::usize toggledBreakpointLine{0};                       ///< 1-based line number where breakpoint was toggled (0 if none)
    keel::StringRef hoveredWord{};                              ///< Identifier token currently under the mouse cursor
    keel::i32 lineDelta{0};                                     ///< Net number of lines inserted (+N) or deleted (-N) during this frame
    keel::usize editLine{0};                                    ///< 1-based line number where line insertion/deletion occurred (0 if none)
    keel::f64 scrollX{0.0};                                     ///< Current horizontal scroll offset in `dp`
    keel::f64 scrollY{0.0};                                     ///< Current vertical scroll offset in `dp`
    keel::f64 maxScrollY{0.0};                                  ///< Maximum vertical scroll offset in `dp`
    keel::f32 zoom{1.0f};                                       ///< Active zoom factor (`[0.50, 3.00]`)
};

/// Declarative configuration options for `TextArea` / `CodeEditor`.
struct TextAreaOptions {
    UiText placeholder{};                                        ///< Placeholder text when empty
    keel::Optional<keel::u32> rows{keel::kNullOpt};              ///< Visible height expressed in rows/lines
    bool autoHeight{false};                                      ///< Automatically fit height to content line count
    bool resizable{false};                                       ///< Allow dragging bottom-right corner grip to resize height manually (double-click grip resets)
    bool readOnly{false};                                        ///< Non-editable display mode (still allows selection & copy)
    bool showLineNumbers{true};                                  ///< Toggleable line numbers gutter (1, 2, 3...)
    bool showCopyButton{false};                                  ///< Optional quick Copy action button in top-right corner
    bool monospace{true};                                        ///< Monospace typography (FontStyle::Monospace / CodeMedium)
    bool wordWrap{false};                                        ///< Wrap long lines to viewport width (default false for code)
    keel::u8 tabSize{4};                                         ///< Visual tab width and indentation step in spaces (1..16)
    bool insertSpaces{true};                                     ///< Insert spaces instead of '\t' on Tab / smart indent
    bool allowZoom{true};                                        ///< Allow interactive Ctrl + Mouse Wheel / Ctrl+=/- zoom (50%..300%)
    keel::f32 zoom{1.0f};                                        ///< Base editor zoom factor (1.0f = 100%)
    keel::Optional<SyntaxConfig> syntax{keel::kNullOpt};         ///< Configurable rule-based syntax highlighting
    keel::Optional<SyntaxPalette> syntaxPalette{keel::kNullOpt}; ///< Optional syntax color palette override
    SyntaxHighlighter syntaxHighlighter{nullptr};                ///< Optional custom syntax highlighting callback
    keel::Optional<CursorBlinkMode> cursorMode{keel::kNullOpt};  ///< Caret visibility and blinking behavior
    UiText tooltip{};                                            ///< Optional hover tooltip text
    bool disabled{false};                                        ///< Interaction suppression
    UiSize size{UiSize::Md};                                     ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    AxisSize width{};                                            ///< Horizontal sizing policy (`Auto` -> `Stretch`, `Fit`, or explicit `dp`)
    AxisSize height{};                                           ///< Vertical sizing policy (`Auto` -> `Fit`, `Stretch`, or explicit `dp`)
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};          ///< Optional minimum width in logical dp
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};          ///< Optional maximum width in logical dp
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};         ///< Optional minimum height in logical dp
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};         ///< Optional maximum height in logical dp
    FieldStyle style{FieldStyle::Default};                       ///< Visual field presentation (Default, Filled, Borderless)
    UiVariant status{UiVariant::Default};                        ///< Validation / semantic accent status (Default, Success, Warning, Danger, Info)
    StateColor background{};                                     ///< Optional background fill override (`{}` = theme default, `StateColor::None()` = transparent)
    Border border{};                                             ///< Optional border width, color, and radius override

    // --- IDE & Code Intelligence Features ---
    bool showMinimap{false};                                     ///< Render syntax-colored code overview minimap on the right (alias for `scrollbarMode = EditorScrollbarMode::Minimap`)
    EditorScrollbarMode scrollbarMode{EditorScrollbarMode::Standard}; ///< Vertical scroll indicator mode (`Standard` scrollbar vs `Minimap` scrollable code preview)
    bool showStatusBar{false};                                   ///< Render bottom status bar (Ln/Col, Language, UTF-8, Debugger)
    bool showIndentGuides{true};                                 ///< Render vertical indentation guides every `tabSize` spaces
    bool showWhitespace{false};                                  ///< Render visible whitespace markers (spaces ·, tabs →, line endings ↵)
    bool codeFolding{false};                                     ///< Enable interactive block folding chevrons in the gutter
    bool autoCloseBrackets{true};                                ///< Automatically close (), [], {}, "", '' and smart-indent on Enter
    bool enableSearch{true};                                     ///< Enable interactive Ctrl+F / Ctrl+H / Ctrl+G Find & Replace bar
    FindBarMode findBarMode{FindBarMode::Auto};                  ///< Search bar presentation/lifecycle (`Auto` = inherit from `Zone`)
    FindBarPosition findBarPosition{FindBarPosition::Auto};      ///< Search bar spatial placement (`Auto` = inherit from `Zone`)
    bool highlightOccurrences{true};                             ///< Highlight all occurrences of word under cursor or selection
    bool matchBrackets{true};                                    ///< Highlight matching () [] {} brackets around the cursor

    // --- Debugger & Diagnostics Interface ---
    bool enableBreakpoints{false};                               ///< Enable gutter breakpoint toggling even if breakpoints == nullptr
    BreakpointPlacement breakpointPlacement{BreakpointPlacement::BeforeLineNumbers}; ///< Position of breakpoint/exec markers relative to line numbers
    keel::IndexListSink breakpoints{};                                 ///< Optional external 1-based breakpoint line numbers
    keel::usize executionLine{0};                                ///< Active debugger instruction pointer (1-based line, 0 = none)
    keel::ValueSink<keel::usize> executionLineBinding{};               ///< Optional bound external executionLine shifted automatically on edits
    bool showDebugToolbar{false};                                ///< Show floating debugger toolbar (Continue, Step Over/Into/Out, Stop)
    Alignment debugToolbarAlign{Alignment::Center};                      ///< Horizontal placement of floating debug toolbar (Start=Left, Center, End=Right)
    keel::Optional<UiSize> toolbarSize{keel::kNullOpt};          ///< Optional UiSize override for floating debug/search/action toolbars (nullopt = inherit editor size)
    keel::ArrayRef<CodeDiagnostic> diagnostics{};                ///< Inline compiler/linter diagnostics (wavy squiggles + tooltips)
    keel::ArrayRef<CodeInlineValue> inlineValues{};              ///< Live debugger inline variable values at end of lines
    keel::ArrayRef<CodeDebugVar> debugVariables{};               ///< Live variables for hover DataTip inspection over identifiers

    // --- Padding, Viewport Controller, Context Menu & Completions ---
    keel::Optional<Padding> padding{keel::kNullOpt};             ///< Optional inner text-viewport padding override
    keel::Optional<TextAreaController&> controller{keel::kNullOpt}; ///< Optional per-viewport controller (navigation, scroll, focus, completions, tab state)
    bool enableContextMenu{true};                                ///< Enable built-in localized right-click context menu
    keel::FunctionRef<void(MenuScope&)> contextMenu{};           ///< Optional callback appending custom entries to the right-click menu
    bool enableCompletions{true};                                ///< Enable `Ctrl+Space` completion trigger and caret completion popup
    bool enableGoToDefinition{false};                            ///< Enable `F12`, `Primary+Click` link underline, and "Go to Definition" context menu item
};

namespace detail {

class TextArea {
public:
    static TextAreaResponse Run(
        Context& ctx,
        keel::StringSink stringValue,
        keel::StringRef displayFallback,
        const TextAreaOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static TextAreaResponse RunDocument(
        Context& ctx,
        TextDocument& doc,
        const TextAreaOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static TextAreaResponse RunDocumentReadOnly(
        Context& ctx,
        const TextDocument& doc,
        const TextAreaOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static Vec2 Measure(
        keel::StringRef text,
        const TextAreaOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        keel::StringRef text,
        const TextAreaOptions& opts,
        UiSize size,
        ICanvas* canvas = nullptr
    );
    static Vec2 Measure(
        const TextDocument& doc,
        const TextAreaOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );

    /// Internal white-box query for reactive cache-trimming verification.
    [[nodiscard]] static bool HasActiveCaches(const Context& ctx, Id id) noexcept;
};

} // namespace detail

using CodeEditorOptions = TextAreaOptions;
using CodeEditorResponse = TextAreaResponse;

inline TextAreaResponse TextArea(
    Context& ui,
    TextDocument& doc,
    const TextAreaOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::TextArea::RunDocument(ui, doc, opts, loc);
}

inline TextAreaResponse TextArea(
    Context& ui,
    const TextDocument& doc,
    const TextAreaOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::TextArea::RunDocumentReadOnly(ui, doc, opts, loc);
}

template <keel::WritableString S>
TextAreaResponse TextArea(
    Context& ui,
    S& value,
    const TextAreaOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::TextArea::Run(ui, keel::StringSink(value), keel::StringRef{}, opts, loc);
}

inline TextAreaResponse TextArea(
    Context& ui,
    keel::StringRef value,
    const TextAreaOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::TextArea::Run(ui, nullptr, value, opts, loc);
}

inline CodeEditorResponse CodeEditor(
    Context& ui,
    TextDocument& doc,
    const CodeEditorOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return guikit::TextArea(ui, doc, opts, loc);
}

inline CodeEditorResponse CodeEditor(
    Context& ui,
    const TextDocument& doc,
    const CodeEditorOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return guikit::TextArea(ui, doc, opts, loc);
}

template <keel::WritableString S>
CodeEditorResponse CodeEditor(
    Context& ui,
    S& value,
    const CodeEditorOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return guikit::TextArea(ui, value, opts, loc);
}

inline CodeEditorResponse CodeEditor(
    Context& ui,
    keel::StringRef value,
    const CodeEditorOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    return guikit::TextArea(ui, value, opts, loc);
}

} // namespace guikit
