#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/input/input_types.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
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
#include "keel/string.h"

namespace guikit {

class MenuScope;

/// Semantic classification of a console log/transcript entry.
enum class ConsoleEntryKind : keel::u8 {
    Output  = 0, ///< Standard stdout / evaluation result (`palette.textPrimary`)
    Command = 1, ///< Echoed REPL command (`prompt` + syntax-highlighted code)
    Info    = 2, ///< Informational message (`UiVariant::Info`)
    Warning = 3, ///< Warning diagnostic (`UiVariant::Warning`)
    Error   = 4, ///< Error / stderr diagnostic (`UiVariant::Danger`)
    Muted   = 5  ///< Muted system note / interrupted execution (`palette.textSecondary`)
};

/// Bitmask constants for filtering visible `ConsoleEntryKind` categories in `ConsoleOptions::filterMask`.
inline constexpr keel::u8 kConsoleFilterOutput  = keel::u8(1u << 0u);
inline constexpr keel::u8 kConsoleFilterCommand = keel::u8(1u << 1u);
inline constexpr keel::u8 kConsoleFilterInfo    = keel::u8(1u << 2u);
inline constexpr keel::u8 kConsoleFilterWarning = keel::u8(1u << 3u);
inline constexpr keel::u8 kConsoleFilterError   = keel::u8(1u << 4u);
inline constexpr keel::u8 kConsoleFilterMuted   = keel::u8(1u << 5u);
inline constexpr keel::u8 kConsoleFilterAll     = keel::u8(0x3Fu);

/// Returns the filter bit corresponding to `kind`.
[[nodiscard]] constexpr keel::u8 ConsoleEntryFilterBit(ConsoleEntryKind kind) noexcept {
    return keel::as<keel::u8>(1u << keel::as<keel::u8>(kind));
}

/// Visual treatment for `Error` and `Warning` diagnostic blocks in `Console`.
enum class ConsoleDiagnosticStyle : keel::u8 {
    Callout  = 0, ///< Cohesive translucent row band + `2.5 dp` leading accent bar across multi-line blocks
    TextOnly = 1  ///< Pure WCAG-contrast semantic ink without background tint
};

/// Controls multi-line input and `Enter` / `Shift+Enter` submission behavior in `guikit::Console`.
enum class ConsoleMultilineMode : keel::u8 {
    Auto       = 0, ///< `Enter` continues on a new line while input is incomplete (`isInputComplete` or `syntax.IsIncompleteMultiline`), `Shift+Enter` always adds `\n`, `Primary+Enter` forces submit
    ShiftEnter = 1, ///< `Enter` always submits immediately, `Shift+Enter` inserts `\n`
    SingleLine = 2  ///< Strict single-line prompt (`Enter` always submits, newlines stripped from live input)
};

/// Controls how multi-line clipboard text (`Ctrl+V`) is handled in `guikit::Console`.
enum class ConsolePasteMode : keel::u8 {
    InsertBlock           = 0, ///< Insert full multi-line text into the live prompt without auto-executing (safe bracketed-paste UX)
    ExecuteCompleteBlocks = 1  ///< Split pasted text into syntactically complete multi-line commands (respecting continuations/blocks/brackets) and execute them sequentially, leaving any trailing fragment without `\n` in the prompt
};

/// Structured clickable source-file hyperlink span within a `ConsoleLine`
/// (byte offsets into `ConsoleLine::text`, or into the full `\n`-joined `text` passed to `ConsoleBuffer::AppendWithLocations`).
struct ConsoleLocationSpan {
    keel::u32 startCol{0u};   ///< 0-based byte offset within `text`
    keel::u32 length{0u};     ///< Byte length of the clickable label within `text`
    keel::String file{};      ///< Canonical target file path (or open buffer identifier)
    keel::u32 line{0u};       ///< 1-based target line number (`0` if unspecified)
    keel::u32 column{0u};     ///< 1-based target column number (`0` if unspecified)
    keel::String tooltip{};   ///< Optional hover tooltip override (auto-shows `file:line[:col]` when `file` is abbreviated in `text`)
};

/// Single logical line stored inside `ConsoleBuffer`.
struct ConsoleLine {
    keel::String text{};                                  ///< Line text (for `Command`, stores the command body)
    keel::String prompt{};                                ///< Prompt prefix for `Command` entries (e.g. `">> "`, `"K>> "`)
    keel::String prefix{};                                ///< Optional leading gutter/timestamp prefix (e.g. `"12:04:01.240"`)
    keel::Array<TextSpan> spans{};                        ///< Optional inline foreground color spans within `text` (ANSI SGR / custom)
    keel::Array<ConsoleLocationSpan> locations{};         ///< Optional structured clickable source-file hyperlink spans within `text`
    ConsoleEntryKind kind{ConsoleEntryKind::Output};      ///< Semantic category of this line
    UiVariant promptVariant{UiVariant::Primary};          ///< Semantic color variant for `prompt` when `kind == Command`
    keel::u32 groupId{0};                                 ///< Shared non-zero ID grouping multi-line diagnostic blocks
    bool openStream{false};                               ///< True when trailing stream line has not yet terminated with `\n`
};

/// Bounded `O(1)` ring-buffered transcript + REPL prompt/history/completion model for `guikit::Console`.
///
/// Decouples console data storage from immediate-mode UI rendering (analogous to `TextDocument` for `CodeEditor`).
/// Supports interactive REPL workflows (live prompt, history recall with prefix filtering, caret Tab-completion),
/// structured multi-span & ANSI SGR colored output, and read-only streaming log/build output viewers.
class ConsoleBuffer {
public:
    static constexpr keel::f32 kMinZoom = 0.50f;
    static constexpr keel::f32 kMaxZoom = 3.00f;
    static constexpr keel::f32 kZoomStep = 0.10f;

    ConsoleBuffer() = default;

    // ── Transcript Mutation ─────────────────────────────────────────────────

    /// Appends one or more `\n`-separated lines of `kind` as a cohesive entry block.
    void Append(keel::StringRef text, ConsoleEntryKind kind = ConsoleEntryKind::Output);

    void AppendOutput(keel::StringRef text)  { Append(text, ConsoleEntryKind::Output); }
    void AppendInfo(keel::StringRef text)    { Append(text, ConsoleEntryKind::Info); }
    void AppendWarning(keel::StringRef text) { Append(text, ConsoleEntryKind::Warning); }
    void AppendError(keel::StringRef text)   { Append(text, ConsoleEntryKind::Error); }
    void AppendMuted(keel::StringRef text)   { Append(text, ConsoleEntryKind::Muted); }

    /// Appends one or more `\n`-separated lines carrying a leading gutter/timestamp `prefix` (shown when `ConsoleOptions::showPrefixes` is true).
    void AppendWithPrefix(
        keel::StringRef prefix,
        keel::StringRef text,
        ConsoleEntryKind kind = ConsoleEntryKind::Output
    );

    /// Appends styled text with explicit per-token foreground `spans` (byte offsets into `text`; automatically sliced across `\n`).
    void AppendStyled(
        keel::StringRef text,
        keel::ArrayRef<TextSpan> spans,
        ConsoleEntryKind kind = ConsoleEntryKind::Output,
        keel::StringRef prefix = {}
    );

    /// Appends text with explicit clickable `ConsoleLocationSpan` hyperlinks (byte offsets into `text`; automatically sliced across `\n`).
    void AppendWithLocations(
        keel::StringRef text,
        keel::ArrayRef<ConsoleLocationSpan> locations,
        ConsoleEntryKind kind = ConsoleEntryKind::Output,
        keel::ArrayRef<TextSpan> spans = {},
        keel::StringRef prefix = {}
    );

    /// Appends text containing ANSI CSI SGR color escape sequences (`\x1b[...m`: 16-color, 256-color `38;5;N`, TrueColor `38;2;R;G;B`).
    void AppendAnsi(
        keel::StringRef ansiText,
        ConsoleEntryKind defaultKind = ConsoleEntryKind::Output,
        keel::StringRef prefix = {}
    );

    /// Appends an echoed REPL command (`prompt` + `code`, supporting multi-line code blocks).
    /// When `continuationPrompt` is empty, continuation lines are padded with spaces matching `prompt` width.
    void AppendCommand(
        keel::StringRef prompt,
        keel::StringRef code,
        UiVariant promptVariant = UiVariant::Primary,
        keel::StringRef prefix = {},
        keel::StringRef continuationPrompt = {}
    );

    /// Appends a raw streaming output chunk (supports partial lines without `\n`, `\r` in-place line overwrite,
    /// ANSI CSI SGR color sequences split across chunks, and automatic `"Warning:"` promotion).
    void AppendStream(
        keel::StringRef chunk,
        ConsoleEntryKind defaultKind = ConsoleEntryKind::Output
    );

    /// Clears all transcript lines in `O(1)` (preserving allocated ring capacity, command history, and live input).
    void Clear() noexcept;

    /// Resets transcript, history, completions, and live input.
    void Reset() noexcept;

    // ── Capacity & Transcript Queries (`O(1)` Ring Indexing) ────────────────

    void SetMaxLines(keel::usize maxLines);
    [[nodiscard]] keel::usize MaxLines() const noexcept { return m_maxLines; }

    [[nodiscard]] keel::usize LineCount() const noexcept { return m_count; }
    [[nodiscard]] bool Empty() const noexcept { return m_count == 0u; }
    [[nodiscard]] const ConsoleLine& Line(keel::usize index) const noexcept {
        KEEL_BOUNDS_ASSERT(index < m_count);
        return m_ring[(m_head + index) % m_ring.size()];
    }

    /// Monotonically increasing content revision (incremented on every append, stream update, trim, or clear).
    [[nodiscard]] keel::u64 Revision() const noexcept { return m_revision; }

    /// Cumulative number of trimmed leading lines (enables jitter-free selection & scroll adjustment on ring wrap).
    [[nodiscard]] keel::u64 BaseOrdinal() const noexcept { return m_baseOrdinal; }

    /// Exports all stored lines as a `\n`-joined plain-text transcript (`[prefix ] + [prompt] + text`).
    [[nodiscard]] keel::String ExportPlainText(bool includePrefixes = false) const;

    // ── Live REPL Input, History & Tab-Completion ───────────────────────────

    /// Sets the live prompt input buffer and clamps byte `cursorPos` to a valid UTF-8 boundary.
    void SetInput(keel::StringRef text, keel::usize cursorPos);
    void ClearInput() noexcept;

    [[nodiscard]] keel::StringRef Input() const noexcept { return m_input.as_ref(); }
    [[nodiscard]] keel::usize Cursor() const noexcept { return m_cursor; }
    [[nodiscard]] keel::u64 InputRevision() const noexcept { return m_inputRevision; }

    void SetMaxHistory(keel::usize maxEntries);
    [[nodiscard]] keel::usize MaxHistory() const noexcept { return m_maxHistory; }
    void PushHistory(keel::StringRef command);
    void ClearHistory() noexcept;
    [[nodiscard]] keel::ArrayRef<keel::String> History() const noexcept { return m_history.as_ref(); }

    /// Supplies Tab-completion candidates replacing `[replaceStartByte, replaceEndByte)` in `Input()`.
    /// - If `candidates.size() == 1`, immediately applies the single completion in place and requests focus.
    /// - If `candidates.size() > 1`, opens an interactive completion popup anchored at the live caret.
    void SetCompletions(
        keel::ArrayRef<keel::String> candidates,
        keel::usize replaceStartByte,
        keel::usize replaceEndByte
    );
    void SetCompletions(
        keel::ArrayRef<keel::StringRef> candidates,
        keel::usize replaceStartByte,
        keel::usize replaceEndByte
    );
    void ClearCompletions() noexcept;
    [[nodiscard]] bool HasCompletions() const noexcept { return !m_completions.empty(); }
    [[nodiscard]] keel::ArrayRef<keel::String> Completions() const noexcept { return m_completions.as_ref(); }

    // ── View Directives (Zoom, Scroll, Focus — Multi-View Safe Epochs) ──────

    void SetZoom(keel::f32 zoomFactor) noexcept;
    [[nodiscard]] keel::f32 Zoom() const noexcept { return m_zoom; }

    void ScrollToBottom() noexcept { ++m_scrollBottomEpoch; }
    void RequestFocus() noexcept { ++m_focusEpoch; }

    [[nodiscard]] keel::u64 ScrollToBottomEpoch() const noexcept { return m_scrollBottomEpoch; }
    [[nodiscard]] keel::u64 FocusEpoch() const noexcept { return m_focusEpoch; }
    [[nodiscard]] keel::u64 ClearEpoch() const noexcept { return m_clearEpoch; }

private:
    ConsoleLine& PushSlot();
    ConsoleLine& LineMut(keel::usize index) noexcept {
        return m_ring[(m_head + index) % m_ring.size()];
    }
    void CloseOpenStreamTail() noexcept;
    void ApplyCompletionCandidate(keel::StringRef candidate);
    friend struct ConsoleInternalAccess;

    keel::Array<ConsoleLine> m_ring{};
    keel::usize m_head{0u};
    keel::usize m_count{0u};
    keel::usize m_maxLines{5000u};
    keel::u64 m_revision{1u};
    keel::u64 m_baseOrdinal{0u};
    keel::u32 m_nextGroupId{1u};

    Color m_streamAnsiColor{};
    bool m_streamAnsiHasColor{false};
    bool m_streamAnsiBold{false};
    bool m_streamAnsiDim{false};
    keel::u8 m_streamEscLen{0u};
    char m_streamEscBuf[32]{};

    keel::String m_input{};
    keel::usize m_cursor{0u};
    keel::u64 m_inputRevision{1u};

    keel::Array<keel::String> m_history{};
    keel::usize m_maxHistory{250u};

    keel::Array<keel::String> m_completions{};
    keel::usize m_compReplaceStart{0u};
    keel::usize m_compReplaceEnd{0u};
    keel::u64 m_compRevision{0u};

    keel::f32 m_zoom{1.0f};
    keel::u64 m_scrollBottomEpoch{0u};
    keel::u64 m_focusEpoch{0u};
    keel::u64 m_clearEpoch{0u};
};

/// Declarative options for `guikit::Console`.
struct ConsoleOptions {
    // 1. Prompt, Syntax & Semantic Highlighting
    UiText prompt{">> "};                                                    ///< Live prompt prefix (`showPrompt && !readOnly`)
    UiText continuationPrompt{};                                             ///< Optional continuation-line prefix for multi-line prompts (empty = spaces matching `prompt` width)
    UiText emptyPlaceholder{};                                               ///< Optional placeholder when buffer is empty & prompt hidden
    UiVariant promptVariant{UiVariant::Primary};                             ///< Semantic color variant for active prompt (`Primary` or `Warning` for debug)
    SyntaxConfig syntax{SyntaxConfig::Plain()};                              ///< Declarative syntax highlighting for live prompt & `Command` entries
    keel::Optional<SyntaxPalette> syntaxPalette{keel::kNullOpt};             ///< Optional syntax color palette override (Monokai, Dracula, Solarized, etc.)
    SyntaxHighlighter syntaxHighlighter{nullptr};                            ///< Optional custom command/DSL syntax highlighter callback (overrides `syntax`)
    SyntaxHighlighter outputHighlighter{nullptr};                            ///< Optional zero-alloc visible-line highlighter for unspanned log/output lines
    ConsoleDiagnosticStyle diagnosticStyle{ConsoleDiagnosticStyle::Callout}; ///< Presentation of `Error` / `Warning` entries
    keel::u8 filterMask{kConsoleFilterAll};                                  ///< Bitmask of visible `ConsoleEntryKind` categories

    // 2. Interactive Capabilities & Extension Hooks
    bool readOnly{false};                                                    ///< Read-only log/output mode (hides live prompt)
    bool showPrompt{true};                                                   ///< Show live editable prompt at the bottom of the console
    bool showPrefixes{true};                                                 ///< Display `ConsoleLine::prefix` leading gutter/timestamps when present
    bool clickableLocations{true};                                           ///< Detect & underline clickable `file.ext:line[:col]` / `file.ext(line)` references
    bool busy{false};                                                        ///< Emits `interruptRequested` on `Ctrl+C` when no text is selected
    bool wordWrap{false};                                                    ///< Wrap long lines to viewport width instead of horizontal scrolling
    bool autoScroll{true};                                                   ///< Auto-follow newly appended output when scrolled to bottom
    bool enableZoom{true};                                                   ///< Enable `Ctrl+Wheel`, `Ctrl+=/-`, `Ctrl+0`, and `%` reset badge
    bool enableSearch{true};                                                 ///< Enable `Ctrl+F` inline search bar
    FindBarMode findBarMode{FindBarMode::Auto};                              ///< Search bar presentation/lifecycle (`Auto` = inherit from `Zone`)
    FindBarPosition findBarPosition{FindBarPosition::Auto};                  ///< Search bar spatial placement (`Auto` = inherit from `Zone`)
    bool enableContextMenu{true};                                            ///< Enable built-in right-click context menu
    bool autoEchoCommand{true};                                              ///< Automatically `AppendCommand` to `ConsoleBuffer` on `Enter`
    bool submitEmpty{false};                                                 ///< Emit `submitted = true` when `Enter` is pressed on an empty/whitespace line
    ConsoleMultilineMode multilineMode{ConsoleMultilineMode::Auto};          ///< Multi-line editing & `Enter` / `Shift+Enter` submission mode
    ConsolePasteMode pasteMode{ConsolePasteMode::InsertBlock};               ///< Multi-line clipboard paste behavior (`InsertBlock` vs `ExecuteCompleteBlocks`)
    keel::FunctionRef<bool(keel::StringRef)> isInputComplete{};              ///< Optional host completeness predicate for `Auto` / `ExecuteCompleteBlocks` (defaults to `!syntax.IsIncompleteMultiline(input)`)
    keel::Optional<CursorBlinkMode> cursorMode{keel::kNullOpt};              ///< Optional caret visibility/blink mode override
    keel::FunctionRef<void(MenuScope&)> contextMenu{};                       ///< Optional callback appending custom entries to the built-in right-click menu
    bool disabled{false};                                                    ///< Disables interaction

    // 3. Sizing, Framing, Typography & Surface Overrides
    UiText text{};                                                           ///< Optional font size / color override (defaults to `CodeMedium` scaled by `size`)
    UiSize size{UiSize::Sm};                                                 ///< Control & typography size preset (`Xs..Xl`)
    AxisSize width{SizeMode::Stretch};                                       ///< Horizontal sizing mode
    AxisSize height{SizeMode::Stretch};                                      ///< Vertical sizing mode
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};
    Vec2 intrinsicSize{360.0f, 180.0f};                                      ///< Fallback intrinsic dimensions when `Fit`-sized
    FieldStyle style{FieldStyle::Default};                                   ///< Frame presentation (`Default`, `Filled`, `Borderless`) via `FieldFrame`
    UiVariant status{UiVariant::Default};                                    ///< Semantic frame status accent (`Default`, `Success`, `Warning`, `Danger`, `Info`)
    keel::Optional<Padding> padding{keel::kNullOpt};                         ///< Optional content padding override (defaults to size-proportional metrics)
    StateColor background{};                                                 ///< Optional surface background override (defaults to `syntax.editorBg`)
    Border border{};                                                         ///< Optional frame border / radius override
    UiText tooltip{};                                                        ///< Optional hover tooltip
};

/// Immediate-mode frame response returned by `guikit::Console`.
/// (`Response::submitted` is `true` when the user submits a command via `Enter`.)
struct ConsoleResponse : Response {
    keel::StringRef submittedCommand{};   ///< Arena-allocated submitted command string (valid for current frame)
    bool completionRequested{false};      ///< True when `Tab` was pressed to request completions
    keel::StringRef completionInput{};    ///< Arena-allocated prompt text at the moment `Tab` was pressed
    keel::usize completionCursor{0u};     ///< Byte cursor position inside `completionInput`
    bool interruptRequested{false};       ///< True when `Ctrl+C` was pressed with no selection while `opts.busy` is true
    bool cleared{false};                  ///< True when the user selected `Clear` from the context menu
    bool inputChanged{false};             ///< True when the live prompt buffer was modified this frame
    bool locationClicked{false};          ///< True when the user clicked a `file:line[:col]` diagnostic location
    keel::StringRef clickedFile{};        ///< Arena-allocated file path from the clicked location
    keel::u32 clickedLine{0u};            ///< 1-based line number from the clicked location
    keel::u32 clickedColumn{0u};          ///< 1-based column number from the clicked location (`0` if omitted)
    bool searchOpen{false};               ///< True when the inline `Ctrl+F` search bar is open
    keel::usize searchMatchCount{0u};     ///< Number of active `Ctrl+F` matches (`0` when closed or unmatched)
    keel::f32 scrollX{0.0f};              ///< Current horizontal scroll offset (dp)
    keel::f32 scrollY{0.0f};              ///< Current vertical scroll offset (dp)
    keel::f32 maxScrollY{0.0f};           ///< Maximum vertical scroll offset (dp)
    keel::f32 zoom{1.0f};                 ///< Active zoom factor (`[0.5, 3.0]`)
    Rect zoomBadgeRect{};                 ///< Screen-space bounds of the floating `%` zoom reset badge (empty at `100%`)
};

namespace detail {

class Console {
public:
    static ConsoleResponse Run(
        Context& ctx,
        ConsoleBuffer& buffer,
        const ConsoleOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );

    static ConsoleResponse RunReadOnly(
        Context& ctx,
        const ConsoleBuffer& buffer,
        const ConsoleOptions& opts = {},
        keel::CallSite loc = keel::CallSite::current()
    );
};

} // namespace detail

/// Interactive or read-only universal Console / REPL / Log viewer backed by `ConsoleBuffer`.
inline ConsoleResponse Console(
    Context& ui,
    ConsoleBuffer& buffer,
    const ConsoleOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Console::Run(ui, buffer, opts, loc);
}

/// Read-only Console / Log viewer overload accepting a `const ConsoleBuffer&`.
inline ConsoleResponse Console(
    Context& ui,
    const ConsoleBuffer& buffer,
    const ConsoleOptions& opts = {},
    keel::CallSite loc = keel::CallSite::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Console::RunReadOnly(ui, buffer, opts, loc);
}

} // namespace guikit
