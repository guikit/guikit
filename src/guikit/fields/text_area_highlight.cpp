#include "text_area_internal.hpp"

namespace guikit {

namespace {

[[nodiscard]] bool IsMarkupNameChar(char c, const SyntaxConfig& cfg) noexcept {
    return cfg.IsIdentifierChar(c) || c == '-' || c == ':' || c == '.';
}

[[nodiscard]] constexpr bool IsStructuralDelimiter(char c) noexcept {
    return c == '(' || c == ')' || c == '[' || c == ']' ||
           c == '{' || c == '}' || c == ',' || c == ';';
}

/// Checks whether `ls[pos]` (where `ls[pos] == '\''`) starts a Rust char literal ('x', '\n', '\u{...}')
/// rather than a Rust lifetime ('a, 'static, '_). If true, sets `outEnd` past the closing `'`.
[[nodiscard]] bool TryMatchRustCharLiteral(keel::StringRef ls, keel::usize pos, keel::usize& outEnd) noexcept {
    const keel::usize n = ls.size();
    if (pos + 2u >= n || ls[pos] != '\'') return false;
    if (ls[pos + 1u] == '\\') {
        keel::usize k = pos + 2u;
        if (k < n) ++k; // consume escaped char
        while (k < n && (k - pos) <= 14u && ls[k] != '\'') {
            ++k;
        }
        if (k < n && ls[k] == '\'') {
            outEnd = k + 1u;
            return true;
        }
        return false;
    }
    if (ls[pos + 1u] != '\'' && ls[pos + 2u] == '\'') {
        outEnd = pos + 3u;
        return true;
    }
    return false;
}

[[nodiscard]] bool BinarySearchSortedTokens(keel::ArrayRef<keel::StringRef> list, keel::StringRef key) noexcept {
    keel::usize lo = 0u;
    keel::usize hi = list.size();
    while (lo < hi) {
        const keel::usize mid = lo + (hi - lo) / 2u;
        const keel::StringRef cur = list[mid];
        if (cur < key) {
            lo = mid + 1u;
        } else if (key < cur) {
            hi = mid;
        } else {
            return true;
        }
    }
    return false;
}

template <typename EmitFn>
void TokenizeMarkupLineInto(
    keel::StringRef lineText,
    keel::usize startPos,
    const SyntaxConfig& config,
    bool* inOutBlockComment,
    EmitFn&& emit
) noexcept {
    const keel::usize len = lineText.size();
    keel::usize i = startPos;

    while (i < len) {
        // 1. Markup comment <!-- ... -->
        if (!config.blockCommentStart.empty() &&
            i + config.blockCommentStart.size() <= len &&
            lineText.substr(i, config.blockCommentStart.size()) == config.blockCommentStart) {
            const keel::usize start = i;
            i += config.blockCommentStart.size();
            if (!config.blockCommentEnd.empty()) {
                const keel::usize endPos = lineText.find(config.blockCommentEnd, i);
                if (endPos != keel::StringRef::npos) {
                    i = endPos + config.blockCommentEnd.size();
                } else {
                    i = len;
                    if (inOutBlockComment) *inOutBlockComment = true;
                }
            } else {
                i = len;
            }
            emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), SyntaxTokenKind::Comment});
            continue;
        }

        // 2. CDATA section <![CDATA[ ... ]]>
        if (i + 9u <= len && lineText.substr(i, 9u) == "<![CDATA[") {
            emit(SyntaxToken{keel::as<keel::u32>(i), 9u, SyntaxTokenKind::Preprocessor});
            i += 9u;
            const keel::usize endCdata = lineText.find("]]>", i);
            if (endCdata != keel::StringRef::npos) {
                if (endCdata > i) {
                    emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(endCdata - i), SyntaxTokenKind::String});
                }
                emit(SyntaxToken{keel::as<keel::u32>(endCdata), 3u, SyntaxTokenKind::Preprocessor});
                i = endCdata + 3u;
            } else {
                if (len > i) {
                    emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(len - i), SyntaxTokenKind::String});
                }
                i = len;
            }
            continue;
        }

        // 3. Tag: <tag ...>, </tag>, <?xml ...?>, <!DOCTYPE ...>
        if (lineText[i] == '<') {
            const keel::usize openStart = i++;
            bool isMeta = false;
            if (i < len && (lineText[i] == '/' || lineText[i] == '?' || lineText[i] == '!')) {
                isMeta = (lineText[i] == '?' || lineText[i] == '!');
                ++i;
            }
            emit(SyntaxToken{keel::as<keel::u32>(openStart), keel::as<keel::u32>(i - openStart), SyntaxTokenKind::Punctuation});

            // Tag name
            if (i < len && config.IsIdentifierStart(lineText[i])) {
                const keel::usize nameStart = i++;
                while (i < len && IsMarkupNameChar(lineText[i], config)) ++i;
                emit(SyntaxToken{
                    keel::as<keel::u32>(nameStart),
                    keel::as<keel::u32>(i - nameStart),
                    isMeta ? SyntaxTokenKind::Preprocessor : SyntaxTokenKind::Keyword
                });
            }

            // Attributes & values until '>' / '/>' / '?>'
            while (i < len) {
                const char c = lineText[i];
                if (c == ' ' || c == '\t') {
                    const keel::usize ws = i++;
                    while (i < len && (lineText[i] == ' ' || lineText[i] == '\t')) ++i;
                    emit(SyntaxToken{keel::as<keel::u32>(ws), keel::as<keel::u32>(i - ws), SyntaxTokenKind::Whitespace});
                    continue;
                }
                if (c == '>') {
                    emit(SyntaxToken{keel::as<keel::u32>(i), 1u, SyntaxTokenKind::Punctuation});
                    ++i;
                    break;
                }
                if ((c == '/' || c == '?') && i + 1u < len && lineText[i + 1u] == '>') {
                    emit(SyntaxToken{keel::as<keel::u32>(i), 2u, SyntaxTokenKind::Punctuation});
                    i += 2u;
                    break;
                }
                if (c == '"' || c == '\'') {
                    const char q = c;
                    const keel::usize sStart = i++;
                    while (i < len && lineText[i] != q) ++i;
                    if (i < len) ++i;
                    emit(SyntaxToken{keel::as<keel::u32>(sStart), keel::as<keel::u32>(i - sStart), SyntaxTokenKind::String});
                    continue;
                }
                if (config.IsIdentifierStart(c)) {
                    const keel::usize aStart = i++;
                    while (i < len && IsMarkupNameChar(lineText[i], config)) ++i;
                    emit(SyntaxToken{keel::as<keel::u32>(aStart), keel::as<keel::u32>(i - aStart), SyntaxTokenKind::Type});
                    continue;
                }
                emit(SyntaxToken{keel::as<keel::u32>(i), 1u, SyntaxTokenKind::Punctuation});
                ++i;
            }
            continue;
        }

        // 4. Entity reference (&amp;, &#x20;, &#160;)
        if (lineText[i] == '&') {
            keel::usize k = i + 1u;
            if (k < len && lineText[k] == '#') ++k;
            const keel::usize bodyStart = k;
            while (k < len && (k - i) <= 16u && keel::is_ascii_alnum(lineText[k])) ++k;
            if (k > bodyStart && k < len && lineText[k] == ';') {
                ++k;
                emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(k - i), SyntaxTokenKind::Number});
                i = k;
                continue;
            }
            emit(SyntaxToken{keel::as<keel::u32>(i), 1u, SyntaxTokenKind::PlainText});
            ++i;
            continue;
        }

        // 5. Plain text between markup tokens
        const keel::usize txtStart = i++;
        while (i < len && lineText[i] != '<' && lineText[i] != '&') ++i;
        emit(SyntaxToken{keel::as<keel::u32>(txtStart), keel::as<keel::u32>(i - txtStart), SyntaxTokenKind::PlainText});
    }
}

template <bool ClassifyKeywords = true, typename EmitFn>
void TokenizeLineInto(
    keel::StringRef lineText,
    const SyntaxConfig& config,
    bool* inOutBlockComment,
    EmitFn&& emit
) noexcept {
    if (lineText.empty()) return;

    if (!config.enabled) {
        emit(SyntaxToken{0u, keel::as<keel::u32>(lineText.size()), SyntaxTokenKind::PlainText});
        return;
    }

    const keel::usize len = lineText.size();
    keel::usize i = 0u;

    // Stateful multiline block comment continuation from previous line
    if (inOutBlockComment && *inOutBlockComment && !config.blockCommentEnd.empty()) {
        const keel::usize endPos = lineText.find(config.blockCommentEnd);
        if (endPos == keel::StringRef::npos) {
            emit(SyntaxToken{0u, keel::as<keel::u32>(len), SyntaxTokenKind::Comment});
            return;
        }
        i = endPos + config.blockCommentEnd.size();
        emit(SyntaxToken{0u, keel::as<keel::u32>(i), SyntaxTokenKind::Comment});
        *inOutBlockComment = false;
    }

    // Markup mode (XML / HTML / SVG / BPMN)
    if (config.highlightMarkupTags) {
        TokenizeMarkupLineInto(lineText, i, config, inOutBlockComment, emit);
        return;
    }

    // Leading indentation whitespace
    if (i == 0u) {
        while (i < len && (lineText[i] == ' ' || lineText[i] == '\t')) {
            ++i;
        }
        if (i > 0u) {
            emit(SyntaxToken{0u, keel::as<keel::u32>(i), SyntaxTokenKind::Whitespace});
        }
    }

    // Section header check (e.g. "%%" in MATLAB, "// ===" in C++, "// MARK:" in Swift)
    if (!config.sectionPrefix.empty() && i + config.sectionPrefix.size() <= len &&
        lineText.substr(i, config.sectionPrefix.size()) == config.sectionPrefix) {
        emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(len - i), SyntaxTokenKind::Preprocessor});
        return;
    }

    // Preprocessor / directive / decorator line check (#include, `define, @Composable, @media)
    if (config.preprocessorPrefix != '\0' && i < len && lineText[i] == config.preprocessorPrefix) {
        keel::usize qPos = keel::StringRef::npos;
        for (keel::usize k = i + 1u; k < len; ++k) {
            if (lineText[k] == '"' || (config.preprocessorPrefix == '#' && lineText[k] == '<')) {
                qPos = k;
                break;
            }
        }
        if (qPos != keel::StringRef::npos && config.highlightStrings) {
            emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(qPos - i), SyntaxTokenKind::Preprocessor});
            emit(SyntaxToken{keel::as<keel::u32>(qPos), keel::as<keel::u32>(len - qPos), SyntaxTokenKind::String});
        } else {
            emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(len - i), SyntaxTokenKind::Preprocessor});
        }
        return;
    }

    const bool ci = config.caseInsensitiveKeywords;

    while (i < len) {
        // 1. Whitespace run
        if (lineText[i] == ' ' || lineText[i] == '\t') {
            const keel::usize start = i;
            while (i < len && (lineText[i] == ' ' || lineText[i] == '\t')) {
                ++i;
            }
            emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), SyntaxTokenKind::Whitespace});
            continue;
        }

        // 2. Block comment (checked BEFORE lineComment so "%{" / "--[[" / "#[[" match before "%" / "--" / "#")
        if (!config.blockCommentStart.empty() &&
            i + config.blockCommentStart.size() <= len &&
            lineText.substr(i, config.blockCommentStart.size()) == config.blockCommentStart) {
            const keel::usize start = i;
            i += config.blockCommentStart.size();
            if (!config.blockCommentEnd.empty()) {
                const keel::usize endPos = lineText.find(config.blockCommentEnd, i);
                if (endPos != keel::StringRef::npos) {
                    i = endPos + config.blockCommentEnd.size();
                } else {
                    i = len;
                    if (inOutBlockComment) {
                        *inOutBlockComment = true;
                    }
                }
            } else {
                i = len;
            }
            emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), SyntaxTokenKind::Comment});
            continue;
        }

        // 3. Single-line comment
        if (!config.lineComment.empty() &&
            i + config.lineComment.size() <= len &&
            lineText.substr(i, config.lineComment.size()) == config.lineComment) {
            emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(len - i), SyntaxTokenKind::Comment});
            break;
        }

        // 3b. To-EOL line continuation marker (e.g. MATLAB `...` treats remainder of line as comment)
        if (!config.lineContinuation.empty() && config.lineContinuationToEol &&
            i + config.lineContinuation.size() <= len &&
            lineText.substr(i, config.lineContinuation.size()) == config.lineContinuation) {
            const keel::usize contLen = config.lineContinuation.size();
            emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(contLen), SyntaxTokenKind::Punctuation});
            i += contLen;
            if (i < len) {
                emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(len - i), SyntaxTokenKind::Comment});
            }
            break;
        }

        // 4. String / char / backtick literal & Rust lifetimes
        const bool startsString = config.highlightStrings && (
            lineText[i] == '"' ||
            (lineText[i] == '\'' && config.singleQuoteStrings) ||
            (lineText[i] == '`' && config.backtickStrings)
        );
        if (startsString) {
            if (lineText[i] == '\'' && config.rustLifetimes) {
                keel::usize charEnd = 0u;
                if (TryMatchRustCharLiteral(lineText, i, charEnd)) {
                    emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(charEnd - i), SyntaxTokenKind::String});
                    i = charEnd;
                    continue;
                }
                if (i + 1u < len && config.IsIdentifierStart(lineText[i + 1u])) {
                    const keel::usize start = i;
                    i += 2u;
                    while (i < len && config.IsIdentifierChar(lineText[i])) ++i;
                    emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), SyntaxTokenKind::Type});
                    continue;
                }
                emit(SyntaxToken{keel::as<keel::u32>(i), 1u, SyntaxTokenKind::Punctuation});
                ++i;
                continue;
            }
            if (lineText[i] == '\'' && i > 0u && config.IsPostfixApostropheAfter(lineText[i - 1u])) {
                emit(SyntaxToken{keel::as<keel::u32>(i), 1u, SyntaxTokenKind::Punctuation});
                ++i;
                continue;
            }
            const char quote = lineText[i];
            const bool doubledSingleQuote = (quote == '\'' && config.transposeApostrophe);
            const keel::usize start = i++;
            while (i < len) {
                if (!doubledSingleQuote && quote != '`' && lineText[i] == '\\' && i + 1u < len) {
                    i += 2u;
                    continue;
                }
                if (lineText[i] == quote) {
                    if (doubledSingleQuote && i + 1u < len && lineText[i + 1u] == '\'') {
                        i += 2u;
                        continue;
                    }
                    ++i;
                    break;
                }
                ++i;
            }
            SyntaxTokenKind strKind = SyntaxTokenKind::String;
            if (config.highlightJsonKeys && quote == '"') {
                keel::usize look = i;
                while (look < len && (lineText[look] == ' ' || lineText[look] == '\t')) ++look;
                if (look < len && lineText[look] == ':') {
                    strKind = SyntaxTokenKind::Type;
                }
            }
            emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), strKind});
            continue;
        }

        // 5. CSS hex color literal (#rgb, #rrggbb, #rrggbbaa)
        if (config.allowHyphenInIdentifiers && config.highlightNumbers && lineText[i] == '#' && i + 3u < len) {
            keel::usize k = i + 1u;
            while (k < len && keel::is_ascii_hex_digit(lineText[k])) ++k;
            const keel::usize hexLen = k - (i + 1u);
            const bool hexBoundary = (k == len) || !config.IsIdentifierChar(lineText[k]);
            if (hexBoundary && (hexLen == 3u || hexLen == 4u || hexLen == 6u || hexLen == 8u)) {
                emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(k - i), SyntaxTokenKind::Number});
                i = k;
                continue;
            }
        }

        // 6. Numeric literal (including Verilog sized literals 8'hFF, C++ digit separators 1'000, CSS units 16px)
        if (config.highlightNumbers &&
            (keel::is_ascii_digit(lineText[i]) ||
             (lineText[i] == '.' && i + 1u < len && keel::is_ascii_digit(lineText[i + 1u])))) {
            const keel::usize start = i++;
            while (i < len && (keel::is_ascii_alnum(lineText[i]) || lineText[i] == '.' || lineText[i] == '_' ||
                               (!config.transposeApostrophe && lineText[i] == '\''))) {
                if (lineText[i] == '.' && !config.lineContinuation.empty() &&
                    config.lineContinuation[0u] == '.' &&
                    i + config.lineContinuation.size() <= len &&
                    lineText.substr(i, config.lineContinuation.size()) == config.lineContinuation) {
                    break;
                }
                ++i;
            }
            emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), SyntaxTokenKind::Number});
            continue;
        }

        // 7. System tasks / $-prefixed builtins (e.g. Verilog $display, PowerShell $PSScriptRoot)
        if (lineText[i] == '$' && !config.builtins.empty() && i + 1u < len && config.IsIdentifierStart(lineText[i + 1u])) {
            keel::usize k = i + 2u;
            while (k < len && config.IsIdentifierChar(lineText[k])) ++k;
            const keel::StringRef sysTok = lineText.substr(i, k - i);
            if (detail::ta_impl::ContainsToken(config.builtins, sysTok, ci)) {
                emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(k - i), SyntaxTokenKind::Function});
                i = k;
                continue;
            }
        }

        // 8. Identifier / keyword / type / builtin / unquoted key / function call (O(log K) on built-in tables!)
        if (config.IsIdentifierStart(lineText[i])) {
            const keel::usize start = i++;
            while (i < len && config.IsIdentifierChar(lineText[i])) {
                ++i;
            }
            const keel::StringRef word = lineText.substr(start, i - start);
            // Word-delimited line comment keyword (e.g. "REM ..." in Windows Batch/CMD)
            if (!config.lineCommentKeyword.empty() && word.size() == config.lineCommentKeyword.size()) {
                const bool isCmtKw = ci
                    ? keel::ascii_equals_ignore_case(word, config.lineCommentKeyword)
                    : (word == config.lineCommentKeyword);
                if (isCmtKw) {
                    keel::usize prevIdx = start;
                    while (prevIdx > 0u && (lineText[prevIdx - 1u] == ' ' || lineText[prevIdx - 1u] == '\t')) --prevIdx;
                    const bool atStmtStart = (prevIdx == 0u) || lineText[prevIdx - 1u] == '&' ||
                                             lineText[prevIdx - 1u] == '|' || lineText[prevIdx - 1u] == '(';
                    if (atStmtStart) {
                        emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(len - start), SyntaxTokenKind::Comment});
                        break;
                    }
                }
            }
            SyntaxTokenKind tokKind = SyntaxTokenKind::Identifier;
            if constexpr (ClassifyKeywords) {
                if (detail::ta_impl::ContainsToken(config.keywords, word, ci)) {
                    tokKind = SyntaxTokenKind::Keyword;
                } else if (detail::ta_impl::ContainsToken(config.types, word, ci)) {
                    tokKind = SyntaxTokenKind::Type;
                } else if (detail::ta_impl::ContainsToken(config.builtins, word, ci)) {
                    tokKind = SyntaxTokenKind::Function;
                } else {
                    keel::usize look = i;
                    while (look < len && (lineText[look] == ' ' || lineText[look] == '\t')) {
                        ++look;
                    }
                    if (config.highlightUnquotedKeys && look < len && lineText[look] == ':' &&
                        (look + 1u == len || lineText[look + 1u] == ' ' || lineText[look + 1u] == '\t')) {
                        tokKind = SyntaxTokenKind::Type;
                    } else if (config.highlightFunctions && look < len && lineText[look] == '(') {
                        tokKind = SyntaxTokenKind::Function;
                    }
                }
            }
            emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), tokKind});
            continue;
        }

        // 9. Structural delimiters (individual 1-byte tokens), exact line-continuation markers & contiguous operator runs
        if (IsStructuralDelimiter(lineText[i])) {
            emit(SyntaxToken{keel::as<keel::u32>(i), 1u, SyntaxTokenKind::Punctuation});
            ++i;
            continue;
        }
        if (!config.lineContinuation.empty() &&
            i + config.lineContinuation.size() <= len &&
            lineText.substr(i, config.lineContinuation.size()) == config.lineContinuation) {
            const keel::usize contLen = config.lineContinuation.size();
            emit(SyntaxToken{keel::as<keel::u32>(i), keel::as<keel::u32>(contLen), SyntaxTokenKind::Punctuation});
            i += contLen;
            continue;
        }

        const keel::usize start = i++;
        while (i < len &&
               lineText[i] != ' ' && lineText[i] != '\t' &&
               !IsStructuralDelimiter(lineText[i]) &&
               lineText[i] != '"' &&
               !(lineText[i] == '\'' && config.singleQuoteStrings) &&
               !(lineText[i] == '`' && config.backtickStrings) &&
               !(lineText[i] == '#' && config.allowHyphenInIdentifiers) &&
               !(lineText[i] == '$' && !config.builtins.empty()) &&
               !config.IsIdentifierStart(lineText[i]) &&
               !keel::is_ascii_digit(lineText[i])) {
            if (!config.blockCommentStart.empty() &&
                i + config.blockCommentStart.size() <= len &&
                lineText.substr(i, config.blockCommentStart.size()) == config.blockCommentStart) {
                break;
            }
            if (!config.lineComment.empty() &&
                i + config.lineComment.size() <= len &&
                lineText.substr(i, config.lineComment.size()) == config.lineComment) {
                break;
            }
            if (!config.lineContinuation.empty() &&
                i + config.lineContinuation.size() <= len &&
                lineText.substr(i, config.lineContinuation.size()) == config.lineContinuation) {
                break;
            }
            ++i;
        }
        emit(SyntaxToken{keel::as<keel::u32>(start), keel::as<keel::u32>(i - start), SyntaxTokenKind::Punctuation});
    }
}

void AdvanceBlockCommentStateOnLine(
    keel::StringRef ls,
    const SyntaxConfig& cfg,
    bool& inBlockComment
) noexcept {
    if (ls.empty() || ls.size() > detail::ta_impl::kMaxSyntaxLineBytes) return;
    if (cfg.blockCommentStart.empty() || cfg.blockCommentEnd.empty()) return;
    if (!inBlockComment && ls.find(cfg.blockCommentStart) == keel::StringRef::npos) return;
    TokenizeLineInto<false>(ls, cfg, &inBlockComment, [](SyntaxToken) noexcept {});
}

[[nodiscard]] Color MapSyntaxTokenColor(
    SyntaxTokenKind kind,
    const SyntaxConfig& cfg,
    const SyntaxPalette& pal
) noexcept {
    switch (kind) {
        case SyntaxTokenKind::Keyword:      return pal.keyword;
        case SyntaxTokenKind::Type:         return pal.type;
        case SyntaxTokenKind::Function:     return pal.function;
        case SyntaxTokenKind::String:       return pal.string;
        case SyntaxTokenKind::Number:       return pal.number;
        case SyntaxTokenKind::Comment:      return pal.comment;
        case SyntaxTokenKind::Preprocessor: return pal.preprocessor;
        case SyntaxTokenKind::Punctuation:  return cfg.highlightPunctuation ? pal.punctuation : pal.identifier;
        case SyntaxTokenKind::Whitespace:
        case SyntaxTokenKind::PlainText:
        case SyntaxTokenKind::Identifier:
        default:                            return pal.identifier;
    }
}

} // namespace

namespace detail::ta_impl {

bool ContainsToken(keel::ArrayRef<keel::StringRef> list, keel::StringRef token, bool caseInsensitive) noexcept {
    if (list.empty() || token.empty()) return false;
    if (!caseInsensitive) {
        if (IsBuiltInSortedTokenList(list)) {
            return BinarySearchSortedTokens(list, token);
        }
        const keel::usize tokLen = token.size();
        for (keel::StringRef item : list) {
            if (item.size() == tokLen && item == token) return true;
        }
        return false;
    }

    if (token.size() > 64u) return false;
    keel::SmallString<64> lower;
    lower.reserve(token.size());
    for (char c : token) {
        lower.push_back(ToLowerAscii(c));
    }
    const keel::StringRef lowerRef = lower.as_ref();
    if (IsBuiltInSortedTokenList(list)) {
        return BinarySearchSortedTokens(list, lowerRef);
    }
    const keel::usize tokLen = lowerRef.size();
    for (keel::StringRef item : list) {
        if (item.size() != tokLen) continue;
        bool eq = true;
        for (keel::usize k = 0u; k < tokLen; ++k) {
            if (ToLowerAscii(item[k]) != lowerRef[k]) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

void InvalidateLexerCheckpointsFromLine(TextAreaState& state, keel::usize dirtyLine) noexcept {
    // Checkpoint index `cp` stores state entering line `cp * kLexerCheckpointStride`.
    // Any edit on `dirtyLine` can change the state entering `(dirtyLine / stride + 1) * stride` and beyond.
    const keel::usize keepValid = (dirtyLine / kLexerCheckpointStride) + 1u;
    if (state.lexerValidCheckpoints > keepValid) {
        state.lexerValidCheckpoints = keepValid;
    }
}

bool ResolveBlockCommentStateAtLine(
    const TextSourceView& source,
    const SyntaxConfig& cfg,
    keel::usize targetLine,
    keel::u64 docKey,
    TextAreaState* state
) {
    if (!cfg.enabled || cfg.blockCommentStart.empty() || cfg.blockCommentEnd.empty() || targetLine == 0u) {
        return false;
    }

    const keel::usize totalLines = source.LineCount();
    if (targetLine >= totalLines) {
        targetLine = totalLines - 1u;
    }

    // Fallback (stateless Render without TextAreaState): scan up to 250 lines back.
    if (!state) {
        bool inBlock = false;
        const keel::usize scanStart = (targetLine > 250u) ? (targetLine - 250u) : 0u;
        keel::String scratch;
        for (keel::usize li = scanStart; li < targetLine; ++li) {
            const TextLineRange lr = source.LineByteRange(li);
            if (lr.contentBytes == 0u || lr.contentBytes > kMaxSyntaxLineBytes) continue;
            AdvanceBlockCommentStateOnLine(source.ReadSliceRef(lr.startByte, lr.contentBytes, scratch), cfg, inBlock);
        }
        return inBlock;
    }

    const keel::u64 cfgKey = keel::hash_args(
        cfg.blockCommentStart,
        cfg.blockCommentEnd,
        cfg.lineComment,
        cfg.highlightStrings,
        cfg.transposeApostrophe,
        cfg.singleQuoteStrings,
        cfg.backtickStrings,
        cfg.rustLifetimes,
        cfg.highlightMarkupTags
    );
    const keel::usize totalCheckpoints = (totalLines + kLexerCheckpointStride - 1u) / kLexerCheckpointStride;

    if (state->cachedLexerConfigKey != cfgKey || state->lexerCheckpoints.empty()) {
        state->cachedLexerConfigKey = cfgKey;
        state->cachedLexerDocKey = docKey;
        state->lexerCheckpoints.resize(keel::max<keel::usize>(1u, totalCheckpoints));
        state->lexerCheckpoints[0] = 0u; // Line 0 always starts outside block comments
        state->lexerValidCheckpoints = 1u;
    } else if (state->lexerCheckpoints.size() < totalCheckpoints) {
        state->lexerCheckpoints.resize(totalCheckpoints);
    }

    if (state->cachedLexerDocKey != docKey) {
        // For flat buffers (non-TextDocument), invalidate back to checkpoint 1 on external doc change.
        // For TextDocument, incremental invalidation is already done via delta replay in RunTextAreaCore!
        if (!source.IsDocument()) {
            state->lexerValidCheckpoints = 1u;
        }
        state->cachedLexerDocKey = docKey;
    }

    const keel::usize reqCp = targetLine / kLexerCheckpointStride;
    if (reqCp >= state->lexerCheckpoints.size()) {
        state->lexerCheckpoints.resize(reqCp + 1u);
    }

    // Lazily advance valid checkpoints up to reqCp in a single zero-copy streaming pass!
    if (reqCp >= state->lexerValidCheckpoints) {
        const keel::usize startCp = (state->lexerValidCheckpoints > 0u) ? (state->lexerValidCheckpoints - 1u) : 0u;
        const keel::usize startLine = startCp * kLexerCheckpointStride;
        const keel::usize endLine = reqCp * kLexerCheckpointStride;
        bool inBlock = (state->lexerCheckpoints[startCp] != 0u);

        const keel::usize byteStart = source.LineByteRange(startLine).startByte;
        const keel::usize byteEnd = source.LineByteRange(endLine).startByte;

        keel::String lineAccum;
        keel::usize curLine = startLine;
        bool lineOverflowed = false;

        auto commitLine = [&](keel::StringRef lineView) {
            if (!lineOverflowed) {
                if (!lineView.empty() && lineView.back() == '\r') {
                    lineView.remove_suffix(1u);
                }
                AdvanceBlockCommentStateOnLine(lineView, cfg, inBlock);
            }
            ++curLine;
            if ((curLine % kLexerCheckpointStride) == 0u) {
                const keel::usize cpIdx = curLine / kLexerCheckpointStride;
                if (cpIdx < state->lexerCheckpoints.size()) {
                    state->lexerCheckpoints[cpIdx] = inBlock ? 1u : 0u;
                }
            }
            lineAccum.clear();
            lineOverflowed = false;
        };

        if (byteEnd > byteStart) {
            source.ForEachChunkInRange(byteStart, byteEnd - byteStart, [&](keel::StringRef chunk) -> bool {
                keel::usize pos = 0u;
                const keel::usize n = chunk.size();
                while (pos < n && curLine < endLine) {
                    const keel::usize nl = chunk.find('\n', pos);
                    if (nl == keel::StringRef::npos) {
                        const keel::usize rem = n - pos;
                        if (!lineOverflowed) {
                            if (lineAccum.size() + rem <= kMaxSyntaxLineBytes) {
                                lineAccum.append(chunk.substr(pos, rem));
                            } else {
                                lineOverflowed = true;
                                lineAccum.clear();
                            }
                        }
                        break;
                    }
                    const keel::usize segLen = nl - pos;
                    if (lineAccum.empty() && !lineOverflowed) {
                        // Zero-copy fast path: entire line lies inside this chunk!
                        if (segLen <= kMaxSyntaxLineBytes) {
                            commitLine(chunk.substr(pos, segLen));
                        } else {
                            lineOverflowed = true;
                            commitLine({});
                        }
                    } else {
                        if (!lineOverflowed) {
                            if (lineAccum.size() + segLen <= kMaxSyntaxLineBytes) {
                                lineAccum.append(chunk.substr(pos, segLen));
                            } else {
                                lineOverflowed = true;
                                lineAccum.clear();
                            }
                        }
                        commitLine(lineAccum.as_ref());
                    }
                    pos = nl + 1u;
                }
                return curLine < endLine;
            });
        }
        state->lexerValidCheckpoints = reqCp + 1u;
    }

    // Start from exact checkpoint at reqCp * 256 and scan remaining < 256 lines (< 20 us!).
    bool inBlock = (state->lexerCheckpoints[reqCp] != 0u);
    const keel::usize cpLine = reqCp * kLexerCheckpointStride;
    keel::String tailScratch;
    for (keel::usize li = cpLine; li < targetLine; ++li) {
        const TextLineRange lr = source.LineByteRange(li);
        if (lr.contentBytes == 0u || lr.contentBytes > kMaxSyntaxLineBytes) continue;
        AdvanceBlockCommentStateOnLine(source.ReadSliceRef(lr.startByte, lr.contentBytes, tailScratch), cfg, inBlock);
    }
    return inBlock;
}

} // namespace detail::ta_impl

using namespace detail::ta_impl;

void SyntaxConfig::TokenizeLine(
    keel::StringRef lineText,
    keel::Array<SyntaxToken>& outTokens,
    keel::ValueSink<bool> inOutBlockComment
) const {
    outTokens.clear();
    TokenizeLineInto(lineText, *this, inOutBlockComment.ptr(), [&](SyntaxToken tok) {
        outTokens.push_back(tok);
    });
}

keel::usize SyntaxConfig::FindCodeEndOffset(
    keel::StringRef lineText,
    bool inBlockCommentEnteringLine
) const noexcept {
    while (!lineText.empty() && lineText.back() == '\r') {
        lineText.remove_suffix(1u);
    }
    if (lineText.empty()) {
        return 0u;
    }
    if (!enabled) {
        keel::usize end = lineText.size();
        while (end > 0u && (lineText[end - 1u] == ' ' || lineText[end - 1u] == '\t')) {
            --end;
        }
        return end;
    }
    bool inBlk = inBlockCommentEnteringLine;
    keel::usize codeEnd = 0u;
    TokenizeLineInto<false>(lineText, *this, &inBlk, [&](SyntaxToken tok) noexcept {
        if (tok.kind != SyntaxTokenKind::Whitespace && tok.kind != SyntaxTokenKind::Comment) {
            codeEnd = tok.EndCol();
        }
    });
    return codeEnd;
}

bool SyntaxConfig::IsIncompleteMultiline(keel::StringRef code) const noexcept {
    if (code.empty()) {
        return false;
    }

    auto trimTrailingWs = [](keel::StringRef s) noexcept -> keel::StringRef {
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
            s.remove_suffix(1u);
        }
        return s;
    };

    if (!enabled) {
        if (lineContinuation.empty()) {
            return false;
        }
        keel::usize lastLineStart = 0u;
        const keel::usize lastNl = code.rfind('\n');
        if (lastNl != keel::StringRef::npos) {
            lastLineStart = lastNl + 1u;
        }
        const keel::StringRef lastLine = trimTrailingWs(code.substr(lastLineStart));
        return lastLine.size() >= lineContinuation.size() &&
               lastLine.substr(lastLine.size() - lineContinuation.size()) == lineContinuation;
    }

    bool inBlockComment = false;
    keel::i32 bracketDepth = 0;
    keel::i32 blockDepth = 0;
    bool lastLineContinues = false;
    const bool ci = caseInsensitiveKeywords;

    auto processLine = [&](keel::StringRef line) noexcept {
        while (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1u);
        }
        lastLineContinues = false;
        if (line.empty()) {
            return;
        }
        if (line.size() > kMaxSyntaxLineBytes) {
            return;
        }

        bool prevWasDot = false;
        bool sawToEolContinuation = false;
        SyntaxToken lastNonWsTok{};
        bool hasLastNonWsTok = false;

        TokenizeLineInto<false>(line, *this, &inBlockComment, [&](SyntaxToken tok) noexcept {
            if (tok.length == 0u || tok.kind == SyntaxTokenKind::Whitespace) {
                return;
            }
            const keel::StringRef text = line.substr(tok.startCol, tok.length);
            lastNonWsTok = tok;
            hasLastNonWsTok = true;

            if (tok.kind == SyntaxTokenKind::Comment) {
                return;
            }

            if (tok.kind == SyntaxTokenKind::Punctuation) {
                if (!lineContinuation.empty() && lineContinuationToEol && text == lineContinuation) {
                    sawToEolContinuation = true;
                    prevWasDot = false;
                    return;
                }
                if (tok.length == 1u) {
                    const char ch = text[0u];
                    if (ch == '(' || ch == '[' || ch == '{') {
                        ++bracketDepth;
                    } else if (ch == ')' || ch == ']' || ch == '}') {
                        if (bracketDepth > 0) {
                            --bracketDepth;
                        }
                    }
                }
                prevWasDot = (!text.empty() && text.back() == '.');
                return;
            }

            if (tok.kind == SyntaxTokenKind::Identifier) {
                if (bracketDepth == 0 && !prevWasDot) {
                    if (!foldOpenKeywords.empty() && detail::ta_impl::ContainsToken(foldOpenKeywords, text, ci)) {
                        const bool nestedOnly = !nestedFoldOpenKeywords.empty() &&
                                                detail::ta_impl::ContainsToken(nestedFoldOpenKeywords, text, ci);
                        if (!nestedOnly || blockDepth > 0) {
                            ++blockDepth;
                        }
                    } else if (!foldCloseKeywords.empty() && detail::ta_impl::ContainsToken(foldCloseKeywords, text, ci)) {
                        if (blockDepth > 0) {
                            --blockDepth;
                        }
                    }
                }
                prevWasDot = false;
                return;
            }

            prevWasDot = false;
        });

        if (sawToEolContinuation) {
            lastLineContinues = true;
        } else if (!lineContinuation.empty() && !lineContinuationToEol && hasLastNonWsTok) {
            if (lastNonWsTok.kind == SyntaxTokenKind::Punctuation) {
                const keel::StringRef text = line.substr(lastNonWsTok.startCol, lastNonWsTok.length);
                if (text == lineContinuation) {
                    lastLineContinues = true;
                }
            } else if (lastNonWsTok.kind == SyntaxTokenKind::Preprocessor) {
                const keel::StringRef text = trimTrailingWs(line.substr(lastNonWsTok.startCol, lastNonWsTok.length));
                if (text.size() >= lineContinuation.size() &&
                    text.substr(text.size() - lineContinuation.size()) == lineContinuation) {
                    lastLineContinues = true;
                }
            }
        }
    };

    keel::usize start = 0u;
    for (keel::usize i = 0u; i < code.size(); ++i) {
        if (code[i] == '\n') {
            processLine(code.substr(start, i - start));
            start = i + 1u;
        }
    }
    processLine(code.substr(start));

    return inBlockComment || bracketDepth > 0 || blockDepth > 0 || lastLineContinues;
}

keel::Utf8ByteRange SyntaxConfig::TokenBoundsAt(
    keel::StringRef lineText,
    keel::usize byteCol,
    bool inBlockCommentEnteringLine
) const noexcept {
    while (!lineText.empty() && lineText.back() == '\r') {
        lineText.remove_suffix(1u);
    }
    if (lineText.empty()) {
        return {0u, 0u};
    }
    if (!enabled) {
        return keel::utf8_word_bounds_at(lineText, byteCol);
    }
    const keel::usize pos = keel::utf8_clamp_boundary(lineText, byteCol);
    if (pos >= lineText.size()) {
        return {lineText.size(), lineText.size()};
    }
    bool inBlk = inBlockCommentEnteringLine;
    keel::Optional<keel::Utf8ByteRange> found{};
    bool advancePastWhitespace = false;
    TokenizeLineInto<false>(lineText, *this, &inBlk, [&](SyntaxToken tok) noexcept {
        if (found.has_value() || tok.length == 0u) {
            return;
        }
        const keel::usize ts = tok.startCol;
        const keel::usize te = tok.EndCol();
        if (advancePastWhitespace) {
            if (tok.kind != SyntaxTokenKind::Whitespace && tok.kind != SyntaxTokenKind::Comment) {
                found = keel::Utf8ByteRange{ts, te};
            }
            return;
        }
        if (pos >= ts && pos < te) {
            if (tok.kind == SyntaxTokenKind::Whitespace) {
                advancePastWhitespace = true;
            } else {
                found = keel::Utf8ByteRange{ts, te};
            }
        }
    });
    if (found.has_value()) {
        return *found;
    }
    const keel::usize nextPos = keel::utf8_next_boundary(lineText, pos);
    return {pos, nextPos};
}

void SyntaxConfig::HighlightLine(
    keel::StringRef lineText,
    keel::usize /*lineIndex*/,
    keel::Array<TextSpan>& outSpans,
    const UiTheme& theme,
    keel::Optional<const SyntaxPalette&> paletteOverride,
    keel::ValueSink<bool> inOutBlockComment
) const {
    outSpans.clear();
    if (lineText.empty()) return;

    const SyntaxPalette& pal = paletteOverride.has_value()
        ? *paletteOverride
        : (palette.has_value() ? *palette : theme.syntax);

    SyntaxTokenKind prevKind = SyntaxTokenKind::PlainText;
    bool hasPrev = false;
    TokenizeLineInto(lineText, *this, inOutBlockComment.ptr(), [&](SyntaxToken tok) {
        if (tok.length == 0u) return;
        const Color col = MapSyntaxTokenColor(tok.kind, *this, pal);
        if (hasPrev &&
            prevKind == SyntaxTokenKind::Punctuation &&
            tok.kind == SyntaxTokenKind::Punctuation &&
            !outSpans.empty() &&
            outSpans.back().startCol + outSpans.back().length == tok.startCol &&
            outSpans.back().color == col) {
            outSpans.back().length += tok.length;
            return;
        }
        outSpans.push_back({tok.startCol, tok.length, col});
        prevKind = tok.kind;
        hasPrev = true;
    });
}

void CppSyntaxHighlighter(
    keel::StringRef lineText,
    keel::usize lineIndex,
    keel::Array<TextSpan>& outSpans,
    const UiTheme& theme
) {
    SyntaxConfig::Cpp().HighlightLine(lineText, lineIndex, outSpans, theme);
}

} // namespace guikit
