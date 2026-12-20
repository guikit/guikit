#pragma once

#include "guikit/core/i18n.hpp"
#include "guikit/fields/text_area.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/style/field_frame.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/overlays/context_menu.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/function_ref.h"
#include "keel/math.h"
#include "keel/memory.h"
#include "keel/number.h"
#include "keel/small_array.h"
#include "keel/static_array.h"
#include "keel/string.h"
#include "keel/utf8.h"

namespace guikit {

namespace detail {

struct TextAreaLogicalLine {
    keel::usize startOffset{0};
    keel::usize length{0};
};

struct TextAreaVisualLine {
    keel::usize logicalLine{0};
    keel::usize startOffset{0}; ///< Global byte offset in text
    keel::usize startCol{0};    ///< Column byte offset within logical line
    keel::usize length{0};      ///< Byte length of this visual sub-line
    bool isFirstSubLine{true};
};

struct TextAreaFoldRegion {
    keel::usize startLine{0}; ///< 0-based start line index
    keel::usize endLine{0};   ///< 0-based inclusive end line index
};

enum class TextAreaOverlayTarget : keel::u8 {
    None    = 0,
    Find    = 1,
    Replace = 2,
    GoTo    = 3
};

struct TextAreaSearchMatch {
    keel::usize startOffset{0};
    keel::usize endOffset{0};
    keel::usize logicalLine{0};
    keel::usize startCol{0};
    keel::usize endCol{0};
};

/// Persistent interactive state for TextArea / CodeEditor.
struct TextAreaState {
    static constexpr keel::usize kSearchRulerBuckets = 512u;

    keel::f64 scrollX{0.0};
    keel::f64 scrollY{0.0};
    keel::f32 zoom{1.0f};
    keel::f32 lastOptsZoom{1.0f};
    keel::f32 prevAppliedZoom{1.0f};
    keel::usize cursor{0};
    keel::usize anchor{0};
    keel::usize selectionStart{0};
    keel::usize selectionEnd{0};
    keel::Optional<keel::usize> preferredColumn{keel::kNullOpt};
    keel::usize prevCursor{0};
    keel::usize prevTextSize{0};
    keel::usize prevLineCount{0};
    keel::u64 lastDocRevision{0};
    const TextDocument* lastDocPtr{nullptr};
    bool draggingText{false};
    bool draggingWord{false};
    keel::usize wordDragStart{0};
    keel::usize wordDragEnd{0};
    bool draggingVThumb{false};
    bool draggingHThumb{false};
    bool draggingMinimap{false};
    bool draggingDebugToolbar{false};
    bool draggingResizeCorner{false};
    keel::f32 dragGrabOffset{0.0f};
    keel::f32 userResizedHeight{0.0f};
    keel::f32 resizeStartMouseY{0.0f};
    keel::f32 resizeStartBoxH{0.0f};
    keel::f32 debugToolbarGrabOffset{0.0f};
    keel::f32 debugToolbarRatio{-1.0f};
    Alignment lastDebugToolbarAlign{Alignment::Center};
    keel::f64 lastClickTime{-10.0};
    Vec2 lastClickPos{-1000.0f, -1000.0f};
    keel::i32 clickCount{0};
    keel::f64 copyFeedbackUntil{-1.0};

    // Find & Replace / Go to Line state
    bool searchOpen{false};
    bool replaceOpen{false};
    bool gotoOpen{false};
    TextAreaOverlayTarget pendingOverlayFocus{TextAreaOverlayTarget::None};
    TextAreaOverlayTarget lastOverlayInput{TextAreaOverlayTarget::Find};
    bool syncFindEditBuffer{false};
    bool syncReplaceEditBuffer{false};
    bool syncGoToEditBuffer{false};
    Id lastOverlayPanelId{Id::Null()};
    Id lastFindInputId{Id::Null()};
    Id lastReplaceInputId{Id::Null()};
    Id lastGoToInputId{Id::Null()};
    keel::String searchQuery{};
    keel::String replaceQuery{};
    keel::String gotoQuery{};
    bool matchCase{false};
    bool wholeWord{false};
    keel::usize activeMatchIdx{0};
    keel::usize searchMatchCount{0};
    UiStrings strings{};
    bool searchMatchesCapped{false};

    // Code folding & debugger state
    keel::Array<keel::usize> foldedLines{};         ///< 0-based start line indices of folded blocks
    keel::Array<keel::usize> internalBreakpoints{}; ///< 1-based breakpoint lines when opts.breakpoints == nullptr
    keel::usize prevExecutionLine{0};

    // Controller binding & seen epochs
    const TextAreaController* lastControllerPtr{nullptr};
    keel::u64 seenNavEpoch{0u};
    keel::u64 seenRevealEpoch{0u};
    keel::u64 seenScrollEpoch{0u};
    keel::u64 seenFocusEpoch{0u};
    keel::u64 seenZoomEpoch{0u};
    keel::u64 seenFoldEpoch{0u};
    keel::u64 seenOverlayEpoch{0u};
    keel::u64 seenCompRev{0u};

    // Caret Autocomplete Popup state
    keel::usize compSelectedIdx{0u};
    keel::i32 compHoveredIdx{-1};
    keel::f32 compScrollY{0.0f};
    Rect lastCompPopupRect{};
    Rect lastCompContentRect{};
    keel::f32 lastCompRowH{24.0f};
    keel::f32 lastMaxCompScroll{0.0f};
    bool wasCompPopupOpen{false};

    // Line-shift & statement-anchor tracking state (flat StringRef mode with markers)
    bool baselineInitialized{false};
    keel::String prevDocumentText{};
    keel::Array<keel::usize> baselineToCurrentLine{};
    keel::Array<keel::String> baselineSignatures{};
    keel::Array<CodeInlineValue> resolvedInlineValues{};
    keel::Array<CodeDiagnostic> resolvedDiagnostics{};

    // Cached line / fold / visual layout / width / search / wrap buffers
    keel::u64 cachedDocHash{0};
    keel::usize cachedDocSize{keel::as<keel::usize>(-1)};
    keel::usize cachedMaxLineBytes{0};
    bool cachedPureAsciiNoTabs{true};
    bool cachedFoldEnabled{false};
    keel::u64 cachedFoldSyntaxHash{0};
    keel::Array<TextAreaLogicalLine> cachedLogicalLines{};
    keel::Array<TextAreaFoldRegion> cachedFoldRegions{};
    keel::Array<TextAreaVisualLine> scratchVisualLines{};
    keel::u64 cachedExactWrapKey{0};

    // Cached max horizontal width
    keel::u64 cachedMaxLineWKey{0};
    keel::f64 cachedMaxLineW{0.0};

    // Cached streaming search results & bucketed overview ruler
    keel::u64 cachedSearchKey{0};
    keel::Array<TextAreaSearchMatch> cachedSearchMatches{};
    keel::StaticArray<keel::u8, kSearchRulerBuckets> cachedSearchRulerBuckets{};

    // Cached analytic word-wrap prefix sums (for 1M+ lines & 10MB single lines)
    keel::u64 cachedAnalyticWrapKey{0};
    keel::usize cachedAnalyticWrapCols{0};
    keel::usize cachedAnalyticTotalRows{0};
    keel::Array<keel::usize> cachedWrapSmallLinePrefix{};
    keel::Array<keel::usize> cachedWrapChunkPrefix{};

    // Checkpointed multiline block-comment lexer state (1 byte per 256 lines)
    keel::u64 cachedLexerConfigKey{0};
    keel::u64 cachedLexerDocKey{0};
    keel::Array<keel::u8> lexerCheckpoints{};
    keel::usize lexerValidCheckpoints{0};

    // Windowed code-folding cache for huge (>50k lines) files
    keel::usize cachedFoldWindowBucket{keel::as<keel::usize>(-1)};
    keel::Array<TextAreaFoldRegion> preservedFoldedRegions{};

    void TrimInactiveCaches() noexcept {
        baselineInitialized = false;
        prevDocumentText = {};
        baselineToCurrentLine = {};
        baselineSignatures = {};
        resolvedInlineValues = {};
        resolvedDiagnostics = {};
        cachedDocHash = 0;
        cachedDocSize = keel::as<keel::usize>(-1);
        cachedMaxLineBytes = 0;
        cachedPureAsciiNoTabs = true;
        cachedFoldSyntaxHash = 0;
        cachedLogicalLines = {};
        cachedFoldRegions = {};
        scratchVisualLines = {};
        cachedExactWrapKey = 0;
        cachedMaxLineWKey = 0;
        cachedMaxLineW = 0.0;
        cachedSearchKey = 0;
        cachedSearchMatches = {};
        cachedSearchRulerBuckets = {};
        cachedAnalyticWrapKey = 0;
        cachedAnalyticWrapCols = 0;
        cachedAnalyticTotalRows = 0;
        cachedWrapSmallLinePrefix = {};
        cachedWrapChunkPrefix = {};
        cachedLexerConfigKey = 0;
        cachedLexerDocKey = 0;
        lexerCheckpoints = {};
        lexerValidCheckpoints = 0;
        cachedFoldWindowBucket = keel::as<keel::usize>(-1);
        preservedFoldedRegions = {};
    }
};

/// Internal runtime state allocated in frame arena for TextArea nodes.
struct TextAreaData {
    TextAreaOptions opts{};
    TextDocument* mutDocument{nullptr};
    const TextDocument* document{nullptr}; ///< Non-owning pointer when backed by TextDocument (zero-copy!)
    TextAreaState* state{nullptr};
    Context* ctx{nullptr};
    Id id{Id::Null()};
    bool effectiveDisabled{false};
    bool hadLayoutBounds{false};
    keel::StringRef text{};
    keel::usize cursor{0};
    keel::usize selectionStart{0};
    keel::usize selectionEnd{0};
    bool cursorVisible{true};
    keel::f32 cursorWidth{1.8f};
    keel::f64 scrollX{0.0};
    keel::f64 scrollY{0.0};
    keel::f32 zoom{1.0f};
    bool copyHovered{false};
    bool copyFeedbackActive{false};
    bool searchBtnHovered{false};
    bool zoomBadgeHovered{false};
    bool vThumbHovered{false};
    bool vThumbDragging{false};
    bool hThumbHovered{false};
    bool hThumbDragging{false};
    bool minimapHovered{false};
    bool minimapSliderHovered{false};
    bool minimapDragging{false};
    bool debugToolbarDragging{false};
    keel::f32 debugToolbarRatio{-1.0f};

    // Search & Replace overlay snapshot
    bool searchOpen{false};
    bool replaceOpen{false};
    bool gotoOpen{false};
    keel::StringRef searchQuery{};
    keel::StringRef replaceQuery{};
    keel::StringRef gotoQuery{};
    bool matchCase{false};
    bool wholeWord{false};
    keel::usize activeMatchIdx{0};
    keel::usize searchMatchCount{0};
    UiStrings strings{};
    bool searchMatchesCapped{false};

    // Precomputed layout / folding / search / debugger snapshots
    keel::ArrayRef<keel::usize> foldedLines{};
    keel::ArrayRef<keel::usize> breakpoints{};
    keel::ArrayRef<TextAreaLogicalLine> precomputedLogicalLines{};
    keel::ArrayRef<TextAreaFoldRegion> precomputedFoldRegions{};
    keel::ArrayRef<TextAreaVisualLine> precomputedVisualLines{};
    keel::ArrayRef<TextAreaSearchMatch> precomputedSearchMatches{};
    keel::ArrayRef<keel::u8> searchRulerBuckets{};
    keel::ArrayRef<keel::usize> precomputedWrapSmallLinePrefix{};
    keel::ArrayRef<keel::usize> precomputedWrapChunkPrefix{};
    keel::usize precomputedWrapCols{0};
    keel::usize precomputedTotalVisualRows{0};
    keel::usize cachedMaxLineBytes{0};
    bool cachedPureAsciiNoTabs{true};
    keel::f64 precomputedMaxLineW{0.0};
    bool hasPrecomputedMaxLineW{false};
    bool initialInBlockComment{false};
    bool hasInitialBlockComment{false};
    keel::usize initialBlockCommentLine{0};
    keel::i32 hoveredGutterLine{-1};
    keel::i32 hoveredFoldLine{-1};
    keel::i32 hoveredDebugBtn{-1};
    keel::StringRef hoveredWord{};
    keel::usize hoveredWordLine{0};
    keel::usize hoveredWordCol{0};
    bool hasCtrlHoverLink{false};
    keel::usize ctrlHoverLine{0};
    keel::usize ctrlHoverStartCol{0};
    keel::usize ctrlHoverLen{0};
    bool resizeCornerHovered{false};
    bool resizeCornerDragging{false};
    keel::f32 userResizedHeight{0.0f};
};

} // namespace detail

struct TextAreaControllerAccess {
    using NavKind = TextAreaController::NavKind;
    using OverlayCmd = TextAreaController::OverlayCmd;

    [[nodiscard]] static bool HasSnapshot(const TextAreaController& c) noexcept { return c.m_hasSnapshot; }
    static void RestoreSnapshot(const TextAreaController& c, detail::TextAreaState& st) {
        st.cursor = c.m_cursor;
        st.anchor = c.m_anchor;
        st.selectionStart = keel::min(c.m_cursor, c.m_anchor);
        st.selectionEnd = keel::max(c.m_cursor, c.m_anchor);
        st.prevCursor = c.m_cursor;
        st.scrollX = c.m_scrollX;
        st.scrollY = c.m_scrollY;
        if (c.m_hasExplicitZoom) {
            st.zoom = c.m_zoom;
        }
        st.foldedLines.clear();
        for (keel::usize fl : c.m_foldedLines) {
            st.foldedLines.push_back(fl);
        }
        st.seenNavEpoch = c.m_savedNavEpoch;
        st.seenRevealEpoch = c.m_savedRevealEpoch;
        st.seenScrollEpoch = c.m_savedScrollEpoch;
        st.seenFocusEpoch = c.m_savedFocusEpoch;
        st.seenZoomEpoch = c.m_savedZoomEpoch;
        st.seenFoldEpoch = c.m_savedFoldEpoch;
        st.seenOverlayEpoch = c.m_savedOverlayEpoch;
    }
    static void SaveSnapshot(
        TextAreaController& c,
        const detail::TextAreaState& st,
        keel::usize cursorLine1,
        keel::usize cursorCol1,
        keel::f64 maxScrollY
    ) {
        c.m_hasSnapshot = true;
        c.m_cursor = st.cursor;
        c.m_anchor = st.anchor;
        c.m_cursorLine = cursorLine1;
        c.m_cursorColumn = cursorCol1;
        c.m_scrollX = st.scrollX;
        c.m_scrollY = st.scrollY;
        c.m_maxScrollY = maxScrollY;
        c.m_zoom = st.zoom;
        c.m_searchOpen = st.searchOpen;
        c.m_foldedLines.clear();
        for (keel::usize fl : st.foldedLines) {
            c.m_foldedLines.push_back(fl);
        }
        c.m_savedNavEpoch = st.seenNavEpoch;
        c.m_savedRevealEpoch = st.seenRevealEpoch;
        c.m_savedScrollEpoch = st.seenScrollEpoch;
        c.m_savedFocusEpoch = st.seenFocusEpoch;
        c.m_savedZoomEpoch = st.seenZoomEpoch;
        c.m_savedFoldEpoch = st.seenFoldEpoch;
        c.m_savedOverlayEpoch = st.seenOverlayEpoch;
    }

    [[nodiscard]] static keel::u64 NavEpoch(const TextAreaController& c) noexcept { return c.m_navEpoch; }
    [[nodiscard]] static NavKind GetNavKind(const TextAreaController& c) noexcept { return c.m_navKind; }
    [[nodiscard]] static keel::usize NavLine1(const TextAreaController& c) noexcept { return c.m_navLine1; }
    [[nodiscard]] static keel::usize NavCol1(const TextAreaController& c) noexcept { return c.m_navCol1; }
    [[nodiscard]] static keel::usize NavAnchorByte(const TextAreaController& c) noexcept { return c.m_navAnchorByte; }
    [[nodiscard]] static keel::usize NavCursorByte(const TextAreaController& c) noexcept { return c.m_navCursorByte; }

    [[nodiscard]] static keel::u64 RevealEpoch(const TextAreaController& c) noexcept { return c.m_revealEpoch; }
    [[nodiscard]] static keel::usize RevealLine1(const TextAreaController& c) noexcept { return c.m_revealLine1; }
    [[nodiscard]] static bool RevealCenter(const TextAreaController& c) noexcept { return c.m_revealCenter; }

    [[nodiscard]] static keel::u64 ScrollEpoch(const TextAreaController& c) noexcept { return c.m_scrollEpoch; }
    [[nodiscard]] static keel::f64 ReqScrollX(const TextAreaController& c) noexcept { return c.m_reqScrollX; }
    [[nodiscard]] static keel::f64 ReqScrollY(const TextAreaController& c) noexcept { return c.m_reqScrollY; }
    [[nodiscard]] static bool ReqScrollBottom(const TextAreaController& c) noexcept { return c.m_scrollBottom; }

    [[nodiscard]] static keel::u64 FocusEpoch(const TextAreaController& c) noexcept { return c.m_focusEpoch; }
    [[nodiscard]] static keel::u64 ZoomEpoch(const TextAreaController& c) noexcept { return c.m_zoomEpoch; }
    [[nodiscard]] static keel::u64 FoldEpoch(const TextAreaController& c) noexcept { return c.m_foldEpoch; }
    [[nodiscard]] static keel::ArrayRef<keel::usize> ReqFoldedLines(const TextAreaController& c) noexcept { return c.m_foldedLines.as_ref(); }

    [[nodiscard]] static keel::u64 OverlayEpoch(const TextAreaController& c) noexcept { return c.m_overlayEpoch; }
    [[nodiscard]] static OverlayCmd GetOverlayCmd(const TextAreaController& c) noexcept { return c.m_overlayCmd; }
    [[nodiscard]] static keel::StringRef OverlayQuery(const TextAreaController& c) noexcept { return c.m_overlayQuery.as_ref(); }
    [[nodiscard]] static keel::StringRef OverlayReplace(const TextAreaController& c) noexcept { return c.m_overlayReplace.as_ref(); }

    [[nodiscard]] static keel::u64 CompRevision(const TextAreaController& c) noexcept { return c.m_compRevision; }
    [[nodiscard]] static keel::usize CompReplaceStart(const TextAreaController& c) noexcept { return c.m_compReplaceStart; }
    [[nodiscard]] static keel::usize CompReplaceEnd(const TextAreaController& c) noexcept { return c.m_compReplaceEnd; }
};

using detail::TextAreaLogicalLine;
using detail::TextAreaVisualLine;
using detail::TextAreaFoldRegion;
using detail::TextAreaSearchMatch;
using detail::TextAreaState;
using detail::TextAreaData;
} // namespace guikit

namespace guikit::detail::ta_impl {

inline constexpr keel::usize kExactWrapMaxLines = 4096u;
inline constexpr keel::usize kExactWrapMaxLineBytes = 16384u;
inline constexpr keel::usize kAnalyticWrapChunkLines = 32u;
inline constexpr keel::usize kLongLineFastThresholdBytes = 1024u;
inline constexpr keel::usize kMaxSyntaxLineBytes = 20000u;
inline constexpr keel::usize kMaxStoredSearchMatches = 100000u;
inline constexpr keel::usize kLexerCheckpointStride = 256u;
inline constexpr keel::usize kWindowedFoldThresholdLines = 50000u;
inline constexpr keel::usize kWindowedFoldRadiusLines = 512u;
inline constexpr keel::usize kWindowedFoldBucketLines = 256u;

inline bool IsIdentStart(char c) noexcept {
    return keel::is_ascii_alpha(c) || c == '_';
}

inline bool IsIdentChar(char c) noexcept {
    return keel::is_ascii_alnum(c) || c == '_';
}

inline char ToLowerAscii(char c) noexcept {
    return keel::to_ascii_lower(c);
}

[[nodiscard]] bool IsBuiltInSortedTokenList(keel::ArrayRef<keel::StringRef> list) noexcept;
[[nodiscard]] bool ContainsToken(
    keel::ArrayRef<keel::StringRef> list,
    keel::StringRef token,
    bool caseInsensitive = false
) noexcept;

using LogicalLine = TextAreaLogicalLine;
using VisualLine = TextAreaVisualLine;
using FoldRegion = TextAreaFoldRegion;
using SearchMatch = TextAreaSearchMatch;

/// Zero-overhead read facade unifying Piece-Tree TextDocument and flat StringRef+LogicalLine[] buffers.
struct TextSourceView {
    const TextDocument* doc{nullptr};
    keel::StringRef flatText{};
    keel::ArrayRef<LogicalLine> flatLines{};
    keel::usize flatMaxLineBytes{0};
    bool flatPureAsciiNoTabs{true};

    [[nodiscard]] static TextSourceView FromDocument(const TextDocument& d) noexcept {
        TextSourceView v{};
        v.doc = &d;
        return v;
    }

    [[nodiscard]] static TextSourceView FromFlat(
        keel::StringRef text,
        keel::ArrayRef<LogicalLine> lines,
        keel::usize maxLineBytes,
        bool pureAsciiNoTabs
    ) noexcept {
        TextSourceView v{};
        v.flatText = text;
        v.flatLines = lines;
        v.flatMaxLineBytes = maxLineBytes;
        v.flatPureAsciiNoTabs = pureAsciiNoTabs;
        return v;
    }

    [[nodiscard]] bool IsDocument() const noexcept { return doc != nullptr; }
    [[nodiscard]] bool Empty() const noexcept { return ByteLength() == 0u; }
    [[nodiscard]] keel::usize ByteLength() const noexcept {
        return doc ? doc->ByteLength() : flatText.size();
    }
    [[nodiscard]] keel::usize LineCount() const noexcept {
        return doc ? doc->LineCount() : keel::max<keel::usize>(1u, flatLines.size());
    }
    [[nodiscard]] keel::usize MaxLineByteLength() const noexcept {
        return doc ? doc->MaxLineByteLength() : flatMaxLineBytes;
    }
    [[nodiscard]] bool IsPureAsciiNoTabs() const noexcept {
        return doc ? doc->IsPureAsciiNoTabs() : flatPureAsciiNoTabs;
    }

    [[nodiscard]] TextLineRange LineByteRange(keel::usize line) const noexcept;
    [[nodiscard]] TextLineCol OffsetToLineCol(keel::usize byteOffset) const noexcept;
    [[nodiscard]] keel::usize LineColToOffset(keel::usize line, keel::usize colBytes) const noexcept;
    [[nodiscard]] char ByteAt(keel::usize byteOffset) const noexcept;
    [[nodiscard]] bool RangeIsPureAsciiNoTabs(keel::usize byteOffset, keel::usize byteLen) const noexcept;
    [[nodiscard]] keel::usize SnapToUtf8Boundary(keel::usize byteOffset) const noexcept;

    /// Returns a zero-copy view for flat buffers, or reads at most `maxBytes` into `scratch` for TextDocument.
    [[nodiscard]] keel::StringRef ReadSliceRef(
        keel::usize byteOffset,
        keel::usize maxBytes,
        keel::String& scratch
    ) const;

    /// Returns a zero-copy line slice for flat buffers, or reads at most `maxBytes` into `scratch` for TextDocument.
    [[nodiscard]] keel::StringRef ReadLineSliceRef(
        keel::usize line,
        keel::usize colByteStart,
        keel::usize maxBytes,
        keel::String& scratch
    ) const;

    void ForEachChunkInRange(
        keel::usize byteOffset,
        keel::usize byteLen,
        keel::FunctionRef<bool(keel::StringRef)> visitor
    ) const;
};

struct EditorFontMetrics {
    keel::f32 fontSize{13.0f};
    keel::f32 glyphBoxH{18.0f};
    keel::f32 lineHeight{21.0f};
    keel::f32 textOffsetY{1.5f};
    keel::f32 spaceAdvance{7.8f};
    keel::f32 monoCharAdvance{7.8f};
    keel::f32 tabAdvance{31.2f};
    keel::f32 digitAdvance{7.8f};
};

struct SearchOverlayRects {
    Rect panelRect{};
    Rect toggleReplaceBtn{};
    Rect findInputRect{};
    Rect caseBtnRect{};
    Rect wordBtnRect{};
    Rect countRect{};
    Rect prevBtnRect{};
    Rect nextBtnRect{};
    Rect closeBtnRect{};
    Rect replaceInputRect{};
    Rect replaceOneBtnRect{};
    Rect replaceAllBtnRect{};
};

struct DebugToolbarRects {
    Rect panelRect{};
    Rect gripRect{};
    keel::f32 minBarX{0.0f};
    keel::f32 maxBarX{0.0f};
    keel::StaticArray<Rect, 6> btnRects{}; ///< Continue, StepOver, StepInto, StepOut, Restart, Stop
};

/// Single source of truth for horizontal gutter columns (all X coordinates relative to `innerBounds.x`).
struct GutterGeometry {
    keel::f32 bpColX{0.0f};
    keel::f32 bpColWidth{0.0f};
    keel::f32 numColX{0.0f};
    keel::f32 numColWidth{0.0f};
    keel::f32 foldColX{0.0f};
    keel::f32 foldColWidth{0.0f};
    keel::f32 totalWidth{0.0f};
};

[[nodiscard]] GutterGeometry ComputeGutterGeometry(
    const TextAreaOptions& opts,
    const EditorFontMetrics& metrics,
    keel::usize lineCount,
    keel::f32 effZoom
) noexcept;

struct EditorLayoutRects {
    Rect editorBox{};
    Rect fullInner{};
    keel::f32 frameInset{1.0f};
    Rect innerBounds{};
    Rect statusBarRect{};
    Rect gutterRect{};
    GutterGeometry gutter{};
    Rect minimapRect{};
    Rect minimapSliderRect{};
    keel::usize minimapStartVis{0u};
    keel::usize minimapMaxLines{0u};
    keel::f32 minimapEffH{0.0f};
    Rect textCanvasRect{};
    Rect textViewport{};
    Rect vTrackRect{};
    Rect vThumbRect{};
    Rect vStartBtnRect{};
    Rect vEndBtnRect{};
    bool vHasButtons{false};
    Rect hTrackRect{};
    Rect hThumbRect{};
    Rect hStartBtnRect{};
    Rect hEndBtnRect{};
    bool hHasButtons{false};
    Rect copyBtnRect{};
    Rect searchBtnRect{};
    Rect zoomBtnRect{};
    SearchOverlayRects searchOverlay{};
    DebugToolbarRects debugToolbar{};
    UiSize toolbarSize{UiSize::Sm};
    EditorFontMetrics metrics{};
    keel::f32 fontSize{13.0f};
    keel::f32 glyphBoxH{18.0f};
    keel::f32 lineHeight{18.0f};
    keel::f32 gutterWidth{0.0f};
    keel::f32 bpColWidth{0.0f};
    keel::f32 foldColWidth{0.0f};
    keel::f32 minimapWidth{0.0f};
    keel::f32 statusBarHeight{0.0f};
    keel::f64 maxScrollY{0.0};
    keel::f64 maxScrollX{0.0};
    keel::f64 totalContentH{0.0};
    keel::f64 maxLineW{0.0};
    keel::usize totalVisualRows{1};
    bool needVScroll{false};
    bool needHScroll{false};
    bool hasMinimap{false};
};

/// Merged non-overlapping hidden line interval produced by active collapsed folds.
struct HiddenFoldSpan {
    keel::usize hideStart{0};    ///< First hidden 0-based logical line (inclusive)
    keel::usize hideEnd{0};      ///< Last hidden 0-based logical line (inclusive)
    keel::usize hiddenBefore{0}; ///< Cumulative hidden lines strictly before this span
};

/// 2D horizontal window inside a visual row for O(visibleCols) rendering & hit-testing on huge single lines.
struct HorizontalWindow {
    keel::usize colByteStart{0};  ///< Start byte offset relative to visual row start
    keel::usize colByteLen{0};    ///< Byte length of visible slice
    keel::f64 startXOffset{0.0};  ///< Pixel X offset of colByteStart from visual row origin
    bool fastMonospaceAscii{false};
};

/// Scalable Logical<->Visual row projection supporting Identity, Folded (O(log F)),
/// ExactWrap (normal files), AnalyticSmallWrap (10MB single lines), and AnalyticChunkWrap (1M wrapped lines).
struct TextViewProjection {
    enum class Mode : keel::u8 {
        Identity = 0,
        Folded = 1,
        ExactWrap = 2,
        AnalyticSmallWrap = 3,
        AnalyticChunkWrap = 4
    };

    Mode mode{Mode::Identity};
    TextSourceView source{};
    keel::usize totalVisualRows{1};
    keel::usize wrapCols{80};
    keel::SmallArray<HiddenFoldSpan, 16> hiddenSpans{};
    keel::ArrayRef<VisualLine> exactVisualLines{};
    keel::ArrayRef<keel::usize> smallLinePrefix{};
    keel::ArrayRef<keel::usize> chunkPrefix{};

    void BuildHiddenSpans(
        keel::ArrayRef<FoldRegion> foldRegions,
        keel::ArrayRef<keel::usize> foldedLines
    ) noexcept;

    [[nodiscard]] bool IsLineHidden(keel::usize logicalLine) const noexcept;
    [[nodiscard]] keel::usize LineWrapRowCount(keel::usize logicalLine) const noexcept;
    [[nodiscard]] VisualLine VisualRowAt(keel::usize visualRowIdx) const noexcept;
    [[nodiscard]] keel::usize OffsetToVisualRow(keel::usize byteOffset) const noexcept;
    [[nodiscard]] keel::usize LogicalLineToVisualRow(keel::usize logicalLine) const noexcept;
};

/// Builds/updates a TextViewProjection (reusing caches in `state` when available).
void PrepareTextViewProjection(
    const TextSourceView& source,
    bool wordWrap,
    keel::f32 wrapWidth,
    const EditorFontMetrics& metrics,
    FontStyle textStyle,
    ICanvas* canvas,
    keel::ArrayRef<FoldRegion> foldRegions,
    keel::ArrayRef<keel::usize> foldedLines,
    keel::u8 tabSize,
    keel::u64 docCacheKey,
    TextAreaState* state,
    TextViewProjection& outProj,
    keel::Array<VisualLine>* fallbackExactBuf = nullptr,
    keel::Array<keel::usize>* fallbackSmallPrefix = nullptr,
    keel::Array<keel::usize>* fallbackChunkPrefix = nullptr
);

/// Initializes a read-only TextViewProjection in Render from precomputed TextAreaData caches (0 allocs in steady state).
void AttachRenderProjection(
    const TextSourceView& source,
    const TextAreaOptions& opts,
    keel::f32 wrapWidth,
    const EditorFontMetrics& metrics,
    FontStyle textStyle,
    ICanvas* canvas,
    keel::ArrayRef<FoldRegion> foldRegions,
    keel::ArrayRef<keel::usize> foldedLines,
    const TextAreaData* extData,
    TextViewProjection& outProj,
    keel::Array<VisualLine>& fallbackExactBuf,
    keel::Array<keel::usize>& fallbackSmallPrefix,
    keel::Array<keel::usize>& fallbackChunkPrefix
);

[[nodiscard]] HorizontalWindow ComputeHorizontalWindow(
    const TextSourceView& source,
    const VisualLine& vl,
    const EditorFontMetrics& metrics,
    bool monospace,
    keel::f64 scrollX,
    keel::f32 viewportW
) noexcept;

[[nodiscard]] keel::f64 MeasureColumnXInVisualRow(
    const TextSourceView& source,
    const VisualLine& vl,
    keel::usize colInSub,
    const EditorFontMetrics& metrics,
    FontStyle style,
    ICanvas* canvas,
    keel::u8 tabSize,
    keel::String& scratch
) noexcept;

[[nodiscard]] keel::usize HitTestVisualRowX(
    const TextSourceView& source,
    const VisualLine& vl,
    keel::f64 localX,
    const EditorFontMetrics& metrics,
    FontStyle style,
    ICanvas* canvas,
    keel::u8 tabSize,
    keel::String& scratch
) noexcept;

bool ContainsSizeT(keel::ArrayRef<keel::usize> list, keel::usize val) noexcept;
void SortSizeT(keel::MutArrayRef<keel::usize> arr) noexcept;
[[nodiscard]] keel::u64 HashFoldedLines(keel::ArrayRef<keel::usize> foldedLines) noexcept;
void StringEraseSpan(keel::String& s, keel::usize pos, keel::usize len);
void StringInsertSpan(keel::String& s, keel::usize pos, keel::StringRef ins);

keel::f32 MeasureChunkNoTabs(
    ICanvas* canvas,
    keel::StringRef chunk,
    keel::f32 fontSize,
    FontStyle style
) noexcept;

keel::f32 MeasureSegmentWidth(
    ICanvas* canvas,
    keel::StringRef seg,
    keel::f32 fontSize,
    FontStyle style,
    keel::u8 tabSize = 4
) noexcept;

keel::usize HitTestColumnInLine(
    ICanvas* canvas,
    keel::StringRef lineSub,
    keel::f32 localX,
    keel::f32 fontSize,
    FontStyle style,
    keel::u8 tabSize = 4
) noexcept;

void SortFoldRegions(keel::MutArrayRef<FoldRegion> arr) noexcept;
void SplitLogicalLines(
    keel::StringRef text,
    keel::Array<LogicalLine>& outLines,
    keel::usize* outMaxLineBytes = nullptr,
    bool* outPureAsciiNoTabs = nullptr
);
void ComputeFoldRegions(
    const TextSourceView& source,
    const SyntaxConfig* synCfg,
    keel::Array<FoldRegion>& outRegions,
    keel::usize startLine = 0u,
    keel::usize endLineExclusive = keel::as<keel::usize>(-1),
    keel::ArrayRef<FoldRegion> preservedRegions = {}
);

/// Invalidates cached lexer checkpoints strictly at/after `dirtyLine` (O(1)).
void InvalidateLexerCheckpointsFromLine(TextAreaState& state, keel::usize dirtyLine) noexcept;

/// Resolves exact multiline block-comment state entering `targetLine` using O(1)-amortized checkpoints
/// (1 byte per 256 lines = ~4 KB for 1M lines) with lazy zero-copy streaming fill.
[[nodiscard]] bool ResolveBlockCommentStateAtLine(
    const TextSourceView& source,
    const SyntaxConfig& cfg,
    keel::usize targetLine,
    keel::u64 docKey,
    TextAreaState* state
);
const FoldRegion* FindFoldRegionStartingAt(keel::ArrayRef<FoldRegion> regions, keel::usize lineIdx) noexcept;
bool IsLineFoldedStart(keel::ArrayRef<keel::usize> foldedLines, keel::usize lineIdx) noexcept;
bool IsLineHiddenByFold(
    keel::ArrayRef<FoldRegion> regions,
    keel::ArrayRef<keel::usize> foldedLines,
    keel::usize lineIdx
) noexcept;

void BuildVisualLines(
    const TextSourceView& source,
    bool wordWrap,
    keel::f32 wrapWidth,
    keel::f32 fontSize,
    FontStyle style,
    ICanvas* canvas,
    keel::Array<VisualLine>& outVisual,
    keel::ArrayRef<FoldRegion> foldRegions,
    keel::ArrayRef<keel::usize> foldedLines,
    keel::u8 tabSize = 4
);

void FindAllSearchMatches(
    const TextSourceView& source,
    keel::StringRef query,
    bool matchCase,
    bool wholeWord,
    keel::Array<SearchMatch>& outMatches,
    keel::MutArrayRef<keel::u8> outRulerBuckets,
    bool& outCapped,
    keel::usize maxMatches = kMaxStoredSearchMatches
);

[[nodiscard]] keel::usize FindFirstSearchMatchAtOrAfter(
    keel::ArrayRef<SearchMatch> matches,
    keel::usize byteOffset
) noexcept;

bool FindMatchingBracketPair(
    const TextSourceView& source,
    keel::usize cursorOffset,
    keel::usize& outOpenOffset,
    keel::usize& outCloseOffset
) noexcept;

keel::StringRef ExtractWordAtOffset(
    const TextSourceView& source,
    keel::usize offset,
    keel::String& scratch,
    keel::usize* outStartOffset = nullptr
) noexcept;

keel::StringRef ExtractCodeWithoutLineComment(keel::StringRef rawLine, keel::StringRef lineCommentPrefix) noexcept;
bool HasCodeBeforeOffsetOnLine(keel::StringRef docText, const LogicalLine& ll, keel::usize cursorOffset) noexcept;
keel::usize ResolveTrackedCodeLine(
    keel::StringRef docText,
    keel::ArrayRef<LogicalLine> logicalLines,
    keel::usize requestedLine1,
    keel::StringRef explicitAnchor,
    keel::ArrayRef<keel::usize> baselineToCurrentLine,
    keel::ArrayRef<keel::String> baselineSignatures,
    keel::StringRef lineCommentPrefix
) noexcept;

EditorFontMetrics ResolveEditorFontMetrics(
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 baseFontSize,
    keel::f32 effZoom,
    FontStyle style,
    keel::u8 tabSize = 4
) noexcept;

[[nodiscard]] Padding ResolveEditorPadding(const TextAreaOptions& opts, const ComponentMetrics& cm) noexcept;

[[nodiscard]] keel::usize ResolveAutoHeightVisualLineCount(
    const TextSourceView& source,
    const TextAreaOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 effZoom,
    keel::f32 availableWidth
);

Vec2 MeasureEditorBoxFromStats(
    keel::usize lineCount,
    keel::usize maxLineBytes,
    const TextAreaOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 effZoom,
    keel::f32 availableWidth = 0.0f
) noexcept;

Vec2 MeasureEditorBox(
    keel::StringRef text,
    const TextAreaOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 effZoom,
    keel::f32 availableWidth = 0.0f
);

EditorLayoutRects ComputeEditorLayout(
    Rect bounds,
    const TextSourceView& source,
    const TextAreaOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 effZoom,
    keel::f64 scrollX,
    keel::f64 scrollY,
    bool copyFeedbackActive,
    bool searchOpen,
    bool replaceOpen,
    bool gotoOpen,
    keel::ArrayRef<FoldRegion> foldRegions,
    keel::ArrayRef<keel::usize> foldedLines,
    keel::u64 docCacheKey,
    TextAreaState* state,
    const TextAreaData* renderData,
    TextViewProjection& outProj,
    keel::Array<VisualLine>& fallbackExactBuf,
    keel::Array<keel::usize>& fallbackSmallPrefix,
    keel::Array<keel::usize>& fallbackChunkPrefix,
    keel::f32 debugToolbarRatio = -1.0f,
    const UiStrings* uiStrings = nullptr
);

/// Processes queued text input and keyboard commands directly against a TextDocument in O(log P).
/// Returns true if the document text was mutated during this frame.
bool HandleTextDocumentInput(
    Context& ctx,
    Id id,
    TextDocument& doc,
    TextAreaState& state,
    const TextAreaOptions& opts,
    const TextViewProjection& proj,
    bool& outLostFocus
);

/// Resolves the 0-based `[outStartCol, outEndCol)` byte span of `diag` on 1-based `line1Based`
/// exclusively through `syntaxCfg`'s unified tokenizer (`FindCodeEndOffset` / `TokenBoundsAt`).
[[nodiscard]] inline bool ResolveDiagnosticLineColumns(
    const CodeDiagnostic& diag,
    keel::usize line1Based,
    keel::StringRef lineText,
    const SyntaxConfig& syntaxCfg,
    bool inBlockCommentEnteringLine,
    keel::usize& outStartCol,
    keel::usize& outEndCol
) noexcept {
    if (diag.line == 0u) {
        return false;
    }
    const keel::usize effEndLine = (diag.endLine >= diag.line) ? diag.endLine : diag.line;
    if (line1Based < diag.line || line1Based > effEndLine) {
        return false;
    }

    keel::usize firstNonWs = 0u;
    while (firstNonWs < lineText.size() && keel::is_ascii_blank(lineText[firstNonWs])) {
        ++firstNonWs;
    }
    const keel::usize codeEnd = syntaxCfg.FindCodeEndOffset(lineText, inBlockCommentEnteringLine);

    if (effEndLine == diag.line) {
        if (diag.endCol > diag.startCol) {
            outStartCol = keel::min<keel::usize>(diag.startCol, lineText.size());
            outEndCol = keel::min<keel::usize>(diag.endCol, lineText.size());
            return true;
        }
        if (diag.hasColumn || diag.startCol > 0u) {
            const keel::usize clampedCol = keel::min<keel::usize>(diag.startCol, lineText.size());
            const keel::Utf8ByteRange tok = syntaxCfg.TokenBoundsAt(lineText, clampedCol, inBlockCommentEnteringLine);
            outStartCol = tok.start;
            outEndCol = (tok.end > tok.start)
                ? tok.end
                : ((tok.start < lineText.size()) ? keel::utf8_next_boundary(lineText, tok.start) : tok.start);
            return true;
        }
        outStartCol = firstNonWs;
        outEndCol = (codeEnd > firstNonWs) ? codeEnd : lineText.size();
        return outEndCol > outStartCol || lineText.empty();
    }

    if (line1Based == diag.line) {
        outStartCol = (diag.hasColumn || diag.startCol > 0u)
            ? keel::min<keel::usize>(diag.startCol, lineText.size())
            : firstNonWs;
        outEndCol = (codeEnd > outStartCol) ? codeEnd : lineText.size();
        return outEndCol > outStartCol;
    }
    if (line1Based == effEndLine) {
        if (diag.endCol > 0u) {
            outEndCol = keel::min<keel::usize>(diag.endCol, lineText.size());
            outStartCol = (firstNonWs < outEndCol) ? firstNonWs : 0u;
        } else {
            outStartCol = firstNonWs;
            outEndCol = codeEnd;
        }
        return outEndCol > outStartCol;
    }
    outStartCol = firstNonWs;
    outEndCol = codeEnd;
    return outEndCol > outStartCol;
}

void RenderTextArea(
    ICanvas& canvas,
    Rect bounds,
    keel::StringRef text,
    const TextAreaOptions& opts,
    UiSize size,
    bool hovered,
    bool focused,
    keel::usize cursor,
    bool disabled,
    bool cursorVisible,
    keel::f32 scrollY,
    const UiTheme& theme,
    const TextAreaData* extData = nullptr
);

} // namespace guikit::detail::ta_impl
