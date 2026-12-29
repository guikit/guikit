#include "text_area_internal.hpp"
#include "guikit/display/text.hpp"
#include "guikit/engine/anchored_overlay.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/layout/row.hpp"

namespace guikit {

namespace detail::ta_impl {

keel::StringRef ExtractCodeWithoutLineComment(
    keel::StringRef lineText,
    keel::StringRef commentPrefix
) noexcept {
    keel::usize start = 0u;
    while (start < lineText.size() && (lineText[start] == ' ' || lineText[start] == '\t' || lineText[start] == '\r')) {
        ++start;
    }
    if (start >= lineText.size()) {
        return {};
    }
    const keel::StringRef sub = lineText.substr(start);
    if (sub.starts_with("/*") || sub.starts_with("*/") || sub.starts_with("%{") || sub.starts_with("%}")) {
        return {};
    }

    bool inQuotes = false;
    char quoteChar = '\0';
    keel::usize codeLen = sub.size();
    for (keel::usize i = 0u; i < sub.size(); ++i) {
        const char c = sub[i];
        if (inQuotes) {
            if (c == '\\' && i + 1u < sub.size()) {
                ++i;
                continue;
            }
            if (c == quoteChar) {
                inQuotes = false;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            inQuotes = true;
            quoteChar = c;
            continue;
        }
        if (!commentPrefix.empty() && sub.substr(i).starts_with(commentPrefix)) {
            codeLen = i;
            break;
        }
        if (commentPrefix.empty() && sub.substr(i).starts_with("//")) {
            codeLen = i;
            break;
        }
    }

    keel::StringRef code = sub.substr(0u, codeLen);
    while (!code.empty() && (code.back() == ' ' || code.back() == '\t' || code.back() == '\r')) {
        code.remove_suffix(1u);
    }
    if (code == "{" || code == "}" || code == "};" || code == "}," || code == ";" || code == ")" || code == "]") {
        return {};
    }
    return code;
}

bool HasCodeBeforeOffsetOnLine(
    keel::StringRef docText,
    const LogicalLine& ll,
    keel::usize cursorOffset
) noexcept {
    if (cursorOffset <= ll.startOffset) {
        return false;
    }
    const keel::usize len = keel::min(cursorOffset - ll.startOffset, ll.length);
    const keel::StringRef prefix = docText.substr(ll.startOffset, len);
    for (char c : prefix) {
        if (c != ' ' && c != '\t' && c != '\r') {
            return true;
        }
    }
    return false;
}

namespace {

keel::StringRef ExtractLeadingIdentifierOrKey(keel::StringRef code) noexcept {
    keel::usize i = 0u;
    while (i < code.size() && (code[i] == ' ' || code[i] == '\t' || code[i] == '(' || code[i] == '[' || code[i] == '*' || code[i] == '&')) {
        ++i;
    }
    if (i >= code.size()) return {};
    if (code[i] == '"') {
        const keel::usize start = i++;
        while (i < code.size() && code[i] != '"') {
            if (code[i] == '\\' && i + 1u < code.size()) ++i;
            ++i;
        }
        if (i < code.size()) ++i;
        return code.substr(start, i - start);
    }
    if (IsIdentStart(code[i])) {
        const keel::usize start = i++;
        while (i < code.size() && IsIdentChar(code[i])) ++i;
        return code.substr(start, i - start);
    }
    return {};
}

keel::StringRef ExtractAssignedTargetIdentifier(keel::StringRef code) noexcept {
    const keel::StringRef lead = ExtractLeadingIdentifierOrKey(code);
    if (lead == "for" || lead == "while" || lead == "if" || lead == "elif" ||
        lead == "else" || lead == "switch" || lead == "return" || lead == "function" ||
        lead == "def" || lead == "class" || lead == "rule" || lead == "when" ||
        lead == "emit" || lead == "alert") {
        return {};
    }

    keel::i32 parenDepth = 0;
    keel::usize eqPos = keel::StringRef::npos;
    for (keel::usize i = 0u; i < code.size(); ++i) {
        const char c = code[i];
        if (c == '(' || c == '[') ++parenDepth;
        else if (c == ')' || c == ']') { if (parenDepth > 0) --parenDepth; }
        else if (c == '=' && parenDepth == 0) {
            const char prev = (i > 0u) ? code[i - 1u] : '\0';
            const char next = (i + 1u < code.size()) ? code[i + 1u] : '\0';
            if (prev != '=' && prev != '!' && prev != '<' && prev != '>' && next != '=') {
                eqPos = i;
                break;
            }
        }
    }
    if (eqPos == keel::StringRef::npos || eqPos == 0u) return {};

    keel::usize p = eqPos;
    if (code[p - 1u] == '+' || code[p - 1u] == '-' || code[p - 1u] == '*' ||
        code[p - 1u] == '/' || code[p - 1u] == '|' || code[p - 1u] == '&' || code[p - 1u] == '^') {
        --p;
    }
    while (p > 0u && (code[p - 1u] == ' ' || code[p - 1u] == '\t')) --p;
    if (p > 0u && (code[p - 1u] == ')' || code[p - 1u] == ']')) {
        const char closeBr = code[p - 1u];
        const char openBr = (closeBr == ')') ? '(' : '[';
        keel::i32 depth = 0;
        while (p > 0u) {
            --p;
            if (code[p] == closeBr) ++depth;
            else if (code[p] == openBr) {
                --depth;
                if (depth == 0) break;
            }
        }
        while (p > 0u && (code[p - 1u] == ' ' || code[p - 1u] == '\t')) --p;
    }
    const keel::usize endIdent = p;
    while (p > 0u && IsIdentChar(code[p - 1u])) --p;
    if (endIdent > p && IsIdentStart(code[p])) {
        return code.substr(p, endIdent - p);
    }
    return {};
}

bool DoesLineMatchBaselineSignature(keel::StringRef currentCode, keel::StringRef baselineCode) noexcept {
    if (currentCode.empty()) return false;
    if (baselineCode.empty()) return true;
    if (currentCode == baselineCode) return true;
    const keel::StringRef baseTarget = ExtractAssignedTargetIdentifier(baselineCode);
    if (!baseTarget.empty()) {
        return ExtractAssignedTargetIdentifier(currentCode) == baseTarget;
    }
    const keel::StringRef baseLead = ExtractLeadingIdentifierOrKey(baselineCode);
    const keel::StringRef curLead = ExtractLeadingIdentifierOrKey(currentCode);
    return !baseLead.empty() && (curLead == baseLead);
}

} // namespace

keel::usize ResolveTrackedCodeLine(
    keel::StringRef docText,
    keel::ArrayRef<LogicalLine> logicalLines,
    keel::usize requestedLine1,
    keel::StringRef explicitAnchor,
    keel::ArrayRef<keel::usize> baselineToCurrentLine,
    keel::ArrayRef<keel::String> baselineSignatures,
    keel::StringRef commentPrefix
) noexcept {
    if (logicalLines.empty() || requestedLine1 == 0u) return 0u;
    auto getLineCode = [&](keel::usize line1) noexcept -> keel::StringRef {
        if (line1 < 1u || line1 > logicalLines.size()) return {};
        const LogicalLine& ll = logicalLines[line1 - 1u];
        return ExtractCodeWithoutLineComment(docText.substr(ll.startOffset, ll.length), commentPrefix);
    };

    const keel::usize mappedLine1 = (requestedLine1 < baselineToCurrentLine.size() && baselineToCurrentLine[requestedLine1] > 0u)
        ? baselineToCurrentLine[requestedLine1]
        : requestedLine1;
    const keel::StringRef baseSig = (requestedLine1 < baselineSignatures.size())
        ? baselineSignatures[requestedLine1].as_ref()
        : keel::StringRef{};

    if (!explicitAnchor.empty()) {
        const keel::StringRef mappedCode = getLineCode(mappedLine1);
        if (!mappedCode.empty() && (mappedCode.find(explicitAnchor) != keel::StringRef::npos || DoesLineMatchBaselineSignature(mappedCode, baseSig))) {
            return mappedLine1;
        }
        const keel::usize maxSearch = keel::min<keel::usize>(logicalLines.size(), 4096u);
        for (keel::usize delta = 1u; delta <= maxSearch; ++delta) {
            if (mappedLine1 + delta <= logicalLines.size()) {
                const keel::StringRef c = getLineCode(mappedLine1 + delta);
                if (!c.empty() && c.find(explicitAnchor) != keel::StringRef::npos) return mappedLine1 + delta;
            }
            if (mappedLine1 > delta) {
                const keel::StringRef c = getLineCode(mappedLine1 - delta);
                if (!c.empty() && c.find(explicitAnchor) != keel::StringRef::npos) return mappedLine1 - delta;
            }
        }
        return 0u;
    }

    const keel::StringRef mappedCode = getLineCode(mappedLine1);
    if (DoesLineMatchBaselineSignature(mappedCode, baseSig)) {
        return mappedLine1;
    }
    if (!baseSig.empty()) {
        for (keel::usize delta = 1u; delta <= 2u; ++delta) {
            if (mappedLine1 + delta <= logicalLines.size() && getLineCode(mappedLine1 + delta) == baseSig) return mappedLine1 + delta;
            if (mappedLine1 > delta && getLineCode(mappedLine1 - delta) == baseSig) return mappedLine1 - delta;
        }
    }
    return 0u;
}

} // namespace detail::ta_impl

using namespace detail::ta_impl;

// =============================================================================
// TextAreaController Implementation
// =============================================================================

TextAreaController::TextAreaController(TextAreaController&& other) noexcept
    : m_hasSnapshot(other.m_hasSnapshot),
      m_cursor(other.m_cursor),
      m_anchor(other.m_anchor),
      m_cursorLine(other.m_cursorLine),
      m_cursorColumn(other.m_cursorColumn),
      m_scrollX(other.m_scrollX),
      m_scrollY(other.m_scrollY),
      m_maxScrollY(other.m_maxScrollY),
      m_zoom(other.m_zoom),
      m_hasExplicitZoom(other.m_hasExplicitZoom),
      m_searchOpen(other.m_searchOpen),
      m_foldedLines(keel::move(other.m_foldedLines)),
      m_navEpoch(other.m_navEpoch),
      m_navKind(other.m_navKind),
      m_navLine1(other.m_navLine1),
      m_navCol1(other.m_navCol1),
      m_navAnchorByte(other.m_navAnchorByte),
      m_navCursorByte(other.m_navCursorByte),
      m_revealEpoch(other.m_revealEpoch),
      m_revealLine1(other.m_revealLine1),
      m_revealCenter(other.m_revealCenter),
      m_scrollEpoch(other.m_scrollEpoch),
      m_reqScrollX(other.m_reqScrollX),
      m_reqScrollY(other.m_reqScrollY),
      m_scrollBottom(other.m_scrollBottom),
      m_focusEpoch(other.m_focusEpoch),
      m_zoomEpoch(other.m_zoomEpoch),
      m_foldEpoch(other.m_foldEpoch),
      m_overlayEpoch(other.m_overlayEpoch),
      m_overlayCmd(other.m_overlayCmd),
      m_overlayQuery(keel::move(other.m_overlayQuery)),
      m_overlayReplace(keel::move(other.m_overlayReplace)),
      m_savedNavEpoch(other.m_savedNavEpoch),
      m_savedRevealEpoch(other.m_savedRevealEpoch),
      m_savedScrollEpoch(other.m_savedScrollEpoch),
      m_savedFocusEpoch(other.m_savedFocusEpoch),
      m_savedZoomEpoch(other.m_savedZoomEpoch),
      m_savedFoldEpoch(other.m_savedFoldEpoch),
      m_savedOverlayEpoch(other.m_savedOverlayEpoch),
      m_ownedCompletions(keel::move(other.m_ownedCompletions)),
      m_compReplaceStart(other.m_compReplaceStart),
      m_compReplaceEnd(other.m_compReplaceEnd),
      m_compRevision(other.m_compRevision) {
    other.m_completions.clear();
    RebuildCompletionViews();
}

TextAreaController& TextAreaController::operator=(TextAreaController&& other) noexcept {
    if (this != &other) {
        m_hasSnapshot = other.m_hasSnapshot;
        m_cursor = other.m_cursor;
        m_anchor = other.m_anchor;
        m_cursorLine = other.m_cursorLine;
        m_cursorColumn = other.m_cursorColumn;
        m_scrollX = other.m_scrollX;
        m_scrollY = other.m_scrollY;
        m_maxScrollY = other.m_maxScrollY;
        m_zoom = other.m_zoom;
        m_hasExplicitZoom = other.m_hasExplicitZoom;
        m_searchOpen = other.m_searchOpen;
        m_foldedLines = keel::move(other.m_foldedLines);
        m_navEpoch = other.m_navEpoch;
        m_navKind = other.m_navKind;
        m_navLine1 = other.m_navLine1;
        m_navCol1 = other.m_navCol1;
        m_navAnchorByte = other.m_navAnchorByte;
        m_navCursorByte = other.m_navCursorByte;
        m_revealEpoch = other.m_revealEpoch;
        m_revealLine1 = other.m_revealLine1;
        m_revealCenter = other.m_revealCenter;
        m_scrollEpoch = other.m_scrollEpoch;
        m_reqScrollX = other.m_reqScrollX;
        m_reqScrollY = other.m_reqScrollY;
        m_scrollBottom = other.m_scrollBottom;
        m_focusEpoch = other.m_focusEpoch;
        m_zoomEpoch = other.m_zoomEpoch;
        m_foldEpoch = other.m_foldEpoch;
        m_overlayEpoch = other.m_overlayEpoch;
        m_overlayCmd = other.m_overlayCmd;
        m_overlayQuery = keel::move(other.m_overlayQuery);
        m_overlayReplace = keel::move(other.m_overlayReplace);
        m_savedNavEpoch = other.m_savedNavEpoch;
        m_savedRevealEpoch = other.m_savedRevealEpoch;
        m_savedScrollEpoch = other.m_savedScrollEpoch;
        m_savedFocusEpoch = other.m_savedFocusEpoch;
        m_savedZoomEpoch = other.m_savedZoomEpoch;
        m_savedFoldEpoch = other.m_savedFoldEpoch;
        m_savedOverlayEpoch = other.m_savedOverlayEpoch;
        m_ownedCompletions = keel::move(other.m_ownedCompletions);
        m_compReplaceStart = other.m_compReplaceStart;
        m_compReplaceEnd = other.m_compReplaceEnd;
        m_compRevision = other.m_compRevision;
        other.m_completions.clear();
        RebuildCompletionViews();
    }
    return *this;
}

void TextAreaController::RebuildCompletionViews() {
    m_completions.clear();
    m_completions.reserve(m_ownedCompletions.size());
    for (const OwnedCompletion& oc : m_ownedCompletions) {
        m_completions.push_back(CodeCompletionItem{
            .label = oc.label.as_ref(),
            .insertText = oc.insertText.as_ref(),
            .detail = oc.detail.as_ref(),
            .kind = oc.kind
        });
    }
}

void TextAreaController::NavigateTo(keel::usize line1Based, keel::usize column1Based) noexcept {
    m_navLine1 = keel::max<keel::usize>(1u, line1Based);
    m_navCol1 = keel::max<keel::usize>(1u, column1Based);
    m_navKind = NavKind::LineCol;
    ++m_navEpoch;
}

void TextAreaController::SelectRange(keel::usize anchorByte, keel::usize cursorByte) noexcept {
    m_navAnchorByte = anchorByte;
    m_navCursorByte = cursorByte;
    m_navKind = NavKind::ByteRange;
    ++m_navEpoch;
}

void TextAreaController::RevealLine(keel::usize line1Based, bool centerInViewport) noexcept {
    m_revealLine1 = keel::max<keel::usize>(1u, line1Based);
    m_revealCenter = centerInViewport;
    ++m_revealEpoch;
}

void TextAreaController::SetScroll(keel::f64 scrollX, keel::f64 scrollY) noexcept {
    m_reqScrollX = keel::max(0.0, scrollX);
    m_reqScrollY = keel::max(0.0, scrollY);
    m_scrollBottom = false;
    m_scrollX = m_reqScrollX;
    m_scrollY = m_reqScrollY;
    ++m_scrollEpoch;
}

void TextAreaController::ScrollToBottom() noexcept {
    m_scrollBottom = true;
    ++m_scrollEpoch;
}

void TextAreaController::SetZoom(keel::f32 zoomFactor) noexcept {
    m_zoom = keel::clamp(zoomFactor, kMinZoom, kMaxZoom);
    m_hasExplicitZoom = true;
    ++m_zoomEpoch;
}

void TextAreaController::OpenFind(keel::StringRef query) {
    m_overlayCmd = OverlayCmd::OpenFind;
    m_overlayQuery.assign(query);
    ++m_overlayEpoch;
}

void TextAreaController::OpenReplace(keel::StringRef findQuery, keel::StringRef replaceWith) {
    m_overlayCmd = OverlayCmd::OpenReplace;
    m_overlayQuery.assign(findQuery);
    m_overlayReplace.assign(replaceWith);
    ++m_overlayEpoch;
}

void TextAreaController::OpenGoToLine() {
    m_overlayCmd = OverlayCmd::OpenGoToLine;
    ++m_overlayEpoch;
}

void TextAreaController::CloseOverlays() noexcept {
    m_overlayCmd = OverlayCmd::CloseAll;
    ++m_overlayEpoch;
}

void TextAreaController::FoldLine(keel::usize line1Based) {
    const keel::usize line0 = (line1Based > 0u) ? (line1Based - 1u) : 0u;
    if (!ContainsSizeT(m_foldedLines.as_ref(), line0)) {
        m_foldedLines.push_back(line0);
    }
    ++m_foldEpoch;
}

void TextAreaController::UnfoldLine(keel::usize line1Based) noexcept {
    const keel::usize line0 = (line1Based > 0u) ? (line1Based - 1u) : 0u;
    for (keel::usize i = 0u; i < m_foldedLines.size(); ++i) {
        if (m_foldedLines[i] == line0) {
            m_foldedLines.remove_at(i);
            break;
        }
    }
    ++m_foldEpoch;
}

void TextAreaController::UnfoldAll() noexcept {
    m_foldedLines.clear();
    ++m_foldEpoch;
}

void TextAreaController::SetCompletions(
    keel::ArrayRef<CodeCompletionItem> items,
    keel::usize replaceStartByte,
    keel::usize replaceEndByte
) {
    m_ownedCompletions.clear();
    m_ownedCompletions.reserve(items.size());
    for (const CodeCompletionItem& it : items) {
        if (it.label.empty() && it.insertText.empty()) continue;
        OwnedCompletion copy{};
        copy.label.assign(it.label.empty() ? it.insertText : it.label);
        copy.insertText.assign(it.insertText);
        copy.detail.assign(it.detail);
        copy.kind = it.kind;
        m_ownedCompletions.push_back(keel::move(copy));
    }
    RebuildCompletionViews();
    m_compReplaceStart = replaceStartByte;
    m_compReplaceEnd = keel::max(replaceStartByte, replaceEndByte);
    ++m_compRevision;
    if (!m_completions.empty()) {
        ++m_focusEpoch;
    }
}

void TextAreaController::SetCompletions(
    keel::ArrayRef<keel::StringRef> candidates,
    keel::usize replaceStartByte,
    keel::usize replaceEndByte
) {
    m_ownedCompletions.clear();
    m_ownedCompletions.reserve(candidates.size());
    for (keel::StringRef c : candidates) {
        if (c.empty()) continue;
        OwnedCompletion item{};
        item.label.assign(c);
        m_ownedCompletions.push_back(keel::move(item));
    }
    RebuildCompletionViews();
    m_compReplaceStart = replaceStartByte;
    m_compReplaceEnd = keel::max(replaceStartByte, replaceEndByte);
    ++m_compRevision;
    if (!m_completions.empty()) {
        ++m_focusEpoch;
    }
}

void TextAreaController::SetCompletions(
    keel::ArrayRef<keel::String> candidates,
    keel::usize replaceStartByte,
    keel::usize replaceEndByte
) {
    m_ownedCompletions.clear();
    m_ownedCompletions.reserve(candidates.size());
    for (const keel::String& c : candidates) {
        if (c.empty()) continue;
        OwnedCompletion item{};
        item.label.assign(c.as_ref());
        m_ownedCompletions.push_back(keel::move(item));
    }
    RebuildCompletionViews();
    m_compReplaceStart = replaceStartByte;
    m_compReplaceEnd = keel::max(replaceStartByte, replaceEndByte);
    ++m_compRevision;
    if (!m_completions.empty()) {
        ++m_focusEpoch;
    }
}

void TextAreaController::ClearCompletions() noexcept {
    if (!m_completions.empty() || !m_ownedCompletions.empty()) {
        m_ownedCompletions.clear();
        m_completions.clear();
        ++m_compRevision;
    }
}

namespace {

inline constexpr keel::usize kMaxVisibleEditorCompletions = 8u;

[[nodiscard]] keel::StringRef CompletionKindTag(CodeCompletionKind kind) noexcept {
    switch (kind) {
        case CodeCompletionKind::Keyword:  return "kw";
        case CodeCompletionKind::Function: return "fn";
        case CodeCompletionKind::Type:     return "ty";
        case CodeCompletionKind::Variable: return "var";
        case CodeCompletionKind::Constant: return "cst";
        case CodeCompletionKind::Property: return "prp";
        case CodeCompletionKind::Snippet:  return "snp";
        case CodeCompletionKind::Text:     break;
    }
    return "id";
}

[[nodiscard]] Color CompletionKindColor(CodeCompletionKind kind, const SyntaxPalette& sp) noexcept {
    switch (kind) {
        case CodeCompletionKind::Keyword:  return sp.keyword;
        case CodeCompletionKind::Function: return sp.function;
        case CodeCompletionKind::Type:     return sp.type;
        case CodeCompletionKind::Variable: return sp.identifier;
        case CodeCompletionKind::Constant: return sp.number;
        case CodeCompletionKind::Property: return sp.type;
        case CodeCompletionKind::Snippet:  return sp.preprocessor;
        case CodeCompletionKind::Text:     break;
    }
    return sp.identifier;
}

[[nodiscard]] keel::StringRef ResolveNavigableSymbolAt(
    const TextSourceView& source,
    keel::usize queryOffset,
    bool allowCaretRightBoundary,
    const TextAreaOptions& opts,
    keel::u64 docCacheKey,
    TextAreaState* state,
    keel::String& lineScratch,
    keel::usize& outGlobalStart,
    keel::usize& outLine1,
    keel::usize& outCol1
) {
    outGlobalStart = 0u;
    outLine1 = 0u;
    outCol1 = 0u;
    const keel::usize total = source.ByteLength();
    if (total == 0u) return {};

    const keel::usize clampedOff = keel::min(queryOffset, total);
    const TextLineCol lc = source.OffsetToLineCol(clampedOff);
    const TextLineRange lr = source.LineByteRange(lc.line);
    if (lr.contentBytes == 0u || lr.contentBytes > kMaxSyntaxLineBytes) {
        return {};
    }

    const keel::StringRef fullLine = source.ReadSliceRef(lr.startByte, lr.contentBytes, lineScratch);
    if (fullLine.empty()) return {};

    if (opts.syntax.has_value() && opts.syntax->enabled) {
        bool inBlk = ResolveBlockCommentStateAtLine(source, *opts.syntax, lc.line, docCacheKey, state);
        keel::Array<SyntaxToken> toks;
        opts.syntax->TokenizeLine(fullLine, toks, inBlk);

        const auto isNavKind = [](SyntaxTokenKind k) noexcept {
            return k == SyntaxTokenKind::Identifier ||
                   k == SyntaxTokenKind::Function ||
                   k == SyntaxTokenKind::Type;
        };

        const SyntaxToken* matched = nullptr;
        for (const SyntaxToken& tok : toks) {
            if (!isNavKind(tok.kind) || tok.length == 0u) continue;
            if (lc.colBytes >= tok.startCol && lc.colBytes < tok.EndCol()) {
                matched = &tok;
                break;
            }
        }
        if (matched == nullptr && allowCaretRightBoundary) {
            for (const SyntaxToken& tok : toks) {
                if (!isNavKind(tok.kind) || tok.length == 0u) continue;
                if (lc.colBytes == tok.EndCol()) {
                    matched = &tok;
                    break;
                }
            }
        }
        if (matched == nullptr || matched->EndCol() > fullLine.size()) {
            return {};
        }
        const keel::StringRef tokSlice = fullLine.substr(matched->startCol, matched->length);
        if (tokSlice.empty() || !IsIdentStart(tokSlice[0u])) {
            return {};
        }
        outGlobalStart = lr.startByte + matched->startCol;
        outLine1 = lc.line + 1u;
        outCol1 = keel::as<keel::usize>(matched->startCol) + 1u;
        return tokSlice;
    }

    // Fallback without SyntaxConfig: identifier word bounds on the current line
    keel::usize pos = keel::min(lc.colBytes, fullLine.size());
    if (pos == fullLine.size() || !IsIdentChar(fullLine[pos])) {
        if (allowCaretRightBoundary && pos > 0u && IsIdentChar(fullLine[pos - 1u])) {
            --pos;
        } else {
            return {};
        }
    }
    keel::usize s = pos;
    while (s > 0u && IsIdentChar(fullLine[s - 1u])) --s;
    keel::usize e = pos + 1u;
    while (e < fullLine.size() && IsIdentChar(fullLine[e])) ++e;
    if (e <= s || !IsIdentStart(fullLine[s])) {
        return {};
    }
    outGlobalStart = lr.startByte + s;
    outLine1 = lc.line + 1u;
    outCol1 = s + 1u;
    return fullLine.substr(s, e - s);
}

struct ArenaCompletionRow {
    keel::StringRef label{};
    keel::StringRef detail{};
    CodeCompletionKind kind{CodeCompletionKind::Text};
};

[[nodiscard]] keel::u64 ComputeTextAreaVisualHash(
    const TextAreaData& d,
    keel::u64 docCacheKey,
    UiSize activeSize,
    const UiTheme& theme,
    bool hovered,
    bool pressed,
    bool focused,
    bool effectiveDisabled
) noexcept {
    const TextAreaOptions& o = d.opts;
    keel::u64 markersHash = keel::hash_args(o.diagnostics.size(), o.inlineValues.size(), d.breakpoints.size());
    for (const CodeInlineValue& iv : o.inlineValues) {
        keel::hash_append(markersHash, iv.line, iv.text, keel::as<keel::u8>(iv.variant));
    }
    for (const CodeDiagnostic& diag : o.diagnostics) {
        keel::hash_append(
            markersHash,
            diag.line,
            diag.endLine,
            diag.startCol,
            diag.endCol,
            diag.hasColumn,
            keel::as<keel::u8>(diag.severity),
            keel::as<keel::u8>(diag.underline),
            diag.color,
            diag.code,
            diag.message
        );
    }
    for (keel::usize bp : d.breakpoints) {
        keel::hash_append(markersHash, bp);
    }

    const keel::u64 foldedLinesHash = HashFoldedLines(d.foldedLines);
    const SyntaxPalette& effSynPal = o.syntaxPalette.has_value()
        ? *o.syntaxPalette
        : ((o.syntax.has_value() && o.syntax->palette.has_value()) ? *o.syntax->palette : theme.syntax);
    const Padding padVal = o.padding.value_or(Padding{});

    return keel::hash_args(
        docCacheKey,
        o.placeholder,
        keel::as<keel::u8>(o.style),
        keel::as<keel::u8>(o.status),
        o.width,
        o.height,
        o.minWidth.value_or(0.0f),
        o.maxWidth.value_or(0.0f),
        o.minHeight.value_or(0.0f),
        o.maxHeight.value_or(0.0f),
        o.padding.has_value(),
        padVal.left,
        padVal.top,
        padVal.right,
        padVal.bottom,
        o.readOnly,
        o.showLineNumbers,
        o.showCopyButton,
        o.monospace,
        o.wordWrap,
        o.tabSize,
        o.insertSpaces,
        o.autoHeight,
        o.resizable,
        o.rows.value_or(0u),
        d.resizeCornerHovered,
        d.resizeCornerDragging,
        d.userResizedHeight,
        o.background,
        o.border,
        o.syntax.has_value() ? o.syntax->enabled : false,
        o.syntax.has_value() ? o.syntax->languageName : keel::StringRef{},
        effSynPal,
        theme.GetSemanticAccent(UiVariant::Danger),
        theme.GetSemanticAccent(UiVariant::Warning),
        theme.GetSemanticAccent(UiVariant::Info),
        theme.GetSemanticAccent(UiVariant::Success),
        theme.palette.textMuted,
        o.showMinimap,
        keel::as<keel::u8>(o.scrollbarMode),
        o.showStatusBar,
        o.showIndentGuides,
        o.codeFolding,
        o.executionLine,
        o.showDebugToolbar,
        keel::as<keel::u8>(o.debugToolbarAlign),
        keel::as<keel::u8>(o.breakpointPlacement),
        d.debugToolbarRatio,
        d.debugToolbarDragging,
        o.toolbarSize.value_or(activeSize),
        markersHash,
        foldedLinesHash,
        d.searchOpen,
        d.replaceOpen,
        d.gotoOpen,
        d.searchQuery,
        d.replaceQuery,
        d.gotoQuery,
        d.matchCase,
        d.wholeWord,
        d.activeMatchIdx,
        d.searchMatchCount,
        d.hoveredDebugBtn,
        d.hoveredGutterLine,
        d.hoveredFoldLine,
        d.hoveredWord,
        d.hasCtrlHoverLink,
        d.ctrlHoverLine,
        d.ctrlHoverStartCol,
        d.ctrlHoverLen,
        d.cursor,
        d.selectionStart,
        d.selectionEnd,
        d.cursorVisible,
        d.cursorWidth,
        d.scrollX,
        d.scrollY,
        d.zoom,
        d.copyHovered,
        d.copyFeedbackActive,
        d.zoomBadgeHovered,
        d.vThumbHovered,
        d.vThumbDragging,
        d.hThumbHovered,
        d.hThumbDragging,
        d.minimapHovered,
        d.minimapSliderHovered,
        d.minimapDragging,
        hovered,
        pressed,
        focused,
        effectiveDisabled
    );
}

TextAreaResponse RunTextAreaCore(
    Context& ctx,
    TextDocument* mutDoc,
    const TextDocument* constDoc,
    keel::StringSink stringValue,
    keel::StringRef displayFallback,
    const TextAreaOptions& opts,
    keel::CallSite loc
) {
    const TextDocument* docPtr = mutDoc ? mutDoc : constDoc;
    const bool isDocMode = (docPtr != nullptr);

    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const bool effectiveReadOnly = opts.readOnly || (isDocMode && mutDoc == nullptr);
    const bool wasFocused = ctx.IsFocused(id) && !effectiveDisabled;

    ctx.RegisterFocusable(id, effectiveDisabled);

    TextAreaResponse res{};
    static_cast<Response&>(res) = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
    }

    const bool hadLayoutBounds = (res.rect.w > 1.0f && res.rect.h > 1.0f);
    const bool mouseJustPressed = res.hovered && ctx.IsMouseClicked() && !effectiveDisabled;
    const bool mouseRightPressed = res.rightClicked && !effectiveDisabled &&
                                   (opts.enableContextMenu || static_cast<bool>(opts.contextMenu));
    if ((mouseJustPressed || mouseRightPressed || res.clicked) && !effectiveDisabled) {
        ctx.RequestFocus(id);
    }

    bool editorDirectFocused = ctx.IsFocused(id) && !effectiveDisabled;
    bool isFocused = ctx.IsFocusWithin(id) && !effectiveDisabled;
    res.focused = isFocused;

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    TextAreaOptions optsCopy = opts;
    optsCopy.contextMenu = nullptr;
    optsCopy.readOnly = effectiveReadOnly;
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }
    optsCopy.placeholder = ctx.AllocText(opts.placeholder);
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);
    if (optsCopy.syntax.has_value()) {
        SyntaxConfig& syn = *optsCopy.syntax;
        syn.languageName = ctx.AllocString(syn.languageName);
        syn.lineComment = ctx.AllocString(syn.lineComment);
        syn.lineCommentKeyword = ctx.AllocString(syn.lineCommentKeyword);
        syn.sectionPrefix = ctx.AllocString(syn.sectionPrefix);
        syn.blockCommentStart = ctx.AllocString(syn.blockCommentStart);
        syn.blockCommentEnd = ctx.AllocString(syn.blockCommentEnd);
        auto copyStrArray = [&](keel::ArrayRef<keel::StringRef> src) -> keel::ArrayRef<keel::StringRef> {
            if (src.empty()) return {};
            // Built-in preset tables live in static constexpr storage and are pre-sorted for O(log K) binary search.
            if (IsBuiltInSortedTokenList(src)) return src;
            keel::MutArrayRef<keel::StringRef> dst = ctx.GetArena().create_slice<keel::StringRef>(src.size());
            for (keel::usize i = 0u; i < src.size(); ++i) {
                dst[i] = ctx.AllocString(src[i]);
            }
            return dst;
        };
        syn.keywords = copyStrArray(syn.keywords);
        syn.types = copyStrArray(syn.types);
        syn.builtins = copyStrArray(syn.builtins);
        syn.foldOpenKeywords = copyStrArray(syn.foldOpenKeywords);
        syn.foldCloseKeywords = copyStrArray(syn.foldCloseKeywords);
    }
    if (!opts.debugVariables.empty()) {
        keel::MutArrayRef<CodeDebugVar> vars = ctx.GetArena().create_slice<CodeDebugVar>(opts.debugVariables.size());
        for (keel::usize i = 0u; i < opts.debugVariables.size(); ++i) {
            vars[i].name = ctx.AllocString(opts.debugVariables[i].name);
            vars[i].value = ctx.AllocString(opts.debugVariables[i].value);
            vars[i].type = ctx.AllocString(opts.debugVariables[i].type);
        }
        optsCopy.debugVariables = vars;
    }

    const keel::StringRef lineCmtPrefix = (opts.syntax.has_value() && !opts.syntax->lineComment.empty())
        ? opts.syntax->lineComment
        : "//";

    auto& state = ctx.GetOrCreatePersistentState<TextAreaState>(id);
    if (optsCopy.resizable && state.userResizedHeight > 0.0f) {
        const keel::f32 minH = keel::max(28.0f, opts.minHeight.value_or(48.0f));
        const keel::f32 maxH = keel::max(minH, opts.maxHeight.value_or(2400.0f));
        state.userResizedHeight = keel::clamp(state.userResizedHeight, minH, maxH);
        optsCopy.height = AxisSize::Fixed(state.userResizedHeight);
        optsCopy.autoHeight = false;
    }
    TextAreaController* ctrl = opts.controller ? &*opts.controller : nullptr;
    if (state.lastControllerPtr != ctrl) {
        state.lastControllerPtr = ctrl;
        if (ctrl != nullptr) {
            if (TextAreaControllerAccess::HasSnapshot(*ctrl)) {
                TextAreaControllerAccess::RestoreSnapshot(*ctrl, state);
            } else {
                state.seenNavEpoch = 0u;
                state.seenRevealEpoch = 0u;
                state.seenScrollEpoch = 0u;
                state.seenFocusEpoch = 0u;
                state.seenZoomEpoch = 0u;
                state.seenFoldEpoch = 0u;
                state.seenOverlayEpoch = 0u;
                state.seenCompRev = 0u;
            }
        }
    }

    if (ctrl != nullptr && !effectiveDisabled) {
        const keel::u64 focEp = TextAreaControllerAccess::FocusEpoch(*ctrl);
        if (focEp != state.seenFocusEpoch) {
            state.seenFocusEpoch = focEp;
            ctx.RequestFocus(id);
            ctx.ResetCursorBlink();
            editorDirectFocused = ctx.IsFocused(id);
            isFocused = ctx.IsFocusWithin(id);
            res.focused = isFocused;
        }
    }

    // Active breakpoints sink (external or internal)
    keel::IndexListSink activeBreakpoints = opts.breakpoints.valid()
        ? opts.breakpoints
        : keel::IndexListSink(state.internalBreakpoints);

    const bool hasAnyCodeMarkers =
        !opts.diagnostics.empty() || !opts.inlineValues.empty() ||
        opts.breakpoints.valid() || opts.enableBreakpoints ||
        opts.executionLine > 0u || (opts.executionLineBinding != nullptr && *opts.executionLineBinding > 0u);

    const keel::StringRef callerText = (!isDocMode)
        ? (stringValue.valid() ? stringValue.as_ref() : displayFallback)
        : keel::StringRef{};
    keel::StringRef valStr = callerText;

    // --- State Sync: TextDocument mode (zero-copy O(deltas)) vs Legacy StringRef mode ---
    bool docMutatedByExternal = false;
    if (isDocMode) {
        if (state.lastDocPtr != docPtr) {
            state.lastDocPtr = docPtr;
            state.lastDocRevision = docPtr->Revision();
            state.cursor = keel::min(state.cursor, docPtr->ByteLength());
            state.anchor = state.cursor;
            state.selectionStart = state.cursor;
            state.selectionEnd = state.cursor;
            state.prevCursor = state.cursor;
            state.prevTextSize = docPtr->ByteLength();
            state.prevLineCount = docPtr->LineCount();
            state.cachedFoldEnabled = false;
            state.cachedFoldWindowBucket = keel::as<keel::usize>(-1);
            state.preservedFoldedRegions.clear();
            state.foldedLines.clear();
            state.cachedExactWrapKey = 0u;
            state.cachedAnalyticWrapKey = 0u;
            state.cachedMaxLineWKey = 0u;
            state.cachedSearchKey = 0u;
            state.cachedLexerConfigKey = 0u;
            state.cachedLexerDocKey = 0u;
            state.lexerCheckpoints.clear();
            state.lexerValidCheckpoints = 0u;
        }
    } else {
        const bool trackLegacyBaseline = hasAnyCodeMarkers || (callerText.size() <= 65536u);
        if (trackLegacyBaseline && (!state.baselineInitialized || callerText != state.prevDocumentText)) {
            if (state.baselineInitialized && ctx.HasActiveTextEdit(id)) {
                ctx.SetTextEditBuffer(id, callerText);
            }
            keel::Array<LogicalLine> initLines;
            SplitLogicalLines(callerText, initLines);
            state.baselineToCurrentLine.assign(initLines.size() + 1u, 0u);
            state.baselineSignatures.clear();
            state.baselineSignatures.resize(initLines.size() + 1u);
            for (keel::usize i = 0u; i < initLines.size(); ++i) {
                state.baselineToCurrentLine[i + 1u] = i + 1u;
                const keel::StringRef rawLine = callerText.substr(initLines[i].startOffset, initLines[i].length);
                state.baselineSignatures[i + 1u].assign(ExtractCodeWithoutLineComment(rawLine, lineCmtPrefix));
            }
            state.prevDocumentText.assign(callerText);
            state.prevCursor = keel::min(state.cursor, callerText.size());
            state.prevTextSize = callerText.size();
            state.prevLineCount = initLines.size();
            state.baselineInitialized = true;
        }
    }

    const keel::f32 reqZoom = keel::clamp(opts.zoom, 0.5f, 3.0f);
    if (keel::abs(state.lastOptsZoom - reqZoom) > 0.001f) {
        state.zoom = reqZoom;
        state.lastOptsZoom = reqZoom;
    }
    if (ctrl != nullptr) {
        const keel::u64 zEp = TextAreaControllerAccess::ZoomEpoch(*ctrl);
        if (zEp != state.seenZoomEpoch) {
            state.seenZoomEpoch = zEp;
            state.zoom = ctrl->Zoom();
        }
    }
    state.zoom = keel::clamp(state.zoom, 0.5f, 3.0f);

    if (opts.debugToolbarAlign != state.lastDebugToolbarAlign) {
        state.lastDebugToolbarAlign = opts.debugToolbarAlign;
        state.debugToolbarRatio = -1.0f;
    }

    auto applyZoomAnchor = [&](keel::f32 newZoom, keel::f32 anchorRelY = 0.0f) {
        const keel::f32 clampedNew = keel::clamp(newZoom, 0.5f, 3.0f);
        if (state.prevAppliedZoom > 0.001f && keel::abs(clampedNew - state.prevAppliedZoom) > 0.0001f) {
            const keel::f64 ratio = keel::as<keel::f64>(clampedNew) / keel::as<keel::f64>(state.prevAppliedZoom);
            const keel::f64 relY = keel::max(0.0, keel::as<keel::f64>(anchorRelY));
            state.scrollY = keel::max(0.0, (state.scrollY + relY) * ratio - relY);
            state.scrollX *= ratio;
        }
        state.zoom = clampedNew;
        state.prevAppliedZoom = clampedNew;
    };
    applyZoomAnchor(state.zoom);

    if (!ctx.IsMouseDown()) {
        state.draggingText = false;
        state.draggingWord = false;
        state.draggingVThumb = false;
        state.draggingHThumb = false;
        state.draggingMinimap = false;
        state.draggingDebugToolbar = false;
        state.draggingResizeCorner = false;
    } else if (state.draggingVThumb || state.draggingHThumb || state.draggingMinimap ||
               state.draggingDebugToolbar || state.draggingResizeCorner) {
        ctx.ClaimTouchDrag();
    } else if (ctx.IsTouchPanning()) {
        state.draggingText = false;
        state.draggingWord = false;
    }

    const keel::f64 now = ctx.GetCurrentTime();
    const bool copyFeedbackActive = (now < state.copyFeedbackUntil);
    if (copyFeedbackActive) {
        ctx.RequestRepaint(2);
    }

    const UiTheme& theme = ctx.GetTheme();
    ICanvas* canvas = ctx.GetCanvas();
    const FontStyle textStyle = optsCopy.monospace ? FontStyle::Monospace : FontStyle::Regular;

    // Synchronize active edit backend (only when the editor body itself holds direct focus)
    bool startedFreshFlatTextEdit = false;
    if (isDocMode) {
        if (editorDirectFocused) {
            ctx.RegisterCustomTextEdit(id, /*multiline=*/true, effectiveReadOnly);
        }
    } else if (editorDirectFocused || ctx.HasActiveTextEdit(id)) {
        startedFreshFlatTextEdit = !ctx.HasActiveTextEdit(id);
        valStr = ctx.AllocString(ctx.EnsureTextEdit(id, valStr, /*multiline=*/true, effectiveReadOnly));
        const bool allowSingleQuote = !opts.syntax.has_value() || !opts.syntax->enabled ||
                                      (opts.syntax->highlightStrings && opts.syntax->singleQuoteStrings);
        const bool suppressPostfixQuote = opts.syntax.has_value() && opts.syntax->enabled &&
                                          opts.syntax->transposeApostrophe;
        ctx.SetTextEditAutoClose(id, opts.autoCloseBrackets, allowSingleQuote, suppressPostfixQuote);
        ctx.SetTextEditIndentation(id, opts.tabSize, opts.insertSpaces);
    }

    keel::Array<LogicalLine>& logicalLines = state.cachedLogicalLines;
    keel::Array<FoldRegion>& foldRegions = state.cachedFoldRegions;

    keel::u64 docCacheKey = 0u;
    bool docChangedForCache = false;
    if (isDocMode) {
        docCacheKey = keel::hash_args(reinterpret_cast<keel::usize>(docPtr), docPtr->Revision());
        docChangedForCache = (docPtr->Revision() != state.lastDocRevision);
        docMutatedByExternal = docChangedForCache;
    } else {
        const keel::u64 docHash = keel::hash_args(valStr);
        docCacheKey = keel::hash_args(docHash, valStr.size());
        docChangedForCache = (logicalLines.empty() || state.cachedDocSize != valStr.size() || state.cachedDocHash != docHash);
        if (docChangedForCache) {
            SplitLogicalLines(valStr, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
            state.cachedDocHash = docHash;
            state.cachedDocSize = valStr.size();
        }
    }

    auto makeSourceView = [&]() noexcept -> TextSourceView {
        if (isDocMode) {
            return TextSourceView::FromDocument(*docPtr);
        }
        return TextSourceView::FromFlat(valStr, logicalLines, state.cachedMaxLineBytes, state.cachedPureAsciiNoTabs);
    };

    TextSourceView source = makeSourceView();

    const Rect refBounds = (res.rect.w > 0.0f && res.rect.h > 0.0f)
        ? res.rect
        : Rect({0.0f, 0.0f}, MeasureEditorBoxFromStats(
            source.LineCount(), source.MaxLineByteLength(), optsCopy, activeSize, canvas, theme, state.zoom));

    // Apply incremental line shifts from TextDocument deltas (O(deltas * markers), zero full-doc diff!)
    auto syncDocumentDeltas = [&]() {
        if (!isDocMode || docPtr->Revision() == state.lastDocRevision) return;
        keel::Array<TextEditDelta> deltas;
        const bool contiguous = docPtr->GetDeltasSince(state.lastDocRevision, deltas);
        const keel::usize newLineCount = docPtr->LineCount();
        if (contiguous && !deltas.empty()) {
            keel::isize netDiff = 0;
            keel::usize firstEditLine1 = 0u;
            for (const TextEditDelta& d : deltas) {
                InvalidateLexerCheckpointsFromLine(state, d.startLine);
                if (d.lineDelta != 0) {
                    if (firstEditLine1 == 0u) firstEditLine1 = d.startLine + 1u;
                    netDiff += d.lineDelta;
                    auto mapLine1 = [&](keel::usize& line1) {
                        if (line1 == 0u) return;
                        const keel::usize mapped0 = MapLineThroughEdit(line1 - 1u, d);
                        line1 = keel::min(mapped0 + 1u, newLineCount);
                    };
                    keel::MutArrayRef<keel::usize> bpMut = activeBreakpoints.as_mut_ref();
                    for (keel::usize& bp : bpMut) mapLine1(bp);
                    if (opts.executionLineBinding != nullptr && *opts.executionLineBinding > 0u) {
                        mapLine1(*opts.executionLineBinding);
                    }
                    for (keel::usize& fl : state.foldedLines) {
                        fl = keel::min(MapLineThroughEdit(fl, d), newLineCount - 1u);
                    }
                    for (FoldRegion& pr : state.preservedFoldedRegions) {
                        pr.startLine = keel::min(MapLineThroughEdit(pr.startLine, d), newLineCount - 1u);
                        pr.endLine = keel::min(MapLineThroughEdit(pr.endLine, d), newLineCount - 1u);
                    }
                }
            }
            keel::MutArrayRef<keel::usize> bpMut = activeBreakpoints.as_mut_ref();
            if (bpMut.size() > 1u) {
                SortSizeT(bpMut);
                for (keel::usize bi = bpMut.size() - 1u; bi > 0u; --bi) {
                    if (bpMut[bi] == bpMut[bi - 1u]) activeBreakpoints.erase_at(bi);
                }
            }
            if (netDiff != 0) {
                res.lineDelta += keel::as<keel::i32>(netDiff);
                if (res.editLine == 0u) res.editLine = firstEditLine1;
            }
        } else if (!contiguous) {
            state.lexerValidCheckpoints = state.lexerCheckpoints.empty() ? 0u : 1u;
            state.preservedFoldedRegions.clear();
            state.foldedLines.clear();
        }
        state.lastDocRevision = docPtr->Revision();
        docCacheKey = keel::hash_args(reinterpret_cast<keel::usize>(docPtr), docPtr->Revision());
    };

    if (docMutatedByExternal) {
        syncDocumentDeltas();
    }

    auto resolveDebugAndDiagnosticMarkers = [&](const TextSourceView& src) {
        const keel::usize lineCnt = src.LineCount();
        if (opts.executionLineBinding != nullptr) {
            optsCopy.executionLine = *opts.executionLineBinding;
        } else if (!isDocMode && opts.executionLine > 0u &&
                   opts.executionLine < state.baselineToCurrentLine.size() &&
                   state.baselineToCurrentLine[opts.executionLine] > 0u) {
            optsCopy.executionLine = state.baselineToCurrentLine[opts.executionLine];
        } else {
            optsCopy.executionLine = opts.executionLine;
        }
        if (optsCopy.executionLine > lineCnt) {
            optsCopy.executionLine = lineCnt;
        }

        state.resolvedInlineValues.clear();
        if (!opts.inlineValues.empty()) {
            state.resolvedInlineValues.reserve(opts.inlineValues.size());
            for (const CodeInlineValue& iv : opts.inlineValues) {
                if (iv.text.empty()) continue;
                const keel::usize resolvedLine = (!isDocMode && state.baselineInitialized)
                    ? ResolveTrackedCodeLine(
                        src.flatText, logicalLines, iv.line, iv.anchor,
                        state.baselineToCurrentLine, state.baselineSignatures, lineCmtPrefix)
                    : iv.line;
                if (resolvedLine >= 1u && resolvedLine <= lineCnt) {
                    state.resolvedInlineValues.push_back(CodeInlineValue{
                        .line = resolvedLine,
                        .text = ctx.AllocString(iv.text),
                        .variant = iv.variant,
                        .anchor = ctx.AllocString(iv.anchor)
                    });
                }
            }
        }
        optsCopy.inlineValues = state.resolvedInlineValues;

        state.resolvedDiagnostics.clear();
        if (!opts.diagnostics.empty()) {
            state.resolvedDiagnostics.reserve(opts.diagnostics.size());
            keel::String diagLineScratch;
            for (const CodeDiagnostic& diag : opts.diagnostics) {
                const keel::usize resolvedLine = (!isDocMode && state.baselineInitialized)
                    ? ResolveTrackedCodeLine(
                        src.flatText, logicalLines, diag.line, diag.anchor,
                        state.baselineToCurrentLine, state.baselineSignatures, lineCmtPrefix)
                    : diag.line;
                if (resolvedLine >= 1u && resolvedLine <= lineCnt) {
                    CodeDiagnostic d = diag;
                    d.line = resolvedLine;
                    if (diag.endLine > diag.line) {
                        const keel::usize spanLines = diag.endLine - diag.line;
                        d.endLine = keel::min<keel::usize>(resolvedLine + spanLines, lineCnt);
                    } else if (diag.endLine != 0u) {
                        d.endLine = resolvedLine;
                    }
                    d.message = ctx.AllocString(diag.message);
                    d.code = ctx.AllocString(diag.code);
                    d.anchor = ctx.AllocString(diag.anchor);
                    if (!diag.anchor.empty()) {
                        const TextLineRange lr = src.LineByteRange(resolvedLine - 1u);
                        if (lr.contentBytes <= kMaxSyntaxLineBytes) {
                            const keel::StringRef fullLine = src.ReadSliceRef(lr.startByte, lr.contentBytes, diagLineScratch);
                            if (const keel::usize anchorPos = fullLine.find(diag.anchor); anchorPos != keel::StringRef::npos) {
                                d.startCol = keel::as<keel::u32>(anchorPos);
                                d.endCol = keel::as<keel::u32>(anchorPos + diag.anchor.size());
                            }
                        }
                    }
                    state.resolvedDiagnostics.push_back(d);
                }
            }
        }
        optsCopy.diagnostics = state.resolvedDiagnostics;
    };

    resolveDebugAndDiagnosticMarkers(source);

    const keel::u64 foldSyntaxHash = opts.syntax.has_value()
        ? keel::hash_args(
            opts.syntax->lineComment,
            opts.syntax->foldOpenKeywords.size(),
            opts.syntax->foldCloseKeywords.size(),
            opts.syntax->transposeApostrophe,
            opts.syntax->caseInsensitiveKeywords)
        : 0u;

    auto refreshFoldRegions = [&](bool forceRebuild, keel::Optional<keel::usize> centerLineOverride = {}) {
        if (opts.codeFolding) {
            const keel::usize totalLines = source.LineCount();
            if (totalLines <= kWindowedFoldThresholdLines) {
                if (forceRebuild || !state.cachedFoldEnabled || state.cachedFoldSyntaxHash != foldSyntaxHash ||
                    state.cachedFoldWindowBucket != keel::as<keel::usize>(-1)) {
                    ComputeFoldRegions(source, opts.syntax.has_value() ? &*opts.syntax : nullptr, foldRegions);
                    state.cachedFoldEnabled = true;
                    state.cachedFoldSyntaxHash = foldSyntaxHash;
                    state.cachedFoldWindowBucket = keel::as<keel::usize>(-1);
                }
            } else {
                // Viewport-windowed code folding for 50k..1M+ line files (scans <= 1024 lines, cached per 256-line bucket!)
                keel::usize approxCenterLine = 0u;
                if (centerLineOverride.has_value()) {
                    approxCenterLine = keel::min(totalLines - 1u, *centerLineOverride);
                } else {
                    const keel::f32 baseFs = opts.monospace
                        ? theme.ResolveFontSize(TextRole::CodeMedium, activeSize)
                        : theme.ResolveFontSize(TextRole::BodyMedium, activeSize);
                    const EditorFontMetrics foldFm = ResolveEditorFontMetrics(
                        canvas, theme, baseFs, state.zoom, textStyle, opts.tabSize);
                    const keel::f64 estLineH = keel::max(1.0, keel::as<keel::f64>(foldFm.lineHeight));
                    approxCenterLine = keel::min(
                        totalLines - 1u,
                        keel::as<keel::usize>(keel::max(0.0, keel::floor(state.scrollY / estLineH)))
                    );
                }
                const keel::usize winBucket = approxCenterLine / kWindowedFoldBucketLines;
                if (forceRebuild || !state.cachedFoldEnabled || state.cachedFoldSyntaxHash != foldSyntaxHash ||
                    state.cachedFoldWindowBucket != winBucket) {
                    const keel::usize winStart = (approxCenterLine > kWindowedFoldRadiusLines)
                        ? (approxCenterLine - kWindowedFoldRadiusLines) : 0u;
                    const keel::usize winEnd = keel::min(totalLines, approxCenterLine + kWindowedFoldRadiusLines);
                    ComputeFoldRegions(
                        source, opts.syntax.has_value() ? &*opts.syntax : nullptr, foldRegions,
                        winStart, winEnd, state.preservedFoldedRegions
                    );
                    state.cachedFoldEnabled = true;
                    state.cachedFoldSyntaxHash = foldSyntaxHash;
                    state.cachedFoldWindowBucket = winBucket;
                }
            }
            keel::usize writeIdx = 0u;
            for (keel::usize i = 0u; i < state.foldedLines.size(); ++i) {
                const keel::usize fl = state.foldedLines[i];
                if (FindFoldRegionStartingAt(foldRegions, fl) != nullptr) {
                    state.foldedLines[writeIdx++] = fl;
                }
            }
            state.foldedLines.resize(writeIdx);
        } else {
            foldRegions.clear();
            state.cachedFoldEnabled = false;
            state.cachedFoldWindowBucket = keel::as<keel::usize>(-1);
            state.foldedLines.clear();
            state.preservedFoldedRegions.clear();
        }
    };
    refreshFoldRegions(docChangedForCache);

    if (ctrl != nullptr) {
        const keel::u64 fEp = TextAreaControllerAccess::FoldEpoch(*ctrl);
        if (fEp != state.seenFoldEpoch) {
            state.seenFoldEpoch = fEp;
            state.foldedLines.clear();
            state.preservedFoldedRegions.clear();
            if (opts.codeFolding) {
                for (keel::usize fl : TextAreaControllerAccess::ReqFoldedLines(*ctrl)) {
                    if (fl < source.LineCount()) {
                        refreshFoldRegions(false, fl);
                        if (const FoldRegion* fr = FindFoldRegionStartingAt(foldRegions, fl)) {
                            state.foldedLines.push_back(fl);
                            state.preservedFoldedRegions.push_back(*fr);
                        }
                    }
                }
            }
        }
    }

    auto toggleBreakpointAtLine = [&](keel::usize line1Based) {
        if (line1Based == 0u || line1Based > source.LineCount()) return;
        const keel::ArrayRef<keel::usize> bpView = activeBreakpoints.as_ref();
        keel::usize foundIdx = bpView.size();
        for (keel::usize i = 0u; i < bpView.size(); ++i) {
            if (bpView[i] == line1Based) {
                foundIdx = i;
                break;
            }
        }
        if (foundIdx < bpView.size()) {
            activeBreakpoints.erase_at(foundIdx);
        } else {
            activeBreakpoints.push_back(line1Based);
            SortSizeT(activeBreakpoints.as_mut_ref());
        }
        res.debugAction = CodeDebugAction::ToggleBreakpoint;
        res.toggledBreakpointLine = line1Based;
    };

    auto ensureLineUnfolded = [&](keel::usize line0Based) -> bool {
        if (state.foldedLines.empty()) return false;
        keel::usize writeIdx = 0u;
        bool changedAny = false;
        for (keel::usize i = 0u; i < state.foldedLines.size(); ++i) {
            const keel::usize fl = state.foldedLines[i];
            bool shouldUnfold = false;
            if (const FoldRegion* r = FindFoldRegionStartingAt(foldRegions, fl)) {
                shouldUnfold = (line0Based > r->startLine && line0Based <= r->endLine);
            }
            if (!shouldUnfold) {
                state.foldedLines[writeIdx++] = fl;
            } else {
                changedAny = true;
                for (keel::usize pi = 0u; pi < state.preservedFoldedRegions.size(); ++pi) {
                    if (state.preservedFoldedRegions[pi].startLine == fl) {
                        state.preservedFoldedRegions.remove_at(pi);
                        break;
                    }
                }
            }
        }
        state.foldedLines.resize(writeIdx);
        return changedAny;
    };

    if (optsCopy.executionLine > 0u && optsCopy.executionLine != state.prevExecutionLine) {
        ensureLineUnfolded(optsCopy.executionLine - 1u);
    }

    // Projection & single-pass layout helper
    TextViewProjection proj{};
    keel::Array<VisualLine> unusedExactBuf;
    keel::Array<keel::usize> unusedSmallPref;
    keel::Array<keel::usize> unusedChunkPref;

    auto computeLayout = [&]() -> EditorLayoutRects {
        return ComputeEditorLayout(
            refBounds, source, optsCopy, activeSize, canvas, theme,
            state.zoom, state.scrollX, state.scrollY, copyFeedbackActive,
            state.searchOpen, state.replaceOpen, state.gotoOpen,
            foldRegions, state.foldedLines, docCacheKey, &state, nullptr,
            proj, unusedExactBuf, unusedSmallPref, unusedChunkPref,
            state.debugToolbarRatio,
            &ctx.GetStrings()
        );
    };

    EditorLayoutRects L = computeLayout();
    bool layoutDirty = false;

    auto scrollLogicalLineIntoView = [&](keel::usize line0Based) {
        if (ensureLineUnfolded(line0Based)) {
            L = computeLayout();
        }
        const keel::usize targetVis = proj.LogicalLineToVisualRow(line0Based);
        const keel::f64 lineTop = keel::as<keel::f64>(targetVis) * keel::as<keel::f64>(L.lineHeight);
        const keel::f64 lineBot = lineTop + keel::as<keel::f64>(L.lineHeight);
        const keel::f64 vpH = keel::as<keel::f64>(L.textViewport.h);
        if (lineTop < state.scrollY || lineBot > state.scrollY + vpH) {
            state.scrollY = keel::clamp(lineTop - vpH * 0.35, 0.0, L.maxScrollY);
        }
    };

    if (optsCopy.executionLine > 0u && optsCopy.executionLine != state.prevExecutionLine) {
        scrollLogicalLineIntoView(optsCopy.executionLine - 1u);
        state.prevExecutionLine = optsCopy.executionLine;
    } else if (optsCopy.executionLine == 0u) {
        state.prevExecutionLine = 0u;
    }

    auto setCursorAndAnchor = [&](keel::usize newCur, keel::usize newAnc) {
        const keel::usize maxOff = source.ByteLength();
        newCur = keel::min(newCur, maxOff);
        newAnc = keel::min(newAnc, maxOff);
        state.cursor = newCur;
        state.anchor = newAnc;
        state.selectionStart = keel::min(newCur, newAnc);
        state.selectionEnd = keel::max(newCur, newAnc);
        if (!isDocMode) {
            ctx.SetTextEditCursor(id, newCur, newAnc);
        } else if (mutDoc) {
            mutDoc->BreakUndoCoalesce();
        }
    };

    // Cached search helper (only scans when docCacheKey / query / matchCase / wholeWord changes!)
    auto ensureSearchCache = [&]() {
        if (!state.searchOpen || state.searchQuery.empty()) {
            state.cachedSearchMatches.clear();
            state.searchMatchCount = 0u;
            state.searchMatchesCapped = false;
            state.activeMatchIdx = 0u;
            state.cachedSearchKey = 0u;
            for (keel::u8& b : state.cachedSearchRulerBuckets) b = 0u;
            return;
        }
        const keel::u64 searchKey = keel::hash_args(
            docCacheKey, state.searchQuery.as_ref(), state.matchCase, state.wholeWord);
        if (state.cachedSearchKey != searchKey) {
            FindAllSearchMatches(
                source, state.searchQuery.as_ref(), state.matchCase, state.wholeWord,
                state.cachedSearchMatches, state.cachedSearchRulerBuckets.as_mut_ref(),
                state.searchMatchesCapped, kMaxStoredSearchMatches
            );
            state.cachedSearchKey = searchKey;
        }
        state.searchMatchCount = state.cachedSearchMatches.size();
        if (state.activeMatchIdx >= state.cachedSearchMatches.size()) {
            state.activeMatchIdx = 0u;
        }
    };

    // --- Handle IDE & Debugger Keyboard Shortcuts when focused ---
    bool modifiedByIdeCommand = false;
    auto toggleCommentSelection = [&]() {
        if (effectiveReadOnly || lineCmtPrefix.empty()) return;
        const keel::StringRef cmtPrefix = lineCmtPrefix;
        keel::usize selS = state.selectionStart;
        keel::usize selE = state.selectionEnd;
        if (selE > selS && selE <= source.ByteLength() && source.ByteAt(selE - 1u) == '\n') {
            --selE;
        }
        const keel::usize firstLine = source.OffsetToLineCol(selS).line;
        const keel::usize lastLine = source.OffsetToLineCol(selE).line;

        bool allCommented = true;
        bool hasNonBlankLine = false;
        keel::String lineScratch;
        for (keel::usize li = firstLine; li <= lastLine; ++li) {
            const TextLineRange lr = source.LineByteRange(li);
            const keel::StringRef ls = source.ReadSliceRef(lr.startByte, keel::min<keel::usize>(lr.contentBytes, 256u), lineScratch);
            keel::usize p = 0u;
            while (p < ls.size() && (ls[p] == ' ' || ls[p] == '\t')) ++p;
            if (p >= ls.size()) continue;
            hasNonBlankLine = true;
            if (!ls.substr(p).starts_with(cmtPrefix)) {
                allCommented = false;
                break;
            }
        }
        if (!hasNonBlankLine) {
            allCommented = false;
        }

        if (mutDoc) {
            const keel::usize origCur = state.cursor;
            const keel::usize origAnc = state.anchor;
            keel::usize newCur = origCur;
            keel::usize newAnc = origAnc;
            TextDocument::EditGroupScope grp(*mutDoc);
            for (keel::usize li = lastLine + 1u; li > firstLine; --li) {
                const keel::usize lineIdx = li - 1u;
                const TextLineRange lr = mutDoc->LineByteRange(lineIdx);
                mutDoc->ReadSlice(lr.startByte, keel::min<keel::usize>(lr.contentBytes, 256u), lineScratch);
                const keel::StringRef ls = lineScratch.as_ref();
                keel::usize p = 0u;
                while (p < ls.size() && (ls[p] == ' ' || ls[p] == '\t')) ++p;
                if (p >= ls.size() && firstLine != lastLine) continue;

                const keel::usize editPos = lr.startByte + p;
                if (allCommented && ls.substr(p).starts_with(cmtPrefix)) {
                    keel::usize remLen = cmtPrefix.size();
                    if (p + remLen < ls.size() && ls[p + remLen] == ' ') ++remLen;
                    mutDoc->ReplaceRange(editPos, remLen, keel::StringRef{}, origCur, origAnc, newCur, newAnc, true, false);
                    if (newCur > editPos) newCur = (newCur >= editPos + remLen) ? (newCur - remLen) : editPos;
                    if (newAnc > editPos) newAnc = (newAnc >= editPos + remLen) ? (newAnc - remLen) : editPos;
                } else if (!allCommented) {
                    keel::SmallString<32> ins;
                    ins.append(cmtPrefix);
                    ins.push_back(' ');
                    mutDoc->ReplaceRange(editPos, 0u, ins.as_ref(), origCur, origAnc, newCur, newAnc, true, false);
                    if (newCur >= editPos) newCur += ins.size();
                    if (newAnc >= editPos) newAnc += ins.size();
                }
            }
            source = makeSourceView();
            syncDocumentDeltas();
            setCursorAndAnchor(newCur, newAnc);
            modifiedByIdeCommand = true;
            layoutDirty = true;
        } else if (!isDocMode) {
            keel::String newDoc = keel::String::from(valStr);
            keel::usize newCur = state.cursor;
            keel::usize newAnc = (state.cursor == state.selectionStart) ? state.selectionEnd : state.selectionStart;
            keel::isize cumulativeShift = 0;

            for (keel::usize li = firstLine; li <= lastLine; ++li) {
                const keel::usize lineStart = keel::as<keel::usize>(keel::as<keel::isize>(logicalLines[li].startOffset) + cumulativeShift);
                const keel::usize lineLen = logicalLines[li].length;
                const keel::StringRef ls = newDoc.as_ref().substr(lineStart, lineLen);
                keel::usize p = 0u;
                while (p < ls.size() && (ls[p] == ' ' || ls[p] == '\t')) ++p;
                if (p >= ls.size() && firstLine != lastLine) continue;

                const keel::usize editPos = lineStart + p;
                if (allCommented && ls.substr(p).starts_with(cmtPrefix)) {
                    keel::usize remLen = cmtPrefix.size();
                    if (p + remLen < ls.size() && ls[p + remLen] == ' ') ++remLen;
                    StringEraseSpan(newDoc, editPos, remLen);
                    if (newCur > editPos) newCur = (newCur >= editPos + remLen) ? (newCur - remLen) : editPos;
                    if (newAnc > editPos) newAnc = (newAnc >= editPos + remLen) ? (newAnc - remLen) : editPos;
                    cumulativeShift -= keel::as<keel::isize>(remLen);
                } else if (!allCommented) {
                    keel::SmallString<32> ins;
                    ins.append(cmtPrefix);
                    ins.push_back(' ');
                    StringInsertSpan(newDoc, editPos, ins);
                    if (newCur >= editPos) newCur += ins.size();
                    if (newAnc >= editPos) newAnc += ins.size();
                    cumulativeShift += keel::as<keel::isize>(ins.size());
                }
            }

            ctx.EnsureTextEdit(id, valStr, true, effectiveReadOnly);
            ctx.ApplyTextEditChange(id, newDoc, newCur, newAnc);
            valStr = ctx.AllocString(ctx.EnsureTextEdit(id, newDoc, true, effectiveReadOnly));
            SplitLogicalLines(valStr, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
            state.cachedDocHash = keel::hash_args(valStr);
            state.cachedDocSize = valStr.size();
            docCacheKey = keel::hash_args(state.cachedDocHash, valStr.size());
            source = makeSourceView();
            setCursorAndAnchor(newCur, newAnc);
            modifiedByIdeCommand = true;
            layoutDirty = true;
        }
    };

    auto applyCompletionCandidate = [&](const CodeCompletionItem& item, keel::usize rawStart, keel::usize rawEnd) {
        if (effectiveReadOnly) return;
        const keel::String insOwned = keel::String::from(item.insertText.empty() ? item.label : item.insertText);
        const keel::StringRef ins = insOwned.as_ref();
        const keel::usize maxOff = source.ByteLength();
        const keel::usize repStart = source.SnapToUtf8Boundary(keel::min(rawStart, maxOff));
        const keel::usize repEnd = source.SnapToUtf8Boundary(keel::clamp(rawEnd, repStart, maxOff));
        const keel::usize newCur = repStart + ins.size();
        if (mutDoc) {
            mutDoc->ReplaceRange(repStart, repEnd - repStart, ins, state.cursor, state.anchor, newCur, newCur, true, false);
            source = makeSourceView();
            syncDocumentDeltas();
            setCursorAndAnchor(newCur, newCur);
            modifiedByIdeCommand = true;
            layoutDirty = true;
        } else if (!isDocMode) {
            keel::String newDoc;
            newDoc.reserve(valStr.size() - (repEnd - repStart) + ins.size());
            newDoc.append(valStr.substr(0u, repStart));
            newDoc.append(ins);
            newDoc.append(valStr.substr(repEnd));
            ctx.EnsureTextEdit(id, valStr, true, effectiveReadOnly);
            ctx.ApplyTextEditChange(id, newDoc, newCur, newCur);
            valStr = ctx.EnsureTextEdit(id, newDoc, true, effectiveReadOnly);
            SplitLogicalLines(valStr, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
            state.cachedDocHash = keel::hash_args(valStr);
            state.cachedDocSize = valStr.size();
            docCacheKey = keel::hash_args(state.cachedDocHash, valStr.size());
            source = makeSourceView();
            setCursorAndAnchor(newCur, newCur);
            modifiedByIdeCommand = true;
            layoutDirty = true;
        }
        if (ctrl != nullptr) {
            ctrl->ClearCompletions();
            state.seenCompRev = TextAreaControllerAccess::CompRevision(*ctrl);
        }
        ctx.ResetCursorBlink();
        ctx.RequestRepaint(2);
    };

    if (ctrl != nullptr) {
        const keel::u64 ovEp = TextAreaControllerAccess::OverlayEpoch(*ctrl);
        if (ovEp != state.seenOverlayEpoch) {
            state.seenOverlayEpoch = ovEp;
            switch (TextAreaControllerAccess::GetOverlayCmd(*ctrl)) {
                case TextAreaControllerAccess::OverlayCmd::OpenFind:
                    if (opts.enableSearch) {
                        state.searchOpen = true;
                        state.gotoOpen = false;
                        state.pendingOverlayFocus = detail::TextAreaOverlayTarget::Find;
                        state.lastOverlayInput = detail::TextAreaOverlayTarget::Find;
                        if (!TextAreaControllerAccess::OverlayQuery(*ctrl).empty()) {
                            state.searchQuery.assign(TextAreaControllerAccess::OverlayQuery(*ctrl));
                        }
                        state.syncFindEditBuffer = true;
                        layoutDirty = true;
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::OpenReplace:
                    if (opts.enableSearch && !effectiveReadOnly) {
                        state.searchOpen = true;
                        state.replaceOpen = true;
                        state.gotoOpen = false;
                        if (!TextAreaControllerAccess::OverlayQuery(*ctrl).empty()) {
                            state.searchQuery.assign(TextAreaControllerAccess::OverlayQuery(*ctrl));
                            state.syncFindEditBuffer = true;
                        }
                        if (!TextAreaControllerAccess::OverlayReplace(*ctrl).empty()) {
                            state.replaceQuery.assign(TextAreaControllerAccess::OverlayReplace(*ctrl));
                        }
                        state.pendingOverlayFocus = state.searchQuery.empty()
                            ? detail::TextAreaOverlayTarget::Find
                            : detail::TextAreaOverlayTarget::Replace;
                        state.lastOverlayInput = state.pendingOverlayFocus;
                        state.syncReplaceEditBuffer = true;
                        layoutDirty = true;
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::OpenGoToLine:
                    if (opts.enableSearch) {
                        state.gotoOpen = true;
                        state.searchOpen = false;
                        state.pendingOverlayFocus = detail::TextAreaOverlayTarget::GoTo;
                        state.lastOverlayInput = detail::TextAreaOverlayTarget::GoTo;
                        state.gotoQuery.clear();
                        state.syncGoToEditBuffer = true;
                        layoutDirty = true;
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::CloseAll:
                    state.searchOpen = false;
                    state.replaceOpen = false;
                    state.gotoOpen = false;
                    state.pendingOverlayFocus = detail::TextAreaOverlayTarget::None;
                    if (isFocused && !editorDirectFocused) {
                        ctx.RequestFocus(id);
                        editorDirectFocused = ctx.IsFocused(id);
                        isFocused = ctx.IsFocusWithin(id);
                        res.focused = isFocused;
                    }
                    layoutDirty = true;
                    break;
                case TextAreaControllerAccess::OverlayCmd::None:
                    break;
            }
        }

        const keel::u64 navEp = TextAreaControllerAccess::NavEpoch(*ctrl);
        if (navEp != state.seenNavEpoch) {
            const auto navKind = TextAreaControllerAccess::GetNavKind(*ctrl);
            if (navKind == TextAreaControllerAccess::NavKind::LineCol) {
                const keel::usize line0 = keel::min(TextAreaControllerAccess::NavLine1(*ctrl) - 1u, source.LineCount() - 1u);
                if (opts.codeFolding && source.LineCount() > kWindowedFoldThresholdLines) {
                    refreshFoldRegions(false, line0);
                }
                const keel::usize col0 = TextAreaControllerAccess::NavCol1(*ctrl) - 1u;
                const keel::usize dest = source.SnapToUtf8Boundary(source.LineColToOffset(line0, col0));
                setCursorAndAnchor(dest, dest);
                state.prevCursor = dest;
                if (hadLayoutBounds) {
                    state.seenNavEpoch = navEp;
                    if (ensureLineUnfolded(line0)) {
                        L = computeLayout();
                    }
                    const keel::usize targetVis = proj.LogicalLineToVisualRow(line0);
                    const keel::f64 lineTop = keel::as<keel::f64>(targetVis) * keel::as<keel::f64>(L.lineHeight);
                    const keel::f64 lineBot = lineTop + keel::as<keel::f64>(L.lineHeight);
                    const keel::f64 vpH = keel::as<keel::f64>(L.textViewport.h);
                    if (lineTop < state.scrollY || lineBot > state.scrollY + vpH) {
                        state.scrollY = keel::clamp(lineTop - vpH * 0.35, 0.0, L.maxScrollY);
                    }
                    if (!opts.wordWrap && L.textViewport.w > 0.0f) {
                        const VisualLine cvl = proj.VisualRowAt(targetVis);
                        const keel::usize colOff = (dest >= cvl.startOffset) ? keel::min(dest - cvl.startOffset, cvl.length) : 0u;
                        keel::String navScratch;
                        const keel::f64 curX = MeasureColumnXInVisualRow(source, cvl, colOff, L.metrics, textStyle, canvas, opts.tabSize, navScratch);
                        const keel::f64 margin = 24.0;
                        const keel::f64 vpW = keel::as<keel::f64>(L.textViewport.w);
                        if (curX < state.scrollX + margin) {
                            state.scrollX = keel::max(0.0, curX - margin);
                        } else if (curX > state.scrollX + vpW - margin) {
                            state.scrollX = keel::clamp(curX - vpW * 0.65, 0.0, L.maxScrollX);
                        }
                    }
                }
                ctx.ResetCursorBlink();
            } else if (navKind == TextAreaControllerAccess::NavKind::ByteRange) {
                const keel::usize maxOff = source.ByteLength();
                const keel::usize anc = source.SnapToUtf8Boundary(keel::min(TextAreaControllerAccess::NavAnchorByte(*ctrl), maxOff));
                const keel::usize cur = source.SnapToUtf8Boundary(keel::min(TextAreaControllerAccess::NavCursorByte(*ctrl), maxOff));
                const keel::usize line0 = source.OffsetToLineCol(cur).line;
                if (opts.codeFolding && source.LineCount() > kWindowedFoldThresholdLines) {
                    refreshFoldRegions(false, line0);
                }
                setCursorAndAnchor(cur, anc);
                state.prevCursor = cur;
                if (hadLayoutBounds) {
                    state.seenNavEpoch = navEp;
                    scrollLogicalLineIntoView(line0);
                    if (!opts.wordWrap && L.textViewport.w > 0.0f) {
                        const keel::usize targetVis = proj.LogicalLineToVisualRow(line0);
                        const VisualLine cvl = proj.VisualRowAt(targetVis);
                        const keel::usize colOff = (cur >= cvl.startOffset) ? keel::min(cur - cvl.startOffset, cvl.length) : 0u;
                        keel::String navScratch;
                        const keel::f64 curX = MeasureColumnXInVisualRow(source, cvl, colOff, L.metrics, textStyle, canvas, opts.tabSize, navScratch);
                        const keel::f64 margin = 24.0;
                        const keel::f64 vpW = keel::as<keel::f64>(L.textViewport.w);
                        if (curX < state.scrollX + margin) {
                            state.scrollX = keel::max(0.0, curX - margin);
                        } else if (curX > state.scrollX + vpW - margin) {
                            state.scrollX = keel::clamp(curX - vpW * 0.65, 0.0, L.maxScrollX);
                        }
                    }
                }
                ctx.ResetCursorBlink();
            }
        }

        const keel::u64 revEp = TextAreaControllerAccess::RevealEpoch(*ctrl);
        if (hadLayoutBounds && revEp != state.seenRevealEpoch) {
            state.seenRevealEpoch = revEp;
            const keel::usize line0 = keel::min(TextAreaControllerAccess::RevealLine1(*ctrl) - 1u, source.LineCount() - 1u);
            if (opts.codeFolding && source.LineCount() > kWindowedFoldThresholdLines) {
                refreshFoldRegions(false, line0);
            }
            if (ensureLineUnfolded(line0)) {
                L = computeLayout();
            }
            const keel::usize targetVis = proj.LogicalLineToVisualRow(line0);
            const keel::f64 lineTop = keel::as<keel::f64>(targetVis) * keel::as<keel::f64>(L.lineHeight);
            const keel::f64 vpH = keel::as<keel::f64>(L.textViewport.h);
            if (TextAreaControllerAccess::RevealCenter(*ctrl)) {
                state.scrollY = keel::clamp(lineTop - vpH * 0.35, 0.0, L.maxScrollY);
            } else {
                scrollLogicalLineIntoView(line0);
            }
        }

        const keel::u64 scrEp = TextAreaControllerAccess::ScrollEpoch(*ctrl);
        if (hadLayoutBounds && scrEp != state.seenScrollEpoch) {
            state.seenScrollEpoch = scrEp;
            if (TextAreaControllerAccess::ReqScrollBottom(*ctrl)) {
                state.scrollY = L.maxScrollY;
            } else {
                state.scrollX = keel::clamp(TextAreaControllerAccess::ReqScrollX(*ctrl), 0.0, L.maxScrollX);
                state.scrollY = keel::clamp(TextAreaControllerAccess::ReqScrollY(*ctrl), 0.0, L.maxScrollY);
            }
        }

        const keel::u64 compRev = TextAreaControllerAccess::CompRevision(*ctrl);
        if (compRev != state.seenCompRev) {
            state.seenCompRev = compRev;
            state.compSelectedIdx = 0u;
            state.compHoveredIdx = -1;
            state.compScrollY = 0.0f;
            if (!effectiveDisabled && !effectiveReadOnly && opts.enableCompletions && ctrl->Completions().size() == 1u) {
                applyCompletionCandidate(
                    ctrl->Completions()[0u],
                    TextAreaControllerAccess::CompReplaceStart(*ctrl),
                    TextAreaControllerAccess::CompReplaceEnd(*ctrl)
                );
            }
        }
    }

    if (isFocused) {
        // KeyAction::Find (Ctrl+F)
        if (opts.enableSearch && ctx.ConsumeAction(KeyAction::Find)) {
            state.searchOpen = true;
            state.gotoOpen = false;
            state.pendingOverlayFocus = detail::TextAreaOverlayTarget::Find;
            state.lastOverlayInput = detail::TextAreaOverlayTarget::Find;
            state.syncFindEditBuffer = true;
            layoutDirty = true;
            if (editorDirectFocused) {
                keel::usize s0 = 0u, s1 = 0u;
                bool hasSelForFind = false;
                if (isDocMode) {
                    s0 = state.selectionStart;
                    s1 = state.selectionEnd;
                    hasSelForFind = (s1 > s0);
                } else {
                    hasSelForFind = ctx.GetTextEditSelection(id, s0, s1) && s1 > s0;
                }
                if (hasSelForFind && (s1 - s0) <= 64u) {
                    keel::String selScratch;
                    const keel::StringRef sel = source.ReadSliceRef(s0, s1 - s0, selScratch);
                    if (sel.find('\n') == keel::StringRef::npos) {
                        state.searchQuery.assign(sel);
                    }
                }
            }
        }
        // KeyAction::Replace (Ctrl+H)
        if (opts.enableSearch && !effectiveReadOnly && ctx.ConsumeAction(KeyAction::Replace)) {
            state.searchOpen = true;
            state.replaceOpen = true;
            state.gotoOpen = false;
            layoutDirty = true;
            if (state.searchQuery.empty() && editorDirectFocused) {
                keel::usize s0 = 0u, s1 = 0u;
                bool hasSelForFind = false;
                if (isDocMode) {
                    s0 = state.selectionStart;
                    s1 = state.selectionEnd;
                    hasSelForFind = (s1 > s0);
                } else {
                    hasSelForFind = ctx.GetTextEditSelection(id, s0, s1) && s1 > s0;
                }
                if (hasSelForFind && (s1 - s0) <= 64u) {
                    keel::String selScratch;
                    const keel::StringRef sel = source.ReadSliceRef(s0, s1 - s0, selScratch);
                    if (sel.find('\n') == keel::StringRef::npos) {
                        state.searchQuery.assign(sel);
                        state.syncFindEditBuffer = true;
                    }
                }
            }
            state.pendingOverlayFocus = state.searchQuery.empty()
                ? detail::TextAreaOverlayTarget::Find
                : detail::TextAreaOverlayTarget::Replace;
            state.lastOverlayInput = state.pendingOverlayFocus;
            if (state.pendingOverlayFocus == detail::TextAreaOverlayTarget::Find) {
                state.syncFindEditBuffer = true;
            } else {
                state.syncReplaceEditBuffer = true;
            }
        }
        // KeyAction::GoToLine (Ctrl+G)
        if (opts.enableSearch && ctx.ConsumeAction(KeyAction::GoToLine)) {
            state.gotoOpen = true;
            state.searchOpen = false;
            state.pendingOverlayFocus = detail::TextAreaOverlayTarget::GoTo;
            state.lastOverlayInput = detail::TextAreaOverlayTarget::GoTo;
            state.gotoQuery.clear();
            state.syncGoToEditBuffer = true;
            layoutDirty = true;
        }
        // KeyAction::ToggleComment (Ctrl+/)
        if (editorDirectFocused && !effectiveReadOnly && ctx.ConsumeAction(KeyAction::ToggleComment)) {
            toggleCommentSelection();
        }

        // Debugger actions (F9, F5, Shift+F5, F10, F11, Shift+F11)
        if ((opts.breakpoints.valid() || opts.enableBreakpoints) && ctx.ConsumeAction(KeyAction::ToggleBreakpoint)) {
            const keel::usize curLine0 = source.OffsetToLineCol(state.cursor).line;
            toggleBreakpointAtLine(curLine0 + 1u);
        }
        if (ctx.ConsumeAction(KeyAction::DebugContinue)) res.debugAction = CodeDebugAction::Continue;
        else if (ctx.ConsumeAction(KeyAction::DebugStop)) res.debugAction = CodeDebugAction::Stop;
        if (ctx.ConsumeAction(KeyAction::DebugStepOver)) res.debugAction = CodeDebugAction::StepOver;
        if (ctx.ConsumeAction(KeyAction::DebugStepInto)) res.debugAction = CodeDebugAction::StepInto;
        else if (ctx.ConsumeAction(KeyAction::DebugStepOut)) res.debugAction = CodeDebugAction::StepOut;
    }

    ensureSearchCache();
    keel::Array<SearchMatch>& searchMatches = state.cachedSearchMatches;

    auto jumpToSearchMatch = [&](keel::usize matchIdx) {
        if (searchMatches.empty()) return;
        state.activeMatchIdx = matchIdx % searchMatches.size();
        const SearchMatch& m = searchMatches[state.activeMatchIdx];
        setCursorAndAnchor(m.endOffset, m.startOffset);
        scrollLogicalLineIntoView(m.logicalLine);
    };

    auto performReplaceOne = [&]() {
        if (effectiveReadOnly || searchMatches.empty()) return;
        if (state.activeMatchIdx >= searchMatches.size()) state.activeMatchIdx = 0u;
        const SearchMatch m = searchMatches[state.activeMatchIdx];
        const keel::usize newCur = m.startOffset + state.replaceQuery.size();
        if (mutDoc) {
            mutDoc->ReplaceRange(m.startOffset, m.endOffset - m.startOffset, state.replaceQuery.as_ref(),
                                 state.cursor, state.anchor, newCur, newCur, true, false);
            source = makeSourceView();
            syncDocumentDeltas();
        } else if (!isDocMode) {
            keel::String newDoc;
            newDoc.reserve(valStr.size() - (m.endOffset - m.startOffset) + state.replaceQuery.size());
            newDoc.append(valStr.substr(0u, m.startOffset));
            newDoc.append(state.replaceQuery);
            newDoc.append(valStr.substr(m.endOffset));
            if (ctx.HasActiveTextEdit(id)) {
                ctx.ApplyTextEditChange(id, newDoc, newCur, newCur);
                valStr = ctx.AllocString(ctx.EnsureTextEdit(id, newDoc, true, effectiveReadOnly));
            } else {
                valStr = ctx.AllocString(newDoc.as_ref());
            }
            SplitLogicalLines(valStr, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
            state.cachedDocHash = keel::hash_args(valStr);
            state.cachedDocSize = valStr.size();
            docCacheKey = keel::hash_args(state.cachedDocHash, valStr.size());
            source = makeSourceView();
        }
        ensureSearchCache();
        if (!searchMatches.empty()) {
            if (state.activeMatchIdx >= searchMatches.size()) state.activeMatchIdx = 0u;
            jumpToSearchMatch(state.activeMatchIdx);
        } else {
            setCursorAndAnchor(newCur, newCur);
        }
        modifiedByIdeCommand = true;
        layoutDirty = true;
    };

    auto performReplaceAll = [&]() {
        if (effectiveReadOnly || searchMatches.empty() || state.searchQuery.empty()) return;
        if (mutDoc) {
            const keel::usize origCur = state.cursor;
            const keel::usize origAnc = state.anchor;
            {
                TextDocument::EditGroupScope grp(*mutDoc);
                for (keel::usize i = searchMatches.size(); i > 0u; --i) {
                    const SearchMatch& m = searchMatches[i - 1u];
                    mutDoc->ReplaceRange(m.startOffset, m.endOffset - m.startOffset, state.replaceQuery.as_ref(),
                                         origCur, origAnc, origCur, origAnc, true, false);
                }
            }
            source = makeSourceView();
            syncDocumentDeltas();
            const keel::usize clampedCur = keel::min(origCur, mutDoc->ByteLength());
            setCursorAndAnchor(clampedCur, clampedCur);
        } else if (!isDocMode) {
            keel::String newDoc;
            newDoc.reserve(valStr.size());
            keel::usize lastPos = 0u;
            for (const SearchMatch& m : searchMatches) {
                newDoc.append(valStr.substr(lastPos, m.startOffset - lastPos));
                newDoc.append(state.replaceQuery);
                lastPos = m.endOffset;
            }
            newDoc.append(valStr.substr(lastPos));
            const keel::usize newCur = keel::min(state.cursor, newDoc.size());
            if (ctx.HasActiveTextEdit(id)) {
                ctx.ApplyTextEditChange(id, newDoc, newCur, newCur);
                valStr = ctx.AllocString(ctx.EnsureTextEdit(id, newDoc, true, effectiveReadOnly));
            } else {
                valStr = ctx.AllocString(newDoc.as_ref());
            }
            setCursorAndAnchor(newCur, newCur);
            SplitLogicalLines(valStr, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
            state.cachedDocHash = keel::hash_args(valStr);
            state.cachedDocSize = valStr.size();
            docCacheKey = keel::hash_args(state.cachedDocHash, valStr.size());
            source = makeSourceView();
        }
        ensureSearchCache();
        modifiedByIdeCommand = true;
        layoutDirty = true;
    };

    // FindNext / FindPrev (F3 / Shift+F3)
    if (isFocused) {
        const bool findNext = ctx.ConsumeAction(KeyAction::FindNext);
        const bool findPrev = !findNext && ctx.ConsumeAction(KeyAction::FindPrev);
        if (findNext || findPrev) {
            if (!state.searchOpen) {
                state.searchOpen = true;
                layoutDirty = true;
                ensureSearchCache();
            }
            if (!searchMatches.empty()) {
                const keel::usize n = searchMatches.size();
                const keel::usize nextIdx = findPrev ? ((state.activeMatchIdx + n - 1u) % n) : ((state.activeMatchIdx + 1u) % n);
                jumpToSearchMatch(nextIdx);
            }
        }
    }

    // Allocate host Node upfront so composite child overlays (Find / Replace / Go to Line)
    // can attach real child widgets (`InputField`, `Button`, `Text`) with zero frame lag!
    Node* node = ctx.CreateNode(NodeType::TextArea, id);
    node->clipChildren = (state.searchOpen || state.gotoOpen);

    // Composite Find / Replace / Go to Line child AnchoredOverlay
    if (state.searchOpen || state.gotoOpen) {
        if (layoutDirty) {
            L = computeLayout();
            layoutDirty = false;
        }

        const UiSize tbSize = L.toolbarSize;
        const ComponentMetrics& tbCm = theme.GetMetrics(tbSize);
        const keel::f32 pad = keel::max(4.0f, tbCm.itemGap * 0.65f);
        const keel::f32 gap = keel::max(3.0f, tbCm.itemGap * 0.50f);
        const keel::f32 overlayMargin = keel::max(4.0f, tbCm.itemGap * 0.75f);
        const keel::f32 vBarReserve = L.needVScroll ? theme.GetScrollbar(activeSize).trackWidth : 0.0f;
        const keel::f32 rightInset = keel::max(0.0f, L.editorBox.Right() - L.innerBounds.Right()) +
                                     vBarReserve + L.minimapWidth + overlayMargin;
        const keel::f32 topInset = keel::max(0.0f, L.innerBounds.y - L.editorBox.y) + overlayMargin;
        const keel::f32 leftInset = keel::max(0.0f, L.innerBounds.x - L.editorBox.x) + overlayMargin;
        const keel::f32 bottomInset = keel::max(0.0f, L.editorBox.Bottom() - L.innerBounds.Bottom()) + L.statusBarHeight + overlayMargin;
        const keel::f32 overlayRad = theme.ResolveRadius(keel::kNullOpt, tbSize);

        ButtonOptions sqMeasureOpts{};
        sqMeasureOpts.icon = Icon::Close();
        sqMeasureOpts.square = true;
        const keel::f32 sqBtn = detail::Button::Measure(sqMeasureOpts, tbSize, canvas, theme).x;
        const keel::f32 countW = keel::round(tbCm.defaultHeight * 2.5f);
        const keel::f32 maxPanelW = tbCm.defaultHeight * 14.5f;
        const keel::f32 availPanelW = (L.textViewport.w > 1.0f)
            ? keel::min(maxPanelW, keel::max(tbCm.defaultHeight * 6.5f, L.textViewport.w - tbCm.itemGap))
            : maxPanelW;
        const keel::f32 leadW = (state.searchOpen && !effectiveReadOnly) ? (sqBtn + gap) : 0.0f;
        const keel::f32 trailW = state.searchOpen
            ? (sqBtn * 5.0f + countW + gap * 6.0f)
            : (sqBtn + gap);
        const keel::f32 findInputW = keel::max(
            tbCm.defaultHeight * 2.2f,
            availPanelW - pad * 2.0f - leadW - trailW
        );

        const UiStrings& uiStrings = ctx.GetStrings();
        bool queryEdited = false;
        bool matchOptsToggled = false;
        bool findEnterSubmitted = false;
        bool replaceEnterSubmitted = false;
        bool gotoEnterSubmitted = false;
        bool closeOverlayRequested = false;
        Node* overlayNode = nullptr;

        ctx.PushContainer(node);
        {
            auto idScope = ctx.IdScope(id.value);
            auto ownerScope = ctx.ScopedFocusOwner(id, /*trapTab=*/false);

            const Id overlayPanelId = ctx.MakeChildId(keel::CallSite::current());
            state.lastOverlayPanelId = overlayPanelId;

            if (auto ov = detail::BeginAnchoredOverlay(ctx, overlayPanelId, {
                .align = detail::AnchoredOverlayAlign::TopRight,
                .hostMargin = Padding(leftInset, topInset, rightInset, bottomInset),
                .padding = Padding::All(pad),
                .gap = gap,
                .cornerRadius = overlayRad,
                .size = tbSize,
                .direction = FlexDirection::Column
            })) {
                overlayNode = ov.GetNode();

                if (state.searchOpen) {
                    if (auto row1 = guikit::Row(ctx, {
                        .gap = gap,
                        .padding = Padding::All(0.0f),
                        .align = Alignment::Center,
                        .width = SizeMode::Fit,
                        .height = SizeMode::Fit
                    })) {
                        if (!effectiveReadOnly) {
                            if (guikit::Button(ctx, {
                                .icon = state.replaceOpen ? Icon::ChevronDown() : Icon::ChevronRight(),
                                .active = state.replaceOpen,
                                .square = true,
                                .focusable = false,
                                .tooltip = ctx.FormatTooltip("Toggle Replace", KeyAction::Replace),
                                .disabled = effectiveDisabled,
                                .size = tbSize,
                                .style = state.replaceOpen ? ButtonStyle::Solid : ButtonStyle::Ghost,
                                .variant = state.replaceOpen ? UiVariant::Primary : UiVariant::Default
                            })) {
                                state.replaceOpen = !state.replaceOpen;
                                layoutDirty = true;
                            }
                        }

                        {
                            auto trapScope = ctx.ScopedFocusOwner(overlayPanelId, /*trapTab=*/true);
                            constexpr keel::CallSite kFindLoc = keel::CallSite::current();
                            const Id findInputId = ctx.PeekNextChildId(kFindLoc);
                            state.lastFindInputId = findInputId;
                            if (state.pendingOverlayFocus == detail::TextAreaOverlayTarget::Find) {
                                ctx.BindFocusOwner(id, findInputId, /*trapTab=*/false);
                                ctx.BindFocusOwner(overlayPanelId, findInputId, /*trapTab=*/true);
                                ctx.RequestFocus(findInputId, FocusReason::Keyboard);
                                state.pendingOverlayFocus = detail::TextAreaOverlayTarget::None;
                                state.lastOverlayInput = detail::TextAreaOverlayTarget::Find;
                            }
                            if (state.syncFindEditBuffer) {
                                state.syncFindEditBuffer = false;
                                if (ctx.IsFocused(findInputId) || ctx.HasActiveTextEdit(findInputId)) {
                                    ctx.EnsureTextEdit(findInputId, state.searchQuery.as_ref(), /*multiline=*/false, effectiveDisabled);
                                    ctx.SetTextEditBuffer(findInputId, state.searchQuery.as_ref());
                                    ctx.SetTextEditCursor(findInputId, state.searchQuery.size(), 0u);
                                }
                            }
                            const Response findRes = guikit::InputField(ctx, state.searchQuery, {
                                .placeholder = uiStrings.findPlaceholder,
                                .selectAllOnFocus = true,
                                .blurOnSubmit = false,
                                .blurOnCancel = false,
                                .showPlaceholderWhenFocused = true,
                                .disabled = effectiveDisabled,
                                .size = tbSize,
                                .width = AxisSize::Fixed(findInputW)
                            }, kFindLoc);
                            if (findRes.focused) {
                                state.lastOverlayInput = detail::TextAreaOverlayTarget::Find;
                            }
                            if (findRes.changed) {
                                queryEdited = true;
                            }
                            if (findRes.submitted) {
                                findEnterSubmitted = true;
                            }
                        }

                        if (guikit::Button(ctx, {
                            .text = "Aa",
                            .active = state.matchCase,
                            .square = true,
                            .focusable = false,
                            .tooltip = "Match Case",
                            .disabled = effectiveDisabled,
                            .size = tbSize,
                            .style = state.matchCase ? ButtonStyle::Solid : ButtonStyle::Ghost,
                            .variant = state.matchCase ? UiVariant::Primary : UiVariant::Default
                        })) {
                            state.matchCase = !state.matchCase;
                            matchOptsToggled = true;
                        }

                        if (guikit::Button(ctx, {
                            .text = "ab",
                            .active = state.wholeWord,
                            .square = true,
                            .focusable = false,
                            .tooltip = "Match Whole Word",
                            .disabled = effectiveDisabled,
                            .size = tbSize,
                            .style = state.wholeWord ? ButtonStyle::Solid : ButtonStyle::Ghost,
                            .variant = state.wholeWord ? UiVariant::Primary : UiVariant::Default
                        })) {
                            state.wholeWord = !state.wholeWord;
                            matchOptsToggled = true;
                        }

                        if (queryEdited || matchOptsToggled) {
                            ensureSearchCache();
                            if (queryEdited) {
                                state.activeMatchIdx = 0u;
                                if (!searchMatches.empty()) {
                                    const keel::usize idx = FindFirstSearchMatchAtOrAfter(searchMatches, state.cursor);
                                    state.activeMatchIdx = (idx < searchMatches.size()) ? idx : 0u;
                                    scrollLogicalLineIntoView(searchMatches[state.activeMatchIdx].logicalLine);
                                }
                            }
                        }

                        char cntBuf[32]{};
                        keel::StringRef cntStr{};
                        if (state.searchQuery.empty()) {
                            cntStr = "0/0";
                        } else if (searchMatches.empty()) {
                            cntStr = "0 res";
                        } else if (state.searchMatchesCapped) {
                            cntStr = keel::format_buf(cntBuf, "{}/{}+", state.activeMatchIdx + 1u, searchMatches.size());
                        } else {
                            cntStr = keel::format_buf(cntBuf, "{}/{}", state.activeMatchIdx + 1u, searchMatches.size());
                        }
                        const UiVariant cntVar = (!state.searchQuery.empty() && searchMatches.empty())
                            ? UiVariant::Danger
                            : UiVariant::Secondary;
                        if (auto cntBox = guikit::Row(ctx, {
                            .padding = Padding::All(0.0f),
                            .align = Alignment::Center,
                            .justify = Justify::Center,
                            .width = AxisSize::Fixed(countW),
                            .height = SizeMode::Fit
                        })) {
                            guikit::Text(ctx, cntStr, {
                                .role = TextRole::LabelSmall,
                                .variant = cntVar
                            });
                        }

                        if (guikit::Button(ctx, {
                            .icon = Icon::ArrowUp(),
                            .square = true,
                            .focusable = false,
                            .tooltip = ctx.FormatTooltip("Previous Match", KeyAction::FindPrev),
                            .disabled = effectiveDisabled || searchMatches.empty(),
                            .size = tbSize,
                            .style = ButtonStyle::Ghost
                        })) {
                            if (!searchMatches.empty()) {
                                const keel::usize n = searchMatches.size();
                                jumpToSearchMatch((state.activeMatchIdx + n - 1u) % n);
                            }
                        }

                        if (guikit::Button(ctx, {
                            .icon = Icon::ArrowDown(),
                            .square = true,
                            .focusable = false,
                            .tooltip = ctx.FormatTooltip("Next Match", KeyAction::FindNext),
                            .disabled = effectiveDisabled || searchMatches.empty(),
                            .size = tbSize,
                            .style = ButtonStyle::Ghost
                        })) {
                            if (!searchMatches.empty()) {
                                jumpToSearchMatch((state.activeMatchIdx + 1u) % searchMatches.size());
                            }
                        }

                        if (guikit::Button(ctx, {
                            .icon = Icon::Close(),
                            .square = true,
                            .focusable = false,
                            .tooltip = ctx.FormatTooltip("Close", KeyAction::Cancel),
                            .disabled = effectiveDisabled,
                            .size = tbSize,
                            .style = ButtonStyle::Ghost
                        })) {
                            closeOverlayRequested = true;
                        }
                    }

                    if (state.replaceOpen && !effectiveReadOnly) {
                        if (auto row2 = guikit::Row(ctx, {
                            .gap = gap,
                            .padding = Padding(leadW, 0.0f, 0.0f, 0.0f),
                            .align = Alignment::Center,
                            .width = SizeMode::Fit,
                            .height = SizeMode::Fit
                        })) {
                            {
                                auto trapScope = ctx.ScopedFocusOwner(overlayPanelId, /*trapTab=*/true);
                                constexpr keel::CallSite kRepLoc = keel::CallSite::current();
                                const Id repInputId = ctx.PeekNextChildId(kRepLoc);
                                state.lastReplaceInputId = repInputId;
                                if (state.pendingOverlayFocus == detail::TextAreaOverlayTarget::Replace) {
                                    ctx.BindFocusOwner(id, repInputId, /*trapTab=*/false);
                                    ctx.BindFocusOwner(overlayPanelId, repInputId, /*trapTab=*/true);
                                    ctx.RequestFocus(repInputId, FocusReason::Keyboard);
                                    state.pendingOverlayFocus = detail::TextAreaOverlayTarget::None;
                                    state.lastOverlayInput = detail::TextAreaOverlayTarget::Replace;
                                }
                                if (state.syncReplaceEditBuffer) {
                                    state.syncReplaceEditBuffer = false;
                                    if (ctx.IsFocused(repInputId) || ctx.HasActiveTextEdit(repInputId)) {
                                        ctx.EnsureTextEdit(repInputId, state.replaceQuery.as_ref(), /*multiline=*/false, effectiveDisabled);
                                        ctx.SetTextEditBuffer(repInputId, state.replaceQuery.as_ref());
                                        ctx.SetTextEditCursor(repInputId, state.replaceQuery.size(), 0u);
                                    }
                                }
                                const keel::f32 repInputW = findInputW + sqBtn * 2.0f + gap * 2.0f;
                                const Response repRes = guikit::InputField(ctx, state.replaceQuery, {
                                    .placeholder = uiStrings.replacePlaceholder,
                                    .selectAllOnFocus = true,
                                    .blurOnSubmit = false,
                                    .blurOnCancel = false,
                                    .disabled = effectiveDisabled,
                                    .size = tbSize,
                                    .width = AxisSize::Fixed(repInputW)
                                }, kRepLoc);
                                if (repRes.focused) {
                                    state.lastOverlayInput = detail::TextAreaOverlayTarget::Replace;
                                }
                                if (repRes.submitted) {
                                    replaceEnterSubmitted = true;
                                }
                            }

                            if (guikit::Button(ctx, {
                                .text = "1",
                                .icon = Icon::Replace(),
                                .focusable = false,
                                .tooltip = "Replace Next Match",
                                .disabled = effectiveDisabled || searchMatches.empty(),
                                .size = tbSize,
                                .style = ButtonStyle::Ghost
                            })) {
                                performReplaceOne();
                            }

                            if (guikit::Button(ctx, {
                                .text = uiStrings.replaceAll,
                                .icon = Icon::ReplaceAll(),
                                .focusable = false,
                                .tooltip = "Replace All Matches",
                                .disabled = effectiveDisabled || searchMatches.empty(),
                                .size = tbSize,
                                .style = ButtonStyle::Ghost
                            })) {
                                performReplaceAll();
                            }
                        }
                    } else {
                        state.lastReplaceInputId = Id::Null();
                    }
                    state.lastGoToInputId = Id::Null();
                } else if (state.gotoOpen) {
                    state.lastFindInputId = Id::Null();
                    state.lastReplaceInputId = Id::Null();
                    char ph[96]{};
                    const keel::usize phLen = keel::format_buf(ph, sizeof(ph), uiStrings.goToLineFormat, source.LineCount());
                    const keel::StringRef goToPh = ctx.AllocString(keel::StringRef(ph, phLen));

                    if (auto rowG = guikit::Row(ctx, {
                        .gap = gap,
                        .padding = Padding::All(0.0f),
                        .align = Alignment::Center,
                        .width = SizeMode::Fit,
                        .height = SizeMode::Fit
                    })) {
                        guikit::Text(ctx, goToPh, {
                            .role = TextRole::LabelSmall,
                            .variant = UiVariant::Secondary
                        });
                        {
                            auto trapScope = ctx.ScopedFocusOwner(overlayPanelId, /*trapTab=*/true);
                            constexpr keel::CallSite kGoToLoc = keel::CallSite::current();
                            const Id gotoInputId = ctx.PeekNextChildId(kGoToLoc);
                            state.lastGoToInputId = gotoInputId;
                            if (state.pendingOverlayFocus == detail::TextAreaOverlayTarget::GoTo) {
                                ctx.BindFocusOwner(id, gotoInputId, /*trapTab=*/false);
                                ctx.BindFocusOwner(overlayPanelId, gotoInputId, /*trapTab=*/true);
                                ctx.RequestFocus(gotoInputId, FocusReason::Keyboard);
                                state.pendingOverlayFocus = detail::TextAreaOverlayTarget::None;
                                state.lastOverlayInput = detail::TextAreaOverlayTarget::GoTo;
                            }
                            if (state.syncGoToEditBuffer) {
                                state.syncGoToEditBuffer = false;
                                if (ctx.IsFocused(gotoInputId) || ctx.HasActiveTextEdit(gotoInputId)) {
                                    ctx.EnsureTextEdit(gotoInputId, state.gotoQuery.as_ref(), /*multiline=*/false, effectiveDisabled);
                                    ctx.SetTextEditBuffer(gotoInputId, state.gotoQuery.as_ref());
                                    ctx.SetTextEditCursor(gotoInputId, state.gotoQuery.size(), 0u);
                                }
                            }
                            const keel::f32 goToW = keel::clamp(
                                tbCm.defaultHeight * 3.6f,
                                52.0f,
                                keel::max(52.0f, availPanelW - pad * 2.0f - sqBtn - gap * 2.0f)
                            );
                            const Response gotoRes = guikit::InputField(ctx, state.gotoQuery, {
                                .filter = InputFilter::Digits,
                                .selectAllOnFocus = true,
                                .blurOnSubmit = false,
                                .blurOnCancel = false,
                                .showPlaceholderWhenFocused = true,
                                .disabled = effectiveDisabled,
                                .size = tbSize,
                                .width = AxisSize::Fixed(goToW)
                            }, kGoToLoc);
                            if (gotoRes.focused) {
                                state.lastOverlayInput = detail::TextAreaOverlayTarget::GoTo;
                            }
                            if (gotoRes.submitted) {
                                gotoEnterSubmitted = true;
                            }
                        }

                        if (guikit::Button(ctx, {
                            .icon = Icon::Close(),
                            .square = true,
                            .focusable = false,
                            .tooltip = ctx.FormatTooltip("Close", KeyAction::Cancel),
                            .disabled = effectiveDisabled,
                            .size = tbSize,
                            .style = ButtonStyle::Ghost
                        })) {
                            closeOverlayRequested = true;
                        }
                    }
                }
            }
        }
        ctx.PopContainer(node);

        editorDirectFocused = ctx.IsFocused(id) && !effectiveDisabled;
        isFocused = ctx.IsFocusWithin(id) && !effectiveDisabled;
        res.focused = isFocused;

        // Modifier-Enter & Escape actions while overlay is active
        if (findEnterSubmitted) {
            if (!searchMatches.empty()) {
                jumpToSearchMatch((state.activeMatchIdx + 1u) % searchMatches.size());
            }
        } else if (state.lastFindInputId.IsValid() && ctx.IsFocused(state.lastFindInputId)) {
            KeyModifiers eMods{};
            if ((ctx.ConsumeKey(Key::Enter, eMods) || ctx.ConsumeKey(Key::NumpadEnter, eMods)) && eMods.shift) {
                if (!searchMatches.empty()) {
                    const keel::usize n = searchMatches.size();
                    jumpToSearchMatch((state.activeMatchIdx + n - 1u) % n);
                }
            }
        }

        if (replaceEnterSubmitted) {
            performReplaceOne();
        } else if (state.lastReplaceInputId.IsValid() && ctx.IsFocused(state.lastReplaceInputId)) {
            KeyModifiers eMods{};
            if ((ctx.ConsumeKey(Key::Enter, eMods) || ctx.ConsumeKey(Key::NumpadEnter, eMods)) && eMods.ctrl && eMods.alt) {
                performReplaceAll();
            }
        }

        if (gotoEnterSubmitted) {
            const auto lineRes = keel::parse_u64(state.gotoQuery);
            if (lineRes.is_ok() && lineRes.value() >= 1u) {
                const keel::usize targetLine1 = keel::as<keel::usize>(lineRes.value());
                const keel::usize line0 = keel::min(targetLine1 - 1u, source.LineCount() - 1u);
                const keel::usize destOffset = source.LineByteRange(line0).startByte;
                setCursorAndAnchor(destOffset, destOffset);
                scrollLogicalLineIntoView(line0);
            }
            closeOverlayRequested = true;
        }

        if (closeOverlayRequested || (isFocused && ctx.ConsumeAction(KeyAction::Cancel))) {
            state.searchOpen = false;
            state.gotoOpen = false;
            state.pendingOverlayFocus = detail::TextAreaOverlayTarget::None;
            node->clipChildren = false;
            if (overlayNode != nullptr && overlayNode->parent == node) {
                node->RemoveChild(overlayNode);
            }
            ctx.RequestFocus(id, FocusReason::Keyboard);
            editorDirectFocused = ctx.IsFocused(id) && !effectiveDisabled;
            isFocused = ctx.IsFocusWithin(id) && !effectiveDisabled;
            res.focused = isFocused;
            layoutDirty = true;
            ctx.RequestRepaint(2);
        }
    } else {
        state.lastOverlayPanelId = Id::Null();
        state.lastFindInputId = Id::Null();
        state.lastReplaceInputId = Id::Null();
        state.lastGoToInputId = Id::Null();
    }

    if (layoutDirty) {
        if (modifiedByIdeCommand) {
            refreshFoldRegions(true);
        }
        L = computeLayout();
        layoutDirty = false;
    }

    const Vec2 mousePos = ctx.GetMousePos();

    // Caret Autocomplete Popup mouse hover, wheel, and click handling
    bool overCompPopup = false;
    bool consumedByCompPopup = false;
    bool acceptedCompletionNow = false;
    if (!effectiveDisabled && !effectiveReadOnly && opts.enableCompletions &&
        ctrl != nullptr && ctrl->Completions().size() > 1u &&
        state.wasCompPopupOpen && state.lastCompPopupRect.w > 0.0f &&
        ctx.IsPopupOpen(id)) {
        auto hitScope = ctx.ScopedOverlayHitCheck(id, OverlayLayer::Popup);
        const bool popupOccluded =
            ctx.IsOverlayOccluded(id, mousePos, OverlayLayer::Popup) ||
            ctx.IsMouseOccluded(id, mousePos);
        state.compHoveredIdx = -1;
        if (!popupOccluded && state.lastCompPopupRect.Contains(mousePos)) {
            overCompPopup = true;
            if (state.lastCompContentRect.Contains(mousePos) && state.lastCompRowH > 1.0f) {
                const keel::f32 relY = (mousePos.y - state.lastCompContentRect.y) + state.compScrollY;
                const keel::i32 idx = keel::as<keel::i32>(keel::floor(relY / state.lastCompRowH));
                if (idx >= 0 && keel::as<keel::usize>(idx) < ctrl->Completions().size()) {
                    state.compHoveredIdx = idx;
                }
            }
            const Vec2 wh = ctx.GetMouseWheel();
            if (keel::abs(wh.y) > 0.001f) {
                state.compScrollY = keel::clamp(
                    state.compScrollY - wh.y * state.lastCompRowH * 2.5f,
                    0.0f,
                    state.lastMaxCompScroll
                );
                ctx.ConsumeMouseWheel();
                ctx.RequestRepaint(2);
            }
            if (ctx.IsMouseClicked()) {
                if (state.compHoveredIdx >= 0 && keel::as<keel::usize>(state.compHoveredIdx) < ctrl->Completions().size()) {
                    const CodeCompletionItem chosen = ctrl->Completions()[keel::as<keel::usize>(state.compHoveredIdx)];
                    applyCompletionCandidate(
                        chosen,
                        TextAreaControllerAccess::CompReplaceStart(*ctrl),
                        TextAreaControllerAccess::CompReplaceEnd(*ctrl)
                    );
                    acceptedCompletionNow = true;
                }
                ctx.RequestFocus(id);
                editorDirectFocused = ctx.IsFocused(id);
                isFocused = ctx.IsFocusWithin(id);
                res.focused = isFocused;
                consumedByCompPopup = true;
            }
        } else if (!popupOccluded && ctx.IsMouseClicked()) {
            ctrl->ClearCompletions();
            state.seenCompRev = TextAreaControllerAccess::CompRevision(*ctrl);
        }
    }

    const bool editorHovered = res.hovered && !overCompPopup;
    const Rect resizeGripRect = (optsCopy.resizable && L.editorBox.w > 24.0f && L.editorBox.h > 24.0f)
        ? Rect(L.editorBox.Right() - 14.0f, L.editorBox.Bottom() - 14.0f, 14.0f, 14.0f)
        : Rect{};
    const bool resizeCornerHovered = optsCopy.resizable && !effectiveDisabled && editorHovered && resizeGripRect.Contains(mousePos);
    const bool copyHovered = opts.showCopyButton && editorHovered && L.copyBtnRect.w > 0.0f && L.copyBtnRect.Contains(mousePos);
    const bool zoomHovered = opts.allowZoom && editorHovered && L.zoomBtnRect.w > 0.0f && L.zoomBtnRect.Contains(mousePos);
    const bool vStartBtnHovered = L.needVScroll && L.vHasButtons && editorHovered && L.vStartBtnRect.Contains(mousePos);
    const bool vEndBtnHovered   = L.needVScroll && L.vHasButtons && editorHovered && L.vEndBtnRect.Contains(mousePos);
    const bool hStartBtnHovered = L.needHScroll && L.hHasButtons && editorHovered && L.hStartBtnRect.Contains(mousePos);
    const bool hEndBtnHovered   = L.needHScroll && L.hHasButtons && editorHovered && L.hEndBtnRect.Contains(mousePos);
    const bool vThumbHovered = L.needVScroll && editorHovered && L.vThumbRect.Contains(mousePos);
    const bool hThumbHovered = L.needHScroll && editorHovered && L.hThumbRect.Contains(mousePos);
    const bool vTrackHovered = L.needVScroll && editorHovered && L.vTrackRect.Contains(mousePos);
    const bool hTrackHovered = L.needHScroll && editorHovered && L.hTrackRect.Contains(mousePos);
    const bool minimapHovered = L.hasMinimap && editorHovered && L.minimapRect.Contains(mousePos);
    const bool minimapSliderHovered = minimapHovered && L.minimapSliderRect.Contains(mousePos);

    // Hit-test Debug Toolbar buttons & 6-dot drag grip handle
    keel::i32 hoveredDebugBtn = -1;
    if (opts.showDebugToolbar && editorHovered && L.debugToolbar.panelRect.w > 0.0f && L.debugToolbar.panelRect.Contains(mousePos)) {
        for (keel::i32 i = 0; i < 6; ++i) {
            if (L.debugToolbar.btnRects[keel::as<keel::usize>(i)].Contains(mousePos)) {
                hoveredDebugBtn = i;
                break;
            }
        }
        if (hoveredDebugBtn < 0) {
            hoveredDebugBtn = L.debugToolbar.gripRect.Contains(mousePos) ? 98 : 99;
        }
    }

    // Hit-test Gutter (Breakpoints & Code Folding chevrons) using f64 scroll
    keel::i32 hoveredGutterLine = -1;
    keel::i32 hoveredFoldLine = -1;
    const Rect foldHitBand(
        L.innerBounds.x + L.gutter.foldColX - 2.0f,
        L.gutterRect.y,
        L.gutter.foldColWidth + 4.0f,
        L.gutterRect.h
    );
    if (editorHovered && L.gutterRect.w > 0.0f &&
        (L.gutterRect.Contains(mousePos) || (opts.codeFolding && foldHitBand.Contains(mousePos)))) {
        const keel::f64 relY = keel::as<keel::f64>(mousePos.y - L.textViewport.y) + state.scrollY;
        const keel::f64 rawIdxF = keel::floor(relY / keel::max(1.0, keel::as<keel::f64>(L.lineHeight)));
        if (rawIdxF >= 0.0 && rawIdxF < keel::as<keel::f64>(L.totalVisualRows)) {
            const VisualLine vl = proj.VisualRowAt(keel::as<keel::usize>(rawIdxF));
            if (vl.isFirstSubLine) {
                if (opts.codeFolding && foldHitBand.Contains(mousePos)) {
                    if (FindFoldRegionStartingAt(foldRegions, vl.logicalLine) != nullptr) {
                        hoveredFoldLine = keel::as<keel::i32>(vl.logicalLine);
                    }
                } else if (L.gutterRect.Contains(mousePos) && (opts.breakpoints.valid() || opts.enableBreakpoints)) {
                    hoveredGutterLine = keel::as<keel::i32>(vl.logicalLine);
                }
            }
        }
    }

    // Hit-test "[...]" summary pill at the end of a folded line
    keel::i32 hoveredFoldPillLine = -1;
    if (editorHovered && hoveredDebugBtn < 0 && !copyHovered && !zoomHovered &&
        opts.codeFolding && !state.foldedLines.empty() && L.textViewport.Contains(mousePos)) {
        const keel::f64 relY = keel::as<keel::f64>(mousePos.y - L.textViewport.y) + state.scrollY;
        const keel::f64 relX = keel::as<keel::f64>(mousePos.x - L.textViewport.x) + state.scrollX;
        const keel::f64 rawVisF = keel::floor(relY / keel::max(1.0, keel::as<keel::f64>(L.lineHeight)));
        if (rawVisF >= 0.0 && rawVisF < keel::as<keel::f64>(L.totalVisualRows)) {
            const VisualLine vl = proj.VisualRowAt(keel::as<keel::usize>(rawVisF));
            if (vl.isFirstSubLine && IsLineFoldedStart(state.foldedLines, vl.logicalLine)) {
                keel::String pillScratch;
                const keel::f64 lineEndX = MeasureColumnXInVisualRow(
                    source, vl, vl.length, L.metrics, textStyle, canvas, opts.tabSize, pillScratch);
                const keel::f64 pillStartX = lineEndX + keel::as<keel::f64>(L.metrics.spaceAdvance) * 0.4;
                const keel::f64 pillEndX = lineEndX + keel::as<keel::f64>(L.metrics.spaceAdvance) * 5.4;
                if (relX >= pillStartX && relX <= pillEndX) {
                    hoveredFoldPillLine = keel::as<keel::i32>(vl.logicalLine);
                }
            }
        }
    }

    // Handle unified zoom (2-finger pinch, Ctrl+Wheel, KeyAction::ZoomIn/Out/Reset), touch scroll, and wheel scroll
    if (!effectiveDisabled && !consumedByCompPopup) {
        if (opts.allowZoom) {
            const ZoomInputResult zr = InteractZoom(ctx, id, res.rect, state.zoom, {
                .minZoom = 0.5f,
                .maxZoom = 3.0f,
                .defaultZoom = 1.0f,
                .step = 0.10f,
                .mode = ZoomStepMode::LinearSnap,
                .hovered = res.hovered,
                .focused = isFocused
            });
            if (zr.zoomChanged) {
                const keel::f32 relY = keel::clamp(zr.focalPos.y - L.textViewport.y, 0.0f, L.textViewport.h);
                applyZoomAnchor(zr.zoom, relY);
                L = computeLayout();
            }
        }

        const bool allowVScrollTouch = !optsCopy.autoHeight || optsCopy.maxHeight.has_value() || optsCopy.height.IsFixed();
        keel::discard(InteractTouchScroll(
            ctx,
            id,
            res.rect,
            state.scrollX,
            state.scrollY,
            L.maxScrollX,
            L.maxScrollY,
            !opts.wordWrap,
            allowVScrollTouch
        ));
    }

    if (res.hovered && !effectiveDisabled && !consumedByCompPopup) {
        const bool allowVScrollWheel = !optsCopy.autoHeight || optsCopy.maxHeight.has_value() || optsCopy.height.IsFixed();
        const Vec2 wheel = ctx.GetMouseWheel();
        if (keel::abs(wheel.y) > 0.001f || keel::abs(wheel.x) > 0.001f) {
            if (!opts.wordWrap && (ctx.GetKeyModifiers().shift || keel::abs(wheel.x) > keel::abs(wheel.y)) && L.maxScrollX > 0.0) {
                const keel::f64 delta = keel::as<keel::f64>((keel::abs(wheel.x) > 0.001f) ? wheel.x : wheel.y);
                state.scrollX = keel::clamp(state.scrollX - delta * keel::as<keel::f64>(L.lineHeight) * 2.5, 0.0, L.maxScrollX);
                ctx.ConsumeMouseWheel();
            } else if (allowVScrollWheel && L.maxScrollY > 0.0 && keel::abs(wheel.y) > 0.001f) {
                state.scrollY = keel::clamp(state.scrollY - keel::as<keel::f64>(wheel.y) * keel::as<keel::f64>(L.lineHeight) * 2.5, 0.0, L.maxScrollY);
                ctx.ConsumeMouseWheel();
            }
        }
    }

    // Handle LMB press on overlay buttons, debug toolbar, gutter, minimap, scrollbars, or text viewport
    bool consumedByChrome = consumedByCompPopup;
    bool toggledFoldThisFrame = false;
    auto toggleFoldAtStartLine = [&](keel::usize fl) {
        keel::usize foundIdx = state.foldedLines.size();
        for (keel::usize fi = 0u; fi < state.foldedLines.size(); ++fi) {
            if (state.foldedLines[fi] == fl) {
                foundIdx = fi;
                break;
            }
        }
        if (foundIdx < state.foldedLines.size()) {
            state.foldedLines.remove_at(foundIdx);
            for (keel::usize pi = 0u; pi < state.preservedFoldedRegions.size(); ++pi) {
                if (state.preservedFoldedRegions[pi].startLine == fl) {
                    state.preservedFoldedRegions.remove_at(pi);
                    break;
                }
            }
        } else {
            state.foldedLines.push_back(fl);
            if (const FoldRegion* fr = FindFoldRegionStartingAt(foldRegions, fl)) {
                bool alreadyPreserved = false;
                for (const FoldRegion& pr : state.preservedFoldedRegions) {
                    if (pr.startLine == fl) {
                        alreadyPreserved = true;
                        break;
                    }
                }
                if (!alreadyPreserved) {
                    state.preservedFoldedRegions.push_back(*fr);
                }
                // Relocate cursor/selection out of hidden lines to the fold header line (VS Code behavior)
                // so the auto-unfold guard does not immediately undo the fold the user just triggered!
                const keel::usize maxOff = source.ByteLength();
                const keel::usize curLine = source.OffsetToLineCol(keel::min(state.cursor, maxOff)).line;
                const keel::usize selStartLine = source.OffsetToLineCol(keel::min(state.selectionStart, maxOff)).line;
                const keel::usize selEndLine = source.OffsetToLineCol(keel::min(state.selectionEnd, maxOff)).line;
                const bool caretInFold =
                    (curLine > fr->startLine && curLine <= fr->endLine) ||
                    (selStartLine > fr->startLine && selStartLine <= fr->endLine) ||
                    (selEndLine > fr->startLine && selEndLine <= fr->endLine);
                if (caretInFold) {
                    const TextLineRange hdr = source.LineByteRange(fr->startLine);
                    const keel::usize hdrEnd = hdr.startByte + hdr.contentBytes;
                    setCursorAndAnchor(hdrEnd, hdrEnd);
                    state.prevCursor = hdrEnd;
                }
            }
        }
        toggledFoldThisFrame = true;
        layoutDirty = true;
    };
    if (mouseJustPressed && !consumedByCompPopup) {
        if (resizeCornerHovered) {
            consumedByChrome = true;
            if (res.doubleClicked) {
                state.userResizedHeight = 0.0f;
                state.draggingResizeCorner = false;
                optsCopy.height = opts.height;
                optsCopy.autoHeight = opts.autoHeight;
                optsCopy.maxHeight = opts.maxHeight;
                ctx.RequestRepaint(2);
            } else {
                state.draggingResizeCorner = true;
                state.resizeStartMouseY = mousePos.y;
                state.resizeStartBoxH = L.editorBox.h;
                ctx.RequestRepaint(2);
            }
        } else if (hoveredDebugBtn >= 0) {
            consumedByChrome = true;
            if (hoveredDebugBtn == 0) res.debugAction = CodeDebugAction::Continue;
            else if (hoveredDebugBtn == 1) res.debugAction = CodeDebugAction::StepOver;
            else if (hoveredDebugBtn == 2) res.debugAction = CodeDebugAction::StepInto;
            else if (hoveredDebugBtn == 3) res.debugAction = CodeDebugAction::StepOut;
            else if (hoveredDebugBtn == 4) res.debugAction = CodeDebugAction::Restart;
            else if (hoveredDebugBtn == 5) res.debugAction = CodeDebugAction::Stop;
            else {
                const keel::f32 dist = (mousePos - state.lastClickPos).Length();
                if ((now - state.lastClickTime) <= 0.35 && dist <= 6.0f) {
                    state.debugToolbarRatio = -1.0f;
                    state.draggingDebugToolbar = false;
                    layoutDirty = true;
                } else {
                    state.draggingDebugToolbar = true;
                    state.debugToolbarGrabOffset = mousePos.x - L.debugToolbar.panelRect.x;
                }
                state.lastClickTime = now;
                state.lastClickPos = mousePos;
            }
        } else if (hoveredFoldLine >= 0) {
            consumedByChrome = true;
            toggleFoldAtStartLine(keel::as<keel::usize>(hoveredFoldLine));
        } else if (hoveredGutterLine >= 0) {
            consumedByChrome = true;
            toggleBreakpointAtLine(keel::as<keel::usize>(hoveredGutterLine) + 1u);
        } else if (copyHovered) {
            consumedByChrome = true;
            if (state.selectionEnd > state.selectionStart && state.selectionEnd <= source.ByteLength()) {
                keel::String selCopy;
                const keel::StringRef slice = source.ReadSliceRef(state.selectionStart, state.selectionEnd - state.selectionStart, selCopy);
                ctx.SetClipboardText(slice);
            } else if (isDocMode) {
                keel::String fullCopy;
                docPtr->ExtractText(fullCopy);
                ctx.SetClipboardText(fullCopy.as_ref());
            } else {
                ctx.SetClipboardText(valStr);
            }
            state.copyFeedbackUntil = now + 1.5;
            ctx.RequestRepaint(3);
        } else if (zoomHovered) {
            consumedByChrome = true;
            applyZoomAnchor(1.0f);
            layoutDirty = true;
        } else if (minimapHovered) {
            consumedByChrome = true;
            state.draggingMinimap = true;
            if (L.minimapSliderRect.Contains(mousePos)) {
                state.dragGrabOffset = mousePos.y - L.minimapSliderRect.y;
            } else {
                constexpr keel::f64 kMiniStepD = 3.0;
                const keel::f64 localY = keel::max(0.0, keel::as<keel::f64>(mousePos.y - L.minimapRect.y));
                const keel::f64 clickedVisRow = keel::as<keel::f64>(L.minimapStartVis) + (localY / kMiniStepD);
                const keel::f64 targetCenterPx = clickedVisRow * keel::as<keel::f64>(L.lineHeight);
                state.scrollY = keel::clamp(
                    targetCenterPx - keel::as<keel::f64>(L.textViewport.h) * 0.5,
                    0.0,
                    L.maxScrollY
                );
                const keel::f64 newFrac = (L.maxScrollY > 0.0) ? (state.scrollY / L.maxScrollY) : 0.0;
                const keel::f32 sliderTravel = keel::max(0.0f, L.minimapEffH - L.minimapSliderRect.h);
                const keel::f32 newSliderY = L.minimapRect.y + keel::as<keel::f32>(newFrac * keel::as<keel::f64>(sliderTravel));
                state.dragGrabOffset = mousePos.y - newSliderY;
            }
        } else if (vStartBtnHovered) {
            consumedByChrome = true;
            state.scrollY = keel::max(0.0, state.scrollY - keel::as<keel::f64>(theme.GetScrollbar(activeSize).scrollStep));
        } else if (vEndBtnHovered) {
            consumedByChrome = true;
            state.scrollY = keel::min(L.maxScrollY, state.scrollY + keel::as<keel::f64>(theme.GetScrollbar(activeSize).scrollStep));
        } else if (hStartBtnHovered) {
            consumedByChrome = true;
            state.scrollX = keel::max(0.0, state.scrollX - keel::as<keel::f64>(theme.GetScrollbar(activeSize).scrollStep));
        } else if (hEndBtnHovered) {
            consumedByChrome = true;
            state.scrollX = keel::min(L.maxScrollX, state.scrollX + keel::as<keel::f64>(theme.GetScrollbar(activeSize).scrollStep));
        } else if (vThumbHovered) {
            consumedByChrome = true;
            state.draggingVThumb = true;
            state.dragGrabOffset = mousePos.y - L.vThumbRect.y;
        } else if (vTrackHovered) {
            consumedByChrome = true;
            const keel::f32 halfThumb = L.vThumbRect.h * 0.5f;
            const keel::f32 maxTravel = keel::max(1.0f, L.vTrackRect.h - L.vThumbRect.h);
            const keel::f64 t = keel::clamp(keel::as<keel::f64>(mousePos.y - L.vTrackRect.y - halfThumb) / keel::as<keel::f64>(maxTravel), 0.0, 1.0);
            state.scrollY = t * L.maxScrollY;
            state.draggingVThumb = true;
            state.dragGrabOffset = halfThumb;
        } else if (hThumbHovered) {
            consumedByChrome = true;
            state.draggingHThumb = true;
            state.dragGrabOffset = mousePos.x - L.hThumbRect.x;
        } else if (hTrackHovered) {
            consumedByChrome = true;
            const keel::f32 halfThumb = L.hThumbRect.w * 0.5f;
            const keel::f32 maxTravel = keel::max(1.0f, L.hTrackRect.w - L.hThumbRect.w);
            const keel::f64 t = keel::clamp(keel::as<keel::f64>(mousePos.x - L.hTrackRect.x - halfThumb) / keel::as<keel::f64>(maxTravel), 0.0, 1.0);
            state.scrollX = t * L.maxScrollX;
            state.draggingHThumb = true;
            state.dragGrabOffset = halfThumb;
        } else if (L.textCanvasRect.Contains(mousePos)) {
            // Clicking the "[...]" summary pill at the end of a folded line unfolds it immediately.
            if (hoveredFoldPillLine >= 0) {
                toggleFoldAtStartLine(keel::as<keel::usize>(hoveredFoldPillLine));
                consumedByChrome = true;
            } else {
                const KeyModifiers mods = ctx.GetKeyModifiers();
                const bool primaryOnly = opts.enableGoToDefinition && mods.IsPrimary() && !mods.shift && !mods.alt;
                if (!primaryOnly) {
                    state.draggingText = true;
                }
            }
        } else if (L.editorBox.Contains(mousePos)) {
            consumedByChrome = true;
        }
    }

    if (state.draggingDebugToolbar && ctx.IsMouseDown() && opts.showDebugToolbar && L.debugToolbar.panelRect.w > 0.0f) {
        hoveredDebugBtn = 98;
        const keel::f32 travel = L.debugToolbar.maxBarX - L.debugToolbar.minBarX;
        if (travel > 0.5f) {
            const keel::f32 targetX = mousePos.x - state.debugToolbarGrabOffset;
            state.debugToolbarRatio = keel::clamp((targetX - L.debugToolbar.minBarX) / travel, 0.0f, 1.0f);
            layoutDirty = true;
        }
    }
    if (layoutDirty) {
        L = computeLayout();
        layoutDirty = false;
    }

    // Detect `Primary+Hover` (`Ctrl+Hover`) navigable symbol link in textViewport
    bool hasCtrlHoverLink = false;
    keel::usize ctrlHoverLine0 = 0u;
    keel::usize ctrlHoverCol0 = 0u;
    keel::String ctrlHoverScratch;
    keel::StringRef ctrlHoverSym{};
    keel::usize ctrlHoverGlobalStart = 0u;
    keel::usize ctrlHoverLine1 = 0u;
    keel::usize ctrlHoverCol1 = 0u;
    if (opts.enableGoToDefinition && !effectiveDisabled && editorHovered && !overCompPopup &&
        (!ctx.IsMouseDown() || mouseJustPressed) && !state.draggingText &&
        !state.draggingVThumb && !state.draggingHThumb && !state.draggingMinimap &&
        !state.draggingDebugToolbar && !ctx.GetOpenPopupId().IsValid() &&
        hoveredDebugBtn < 0 && !copyHovered && !zoomHovered && !minimapHovered &&
        hoveredFoldPillLine < 0 && L.textViewport.Contains(mousePos) && L.totalVisualRows > 0u) {
        const KeyModifiers mods = ctx.GetKeyModifiers();
        if (mods.IsPrimary() && !mods.shift && !mods.alt) {
            const keel::f64 relY = keel::as<keel::f64>(mousePos.y - L.textViewport.y) + state.scrollY;
            const keel::f64 relX = keel::as<keel::f64>(mousePos.x - L.textViewport.x) + state.scrollX;
            const keel::f64 rawIdxF = keel::floor(relY / keel::max(1.0, keel::as<keel::f64>(L.lineHeight)));
            if (rawIdxF >= 0.0 && rawIdxF < keel::as<keel::f64>(L.totalVisualRows) && relX >= -1.0) {
                const VisualLine vl = proj.VisualRowAt(keel::as<keel::usize>(rawIdxF));
                const keel::usize colInSub = HitTestVisualRowX(source, vl, relX, L.metrics, textStyle, canvas, opts.tabSize, ctrlHoverScratch);
                const keel::usize hitOffset = vl.startOffset + colInSub;
                const keel::StringRef sym = ResolveNavigableSymbolAt(
                    source, hitOffset, /*allowCaretRightBoundary=*/true,
                    optsCopy, docCacheKey, &state, ctrlHoverScratch,
                    ctrlHoverGlobalStart, ctrlHoverLine1, ctrlHoverCol1
                );
                if (!sym.empty() && ctrlHoverCol1 >= 1u) {
                    const keel::usize symCol0 = ctrlHoverCol1 - 1u;
                    if (symCol0 + sym.size() > vl.startCol && symCol0 < vl.startCol + vl.length) {
                        const keel::usize s0 = (symCol0 >= vl.startCol) ? (symCol0 - vl.startCol) : 0u;
                        const keel::usize s1 = keel::min(vl.length, (symCol0 + sym.size()) - vl.startCol);
                        keel::String xScratch;
                        const keel::f64 tokX0 = MeasureColumnXInVisualRow(source, vl, s0, L.metrics, textStyle, canvas, opts.tabSize, xScratch);
                        const keel::f64 tokX1 = MeasureColumnXInVisualRow(source, vl, s1, L.metrics, textStyle, canvas, opts.tabSize, xScratch);
                        if (relX >= tokX0 - 1.0 && relX <= tokX1 + 1.0) {
                            hasCtrlHoverLink = true;
                            ctrlHoverLine0 = vl.logicalLine;
                            ctrlHoverCol0 = symCol0;
                            ctrlHoverSym = ctx.AllocString(sym);
                        }
                    }
                }
            }
        }
    }

    // Update mouse cursor shape by active drag state or hovered editor zone
    if (!effectiveDisabled) {
        if (state.draggingDebugToolbar) {
            ctx.SetCursor(CursorType::Move);
        } else if (state.draggingVThumb || state.draggingHThumb || state.draggingMinimap) {
            // Preserve default arrow while dragging scrollbars or minimap.
        } else if (state.draggingText) {
            ctx.SetCursor(CursorType::Text);
        } else if (overCompPopup) {
            if (state.compHoveredIdx >= 0) {
                ctx.SetCursor(CursorType::Pointer);
            }
        } else if (editorHovered) {
            const bool overScrollbar =
                vStartBtnHovered || vEndBtnHovered || hStartBtnHovered || hEndBtnHovered ||
                vThumbHovered || hThumbHovered || vTrackHovered || hTrackHovered;
            if (state.draggingResizeCorner || resizeCornerHovered) {
                ctx.SetCursor(CursorType::ResizeNS);
            } else if (hoveredDebugBtn == 98) {
                ctx.SetCursor(CursorType::Move);
            } else if (hasCtrlHoverLink ||
                       (hoveredDebugBtn >= 0 && hoveredDebugBtn < 6) ||
                       hoveredFoldLine >= 0 || hoveredGutterLine >= 0 ||
                       hoveredFoldPillLine >= 0 || copyHovered || zoomHovered) {
                ctx.SetCursor(CursorType::Pointer);
            } else if (hoveredDebugBtn == 99 || minimapHovered || overScrollbar) {
                // Default arrow over debug toolbar body, minimap, and scrollbars.
            } else if (L.textCanvasRect.Contains(mousePos)) {
                ctx.SetCursor(CursorType::Text);
            }
        }
    }

    if (state.draggingResizeCorner && ctx.IsMouseDown()) {
        const keel::f32 minH = keel::max(28.0f, opts.minHeight.value_or(48.0f));
        const keel::f32 maxH = keel::max(minH, opts.maxHeight.value_or(2400.0f));
        state.userResizedHeight = keel::clamp(
            state.resizeStartBoxH + (mousePos.y - state.resizeStartMouseY),
            minH,
            maxH
        );
        optsCopy.height = AxisSize::Fixed(state.userResizedHeight);
        optsCopy.autoHeight = false;
        ctx.SetCursor(CursorType::ResizeNS);
        ctx.RequestRepaint(2);
    }
    if (state.draggingMinimap && ctx.IsMouseDown() && L.hasMinimap && L.minimapRect.h > 0.0f) {
        const keel::f32 sliderTravel = keel::max(1.0f, L.minimapEffH - L.minimapSliderRect.h);
        const keel::f64 t = (L.minimapEffH > L.minimapSliderRect.h + 0.5f && L.maxScrollY > 0.0)
            ? keel::clamp(keel::as<keel::f64>(mousePos.y - L.minimapRect.y - state.dragGrabOffset) / keel::as<keel::f64>(sliderTravel), 0.0, 1.0)
            : 0.0;
        state.scrollY = t * L.maxScrollY;
    }
    if (state.draggingVThumb && ctx.IsMouseDown() && L.needVScroll) {
        const keel::f32 maxTravel = keel::max(1.0f, L.vTrackRect.h - L.vThumbRect.h);
        const keel::f64 t = keel::clamp(keel::as<keel::f64>(mousePos.y - L.vTrackRect.y - state.dragGrabOffset) / keel::as<keel::f64>(maxTravel), 0.0, 1.0);
        state.scrollY = t * L.maxScrollY;
    }
    if (state.draggingHThumb && ctx.IsMouseDown() && L.needHScroll) {
        const keel::f32 maxTravel = keel::max(1.0f, L.hTrackRect.w - L.hThumbRect.w);
        const keel::f64 t = keel::clamp(keel::as<keel::f64>(mousePos.x - L.hTrackRect.x - state.dragGrabOffset) / keel::as<keel::f64>(maxTravel), 0.0, 1.0);
        state.scrollX = t * L.maxScrollX;
    }

    state.scrollY = keel::clamp(state.scrollY, 0.0, L.maxScrollY);
    state.scrollX = keel::clamp(state.scrollX, 0.0, L.maxScrollX);

    keel::usize cursor = state.cursor;
    keel::usize selAnchor = state.anchor;
    keel::StringRef displayText = valStr;
    keel::String hitScratch;

    const bool activeInputSession = isDocMode ? isFocused : (isFocused || ctx.HasActiveTextEdit(id));
    if (activeInputSession) {
        if (!consumedByChrome && mouseRightPressed && L.textViewport.Contains(mousePos)) {
            const keel::f64 relY = keel::as<keel::f64>(mousePos.y - L.textViewport.y) + state.scrollY;
            const keel::f64 relX = keel::as<keel::f64>(mousePos.x - L.textViewport.x) + state.scrollX;
            const keel::f64 rawVisF = keel::floor(relY / keel::max(1.0, keel::as<keel::f64>(L.lineHeight)));
            const keel::usize visIdx = (rawVisF <= 0.0)
                ? 0u
                : keel::min(keel::as<keel::usize>(rawVisF), L.totalVisualRows - 1u);
            const VisualLine vl = proj.VisualRowAt(visIdx);
            const keel::usize colInSub = HitTestVisualRowX(source, vl, relX, L.metrics, textStyle, canvas, opts.tabSize, hitScratch);
            const keel::usize hitIdx = vl.startOffset + colInSub;
            const bool hasSelNow = (state.selectionEnd > state.selectionStart);
            if (!hasSelNow || hitIdx < state.selectionStart || hitIdx > state.selectionEnd) {
                setCursorAndAnchor(hitIdx, hitIdx);
                cursor = state.cursor;
                selAnchor = state.anchor;
            }
        }

        // Go to Definition keyboard shortcut (`F12`, works even in readOnly or with completions disabled)
        if (editorDirectFocused && opts.enableGoToDefinition && ctx.ConsumeAction(KeyAction::GoToDefinition)) {
            keel::String defScratch;
            keel::usize defOff = 0u, defLine1 = 0u, defCol1 = 0u;
            keel::usize queryOff = keel::min(state.cursor, source.ByteLength());
            if (state.selectionEnd > state.selectionStart && (state.selectionEnd - state.selectionStart) <= 128u) {
                queryOff = state.selectionStart;
            }
            const keel::StringRef sym = ResolveNavigableSymbolAt(
                source, queryOff, /*allowCaretRightBoundary=*/true,
                optsCopy, docCacheKey, &state, defScratch, defOff, defLine1, defCol1
            );
            if (!sym.empty()) {
                res.definitionRequested = true;
                res.definitionOffset = defOff;
                res.definitionLine = defLine1;
                res.definitionColumn = defCol1;
                res.definitionSymbol = ctx.AllocString(sym);
                ctx.RequestRepaint(2);
            }
        }

        // Caret Autocomplete keyboard handling (`KeyAction::TriggerSuggest` + popup navigation/accept)
        if (editorDirectFocused && !effectiveReadOnly && opts.enableCompletions) {
            ctx.ProcessPendingKeys([&](Key key, KeyModifiers mods) -> bool {
                if (ctx.MatchesAction(KeyAction::TriggerSuggest, key, mods)) {
                    const keel::usize safeOff = keel::min(state.cursor, source.ByteLength());
                    const TextLineCol lc = source.OffsetToLineCol(safeOff);
                    const TextLineRange lr = source.LineByteRange(lc.line);
                    keel::String prefScratch;
                    const keel::usize scanLen = keel::min<keel::usize>(lc.colBytes, 128u);
                    const keel::usize scanStart = lr.startByte + (lc.colBytes - scanLen);
                    const keel::StringRef tail = source.ReadSliceRef(scanStart, scanLen, prefScratch);
                    keel::usize p = tail.size();
                    while (p > 0u && IsIdentChar(tail[p - 1u])) {
                        --p;
                    }
                    res.completionRequested = true;
                    res.completionCursor = safeOff;
                    res.completionPrefix = ctx.AllocString(tail.substr(p));
                    ctx.RequestRepaint(2);
                    return true;
                }

                if (ctrl != nullptr && ctrl->Completions().size() > 1u) {
                    const keel::usize candCnt = ctrl->Completions().size();
                    if (state.compSelectedIdx >= candCnt) {
                        state.compSelectedIdx = 0u;
                    }
                    auto ensureCompRowVisible = [&]() {
                        if (state.lastCompRowH <= 1.0f || state.lastCompContentRect.h <= 1.0f) return;
                        const keel::f32 top = keel::as<keel::f32>(state.compSelectedIdx) * state.lastCompRowH;
                        const keel::f32 bot = top + state.lastCompRowH;
                        if (top < state.compScrollY) {
                            state.compScrollY = top;
                        } else if (bot > state.compScrollY + state.lastCompContentRect.h) {
                            state.compScrollY = bot - state.lastCompContentRect.h;
                        }
                        state.compScrollY = keel::clamp(state.compScrollY, 0.0f, state.lastMaxCompScroll);
                    };

                    static constexpr KeyAction kCompNavActions[] = {
                        KeyAction::MoveDown,
                        KeyAction::MoveUp,
                        KeyAction::MovePageDown,
                        KeyAction::MovePageUp,
                        KeyAction::MoveLineStart,
                        KeyAction::MoveLineEnd,
                        KeyAction::Confirm,
                        KeyAction::Indent,
                        KeyAction::Cancel
                    };
                    switch (ctx.ResolveActionIn(key, mods, kCompNavActions)) {
                        case KeyAction::MoveDown:
                            state.compSelectedIdx = (state.compSelectedIdx + 1u) % candCnt;
                            ensureCompRowVisible();
                            ctx.RequestRepaint(2);
                            return true;
                        case KeyAction::MoveUp:
                            state.compSelectedIdx = (state.compSelectedIdx + candCnt - 1u) % candCnt;
                            ensureCompRowVisible();
                            ctx.RequestRepaint(2);
                            return true;
                        case KeyAction::MovePageDown:
                            state.compSelectedIdx = keel::min(candCnt - 1u, state.compSelectedIdx + kMaxVisibleEditorCompletions);
                            ensureCompRowVisible();
                            ctx.RequestRepaint(2);
                            return true;
                        case KeyAction::MovePageUp:
                            state.compSelectedIdx = (state.compSelectedIdx > kMaxVisibleEditorCompletions)
                                ? (state.compSelectedIdx - kMaxVisibleEditorCompletions) : 0u;
                            ensureCompRowVisible();
                            ctx.RequestRepaint(2);
                            return true;
                        case KeyAction::MoveLineStart:
                            state.compSelectedIdx = 0u;
                            ensureCompRowVisible();
                            ctx.RequestRepaint(2);
                            return true;
                        case KeyAction::MoveLineEnd:
                            state.compSelectedIdx = candCnt - 1u;
                            ensureCompRowVisible();
                            ctx.RequestRepaint(2);
                            return true;
                        case KeyAction::Confirm:
                        case KeyAction::Indent: {
                            const CodeCompletionItem chosen = ctrl->Completions()[state.compSelectedIdx];
                            applyCompletionCandidate(
                                chosen,
                                TextAreaControllerAccess::CompReplaceStart(*ctrl),
                                TextAreaControllerAccess::CompReplaceEnd(*ctrl)
                            );
                            acceptedCompletionNow = true;
                            return true;
                        }
                        case KeyAction::Cancel:
                            ctrl->ClearCompletions();
                            state.seenCompRev = TextAreaControllerAccess::CompRevision(*ctrl);
                            ctx.RequestRepaint(2);
                            return true;
                        default:
                            break;
                    }
                }
                return false;
            });
        }

        // 2D Mouse hit-testing for cursor & selection (f64 + O(visibleCols) on huge lines!)
        if (!consumedByChrome && (mouseJustPressed || (state.draggingText && ctx.IsMouseDown()))) {
            const keel::f64 relY = keel::as<keel::f64>(mousePos.y - L.textViewport.y) + state.scrollY;
            const keel::f64 relX = keel::as<keel::f64>(mousePos.x - L.textViewport.x) + state.scrollX;

            const keel::f64 rawVisF = keel::floor(relY / keel::max(1.0, keel::as<keel::f64>(L.lineHeight)));
            const keel::usize visIdx = (rawVisF <= 0.0)
                ? 0u
                : keel::min(keel::as<keel::usize>(rawVisF), L.totalVisualRows - 1u);
            const VisualLine vl = proj.VisualRowAt(visIdx);
            const keel::usize colInSub = HitTestVisualRowX(source, vl, relX, L.metrics, textStyle, canvas, opts.tabSize, hitScratch);
            const keel::usize hitIdx = vl.startOffset + colInSub;

            auto selectWordAtHit = [&](keel::usize off, keel::usize& outS, keel::usize& outE) {
                if (isDocMode) {
                    docPtr->WordBoundsAt(off, outS, outE);
                } else {
                    TextUtil::SelectWordAt(valStr, off, outS, outE);
                }
            };

            if (mouseJustPressed) {
                const keel::f32 dist = (mousePos - state.lastClickPos).Length();
                if (wasFocused && (now - state.lastClickTime) <= 0.35 && dist <= 6.0f) {
                    state.clickCount += 1;
                } else {
                    state.clickCount = 1;
                }
                state.lastClickTime = now;
                state.lastClickPos = mousePos;

                if (hasCtrlHoverLink) {
                    state.clickCount = 1;
                    state.draggingText = false;
                    state.draggingWord = false;
                    setCursorAndAnchor(hitIdx, hitIdx);
                    res.definitionRequested = true;
                    res.definitionOffset = ctrlHoverGlobalStart;
                    res.definitionLine = ctrlHoverLine1;
                    res.definitionColumn = ctrlHoverCol1;
                    res.definitionSymbol = ctrlHoverSym;
                    ctx.RequestRepaint(2);
                } else if (state.clickCount == 1) {
                    state.draggingWord = false;
                    if (ctx.GetKeyModifiers().shift && wasFocused) {
                        const keel::usize curAnc = isDocMode ? state.anchor : ctx.GetTextEditAnchor(id);
                        setCursorAndAnchor(hitIdx, curAnc);
                    } else {
                        setCursorAndAnchor(hitIdx, hitIdx);
                    }
                } else if (state.clickCount == 2) {
                    keel::usize wStart = 0u, wEnd = 0u;
                    selectWordAtHit(hitIdx, wStart, wEnd);
                    state.draggingWord = true;
                    state.wordDragStart = wStart;
                    state.wordDragEnd = wEnd;
                    setCursorAndAnchor(wEnd, wStart);
                } else {
                    state.draggingWord = false;
                    const TextLineRange lr = source.LineByteRange(vl.logicalLine);
                    setCursorAndAnchor(lr.startByte + lr.contentBytes, lr.startByte);
                }
            } else if (state.draggingText) {
                if (mousePos.y < L.textViewport.y && state.scrollY > 0.0) {
                    state.scrollY = keel::max(0.0, state.scrollY - keel::as<keel::f64>(L.lineHeight) * 0.35);
                } else if (mousePos.y > L.textViewport.Bottom() && state.scrollY < L.maxScrollY) {
                    state.scrollY = keel::min(L.maxScrollY, state.scrollY + keel::as<keel::f64>(L.lineHeight) * 0.35);
                }
                if (!opts.wordWrap) {
                    if (mousePos.x < L.textViewport.x && state.scrollX > 0.0) {
                        state.scrollX = keel::max(0.0, state.scrollX - keel::as<keel::f64>(L.lineHeight) * 0.5);
                    } else if (mousePos.x > L.textViewport.Right() && state.scrollX < L.maxScrollX) {
                        state.scrollX = keel::min(L.maxScrollX, state.scrollX + keel::as<keel::f64>(L.lineHeight) * 0.5);
                    }
                }

                if (state.clickCount >= 3) {
                    const TextLineRange lr = source.LineByteRange(vl.logicalLine);
                    setCursorAndAnchor(lr.startByte + lr.contentBytes, lr.startByte);
                } else if (state.draggingWord) {
                    keel::usize wStart = 0u, wEnd = 0u;
                    selectWordAtHit(hitIdx, wStart, wEnd);
                    if (hitIdx < state.wordDragStart) {
                        setCursorAndAnchor(wStart, state.wordDragEnd);
                    } else {
                        setCursorAndAnchor(wEnd, state.wordDragStart);
                    }
                } else {
                    const keel::usize curAnc = isDocMode ? state.anchor : ctx.GetTextEditAnchor(id);
                    setCursorAndAnchor(hitIdx, curAnc);
                }
            }
        }

        if (isDocMode) {
            bool docChangedThisFrame = modifiedByIdeCommand;
            if (editorDirectFocused) {
                bool lostFocus = false;
                if (mutDoc) {
                    if (HandleTextDocumentInput(ctx, id, *mutDoc, state, optsCopy, proj, lostFocus)) {
                        docChangedThisFrame = true;
                    }
                } else {
                    // Read-only TextDocument: allow navigation, SelectAll, and Copy via a lightweight const handler.
                    // Consume navigation/copy actions without mutating the document.
                    ctx.ProcessPendingKeys([&](Key key, KeyModifiers mods) -> bool {
                        static constexpr KeyAction kReadOnlyActions[] = {
                            KeyAction::SelectAll,
                            KeyAction::Copy,
                            KeyAction::MoveLeft,
                            KeyAction::SelectLeft,
                            KeyAction::MoveRight,
                            KeyAction::SelectRight,
                            KeyAction::MoveDocStart,
                            KeyAction::SelectDocStart,
                            KeyAction::MoveDocEnd,
                            KeyAction::SelectDocEnd,
                            KeyAction::Cancel
                        };
                        const KeyAction action = ctx.ResolveActionIn(key, mods, kReadOnlyActions);
                        switch (action) {
                            case KeyAction::SelectAll:
                                setCursorAndAnchor(docPtr->ByteLength(), 0u);
                                return true;
                            case KeyAction::Copy:
                                if (state.selectionEnd > state.selectionStart) {
                                    keel::String selText;
                                    docPtr->ReadSlice(state.selectionStart, state.selectionEnd - state.selectionStart, selText);
                                    ctx.SetClipboardText(selText.as_ref());
                                }
                                return true;
                            case KeyAction::MoveLeft:
                            case KeyAction::SelectLeft: {
                                const keel::usize next = docPtr->PrevCharOffset(state.cursor);
                                setCursorAndAnchor(next, (action == KeyAction::SelectLeft) ? state.anchor : next);
                                return true;
                            }
                            case KeyAction::MoveRight:
                            case KeyAction::SelectRight: {
                                const keel::usize next = docPtr->NextCharOffset(state.cursor);
                                setCursorAndAnchor(next, (action == KeyAction::SelectRight) ? state.anchor : next);
                                return true;
                            }
                            case KeyAction::MoveDocStart:
                            case KeyAction::SelectDocStart:
                                setCursorAndAnchor(0u, (action == KeyAction::SelectDocStart) ? state.anchor : 0u);
                                return true;
                            case KeyAction::MoveDocEnd:
                            case KeyAction::SelectDocEnd:
                                setCursorAndAnchor(docPtr->ByteLength(), (action == KeyAction::SelectDocEnd) ? state.anchor : docPtr->ByteLength());
                                return true;
                            case KeyAction::Cancel:
                                if (state.cursor != state.anchor) {
                                    setCursorAndAnchor(state.cursor, state.cursor);
                                } else {
                                    lostFocus = true;
                                }
                                return true;
                            default:
                                return false;
                        }
                    });
                }
                if (lostFocus) {
                    ctx.ClearFocus();
                }
            }
            if (docChangedThisFrame) {
                res.changed = true;
                if (ctrl != nullptr && ctrl->HasCompletions() && !acceptedCompletionNow && !res.completionRequested) {
                    ctrl->ClearCompletions();
                    state.seenCompRev = TextAreaControllerAccess::CompRevision(*ctrl);
                }
                source = makeSourceView();
                syncDocumentDeltas();
                resolveDebugAndDiagnosticMarkers(source);
                refreshFoldRegions(true);
                ensureSearchCache();
                L = computeLayout();
            }
            cursor = state.cursor;
            selAnchor = state.anchor;
        } else {
            // Legacy StringSink / StringRef TextBuffer flow
            bool changed = false;
            bool submitted = false;
            if (editorDirectFocused || ctx.HasActiveTextEdit(id)) {
                if (startedFreshFlatTextEdit && consumedByChrome) {
                    const keel::usize preservedCur = keel::min(state.cursor, valStr.size());
                    const keel::usize preservedAnc = keel::min(state.anchor, valStr.size());
                    ctx.SetTextEditCursor(id, preservedCur, preservedAnc);
                }
                displayText = ctx.GetOrStartTextEdit(id, valStr, cursor, selAnchor, changed, submitted, /*multiline=*/true, effectiveReadOnly);
            } else {
                displayText = valStr;
                cursor = keel::min(state.cursor, displayText.size());
                selAnchor = keel::min(state.anchor, displayText.size());
            }
            changed = changed || modifiedByIdeCommand || (state.baselineInitialized && displayText != state.prevDocumentText);

            if (changed && !effectiveReadOnly) {
                if (ctrl != nullptr && ctrl->HasCompletions() && !acceptedCompletionNow && !res.completionRequested) {
                    ctrl->ClearCompletions();
                    state.seenCompRev = TextAreaControllerAccess::CompRevision(*ctrl);
                }
                if (stringValue.valid()) {
                    const keel::StringRef prevCallerVal = ctx.AllocString(stringValue.as_ref());
                    stringValue.assign(displayText);
                    const keel::StringRef stored = stringValue.as_ref();
                    if (stored != displayText) {
                        cursor = keel::min(cursor, stored.size());
                        selAnchor = keel::min(selAnchor, stored.size());
                        ctx.SetTextEditBuffer(id, stored);
                        ctx.SetTextEditCursor(id, cursor, selAnchor);
                        displayText = stored;
                    }
                    res.changed = (displayText != prevCallerVal) || (state.baselineInitialized && displayText != state.prevDocumentText);
                } else {
                    res.changed = true;
                }
                valStr = displayText;
                keel::Array<LogicalLine> oldLogicalLines;
                if (state.baselineInitialized) {
                    SplitLogicalLines(state.prevDocumentText, oldLogicalLines);
                }
                SplitLogicalLines(displayText, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
                const keel::usize oldLineCount = state.baselineInitialized ? oldLogicalLines.size() : state.prevLineCount;
                const keel::usize newLineCount = logicalLines.size();

                if (state.baselineInitialized && newLineCount != oldLineCount) {
                    const keel::isize diff = keel::as<keel::isize>(newLineCount) - keel::as<keel::isize>(oldLineCount);
                    const keel::StringRef oldDoc = state.prevDocumentText.as_ref();
                    keel::usize prefixLen = 0u;
                    const keel::usize maxCommon = keel::min(oldDoc.size(), displayText.size());
                    while (prefixLen < maxCommon && oldDoc[prefixLen] == displayText[prefixLen]) ++prefixLen;
                    keel::usize rawSuffixLen = 0u;
                    while (rawSuffixLen < maxCommon &&
                           oldDoc[oldDoc.size() - 1u - rawSuffixLen] == displayText[displayText.size() - 1u - rawSuffixLen]) {
                        ++rawSuffixLen;
                    }
                    const keel::usize suffixBound = oldDoc.size() - rawSuffixLen;
                    const keel::usize editLo = keel::min(prefixLen, suffixBound);
                    const keel::usize editHi = keel::max(prefixLen, suffixBound);
                    const keel::usize safePreCur = keel::clamp(keel::min(state.prevCursor, oldDoc.size()), editLo, editHi);
                    const TextSourceView oldSrc = TextSourceView::FromFlat(oldDoc, oldLogicalLines, 0u, false);
                    const TextSourceView newSrc = TextSourceView::FromFlat(displayText, logicalLines, state.cachedMaxLineBytes, state.cachedPureAsciiNoTabs);
                    const keel::usize oldEditLine0 = oldSrc.OffsetToLineCol(safePreCur).line;
                    const keel::usize oldEditLine1 = oldEditLine0 + 1u;
                    const keel::usize safePostCur = keel::min(cursor, displayText.size());
                    const keel::usize newEditLine0 = newSrc.OffsetToLineCol(safePostCur).line;
                    const keel::usize newEditLine1 = newEditLine0 + 1u;

                    keel::usize shiftStartLine1 = 1u;
                    if (diff > 0) {
                        const bool hasCodeBefore = HasCodeBeforeOffsetOnLine(oldDoc, oldLogicalLines[oldEditLine0], safePreCur);
                        shiftStartLine1 = hasCodeBefore ? (oldEditLine1 + 1u) : oldEditLine1;
                    } else {
                        shiftStartLine1 = newEditLine1 + 1u;
                    }

                    const keel::isize minTargetLine = (diff < 0) ? keel::as<keel::isize>(newEditLine1) : 1;
                    auto shiftLineNum = [&](keel::usize& lineNum) {
                        if (lineNum == 0u) return;
                        if (lineNum >= shiftStartLine1) {
                            const keel::isize shifted = keel::max<keel::isize>(minTargetLine, keel::as<keel::isize>(lineNum) + diff);
                            lineNum = keel::min<keel::usize>(keel::as<keel::usize>(shifted), newLineCount);
                        } else if (lineNum > newLineCount) {
                            lineNum = newLineCount;
                        }
                    };

                    keel::MutArrayRef<keel::usize> bpMut = activeBreakpoints.as_mut_ref();
                    for (keel::usize& bp : bpMut) shiftLineNum(bp);
                    if (bpMut.size() > 1u) {
                        SortSizeT(bpMut);
                        for (keel::usize bi = bpMut.size() - 1u; bi > 0u; --bi) {
                            if (bpMut[bi] == bpMut[bi - 1u]) activeBreakpoints.erase_at(bi);
                        }
                    }
                    for (keel::usize b = 1u; b < state.baselineToCurrentLine.size(); ++b) {
                        shiftLineNum(state.baselineToCurrentLine[b]);
                    }
                    if (opts.executionLineBinding != nullptr && *opts.executionLineBinding > 0u) {
                        shiftLineNum(*opts.executionLineBinding);
                        optsCopy.executionLine = *opts.executionLineBinding;
                        state.prevExecutionLine = *opts.executionLineBinding;
                    }
                    res.lineDelta = keel::as<keel::i32>(diff);
                    res.editLine = (diff > 0) ? oldEditLine1 : newEditLine1;
                }

                if (state.baselineInitialized) {
                    state.prevDocumentText.assign(displayText);
                }
                state.prevLineCount = newLineCount;
                state.cachedDocHash = keel::hash_args(displayText);
                state.cachedDocSize = displayText.size();
                docCacheKey = keel::hash_args(state.cachedDocHash, displayText.size());
                source = makeSourceView();
                resolveDebugAndDiagnosticMarkers(source);
                refreshFoldRegions(true);
                ensureSearchCache();
                L = computeLayout();
            }

            state.cursor = cursor;
            state.anchor = selAnchor;
            state.selectionStart = keel::min(cursor, selAnchor);
            state.selectionEnd = keel::max(cursor, selAnchor);
        }

        // Unfold if cursor moved into a folded block (never undo a fold explicitly toggled on this frame)
        if (!toggledFoldThisFrame) {
            const keel::usize curLogical = source.OffsetToLineCol(cursor).line;
            if (proj.IsLineHidden(curLogical)) {
                if (ensureLineUnfolded(curLogical)) {
                    L = computeLayout();
                }
            }
        }

        // Auto-scroll to keep active cursor visible (f64 precision, O(log P))
        const keel::usize curTotalBytes = source.ByteLength();
        if (cursor != state.prevCursor || curTotalBytes != state.prevTextSize) {
            const keel::usize curVisRow = proj.OffsetToVisualRow(cursor);
            const VisualLine cvl = proj.VisualRowAt(curVisRow);
            const keel::f64 curTop = keel::as<keel::f64>(curVisRow) * keel::as<keel::f64>(L.lineHeight);
            const keel::f64 curBot = curTop + keel::as<keel::f64>(L.lineHeight);
            const keel::f64 vpH = keel::as<keel::f64>(L.textViewport.h);

            if (curTop < state.scrollY) {
                state.scrollY = curTop;
            } else if (curBot > state.scrollY + vpH && vpH > 0.0) {
                state.scrollY = curBot - vpH;
            }

            if (!opts.wordWrap && L.textViewport.w > 0.0f) {
                const keel::usize colOffset = (cursor >= cvl.startOffset) ? keel::min(cursor - cvl.startOffset, cvl.length) : 0u;
                const keel::f64 curX = MeasureColumnXInVisualRow(source, cvl, colOffset, L.metrics, textStyle, canvas, opts.tabSize, hitScratch);
                const keel::f64 margin = 16.0;
                const keel::f64 vpW = keel::as<keel::f64>(L.textViewport.w);
                if (curX < state.scrollX + margin) {
                    state.scrollX = keel::max(0.0, curX - margin);
                } else if (curX > state.scrollX + vpW - margin) {
                    state.scrollX = keel::min(L.maxScrollX, curX - vpW + margin);
                }
            }

            state.scrollY = keel::clamp(state.scrollY, 0.0, L.maxScrollY);
            state.scrollX = keel::clamp(state.scrollX, 0.0, L.maxScrollX);
            state.prevCursor = cursor;
            state.prevTextSize = curTotalBytes;
        }

        if (editorDirectFocused && !effectiveReadOnly && L.totalVisualRows > 0u && L.textViewport.w > 0.0f) {
            const keel::usize curVisRow = proj.OffsetToVisualRow(cursor);
            const VisualLine cvl = proj.VisualRowAt(curVisRow);
            const keel::usize colOffset = (cursor >= cvl.startOffset) ? keel::min(cursor - cvl.startOffset, cvl.length) : 0u;
            const keel::f64 curX = MeasureColumnXInVisualRow(source, cvl, colOffset, L.metrics, textStyle, canvas, opts.tabSize, hitScratch);
            const keel::f32 caretX = L.textViewport.x + keel::as<keel::f32>(curX - state.scrollX);
            const keel::f32 caretY = L.textViewport.y + keel::as<keel::f32>(keel::as<keel::f64>(curVisRow) * keel::as<keel::f64>(L.lineHeight) - state.scrollY);
            ctx.SetImeTargetRect(Rect(caretX, caretY, 2.0f, L.lineHeight));
        }
    }

    // Built-in Localized Right-Click Context Menu + Custom Extension Hook
    // (evaluated BEFORE collapsing selection so active selection survives while the menu is open!)
    bool ctxMenuOpen = false;
    if (!effectiveDisabled && (opts.enableContextMenu || opts.contextMenu)) {
        if (auto menu = guikit::ContextMenuOnRightClick(ctx, res, {.size = UiSize::Sm})) {
            ctxMenuOpen = true;
            const UiStrings& uiStr = ctx.GetStrings();
            const bool hasSel = (state.selectionEnd > state.selectionStart) && (state.selectionEnd <= source.ByteLength());
            bool menuLayoutDirty = false;
            bool menuDocMutated = false;

            auto copyActiveSelection = [&]() {
                if (!hasSel) return;
                keel::String selScratch;
                const keel::StringRef slice = source.ReadSliceRef(
                    state.selectionStart,
                    state.selectionEnd - state.selectionStart,
                    selScratch
                );
                ctx.SetClipboardText(slice);
            };

            auto replaceActiveRangeFromMenu = [&](keel::usize repS, keel::usize repE, keel::StringRef ins) {
                if (effectiveReadOnly) return;
                repS = keel::min(repS, source.ByteLength());
                repE = keel::clamp(repE, repS, source.ByteLength());
                const keel::usize newCur = repS + ins.size();
                if (mutDoc) {
                    mutDoc->ReplaceRange(repS, repE - repS, ins, state.cursor, state.anchor, newCur, newCur, true, false);
                    source = makeSourceView();
                    syncDocumentDeltas();
                    setCursorAndAnchor(newCur, newCur);
                    menuDocMutated = true;
                } else if (!isDocMode) {
                    keel::String newDoc;
                    newDoc.reserve(displayText.size() - (repE - repS) + ins.size());
                    newDoc.append(displayText.substr(0u, repS));
                    newDoc.append(ins);
                    newDoc.append(displayText.substr(repE));
                    ctx.EnsureTextEdit(id, displayText, true, effectiveReadOnly);
                    ctx.ApplyTextEditChange(id, newDoc, newCur, newCur);
                    displayText = ctx.EnsureTextEdit(id, newDoc, true, effectiveReadOnly);
                    if (stringValue.valid()) {
                        stringValue.assign(displayText);
                        displayText = stringValue.as_ref();
                    }
                    valStr = displayText;
                    SplitLogicalLines(displayText, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
                    state.cachedDocHash = keel::hash_args(displayText);
                    state.cachedDocSize = displayText.size();
                    docCacheKey = keel::hash_args(state.cachedDocHash, displayText.size());
                    source = makeSourceView();
                    setCursorAndAnchor(newCur, newCur);
                    menuDocMutated = true;
                }
            };

            if (opts.enableContextMenu) {
                if (opts.enableGoToDefinition) {
                    keel::String menuDefScratch;
                    keel::usize menuDefOff = 0u, menuDefLine1 = 0u, menuDefCol1 = 0u;
                    keel::usize queryOff = keel::min(state.cursor, source.ByteLength());
                    if (hasSel && (state.selectionEnd - state.selectionStart) <= 128u) {
                        queryOff = state.selectionStart;
                    }
                    const keel::StringRef menuDefSym = ResolveNavigableSymbolAt(
                        source, queryOff, /*allowCaretRightBoundary=*/true,
                        optsCopy, docCacheKey, &state, menuDefScratch,
                        menuDefOff, menuDefLine1, menuDefCol1
                    );
                    if (menu.Item(ctx.TrOr("guikit.editor.go_to_definition", "Go to Definition"), {
                        .action = KeyAction::GoToDefinition,
                        .disabled = menuDefSym.empty()
                    })) {
                        res.definitionRequested = true;
                        res.definitionOffset = menuDefOff;
                        res.definitionLine = menuDefLine1;
                        res.definitionColumn = menuDefCol1;
                        res.definitionSymbol = ctx.AllocString(menuDefSym);
                        ctx.RequestFocus(id, FocusReason::Pointer);
                        ctx.RequestRepaint(2);
                    }
                    menu.Separator();
                }

                if (!effectiveReadOnly) {
                    const bool canUndo = isDocMode ? (mutDoc && mutDoc->CanUndo()) : ctx.CanUndoTextEdit(id);
                    const bool canRedo = isDocMode ? (mutDoc && mutDoc->CanRedo()) : ctx.CanRedoTextEdit(id);
                    if (menu.Item(uiStr.undo, {.action = KeyAction::Undo, .disabled = !canUndo})) {
                        if (mutDoc) {
                            const TextUndoResult ur = mutDoc->Undo();
                            if (ur.changed) {
                                source = makeSourceView();
                                syncDocumentDeltas();
                                setCursorAndAnchor(ur.cursor, ur.selectionAnchor);
                                menuDocMutated = true;
                            }
                        } else {
                            ctx.EnsureTextEdit(id, displayText, true, false);
                            if (ctx.UndoTextEdit(id)) {
                                bool dChg = false;
                                bool dSub = false;
                                displayText = ctx.GetOrStartTextEdit(id, displayText, cursor, selAnchor, dChg, dSub, true, false);
                                if (stringValue.valid()) {
                                    stringValue.assign(displayText);
                                    displayText = stringValue.as_ref();
                                }
                                valStr = displayText;
                                SplitLogicalLines(displayText, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
                                state.cachedDocHash = keel::hash_args(displayText);
                                state.cachedDocSize = displayText.size();
                                docCacheKey = keel::hash_args(state.cachedDocHash, displayText.size());
                                source = makeSourceView();
                                setCursorAndAnchor(cursor, selAnchor);
                                menuDocMutated = true;
                            }
                        }
                    }
                    if (menu.Item(uiStr.redo, {.action = KeyAction::Redo, .disabled = !canRedo})) {
                        if (mutDoc) {
                            const TextUndoResult rr = mutDoc->Redo();
                            if (rr.changed) {
                                source = makeSourceView();
                                syncDocumentDeltas();
                                setCursorAndAnchor(rr.cursor, rr.selectionAnchor);
                                menuDocMutated = true;
                            }
                        } else {
                            ctx.EnsureTextEdit(id, displayText, true, false);
                            if (ctx.RedoTextEdit(id)) {
                                bool dChg = false;
                                bool dSub = false;
                                displayText = ctx.GetOrStartTextEdit(id, displayText, cursor, selAnchor, dChg, dSub, true, false);
                                if (stringValue.valid()) {
                                    stringValue.assign(displayText);
                                    displayText = stringValue.as_ref();
                                }
                                valStr = displayText;
                                SplitLogicalLines(displayText, logicalLines, &state.cachedMaxLineBytes, &state.cachedPureAsciiNoTabs);
                                state.cachedDocHash = keel::hash_args(displayText);
                                state.cachedDocSize = displayText.size();
                                docCacheKey = keel::hash_args(state.cachedDocHash, displayText.size());
                                source = makeSourceView();
                                setCursorAndAnchor(cursor, selAnchor);
                                menuDocMutated = true;
                            }
                        }
                    }
                    menu.Separator();
                    if (menu.Item(uiStr.cut, {.action = KeyAction::Cut, .disabled = !hasSel})) {
                        copyActiveSelection();
                        replaceActiveRangeFromMenu(state.selectionStart, state.selectionEnd, {});
                    }
                }

                if (menu.Item(uiStr.copy, {.action = KeyAction::Copy, .icon = Icon::Copy(), .disabled = !hasSel})) {
                    copyActiveSelection();
                }

                if (!effectiveReadOnly) {
                    if (menu.Item(uiStr.paste, {.action = KeyAction::Paste})) {
                        const keel::String clip = ctx.GetClipboardText();
                        keel::String normClip;
                        normClip.reserve(clip.size());
                        for (keel::usize i = 0u; i < clip.size(); ++i) {
                            if (clip[i] == '\r') {
                                if (i + 1u < clip.size() && clip[i + 1u] == '\n') continue;
                                normClip.push_back('\n');
                            } else {
                                normClip.push_back(clip[i]);
                            }
                        }
                        const keel::usize repS = hasSel ? state.selectionStart : keel::min(state.cursor, source.ByteLength());
                        const keel::usize repE = hasSel ? state.selectionEnd : repS;
                        replaceActiveRangeFromMenu(repS, repE, normClip.as_ref());
                    }
                }

                if (menu.Item(uiStr.selectAll, {.action = KeyAction::SelectAll, .disabled = source.Empty()})) {
                    if (!isDocMode) {
                        ctx.EnsureTextEdit(id, displayText, true, effectiveReadOnly);
                    }
                    setCursorAndAnchor(source.ByteLength(), 0u);
                    ctx.RequestFocus(id, FocusReason::Pointer);
                    ctx.RequestRepaint(2);
                }

                const bool canToggleComment = !effectiveReadOnly && opts.syntax.has_value() && opts.syntax->enabled && !lineCmtPrefix.empty();
                keel::Optional<keel::usize> foldHeaderForLine{};
                bool curLineFolded = false;
                if (opts.codeFolding && !foldRegions.empty()) {
                    const keel::usize curL0 = source.OffsetToLineCol(keel::min(state.cursor, source.ByteLength())).line;
                    if (FindFoldRegionStartingAt(foldRegions, curL0) != nullptr) {
                        foldHeaderForLine = curL0;
                    } else {
                        for (const FoldRegion& fr : foldRegions) {
                            if (curL0 >= fr.startLine && curL0 <= fr.endLine) {
                                if (!foldHeaderForLine.has_value() || fr.startLine > *foldHeaderForLine) {
                                    foldHeaderForLine = fr.startLine;
                                }
                            }
                        }
                    }
                    if (foldHeaderForLine.has_value()) {
                        curLineFolded = IsLineFoldedStart(state.foldedLines, *foldHeaderForLine);
                    }
                }

                if (canToggleComment || foldHeaderForLine.has_value()) {
                    menu.Separator();
                    if (canToggleComment) {
                        if (menu.Item(ctx.TrOr("guikit.editor.toggle_comment", "Toggle Comment"), {.action = KeyAction::ToggleComment})) {
                            toggleCommentSelection();
                            if (!isDocMode && stringValue.valid()) {
                                stringValue.assign(valStr);
                                valStr = stringValue.as_ref();
                            }
                            displayText = valStr;
                            menuDocMutated = true;
                        }
                    }
                    if (foldHeaderForLine.has_value()) {
                        const keel::StringRef foldLabel = curLineFolded
                            ? ctx.TrOr("guikit.editor.unfold_block", "Unfold Block")
                            : ctx.TrOr("guikit.editor.fold_block", "Fold Block");
                        if (menu.Item(foldLabel)) {
                            toggleFoldAtStartLine(*foldHeaderForLine);
                            menuLayoutDirty = true;
                            ctx.RequestRepaint(2);
                        }
                    }
                }

                if (opts.enableSearch) {
                    menu.Separator();
                    if (menu.Item(uiStr.findPlaceholder, {.action = KeyAction::Find, .icon = Icon::Search()})) {
                        state.searchOpen = true;
                        state.gotoOpen = false;
                        state.pendingOverlayFocus = detail::TextAreaOverlayTarget::Find;
                        state.lastOverlayInput = detail::TextAreaOverlayTarget::Find;
                        state.syncFindEditBuffer = true;
                        menuLayoutDirty = true;
                        ctx.RequestFocus(id, FocusReason::Pointer);
                        ctx.RequestRepaint(2);
                    }
                    if (!effectiveReadOnly) {
                        if (menu.Item(uiStr.replacePlaceholder, {.action = KeyAction::Replace, .icon = Icon::Replace()})) {
                            state.searchOpen = true;
                            state.replaceOpen = true;
                            state.gotoOpen = false;
                            state.pendingOverlayFocus = state.searchQuery.empty()
                                ? detail::TextAreaOverlayTarget::Find
                                : detail::TextAreaOverlayTarget::Replace;
                            state.lastOverlayInput = state.pendingOverlayFocus;
                            state.syncReplaceEditBuffer = true;
                            menuLayoutDirty = true;
                            ctx.RequestFocus(id, FocusReason::Pointer);
                            ctx.RequestRepaint(2);
                        }
                    }
                    if (menu.Item(ctx.TrOr("guikit.editor.go_to_line", "Go to Line..."), {.action = KeyAction::GoToLine})) {
                        state.gotoOpen = true;
                        state.searchOpen = false;
                        state.pendingOverlayFocus = detail::TextAreaOverlayTarget::GoTo;
                        state.lastOverlayInput = detail::TextAreaOverlayTarget::GoTo;
                        state.gotoQuery.clear();
                        state.syncGoToEditBuffer = true;
                        menuLayoutDirty = true;
                        ctx.RequestFocus(id, FocusReason::Pointer);
                        ctx.RequestRepaint(2);
                    }
                }

                if (opts.allowZoom) {
                    menu.Separator();
                    if (menu.Item(ctx.TrOr("guikit.console.zoom_in", "Zoom In"), {.action = KeyAction::ZoomIn, .disabled = state.zoom >= 2.995f})) {
                        applyZoomAnchor(state.zoom + 0.10f);
                        menuLayoutDirty = true;
                        ctx.RequestRepaint(2);
                    }
                    if (menu.Item(ctx.TrOr("guikit.console.zoom_out", "Zoom Out"), {.action = KeyAction::ZoomOut, .disabled = state.zoom <= 0.505f})) {
                        applyZoomAnchor(state.zoom - 0.10f);
                        menuLayoutDirty = true;
                        ctx.RequestRepaint(2);
                    }
                    if (menu.Item(uiStr.reset, {.action = KeyAction::ZoomReset, .disabled = keel::abs(state.zoom - 1.0f) <= 0.005f})) {
                        applyZoomAnchor(1.0f);
                        menuLayoutDirty = true;
                        ctx.RequestRepaint(2);
                    }
                }
            }

            if (opts.contextMenu) {
                if (opts.enableContextMenu) {
                    menu.Separator();
                }
                opts.contextMenu(menu);
            }

            if (menuDocMutated) {
                res.changed = true;
                if (!isDocMode && state.baselineInitialized) {
                    state.prevDocumentText.assign(displayText);
                    state.prevLineCount = logicalLines.size();
                }
                resolveDebugAndDiagnosticMarkers(source);
                refreshFoldRegions(true);
                ensureSearchCache();
                menuLayoutDirty = true;
                ctx.RequestFocus(id, FocusReason::Pointer);
                ctx.ResetCursorBlink();
                ctx.RequestRepaint(2);
            }
            if (menuLayoutDirty) {
                L = computeLayout();
                state.scrollY = keel::clamp(state.scrollY, 0.0, L.maxScrollY);
                state.scrollX = keel::clamp(state.scrollX, 0.0, L.maxScrollX);
            }
            cursor = state.cursor;
            selAnchor = state.anchor;
            editorDirectFocused = ctx.IsFocused(id);
            isFocused = ctx.IsFocusWithin(id);
            res.focused = isFocused;
        }
    }

    if (!activeInputSession && !ctxMenuOpen && !isFocused) {
        state.anchor = state.cursor;
        state.selectionStart = state.cursor;
        state.selectionEnd = state.cursor;
    }

    // Tooltips for Debug Toolbar buttons
    if (hoveredDebugBtn >= 0 && hoveredDebugBtn < 6) {
        keel::StringRef tip{};
        switch (hoveredDebugBtn) {
            case 0: tip = ctx.FormatTooltip("Continue", KeyAction::DebugContinue); break;
            case 1: tip = ctx.FormatTooltip("Step Over", KeyAction::DebugStepOver); break;
            case 2: tip = ctx.FormatTooltip("Step Into", KeyAction::DebugStepInto); break;
            case 3: tip = ctx.FormatTooltip("Step Out", KeyAction::DebugStepOut); break;
            case 4: tip = "Restart Debugger"; break;
            case 5: tip = ctx.FormatTooltip("Stop Debugging", KeyAction::DebugStop); break;
            default: break;
        }
        ctx.SetTooltip(tip, L.debugToolbar.btnRects[keel::as<keel::usize>(hoveredDebugBtn)]);
    } else if (hoveredDebugBtn == 98 && !state.draggingDebugToolbar) {
        ctx.SetTooltip("Drag to move Debug Toolbar (Double-click to reset)", L.debugToolbar.gripRect);
    }

    // Detect hovered word & diagnostic tooltip in textViewport (bounded O(visibleCols)!)
    keel::String hoveredWordScratch;
    keel::StringRef hoveredWord{};
    keel::usize hoveredWordLine = 0u;
    keel::usize hoveredWordCol = 0u;
    if (editorHovered && L.textViewport.Contains(mousePos) && hoveredDebugBtn < 0) {
        const keel::f64 relY = keel::as<keel::f64>(mousePos.y - L.textViewport.y) + state.scrollY;
        const keel::f64 relX = keel::as<keel::f64>(mousePos.x - L.textViewport.x) + state.scrollX;
        const keel::f64 rawIdxF = keel::floor(relY / keel::max(1.0, keel::as<keel::f64>(L.lineHeight)));
        if (rawIdxF >= 0.0 && rawIdxF < keel::as<keel::f64>(L.totalVisualRows)) {
            const VisualLine vl = proj.VisualRowAt(keel::as<keel::usize>(rawIdxF));
            const keel::usize colInSub = HitTestVisualRowX(source, vl, relX, L.metrics, textStyle, canvas, opts.tabSize, hitScratch);
            const keel::usize hitOffset = vl.startOffset + colInSub;
            keel::usize wordStartOff = 0u;
            hoveredWord = ExtractWordAtOffset(source, hitOffset, hoveredWordScratch, &wordStartOff);
            if (!hoveredWord.empty()) {
                const TextLineRange lr = source.LineByteRange(vl.logicalLine);
                hoveredWordLine = vl.logicalLine;
                hoveredWordCol = (wordStartOff >= lr.startByte) ? (wordStartOff - lr.startByte) : 0u;
            }

            if (!optsCopy.diagnostics.empty()) {
                const TextLineRange lr = source.LineByteRange(vl.logicalLine);
                const SyntaxConfig effSyntax = optsCopy.syntax.value_or(SyntaxConfig::Plain());
                const bool lineInBlk = effSyntax.enabled
                    ? ResolveBlockCommentStateAtLine(source, effSyntax, vl.logicalLine, docCacheKey, &state)
                    : false;
                const keel::StringRef fullLine = source.ReadSliceRef(
                    lr.startByte,
                    keel::min<keel::usize>(lr.contentBytes, kMaxSyntaxLineBytes),
                    hitScratch
                );
                const keel::usize col0 = vl.startCol + colInSub;
                keel::SmallArray<const CodeDiagnostic*, 8> matchedDiags;
                for (const CodeDiagnostic& diag : optsCopy.diagnostics) {
                    if (diag.message.empty()) {
                        continue;
                    }
                    keel::usize dStart = 0u;
                    keel::usize dEnd = 0u;
                    if (ResolveDiagnosticLineColumns(diag, vl.logicalLine + 1u, fullLine, effSyntax, lineInBlk, dStart, dEnd)) {
                        if (col0 >= dStart && col0 <= dEnd) {
                            matchedDiags.push_back(&diag);
                        }
                    }
                }
                if (!matchedDiags.empty()) {
                    // Stable insertion sort by descending severity rank (Error > Warning > Info > Hint)
                    for (keel::usize i = 1u; i < matchedDiags.size(); ++i) {
                        const CodeDiagnostic* curDiag = matchedDiags[i];
                        const keel::u8 curRank = DiagnosticSeverityRank(curDiag->severity);
                        keel::usize j = i;
                        while (j > 0u && DiagnosticSeverityRank(matchedDiags[j - 1u]->severity) < curRank) {
                            matchedDiags[j] = matchedDiags[j - 1u];
                            --j;
                        }
                        matchedDiags[j] = curDiag;
                    }
                    keel::String combinedTip;
                    for (keel::usize i = 0u; i < matchedDiags.size(); ++i) {
                        if (i > 0u) {
                            combinedTip.push_back('\n');
                        }
                        const CodeDiagnostic& md = *matchedDiags[i];
                        if (!md.code.empty()) {
                            combinedTip.push_back('[');
                            combinedTip.append(md.code);
                            combinedTip.append("] ");
                        }
                        combinedTip.append(md.message);
                    }
                    UiText tipText(ctx.String(combinedTip.as_ref()));
                    tipText.wrap = TextWrap::Word();
                    ctx.SetTooltip(tipText, Rect(mousePos.x - 4.0f, mousePos.y - 4.0f, 8.0f, 8.0f));
                }
            }
        }
    }

    // Populate TextAreaResponse telemetry in O(log P)
    const keel::usize safeCur = keel::min(cursor, source.ByteLength());
    const TextLineCol curLc = source.OffsetToLineCol(safeCur);
    res.cursorLine = curLc.line + 1u;
    res.cursorColumn = curLc.colBytes + 1u;
    res.totalLines = source.LineCount();
    res.cursorOffset = safeCur;
    res.selectionStart = keel::min(state.selectionStart, source.ByteLength());
    res.selectionEnd = keel::min(state.selectionEnd, source.ByteLength());
    res.searchMatchCount = state.searchMatchCount;
    res.activeSearchMatch = (state.searchMatchCount > 0u) ? (state.activeMatchIdx + 1u) : 0u;
    res.searchOpen = state.searchOpen;
    res.scrollX = state.scrollX;
    res.scrollY = state.scrollY;
    res.maxScrollY = L.maxScrollY;
    res.zoom = state.zoom;
    if (acceptedCompletionNow || modifiedByIdeCommand) {
        res.changed = true;
    }
    if (ctrl != nullptr) {
        TextAreaControllerAccess::SaveSnapshot(*ctrl, state, res.cursorLine, res.cursorColumn, L.maxScrollY);
    }
    const keel::StringRef arenaHoveredWord = ctx.AllocString(hoveredWord);
    res.hoveredWord = arenaHoveredWord;

    const bool cursorVisible = editorDirectFocused && ctx.IsCursorVisible(opts.cursorMode);
    const keel::f32 cursorWidth = ctx.GetCursorConfig().width;

    const keel::ArrayRef<keel::usize> bpView = activeBreakpoints.as_ref();
    keel::MutArrayRef<keel::usize> arenaBps{};
    if (!bpView.empty()) {
        arenaBps = ctx.GetArena().create_slice<keel::usize>(bpView.size());
        for (keel::usize i = 0u; i < bpView.size(); ++i) arenaBps[i] = bpView[i];
    }
    keel::MutArrayRef<keel::usize> arenaFolded{};
    if (!state.foldedLines.empty()) {
        arenaFolded = ctx.GetArena().create_slice<keel::usize>(state.foldedLines.size());
        for (keel::usize i = 0u; i < state.foldedLines.size(); ++i) arenaFolded[i] = state.foldedLines[i];
    }

    // Pre-resolve exact first visible logical line for windowed folding & checkpointed block comments!
    keel::usize firstVisLogical = 0u;
    if (L.totalVisualRows > 0u) {
        const keel::f64 lineHD = keel::max(1.0, keel::as<keel::f64>(L.lineHeight));
        const keel::usize firstVisRow = keel::min(
            L.totalVisualRows - 1u,
            keel::as<keel::usize>(keel::max(0.0, keel::floor(state.scrollY / lineHD)))
        );
        firstVisLogical = proj.VisualRowAt(firstVisRow).logicalLine;
    }
    if (opts.codeFolding && source.LineCount() > kWindowedFoldThresholdLines) {
        refreshFoldRegions(false, firstVisLogical);
    }
    bool resolvedInBlockComment = false;
    bool hasResolvedBlockComment = false;
    keel::usize resolvedBlockCommentLine = 0u;
    if (!effectiveDisabled && optsCopy.syntaxHighlighter == nullptr &&
        optsCopy.syntax.has_value() && optsCopy.syntax->enabled &&
        !optsCopy.syntax->blockCommentStart.empty() && !optsCopy.syntax->blockCommentEnd.empty() &&
        L.totalVisualRows > 0u) {
        resolvedBlockCommentLine = firstVisLogical;
        resolvedInBlockComment = ResolveBlockCommentStateAtLine(
            source, *optsCopy.syntax, resolvedBlockCommentLine, docCacheKey, &state);
        hasResolvedBlockComment = true;
    }

    auto* data = ctx.AllocPayload<TextAreaData>();
    if (data) {
        data->opts = optsCopy;
        data->mutDocument = mutDoc;
        data->document = docPtr; // ZERO-COPY when backed by TextDocument!
        data->state = &state;
        data->ctx = &ctx;
        data->id = id;
        data->effectiveDisabled = effectiveDisabled;
        data->hadLayoutBounds = hadLayoutBounds;
        data->text = isDocMode ? keel::StringRef{} : ctx.AllocString(displayText);
        data->cursor = safeCur;
        data->selectionStart = res.selectionStart;
        data->selectionEnd = res.selectionEnd;
        data->cursorVisible = cursorVisible;
        data->cursorWidth = cursorWidth;
        data->scrollX = state.scrollX;
        data->scrollY = state.scrollY;
        data->zoom = state.zoom;
        data->copyHovered = copyHovered;
        data->copyFeedbackActive = copyFeedbackActive;
        data->zoomBadgeHovered = zoomHovered;
        data->vThumbHovered = vThumbHovered;
        data->vThumbDragging = state.draggingVThumb;
        data->hThumbHovered = hThumbHovered;
        data->hThumbDragging = state.draggingHThumb;
        data->minimapHovered = minimapHovered;
        data->minimapSliderHovered = minimapSliderHovered;
        data->minimapDragging = state.draggingMinimap;
        data->debugToolbarDragging = state.draggingDebugToolbar;
        data->debugToolbarRatio = state.debugToolbarRatio;
        data->searchOpen = state.searchOpen;
        data->replaceOpen = state.replaceOpen;
        data->gotoOpen = state.gotoOpen;
        data->searchQuery = ctx.AllocString(state.searchQuery);
        data->replaceQuery = ctx.AllocString(state.replaceQuery);
        data->gotoQuery = ctx.AllocString(state.gotoQuery);
        data->matchCase = state.matchCase;
        data->wholeWord = state.wholeWord;
        data->activeMatchIdx = state.activeMatchIdx;
        data->searchMatchCount = state.searchMatchCount;
        data->strings = ctx.GetStrings();
        data->searchMatchesCapped = state.searchMatchesCapped;
        data->foldedLines = arenaFolded;
        data->breakpoints = arenaBps;
        data->precomputedLogicalLines = isDocMode ? keel::ArrayRef<LogicalLine>{} : keel::ArrayRef<LogicalLine>(logicalLines);
        data->precomputedFoldRegions = foldRegions;
        data->precomputedVisualLines = (proj.mode == TextViewProjection::Mode::ExactWrap) ? proj.exactVisualLines : keel::ArrayRef<VisualLine>{};
        data->precomputedSearchMatches = state.cachedSearchMatches;
        data->searchRulerBuckets = state.cachedSearchRulerBuckets.as_ref();
        data->precomputedWrapSmallLinePrefix = (proj.mode == TextViewProjection::Mode::AnalyticSmallWrap) ? proj.smallLinePrefix : keel::ArrayRef<keel::usize>{};
        data->precomputedWrapChunkPrefix = (proj.mode == TextViewProjection::Mode::AnalyticChunkWrap) ? proj.chunkPrefix : keel::ArrayRef<keel::usize>{};
        data->precomputedWrapCols = proj.wrapCols;
        data->precomputedTotalVisualRows = proj.totalVisualRows;
        data->cachedMaxLineBytes = source.MaxLineByteLength();
        data->cachedPureAsciiNoTabs = source.IsPureAsciiNoTabs();
        data->precomputedMaxLineW = L.maxLineW;
        data->hasPrecomputedMaxLineW = !optsCopy.wordWrap;
        data->initialInBlockComment = resolvedInBlockComment;
        data->hasInitialBlockComment = hasResolvedBlockComment;
        data->initialBlockCommentLine = resolvedBlockCommentLine;
        data->hoveredGutterLine = hoveredGutterLine;
        data->hoveredFoldLine = hoveredFoldLine;
        data->hoveredDebugBtn = hoveredDebugBtn;
        data->hoveredWord = arenaHoveredWord;
        data->hoveredWordLine = hoveredWordLine;
        data->hoveredWordCol = hoveredWordCol;
        data->hasCtrlHoverLink = hasCtrlHoverLink;
        data->ctrlHoverLine = ctrlHoverLine0;
        data->ctrlHoverStartCol = ctrlHoverCol0;
        data->ctrlHoverLen = hasCtrlHoverLink ? ctrlHoverSym.size() : 0u;
        data->resizeCornerHovered = resizeCornerHovered;
        data->resizeCornerDragging = state.draggingResizeCorner;
        data->userResizedHeight = state.userResizedHeight;
    }
    node->SetPayload(data);

    if (data) {
        node->visualHash = ComputeTextAreaVisualHash(
            *data, docCacheKey, activeSize, theme, res.hovered, res.pressed, isFocused, effectiveDisabled
        );
    }

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* c, const UiTheme& t) -> Vec2 {
        const auto* d = n->As<TextAreaData>();
        if (!d) return {0.0f, 0.0f};
        TextAreaOptions mOpts = d->opts;
        if (n->widthMode == SizeMode::Stretch && !mOpts.width.IsFixed()) {
            mOpts.width = SizeMode::Stretch;
        }
        mOpts.zoom = d->zoom;
        if (d->document != nullptr) {
            return detail::TextArea::Measure(*d->document, mOpts, n->uiSize, c, t, availableWidth);
        }
        if (!d->precomputedLogicalLines.empty()) {
            const detail::ta_impl::TextSourceView src = detail::ta_impl::TextSourceView::FromFlat(
                d->text, d->precomputedLogicalLines, d->cachedMaxLineBytes, d->cachedPureAsciiNoTabs
            );
            const keel::usize visualLineCount = detail::ta_impl::ResolveAutoHeightVisualLineCount(
                src, mOpts, n->uiSize, c, t, d->zoom, availableWidth
            );
            return MeasureEditorBoxFromStats(
                visualLineCount, d->cachedMaxLineBytes, mOpts, n->uiSize, c, t, d->zoom, availableWidth);
        }
        return detail::TextArea::Measure(d->text, mOpts, n->uiSize, c, t, availableWidth);
    };

    node->renderFn = [](const Node* n, ICanvas& c, const UiTheme& t) {
        const auto* d = n->As<TextAreaData>();
        if (d) {
            detail::ta_impl::RenderTextArea(
                c,
                n->computedRect,
                d->text,
                d->opts,
                n->uiSize,
                n->hovered,
                n->focused,
                d->cursor,
                n->disabled,
                d->cursorVisible,
                keel::as<keel::f32>(d->scrollY),
                t,
                d
            );
        }
    };

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->pressed = res.pressed;
    node->focused = isFocused;

    ControlSpec ctrlSpec = Control::FromOptions(optsCopy, SizeMode::Stretch, SizeMode::Fit);
    if (optsCopy.autoHeight && !optsCopy.height.IsFixed()) {
        ctrlSpec.height = AxisSize(SizeMode::Fit);
    }
    Control::SetupNode(ctx, node, ctrlSpec);
    if ((!node->parent || node->parent->type != NodeType::Element) &&
        ctrlSpec.height.ResolveMode(SizeMode::Fit) == SizeMode::Fit &&
        node->heightMode == SizeMode::Stretch) {
        node->heightMode = SizeMode::Fit;
    }

    // Reconcile post-`CodeEditor(...)` immediate-mode mutations (`doc.SetText` / `doc.Clear` / `doc.Undo`,
    // `ctrl.NavigateTo` / `ctrl.RevealLine` / `ctrl.SetScroll` / `ctrl.RequestFocus` / `ctrl.SetCompletions`),
    // first-frame solved layout bounds, and Caret Autocomplete Popup placement with zero frame lag!
    ctx.OnAfterLayout([node, data, &ctx, id, activeSize]() {
        if (!node || !data || !data->state) return;
        TextAreaState& s = *data->state;
        const TextDocument* doc = data->document;
        TextDocument* mDoc = data->mutDocument;
        TextAreaController* cPtr = data->opts.controller ? &*data->opts.controller : nullptr;
        const bool isDoc = (doc != nullptr);

        const bool docChanged = isDoc && (doc->Revision() != s.lastDocRevision);
        const bool focusPending = (cPtr != nullptr) && (TextAreaControllerAccess::FocusEpoch(*cPtr) != s.seenFocusEpoch);
        const bool zoomPending  = (cPtr != nullptr) && (TextAreaControllerAccess::ZoomEpoch(*cPtr) != s.seenZoomEpoch);
        const bool foldPending  = (cPtr != nullptr) && (TextAreaControllerAccess::FoldEpoch(*cPtr) != s.seenFoldEpoch);
        const bool ovPending    = (cPtr != nullptr) && (TextAreaControllerAccess::OverlayEpoch(*cPtr) != s.seenOverlayEpoch);
        const bool navPending   = (cPtr != nullptr) && (TextAreaControllerAccess::NavEpoch(*cPtr) != s.seenNavEpoch);
        const bool revPending   = (cPtr != nullptr) && (TextAreaControllerAccess::RevealEpoch(*cPtr) != s.seenRevealEpoch);
        const bool scrPending   = (cPtr != nullptr) && (TextAreaControllerAccess::ScrollEpoch(*cPtr) != s.seenScrollEpoch);
        const bool compPending  = (cPtr != nullptr) && (TextAreaControllerAccess::CompRevision(*cPtr) != s.seenCompRev);
        const bool wantCompPopup = !data->effectiveDisabled && !data->opts.readOnly && data->opts.enableCompletions &&
                                   (cPtr != nullptr) && (cPtr->Completions().size() > 1u);
        const bool needCloseComp = !wantCompPopup && s.wasCompPopupOpen;
        const bool firstBoundsSolved = !data->hadLayoutBounds && (node->computedRect.w > 1.0f && node->computedRect.h > 1.0f);

        if (!docChanged && !focusPending && !zoomPending && !foldPending && !ovPending &&
            !navPending && !revPending && !scrPending && !compPending && !firstBoundsSolved &&
            !wantCompPopup && !needCloseComp) {
            return;
        }

        const UiTheme& th = ctx.GetTheme();
        ICanvas* canv = ctx.GetCanvas();
        const FontStyle tStyle = data->opts.monospace ? FontStyle::Monospace : FontStyle::Regular;
        bool stateMutated = docChanged || focusPending || zoomPending || foldPending || ovPending ||
                            navPending || revPending || scrPending || compPending;

        if (focusPending && !data->effectiveDisabled) {
            s.seenFocusEpoch = TextAreaControllerAccess::FocusEpoch(*cPtr);
            ctx.RequestFocus(id);
            ctx.ResetCursorBlink();
            node->focused = ctx.IsFocusWithin(id);
        }

        if (zoomPending) {
            s.seenZoomEpoch = TextAreaControllerAccess::ZoomEpoch(*cPtr);
            const keel::f32 nextZ = keel::clamp(cPtr->Zoom(), 0.5f, 3.0f);
            if (s.prevAppliedZoom > 0.001f && keel::abs(nextZ - s.prevAppliedZoom) > 0.0001f) {
                const keel::f64 ratio = keel::as<keel::f64>(nextZ) / keel::as<keel::f64>(s.prevAppliedZoom);
                s.scrollY *= ratio;
                s.scrollX *= ratio;
            }
            s.zoom = nextZ;
            s.prevAppliedZoom = nextZ;
        }

        TextSourceView postSrc = isDoc
            ? TextSourceView::FromDocument(*doc)
            : TextSourceView::FromFlat(data->text, s.cachedLogicalLines, s.cachedMaxLineBytes, s.cachedPureAsciiNoTabs);

        // Apply post-widget single-candidate completion before recomputing document caches!
        if (compPending) {
            s.seenCompRev = TextAreaControllerAccess::CompRevision(*cPtr);
            s.compSelectedIdx = 0u;
            s.compHoveredIdx = -1;
            s.compScrollY = 0.0f;
            if (!data->effectiveDisabled && !data->opts.readOnly && data->opts.enableCompletions && cPtr->Completions().size() == 1u) {
                const auto comps = cPtr->Completions();
                const CodeCompletionItem& single = comps[0u];
                const keel::String insOwned = keel::String::from(single.insertText.empty() ? single.label : single.insertText);
                const keel::StringRef ins = insOwned.as_ref();
                const keel::usize maxOff = postSrc.ByteLength();
                const keel::usize repS = postSrc.SnapToUtf8Boundary(keel::min(TextAreaControllerAccess::CompReplaceStart(*cPtr), maxOff));
                const keel::usize repE = postSrc.SnapToUtf8Boundary(keel::clamp(TextAreaControllerAccess::CompReplaceEnd(*cPtr), repS, maxOff));
                const keel::usize newCur = repS + ins.size();
                if (mDoc) {
                    mDoc->ReplaceRange(repS, repE - repS, ins, s.cursor, s.anchor, newCur, newCur, true, false);
                    postSrc = TextSourceView::FromDocument(*doc);
                    s.cursor = newCur;
                    s.anchor = newCur;
                    s.selectionStart = newCur;
                    s.selectionEnd = newCur;
                } else if (!isDoc) {
                    keel::String newDoc;
                    newDoc.reserve(data->text.size() - (repE - repS) + ins.size());
                    newDoc.append(data->text.substr(0u, repS));
                    newDoc.append(ins);
                    newDoc.append(data->text.substr(repE));
                    ctx.EnsureTextEdit(id, data->text, true, false);
                    ctx.ApplyTextEditChange(id, newDoc, newCur, newCur);
                    const keel::StringRef updated = ctx.EnsureTextEdit(id, newDoc, true, false);
                    data->text = ctx.AllocString(updated);
                    SplitLogicalLines(data->text, s.cachedLogicalLines, &s.cachedMaxLineBytes, &s.cachedPureAsciiNoTabs);
                    s.cachedDocHash = keel::hash_args(data->text);
                    s.cachedDocSize = data->text.size();
                    data->precomputedLogicalLines = s.cachedLogicalLines;
                    postSrc = TextSourceView::FromFlat(data->text, s.cachedLogicalLines, s.cachedMaxLineBytes, s.cachedPureAsciiNoTabs);
                    s.cursor = newCur;
                    s.anchor = newCur;
                    s.selectionStart = newCur;
                    s.selectionEnd = newCur;
                    ctx.SetTextEditCursor(id, newCur, newCur);
                }
                cPtr->ClearCompletions();
                s.seenCompRev = TextAreaControllerAccess::CompRevision(*cPtr);
                ctx.ResetCursorBlink();
            }
        }

        if (isDoc && doc->Revision() != s.lastDocRevision) {
            keel::Array<TextEditDelta> deltas;
            const bool contiguous = doc->GetDeltasSince(s.lastDocRevision, deltas);
            const keel::usize newLineCount = keel::max<keel::usize>(1u, doc->LineCount());
            if (contiguous && !deltas.empty()) {
                for (const TextEditDelta& d : deltas) {
                    InvalidateLexerCheckpointsFromLine(s, d.startLine);
                    s.cursor = MapOffsetThroughEdit(s.cursor, d, TextOffsetBias::Right);
                    s.anchor = MapOffsetThroughEdit(s.anchor, d, TextOffsetBias::Left);
                    if (d.lineDelta != 0) {
                        for (keel::usize& fl : s.foldedLines) {
                            fl = keel::min(MapLineThroughEdit(fl, d), newLineCount - 1u);
                        }
                        for (FoldRegion& pr : s.preservedFoldedRegions) {
                            pr.startLine = keel::min(MapLineThroughEdit(pr.startLine, d), newLineCount - 1u);
                            pr.endLine = keel::min(MapLineThroughEdit(pr.endLine, d), newLineCount - 1u);
                        }
                    }
                }
            } else if (!contiguous) {
                s.lexerValidCheckpoints = s.lexerCheckpoints.empty() ? 0u : 1u;
                s.preservedFoldedRegions.clear();
                s.foldedLines.clear();
                s.cachedExactWrapKey = 0u;
                s.cachedAnalyticWrapKey = 0u;
                s.cachedMaxLineWKey = 0u;
                s.cachedSearchKey = 0u;
            }
            const keel::usize maxBytes = doc->ByteLength();
            s.cursor = doc->SnapToUtf8Boundary(keel::min(s.cursor, maxBytes));
            s.anchor = doc->SnapToUtf8Boundary(keel::min(s.anchor, maxBytes));
            s.selectionStart = keel::min(s.cursor, s.anchor);
            s.selectionEnd = keel::max(s.cursor, s.anchor);
            s.prevCursor = s.cursor;
            s.prevTextSize = maxBytes;
            s.prevLineCount = newLineCount;
            s.lastDocRevision = doc->Revision();
        }

        const keel::u64 postDocKey = isDoc
            ? keel::hash_args(reinterpret_cast<keel::usize>(doc), doc->Revision())
            : keel::hash_args(s.cachedDocHash, data->text.size());

        auto rebuildPostFolds = [&](bool force, keel::Optional<keel::usize> centerLine = {}) {
            if (!data->opts.codeFolding) {
                s.cachedFoldRegions.clear();
                s.foldedLines.clear();
                return;
            }
            const keel::usize totL = postSrc.LineCount();
            if (totL <= kWindowedFoldThresholdLines) {
                if (force || !s.cachedFoldEnabled) {
                    ComputeFoldRegions(postSrc, data->opts.syntax.has_value() ? &*data->opts.syntax : nullptr, s.cachedFoldRegions);
                    s.cachedFoldEnabled = true;
                    s.cachedFoldWindowBucket = keel::as<keel::usize>(-1);
                }
            } else {
                const keel::usize center = centerLine.value_or(0u);
                const keel::usize bucket = center / kWindowedFoldBucketLines;
                if (force || s.cachedFoldWindowBucket != bucket) {
                    const keel::usize wS = (center > kWindowedFoldRadiusLines) ? (center - kWindowedFoldRadiusLines) : 0u;
                    const keel::usize wE = keel::min(totL, center + kWindowedFoldRadiusLines);
                    ComputeFoldRegions(postSrc, data->opts.syntax.has_value() ? &*data->opts.syntax : nullptr,
                                       s.cachedFoldRegions, wS, wE, s.preservedFoldedRegions);
                    s.cachedFoldEnabled = true;
                    s.cachedFoldWindowBucket = bucket;
                }
            }
            keel::usize wIdx = 0u;
            for (keel::usize fl : s.foldedLines) {
                if (FindFoldRegionStartingAt(s.cachedFoldRegions, fl) != nullptr) {
                    s.foldedLines[wIdx++] = fl;
                }
            }
            s.foldedLines.resize(wIdx);
        };

        if (docChanged) {
            rebuildPostFolds(true);
        }

        if (foldPending) {
            s.seenFoldEpoch = TextAreaControllerAccess::FoldEpoch(*cPtr);
            s.foldedLines.clear();
            s.preservedFoldedRegions.clear();
            if (data->opts.codeFolding) {
                for (keel::usize fl : TextAreaControllerAccess::ReqFoldedLines(*cPtr)) {
                    if (fl < postSrc.LineCount()) {
                        rebuildPostFolds(false, fl);
                        if (const FoldRegion* fr = FindFoldRegionStartingAt(s.cachedFoldRegions, fl)) {
                            s.foldedLines.push_back(fl);
                            s.preservedFoldedRegions.push_back(*fr);
                        }
                    }
                }
            }
        }

        if (ovPending) {
            s.seenOverlayEpoch = TextAreaControllerAccess::OverlayEpoch(*cPtr);
            switch (TextAreaControllerAccess::GetOverlayCmd(*cPtr)) {
                case TextAreaControllerAccess::OverlayCmd::OpenFind:
                    if (data->opts.enableSearch) {
                        s.searchOpen = true;
                        s.gotoOpen = false;
                        s.pendingOverlayFocus = detail::TextAreaOverlayTarget::Find;
                        s.lastOverlayInput = detail::TextAreaOverlayTarget::Find;
                        if (!TextAreaControllerAccess::OverlayQuery(*cPtr).empty()) {
                            s.searchQuery.assign(TextAreaControllerAccess::OverlayQuery(*cPtr));
                        }
                        s.syncFindEditBuffer = true;
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::OpenReplace:
                    if (data->opts.enableSearch && !data->opts.readOnly) {
                        s.searchOpen = true;
                        s.replaceOpen = true;
                        s.gotoOpen = false;
                        if (!TextAreaControllerAccess::OverlayQuery(*cPtr).empty()) {
                            s.searchQuery.assign(TextAreaControllerAccess::OverlayQuery(*cPtr));
                            s.syncFindEditBuffer = true;
                        }
                        if (!TextAreaControllerAccess::OverlayReplace(*cPtr).empty()) {
                            s.replaceQuery.assign(TextAreaControllerAccess::OverlayReplace(*cPtr));
                        }
                        s.pendingOverlayFocus = s.searchQuery.empty()
                            ? detail::TextAreaOverlayTarget::Find
                            : detail::TextAreaOverlayTarget::Replace;
                        s.lastOverlayInput = s.pendingOverlayFocus;
                        s.syncReplaceEditBuffer = true;
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::OpenGoToLine:
                    if (data->opts.enableSearch) {
                        s.gotoOpen = true;
                        s.searchOpen = false;
                        s.pendingOverlayFocus = detail::TextAreaOverlayTarget::GoTo;
                        s.lastOverlayInput = detail::TextAreaOverlayTarget::GoTo;
                        s.gotoQuery.clear();
                        s.syncGoToEditBuffer = true;
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::CloseAll:
                    s.searchOpen = false;
                    s.replaceOpen = false;
                    s.gotoOpen = false;
                    s.pendingOverlayFocus = detail::TextAreaOverlayTarget::None;
                    if (!data->effectiveDisabled && ctx.IsFocusWithin(id) && !ctx.IsFocused(id)) {
                        ctx.RequestFocus(id);
                    }
                    break;
                case TextAreaControllerAccess::OverlayCmd::None:
                    break;
            }
        }

        auto unfoldLinePost = [&](keel::usize line0) -> bool {
            if (s.foldedLines.empty()) return false;
            keel::usize wIdx = 0u;
            bool changedAny = false;
            for (keel::usize fl : s.foldedLines) {
                bool unfold = false;
                if (const FoldRegion* r = FindFoldRegionStartingAt(s.cachedFoldRegions, fl)) {
                    unfold = (line0 > r->startLine && line0 <= r->endLine);
                }
                if (!unfold) {
                    s.foldedLines[wIdx++] = fl;
                } else {
                    changedAny = true;
                }
            }
            s.foldedLines.resize(wIdx);
            return changedAny;
        };

        const Rect bounds = (node->computedRect.w > 1.0f && node->computedRect.h > 1.0f)
            ? node->computedRect
            : Rect({0.0f, 0.0f}, MeasureEditorBoxFromStats(
                postSrc.LineCount(), postSrc.MaxLineByteLength(), data->opts, activeSize, canv, th, s.zoom));

        TextViewProjection postProj{};
        keel::Array<VisualLine> fbEx;
        keel::Array<keel::usize> fbSm;
        keel::Array<keel::usize> fbCh;
        auto computePostLayout = [&]() -> EditorLayoutRects {
            return ComputeEditorLayout(
                bounds, postSrc, data->opts, activeSize, canv, th,
                s.zoom, s.scrollX, s.scrollY, data->copyFeedbackActive,
                s.searchOpen, s.replaceOpen, s.gotoOpen,
                s.cachedFoldRegions, s.foldedLines, postDocKey, &s, nullptr,
                postProj, fbEx, fbSm, fbCh,
                s.debugToolbarRatio, &data->strings
            );
        };

        EditorLayoutRects postL = computePostLayout();

        auto revealPostLine = [&](keel::usize line0, bool center) {
            if (data->opts.codeFolding && postSrc.LineCount() > kWindowedFoldThresholdLines) {
                rebuildPostFolds(false, line0);
            }
            if (unfoldLinePost(line0)) {
                postL = computePostLayout();
            }
            const keel::usize visRow = postProj.LogicalLineToVisualRow(line0);
            const keel::f64 top = keel::as<keel::f64>(visRow) * keel::as<keel::f64>(postL.lineHeight);
            const keel::f64 bot = top + keel::as<keel::f64>(postL.lineHeight);
            const keel::f64 vpH = keel::as<keel::f64>(postL.textViewport.h);
            if (center || top < s.scrollY || bot > s.scrollY + vpH) {
                s.scrollY = keel::clamp(top - vpH * 0.35, 0.0, postL.maxScrollY);
            }
        };

        if (navPending) {
            s.seenNavEpoch = TextAreaControllerAccess::NavEpoch(*cPtr);
            const auto nk = TextAreaControllerAccess::GetNavKind(*cPtr);
            auto scrollPostHorizToOffset = [&](keel::usize line0, keel::usize byteOff) {
                if (data->opts.wordWrap || postL.textViewport.w <= 0.0f) return;
                const keel::usize visRow = postProj.LogicalLineToVisualRow(line0);
                const VisualLine cvl = postProj.VisualRowAt(visRow);
                const keel::usize colOff = (byteOff >= cvl.startOffset)
                    ? keel::min(byteOff - cvl.startOffset, cvl.length)
                    : 0u;
                keel::String navScratch;
                const keel::f64 curX = MeasureColumnXInVisualRow(
                    postSrc, cvl, colOff, postL.metrics, tStyle, canv, data->opts.tabSize, navScratch
                );
                const keel::f64 margin = 24.0;
                const keel::f64 vpW = keel::as<keel::f64>(postL.textViewport.w);
                if (curX < s.scrollX + margin) {
                    s.scrollX = keel::max(0.0, curX - margin);
                } else if (curX > s.scrollX + vpW - margin) {
                    s.scrollX = keel::clamp(curX - vpW * 0.65, 0.0, postL.maxScrollX);
                }
            };
            if (nk == TextAreaControllerAccess::NavKind::LineCol) {
                const keel::usize line0 = keel::min(TextAreaControllerAccess::NavLine1(*cPtr) - 1u, postSrc.LineCount() - 1u);
                const keel::usize col0 = TextAreaControllerAccess::NavCol1(*cPtr) - 1u;
                const keel::usize dest = postSrc.SnapToUtf8Boundary(postSrc.LineColToOffset(line0, col0));
                s.cursor = dest;
                s.anchor = dest;
                s.selectionStart = dest;
                s.selectionEnd = dest;
                s.prevCursor = dest;
                if (!isDoc) ctx.SetTextEditCursor(id, dest, dest);
                revealPostLine(line0, true);
                scrollPostHorizToOffset(line0, dest);
                ctx.ResetCursorBlink();
            } else if (nk == TextAreaControllerAccess::NavKind::ByteRange) {
                const keel::usize maxOff = postSrc.ByteLength();
                const keel::usize anc = postSrc.SnapToUtf8Boundary(keel::min(TextAreaControllerAccess::NavAnchorByte(*cPtr), maxOff));
                const keel::usize cur = postSrc.SnapToUtf8Boundary(keel::min(TextAreaControllerAccess::NavCursorByte(*cPtr), maxOff));
                const keel::usize line0 = postSrc.OffsetToLineCol(cur).line;
                s.cursor = cur;
                s.anchor = anc;
                s.selectionStart = keel::min(cur, anc);
                s.selectionEnd = keel::max(cur, anc);
                s.prevCursor = cur;
                if (!isDoc) ctx.SetTextEditCursor(id, cur, anc);
                revealPostLine(line0, true);
                scrollPostHorizToOffset(line0, cur);
                ctx.ResetCursorBlink();
            }
        }

        if (revPending) {
            s.seenRevealEpoch = TextAreaControllerAccess::RevealEpoch(*cPtr);
            const keel::usize line0 = keel::min(TextAreaControllerAccess::RevealLine1(*cPtr) - 1u, postSrc.LineCount() - 1u);
            revealPostLine(line0, TextAreaControllerAccess::RevealCenter(*cPtr));
        }

        if (scrPending) {
            s.seenScrollEpoch = TextAreaControllerAccess::ScrollEpoch(*cPtr);
            if (TextAreaControllerAccess::ReqScrollBottom(*cPtr)) {
                s.scrollY = postL.maxScrollY;
            } else {
                s.scrollX = keel::clamp(TextAreaControllerAccess::ReqScrollX(*cPtr), 0.0, postL.maxScrollX);
                s.scrollY = keel::clamp(TextAreaControllerAccess::ReqScrollY(*cPtr), 0.0, postL.maxScrollY);
            }
        }

        s.scrollY = keel::clamp(s.scrollY, 0.0, postL.maxScrollY);
        s.scrollX = keel::clamp(s.scrollX, 0.0, postL.maxScrollX);
        postL = computePostLayout();

        if (s.searchOpen && !s.searchQuery.empty()) {
            const keel::u64 sk = keel::hash_args(postDocKey, s.searchQuery.as_ref(), s.matchCase, s.wholeWord);
            if (s.cachedSearchKey != sk) {
                FindAllSearchMatches(
                    postSrc, s.searchQuery.as_ref(), s.matchCase, s.wholeWord,
                    s.cachedSearchMatches, s.cachedSearchRulerBuckets.as_mut_ref(),
                    s.searchMatchesCapped, kMaxStoredSearchMatches
                );
                s.cachedSearchKey = sk;
            }
            s.searchMatchCount = s.cachedSearchMatches.size();
            if (s.activeMatchIdx >= s.cachedSearchMatches.size()) s.activeMatchIdx = 0u;
        } else {
            s.cachedSearchMatches.clear();
            s.searchMatchCount = 0u;
            s.activeMatchIdx = 0u;
            s.cachedSearchKey = 0u;
        }

        // Update frame-arena render payload
        const keel::usize safePostCur = keel::min(s.cursor, postSrc.ByteLength());
        data->cursor = safePostCur;
        data->selectionStart = keel::min(s.selectionStart, postSrc.ByteLength());
        data->selectionEnd = keel::min(s.selectionEnd, postSrc.ByteLength());
        data->scrollX = s.scrollX;
        data->scrollY = s.scrollY;
        data->zoom = s.zoom;
        data->cursorVisible = ctx.IsFocused(id) && !data->effectiveDisabled && ctx.IsCursorVisible(data->opts.cursorMode);
        data->searchOpen = s.searchOpen;
        data->replaceOpen = s.replaceOpen;
        data->gotoOpen = s.gotoOpen;
        data->searchQuery = ctx.AllocString(s.searchQuery);
        data->replaceQuery = ctx.AllocString(s.replaceQuery);
        data->gotoQuery = ctx.AllocString(s.gotoQuery);
        data->activeMatchIdx = s.activeMatchIdx;
        data->searchMatchCount = s.searchMatchCount;
        data->searchMatchesCapped = s.searchMatchesCapped;
        if (!s.foldedLines.empty()) {
            keel::MutArrayRef<keel::usize> af = ctx.GetArena().create_slice<keel::usize>(s.foldedLines.size());
            for (keel::usize i = 0u; i < s.foldedLines.size(); ++i) af[i] = s.foldedLines[i];
            data->foldedLines = af;
        } else {
            data->foldedLines = {};
        }
        data->precomputedFoldRegions = s.cachedFoldRegions;
        data->precomputedVisualLines = (postProj.mode == TextViewProjection::Mode::ExactWrap) ? postProj.exactVisualLines : keel::ArrayRef<VisualLine>{};
        data->precomputedSearchMatches = s.cachedSearchMatches;
        data->searchRulerBuckets = s.cachedSearchRulerBuckets.as_ref();
        data->precomputedWrapSmallLinePrefix = (postProj.mode == TextViewProjection::Mode::AnalyticSmallWrap) ? postProj.smallLinePrefix : keel::ArrayRef<keel::usize>{};
        data->precomputedWrapChunkPrefix = (postProj.mode == TextViewProjection::Mode::AnalyticChunkWrap) ? postProj.chunkPrefix : keel::ArrayRef<keel::usize>{};
        data->precomputedWrapCols = postProj.wrapCols;
        data->precomputedTotalVisualRows = postProj.totalVisualRows;
        data->cachedMaxLineBytes = postSrc.MaxLineByteLength();
        data->cachedPureAsciiNoTabs = postSrc.IsPureAsciiNoTabs();
        data->precomputedMaxLineW = postL.maxLineW;
        data->hasPrecomputedMaxLineW = !data->opts.wordWrap;

        if (!data->effectiveDisabled && data->opts.syntaxHighlighter == nullptr &&
            data->opts.syntax.has_value() && data->opts.syntax->enabled &&
            !data->opts.syntax->blockCommentStart.empty() && !data->opts.syntax->blockCommentEnd.empty() &&
            postL.totalVisualRows > 0u) {
            const keel::f64 lineHD = keel::max(1.0, keel::as<keel::f64>(postL.lineHeight));
            const keel::usize fvr = keel::min(
                postL.totalVisualRows - 1u,
                keel::as<keel::usize>(keel::max(0.0, keel::floor(s.scrollY / lineHD)))
            );
            const keel::usize fvl = postProj.VisualRowAt(fvr).logicalLine;
            data->initialBlockCommentLine = fvl;
            data->initialInBlockComment = ResolveBlockCommentStateAtLine(
                postSrc, *data->opts.syntax, fvl, postDocKey, &s);
            data->hasInitialBlockComment = true;
        } else {
            data->hasInitialBlockComment = false;
        }

        if (cPtr != nullptr) {
            const TextLineCol lc = postSrc.OffsetToLineCol(safePostCur);
            TextAreaControllerAccess::SaveSnapshot(*cPtr, s, lc.line + 1u, lc.colBytes + 1u, postL.maxScrollY);
        }

        // Materialize or close Caret Autocomplete Popup against solved `node->computedRect`
        if (wantCompPopup && bounds.w > 1.0f && bounds.h > 1.0f && postL.textViewport.w > 0.0f) {
            const keel::ArrayRef<CodeCompletionItem> cands = cPtr->Completions();
            const ComponentMetrics ccm = th.GetMetrics(UiSize::Sm);
            const keel::f32 relScale = keel::clamp(postL.fontSize / 13.0f, 0.80f, 1.50f);
            const keel::f32 compFont = keel::max(11.0f, keel::round(ccm.fontSize * relScale * 2.0f) * 0.5f);
            const keel::f32 detailFont = keel::max(10.0f, keel::round((compFont - 1.0f) * 2.0f) * 0.5f);
            const keel::f32 compRowH = keel::max(22.0f, keel::round(compFont + 8.0f * relScale));
            const keel::f32 badgeW = 30.0f * relScale;

            keel::f32 maxRowW = 160.0f * relScale;
            for (const CodeCompletionItem& it : cands) {
                const keel::f32 lw = TextUtil::MeasureStyledWidth(it.label, compFont, canv, FontStyle::Monospace);
                const keel::f32 dw = it.detail.empty()
                    ? 0.0f
                    : (TextUtil::MeasureWidth(it.detail, detailFont, canv) + 16.0f * relScale);
                maxRowW = keel::max(maxRowW, badgeW + lw + dw + 24.0f * relScale);
            }
            const keel::f32 popW = keel::clamp(keel::ceil(maxRowW), 180.0f * relScale, 440.0f * relScale);
            const keel::usize visRows = keel::min<keel::usize>(kMaxVisibleEditorCompletions, cands.size());
            const keel::f32 popH = keel::as<keel::f32>(visRows) * compRowH + 8.0f * relScale;

            const keel::usize repStart = keel::min(TextAreaControllerAccess::CompReplaceStart(*cPtr), postSrc.ByteLength());
            const keel::usize anchorVisRow = postProj.OffsetToVisualRow(repStart);
            const VisualLine avl = postProj.VisualRowAt(anchorVisRow);
            const keel::usize colOff = (repStart >= avl.startOffset) ? keel::min(repStart - avl.startOffset, avl.length) : 0u;
            keel::String mScratch;
            const keel::f64 colX = MeasureColumnXInVisualRow(
                postSrc, avl, colOff, postL.metrics, tStyle, canv, data->opts.tabSize, mScratch
            );
            const keel::f32 localX = postL.textViewport.x + keel::as<keel::f32>(colX - s.scrollX);
            const keel::f32 localY = postL.textViewport.y + keel::as<keel::f32>(keel::as<keel::f64>(anchorVisRow) * keel::as<keel::f64>(postL.lineHeight) - s.scrollY);

            const Transform2D localToParent = detail::NodeLocalTransform(node);
            const Rect anchorScreen = localToParent.Apply(Rect(localX, localY, 4.0f, postL.lineHeight));
            const Rect vp = ctx.GetPopupViewportRect();
            keel::f32 px = anchorScreen.x;
            keel::f32 py = anchorScreen.Bottom() + 3.0f * relScale;
            if (vp.w > 0.0f) {
                px = keel::clamp(px, vp.x + 6.0f, keel::max(vp.x + 6.0f, vp.Right() - popW - 6.0f));
            }
            if (vp.h > 0.0f && py + popH > vp.Bottom() - 6.0f && anchorScreen.y - popH - 3.0f * relScale >= vp.y + 6.0f) {
                py = anchorScreen.y - popH - 3.0f * relScale;
            }
            const Rect popupRect(keel::round(px), keel::round(py), popW, popH);
            const Rect contentR(popupRect.x + 4.0f, popupRect.y + 4.0f, popupRect.w - 8.0f, popupRect.h - 8.0f);
            const keel::f32 maxCompScroll = keel::max(0.0f, keel::as<keel::f32>(cands.size()) * compRowH - contentR.h);
            if (s.compSelectedIdx >= cands.size()) {
                s.compSelectedIdx = 0u;
            }
            s.compScrollY = keel::clamp(s.compScrollY, 0.0f, maxCompScroll);

            s.lastCompPopupRect = popupRect;
            s.lastCompContentRect = contentR;
            s.lastCompRowH = compRowH;
            s.lastMaxCompScroll = maxCompScroll;
            s.wasCompPopupOpen = true;

            ctx.OpenPopup(id, popupRect, anchorScreen);
            ctx.RegisterOverlayHitRegion(id, popupRect, OverlayLayer::Popup);

            ArenaCompletionRow* arenaRows = ctx.GetArena().create_array<ArenaCompletionRow>(cands.size());
            for (keel::usize i = 0u; i < cands.size(); ++i) {
                arenaRows[i].label = ctx.AllocString(cands[i].label);
                arenaRows[i].detail = ctx.AllocString(cands[i].detail);
                arenaRows[i].kind = cands[i].kind;
            }
            const keel::ArrayRef<ArenaCompletionRow> rowsRef(arenaRows, cands.size());
            const keel::usize selIdx = s.compSelectedIdx;
            const keel::i32 hovIdx = s.compHoveredIdx;
            const keel::f32 scrollSnap = s.compScrollY;
            const keel::f32 popRadius = (ccm.cornerRadius + 2.0f) * relScale;
            const SyntaxPalette synPal = data->opts.syntaxPalette.has_value()
                ? *data->opts.syntaxPalette
                : ((data->opts.syntax.has_value() && data->opts.syntax->palette.has_value()) ? *data->opts.syntax->palette : th.syntax);

            ctx.SetOpenPopupVisualHash(keel::hash_args(
                popupRect.x, popupRect.y, popupRect.w, popupRect.h,
                selIdx, hovIdx, scrollSnap, rowsRef.size(),
                TextAreaControllerAccess::CompRevision(*cPtr)
            ));

            ctx.RegisterOverlay([rowsRef, popupRect, contentR, compRowH, compFont, detailFont, badgeW, selIdx, hovIdx, scrollSnap, popRadius, th, synPal](ICanvas& oc) {
                const ThemePalette& pal = th.palette;
                th.Painter().DrawSurfaceBg(oc, th, SurfacePaintParams{
                    .rect = popupRect,
                    .role = SurfaceRole::Popup,
                    .radius = popRadius,
                    .explicitRadius = true,
                    .bg = pal.surfaceElevated,
                    .border = pal.border,
                    .borderWidth = 1.0f,
                    .explicitBorder = true,
                    .elevation = Elevation::Md
                });
                th.Painter().DrawSurfaceFrame(oc, th, SurfacePaintParams{
                    .rect = popupRect,
                    .role = SurfaceRole::Popup,
                    .radius = popRadius,
                    .explicitRadius = true,
                    .bg = pal.surfaceElevated,
                    .border = pal.border,
                    .borderWidth = 1.0f,
                    .explicitBorder = true
                });

                oc.PushClip(contentR);
                for (keel::usize i = 0u; i < rowsRef.size(); ++i) {
                    const keel::f32 ry = contentR.y + keel::as<keel::f32>(i) * compRowH - scrollSnap;
                    if (ry + compRowH < contentR.y || ry > contentR.Bottom()) continue;
                    const Rect rowR(contentR.x, ry, contentR.w, compRowH);
                    const bool isSel = (i == selIdx);
                    const bool isHov = (keel::as<keel::i32>(i) == hovIdx);
                    const bool solidHl = (isSel || isHov) && th.Painter().DrawSelectionHighlight(oc, th, SelectionPaintParams{
                        .rect = rowR,
                        .radius = keel::max(0.0f, popRadius - 2.0f),
                        .hovered = isHov,
                        .selected = isSel,
                        .hostBg = pal.surfaceElevated
                    });
                    const Color fg = solidHl
                        ? pal.accentText
                        : th.EnsureReadableInk(pal.textPrimary, pal.surfaceElevated);
                    const Color mutedFg = solidHl
                        ? pal.accentText.WithAlpha(210u)
                        : th.EnsureReadableInk(pal.textSecondary, pal.surfaceElevated);
                    const Color badgeFg = solidHl
                        ? pal.accentText
                        : th.EnsureReadableInk(CompletionKindColor(rowsRef[i].kind, synPal), pal.surfaceElevated);

                    oc.DrawTextBoxStyled(
                        CompletionKindTag(rowsRef[i].kind),
                        Rect(rowR.x + 6.0f, rowR.y, badgeW - 6.0f, rowR.h),
                        detailFont,
                        badgeFg,
                        FontStyle::Monospace,
                        0.0f,
                        0.5f
                    );
                    const keel::f32 labelX = rowR.x + badgeW + 4.0f;
                    const keel::f32 availLabelW = keel::max(16.0f, rowR.Right() - labelX - 8.0f);
                    oc.DrawTextBoxStyled(
                        rowsRef[i].label,
                        Rect(labelX, rowR.y, availLabelW, rowR.h),
                        compFont,
                        fg,
                        FontStyle::Monospace,
                        0.0f,
                        0.5f
                    );
                    if (!rowsRef[i].detail.empty() && availLabelW > 90.0f) {
                        oc.DrawTextBox(
                            rowsRef[i].detail,
                            Rect(labelX + availLabelW * 0.45f, rowR.y, availLabelW * 0.55f, rowR.h),
                            detailFont,
                            mutedFg,
                            1.0f,
                            0.5f
                        );
                    }
                }
                oc.PopClip();
            });
        } else if (needCloseComp) {
            s.wasCompPopupOpen = false;
            s.lastCompPopupRect = {};
            s.lastCompContentRect = {};
            if (ctx.IsPopupOpen(id)) {
                ctx.ClosePopup();
            }
        }

        node->visualHash = ComputeTextAreaVisualHash(
            *data, postDocKey, activeSize, th, node->hovered, node->pressed, node->focused, data->effectiveDisabled
        );
        if (stateMutated) {
            ctx.RequestRepaint(2);
        }
    });

    return res;
}

} // namespace

TextAreaResponse detail::TextArea::Run(
    Context& ctx,
    keel::StringSink stringValue,
    keel::StringRef displayFallback,
    const TextAreaOptions& opts,
    keel::CallSite loc
) {
    return RunTextAreaCore(ctx, nullptr, nullptr, keel::move(stringValue), displayFallback, opts, loc);
}

TextAreaResponse detail::TextArea::RunDocument(
    Context& ctx,
    TextDocument& doc,
    const TextAreaOptions& opts,
    keel::CallSite loc
) {
    return RunTextAreaCore(ctx, &doc, &doc, nullptr, keel::StringRef{}, opts, loc);
}

TextAreaResponse detail::TextArea::RunDocumentReadOnly(
    Context& ctx,
    const TextDocument& doc,
    const TextAreaOptions& opts,
    keel::CallSite loc
) {
    return RunTextAreaCore(ctx, nullptr, &doc, nullptr, keel::StringRef{}, opts, loc);
}

} // namespace guikit
