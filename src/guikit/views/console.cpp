#include "guikit/views/console.hpp"

#include "guikit/backend/i_canvas.hpp"
#include "guikit/core/internal_aliases.hpp"
#include "guikit/core/scrollbar.hpp"
#include "guikit/core/text_util.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/overlays/context_menu.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/small_array.h"

namespace guikit {

namespace {

inline constexpr keel::f32 kConsolePadX = 10.0f;
inline constexpr keel::f32 kConsolePadY = 8.0f;
inline constexpr keel::usize kWidestSampleCount = 12u;
inline constexpr keel::usize kMaxVisibleCompletions = 8u;

[[nodiscard]] bool IsUtf8Cont(char ch) noexcept {
    return (keel::as<keel::u8>(ch) & keel::u8(0xC0u)) == keel::u8(0x80u);
}

[[nodiscard]] keel::usize ClampUtf8Pos(keel::StringRef s, keel::usize pos) noexcept {
    keel::usize p = keel::min(pos, s.size());
    while (p > 0u && p < s.size() && IsUtf8Cont(s[p])) {
        --p;
    }
    return p;
}

[[nodiscard]] keel::usize PrevUtf8Pos(keel::StringRef s, keel::usize pos) noexcept {
    if (pos == 0u) return 0u;
    keel::usize p = keel::min(pos, s.size()) - 1u;
    while (p > 0u && IsUtf8Cont(s[p])) {
        --p;
    }
    return p;
}

[[nodiscard]] keel::usize NextUtf8Pos(keel::StringRef s, keel::usize pos) noexcept {
    if (pos >= s.size()) return s.size();
    keel::usize p = pos + 1u;
    while (p < s.size() && IsUtf8Cont(s[p])) {
        ++p;
    }
    return p;
}

[[nodiscard]] bool IsConsoleWordChar(char ch) noexcept {
    return (ch >= 'a' && ch <= 'z') ||
           (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') ||
           ch == '_' ||
           keel::as<keel::u8>(ch) >= keel::u8(0x80u);
}

[[nodiscard]] keel::usize PrevWordPos(keel::StringRef s, keel::usize pos) noexcept {
    keel::usize p = keel::min(pos, s.size());
    while (p > 0u && !IsConsoleWordChar(s[PrevUtf8Pos(s, p)])) {
        p = PrevUtf8Pos(s, p);
    }
    while (p > 0u && IsConsoleWordChar(s[PrevUtf8Pos(s, p)])) {
        p = PrevUtf8Pos(s, p);
    }
    return p;
}

[[nodiscard]] keel::usize NextWordPos(keel::StringRef s, keel::usize pos) noexcept {
    keel::usize p = keel::min(pos, s.size());
    while (p < s.size() && IsConsoleWordChar(s[p])) {
        p = NextUtf8Pos(s, p);
    }
    while (p < s.size() && !IsConsoleWordChar(s[p])) {
        p = NextUtf8Pos(s, p);
    }
    return p;
}

[[nodiscard]] char ToLowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? keel::as<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] bool StartsWithIgnoreCase(keel::StringRef hay, keel::StringRef needle) noexcept {
    if (needle.size() > hay.size()) return false;
    for (keel::usize i = 0u; i < needle.size(); ++i) {
        if (ToLowerAscii(hay[i]) != ToLowerAscii(needle[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] keel::usize FindIgnoreCase(keel::StringRef hay, keel::StringRef needle, keel::usize fromPos) noexcept {
    if (needle.empty() || fromPos + needle.size() > hay.size()) {
        return keel::StringRef::npos;
    }
    const keel::usize last = hay.size() - needle.size();
    for (keel::usize i = fromPos; i <= last; ++i) {
        bool match = true;
        for (keel::usize j = 0u; j < needle.size(); ++j) {
            if (ToLowerAscii(hay[i + j]) != ToLowerAscii(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return i;
        }
    }
    return keel::StringRef::npos;
}

[[nodiscard]] keel::f32 MeasureMonoWidth(
    ICanvas* canvas,
    keel::StringRef text,
    keel::f32 fontSize
) noexcept {
    if (text.empty()) return 0.0f;
    if (canvas != nullptr) {
        return canvas->MeasureTextStyled(text, fontSize, FontStyle::Monospace).x;
    }
    return keel::as<keel::f32>(text.size()) * fontSize * kMonospaceCharAdvanceRatio;
}

[[nodiscard]] keel::f32 MeasureUiWidth(
    ICanvas* canvas,
    keel::StringRef text,
    keel::f32 fontSize
) noexcept {
    if (text.empty()) return 0.0f;
    if (canvas != nullptr) {
        return canvas->MeasureDefaultText(text, fontSize).x;
    }
    return keel::as<keel::f32>(text.size()) * fontSize * kDefaultCharAdvanceRatio;
}

[[nodiscard]] keel::usize HitTestMonoCol(
    ICanvas* canvas,
    keel::StringRef line,
    keel::f32 localX,
    keel::f32 fontSize
) noexcept {
    if (localX <= 0.0f || line.empty()) {
        return 0u;
    }
    const keel::f32 totalW = MeasureMonoWidth(canvas, line, fontSize);
    if (localX >= totalW) {
        return line.size();
    }
    keel::usize lo = 0u;
    keel::usize hi = line.size();
    keel::f32 wLo = 0.0f;
    keel::f32 wHi = totalW;
    while (lo < hi) {
        const keel::usize nextLo = NextUtf8Pos(line, lo);
        if (nextLo >= hi) {
            return (localX < (wLo + wHi) * 0.5f) ? lo : hi;
        }
        keel::usize mid = ClampUtf8Pos(line, lo + (hi - lo) / 2u);
        if (mid <= lo) {
            mid = nextLo;
        }
        const keel::f32 wMid = MeasureMonoWidth(canvas, line.substr(0u, mid), fontSize);
        if (localX < wMid) {
            hi = mid;
            wHi = wMid;
        } else {
            lo = mid;
            wLo = wMid;
        }
    }
    return lo;
}

[[nodiscard]] keel::usize FitWrappedPrefix(
    ICanvas* canvas,
    keel::StringRef tail,
    keel::f32 maxWidth,
    keel::f32 fontSize
) noexcept {
    if (tail.empty()) {
        return 0u;
    }
    if (MeasureMonoWidth(canvas, tail, fontSize) <= maxWidth) {
        return tail.size();
    }
    keel::usize lo = NextUtf8Pos(tail, 0u);
    keel::usize hi = tail.size();
    while (lo < hi) {
        const keel::usize nextLo = NextUtf8Pos(tail, lo);
        if (nextLo >= hi) {
            break;
        }
        keel::usize mid = ClampUtf8Pos(tail, lo + (hi - lo) / 2u);
        if (mid <= lo) {
            mid = nextLo;
        }
        if (MeasureMonoWidth(canvas, tail.substr(0u, mid), fontSize) <= maxWidth) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

void DrawHighlightedCodeSlice(
    ICanvas& canvas,
    keel::StringRef fullCode,
    keel::usize sliceStart,
    keel::usize sliceLen,
    keel::usize lineIdx,
    keel::f32 startX,
    keel::f32 y,
    keel::f32 lineHeight,
    keel::f32 fontSize,
    const SyntaxConfig& syntax,
    const UiTheme& theme,
    Color surfaceBg,
    Color fallbackColor,
    keel::Array<TextSpan>& spans
) {
    if (fullCode.empty() || sliceLen == 0u || sliceStart >= fullCode.size()) return;
    const keel::usize sliceEnd = keel::min(fullCode.size(), sliceStart + sliceLen);
    const keel::StringRef visibleSlice = fullCode.substr(sliceStart, sliceEnd - sliceStart);
    spans.clear();
    if (syntax.enabled) {
        syntax.HighlightLine(fullCode, lineIdx, spans, theme);
    }
    if (spans.empty()) {
        const keel::f32 w = MeasureMonoWidth(&canvas, visibleSlice, fontSize);
        canvas.DrawTextBoxStyled(
            visibleSlice,
            Rect(startX, y, keel::max(1.0f, w + 4.0f), lineHeight),
            fontSize,
            fallbackColor,
            FontStyle::Monospace,
            0.0f,
            0.5f
        );
        return;
    }

    auto drawPiece = [&](keel::usize segStart, keel::usize segLen, Color color) {
        if (segLen == 0u) return;
        const keel::StringRef seg = fullCode.substr(segStart, segLen);
        const keel::f32 x = startX + MeasureMonoWidth(&canvas, fullCode.substr(sliceStart, segStart - sliceStart), fontSize);
        const keel::f32 w = MeasureMonoWidth(&canvas, seg, fontSize);
        const Color readable = theme.EnsureReadableInk(color, surfaceBg);
        canvas.DrawTextBoxStyled(
            seg,
            Rect(x, y, keel::max(1.0f, w + 2.0f), lineHeight),
            fontSize,
            readable,
            FontStyle::Monospace,
            0.0f,
            0.5f
        );
    };

    keel::usize curCol = sliceStart;
    for (keel::usize s = 0u; s < spans.size(); ++s) {
        const TextSpan& sp = spans[s];
        const keel::usize spStart = keel::min<keel::usize>(sp.startCol, fullCode.size());
        const keel::usize spEnd = keel::min<keel::usize>(spStart + sp.length, fullCode.size());
        if (spEnd <= curCol) continue;
        if (spStart >= sliceEnd) break;
        const keel::usize clipStart = keel::max(spStart, curCol);
        const keel::usize clipEnd = keel::min(spEnd, sliceEnd);
        if (clipStart > curCol) {
            drawPiece(curCol, clipStart - curCol, fallbackColor);
        }
        if (clipEnd > clipStart) {
            drawPiece(clipStart, clipEnd - clipStart, sp.color);
            curCol = clipEnd;
        }
        if (curCol >= sliceEnd) break;
    }
    if (curCol < sliceEnd) {
        drawPiece(curCol, sliceEnd - curCol, fallbackColor);
    }
}

void DrawHighlightedCodeRange(
    ICanvas& canvas,
    keel::StringRef text,
    keel::usize lineIdx,
    keel::f32 startX,
    keel::f32 y,
    keel::f32 lineHeight,
    keel::f32 fontSize,
    const SyntaxConfig& syntax,
    const UiTheme& theme,
    Color surfaceBg,
    Color fallbackColor,
    keel::Array<TextSpan>& spans
) {
    DrawHighlightedCodeSlice(
        canvas, text, 0u, text.size(), lineIdx, startX, y, lineHeight, fontSize, syntax, theme, surfaceBg, fallbackColor, spans
    );
}

} // namespace

// ============================================================================
// ConsoleBuffer Implementation
// ============================================================================

struct ConsoleInternalAccess {
    static keel::u64 CompletionRevision(const ConsoleBuffer& buf) noexcept { return buf.m_compRevision; }
    static keel::usize ReplaceStart(const ConsoleBuffer& buf) noexcept { return buf.m_compReplaceStart; }
    static keel::usize ReplaceEnd(const ConsoleBuffer& buf) noexcept { return buf.m_compReplaceEnd; }
    static void AcceptCompletion(ConsoleBuffer& buf, keel::usize idx) {
        if (idx < buf.m_completions.size()) {
            const keel::String choice = buf.m_completions[idx].clone();
            buf.ApplyCompletionCandidate(choice.as_ref());
        }
        buf.ClearCompletions();
    }
    static void MutateInputRaw(ConsoleBuffer& buf, keel::String next, keel::usize cursor) noexcept {
        buf.m_input = keel::move(next);
        buf.m_cursor = ClampUtf8Pos(buf.m_input.as_ref(), cursor);
        ++buf.m_inputRevision;
    }
};

void ConsoleBuffer::TrimIfNeeded() {
    if (m_maxLines == 0u) {
        m_maxLines = 1u;
    }
    if (m_lines.size() <= m_maxLines) {
        return;
    }
    const keel::usize excess = m_lines.size() - m_maxLines;
    const keel::usize keep = m_maxLines;
    for (keel::usize i = 0u; i < keep; ++i) {
        m_lines[i] = keel::move(m_lines[i + excess]);
    }
    m_lines.resize(keep);
    m_baseOrdinal += excess;
}

void ConsoleBuffer::Append(keel::StringRef text, ConsoleEntryKind kind) {
    if (!m_lines.empty()) {
        m_lines.back().openStream = false;
    }
    keel::u32 gid = 0u;
    if (kind == ConsoleEntryKind::Error || kind == ConsoleEntryKind::Warning || kind == ConsoleEntryKind::Info) {
        gid = m_nextGroupId++;
        if (m_nextGroupId == 0u) {
            m_nextGroupId = 1u;
        }
    }

    if (text.empty()) {
        ConsoleLine line{};
        line.kind = kind;
        line.groupId = gid;
        m_lines.push_back(keel::move(line));
        TrimIfNeeded();
        ++m_revision;
        return;
    }

    keel::usize start = 0u;
    for (keel::usize i = 0u; i < text.size(); ++i) {
        if (text[i] == '\n') {
            keel::usize len = i - start;
            if (len > 0u && text[start + len - 1u] == '\r') {
                --len;
            }
            ConsoleLine line{};
            line.text = keel::String::from(text.substr(start, len));
            line.kind = kind;
            line.groupId = gid;
            m_lines.push_back(keel::move(line));
            start = i + 1u;
        }
    }
    if (start < text.size()) {
        keel::usize len = text.size() - start;
        if (len > 0u && text[start + len - 1u] == '\r') {
            --len;
        }
        ConsoleLine line{};
        line.text = keel::String::from(text.substr(start, len));
        line.kind = kind;
        line.groupId = gid;
        m_lines.push_back(keel::move(line));
    }

    TrimIfNeeded();
    ++m_revision;
}

void ConsoleBuffer::AppendCommand(
    keel::StringRef prompt,
    keel::StringRef code,
    UiVariant promptVariant
) {
    if (!m_lines.empty()) {
        m_lines.back().openStream = false;
    }

    keel::String contIndent;
    for (keel::usize i = 0u; i < prompt.size(); ++i) {
        contIndent.push_back(' ');
    }

    bool first = true;
    keel::usize start = 0u;
    auto pushCmdLine = [&](keel::StringRef slice) {
        ConsoleLine line{};
        line.text = keel::String::from(slice);
        line.prompt = first ? keel::String::from(prompt) : contIndent.clone();
        line.kind = ConsoleEntryKind::Command;
        line.promptVariant = promptVariant;
        m_lines.push_back(keel::move(line));
        first = false;
    };

    if (code.empty()) {
        pushCmdLine({});
    } else {
        for (keel::usize i = 0u; i < code.size(); ++i) {
            if (code[i] == '\n') {
                keel::usize len = i - start;
                if (len > 0u && code[start + len - 1u] == '\r') {
                    --len;
                }
                pushCmdLine(code.substr(start, len));
                start = i + 1u;
            }
        }
        if (start < code.size()) {
            keel::usize len = code.size() - start;
            if (len > 0u && code[start + len - 1u] == '\r') {
                --len;
            }
            pushCmdLine(code.substr(start, len));
        }
    }

    TrimIfNeeded();
    ++m_revision;
}

void ConsoleBuffer::AppendStream(keel::StringRef chunk, ConsoleEntryKind defaultKind) {
    if (chunk.empty()) {
        return;
    }

    auto classifyStreamLine = [this, defaultKind](ConsoleLine& ln) {
        if (defaultKind == ConsoleEntryKind::Output &&
            StartsWithIgnoreCase(ln.text.as_ref(), "warning:")) {
            ln.kind = ConsoleEntryKind::Warning;
            if (ln.groupId == 0u) {
                ln.groupId = m_nextGroupId++;
                if (m_nextGroupId == 0u) m_nextGroupId = 1u;
            }
        }
    };

    auto ensureOpenTail = [&]() -> ConsoleLine& {
        if (m_lines.empty() || !m_lines.back().openStream || m_lines.back().kind == ConsoleEntryKind::Command) {
            ConsoleLine ln{};
            ln.kind = defaultKind;
            ln.openStream = true;
            m_lines.push_back(keel::move(ln));
        }
        return m_lines.back();
    };

    keel::usize i = 0u;
    while (i < chunk.size()) {
        const char ch = chunk[i];
        if (ch == '\r') {
            if (i + 1u < chunk.size() && chunk[i + 1u] == '\n') {
                ConsoleLine& cur = ensureOpenTail();
                classifyStreamLine(cur);
                cur.openStream = false;
                i += 2u;
            } else {
                // Standalone `\r`: reset current stream line in place (progress bar overwrite)
                ConsoleLine& cur = ensureOpenTail();
                cur.text.clear();
                ++i;
            }
        } else if (ch == '\n') {
            ConsoleLine& cur = ensureOpenTail();
            classifyStreamLine(cur);
            cur.openStream = false;
            ++i;
        } else {
            keel::usize runEnd = i + 1u;
            while (runEnd < chunk.size() && chunk[runEnd] != '\n' && chunk[runEnd] != '\r') {
                ++runEnd;
            }
            ConsoleLine& cur = ensureOpenTail();
            cur.text.append(chunk.substr(i, runEnd - i));
            classifyStreamLine(cur);
            i = runEnd;
        }
    }

    TrimIfNeeded();
    ++m_revision;
}

void ConsoleBuffer::Clear() noexcept {
    m_lines.clear();
    ++m_revision;
}

void ConsoleBuffer::Reset() noexcept {
    m_lines.clear();
    m_baseOrdinal = 0u;
    ++m_revision;
    m_input.clear();
    m_cursor = 0u;
    ++m_inputRevision;
    m_history.clear();
    ClearCompletions();
}

void ConsoleBuffer::SetMaxLines(keel::usize maxLines) {
    m_maxLines = keel::max<keel::usize>(1u, maxLines);
    if (m_lines.size() > m_maxLines) {
        TrimIfNeeded();
        ++m_revision;
    }
}

keel::String ConsoleBuffer::ExportPlainText() const {
    keel::String out;
    for (keel::usize i = 0u; i < m_lines.size(); ++i) {
        if (i > 0u) {
            out.push_back('\n');
        }
        if (!m_lines[i].prompt.empty()) {
            out.append(m_lines[i].prompt.as_ref());
        }
        out.append(m_lines[i].text.as_ref());
    }
    return out;
}

void ConsoleBuffer::SetInput(keel::StringRef text, keel::usize cursorPos) {
    m_input = keel::String::from(text);
    m_cursor = ClampUtf8Pos(m_input.as_ref(), cursorPos);
    ++m_inputRevision;
}

void ConsoleBuffer::ClearInput() noexcept {
    if (!m_input.empty() || m_cursor != 0u) {
        m_input.clear();
        m_cursor = 0u;
        ++m_inputRevision;
    }
}

void ConsoleBuffer::SetMaxHistory(keel::usize maxEntries) {
    m_maxHistory = keel::max<keel::usize>(1u, maxEntries);
    if (m_history.size() > m_maxHistory) {
        const keel::usize excess = m_history.size() - m_maxHistory;
        for (keel::usize i = 0u; i < m_maxHistory; ++i) {
            m_history[i] = keel::move(m_history[i + excess]);
        }
        m_history.resize(m_maxHistory);
    }
}

void ConsoleBuffer::PushHistory(keel::StringRef command) {
    bool nonBlank = false;
    for (keel::usize i = 0u; i < command.size(); ++i) {
        const char ch = command[i];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            nonBlank = true;
            break;
        }
    }
    if (!nonBlank) {
        return;
    }
    if (!m_history.empty() && m_history.back().as_ref() == command) {
        return;
    }
    if (m_history.size() >= m_maxHistory) {
        for (keel::usize i = 1u; i < m_history.size(); ++i) {
            m_history[i - 1u] = keel::move(m_history[i]);
        }
        m_history.back() = keel::String::from(command);
        return;
    }
    m_history.push_back(keel::String::from(command));
}

void ConsoleBuffer::ClearHistory() noexcept {
    m_history.clear();
}

void ConsoleBuffer::ApplyCompletionCandidate(keel::StringRef candidate) {
    const keel::usize start = ClampUtf8Pos(m_input.as_ref(), m_compReplaceStart);
    const keel::usize end = keel::max(start, ClampUtf8Pos(m_input.as_ref(), m_compReplaceEnd));
    keel::String next = keel::String::from(m_input.as_ref().substr(0u, start));
    next.append(candidate);
    next.append(m_input.as_ref().substr(end));
    m_input = keel::move(next);
    m_cursor = start + candidate.size();
    ++m_inputRevision;
    ++m_focusEpoch;
}

void ConsoleBuffer::SetCompletions(
    keel::ArrayRef<keel::String> candidates,
    keel::usize replaceStartByte,
    keel::usize replaceEndByte
) {
    m_compReplaceStart = ClampUtf8Pos(m_input.as_ref(), replaceStartByte);
    m_compReplaceEnd = keel::max(m_compReplaceStart, ClampUtf8Pos(m_input.as_ref(), replaceEndByte));
    m_completions.clear();
    if (candidates.empty()) {
        ++m_compRevision;
        return;
    }
    if (candidates.size() == 1u) {
        ApplyCompletionCandidate(candidates[0u].as_ref());
        ++m_compRevision;
        return;
    }
    m_completions.reserve(candidates.size());
    for (keel::usize i = 0u; i < candidates.size(); ++i) {
        m_completions.push_back(candidates[i].clone());
    }
    ++m_compRevision;
    ++m_focusEpoch;
}

void ConsoleBuffer::SetCompletions(
    keel::ArrayRef<keel::StringRef> candidates,
    keel::usize replaceStartByte,
    keel::usize replaceEndByte
) {
    m_compReplaceStart = ClampUtf8Pos(m_input.as_ref(), replaceStartByte);
    m_compReplaceEnd = keel::max(m_compReplaceStart, ClampUtf8Pos(m_input.as_ref(), replaceEndByte));
    m_completions.clear();
    if (candidates.empty()) {
        ++m_compRevision;
        return;
    }
    if (candidates.size() == 1u) {
        ApplyCompletionCandidate(candidates[0u]);
        ++m_compRevision;
        return;
    }
    m_completions.reserve(candidates.size());
    for (keel::usize i = 0u; i < candidates.size(); ++i) {
        m_completions.push_back(keel::String::from(candidates[i]));
    }
    ++m_compRevision;
    ++m_focusEpoch;
}

void ConsoleBuffer::ClearCompletions() noexcept {
    if (!m_completions.empty()) {
        m_completions.clear();
        ++m_compRevision;
    }
}

void ConsoleBuffer::SetZoom(keel::f32 zoomFactor) noexcept {
    m_zoom = keel::round(keel::clamp(zoomFactor, kMinZoom, kMaxZoom) * 100.0f) * 0.01f;
}

// ============================================================================
// Console Widget Runtime & Rendering
// ============================================================================

namespace {

struct ConsoleTextPos {
    keel::usize line{0u};
    keel::usize col{0u};
};

struct ConsoleSearchMatch {
    keel::usize visLine{0u};
    keel::usize startCol{0u};
    keel::usize length{0u};
};

struct ConsoleWrappedSegment {
    keel::usize visLineIdx{0u};
    keel::usize byteStart{0u};
    keel::usize byteLen{0u};
    bool isFirstOfLine{true};
    bool isLastOfLine{true};
};

struct ConsolePersistState {
    keel::f32 scrollX{0.0f};
    keel::f32 scrollY{0.0f};
    keel::f32 lastMaxScrollY{0.0f};
    ScrollbarState hscroll{};
    ScrollbarState vscroll{};
    keel::f32 readOnlyZoom{1.0f};
    keel::f32 lastAppliedZoom{1.0f};
    keel::u64 seenScrollEpoch{0u};
    keel::u64 seenFocusEpoch{0u};

    keel::u64 lastFilterRev{0u};
    keel::u64 lastBaseOrdinal{0u};
    keel::u8 lastFilterMask{kConsoleFilterAll};
    keel::Array<keel::usize> filteredIndices{};
    keel::usize widestFilteredSlots[kWidestSampleCount]{};
    keel::usize widestFilteredCount{0u};
    keel::u64 cachedWidthKey{0u};
    keel::f32 cachedMaxHistWidth{0.0f};

    keel::u64 cachedWrapKey{0u};
    keel::Array<ConsoleWrappedSegment> wrappedRows{};
    keel::Array<keel::usize> lineFirstWrapRow{};

    bool hasSel{false};
    ConsoleTextPos selAnchor{};
    ConsoleTextPos selActive{};
    bool draggingSel{false};
    keel::f64 lastClickSec{-10.0};
    Vec2 lastClickPos{-1000.0f, -1000.0f};
    keel::u8 clickStreak{0u};

    bool browsingHistory{false};
    keel::usize historyIdx{0u};
    keel::String historyDraft{};
    keel::String historyPrefix{};

    Rect lastZoomBadgeRect{};
    bool zoomBadgeHovered{false};
    bool zoomBadgePressed{false};

    bool unreadBelow{false};
    Rect lastJumpPillRect{};
    bool jumpPillHovered{false};

    bool searchOpen{false};
    bool searchInputFocused{false};
    bool searchSelectAll{false};
    keel::String searchQuery{};
    keel::usize searchActiveIdx{0u};
    keel::u64 cachedSearchKey{0u};
    keel::Array<ConsoleSearchMatch> searchMatches{};
    keel::i32 searchHoveredBtn{-1}; // 0=prev, 1=next, 2=close
    Rect lastSearchBarRect{};
    Rect lastSearchInputRect{};
    Rect lastSearchPrevRect{};
    Rect lastSearchNextRect{};
    Rect lastSearchCloseRect{};

    keel::u64 seenCompRev{0u};
    keel::usize compSelectedIdx{0u};
    keel::f32 compScrollY{0.0f};
    keel::i32 compHoveredIdx{-1};
    bool wasCompPopupOpen{false};

    bool pendingEnsureCaretX{false};
    bool pendingScrollBottom{false};
    bool wasShowingPrompt{false};

    keel::Array<keel::String> pendingPasteCommands{};
    keel::usize pendingPasteHead{0u};
    keel::String pendingPasteTail{};
};

[[nodiscard]] bool IsConsoleBlankOrWhitespace(keel::StringRef s) noexcept {
    for (keel::usize i = 0u; i < s.size(); ++i) {
        const char ch = s[i];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return false;
        }
    }
    return true;
}

void ClearPendingPasteQueue(ConsolePersistState& st) noexcept {
    st.pendingPasteCommands.clear();
    st.pendingPasteHead = 0u;
    st.pendingPasteTail.clear();
}

[[nodiscard]] bool HasConsoleSelection(const ConsolePersistState& st) noexcept {
    return st.hasSel && (st.selAnchor.line != st.selActive.line || st.selAnchor.col != st.selActive.col);
}

void ClearConsoleSelection(ConsolePersistState& st) noexcept {
    st.hasSel = false;
    st.selAnchor = {};
    st.selActive = {};
}

void NormalizedConsoleSelection(
    const ConsolePersistState& st,
    ConsoleTextPos& outA,
    ConsoleTextPos& outB
) noexcept {
    if (st.selAnchor.line < st.selActive.line ||
        (st.selAnchor.line == st.selActive.line && st.selAnchor.col <= st.selActive.col)) {
        outA = st.selAnchor;
        outB = st.selActive;
    } else {
        outA = st.selActive;
        outB = st.selAnchor;
    }
}

[[nodiscard]] keel::String BuildVisibleLineText(
    const ConsoleBuffer& buffer,
    const ConsolePersistState& st,
    keel::usize visIdx,
    bool showPrompt,
    keel::StringRef livePrompt
) {
    if (visIdx < st.filteredIndices.size()) {
        const ConsoleLine& ln = buffer.Line(st.filteredIndices[visIdx]);
        if (ln.prompt.empty()) {
            return ln.text.clone();
        }
        keel::String out = ln.prompt.clone();
        out.append(ln.text.as_ref());
        return out;
    }
    if (showPrompt && visIdx == st.filteredIndices.size()) {
        keel::String out = keel::String::from(livePrompt);
        out.append(buffer.Input());
        return out;
    }
    return {};
}

[[nodiscard]] keel::usize VisibleLineByteLength(
    const ConsoleBuffer& buffer,
    const ConsolePersistState& st,
    keel::usize visIdx,
    bool showPrompt,
    keel::StringRef livePrompt
) noexcept {
    if (visIdx < st.filteredIndices.size()) {
        const ConsoleLine& ln = buffer.Line(st.filteredIndices[visIdx]);
        return ln.prompt.size() + ln.text.size();
    }
    if (showPrompt && visIdx == st.filteredIndices.size()) {
        return livePrompt.size() + buffer.Input().size();
    }
    return 0u;
}

void RebuildFilteredLines(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::u8 filterMask
) {
    st.filteredIndices.clear();
    st.widestFilteredCount = 0u;
    st.cachedWidthKey = 0u;
    st.cachedMaxHistWidth = 0.0f;

    const keel::usize n = buffer.LineCount();
    st.filteredIndices.reserve(n);
    for (keel::usize i = 0u; i < n; ++i) {
        const ConsoleLine& ln = buffer.Line(i);
        if ((filterMask & ConsoleEntryFilterBit(ln.kind)) == 0u) {
            continue;
        }
        const keel::usize visSlot = st.filteredIndices.size();
        st.filteredIndices.push_back(i);

        const keel::usize byteLen = ln.prompt.size() + ln.text.size();
        keel::usize insertAt = st.widestFilteredCount;
        for (keel::usize k = 0u; k < st.widestFilteredCount; ++k) {
            const ConsoleLine& other = buffer.Line(st.filteredIndices[st.widestFilteredSlots[k]]);
            if (byteLen > other.prompt.size() + other.text.size()) {
                insertAt = k;
                break;
            }
        }
        if (insertAt < kWidestSampleCount) {
            const keel::usize nextCnt = keel::min<keel::usize>(kWidestSampleCount, st.widestFilteredCount + 1u);
            for (keel::usize k = nextCnt - 1u; k > insertAt; --k) {
                st.widestFilteredSlots[k] = st.widestFilteredSlots[k - 1u];
            }
            st.widestFilteredSlots[insertAt] = visSlot;
            st.widestFilteredCount = nextCnt;
        }
    }
    st.lastFilterRev = buffer.Revision();
    st.lastFilterMask = filterMask;
}

[[nodiscard]] keel::f32 ComputeMaxHistoryWidth(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    ICanvas* canvas,
    keel::f32 fontSize
) {
    if (st.widestFilteredCount == 0u) {
        return 0.0f;
    }
    const keel::u64 fontBits = keel::as<keel::u64>(keel::round_i32(fontSize * 64.0f));
    const keel::u64 key = detail::HashArgs(
        buffer.Revision(),
        st.lastFilterMask,
        fontBits,
        canvas != nullptr ? keel::u8(1u) : keel::u8(0u)
    );
    if (st.cachedWidthKey == key) {
        return st.cachedMaxHistWidth;
    }

    keel::f32 maxW = 0.0f;
    for (keel::usize k = 0u; k < st.widestFilteredCount; ++k) {
        const keel::usize slot = st.widestFilteredSlots[k];
        if (slot >= st.filteredIndices.size()) continue;
        const ConsoleLine& ln = buffer.Line(st.filteredIndices[slot]);
        const keel::f32 w = MeasureMonoWidth(canvas, ln.prompt.as_ref(), fontSize) +
                            MeasureMonoWidth(canvas, ln.text.as_ref(), fontSize);
        if (w > maxW) {
            maxW = w;
        }
    }
    st.cachedWidthKey = key;
    st.cachedMaxHistWidth = maxW;
    return maxW;
}

void RebuildSearchMatches(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    bool showPrompt,
    keel::StringRef livePrompt
) {
    const keel::u64 key = detail::HashArgs(
        buffer.Revision(),
        buffer.InputRevision(),
        st.lastFilterMask,
        st.searchQuery.as_ref(),
        showPrompt
    );
    if (st.cachedSearchKey == key) {
        return;
    }
    st.cachedSearchKey = key;
    st.searchMatches.clear();

    const keel::StringRef q = st.searchQuery.as_ref();
    if (q.empty()) {
        st.searchActiveIdx = 0u;
        return;
    }

    const keel::usize totalVis = st.filteredIndices.size() + (showPrompt ? 1u : 0u);
    for (keel::usize vi = 0u; vi < totalVis; ++vi) {
        const keel::String full = BuildVisibleLineText(buffer, st, vi, showPrompt, livePrompt);
        keel::usize pos = 0u;
        while (pos < full.size()) {
            const keel::usize hit = FindIgnoreCase(full.as_ref(), q, pos);
            if (hit == keel::StringRef::npos) {
                break;
            }
            st.searchMatches.push_back(ConsoleSearchMatch{
                .visLine = vi,
                .startCol = hit,
                .length = q.size()
            });
            pos = hit + keel::max<keel::usize>(1u, q.size());
            if (st.searchMatches.size() >= 4096u) {
                break;
            }
        }
        if (st.searchMatches.size() >= 4096u) {
            break;
        }
    }

    if (st.searchMatches.empty()) {
        st.searchActiveIdx = 0u;
    } else if (st.searchActiveIdx >= st.searchMatches.size()) {
        st.searchActiveIdx = st.searchMatches.size() - 1u;
    }
}

[[nodiscard]] Rect ComputeSearchBarRect(
    Rect bounds,
    bool vscrollVisible,
    keel::f32 sbReserve,
    const UiTheme& theme
) noexcept {
    const ComponentMetrics cm = theme.GetMetrics(UiSize::Xs);
    const keel::f32 barH = keel::max(24.0f, cm.defaultHeight + 6.0f);
    const keel::f32 rightInset = (vscrollVisible ? sbReserve : 6.0f) + 4.0f;
    const keel::f32 availW = bounds.w - rightInset - 12.0f;
    if (availW < 150.0f || bounds.h < barH + 10.0f) {
        return {};
    }
    const keel::f32 barW = keel::min(284.0f, availW);
    return Rect(bounds.Right() - rightInset - barW, bounds.y + 6.0f, barW, barH);
}

[[nodiscard]] Rect ComputeZoomBadgeRect(
    Rect bounds,
    keel::f32 zoomFactor,
    bool vscrollVisible,
    keel::f32 sbReserve,
    Rect searchBarRect,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    if (keel::abs(zoomFactor - 1.0f) <= 0.01f) {
        return {};
    }
    const ComponentMetrics cm = theme.GetMetrics(UiSize::Xs);
    if (bounds.w < cm.defaultWidth * 1.75f || bounds.h < cm.defaultHeight + 8.0f) {
        return {};
    }
    char zbuf[16]{};
    const keel::StringRef ztxt = keel::format_buf(zbuf, "{}%", keel::round_i32(zoomFactor * 100.0f));
    const keel::f32 textW = MeasureUiWidth(canvas, ztxt, cm.fontSize);
    const keel::f32 w = keel::max(cm.defaultHeight, keel::ceil(textW + cm.paddingX * 2.0f));
    const keel::f32 h = cm.defaultHeight;
    const keel::f32 rightEdge = (searchBarRect.w > 0.0f)
        ? (searchBarRect.x - 6.0f)
        : (bounds.Right() - ((vscrollVisible ? sbReserve : 6.0f) + 4.0f));
    if (rightEdge - w < bounds.x + 8.0f) {
        return {};
    }
    const keel::f32 y = (searchBarRect.w > 0.0f)
        ? (searchBarRect.y + (searchBarRect.h - h) * 0.5f)
        : (bounds.y + 6.0f);
    return Rect(rightEdge - w, y, w, h);
}

[[nodiscard]] Color ResolveConsoleBackground(
    const ConsoleOptions& opts,
    bool hovered,
    bool pressed,
    bool disabled,
    const UiTheme& theme
) noexcept {
    const Color fallback = (theme.syntax.editorBg.a > 0u)
        ? theme.syntax.editorBg
        : theme.palette.inputBackground;
    if (!opts.background.IsBackgroundEnabled(true)) {
        return Color::Transparent();
    }
    if (opts.background.HasAny()) {
        return theme.ResolveColor(opts.background, hovered, pressed, disabled, fallback);
    }
    return fallback;
}

[[nodiscard]] Color ResolvePromptColor(
    UiVariant variant,
    Color surfaceBg,
    const UiTheme& theme
) noexcept {
    const Color seed = (variant == UiVariant::Primary)
        ? theme.palette.accent
        : theme.GetSemanticAccent(variant);
    return theme.EnsureReadableInk(seed, surfaceBg);
}

struct ConsoleRenderPayload {
    const ConsoleBuffer* buffer{nullptr};
    ConsolePersistState* state{nullptr};
    Context* ctx{nullptr};
    Id id{Id::Null()};
    ConsoleOptions opts{};
    UiStrings strings{};
    keel::StringRef newOutputLabel{};
    keel::StringRef livePrompt{};
    bool showPrompt{false};
    bool effectiveDisabled{false};
    keel::f32 zoom{1.0f};
    keel::f32 fontSize{13.0f};
    keel::f32 lineHeight{18.0f};
    keel::f32 contentW{0.0f};
    keel::f32 totalLinesF{0.0f};
    ScrollbarMetrics sbMetrics{};
    keel::f32 sbReserve{0.0f};
};

void EnsureWrappedLayout(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    bool wordWrap,
    keel::f32 wrapAvailW,
    keel::f32 fontSize,
    bool showPrompt,
    keel::StringRef livePrompt,
    ICanvas* canvas
) {
    if (!wordWrap) {
        st.cachedWrapKey = 0u;
        return;
    }
    const keel::usize totalVis = st.filteredIndices.size() + (showPrompt ? 1u : 0u);
    const keel::i32 widthQuarterDp = keel::round_i32(keel::max(48.0f, wrapAvailW) * 4.0f);
    const keel::i32 fontBits = keel::round_i32(fontSize * 64.0f);
    const keel::u64 key = detail::HashArgs(
        buffer.Revision(),
        buffer.InputRevision(),
        st.lastFilterMask,
        widthQuarterDp,
        fontBits,
        showPrompt,
        livePrompt,
        canvas != nullptr ? keel::u8(1u) : keel::u8(0u)
    );
    if (st.cachedWrapKey == key) {
        return;
    }
    st.cachedWrapKey = key;
    st.wrappedRows.clear();
    st.lineFirstWrapRow.clear();
    st.lineFirstWrapRow.reserve(totalVis + 1u);

    const keel::f32 effW = keel::max(48.0f, wrapAvailW);
    st.wrappedRows.reserve(totalVis);
    for (keel::usize vi = 0u; vi < totalVis; ++vi) {
        st.lineFirstWrapRow.push_back(st.wrappedRows.size());
        const keel::String full = BuildVisibleLineText(buffer, st, vi, showPrompt, livePrompt);
        if (full.empty()) {
            st.wrappedRows.push_back(ConsoleWrappedSegment{
                .visLineIdx = vi,
                .byteStart = 0u,
                .byteLen = 0u,
                .isFirstOfLine = true,
                .isLastOfLine = true
            });
            continue;
        }
        keel::usize segStart = 0u;
        bool firstSeg = true;
        while (segStart < full.size()) {
            const keel::usize take = FitWrappedPrefix(canvas, full.as_ref().substr(segStart), effW, fontSize);
            const keel::usize segEnd = segStart + keel::max<keel::usize>(1u, take);
            st.wrappedRows.push_back(ConsoleWrappedSegment{
                .visLineIdx = vi,
                .byteStart = segStart,
                .byteLen = segEnd - segStart,
                .isFirstOfLine = firstSeg,
                .isLastOfLine = (segEnd >= full.size())
            });
            segStart = segEnd;
            firstSeg = false;
        }
    }
    st.lineFirstWrapRow.push_back(st.wrappedRows.size());
}

ControlSpec EffectiveConsoleControl(const ConsoleOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(size);
    return Control::FromOptions(
        opts,
        SizeMode::Stretch,
        SizeMode::Stretch,
        ElementLayout::Stacked,
        cm.lineGap,
        cm.lineGap,
        cm.paddingX
    );
}

void RenderConsoleNode(const Node* node, ICanvas& canvas, const UiTheme& theme) noexcept {
    if (!node) return;
    const auto* p = node->As<ConsoleRenderPayload>();
    if (!p || !p->buffer || !p->state) return;

    const Rect bounds = node->computedRect;
    if (bounds.w <= 1.0f || bounds.h <= 1.0f) return;

    const ConsoleBuffer& buffer = *p->buffer;
    ConsolePersistState& st = *p->state;
    const ConsoleOptions& opts = p->opts;
    const ThemePalette& pal = theme.palette;
    const bool focusedNow = !p->effectiveDisabled && (p->ctx != nullptr && p->ctx->IsFocused(p->id));

    canvas.PushClip(bounds);

    const Color bg = ResolveConsoleBackground(opts, node->hovered, node->pressed, p->effectiveDisabled, theme);
    const Color defaultBorder = focusedNow ? pal.accent : pal.inputBorder;
    const Color borderCol = opts.border.color.HasAny()
        ? theme.ResolveColor(opts.border.color, node->hovered, node->pressed, p->effectiveDisabled, defaultBorder)
        : defaultBorder;
    const keel::f32 borderW = (opts.border.width > 0.0f) ? opts.border.width : 1.0f;
    const keel::f32 cornerR = opts.border.radius.value_or(theme.GetMetrics(node->uiSize).cornerRadius);
    const keel::f32 bevelInset = keel::max(1.0f, theme.Painter().GetChromeMetrics(theme).frameBevelInset);

    theme.Painter().DrawFrame(canvas, theme, FrameKind::Input, FramePaintParams{
        .rect = bounds,
        .radius = cornerR,
        .explicitRadius = opts.border.radius.has_value(),
        .bg = bg,
        .border = borderCol,
        .borderWidth = borderW,
        .explicitBorder = opts.border.HasExplicitStroke() || focusedNow,
        .hovered = node->hovered,
        .pressed = node->pressed,
        .focused = focusedNow,
        .disabled = p->effectiveDisabled,
        .accent = pal.accent
    });

    const Color effectiveBg = (bg.a > 0u) ? bg.WithAlpha(255u) : pal.surface.WithAlpha(255u);
    const keel::usize filteredCount = st.filteredIndices.size();
    const keel::usize totalVisLines = filteredCount + (p->showPrompt ? 1u : 0u);
    const keel::f32 lineHeight = p->lineHeight;
    const keel::f32 fontSize = p->fontSize;
    const ScrollbarMetrics& sbMetrics = p->sbMetrics;
    const keel::f32 sbReserve = p->sbReserve;

    // Reuse cached wrapped visual segments when `opts.wordWrap` is enabled
    if (opts.wordWrap && totalVisLines > 0u) {
        const keel::f32 wrapAvailW = keel::max(48.0f, bounds.w - kConsolePadX * 2.0f - sbReserve);
        EnsureWrappedLayout(buffer, st, true, wrapAvailW, fontSize, p->showPrompt, p->livePrompt, &canvas);
    }

    const keel::ArrayRef<ConsoleWrappedSegment> wrappedRows = st.wrappedRows.as_ref();
    const keel::usize renderRowCount = opts.wordWrap ? wrappedRows.size() : totalVisLines;
    const keel::f32 rawTotalH = keel::as<keel::f32>(renderRowCount) * lineHeight + kConsolePadY * 2.0f;
    const keel::f32 contentW = opts.wordWrap ? 0.0f : p->contentW;

    const bool estV = rawTotalH > bounds.h + 0.5f;
    const bool needH = !opts.wordWrap && ((contentW + (estV ? sbReserve : 0.0f)) > bounds.w + 0.5f);
    const keel::f32 totalH = rawTotalH + (needH ? sbReserve : 0.0f);
    const bool needV = totalH > bounds.h + 0.5f;
    const keel::f32 vCorner = needH ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;
    const keel::f32 hCorner = needV ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;

    const ScrollbarGeometry vgeom = Scrollbar::ComputeVertical(
        bounds,
        totalH,
        st.scrollY,
        sbMetrics,
        theme.scrollbarStyle,
        vCorner
    );
    const keel::f32 effContentW = opts.wordWrap ? 0.0f : (contentW + (vgeom.visible ? sbReserve : 0.0f));
    const ScrollbarGeometry hgeom = Scrollbar::ComputeHorizontal(
        bounds,
        effContentW,
        opts.wordWrap ? 0.0f : st.scrollX,
        sbMetrics,
        theme.scrollbarStyle,
        hCorner
    );

    const keel::f32 rightInset = vgeom.visible ? sbReserve : kConsolePadX;
    const keel::f32 bottomInset = hgeom.visible ? sbReserve : kConsolePadY;
    const Rect textRect(
        bounds.x + kConsolePadX,
        bounds.y + kConsolePadY,
        keel::max(1.0f, bounds.w - kConsolePadX - rightInset),
        keel::max(1.0f, bounds.h - kConsolePadY - bottomInset)
    );

    const keel::f32 clipW = keel::max(
        0.0f,
        bounds.w - bevelInset * 2.0f - (vgeom.visible ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f)
    );
    const keel::f32 clipH = keel::max(
        0.0f,
        bounds.h - bevelInset * 2.0f - (hgeom.visible ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f)
    );
    const Rect innerClip(bounds.x + bevelInset, bounds.y + bevelInset, clipW, clipH);
    canvas.PushClip(innerClip);

    const Color primaryInk = opts.text.color.HasAny()
        ? theme.ResolveColor(opts.text.color, false, false, p->effectiveDisabled, pal.textPrimary)
        : theme.EnsureReadableInk(pal.textPrimary, effectiveBg);
    const Color dangerAccent = theme.GetSemanticAccent(UiVariant::Danger);
    const Color warningAccent = theme.GetSemanticAccent(UiVariant::Warning);
    const Color infoAccent = theme.GetSemanticAccent(UiVariant::Info);
    const Color errorInk = theme.EnsureReadableInk(dangerAccent, effectiveBg);
    const Color warningInk = theme.EnsureReadableInk(warningAccent, effectiveBg);
    const Color infoInk = theme.EnsureReadableInk(infoAccent, effectiveBg);
    const Color mutedInk = theme.EnsureReadableInk(pal.textSecondary, effectiveBg);
    const Color livePromptCol = ResolvePromptColor(opts.promptVariant, effectiveBg, theme);

    const Color selBg = (theme.syntax.selectionBg.a > 0u)
        ? theme.syntax.selectionBg
        : pal.accent.WithAlphaF(0.28f);
    const Color searchHitBg = warningAccent.WithAlphaF(theme.mode == ThemeMode::Dark ? 0.30f : 0.26f);
    const Color searchActiveBg = pal.accent.WithAlphaF(theme.mode == ThemeMode::Dark ? 0.48f : 0.36f);
    const keel::f32 caretW = keel::clamp(keel::round(1.5f * p->zoom), 1.5f, 4.0f);

    if (renderRowCount == 0u) {
        if (!opts.emptyPlaceholder.empty()) {
            canvas.DrawTextBoxStyled(
                opts.emptyPlaceholder.text,
                Rect(textRect.x, textRect.y, textRect.w, lineHeight),
                fontSize,
                pal.textMuted,
                FontStyle::Monospace,
                0.0f,
                0.5f
            );
        }
    } else {
        const keel::f32 clampedScrollY = keel::clamp(st.scrollY, 0.0f, vgeom.maxScroll);
        const keel::f32 clampedScrollX = opts.wordWrap ? 0.0f : keel::clamp(st.scrollX, 0.0f, hgeom.maxScroll);
        const keel::f32 drawBaseX = textRect.x - clampedScrollX;
        const keel::usize firstVis = keel::as<keel::usize>(
            keel::max(0.0f, keel::floor(clampedScrollY / lineHeight))
        );
        const keel::usize visCount = keel::as<keel::usize>(keel::ceil(textRect.h / lineHeight)) + 2u;
        const keel::usize endVis = keel::min(renderRowCount, firstVis + visCount);

        const bool drawSel = HasConsoleSelection(st);
        ConsoleTextPos selA{};
        ConsoleTextPos selB{};
        if (drawSel) {
            NormalizedConsoleSelection(st, selA, selB);
        }

        keel::Array<TextSpan> spans;
        spans.reserve(32u);

        for (keel::usize rowIdx = firstVis; rowIdx < endVis; ++rowIdx) {
            const keel::f32 y = textRect.y + keel::as<keel::f32>(rowIdx) * lineHeight - clampedScrollY;
            const keel::usize vi = opts.wordWrap ? wrappedRows[rowIdx].visLineIdx : rowIdx;
            const keel::usize segByteStart = opts.wordWrap ? wrappedRows[rowIdx].byteStart : 0u;
            const bool isLivePrompt = (p->showPrompt && vi == filteredCount);

            // 1. Cohesive diagnostic callout background + continuous left bar (for Error / Warning)
            //    Lines sharing `groupId` form a seamless block; distinct adjacent errors leave a crisp 2dp gap.
            if (!isLivePrompt && opts.diagnosticStyle == ConsoleDiagnosticStyle::Callout && vi < filteredCount) {
                const ConsoleLine& ln = buffer.Line(st.filteredIndices[vi]);
                if (ln.kind == ConsoleEntryKind::Error || ln.kind == ConsoleEntryKind::Warning) {
                    const bool isErr = (ln.kind == ConsoleEntryKind::Error);
                    const Color diagSeed = isErr ? dangerAccent : warningAccent;
                    const keel::f32 tintAlpha = isErr
                        ? (theme.mode == ThemeMode::Dark ? 0.12f : 0.08f)
                        : (theme.mode == ThemeMode::Dark ? 0.10f : 0.07f);

                    const bool isFirstSeg = opts.wordWrap ? wrappedRows[rowIdx].isFirstOfLine : true;
                    const bool isLastSeg = opts.wordWrap ? wrappedRows[rowIdx].isLastOfLine : true;
                    const bool samePrevGroup = !isFirstSeg || (
                        vi > 0u &&
                        ln.groupId > 0u &&
                        buffer.Line(st.filteredIndices[vi - 1u]).groupId == ln.groupId &&
                        buffer.Line(st.filteredIndices[vi - 1u]).kind == ln.kind
                    );
                    const bool sameNextGroup = !isLastSeg || (
                        (vi + 1u) < filteredCount &&
                        ln.groupId > 0u &&
                        buffer.Line(st.filteredIndices[vi + 1u]).groupId == ln.groupId &&
                        buffer.Line(st.filteredIndices[vi + 1u]).kind == ln.kind
                    );
                    const keel::f32 topGap = samePrevGroup ? 0.0f : 1.0f;
                    const keel::f32 botGap = sameNextGroup ? 0.0f : 1.0f;
                    const keel::f32 bandH = keel::max(1.0f, lineHeight - topGap - botGap);

                    const Rect rowBand(
                        innerClip.x + 1.0f,
                        y + topGap,
                        keel::max(0.0f, innerClip.w - 2.0f),
                        bandH
                    );
                    canvas.DrawRect(rowBand, diagSeed.WithAlphaF(tintAlpha));
                    canvas.DrawRect(
                        Rect(innerClip.x + 1.5f, y + topGap, 2.5f, bandH),
                        isErr ? errorInk : warningInk
                    );
                }
            }

            // 2. Search match highlights (`Ctrl+F`)
            if (st.searchOpen && !st.searchMatches.empty()) {
                const keel::String fullLine = BuildVisibleLineText(buffer, st, vi, p->showPrompt, p->livePrompt);
                const keel::usize segEnd = opts.wordWrap
                    ? (segByteStart + wrappedRows[rowIdx].byteLen)
                    : fullLine.size();
                for (keel::usize mi = 0u; mi < st.searchMatches.size(); ++mi) {
                    const ConsoleSearchMatch& m = st.searchMatches[mi];
                    if (m.visLine < vi) continue;
                    if (m.visLine > vi) break;
                    const keel::usize m0 = keel::max(m.startCol, segByteStart);
                    const keel::usize m1 = keel::min(m.startCol + m.length, segEnd);
                    if (m1 > m0) {
                        const keel::f32 x0 = drawBaseX + MeasureMonoWidth(&canvas, fullLine.as_ref().substr(segByteStart, m0 - segByteStart), fontSize);
                        const keel::f32 x1 = drawBaseX + MeasureMonoWidth(&canvas, fullLine.as_ref().substr(segByteStart, m1 - segByteStart), fontSize);
                        if (x1 > x0) {
                            canvas.DrawRect(
                                Rect(x0, y + 1.0f, x1 - x0, lineHeight - 2.0f),
                                (mi == st.searchActiveIdx) ? searchActiveBg : searchHitBg
                            );
                        }
                    }
                }
            }

            // 3. Mouse / keyboard text selection highlight
            if (drawSel && vi >= selA.line && vi <= selB.line) {
                const keel::String fullLine = BuildVisibleLineText(buffer, st, vi, p->showPrompt, p->livePrompt);
                const keel::usize segEnd = opts.wordWrap
                    ? (segByteStart + wrappedRows[rowIdx].byteLen)
                    : fullLine.size();
                const keel::usize lineSel0 = (vi == selA.line) ? keel::min(selA.col, fullLine.size()) : 0u;
                const keel::usize lineSel1 = (vi == selB.line) ? keel::min(selB.col, fullLine.size()) : fullLine.size();
                const keel::usize c0 = keel::max(lineSel0, segByteStart);
                const keel::usize c1 = keel::min(lineSel1, segEnd);
                const keel::f32 x0 = drawBaseX + MeasureMonoWidth(&canvas, fullLine.as_ref().substr(segByteStart, c0 - segByteStart), fontSize);
                keel::f32 x1 = drawBaseX + MeasureMonoWidth(&canvas, fullLine.as_ref().substr(segByteStart, c1 - segByteStart), fontSize);
                if (vi < selB.line && c1 == segEnd && segEnd == fullLine.size()) {
                    x1 = keel::max(x1 + 6.0f, x0 + 6.0f);
                }
                if (x1 > x0) {
                    canvas.DrawRect(Rect(x0, y + 1.0f, x1 - x0, lineHeight - 2.0f), selBg);
                }
            }

            // 4. Foreground text & live caret
            if (opts.wordWrap) {
                const keel::String fullLine = BuildVisibleLineText(buffer, st, vi, p->showPrompt, p->livePrompt);
                const ConsoleWrappedSegment& wseg = wrappedRows[rowIdx];
                const keel::StringRef slice = fullLine.as_ref().substr(wseg.byteStart, wseg.byteLen);
                if (isLivePrompt) {
                    const keel::usize pfxLen = p->livePrompt.size();
                    const keel::usize segEnd = wseg.byteStart + wseg.byteLen;
                    keel::f32 curX = drawBaseX;
                    if (wseg.byteStart < pfxLen) {
                        const keel::usize pEnd = keel::min(pfxLen, segEnd);
                        const keel::StringRef pSlice = fullLine.as_ref().substr(wseg.byteStart, pEnd - wseg.byteStart);
                        const keel::f32 pw = MeasureMonoWidth(&canvas, pSlice, fontSize);
                        canvas.DrawTextBoxStyled(
                            pSlice,
                            Rect(curX, y, keel::max(1.0f, pw + 2.0f), lineHeight),
                            fontSize,
                            livePromptCol,
                            FontStyle::Monospace,
                            0.0f,
                            0.5f
                        );
                        curX += pw;
                    }
                    if (segEnd > pfxLen) {
                        const keel::usize cStart = keel::max(wseg.byteStart, pfxLen);
                        DrawHighlightedCodeSlice(
                            canvas,
                            buffer.Input(),
                            cStart - pfxLen,
                            segEnd - cStart,
                            vi,
                            curX,
                            y,
                            lineHeight,
                            fontSize,
                            opts.syntax,
                            theme,
                            effectiveBg,
                            primaryInk,
                            spans
                        );
                    }
                    if (focusedNow && !st.searchInputFocused && p->ctx->IsCursorVisible()) {
                        const keel::usize absCaret = pfxLen + keel::min(buffer.Cursor(), buffer.Input().size());
                        if (absCaret >= wseg.byteStart &&
                            (absCaret < segEnd || (absCaret == segEnd && segEnd == fullLine.size()))) {
                            const keel::f32 cx = drawBaseX + MeasureMonoWidth(
                                &canvas,
                                fullLine.as_ref().substr(wseg.byteStart, absCaret - wseg.byteStart),
                                fontSize
                            );
                            canvas.DrawRect(Rect(cx, y + 2.0f, caretW, lineHeight - 4.0f), pal.caret);
                        }
                    }
                } else if (!slice.empty()) {
                    const ConsoleLine& ln = buffer.Line(st.filteredIndices[vi]);
                    if (ln.kind == ConsoleEntryKind::Command) {
                        const keel::usize pfxLen = ln.prompt.size();
                        const keel::usize segEnd = wseg.byteStart + wseg.byteLen;
                        keel::f32 curX = drawBaseX;
                        if (wseg.byteStart < pfxLen) {
                            const keel::usize pEnd = keel::min(pfxLen, segEnd);
                            const keel::StringRef pSlice = fullLine.as_ref().substr(wseg.byteStart, pEnd - wseg.byteStart);
                            const keel::f32 pw = MeasureMonoWidth(&canvas, pSlice, fontSize);
                            canvas.DrawTextBoxStyled(
                                pSlice,
                                Rect(curX, y, keel::max(1.0f, pw + 2.0f), lineHeight),
                                fontSize,
                                ResolvePromptColor(ln.promptVariant, effectiveBg, theme),
                                FontStyle::Monospace,
                                0.0f,
                                0.5f
                            );
                            curX += pw;
                        }
                        if (segEnd > pfxLen) {
                            const keel::usize cStart = keel::max(wseg.byteStart, pfxLen);
                            DrawHighlightedCodeSlice(
                                canvas,
                                ln.text.as_ref(),
                                cStart - pfxLen,
                                segEnd - cStart,
                                vi,
                                curX,
                                y,
                                lineHeight,
                                fontSize,
                                opts.syntax,
                                theme,
                                effectiveBg,
                                primaryInk,
                                spans
                            );
                        }
                    } else {
                        Color fg = primaryInk;
                        if (ln.kind == ConsoleEntryKind::Error) fg = errorInk;
                        else if (ln.kind == ConsoleEntryKind::Warning) fg = warningInk;
                        else if (ln.kind == ConsoleEntryKind::Info) fg = infoInk;
                        else if (ln.kind == ConsoleEntryKind::Muted) fg = mutedInk;
                        const keel::f32 tw = MeasureMonoWidth(&canvas, slice, fontSize);
                        canvas.DrawTextBoxStyled(
                            slice,
                            Rect(drawBaseX, y, keel::max(1.0f, tw + 4.0f), lineHeight),
                            fontSize,
                            fg,
                            FontStyle::Monospace,
                            0.0f,
                            0.5f
                        );
                    }
                }
            } else if (isLivePrompt) {
                const keel::f32 pfxW = MeasureMonoWidth(&canvas, p->livePrompt, fontSize);
                if (!p->livePrompt.empty()) {
                    canvas.DrawTextBoxStyled(
                        p->livePrompt,
                        Rect(drawBaseX, y, keel::max(1.0f, pfxW + 2.0f), lineHeight),
                        fontSize,
                        livePromptCol,
                        FontStyle::Monospace,
                        0.0f,
                        0.5f
                    );
                }
                const keel::f32 codeX = drawBaseX + pfxW;
                if (!buffer.Input().empty()) {
                    DrawHighlightedCodeRange(
                        canvas,
                        buffer.Input(),
                        vi,
                        codeX,
                        y,
                        lineHeight,
                        fontSize,
                        opts.syntax,
                        theme,
                        effectiveBg,
                        primaryInk,
                        spans
                    );
                }
                if (focusedNow && !st.searchInputFocused && p->ctx->IsCursorVisible()) {
                    const keel::usize safeCur = keel::min(buffer.Cursor(), buffer.Input().size());
                    const keel::f32 caretX = codeX + MeasureMonoWidth(
                        &canvas,
                        buffer.Input().substr(0u, safeCur),
                        fontSize
                    );
                    canvas.DrawRect(Rect(caretX, y + 2.0f, caretW, lineHeight - 4.0f), pal.caret);
                }
            } else {
                const ConsoleLine& ln = buffer.Line(st.filteredIndices[vi]);
                if (ln.kind == ConsoleEntryKind::Command) {
                    const keel::f32 pw = MeasureMonoWidth(&canvas, ln.prompt.as_ref(), fontSize);
                    if (!ln.prompt.empty()) {
                        canvas.DrawTextBoxStyled(
                            ln.prompt.as_ref(),
                            Rect(drawBaseX, y, keel::max(1.0f, pw + 2.0f), lineHeight),
                            fontSize,
                            ResolvePromptColor(ln.promptVariant, effectiveBg, theme),
                            FontStyle::Monospace,
                            0.0f,
                            0.5f
                        );
                    }
                    if (!ln.text.empty()) {
                        DrawHighlightedCodeRange(
                            canvas,
                            ln.text.as_ref(),
                            vi,
                            drawBaseX + pw,
                            y,
                            lineHeight,
                            fontSize,
                            opts.syntax,
                            theme,
                            effectiveBg,
                            primaryInk,
                            spans
                        );
                    }
                } else if (!ln.text.empty()) {
                    Color fg = primaryInk;
                    switch (ln.kind) {
                        case ConsoleEntryKind::Error:   fg = errorInk; break;
                        case ConsoleEntryKind::Warning: fg = warningInk; break;
                        case ConsoleEntryKind::Info:    fg = infoInk; break;
                        case ConsoleEntryKind::Muted:   fg = mutedInk; break;
                        case ConsoleEntryKind::Output:
                        case ConsoleEntryKind::Command:
                        default:                        fg = primaryInk; break;
                    }
                    const keel::f32 tw = MeasureMonoWidth(&canvas, ln.text.as_ref(), fontSize);
                    canvas.DrawTextBoxStyled(
                        ln.text.as_ref(),
                        Rect(drawBaseX, y, keel::max(1.0f, tw + 4.0f), lineHeight),
                        fontSize,
                        fg,
                        FontStyle::Monospace,
                        0.0f,
                        0.5f
                    );
                }
            }
        }
    }

    canvas.PopClip(); // innerClip

    // Scrollbars, floating Search Bar, Zoom Badge, and Jump-to-Bottom pill
    canvas.PushClip(Rect(
        bounds.x + bevelInset,
        bounds.y + bevelInset,
        keel::max(0.0f, bounds.w - bevelInset * 2.0f),
        keel::max(0.0f, bounds.h - bevelInset * 2.0f)
    ));

    if (vgeom.visible) {
        Scrollbar::DrawVertical(canvas, vgeom, st.vscroll, sbMetrics, theme);
    }
    if (hgeom.visible) {
        Scrollbar::DrawHorizontal(canvas, hgeom, st.hscroll, sbMetrics, theme);
    }
    if (vgeom.visible && hgeom.visible) {
        const keel::f32 cw = sbMetrics.trackWidth + sbMetrics.margin;
        theme.Painter().DrawScrollbarCorner(
            canvas,
            theme,
            Rect(bounds.Right() - cw, bounds.Bottom() - cw, cw, cw)
        );
    }

    // Inline Search Bar (`Ctrl+F`)
    const Rect searchRect = st.searchOpen
        ? ComputeSearchBarRect(bounds, vgeom.visible, sbReserve, theme)
        : Rect{};
    if (searchRect.w > 0.0f) {
        const ComponentMetrics scm = theme.GetMetrics(UiSize::Xs);
        theme.Painter().DrawSurfaceBg(canvas, theme, SurfacePaintParams{
            .rect = searchRect,
            .role = SurfaceRole::Raised,
            .radius = scm.cornerRadius + 2.0f,
            .explicitRadius = true,
            .bg = pal.surfaceElevated,
            .border = pal.border,
            .borderWidth = 1.0f,
            .explicitBorder = true,
            .elevation = Elevation::Sm
        });
        theme.Painter().DrawSurfaceFrame(canvas, theme, SurfacePaintParams{
            .rect = searchRect,
            .role = SurfaceRole::Raised,
            .radius = scm.cornerRadius + 2.0f,
            .explicitRadius = true,
            .bg = pal.surfaceElevated,
            .border = pal.border,
            .borderWidth = 1.0f,
            .explicitBorder = true
        });

        const keel::f32 btnSz = keel::max(18.0f, searchRect.h - 6.0f);
        const keel::f32 btnY = searchRect.y + (searchRect.h - btnSz) * 0.5f;
        const Rect closeR(searchRect.Right() - 3.0f - btnSz, btnY, btnSz, btnSz);
        const Rect nextR(closeR.x - 2.0f - btnSz, btnY, btnSz, btnSz);
        const Rect prevR(nextR.x - 2.0f - btnSz, btnY, btnSz, btnSz);

        char cntBuf[32]{};
        const keel::StringRef cntTxt = st.searchQuery.empty()
            ? keel::StringRef{}
            : (st.searchMatches.empty()
                ? keel::StringRef("0/0")
                : keel::format_buf(cntBuf, "{}/{}", st.searchActiveIdx + 1u, st.searchMatches.size()));
        const keel::f32 cntW = cntTxt.empty() ? 0.0f : (MeasureUiWidth(&canvas, cntTxt, scm.fontSize) + 8.0f);
        const Rect inputR(
            searchRect.x + 4.0f,
            btnY,
            keel::max(36.0f, prevR.x - cntW - (searchRect.x + 6.0f)),
            btnSz
        );

        theme.Painter().DrawFrame(canvas, theme, FrameKind::Input, FramePaintParams{
            .rect = inputR,
            .radius = scm.cornerRadius,
            .explicitRadius = true,
            .bg = pal.inputBackground,
            .border = st.searchInputFocused ? pal.focusRing : pal.inputBorder,
            .borderWidth = 1.0f,
            .explicitBorder = true,
            .focused = st.searchInputFocused,
            .accent = pal.accent
        });

        const Rect qTextR(inputR.x + 5.0f, inputR.y, keel::max(1.0f, inputR.w - 10.0f), inputR.h);
        if (st.searchQuery.empty()) {
            const keel::StringRef findPh = !p->strings.findPlaceholder.empty()
                ? p->strings.findPlaceholder
                : keel::StringRef("Find...");
            canvas.DrawTextBox(findPh, qTextR, scm.fontSize, pal.textMuted, 0.0f, 0.5f);
        } else {
            canvas.PushClip(qTextR);
            const keel::f32 qw = MeasureUiWidth(&canvas, st.searchQuery.as_ref(), scm.fontSize);
            if (st.searchInputFocused && st.searchSelectAll) {
                canvas.DrawRect(Rect(qTextR.x, inputR.y + 2.0f, keel::min(qTextR.w, qw + 2.0f), inputR.h - 4.0f), selBg);
            }
            canvas.DrawTextBox(st.searchQuery.as_ref(), qTextR, scm.fontSize, pal.textPrimary, 0.0f, 0.5f);
            if (st.searchInputFocused && !st.searchSelectAll && p->ctx != nullptr && p->ctx->IsCursorVisible()) {
                const keel::f32 qx = qTextR.x + qw;
                canvas.DrawRect(Rect(qx, inputR.y + 3.0f, 1.5f, inputR.h - 6.0f), pal.caret);
            }
            canvas.PopClip();
        }

        if (!cntTxt.empty()) {
            const Color cntCol = st.searchMatches.empty() ? errorInk : pal.textSecondary;
            canvas.DrawTextBox(
                cntTxt,
                Rect(inputR.Right() + 2.0f, searchRect.y, cntW, searchRect.h),
                scm.fontSize,
                cntCol,
                0.5f,
                0.5f
            );
        }

        auto drawSearchIconBtn = [&](Rect r, Icon ic, keel::i32 btnIdx) {
            const bool hov = (st.searchHoveredBtn == btnIdx);
            if (hov) {
                (void)theme.Painter().DrawSelectionHighlight(canvas, theme, SelectionPaintParams{
                    .rect = r,
                    .radius = scm.cornerRadius,
                    .hovered = true,
                    .hostBg = pal.surfaceElevated
                });
            }
            const keel::f32 icSz = keel::min(12.0f, r.h - 4.0f);
            ic.Draw(canvas, Rect(r.Center().x - icSz * 0.5f, r.Center().y - icSz * 0.5f, icSz, icSz), pal.textPrimary);
        };
        drawSearchIconBtn(prevR, Icon::ChevronUp(), 0);
        drawSearchIconBtn(nextR, Icon::ChevronDown(), 1);
        drawSearchIconBtn(closeR, Icon::Close(), 2);
    }

    // Floating Zoom Reset Badge (`120%`)
    if (opts.enableZoom) {
        const Rect zrect = ComputeZoomBadgeRect(
            bounds,
            p->zoom,
            vgeom.visible,
            sbReserve,
            searchRect,
            &canvas,
            theme
        );
        if (zrect.w > 0.0f) {
            const ComponentMetrics zcm = theme.GetMetrics(UiSize::Xs);
            const VariantColors zvc = theme.GetVariant(UiVariant::Secondary);
            const Color zbg = st.zoomBadgePressed
                ? zvc.bgActive
                : (st.zoomBadgeHovered ? zvc.bgHover : zvc.bg);
            const Color zborder = (zvc.border.a > 0u) ? zvc.border : pal.border;
            theme.Painter().DrawFrame(canvas, theme, FrameKind::Button, FramePaintParams{
                .rect = zrect,
                .radius = zcm.cornerRadius,
                .explicitRadius = false,
                .bg = zbg,
                .border = zborder,
                .borderWidth = 1.0f,
                .explicitBorder = false,
                .hovered = st.zoomBadgeHovered,
                .pressed = st.zoomBadgePressed
            });
            const keel::f32 shift = theme.Painter().GetButtonContentOffset(
                theme,
                st.zoomBadgePressed,
                false,
                false
            );
            char zbuf[16]{};
            const keel::StringRef ztxt = keel::format_buf(zbuf, "{}%", keel::round_i32(p->zoom * 100.0f));
            theme.Painter().DrawControlText(
                canvas,
                theme,
                ztxt,
                Rect(zrect.x + shift, zrect.y + shift, zrect.w, zrect.h),
                zcm.fontSize,
                zvc.text,
                false,
                0.5f,
                0.5f
            );
        }
    }

    // Floating "Jump to bottom" pill when new output arrived while scrolled up
    if (st.unreadBelow && st.lastJumpPillRect.w > 0.0f) {
        const ComponentMetrics jcm = theme.GetMetrics(UiSize::Xs);
        const VariantColors pvc = theme.GetVariant(UiVariant::Primary);
        const Color pbg = st.jumpPillHovered ? pvc.bgHover : pvc.bg;
        theme.Painter().DrawFrame(canvas, theme, FrameKind::Badge, FramePaintParams{
            .rect = st.lastJumpPillRect,
            .radius = st.lastJumpPillRect.h * 0.5f,
            .explicitRadius = true,
            .bg = pbg,
            .border = pvc.border,
            .borderWidth = pvc.borderWidth,
            .explicitBorder = pvc.borderWidth > 0.0f,
            .hovered = st.jumpPillHovered,
            .elevation = Elevation::Sm
        });
        const keel::f32 icSz = 11.0f;
        const Rect icR(
            st.lastJumpPillRect.x + 7.0f,
            st.lastJumpPillRect.Center().y - icSz * 0.5f,
            icSz,
            icSz
        );
        Icon::ChevronDown().Draw(canvas, icR, pvc.text);
        theme.Painter().DrawControlText(
            canvas,
            theme,
            !p->newOutputLabel.empty() ? p->newOutputLabel : keel::StringRef("New output"),
            Rect(icR.Right() + 3.0f, st.lastJumpPillRect.y, st.lastJumpPillRect.Right() - icR.Right() - 8.0f, st.lastJumpPillRect.h),
            jcm.fontSize,
            pvc.text,
            false,
            0.0f,
            0.5f
        );
    }

    canvas.PopClip();
    canvas.PopClip(); // bounds
}

ConsoleResponse RunConsoleImpl(
    Context& ctx,
    ConsoleBuffer& buffer,
    bool forceReadOnly,
    const ConsoleOptions& opts,
    keel::SourceLocation loc
) {
    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiTheme& theme = ctx.GetTheme();
    auto& st = ctx.GetOrCreateState<ConsolePersistState>(id);

    const bool interactivePrompt = !forceReadOnly && !opts.readOnly && opts.showPrompt;
    const keel::StringRef livePrompt = interactivePrompt ? opts.prompt.text : keel::StringRef{};
    const keel::usize pfxLen = livePrompt.size();

    // Sync ring-buffer trimming offset (`BaseOrdinal`) so active selection & scroll stay anchored
    const keel::u64 curBaseOrdinal = buffer.BaseOrdinal();
    if (curBaseOrdinal > st.lastBaseOrdinal) {
        const keel::u64 trimmed = curBaseOrdinal - st.lastBaseOrdinal;
        if (st.lastFilterMask == kConsoleFilterAll && st.hasSel) {
            const keel::usize trimLines = keel::as<keel::usize>(trimmed);
            if (st.selAnchor.line < trimLines && st.selActive.line < trimLines) {
                ClearConsoleSelection(st);
            } else {
                st.selAnchor.line = (st.selAnchor.line >= trimLines) ? (st.selAnchor.line - trimLines) : 0u;
                st.selActive.line = (st.selActive.line >= trimLines) ? (st.selActive.line - trimLines) : 0u;
            }
        }
        st.lastBaseOrdinal = curBaseOrdinal;
    } else if (curBaseOrdinal < st.lastBaseOrdinal) {
        st.lastBaseOrdinal = curBaseOrdinal;
    }

    const bool bufferChanged = (st.lastFilterRev != buffer.Revision()) || (st.lastFilterMask != opts.filterMask);
    const bool wasPinnedAtBottom = (st.lastMaxScrollY <= 2.0f) || (st.scrollY >= st.lastMaxScrollY - 6.0f);
    if (bufferChanged) {
        RebuildFilteredLines(buffer, st, opts.filterMask);
        if (buffer.Empty()) {
            ClearConsoleSelection(st);
            st.scrollX = 0.0f;
            st.scrollY = 0.0f;
            st.unreadBelow = false;
        } else if (opts.autoScroll && wasPinnedAtBottom) {
            st.pendingScrollBottom = true;
            st.unreadBelow = false;
        } else if (!wasPinnedAtBottom) {
            st.unreadBelow = true;
        }
    }

    if (buffer.ScrollToBottomEpoch() != st.seenScrollEpoch) {
        st.seenScrollEpoch = buffer.ScrollToBottomEpoch();
        st.pendingScrollBottom = true;
        st.unreadBelow = false;
    }
    if (interactivePrompt && !st.wasShowingPrompt && wasPinnedAtBottom) {
        st.pendingScrollBottom = true;
    }
    st.wasShowingPrompt = interactivePrompt;

    auto applyZoomChange = [&](keel::f32 targetZoom, keel::f32 curMaxScrollY) {
        const keel::f32 clamped = keel::round(
            keel::clamp(targetZoom, ConsoleBuffer::kMinZoom, ConsoleBuffer::kMaxZoom) * 100.0f
        ) * 0.01f;
        const keel::f32 prevZ = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
        if (keel::abs(clamped - prevZ) <= 0.001f) {
            return;
        }
        const bool pinned = (curMaxScrollY <= 1.0f) || (st.scrollY >= curMaxScrollY - 4.0f);
        if (pinned) {
            st.pendingScrollBottom = true;
        } else if (prevZ > 0.01f) {
            st.scrollY = keel::max(0.0f, st.scrollY * (clamped / prevZ));
        }
        if (prevZ > 0.01f) {
            st.scrollX = keel::max(0.0f, st.scrollX * (clamped / prevZ));
        }
        if (forceReadOnly) {
            st.readOnlyZoom = clamped;
        } else {
            buffer.SetZoom(clamped);
        }
        st.lastAppliedZoom = clamped;
        st.cachedWidthKey = 0u;
        st.pendingEnsureCaretX = true;
    };

    // Detect external programmatic `buffer.SetZoom(...)` calls and scale scroll proportionally
    if (!forceReadOnly && keel::abs(buffer.Zoom() - st.lastAppliedZoom) > 0.001f) {
        const keel::f32 targetZ = buffer.Zoom();
        const keel::f32 prevZ = st.lastAppliedZoom;
        const bool pinned = (st.lastMaxScrollY <= 1.0f) || (st.scrollY >= st.lastMaxScrollY - 4.0f);
        if (pinned) {
            st.pendingScrollBottom = true;
        } else if (prevZ > 0.01f) {
            st.scrollY = keel::max(0.0f, st.scrollY * (targetZ / prevZ));
        }
        if (prevZ > 0.01f) {
            st.scrollX = keel::max(0.0f, st.scrollX * (targetZ / prevZ));
        }
        st.lastAppliedZoom = targetZ;
        st.cachedWidthKey = 0u;
        st.pendingEnsureCaretX = true;
    }

    const keel::f32 zoom = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
    const keel::f32 baseFont = keel::max(10.0f, theme.ResolveFontSize(opts.text, TextRole::CodeMedium, activeSize));
    const keel::f32 fontSize = keel::round(baseFont * zoom * 2.0f) * 0.5f;
    const keel::f32 lineHeight = keel::max(fontSize + 4.0f, keel::round(theme.GetLineHeight(fontSize)));

    const keel::usize filteredCount = st.filteredIndices.size();
    const keel::usize promptLineIdx = filteredCount;
    const keel::usize totalVisLines = filteredCount + (interactivePrompt ? 1u : 0u);

    ICanvas* canvas = ctx.GetCanvas();
    const keel::f32 maxHistW = opts.wordWrap ? 0.0f : ComputeMaxHistoryWidth(buffer, st, canvas, fontSize);
    const keel::f32 promptW = (!opts.wordWrap && interactivePrompt)
        ? (MeasureMonoWidth(canvas, livePrompt, fontSize) + MeasureMonoWidth(canvas, buffer.Input(), fontSize) + 18.0f)
        : 0.0f;
    const keel::f32 contentW = opts.wordWrap ? 0.0f : (keel::max(maxHistW, promptW) + kConsolePadX * 2.0f);

    const ScrollbarMetrics sbMetrics = theme.GetScrollbar(activeSize);
    const keel::f32 sbReserve = keel::max(kConsolePadX, sbMetrics.gutter + 2.0f);

    ctx.RegisterFocusable(id, effectiveDisabled);
    if (buffer.FocusEpoch() != st.seenFocusEpoch) {
        st.seenFocusEpoch = buffer.FocusEpoch();
        if (!effectiveDisabled && !forceReadOnly) {
            ctx.RequestFocus(id, FocusReason::Keyboard);
        }
    }

    Response baseRes = ctx.Interact(id);
    ConsoleResponse res{};
    static_cast<Response&>(res) = baseRes;
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    } else {
        res.focused = ctx.IsFocused(id);
    }

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    // Exact visual row count (uses unified cached `wrappedRows` when `opts.wordWrap` is active)
    keel::usize exactRowCount = totalVisLines;
    if (opts.wordWrap && res.rect.w > 48.0f && totalVisLines > 0u) {
        const keel::f32 wrapAvailW = keel::max(48.0f, res.rect.w - kConsolePadX * 2.0f - sbReserve);
        EnsureWrappedLayout(buffer, st, true, wrapAvailW, fontSize, interactivePrompt, livePrompt, canvas);
        exactRowCount = st.wrappedRows.size();
    }
    const keel::f32 contentH = keel::as<keel::f32>(exactRowCount) * lineHeight + kConsolePadY * 2.0f;

    // Ctrl + Mouse Wheel Zoom (consumed before 2D scrollbars)
    if (!effectiveDisabled && opts.enableZoom && res.hovered && ctx.GetKeyModifiers().ctrl) {
        const Vec2 wheel = ctx.GetMouseWheel();
        if (keel::abs(wheel.y) > 0.001f) {
            applyZoomChange(
                (forceReadOnly ? st.readOnlyZoom : buffer.Zoom()) +
                    (wheel.y > 0.0f ? ConsoleBuffer::kZoomStep : -ConsoleBuffer::kZoomStep),
                st.lastMaxScrollY
            );
            ctx.ConsumeMouseWheel();
            ctx.RequestRepaint(2);
        }
    }

    // Coupled 2D Scrollbars (`Horizontal` first so `Shift + Wheel` scrolls X)
    const bool estV = contentH > res.rect.h + 0.5f;
    const bool needH = !opts.wordWrap && ((contentW + (estV ? sbReserve : 0.0f)) > res.rect.w + 0.5f);
    const keel::f32 effTotalH = contentH + (needH ? sbReserve : 0.0f);
    const bool needV = effTotalH > res.rect.h + 0.5f;
    const keel::f32 vCorner = needH ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;
    const keel::f32 hCorner = needV ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;
    const keel::f32 effContentW = opts.wordWrap ? 0.0f : (contentW + (needV ? sbReserve : 0.0f));

    const keel::f32 prevScrollX = st.scrollX;
    const ScrollbarGeometry hgeom = Scrollbar::UpdateHorizontal(
        ctx,
        id,
        res.rect,
        effContentW,
        st.scrollX,
        st.hscroll,
        sbMetrics,
        res.rect,
        hCorner
    );
    if (opts.wordWrap) {
        st.scrollX = 0.0f;
    }

    const keel::f32 prevScrollY = st.scrollY;
    const ScrollbarGeometry vgeom = Scrollbar::UpdateVertical(
        ctx,
        id,
        res.rect,
        effTotalH,
        st.scrollY,
        st.vscroll,
        sbMetrics,
        res.rect,
        vCorner
    );
    st.lastMaxScrollY = vgeom.maxScroll;

    if (st.pendingScrollBottom) {
        st.scrollY = vgeom.maxScroll;
        st.pendingScrollBottom = false;
        st.unreadBelow = false;
        ctx.RequestRepaint(2);
    } else if (st.scrollY != prevScrollY || st.scrollX != prevScrollX) {
        if (st.scrollY >= vgeom.maxScroll - 6.0f) {
            st.unreadBelow = false;
        }
        ctx.RequestRepaint(2);
    }

    const keel::f32 rightInset = vgeom.visible ? sbReserve : kConsolePadX;
    const keel::f32 bottomInset = hgeom.visible ? sbReserve : kConsolePadY;
    const Rect textRect(
        res.rect.x + kConsolePadX,
        res.rect.y + kConsolePadY,
        keel::max(1.0f, res.rect.w - kConsolePadX - rightInset),
        keel::max(1.0f, res.rect.h - kConsolePadY - bottomInset)
    );

    if (st.pendingEnsureCaretX && interactivePrompt && !opts.wordWrap && textRect.w > 8.0f) {
        st.pendingEnsureCaretX = false;
        const keel::usize safeCur = keel::min(buffer.Cursor(), buffer.Input().size());
        const keel::f32 caretLocalX = MeasureMonoWidth(canvas, livePrompt, fontSize) +
                                      MeasureMonoWidth(canvas, buffer.Input().substr(0u, safeCur), fontSize);
        const keel::f32 margin = 20.0f;
        if (caretLocalX - st.scrollX > textRect.w - margin) {
            st.scrollX = keel::clamp(caretLocalX - textRect.w + margin, 0.0f, hgeom.maxScroll);
        } else if (caretLocalX < st.scrollX + 8.0f) {
            st.scrollX = keel::clamp(keel::max(0.0f, caretLocalX - margin), 0.0f, hgeom.maxScroll);
        }
    }

    // Search match rebuild & active match scroll helper
    if (st.searchOpen) {
        RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt);
    }
    auto scrollToSearchMatch = [&](keel::usize matchIdx) {
        if (matchIdx >= st.searchMatches.size()) return;
        const ConsoleSearchMatch& m = st.searchMatches[matchIdx];
        keel::usize visualRow = m.visLine;
        if (opts.wordWrap && m.visLine + 1u < st.lineFirstWrapRow.size()) {
            const keel::usize r0 = st.lineFirstWrapRow[m.visLine];
            const keel::usize r1 = st.lineFirstWrapRow[m.visLine + 1u];
            visualRow = r0;
            for (keel::usize r = r0; r < r1 && r < st.wrappedRows.size(); ++r) {
                const ConsoleWrappedSegment& seg = st.wrappedRows[r];
                if (m.startCol >= seg.byteStart && m.startCol < seg.byteStart + seg.byteLen) {
                    visualRow = r;
                    break;
                }
            }
        }
        const keel::f32 targetY = keel::as<keel::f32>(visualRow) * lineHeight;
        if (targetY < st.scrollY || targetY + lineHeight > st.scrollY + textRect.h) {
            st.scrollY = keel::clamp(targetY - textRect.h * 0.35f, 0.0f, vgeom.maxScroll);
        }
        ctx.RequestRepaint(2);
    };

    // Compute overlay chrome hit rects inside Console
    const Vec2 mouse = ctx.GetMousePos();
    st.lastSearchBarRect = (st.searchOpen && opts.enableSearch)
        ? ComputeSearchBarRect(res.rect, vgeom.visible, sbReserve, theme)
        : Rect{};
    if (st.lastSearchBarRect.w > 0.0f) {
        const ComponentMetrics scm = theme.GetMetrics(UiSize::Xs);
        const keel::f32 btnSz = keel::max(18.0f, st.lastSearchBarRect.h - 6.0f);
        const keel::f32 btnY = st.lastSearchBarRect.y + (st.lastSearchBarRect.h - btnSz) * 0.5f;
        st.lastSearchCloseRect = Rect(st.lastSearchBarRect.Right() - 3.0f - btnSz, btnY, btnSz, btnSz);
        st.lastSearchNextRect = Rect(st.lastSearchCloseRect.x - 2.0f - btnSz, btnY, btnSz, btnSz);
        st.lastSearchPrevRect = Rect(st.lastSearchNextRect.x - 2.0f - btnSz, btnY, btnSz, btnSz);
        char cntBuf[32]{};
        const keel::StringRef cntTxt = st.searchQuery.empty()
            ? keel::StringRef{}
            : (st.searchMatches.empty()
                ? keel::StringRef("0/0")
                : keel::format_buf(cntBuf, "{}/{}", st.searchActiveIdx + 1u, st.searchMatches.size()));
        const keel::f32 cntW = cntTxt.empty() ? 0.0f : (MeasureUiWidth(canvas, cntTxt, scm.fontSize) + 8.0f);
        st.lastSearchInputRect = Rect(
            st.lastSearchBarRect.x + 4.0f,
            btnY,
            keel::max(36.0f, st.lastSearchPrevRect.x - cntW - (st.lastSearchBarRect.x + 6.0f)),
            btnSz
        );
    } else {
        st.lastSearchInputRect = {};
        st.lastSearchPrevRect = {};
        st.lastSearchNextRect = {};
        st.lastSearchCloseRect = {};
    }

    const keel::f32 curZoom = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
    st.lastZoomBadgeRect = opts.enableZoom
        ? ComputeZoomBadgeRect(res.rect, curZoom, vgeom.visible, sbReserve, st.lastSearchBarRect, canvas, theme)
        : Rect{};

    const keel::StringRef newOutputLabel = ctx.Tr("guikit.console.new_output", "New output");
    if (st.unreadBelow && res.rect.w > 130.0f && res.rect.h > 48.0f) {
        const ComponentMetrics jcm = theme.GetMetrics(UiSize::Xs);
        const keel::f32 pw = MeasureUiWidth(canvas, newOutputLabel, jcm.fontSize) + 28.0f;
        const keel::f32 ph = keel::max(20.0f, jcm.defaultHeight);
        st.lastJumpPillRect = Rect(
            res.rect.Center().x - pw * 0.5f,
            res.rect.Bottom() - bottomInset - ph - 6.0f,
            pw,
            ph
        );
    } else {
        st.lastJumpPillRect = {};
    }

    // Hit-testing internal floating controls (Search Bar, Zoom Badge, Jump Pill)
    const bool overSearchBar = !effectiveDisabled && res.hovered && st.lastSearchBarRect.w > 0.0f && st.lastSearchBarRect.Contains(mouse);
    const bool overZoomBadge = !effectiveDisabled && res.hovered && !overSearchBar &&
                               st.lastZoomBadgeRect.w > 0.0f && st.lastZoomBadgeRect.Contains(mouse);
    const bool overJumpPill = !effectiveDisabled && res.hovered && !overSearchBar && !overZoomBadge &&
                              st.lastJumpPillRect.w > 0.0f && st.lastJumpPillRect.Contains(mouse);
    const bool overScrollbar =
        (vgeom.visible && vgeom.hitTrackRect.Contains(mouse)) ||
        (hgeom.visible && hgeom.hitTrackRect.Contains(mouse));

    keel::i32 nextSearchHov = -1;
    if (overSearchBar) {
        if (st.lastSearchPrevRect.Contains(mouse)) nextSearchHov = 0;
        else if (st.lastSearchNextRect.Contains(mouse)) nextSearchHov = 1;
        else if (st.lastSearchCloseRect.Contains(mouse)) nextSearchHov = 2;
    }
    if (nextSearchHov != st.searchHoveredBtn) {
        st.searchHoveredBtn = nextSearchHov;
        ctx.RequestRepaint(2);
    }

    if (st.zoomBadgeHovered != overZoomBadge) {
        st.zoomBadgeHovered = overZoomBadge;
        ctx.RequestRepaint(2);
    }
    if (st.jumpPillHovered != overJumpPill) {
        st.jumpPillHovered = overJumpPill;
        ctx.RequestRepaint(2);
    }

    if (!effectiveDisabled && res.hovered && !overScrollbar) {
        if (overZoomBadge || overJumpPill || nextSearchHov >= 0) {
            ctx.SetCursor(CursorType::Pointer);
        } else {
            ctx.SetCursor(CursorType::Text);
        }
    }

    if (!effectiveDisabled && overSearchBar && ctx.IsMouseClicked(MouseButton::Left)) {
        ctx.RequestFocus(id, FocusReason::Pointer);
        if (nextSearchHov == 0) {
            if (!st.searchMatches.empty()) {
                st.searchActiveIdx = (st.searchActiveIdx == 0u)
                    ? (st.searchMatches.size() - 1u)
                    : (st.searchActiveIdx - 1u);
                scrollToSearchMatch(st.searchActiveIdx);
            }
        } else if (nextSearchHov == 1) {
            if (!st.searchMatches.empty()) {
                st.searchActiveIdx = (st.searchActiveIdx + 1u) % st.searchMatches.size();
                scrollToSearchMatch(st.searchActiveIdx);
            }
        } else if (nextSearchHov == 2) {
            st.searchOpen = false;
            st.searchInputFocused = false;
            st.searchSelectAll = false;
            ctx.RequestRepaint(2);
        } else {
            st.searchInputFocused = true;
            st.searchSelectAll = false;
            ctx.ResetCursorBlink();
            ctx.RequestRepaint(2);
        }
        ctx.ConsumeMouseClick();
    } else if (!effectiveDisabled && overZoomBadge && ctx.IsMouseClicked(MouseButton::Left)) {
        st.zoomBadgePressed = true;
        applyZoomChange(1.0f, vgeom.maxScroll);
        ctx.ConsumeMouseClick();
        ctx.RequestRepaint(2);
    } else if (!effectiveDisabled && overJumpPill && ctx.IsMouseClicked(MouseButton::Left)) {
        st.scrollY = vgeom.maxScroll;
        st.unreadBelow = false;
        ctx.ConsumeMouseClick();
        ctx.RequestRepaint(2);
    } else if (!ctx.IsMouseDown(MouseButton::Left)) {
        if (st.zoomBadgePressed) {
            st.zoomBadgePressed = false;
            ctx.RequestRepaint(2);
        }
    }

    // Hit-test character position in visible console lines (handles both horizontal scroll and `wordWrap`)
    auto hitTestTextPos = [&](Vec2 pt) -> ConsoleTextPos {
        if (totalVisLines == 0u) {
            return {};
        }
        const keel::f32 relY = (pt.y - textRect.y) + st.scrollY;
        if (opts.wordWrap && !st.wrappedRows.empty()) {
            const keel::usize rowIdx = (relY <= 0.0f)
                ? 0u
                : keel::min(st.wrappedRows.size() - 1u, keel::as<keel::usize>(keel::floor(relY / lineHeight)));
            const ConsoleWrappedSegment& seg = st.wrappedRows[rowIdx];
            const keel::String full = BuildVisibleLineText(buffer, st, seg.visLineIdx, interactivePrompt, livePrompt);
            const keel::StringRef slice = full.as_ref().substr(
                keel::min(seg.byteStart, full.size()),
                keel::min(seg.byteLen, full.size() - keel::min(seg.byteStart, full.size()))
            );
            const keel::f32 relX = pt.x - textRect.x;
            const keel::usize segCol = HitTestMonoCol(canvas, slice, relX, fontSize);
            return ConsoleTextPos{.line = seg.visLineIdx, .col = seg.byteStart + segCol};
        }
        const keel::usize lineIdx = (relY <= 0.0f)
            ? 0u
            : keel::min(totalVisLines - 1u, keel::as<keel::usize>(keel::floor(relY / lineHeight)));
        const keel::String full = BuildVisibleLineText(buffer, st, lineIdx, interactivePrompt, livePrompt);
        const keel::f32 relX = (pt.x - textRect.x) + st.scrollX;
        const keel::usize col = HitTestMonoCol(canvas, full.as_ref(), relX, fontSize);
        return ConsoleTextPos{.line = lineIdx, .col = col};
    };

    // Mouse Click & Drag Selection inside console body
    if (!effectiveDisabled && res.hovered && !overScrollbar && !overSearchBar && !overZoomBadge && !overJumpPill &&
        ctx.IsMouseClicked(MouseButton::Left)) {
        ctx.RequestFocus(id, FocusReason::Pointer);
        st.searchInputFocused = false;
        if (!forceReadOnly && buffer.HasCompletions()) {
            buffer.ClearCompletions();
        }

        const ConsoleTextPos hit = hitTestTextPos(mouse);
        const keel::f64 now = ctx.GetCurrentTime();
        const keel::f32 dist = (mouse - st.lastClickPos).Length();
        if ((now - st.lastClickSec) <= 0.35 && dist <= 6.0f) {
            st.clickStreak = keel::as<keel::u8>((st.clickStreak % 3u) + 1u);
        } else {
            st.clickStreak = 1u;
        }
        st.lastClickSec = now;
        st.lastClickPos = mouse;

        if (st.clickStreak == 2u) {
            const keel::String line = BuildVisibleLineText(buffer, st, hit.line, interactivePrompt, livePrompt);
            keel::usize w0 = hit.col;
            keel::usize w1 = hit.col;
            while (w0 > 0u && IsConsoleWordChar(line[PrevUtf8Pos(line.as_ref(), w0)])) {
                w0 = PrevUtf8Pos(line.as_ref(), w0);
            }
            while (w1 < line.size() && IsConsoleWordChar(line[w1])) {
                w1 = NextUtf8Pos(line.as_ref(), w1);
            }
            st.hasSel = true;
            st.selAnchor = ConsoleTextPos{.line = hit.line, .col = w0};
            st.selActive = ConsoleTextPos{.line = hit.line, .col = w1};
            st.draggingSel = false;
            if (interactivePrompt && hit.line == promptLineIdx && w1 >= pfxLen) {
                ConsoleInternalAccess::MutateInputRaw(
                    buffer,
                    keel::String::from(buffer.Input()),
                    keel::min(w1 - pfxLen, buffer.Input().size())
                );
            }
        } else if (st.clickStreak >= 3u) {
            const keel::usize len = VisibleLineByteLength(buffer, st, hit.line, interactivePrompt, livePrompt);
            st.hasSel = true;
            st.selAnchor = ConsoleTextPos{.line = hit.line, .col = 0u};
            st.selActive = ConsoleTextPos{.line = hit.line, .col = len};
            st.draggingSel = false;
        } else {
            st.hasSel = true;
            st.selAnchor = hit;
            st.selActive = hit;
            st.draggingSel = true;
            if (interactivePrompt && hit.line == promptLineIdx) {
                const keel::usize nextCur = (hit.col > pfxLen) ? keel::min(hit.col - pfxLen, buffer.Input().size()) : 0u;
                ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(buffer.Input()), nextCur);
            }
        }
        ctx.ResetCursorBlink();
        ctx.RequestRepaint(2);
    }

    if (st.draggingSel) {
        if (ctx.IsMouseDown(MouseButton::Left)) {
            const ConsoleTextPos hit = hitTestTextPos(mouse);
            st.selActive = hit;
            if (interactivePrompt && hit.line == promptLineIdx) {
                const keel::usize nextCur = (hit.col > pfxLen) ? keel::min(hit.col - pfxLen, buffer.Input().size()) : 0u;
                ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(buffer.Input()), nextCur);
            }
            if (mouse.y < textRect.y && st.scrollY > 0.0f) {
                st.scrollY = keel::max(0.0f, st.scrollY - lineHeight * 0.5f);
            } else if (mouse.y > textRect.Bottom() && st.scrollY < vgeom.maxScroll) {
                st.scrollY = keel::min(vgeom.maxScroll, st.scrollY + lineHeight * 0.5f);
            }
            if (!opts.wordWrap) {
                if (mouse.x < textRect.x && st.scrollX > 0.0f) {
                    st.scrollX = keel::max(0.0f, st.scrollX - fontSize);
                } else if (mouse.x > textRect.Right() && st.scrollX < hgeom.maxScroll) {
                    st.scrollX = keel::min(hgeom.maxScroll, st.scrollX + fontSize);
                }
            }
            ctx.RequestRepaint(2);
        } else {
            st.draggingSel = false;
            if (!HasConsoleSelection(st)) {
                ClearConsoleSelection(st);
            }
        }
    }

    // Selection extraction & prompt mutation helpers
    auto extractSelection = [&]() -> keel::String {
        if (!HasConsoleSelection(st) || totalVisLines == 0u) {
            return {};
        }
        ConsoleTextPos a{};
        ConsoleTextPos b{};
        NormalizedConsoleSelection(st, a, b);
        if (a.line >= totalVisLines) {
            return {};
        }
        b.line = keel::min(b.line, totalVisLines - 1u);

        keel::String out;
        for (keel::usize l = a.line; l <= b.line; ++l) {
            const keel::String line = BuildVisibleLineText(buffer, st, l, interactivePrompt, livePrompt);
            const keel::usize c0 = (l == a.line) ? keel::min(a.col, line.size()) : 0u;
            const keel::usize c1 = (l == b.line) ? keel::min(b.col, line.size()) : line.size();
            if (c1 > c0) {
                out.append(line.as_ref().substr(c0, c1 - c0));
            }
            if (l < b.line) {
                out.push_back('\n');
            }
        }
        return out;
    };

    auto deletePromptSelectionIfAny = [&]() -> bool {
        if (!interactivePrompt || !HasConsoleSelection(st)) return false;
        ConsoleTextPos a{};
        ConsoleTextPos b{};
        NormalizedConsoleSelection(st, a, b);
        if (a.line != promptLineIdx || b.line != promptLineIdx) {
            ClearConsoleSelection(st);
            return false;
        }
        const keel::StringRef curIn = buffer.Input();
        const keel::usize s0 = (a.col > pfxLen) ? keel::min(a.col - pfxLen, curIn.size()) : 0u;
        const keel::usize s1 = (b.col > pfxLen) ? keel::min(b.col - pfxLen, curIn.size()) : 0u;
        if (s1 > s0) {
            keel::String next = keel::String::from(curIn.substr(0u, s0));
            next.append(curIn.substr(s1));
            ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), s0);
        }
        ClearConsoleSelection(st);
        return s1 > s0;
    };

    auto setPromptCaret = [&](keel::usize bytePos, bool extendSel) {
        const keel::StringRef curIn = buffer.Input();
        const keel::usize clamped = ClampUtf8Pos(curIn, bytePos);
        if (extendSel) {
            if (!st.hasSel) {
                st.hasSel = true;
                st.selAnchor = ConsoleTextPos{.line = promptLineIdx, .col = pfxLen + buffer.Cursor()};
            }
            st.selActive = ConsoleTextPos{.line = promptLineIdx, .col = pfxLen + clamped};
        } else {
            ClearConsoleSelection(st);
        }
        ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(curIn), clamped);
        st.pendingEnsureCaretX = true;
    };

    auto insertIntoPrompt = [&](keel::StringRef utf8) {
        if (utf8.empty() || !interactivePrompt) return;
        (void)deletePromptSelectionIfAny();
        const keel::StringRef curIn = buffer.Input();
        const keel::usize safeCur = keel::min(buffer.Cursor(), curIn.size());
        keel::String next = keel::String::from(curIn.substr(0u, safeCur));
        next.append(utf8);
        next.append(curIn.substr(safeCur));
        ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), safeCur + utf8.size());
        st.browsingHistory = false;
        st.pendingEnsureCaretX = true;
    };

    bool scrollToPromptNow = false;
    bool echoedLineNow = false;
    auto submitCommandText = [&](keel::StringRef cmdText) {
        const bool isBlank = IsConsoleBlankOrWhitespace(cmdText);
        if (!isBlank) {
            buffer.PushHistory(cmdText);
        }
        if (opts.autoEchoCommand) {
            buffer.AppendCommand(livePrompt, cmdText, opts.promptVariant);
            RebuildFilteredLines(buffer, st, opts.filterMask);
            echoedLineNow = true;
        }
        scrollToPromptNow = true;
        if (!isBlank || opts.submitEmpty) {
            res.submitted = true;
            res.submittedCommand = ctx.AllocString(cmdText);
        }
    };

    auto submitPromptCommand = [&]() {
        if (!interactivePrompt) return;
        const bool hadInput = !buffer.Input().empty();
        const keel::String cmd = keel::String::from(buffer.Input());
        buffer.ClearInput();
        buffer.ClearCompletions();
        ClearConsoleSelection(st);
        st.browsingHistory = false;
        st.historyDraft.clear();
        st.historyPrefix.clear();
        st.scrollX = 0.0f;
        if (hadInput) {
            res.inputChanged = true;
        }
        submitCommandText(cmd.as_ref());
    };

    auto drainPendingPasteQueue = [&]() {
        while (!res.submitted && st.pendingPasteHead < st.pendingPasteCommands.size()) {
            const keel::usize idx = st.pendingPasteHead++;
            submitCommandText(st.pendingPasteCommands[idx].as_ref());
        }
        if (st.pendingPasteHead >= st.pendingPasteCommands.size()) {
            st.pendingPasteCommands.clear();
            st.pendingPasteHead = 0u;
            if (!st.pendingPasteTail.empty()) {
                const keel::String tail = keel::move(st.pendingPasteTail);
                st.pendingPasteTail.clear();
                insertIntoPrompt(tail.as_ref());
                scrollToPromptNow = true;
                res.inputChanged = true;
            }
        } else {
            ctx.RequestRepaint(2);
        }
    };

    auto pasteClipboard = [&]() {
        if (!interactivePrompt) return;
        const keel::String clip = ctx.GetClipboardText();
        if (clip.empty()) return;
        buffer.ClearCompletions();

        const keel::usize firstNl = clip.as_ref().find('\n');
        if (firstNl == keel::StringRef::npos) {
            keel::String clean;
            clean.reserve(clip.size());
            for (keel::usize i = 0u; i < clip.size(); ++i) {
                if (clip[i] != '\r') {
                    clean.push_back(clip[i]);
                }
            }
            if (!clean.empty()) {
                insertIntoPrompt(clean.as_ref());
                scrollToPromptNow = true;
                res.inputChanged = true;
            }
            return;
        }

        keel::usize firstLen = firstNl;
        if (firstLen > 0u && clip[firstLen - 1u] == '\r') --firstLen;
        insertIntoPrompt(clip.as_ref().substr(0u, firstLen));

        if (st.pendingPasteHead >= st.pendingPasteCommands.size()) {
            st.pendingPasteCommands.clear();
            st.pendingPasteHead = 0u;
        }
        keel::usize start = firstNl + 1u;
        for (keel::usize i = start; i < clip.size(); ++i) {
            if (clip[i] == '\n') {
                keel::usize len = i - start;
                if (len > 0u && clip[start + len - 1u] == '\r') --len;
                st.pendingPasteCommands.push_back(keel::String::from(clip.as_ref().substr(start, len)));
                start = i + 1u;
            }
        }
        if (start < clip.size()) {
            keel::usize tailLen = clip.size() - start;
            if (tailLen > 0u && clip[start + tailLen - 1u] == '\r') --tailLen;
            st.pendingPasteTail = keel::String::from(clip.as_ref().substr(start, tailLen));
        } else {
            st.pendingPasteTail.clear();
        }

        submitPromptCommand();
        drainPendingPasteQueue();
    };

    // Built-in Right-Click Context Menu (localized via `ctx.GetStrings()`)
    const UiStrings& uiStr = ctx.GetStrings();
    if (!effectiveDisabled && opts.enableContextMenu) {
        if (auto menu = ContextMenuOnRightClick(ctx, baseRes, {.size = UiSize::Sm})) {
            const bool hasSelNow = HasConsoleSelection(st);
            if (!forceReadOnly && !opts.readOnly) {
                ConsoleTextPos sa{};
                ConsoleTextPos sb{};
                NormalizedConsoleSelection(st, sa, sb);
                const bool canCutPrompt = interactivePrompt && hasSelNow &&
                                          sa.line == promptLineIdx && sb.line == promptLineIdx;
                if (menu.Item(uiStr.cut, {.shortcut = "Ctrl+X", .disabled = !canCutPrompt})) {
                    const keel::String sel = extractSelection();
                    if (!sel.empty()) {
                        ctx.SetClipboardText(sel.as_ref());
                    }
                    if (deletePromptSelectionIfAny()) {
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    ctx.RequestFocus(id, FocusReason::Pointer);
                }
            }
            if (menu.Item(uiStr.copy, {.shortcut = "Ctrl+C", .icon = Icon::Copy(), .disabled = !hasSelNow})) {
                const keel::String sel = extractSelection();
                if (!sel.empty()) {
                    ctx.SetClipboardText(sel.as_ref());
                }
            }
            if (!forceReadOnly && !opts.readOnly) {
                if (menu.Item(uiStr.paste, {.shortcut = "Ctrl+V", .disabled = !interactivePrompt})) {
                    pasteClipboard();
                    ctx.RequestFocus(id, FocusReason::Pointer);
                }
            }
            if (menu.Item(uiStr.selectAll, {.shortcut = "Ctrl+A", .disabled = totalVisLines == 0u})) {
                const keel::usize lastLen = VisibleLineByteLength(buffer, st, totalVisLines - 1u, interactivePrompt, livePrompt);
                st.hasSel = true;
                st.selAnchor = ConsoleTextPos{.line = 0u, .col = 0u};
                st.selActive = ConsoleTextPos{.line = totalVisLines - 1u, .col = lastLen};
                ctx.RequestRepaint(2);
            }
            if (opts.enableSearch) {
                menu.Separator();
                if (menu.Item(uiStr.findPlaceholder, {.shortcut = "Ctrl+F", .icon = Icon::Search()})) {
                    st.searchOpen = true;
                    st.searchInputFocused = true;
                    st.searchSelectAll = !st.searchQuery.empty();
                    ctx.RequestFocus(id, FocusReason::Pointer);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                }
            }
            if (opts.enableZoom) {
                menu.Separator();
                const keel::f32 zNow = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
                if (menu.Item(ctx.Tr("guikit.console.zoom_in", "Zoom In"), {.shortcut = "Ctrl+=", .disabled = zNow >= ConsoleBuffer::kMaxZoom - 0.005f})) {
                    applyZoomChange(zNow + ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                }
                if (menu.Item(ctx.Tr("guikit.console.zoom_out", "Zoom Out"), {.shortcut = "Ctrl+-", .disabled = zNow <= ConsoleBuffer::kMinZoom + 0.005f})) {
                    applyZoomChange(zNow - ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                }
                if (menu.Item(uiStr.reset, {.shortcut = "Ctrl+0", .disabled = keel::abs(zNow - 1.0f) <= 0.005f})) {
                    applyZoomChange(1.0f, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                }
            }
            if (!forceReadOnly) {
                menu.Separator();
                if (menu.Item(uiStr.clear, {.icon = Icon::Trash()})) {
                    ClearConsoleSelection(st);
                    ClearPendingPasteQueue(st);
                    buffer.ClearCompletions();
                    st.scrollX = 0.0f;
                    st.scrollY = 0.0f;
                    st.unreadBelow = false;
                    buffer.Clear();
                    RebuildFilteredLines(buffer, st, opts.filterMask);
                    res.cleared = true;
                }
            }
        }
    }

    // Caret Tab-Completion Overlay Popup (`ConsoleBuffer::SetCompletions` with >= 2 candidates)
    // Uses `id` as popup owner (like `Select`) so `ctx.IsFocused(id)` remains active while popup is open.
    if (!effectiveDisabled && interactivePrompt && buffer.Completions().size() > 1u) {
        const keel::u64 curCompRev = ConsoleInternalAccess::CompletionRevision(buffer);
        if (st.seenCompRev != curCompRev) {
            st.seenCompRev = curCompRev;
            st.compSelectedIdx = 0u;
            st.compScrollY = 0.0f;
            st.compHoveredIdx = -1;
            st.wasCompPopupOpen = false;
        } else if (st.wasCompPopupOpen && !ctx.IsPopupOpen(id)) {
            // Dismissed by BeginFrame outside-click or Escape key
            buffer.ClearCompletions();
            st.wasCompPopupOpen = false;
        }
    } else {
        if (st.wasCompPopupOpen && ctx.IsPopupOpen(id)) {
            ctx.ClosePopup();
        }
        st.wasCompPopupOpen = false;
    }

    // Keyboard & Text Input Handling
    if (!effectiveDisabled && res.focused) {
        const bool textWritable = (st.searchOpen && st.searchInputFocused) || interactivePrompt;
        ctx.RegisterCustomTextEdit(id, /*multiline=*/true, /*readOnly=*/!textWritable);

        if (st.searchOpen && st.searchInputFocused) {
            const keel::Array<keel::String> pendingText = ctx.ConsumePendingTextInput();
            bool queryEdited = false;
            for (keel::usize i = 0u; i < pendingText.size(); ++i) {
                if (!pendingText[i].empty()) {
                    if (st.searchSelectAll) {
                        st.searchQuery.clear();
                        st.searchSelectAll = false;
                    }
                    st.searchQuery.append(pendingText[i].as_ref());
                    queryEdited = true;
                }
            }
            if (queryEdited) {
                RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt);
                st.searchActiveIdx = 0u;
                if (!st.searchMatches.empty()) {
                    scrollToSearchMatch(0u);
                }
                ctx.ResetCursorBlink();
                ctx.RequestRepaint(2);
            }
        } else if (interactivePrompt) {
            const keel::Array<keel::String> pendingText = ctx.ConsumePendingTextInput();
            for (keel::usize i = 0u; i < pendingText.size(); ++i) {
                if (!pendingText[i].empty()) {
                    insertIntoPrompt(pendingText[i].as_ref());
                    if (buffer.HasCompletions()) {
                        buffer.ClearCompletions();
                        st.wasCompPopupOpen = false;
                        if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                    }
                    scrollToPromptNow = true;
                    res.inputChanged = true;
                }
            }
        } else {
            (void)ctx.ConsumePendingTextInput();
        }

        ctx.ProcessPendingKeys([&](Key key, KeyModifiers mods) -> bool {
            const bool ctrl = mods.ctrl || mods.super;

            // `Ctrl + F`: open / focus inline search bar
            if (opts.enableSearch && ctrl && !mods.alt && key == Key::F) {
                st.searchOpen = true;
                st.searchInputFocused = true;
                if (HasConsoleSelection(st)) {
                    keel::String sel = extractSelection();
                    if (!sel.empty() && sel.as_ref().find('\n') == keel::StringRef::npos) {
                        st.searchQuery = keel::move(sel);
                    }
                }
                st.searchSelectAll = !st.searchQuery.empty();
                RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt);
                ctx.ResetCursorBlink();
                ctx.RequestRepaint(2);
                return true;
            }

            // Search bar keyboard controls when search input is focused
            if (st.searchOpen && st.searchInputFocused) {
                if (key == Key::Escape) {
                    st.searchOpen = false;
                    st.searchInputFocused = false;
                    st.searchSelectAll = false;
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctrl && !mods.alt && key == Key::A) {
                    st.searchSelectAll = !st.searchQuery.empty();
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctrl && !mods.alt && key == Key::C && st.searchSelectAll && !st.searchQuery.empty()) {
                    ctx.SetClipboardText(st.searchQuery.as_ref());
                    return true;
                }
                if (ctrl && !mods.alt && key == Key::V) {
                    const keel::String clip = ctx.GetClipboardText();
                    if (!clip.empty()) {
                        if (st.searchSelectAll) {
                            st.searchQuery.clear();
                            st.searchSelectAll = false;
                        }
                        for (keel::usize ci = 0u; ci < clip.size(); ++ci) {
                            if (clip[ci] == '\r' || clip[ci] == '\n') break;
                            st.searchQuery.push_back(clip[ci]);
                        }
                        RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt);
                        st.searchActiveIdx = 0u;
                        if (!st.searchMatches.empty()) {
                            scrollToSearchMatch(0u);
                        }
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                    }
                    return true;
                }
                if (key == Key::Enter || key == Key::NumpadEnter || key == Key::F3) {
                    st.searchSelectAll = false;
                    if (!st.searchMatches.empty()) {
                        if (mods.shift) {
                            st.searchActiveIdx = (st.searchActiveIdx == 0u)
                                ? (st.searchMatches.size() - 1u)
                                : (st.searchActiveIdx - 1u);
                        } else {
                            st.searchActiveIdx = (st.searchActiveIdx + 1u) % st.searchMatches.size();
                        }
                        scrollToSearchMatch(st.searchActiveIdx);
                    }
                    return true;
                }
                if (key == Key::Backspace || key == Key::Delete) {
                    if (!st.searchQuery.empty()) {
                        if (ctrl || st.searchSelectAll) {
                            st.searchQuery.clear();
                            st.searchSelectAll = false;
                        } else if (key == Key::Backspace) {
                            const keel::usize prev = PrevUtf8Pos(st.searchQuery.as_ref(), st.searchQuery.size());
                            st.searchQuery = keel::String::from(st.searchQuery.as_ref().substr(0u, prev));
                        }
                        RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt);
                        st.searchActiveIdx = 0u;
                        if (!st.searchMatches.empty()) {
                            scrollToSearchMatch(0u);
                        }
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                    }
                    return true;
                }
            }

            // Tab-completion popup keyboard navigation (`Up`, `Down`, `Tab`, `Enter`, `Escape`)
            if (interactivePrompt && buffer.Completions().size() > 1u) {
                const keel::usize nComp = buffer.Completions().size();
                const keel::f32 compFont = keel::max(11.0f, theme.ResolveFontSize(UiText{}, TextRole::CodeMedium, activeSize));
                const keel::f32 compRowH = keel::max(22.0f, keel::round(compFont + 8.0f));
                const keel::f32 visH = keel::as<keel::f32>(keel::min<keel::usize>(kMaxVisibleCompletions, nComp)) * compRowH;
                auto ensureCompVisible = [&]() {
                    const keel::f32 top = keel::as<keel::f32>(st.compSelectedIdx) * compRowH;
                    if (top < st.compScrollY) {
                        st.compScrollY = top;
                    } else if (top + compRowH > st.compScrollY + visH) {
                        st.compScrollY = top + compRowH - visH;
                    }
                };
                if (key == Key::Down) {
                    st.compSelectedIdx = (st.compSelectedIdx + 1u) % nComp;
                    ensureCompVisible();
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (key == Key::Up) {
                    st.compSelectedIdx = (st.compSelectedIdx == 0u) ? (nComp - 1u) : (st.compSelectedIdx - 1u);
                    ensureCompVisible();
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (key == Key::Tab || key == Key::Enter || key == Key::NumpadEnter) {
                    ConsoleInternalAccess::AcceptCompletion(buffer, st.compSelectedIdx);
                    st.wasCompPopupOpen = false;
                    if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                    st.pendingEnsureCaretX = true;
                    scrollToPromptNow = true;
                    res.inputChanged = true;
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (key == Key::Escape) {
                    buffer.ClearCompletions();
                    st.wasCompPopupOpen = false;
                    if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                    ctx.RequestRepaint(2);
                    return true;
                }
            }

            // Keyboard Zoom (`Ctrl + =/+`, `Ctrl + -`, `Ctrl + 0`)
            if (opts.enableZoom && ctrl && !mods.alt) {
                const keel::f32 zNow = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
                if (key == Key::Equal || key == Key::NumpadAdd) {
                    applyZoomChange(zNow + ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (key == Key::Minus || key == Key::NumpadSubtract) {
                    applyZoomChange(zNow - ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (key == Key::Digit0 || key == Key::Numpad0) {
                    applyZoomChange(1.0f, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                    return true;
                }
            }

            // Smart `Ctrl + C`: copy selection if non-empty, otherwise cancel pending paste queue / request execution interrupt
            if (ctrl && !mods.alt && key == Key::C) {
                if (HasConsoleSelection(st)) {
                    const keel::String sel = extractSelection();
                    if (!sel.empty()) {
                        ctx.SetClipboardText(sel.as_ref());
                    }
                } else {
                    ClearPendingPasteQueue(st);
                    if (opts.busy) {
                        res.interruptRequested = true;
                    }
                }
                return true;
            }

            // `Ctrl + A`: first selects current prompt command, second selects entire console transcript
            if (ctrl && !mods.alt && key == Key::A) {
                const bool promptAllSelected =
                    interactivePrompt && !buffer.Input().empty() && HasConsoleSelection(st) &&
                    st.selAnchor.line == promptLineIdx && st.selActive.line == promptLineIdx &&
                    ((st.selAnchor.col == pfxLen && st.selActive.col == pfxLen + buffer.Input().size()) ||
                     (st.selActive.col == pfxLen && st.selAnchor.col == pfxLen + buffer.Input().size()));
                if (interactivePrompt && !buffer.Input().empty() && !promptAllSelected) {
                    st.hasSel = true;
                    st.selAnchor = ConsoleTextPos{.line = promptLineIdx, .col = pfxLen};
                    st.selActive = ConsoleTextPos{.line = promptLineIdx, .col = pfxLen + buffer.Input().size()};
                    ConsoleInternalAccess::MutateInputRaw(
                        buffer,
                        keel::String::from(buffer.Input()),
                        buffer.Input().size()
                    );
                    st.pendingEnsureCaretX = true;
                } else if (totalVisLines > 0u) {
                    const keel::usize lastLen = VisibleLineByteLength(
                        buffer, st, totalVisLines - 1u, interactivePrompt, livePrompt
                    );
                    st.hasSel = true;
                    st.selAnchor = ConsoleTextPos{.line = 0u, .col = 0u};
                    st.selActive = ConsoleTextPos{.line = totalVisLines - 1u, .col = lastLen};
                }
                ctx.RequestRepaint(2);
                return true;
            }

            // Page scrolling
            if (key == Key::PageUp) {
                st.scrollY = keel::max(0.0f, st.scrollY - keel::max(lineHeight, textRect.h - lineHeight));
                ctx.RequestRepaint(2);
                return true;
            }
            if (key == Key::PageDown) {
                st.scrollY = keel::min(vgeom.maxScroll, st.scrollY + keel::max(lineHeight, textRect.h - lineHeight));
                if (st.scrollY >= vgeom.maxScroll - 6.0f) {
                    st.unreadBelow = false;
                }
                ctx.RequestRepaint(2);
                return true;
            }

            if (!interactivePrompt) {
                if (key == Key::Escape && st.searchOpen) {
                    st.searchOpen = false;
                    st.searchInputFocused = false;
                    ctx.RequestRepaint(2);
                    return true;
                }
                return false;
            }

            // Clipboard Paste (`Ctrl + V`)
            if (ctrl && !mods.alt && key == Key::V) {
                pasteClipboard();
                return true;
            }

            // Clipboard Cut (`Ctrl + X`)
            if (ctrl && !mods.alt && key == Key::X) {
                if (HasConsoleSelection(st)) {
                    const keel::String sel = extractSelection();
                    if (!sel.empty()) {
                        ctx.SetClipboardText(sel.as_ref());
                    }
                    if (deletePromptSelectionIfAny()) {
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                }
                return true;
            }

            switch (key) {
                case Key::Enter:
                case Key::NumpadEnter:
                    submitPromptCommand();
                    return true;

                case Key::Escape:
                    if (st.searchOpen) {
                        st.searchOpen = false;
                        st.searchInputFocused = false;
                        ctx.RequestRepaint(2);
                    } else if (!buffer.Input().empty() || HasConsoleSelection(st)) {
                        buffer.ClearInput();
                        ClearConsoleSelection(st);
                        st.browsingHistory = false;
                        st.historyPrefix.clear();
                        st.scrollX = 0.0f;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    return true;

                case Key::Backspace: {
                    if (HasConsoleSelection(st)) {
                        if (deletePromptSelectionIfAny()) {
                            buffer.ClearCompletions();
                            st.pendingEnsureCaretX = true;
                            scrollToPromptNow = true;
                            res.inputChanged = true;
                            return true;
                        }
                    }
                    const keel::StringRef curIn = buffer.Input();
                    if (buffer.Cursor() > 0u) {
                        const keel::usize delFrom = ctrl
                            ? PrevWordPos(curIn, buffer.Cursor())
                            : PrevUtf8Pos(curIn, buffer.Cursor());
                        keel::String next = keel::String::from(curIn.substr(0u, delFrom));
                        next.append(curIn.substr(buffer.Cursor()));
                        ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), delFrom);
                        buffer.ClearCompletions();
                        st.browsingHistory = false;
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    return true;
                }

                case Key::Delete: {
                    if (HasConsoleSelection(st)) {
                        if (deletePromptSelectionIfAny()) {
                            buffer.ClearCompletions();
                            st.pendingEnsureCaretX = true;
                            scrollToPromptNow = true;
                            res.inputChanged = true;
                            return true;
                        }
                    }
                    const keel::StringRef curIn = buffer.Input();
                    if (buffer.Cursor() < curIn.size()) {
                        const keel::usize delTo = ctrl
                            ? NextWordPos(curIn, buffer.Cursor())
                            : NextUtf8Pos(curIn, buffer.Cursor());
                        keel::String next = keel::String::from(curIn.substr(0u, buffer.Cursor()));
                        next.append(curIn.substr(delTo));
                        ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), buffer.Cursor());
                        buffer.ClearCompletions();
                        st.browsingHistory = false;
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    return true;
                }

                case Key::Left: {
                    const keel::usize target = ctrl
                        ? PrevWordPos(buffer.Input(), buffer.Cursor())
                        : PrevUtf8Pos(buffer.Input(), buffer.Cursor());
                    setPromptCaret(target, mods.shift);
                    scrollToPromptNow = true;
                    return true;
                }

                case Key::Right: {
                    const keel::usize target = ctrl
                        ? NextWordPos(buffer.Input(), buffer.Cursor())
                        : NextUtf8Pos(buffer.Input(), buffer.Cursor());
                    setPromptCaret(target, mods.shift);
                    scrollToPromptNow = true;
                    return true;
                }

                case Key::Home:
                    setPromptCaret(0u, mods.shift);
                    scrollToPromptNow = true;
                    return true;

                case Key::End:
                    setPromptCaret(buffer.Input().size(), mods.shift);
                    scrollToPromptNow = true;
                    return true;

                case Key::Up: {
                    const keel::ArrayRef<keel::String> hist = buffer.History();
                    if (!hist.empty()) {
                        if (!st.browsingHistory) {
                            st.historyDraft = keel::String::from(buffer.Input());
                            st.historyPrefix = keel::String::from(buffer.Input().substr(0u, buffer.Cursor()));
                            st.historyIdx = hist.size();
                            st.browsingHistory = true;
                        }
                        keel::usize idx = st.historyIdx;
                        while (idx > 0u) {
                            --idx;
                            if (st.historyPrefix.empty() ||
                                hist[idx].as_ref().starts_with(st.historyPrefix.as_ref())) {
                                st.historyIdx = idx;
                                ConsoleInternalAccess::MutateInputRaw(
                                    buffer,
                                    hist[idx].clone(),
                                    hist[idx].size()
                                );
                                ClearConsoleSelection(st);
                                st.pendingEnsureCaretX = true;
                                scrollToPromptNow = true;
                                res.inputChanged = true;
                                break;
                            }
                        }
                    }
                    return true;
                }

                case Key::Down: {
                    if (st.browsingHistory) {
                        const keel::ArrayRef<keel::String> hist = buffer.History();
                        keel::usize idx = st.historyIdx + 1u;
                        bool found = false;
                        while (idx < hist.size()) {
                            if (st.historyPrefix.empty() ||
                                hist[idx].as_ref().starts_with(st.historyPrefix.as_ref())) {
                                st.historyIdx = idx;
                                ConsoleInternalAccess::MutateInputRaw(
                                    buffer,
                                    hist[idx].clone(),
                                    hist[idx].size()
                                );
                                found = true;
                                break;
                            }
                            ++idx;
                        }
                        if (!found) {
                            st.historyIdx = hist.size();
                            ConsoleInternalAccess::MutateInputRaw(
                                buffer,
                                st.historyDraft.clone(),
                                st.historyDraft.size()
                            );
                            st.browsingHistory = false;
                            st.historyPrefix.clear();
                        }
                        ClearConsoleSelection(st);
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    return true;
                }

                case Key::Tab:
                    res.completionRequested = true;
                    res.completionInput = ctx.AllocString(buffer.Input());
                    res.completionCursor = buffer.Cursor();
                    return true;

                default:
                    return false;
            }
        });
    }

    // Drain queued lines from multi-line clipboard paste one command per frame when prompt is active (`interactivePrompt`)
    if (!effectiveDisabled && interactivePrompt && !res.submitted &&
        (st.pendingPasteHead < st.pendingPasteCommands.size() || !st.pendingPasteTail.empty())) {
        drainPendingPasteQueue();
    }

    // Materialize Caret Tab-Completion Popup AFTER keyboard input so `Up`/`Down`/`Escape`/`Tab`
    // take effect on the exact same frame (zero 1-frame lag or ghost popup frame).
    const bool hasCompPopup = !effectiveDisabled && interactivePrompt && buffer.Completions().size() > 1u;
    if (hasCompPopup) {
        if (st.compSelectedIdx >= buffer.Completions().size()) {
            st.compSelectedIdx = 0u;
        }

        const ComponentMetrics ccm = theme.GetMetrics(activeSize);
        const keel::f32 compFont = keel::max(11.0f, theme.ResolveFontSize(UiText{}, TextRole::CodeMedium, activeSize));
        const keel::f32 compRowH = keel::max(22.0f, keel::round(compFont + 8.0f));
        const keel::ArrayRef<keel::String> cands = buffer.Completions();
        keel::f32 maxCandW = 120.0f;
        for (keel::usize i = 0u; i < cands.size(); ++i) {
            maxCandW = keel::max(maxCandW, MeasureMonoWidth(canvas, cands[i].as_ref(), compFont));
        }
        const keel::f32 popW = keel::clamp(keel::ceil(maxCandW + 28.0f), 148.0f, 380.0f);
        const keel::usize visRows = keel::min<keel::usize>(kMaxVisibleCompletions, cands.size());
        const keel::f32 popH = keel::as<keel::f32>(visRows) * compRowH + 8.0f;

        const keel::f32 effScrollY = scrollToPromptNow ? vgeom.maxScroll : st.scrollY;
        const keel::f32 clampedSY = keel::clamp(effScrollY, 0.0f, vgeom.maxScroll);
        const keel::f32 clampedSX = opts.wordWrap ? 0.0f : keel::clamp(st.scrollX, 0.0f, hgeom.maxScroll);
        const keel::usize repStart = keel::min(ConsoleInternalAccess::ReplaceStart(buffer), buffer.Input().size());
        keel::f32 anchorX = textRect.x - clampedSX +
                            MeasureMonoWidth(canvas, livePrompt, fontSize) +
                            MeasureMonoWidth(canvas, buffer.Input().substr(0u, repStart), fontSize);
        keel::f32 promptY = textRect.y + keel::as<keel::f32>(promptLineIdx) * lineHeight - clampedSY;
        if (opts.wordWrap && promptLineIdx + 1u < st.lineFirstWrapRow.size() && !st.wrappedRows.empty()) {
            const keel::usize r0 = st.lineFirstWrapRow[promptLineIdx];
            const keel::usize r1 = st.lineFirstWrapRow[promptLineIdx + 1u];
            const keel::usize absRep = pfxLen + repStart;
            const keel::String fullPrompt = BuildVisibleLineText(buffer, st, promptLineIdx, interactivePrompt, livePrompt);
            keel::usize targetRow = r0;
            for (keel::usize r = r0; r < r1 && r < st.wrappedRows.size(); ++r) {
                const ConsoleWrappedSegment& seg = st.wrappedRows[r];
                const keel::usize segEnd = seg.byteStart + seg.byteLen;
                if (absRep >= seg.byteStart && (absRep < segEnd || r + 1u == r1)) {
                    targetRow = r;
                    break;
                }
            }
            if (targetRow < st.wrappedRows.size()) {
                const ConsoleWrappedSegment& seg = st.wrappedRows[targetRow];
                const keel::usize clampedRep = keel::clamp(absRep, seg.byteStart, fullPrompt.size());
                anchorX = textRect.x + MeasureMonoWidth(
                    canvas,
                    fullPrompt.as_ref().substr(seg.byteStart, clampedRep - seg.byteStart),
                    fontSize
                );
                promptY = textRect.y + keel::as<keel::f32>(targetRow) * lineHeight - clampedSY;
            }
        }

        const Rect vp = ctx.GetPopupViewportRect();
        keel::f32 px = anchorX;
        keel::f32 py = promptY + lineHeight + 3.0f;
        if (vp.w > 0.0f) {
            px = keel::clamp(px, vp.x + 6.0f, keel::max(vp.x + 6.0f, vp.Right() - popW - 6.0f));
        }
        if (vp.h > 0.0f && py + popH > vp.Bottom() - 6.0f && promptY - popH - 3.0f >= vp.y + 6.0f) {
            py = promptY - popH - 3.0f;
        }
        const Rect popupRect(keel::round(px), keel::round(py), popW, popH);
        const Rect contentR(popupRect.x + 4.0f, popupRect.y + 4.0f, popupRect.w - 8.0f, popupRect.h - 8.0f);
        const keel::f32 maxCompScroll = keel::max(0.0f, keel::as<keel::f32>(cands.size()) * compRowH - contentR.h);
        st.compScrollY = keel::clamp(st.compScrollY, 0.0f, maxCompScroll);

        ctx.OpenPopup(id, popupRect, Rect(anchorX, promptY, 4.0f, lineHeight));
        st.wasCompPopupOpen = true;

        // Pointer interaction inside completion popup
        {
            auto hitScope = ctx.ScopedOverlayHitCheck(id, OverlayLayer::Popup);
            const keel::i32 prevCompHov = st.compHoveredIdx;
            st.compHoveredIdx = -1;
            if (popupRect.Contains(mouse)) {
                const Vec2 wheel = ctx.GetMouseWheel();
                if (keel::abs(wheel.y) > 0.001f && maxCompScroll > 0.5f) {
                    st.compScrollY = keel::clamp(st.compScrollY - wheel.y * compRowH * 2.0f, 0.0f, maxCompScroll);
                    ctx.ConsumeMouseWheel();
                    ctx.RequestRepaint(2);
                }
                if (contentR.Contains(mouse)) {
                    const keel::usize idx = keel::as<keel::usize>(
                        keel::max(0.0f, keel::floor((mouse.y - contentR.y + st.compScrollY) / compRowH))
                    );
                    if (idx < cands.size()) {
                        st.compHoveredIdx = keel::as<keel::i32>(idx);
                        ctx.SetCursor(CursorType::Pointer);
                    }
                }
                if (ctx.IsMouseClicked(MouseButton::Left)) {
                    if (st.compHoveredIdx >= 0) {
                        ConsoleInternalAccess::AcceptCompletion(buffer, keel::as<keel::usize>(st.compHoveredIdx));
                        st.wasCompPopupOpen = false;
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                        ctx.ClosePopup();
                    }
                    ctx.ConsumeMouseClick();
                    ctx.RequestFocus(id, FocusReason::Pointer);
                    ctx.RequestRepaint(2);
                }
            } else if (ctx.IsMouseClicked(MouseButton::Left) || ctx.IsMouseClicked(MouseButton::Right)) {
                buffer.ClearCompletions();
                st.wasCompPopupOpen = false;
                ctx.ClosePopup();
                ctx.RequestRepaint(2);
            }
            if (st.compHoveredIdx != prevCompHov) {
                ctx.RequestRepaint(2);
            }
        }

        if (buffer.Completions().size() > 1u) {
            const keel::usize selIdx = st.compSelectedIdx;
            const keel::i32 hovIdx = st.compHoveredIdx;
            const keel::f32 scrollSnap = st.compScrollY;
            const keel::f32 popRadius = ccm.cornerRadius + 2.0f;
            keel::StringRef* arenaItems = ctx.GetArena().create_array<keel::StringRef>(cands.size());
            for (keel::usize i = 0u; i < cands.size(); ++i) {
                arenaItems[i] = ctx.AllocString(cands[i].as_ref());
            }
            const keel::ArrayRef<keel::StringRef> itemsRef(arenaItems, cands.size());

            ctx.SetOpenPopupVisualHash(detail::HashArgs(
                popupRect.x,
                popupRect.y,
                popupRect.w,
                popupRect.h,
                selIdx,
                hovIdx,
                scrollSnap,
                itemsRef.size(),
                ConsoleInternalAccess::CompletionRevision(buffer)
            ));

            ctx.RegisterOverlay([itemsRef, popupRect, contentR, compRowH, compFont, selIdx, hovIdx, scrollSnap, popRadius, theme](ICanvas& c) {
                const ThemePalette& pal = theme.palette;
                theme.Painter().DrawSurfaceBg(c, theme, SurfacePaintParams{
                    .rect = popupRect,
                    .role = SurfaceRole::Raised,
                    .radius = popRadius,
                    .explicitRadius = true,
                    .bg = pal.surfaceElevated,
                    .border = pal.border,
                    .borderWidth = 1.0f,
                    .explicitBorder = true,
                    .elevation = Elevation::Md
                });
                theme.Painter().DrawSurfaceFrame(c, theme, SurfacePaintParams{
                    .rect = popupRect,
                    .role = SurfaceRole::Raised,
                    .radius = popRadius,
                    .explicitRadius = true,
                    .bg = pal.surfaceElevated,
                    .border = pal.border,
                    .borderWidth = 1.0f,
                    .explicitBorder = true
                });

                c.PushClip(contentR);
                for (keel::usize i = 0u; i < itemsRef.size(); ++i) {
                    const keel::f32 ry = contentR.y + keel::as<keel::f32>(i) * compRowH - scrollSnap;
                    if (ry + compRowH < contentR.y || ry > contentR.Bottom()) continue;
                    const Rect rowR(contentR.x, ry, contentR.w, compRowH);
                    const bool isSel = (i == selIdx);
                    const bool isHov = (keel::as<keel::i32>(i) == hovIdx);
                    const bool solidHl = (isSel || isHov) && theme.Painter().DrawSelectionHighlight(c, theme, SelectionPaintParams{
                        .rect = rowR,
                        .radius = keel::max(0.0f, popRadius - 2.0f),
                        .hovered = isHov,
                        .selected = isSel,
                        .hostBg = pal.surfaceElevated
                    });
                    const Color fg = solidHl
                        ? pal.accentText
                        : theme.EnsureReadableInk(pal.textPrimary, pal.surfaceElevated);
                    c.DrawTextBoxStyled(
                        itemsRef[i],
                        Rect(rowR.x + 8.0f, rowR.y, keel::max(1.0f, rowR.w - 16.0f), rowR.h),
                        compFont,
                        fg,
                        FontStyle::Monospace,
                        0.0f,
                        0.5f
                    );
                }
                c.PopClip();
            });
        }
    }

    if (scrollToPromptNow) {
        st.scrollY = vgeom.maxScroll;
        st.pendingScrollBottom = true;
        st.unreadBelow = false;
        ctx.ResetCursorBlink();
        ctx.RequestRepaint(2);
    }

    // Create & populate `NodeType::Console` scene-graph node
    ConsoleOptions optsCopy = opts;
    optsCopy.prompt = ctx.AllocText(opts.prompt);
    optsCopy.emptyPlaceholder = ctx.AllocText(opts.emptyPlaceholder);
    optsCopy.text = ctx.AllocText(opts.text);
    optsCopy.label = ctx.AllocText(opts.label);
    optsCopy.description = ctx.AllocText(opts.description);
    optsCopy.error = ctx.AllocText(opts.error);
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }

    const ControlSpec ctrl = EffectiveConsoleControl(optsCopy, activeSize, theme);
    Node* node = ctx.CreateNode(NodeType::Console, id, effectiveDisabled);

    auto* payload = ctx.AllocPayload<ConsoleRenderPayload>();
    payload->buffer = &buffer;
    payload->state = &st;
    payload->ctx = &ctx;
    payload->id = id;
    payload->opts = optsCopy;
    payload->livePrompt = optsCopy.prompt.text;
    payload->showPrompt = interactivePrompt;
    payload->effectiveDisabled = effectiveDisabled;
    payload->zoom = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
    payload->fontSize = fontSize;
    payload->lineHeight = lineHeight;
    payload->contentW = contentW;
    payload->totalLinesF = keel::as<keel::f32>(totalVisLines);
    payload->sbMetrics = sbMetrics;
    payload->sbReserve = sbReserve;
    payload->strings = uiStr;
    payload->newOutputLabel = ctx.AllocString(newOutputLabel);
    node->SetPayload(payload);

    const bool cursorBlink = res.focused && ctx.IsCursorVisible();
    const keel::u64 selHash = HasConsoleSelection(st)
        ? detail::HashArgs(st.selAnchor.line, st.selAnchor.col, st.selActive.line, st.selActive.col)
        : keel::u64(0u);
    node->visualHash = detail::HashArgs(
        buffer.Revision(),
        st.filteredIndices.size(),
        buffer.InputRevision(),
        buffer.Cursor(),
        buffer.HasCompletions(),
        payload->zoom,
        st.scrollX,
        st.scrollY,
        selHash,
        cursorBlink,
        res.hovered,
        res.focused,
        effectiveDisabled,
        interactivePrompt,
        optsCopy.promptVariant,
        optsCopy.diagnosticStyle,
        optsCopy.filterMask,
        optsCopy.wordWrap,
        st.vscroll.hovered,
        st.vscroll.dragging,
        st.hscroll.hovered,
        st.hscroll.dragging,
        st.zoomBadgeHovered,
        st.zoomBadgePressed,
        st.unreadBelow,
        st.jumpPillHovered,
        st.searchOpen,
        st.searchInputFocused,
        st.searchSelectAll,
        st.searchHoveredBtn,
        st.searchActiveIdx,
        st.searchQuery.as_ref(),
        uiStr.findPlaceholder
    );

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* /*c*/, const UiTheme& th) noexcept -> Vec2 {
        if (!n) return {360.0f, 180.0f};
        const auto* d = n->As<ConsoleRenderPayload>();
        if (!d) return {360.0f, 180.0f};
        Vec2 boxDims{
            keel::max(0.0f, d->opts.intrinsicSize.x),
            keel::max(0.0f, d->opts.intrinsicSize.y)
        };
        if (d->opts.width.IsFixed()) {
            boxDims.x = d->opts.width.Dp();
        } else if (n->widthMode == SizeMode::Stretch && availableWidth > 0.0f) {
            boxDims.x = availableWidth;
        }
        if (d->opts.height.IsFixed()) {
            boxDims.y = d->opts.height.Dp();
        }
        const ControlSpec cs = EffectiveConsoleControl(d->opts, n->uiSize, th);
        return Control::Measure(boxDims, cs, th);
    };
    node->renderFn = &RenderConsoleNode;
    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = !effectiveDisabled && ctx.IsFocusVisible(id);

    Control::SetupNode(ctx, node, ctrl);

    res.changed = res.submitted || res.inputChanged || res.cleared || echoedLineNow;
    res.searchOpen = st.searchOpen;
    res.scrollX = st.scrollX;
    res.scrollY = st.scrollY;
    res.maxScrollY = vgeom.maxScroll;
    res.zoom = payload->zoom;
    res.zoomBadgeRect = st.lastZoomBadgeRect;
    return res;
}

} // namespace

ConsoleResponse detail::Console::Run(
    Context& ctx,
    ConsoleBuffer& buffer,
    const ConsoleOptions& opts,
    keel::SourceLocation loc
) {
    return RunConsoleImpl(ctx, buffer, /*forceReadOnly=*/false, opts, loc);
}

ConsoleResponse detail::Console::RunReadOnly(
    Context& ctx,
    const ConsoleBuffer& buffer,
    const ConsoleOptions& opts,
    keel::SourceLocation loc
) {
    return RunConsoleImpl(ctx, const_cast<ConsoleBuffer&>(buffer), /*forceReadOnly=*/true, opts, loc);
}

} // namespace guikit
