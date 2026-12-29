#include "guikit/views/console.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/display/text.hpp"
#include "guikit/engine/anchored_overlay.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/layout/row.hpp"

#include "guikit/backend/i_canvas.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/overlays/context_menu.hpp"
#include "guikit/style/field_frame.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/small_array.h"
#include "keel/utf8.h"

namespace guikit {

namespace {

inline constexpr keel::usize kWidestSampleCount = 12u;
inline constexpr keel::usize kMaxVisibleCompletions = 8u;

[[nodiscard]] Padding ResolveConsolePadding(
    const ConsoleOptions& opts,
    UiSize size,
    const UiTheme& theme
) noexcept {
    if (opts.padding.has_value()) {
        return *opts.padding;
    }
    const ComponentMetrics cm = theme.GetMetrics(size);
    const keel::f32 px = keel::max(6.0f, keel::round(cm.paddingX * 0.85f));
    const keel::f32 py = keel::max(4.0f, keel::round(cm.lineGap + 3.0f));
    return Padding::Symmetric(px, py);
}

[[nodiscard]] keel::usize ClampUtf8Pos(keel::StringRef s, keel::usize pos) noexcept {
    return keel::utf8_clamp_boundary(s, pos);
}

[[nodiscard]] keel::usize PrevUtf8Pos(keel::StringRef s, keel::usize pos) noexcept {
    return keel::utf8_prev_boundary(s, pos);
}

[[nodiscard]] keel::usize NextUtf8Pos(keel::StringRef s, keel::usize pos) noexcept {
    return keel::utf8_next_boundary(s, pos);
}

[[nodiscard]] bool IsConsoleWordChar(char ch) noexcept {
    return keel::is_ascii_alnum(ch) || ch == '_' || keel::as<keel::u8>(ch) >= keel::u8(0x80u);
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

[[nodiscard]] bool StartsWithIgnoreCase(keel::StringRef hay, keel::StringRef needle) noexcept {
    return keel::ascii_starts_with_ignore_case(hay, needle);
}

[[nodiscard]] keel::usize FindIgnoreCase(keel::StringRef hay, keel::StringRef needle, keel::usize fromPos) noexcept {
    if (needle.empty()) {
        return keel::StringRef::npos;
    }
    return keel::utf8_find_case_insensitive(hay, needle, fromPos);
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
    return keel::as<keel::f32>(keel::utf8_codepoint_count(text)) * fontSize * kMonospaceCharAdvanceRatio;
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
    return keel::as<keel::f32>(keel::utf8_codepoint_count(text)) * fontSize * kDefaultCharAdvanceRatio;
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

void DrawSpannedSlice(
    ICanvas& canvas,
    keel::StringRef fullText,
    keel::usize sliceStart,
    keel::usize sliceLen,
    keel::f32 startX,
    keel::f32 y,
    keel::f32 lineHeight,
    keel::f32 fontSize,
    keel::ArrayRef<TextSpan> spans,
    const UiTheme& theme,
    Color surfaceBg,
    Color fallbackColor
) {
    if (fullText.empty() || sliceLen == 0u || sliceStart >= fullText.size()) return;
    const keel::usize sliceEnd = keel::min(fullText.size(), sliceStart + sliceLen);
    const keel::StringRef visibleSlice = fullText.substr(sliceStart, sliceEnd - sliceStart);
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
        const keel::StringRef seg = fullText.substr(segStart, segLen);
        const keel::f32 x = startX + MeasureMonoWidth(&canvas, fullText.substr(sliceStart, segStart - sliceStart), fontSize);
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
        const keel::usize spStart = keel::min<keel::usize>(sp.startCol, fullText.size());
        const keel::usize spEnd = keel::min<keel::usize>(spStart + sp.length, fullText.size());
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

void PopulateCommandSpans(
    keel::StringRef fullCode,
    keel::usize lineIdx,
    const ConsoleOptions& opts,
    const UiTheme& theme,
    keel::Array<TextSpan>& outSpans,
    keel::ValueSink<bool> inOutBlockComment = {}
) {
    outSpans.clear();
    if (fullCode.empty()) return;
    if (opts.syntaxHighlighter != nullptr) {
        opts.syntaxHighlighter(fullCode, lineIdx, outSpans, theme);
    } else if (opts.syntax.enabled) {
        const keel::Optional<const SyntaxPalette&> palOverride = opts.syntaxPalette.has_value()
            ? keel::Optional<const SyntaxPalette&>(*opts.syntaxPalette)
            : keel::kNullOpt;
        opts.syntax.HighlightLine(fullCode, lineIdx, outSpans, theme, palOverride, inOutBlockComment);
    }
}

[[nodiscard]] keel::usize CountUtf8Codepoints(keel::StringRef s) noexcept {
    keel::usize count = 0u;
    for (keel::usize i = 0u; i < s.size(); ++i) {
        if ((keel::as<keel::u8>(s[i]) & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

[[nodiscard]] keel::String ResolvePromptLinePrefix(
    keel::StringRef livePrompt,
    keel::StringRef continuationPrompt,
    keel::usize promptSubLine
) {
    if (promptSubLine == 0u) {
        return keel::String::from(livePrompt);
    }
    if (!continuationPrompt.empty()) {
        return keel::String::from(continuationPrompt);
    }
    const keel::usize cols = CountUtf8Codepoints(livePrompt);
    keel::String pad;
    pad.reserve(cols);
    for (keel::usize i = 0u; i < cols; ++i) {
        pad.push_back(' ');
    }
    return pad;
}

[[nodiscard]] keel::usize PromptLinePrefixBytes(
    keel::StringRef livePrompt,
    keel::StringRef continuationPrompt,
    keel::usize promptSubLine
) noexcept {
    if (promptSubLine == 0u) {
        return livePrompt.size();
    }
    if (!continuationPrompt.empty()) {
        return continuationPrompt.size();
    }
    return CountUtf8Codepoints(livePrompt);
}

[[nodiscard]] bool IsConsoleInputComplete(const ConsoleOptions& opts, keel::StringRef code) {
    if (opts.isInputComplete) {
        return opts.isInputComplete(code);
    }
    return !opts.syntax.IsIncompleteMultiline(code);
}

[[nodiscard]] keel::ArrayRef<TextSpan> ResolveOutputSpans(
    const ConsoleLine& ln,
    keel::usize lineIdx,
    const ConsoleOptions& opts,
    const UiTheme& theme,
    keel::Array<TextSpan>& scratchSpans
) {
    if (!ln.spans.empty()) {
        return ln.spans.as_ref();
    }
    scratchSpans.clear();
    if (opts.outputHighlighter != nullptr && !ln.text.empty()) {
        opts.outputHighlighter(ln.text.as_ref(), lineIdx, scratchSpans, theme);
        return scratchSpans.as_ref();
    }
    return {};
}

struct ConsoleSourceLocMatch {
    keel::usize startCol{0u};
    keel::usize length{0u};
    keel::StringRef file{};
    keel::u32 line{0u};
    keel::u32 column{0u};
    keel::StringRef tooltip{};
    bool autoTooltip{false};
};

[[nodiscard]] bool IsConsolePathChar(char ch) noexcept {
    return keel::is_ascii_alnum(ch) ||
           keel::as<keel::u8>(ch) >= 0x80u ||
           ch == '_' || ch == '.' || ch == '/' || ch == '\\' || ch == '-';
}

[[nodiscard]] bool IsAsciiAlpha(char ch) noexcept {
    return keel::is_ascii_alpha(ch);
}

[[nodiscard]] bool IsAsciiDigit(char ch) noexcept {
    return keel::is_ascii_digit(ch);
}

[[nodiscard]] bool StartsWithConsoleIgnoreCase(keel::StringRef s, keel::StringRef prefix) noexcept {
    return keel::ascii_starts_with_ignore_case(s, prefix);
}

/// Scans `lineText` for `path/file.ext:line[:col]`, `path/file.ext(line[,col])`,
/// or `path/file.ext (line N[, column M])` containing `probeCol`.
[[nodiscard]] bool FindSourceLocationAtCol(
    keel::StringRef lineText,
    keel::usize probeCol,
    ConsoleSourceLocMatch& outMatch
) noexcept {
    if (lineText.size() < 5u || probeCol > lineText.size()) {
        return false;
    }

    for (keel::usize sep = 2u; sep + 1u < lineText.size(); ++sep) {
        const char sc = lineText[sep];
        bool isParenLineKeyword = false;
        keel::usize openParenPos = sep;
        if (sc == '(' && sep + 6u < lineText.size() &&
            StartsWithConsoleIgnoreCase(lineText.substr(sep + 1u), "line ") &&
            IsAsciiDigit(lineText[sep + 6u])) {
            isParenLineKeyword = true;
            openParenPos = sep;
        } else if (sc == ' ' && sep + 7u < lineText.size() &&
                   lineText[sep + 1u] == '(' &&
                   StartsWithConsoleIgnoreCase(lineText.substr(sep + 2u), "line ") &&
                   IsAsciiDigit(lineText[sep + 7u])) {
            isParenLineKeyword = true;
            openParenPos = sep + 1u;
        }

        if (!isParenLineKeyword) {
            if (sc != ':' && sc != '(') {
                continue;
            }
            // Skip Windows drive colon `C:\` / `C:/` and URL `://`
            if (sc == ':') {
                if (sep + 1u < lineText.size() && (lineText[sep + 1u] == '/' || lineText[sep + 1u] == '\\')) {
                    continue;
                }
            }
            if (!IsAsciiDigit(lineText[sep + 1u])) {
                continue;
            }
        }

        // Walk backward to locate file path start (allowing optional leading `X:\` or `X:/`)
        keel::usize pathStart = sep;
        while (pathStart > 0u) {
            const char prev = lineText[pathStart - 1u];
            if (IsConsolePathChar(prev)) {
                --pathStart;
                continue;
            }
            if (prev == ':' && pathStart >= 2u && IsAsciiAlpha(lineText[pathStart - 2u]) &&
                (lineText[pathStart] == '/' || lineText[pathStart] == '\\')) {
                pathStart -= 2u;
                continue;
            }
            break;
        }
        if (sep <= pathStart + 2u) {
            continue;
        }

        const keel::StringRef filePart = lineText.substr(pathStart, sep - pathStart);
        // Require a real file extension `.ext` starting with an ASCII letter (`1..8` chars)
        const keel::usize lastDot = filePart.rfind('.');
        const keel::usize lastSlash = filePart.rfind('/');
        const keel::usize lastBack = filePart.rfind('\\');
        const keel::usize lastDir = (lastSlash == keel::StringRef::npos)
            ? lastBack
            : ((lastBack == keel::StringRef::npos) ? lastSlash : keel::max(lastSlash, lastBack));
        if (lastDot == keel::StringRef::npos || lastDot == 0u ||
            (lastDir != keel::StringRef::npos && lastDot <= lastDir + 1u)) {
            continue;
        }
        const keel::StringRef ext = filePart.substr(lastDot + 1u);
        if (ext.empty() || ext.size() > 8u || !IsAsciiAlpha(ext[0u])) {
            continue;
        }

        // Parse 1-based line number (and optional `:col`, `,col`, or `, column M`)
        keel::usize p = isParenLineKeyword ? (openParenPos + 6u) : (sep + 1u);
        keel::u64 lnVal = 0u;
        keel::usize lnDigits = 0u;
        while (p < lineText.size() && IsAsciiDigit(lineText[p]) && lnDigits < 8u) {
            lnVal = lnVal * 10u + keel::as<keel::u64>(lineText[p] - '0');
            ++p;
            ++lnDigits;
        }
        if (lnDigits == 0u || lnVal == 0u || lnVal > 9999999u) {
            continue;
        }

        keel::u64 colVal = 0u;
        if (isParenLineKeyword) {
            while (p < lineText.size() && lineText[p] == ' ') {
                ++p;
            }
            if (p < lineText.size() && lineText[p] == ',') {
                ++p;
                while (p < lineText.size() && lineText[p] == ' ') {
                    ++p;
                }
                if (StartsWithConsoleIgnoreCase(lineText.substr(p), "column ")) {
                    p += 7u;
                } else if (StartsWithConsoleIgnoreCase(lineText.substr(p), "col ")) {
                    p += 4u;
                }
                while (p < lineText.size() && lineText[p] == ' ') {
                    ++p;
                }
                keel::usize colDigits = 0u;
                while (p < lineText.size() && IsAsciiDigit(lineText[p]) && colDigits < 6u) {
                    colVal = colVal * 10u + keel::as<keel::u64>(lineText[p] - '0');
                    ++p;
                    ++colDigits;
                }
                if (colDigits == 0u) {
                    continue;
                }
            }
            while (p < lineText.size() && lineText[p] == ' ') {
                ++p;
            }
            if (p >= lineText.size() || lineText[p] != ')') {
                continue;
            }
            ++p; // include closing `)`
        } else if (sc == ':' && p + 1u < lineText.size() && lineText[p] == ':' && IsAsciiDigit(lineText[p + 1u])) {
            ++p;
            keel::usize colDigits = 0u;
            while (p < lineText.size() && IsAsciiDigit(lineText[p]) && colDigits < 6u) {
                colVal = colVal * 10u + keel::as<keel::u64>(lineText[p] - '0');
                ++p;
                ++colDigits;
            }
        } else if (sc == '(') {
            if (p + 1u < lineText.size() && lineText[p] == ',' && IsAsciiDigit(lineText[p + 1u])) {
                ++p;
                keel::usize colDigits = 0u;
                while (p < lineText.size() && IsAsciiDigit(lineText[p]) && colDigits < 6u) {
                    colVal = colVal * 10u + keel::as<keel::u64>(lineText[p] - '0');
                    ++p;
                    ++colDigits;
                }
            }
            if (p >= lineText.size() || lineText[p] != ')') {
                continue;
            }
            ++p; // include closing `)`
        }

        if (probeCol >= pathStart && probeCol <= p) {
            outMatch.startCol = pathStart;
            outMatch.length = p - pathStart;
            outMatch.file = filePart;
            outMatch.line = keel::as<keel::u32>(lnVal);
            outMatch.column = keel::as<keel::u32>(colVal);
            outMatch.tooltip = {};
            outMatch.autoTooltip = false;
            return true;
        }
    }
    return false;
}

void ResetConsoleLineSlot(ConsoleLine& slot) noexcept {
    slot.text.clear();
    slot.prompt.clear();
    slot.prefix.clear();
    slot.spans.clear();
    slot.locations.clear();
    slot.kind = ConsoleEntryKind::Output;
    slot.promptVariant = UiVariant::Primary;
    slot.groupId = 0u;
    slot.openStream = false;
}

[[nodiscard]] Color ResolveAnsiColor8(keel::u32 idx, bool bright) noexcept {
    static constexpr Color kStd[8] = {
        Color(30, 41, 59),    // 30 Black / Slate-800
        Color(239, 68, 68),   // 31 Red
        Color(16, 185, 129),  // 32 Green
        Color(245, 158, 11),  // 33 Yellow / Amber
        Color(59, 130, 246),  // 34 Blue
        Color(168, 85, 247),  // 35 Magenta / Purple
        Color(6, 182, 212),   // 36 Cyan
        Color(226, 232, 240)  // 37 White / Slate-200
    };
    static constexpr Color kBright[8] = {
        Color(100, 116, 139), // 90 Bright Black / Gray
        Color(248, 113, 113), // 91 Bright Red
        Color(52, 211, 153),  // 92 Bright Green
        Color(251, 191, 36),  // 93 Bright Yellow
        Color(96, 165, 250),  // 94 Bright Blue
        Color(192, 132, 252), // 95 Bright Magenta
        Color(34, 211, 238),  // 96 Bright Cyan
        Color(248, 250, 252)  // 97 Bright White
    };
    const keel::u32 c = idx & 7u;
    return bright ? kBright[c] : kStd[c];
}

[[nodiscard]] Color ResolveAnsi256Color(keel::u32 n) noexcept {
    if (n < 8u) return ResolveAnsiColor8(n, false);
    if (n < 16u) return ResolveAnsiColor8(n - 8u, true);
    if (n < 232u) {
        static constexpr keel::u8 kCube[6] = {0u, 95u, 135u, 175u, 215u, 255u};
        const keel::u32 idx = n - 16u;
        const keel::u32 r = idx / 36u;
        const keel::u32 g = (idx / 6u) % 6u;
        const keel::u32 b = idx % 6u;
        return Color(kCube[r], kCube[g], kCube[b]);
    }
    const keel::u8 v = keel::as<keel::u8>(keel::min<keel::u32>(255u, 8u + (n - 232u) * 10u));
    return Color(v, v, v);
}

void ApplyAnsiSgrParams(
    keel::StringRef params,
    bool& ioHasColor,
    Color& ioColor,
    bool& ioBold,
    bool& ioDim
) noexcept {
    if (params.empty()) {
        ioHasColor = false;
        ioBold = false;
        ioDim = false;
        return;
    }

    keel::SmallArray<keel::u32, 12> codes;
    keel::usize i = 0u;
    while (i <= params.size()) {
        keel::u32 val = 0u;
        bool anyDigit = false;
        while (i < params.size() && params[i] != ';' && params[i] != ':') {
            if (params[i] >= '0' && params[i] <= '9') {
                val = val * 10u + keel::as<keel::u32>(params[i] - '0');
                anyDigit = true;
            }
            ++i;
        }
        codes.push_back(anyDigit ? val : 0u);
        if (i >= params.size()) break;
        ++i;
    }

    for (keel::usize k = 0u; k < codes.size(); ++k) {
        const keel::u32 c = codes[k];
        if (c == 0u) {
            ioHasColor = false;
            ioBold = false;
            ioDim = false;
        } else if (c == 1u) {
            ioBold = true;
        } else if (c == 2u) {
            ioDim = true;
        } else if (c == 22u) {
            ioBold = false;
            ioDim = false;
        } else if (c == 39u) {
            ioHasColor = false;
        } else if (c >= 30u && c <= 37u) {
            ioColor = ResolveAnsiColor8(c - 30u, ioBold);
            ioHasColor = true;
        } else if (c >= 90u && c <= 97u) {
            ioColor = ResolveAnsiColor8(c - 90u, true);
            ioHasColor = true;
        } else if (c == 38u && k + 1u < codes.size()) {
            const keel::u32 mode = codes[k + 1u];
            if (mode == 5u && k + 2u < codes.size()) {
                ioColor = ResolveAnsi256Color(codes[k + 2u] & 0xFFu);
                ioHasColor = true;
                k += 2u;
            } else if (mode == 2u && k + 4u < codes.size()) {
                ioColor = Color(
                    keel::as<keel::u8>(keel::min<keel::u32>(255u, codes[k + 2u])),
                    keel::as<keel::u8>(keel::min<keel::u32>(255u, codes[k + 3u])),
                    keel::as<keel::u8>(keel::min<keel::u32>(255u, codes[k + 4u]))
                );
                ioHasColor = true;
                k += 4u;
            }
        }
    }
}

void AppendAnsiPlainRun(
    ConsoleLine& ln,
    keel::StringRef run,
    bool hasColor,
    Color color,
    bool dim
) {
    if (run.empty()) return;
    const keel::u32 startCol = keel::as<keel::u32>(ln.text.size());
    ln.text.append(run);
    if (!hasColor && !dim) {
        return;
    }
    const Color eff = hasColor
        ? (dim ? Color::Lerp(color, Color(100, 116, 139), 0.42f) : color)
        : Color(100, 116, 139);
    const keel::u32 len = keel::as<keel::u32>(run.size());
    if (!ln.spans.empty()) {
        TextSpan& prev = ln.spans.back();
        if (prev.startCol + prev.length == startCol && prev.color == eff) {
            prev.length += len;
            return;
        }
    }
    ln.spans.push_back(TextSpan{
        .startCol = startCol,
        .length = len,
        .color = eff
    });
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

ConsoleLine& ConsoleBuffer::PushSlot() {
    if (m_maxLines == 0u) {
        m_maxLines = 1u;
    }
    if (m_count < m_maxLines) {
        if (m_count < m_ring.size()) {
            const keel::usize phys = (m_head + m_count) % m_ring.size();
            ++m_count;
            ConsoleLine& slot = m_ring[phys];
            ResetConsoleLineSlot(slot);
            return slot;
        }
        if (m_head != 0u) {
            keel::Array<ConsoleLine> linear;
            linear.reserve(keel::min<keel::usize>(m_maxLines, keel::max<keel::usize>(16u, m_ring.size() * 2u)));
            for (keel::usize i = 0u; i < m_count; ++i) {
                linear.push_back(keel::move(LineMut(i)));
            }
            m_ring = keel::move(linear);
            m_head = 0u;
        }
        m_ring.push_back(ConsoleLine{});
        ++m_count;
        return m_ring.back();
    }
    // Full ring (`m_count == m_maxLines`): O(1) wrap in place, recycling allocated String & Array capacities!
    ConsoleLine& slot = m_ring[m_head];
    m_head = (m_head + 1u) % m_ring.size();
    ++m_baseOrdinal;
    ResetConsoleLineSlot(slot);
    return slot;
}

void ConsoleBuffer::CloseOpenStreamTail() noexcept {
    if (m_count > 0u) {
        LineMut(m_count - 1u).openStream = false;
    }
}

void ConsoleBuffer::Append(keel::StringRef text, ConsoleEntryKind kind) {
    AppendWithPrefix({}, text, kind);
}

void ConsoleBuffer::AppendWithPrefix(
    keel::StringRef prefix,
    keel::StringRef text,
    ConsoleEntryKind kind
) {
    CloseOpenStreamTail();
    keel::u32 gid = 0u;
    if (kind == ConsoleEntryKind::Error || kind == ConsoleEntryKind::Warning || kind == ConsoleEntryKind::Info) {
        gid = m_nextGroupId++;
        if (m_nextGroupId == 0u) {
            m_nextGroupId = 1u;
        }
    }

    auto pushSlice = [&](keel::StringRef slice) {
        ConsoleLine& slot = PushSlot();
        slot.text.append(slice);
        if (!prefix.empty()) {
            slot.prefix.append(prefix);
        }
        slot.kind = kind;
        slot.groupId = gid;
    };

    if (text.empty()) {
        pushSlice({});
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
            pushSlice(text.substr(start, len));
            start = i + 1u;
        }
    }
    if (start < text.size()) {
        keel::usize len = text.size() - start;
        if (len > 0u && text[start + len - 1u] == '\r') {
            --len;
        }
        pushSlice(text.substr(start, len));
    }

    ++m_revision;
}

void ConsoleBuffer::AppendStyled(
    keel::StringRef text,
    keel::ArrayRef<TextSpan> spans,
    ConsoleEntryKind kind,
    keel::StringRef prefix
) {
    AppendWithLocations(text, {}, kind, spans, prefix);
}

void ConsoleBuffer::AppendWithLocations(
    keel::StringRef text,
    keel::ArrayRef<ConsoleLocationSpan> locations,
    ConsoleEntryKind kind,
    keel::ArrayRef<TextSpan> spans,
    keel::StringRef prefix
) {
    CloseOpenStreamTail();
    keel::u32 gid = 0u;
    if (kind == ConsoleEntryKind::Error || kind == ConsoleEntryKind::Warning || kind == ConsoleEntryKind::Info) {
        gid = m_nextGroupId++;
        if (m_nextGroupId == 0u) {
            m_nextGroupId = 1u;
        }
    }

    auto pushStyledSlice = [&](keel::usize lineByteStart, keel::usize lineByteLen) {
        ConsoleLine& slot = PushSlot();
        slot.text.append(text.substr(lineByteStart, lineByteLen));
        if (!prefix.empty()) {
            slot.prefix.append(prefix);
        }
        slot.kind = kind;
        slot.groupId = gid;

        const keel::usize lineByteEnd = lineByteStart + lineByteLen;
        for (keel::usize s = 0u; s < spans.size(); ++s) {
            const TextSpan& sp = spans[s];
            const keel::usize spStart = sp.startCol;
            const keel::usize spEnd = spStart + sp.length;
            if (spEnd <= lineByteStart || spStart >= lineByteEnd) {
                continue;
            }
            const keel::usize c0 = keel::max(spStart, lineByteStart) - lineByteStart;
            const keel::usize c1 = keel::min(spEnd, lineByteEnd) - lineByteStart;
            if (c1 > c0) {
                slot.spans.push_back(TextSpan{
                    .startCol = keel::as<keel::u32>(c0),
                    .length = keel::as<keel::u32>(c1 - c0),
                    .color = sp.color
                });
            }
        }

        for (keel::usize li = 0u; li < locations.size(); ++li) {
            const ConsoleLocationSpan& loc = locations[li];
            const keel::usize locStart = loc.startCol;
            const keel::usize locEnd = locStart + loc.length;
            if (locEnd <= lineByteStart || locStart >= lineByteEnd || loc.file.empty()) {
                continue;
            }
            const keel::usize c0 = keel::max(locStart, lineByteStart) - lineByteStart;
            const keel::usize c1 = keel::min(locEnd, lineByteEnd) - lineByteStart;
            if (c1 > c0) {
                slot.locations.push_back(ConsoleLocationSpan{
                    .startCol = keel::as<keel::u32>(c0),
                    .length = keel::as<keel::u32>(c1 - c0),
                    .file = loc.file.clone(),
                    .line = loc.line,
                    .column = loc.column,
                    .tooltip = loc.tooltip.clone()
                });
            }
        }
    };

    if (text.empty()) {
        pushStyledSlice(0u, 0u);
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
            pushStyledSlice(start, len);
            start = i + 1u;
        }
    }
    if (start < text.size()) {
        keel::usize len = text.size() - start;
        if (len > 0u && text[start + len - 1u] == '\r') {
            --len;
        }
        pushStyledSlice(start, len);
    }

    ++m_revision;
}

void ConsoleBuffer::AppendAnsi(
    keel::StringRef ansiText,
    ConsoleEntryKind defaultKind,
    keel::StringRef prefix
) {
    CloseOpenStreamTail();
    keel::u32 gid = 0u;
    if (defaultKind == ConsoleEntryKind::Error || defaultKind == ConsoleEntryKind::Warning || defaultKind == ConsoleEntryKind::Info) {
        gid = m_nextGroupId++;
        if (m_nextGroupId == 0u) {
            m_nextGroupId = 1u;
        }
    }

    bool hasColor = false;
    Color curColor{};
    bool bold = false;
    bool dim = false;

    auto startNewLine = [&]() -> ConsoleLine& {
        ConsoleLine& slot = PushSlot();
        if (!prefix.empty()) {
            slot.prefix.append(prefix);
        }
        slot.kind = defaultKind;
        slot.groupId = gid;
        return slot;
    };

    ConsoleLine* cur = &startNewLine();
    keel::usize i = 0u;
    while (i < ansiText.size()) {
        const char ch = ansiText[i];
        if (ch == '\x1b' && i + 1u < ansiText.size() && ansiText[i + 1u] == '[') {
            keel::usize p = i + 2u;
            while (p < ansiText.size() && keel::as<keel::u8>(ansiText[p]) >= 0x20u && keel::as<keel::u8>(ansiText[p]) < 0x40u) {
                ++p;
            }
            if (p < ansiText.size()) {
                const char finalByte = ansiText[p];
                if (finalByte == 'm') {
                    ApplyAnsiSgrParams(ansiText.substr(i + 2u, p - (i + 2u)), hasColor, curColor, bold, dim);
                } else if (finalByte == 'K') {
                    cur->text.clear();
                    cur->spans.clear();
                }
                i = p + 1u;
                continue;
            }
            break;
        }
        if (ch == '\r') {
            if (i + 1u < ansiText.size() && ansiText[i + 1u] == '\n') {
                if (i + 2u < ansiText.size()) {
                    cur = &startNewLine();
                }
                i += 2u;
            } else {
                cur->text.clear();
                cur->spans.clear();
                ++i;
            }
        } else if (ch == '\n') {
            if (i + 1u < ansiText.size()) {
                cur = &startNewLine();
            }
            ++i;
        } else {
            keel::usize runEnd = i + 1u;
            while (runEnd < ansiText.size() &&
                   ansiText[runEnd] != '\n' &&
                   ansiText[runEnd] != '\r' &&
                   ansiText[runEnd] != '\x1b') {
                ++runEnd;
            }
            AppendAnsiPlainRun(*cur, ansiText.substr(i, runEnd - i), hasColor, curColor, dim);
            i = runEnd;
        }
    }

    ++m_revision;
}

void ConsoleBuffer::AppendCommand(
    keel::StringRef prompt,
    keel::StringRef code,
    UiVariant promptVariant,
    keel::StringRef prefix,
    keel::StringRef continuationPrompt
) {
    CloseOpenStreamTail();

    const keel::String contIndent = ResolvePromptLinePrefix(prompt, continuationPrompt, 1u);
    const keel::u32 cmdGroupId = m_nextGroupId++;

    bool first = true;
    keel::usize start = 0u;
    auto pushCmdLine = [&](keel::StringRef slice) {
        ConsoleLine& slot = PushSlot();
        slot.text.append(slice);
        slot.prompt = first ? keel::String::from(prompt) : contIndent.clone();
        if (!prefix.empty()) {
            slot.prefix.append(prefix);
        }
        slot.kind = ConsoleEntryKind::Command;
        slot.promptVariant = promptVariant;
        slot.groupId = cmdGroupId;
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
        if (m_count == 0u || !LineMut(m_count - 1u).openStream || LineMut(m_count - 1u).kind == ConsoleEntryKind::Command) {
            ConsoleLine& ln = PushSlot();
            ln.kind = defaultKind;
            ln.openStream = true;
            return ln;
        }
        return LineMut(m_count - 1u);
    };

    keel::usize i = 0u;

    // Complete any split ANSI escape sequence carried over from the end of the previous stream chunk
    if (m_streamEscLen > 0u) {
        while (i < chunk.size()) {
            const keel::u8 b = keel::as<keel::u8>(chunk[i]);
            if (m_streamEscLen == 1u) {
                if (chunk[i] != '[') {
                    m_streamEscLen = 0u;
                    break;
                }
                m_streamEscBuf[m_streamEscLen++] = chunk[i++];
                continue;
            }
            if (b >= 0x20u && b < 0x40u) {
                if (m_streamEscLen < sizeof(m_streamEscBuf)) {
                    m_streamEscBuf[m_streamEscLen++] = chunk[i];
                }
                ++i;
                continue;
            }
            if (b >= 0x40u && b <= 0x7Eu) {
                const char finalByte = chunk[i++];
                if (finalByte == 'm') {
                    const keel::StringRef params(m_streamEscBuf + 2u, m_streamEscLen - 2u);
                    ApplyAnsiSgrParams(params, m_streamAnsiHasColor, m_streamAnsiColor, m_streamAnsiBold, m_streamAnsiDim);
                } else if (finalByte == 'K') {
                    ConsoleLine& cur = ensureOpenTail();
                    cur.text.clear();
                    cur.spans.clear();
                }
            } else {
                ++i;
            }
            m_streamEscLen = 0u;
            break;
        }
        if (m_streamEscLen > 0u) {
            return; // Still awaiting completion of CSI sequence
        }
    }

    while (i < chunk.size()) {
        const char ch = chunk[i];
        if (ch == '\x1b') {
            if (i + 1u >= chunk.size()) {
                m_streamEscBuf[0u] = '\x1b';
                m_streamEscLen = 1u;
                break;
            }
            if (chunk[i + 1u] != '[') {
                ++i;
                continue;
            }
            keel::usize p = i + 2u;
            while (p < chunk.size() && keel::as<keel::u8>(chunk[p]) >= 0x20u && keel::as<keel::u8>(chunk[p]) < 0x40u) {
                ++p;
            }
            if (p >= chunk.size()) {
                const keel::usize rem = chunk.size() - i;
                if (rem <= sizeof(m_streamEscBuf)) {
                    for (keel::usize k = 0u; k < rem; ++k) {
                        m_streamEscBuf[k] = chunk[i + k];
                    }
                    m_streamEscLen = keel::as<keel::u8>(rem);
                }
                break;
            }
            const char finalByte = chunk[p];
            if (finalByte == 'm') {
                ApplyAnsiSgrParams(
                    chunk.substr(i + 2u, p - (i + 2u)),
                    m_streamAnsiHasColor,
                    m_streamAnsiColor,
                    m_streamAnsiBold,
                    m_streamAnsiDim
                );
            } else if (finalByte == 'K') {
                ConsoleLine& cur = ensureOpenTail();
                cur.text.clear();
                cur.spans.clear();
            }
            i = p + 1u;
            continue;
        }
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
                cur.spans.clear();
                ++i;
            }
        } else if (ch == '\n') {
            ConsoleLine& cur = ensureOpenTail();
            classifyStreamLine(cur);
            cur.openStream = false;
            ++i;
        } else {
            keel::usize runEnd = i + 1u;
            while (runEnd < chunk.size() &&
                   chunk[runEnd] != '\n' &&
                   chunk[runEnd] != '\r' &&
                   chunk[runEnd] != '\x1b') {
                ++runEnd;
            }
            ConsoleLine& cur = ensureOpenTail();
            AppendAnsiPlainRun(
                cur,
                chunk.substr(i, runEnd - i),
                m_streamAnsiHasColor,
                m_streamAnsiColor,
                m_streamAnsiDim
            );
            classifyStreamLine(cur);
            i = runEnd;
        }
    }

    ++m_revision;
}

void ConsoleBuffer::Clear() noexcept {
    m_head = 0u;
    m_count = 0u;
    m_streamAnsiHasColor = false;
    m_streamAnsiBold = false;
    m_streamAnsiDim = false;
    m_streamEscLen = 0u;
    ++m_clearEpoch;
    ++m_revision;
}

void ConsoleBuffer::Reset() noexcept {
    m_head = 0u;
    m_count = 0u;
    m_baseOrdinal = 0u;
    m_streamAnsiHasColor = false;
    m_streamAnsiBold = false;
    m_streamAnsiDim = false;
    m_streamEscLen = 0u;
    ++m_clearEpoch;
    ++m_revision;
    m_input.clear();
    m_cursor = 0u;
    ++m_inputRevision;
    m_history.clear();
    ClearCompletions();
}

void ConsoleBuffer::SetMaxLines(keel::usize maxLines) {
    const keel::usize clamped = keel::max<keel::usize>(1u, maxLines);
    m_maxLines = clamped;
    if (m_count > clamped) {
        const keel::usize excess = m_count - clamped;
        keel::Array<ConsoleLine> trimmed;
        trimmed.reserve(clamped);
        for (keel::usize i = 0u; i < clamped; ++i) {
            trimmed.push_back(keel::move(LineMut(excess + i)));
        }
        m_ring = keel::move(trimmed);
        m_head = 0u;
        m_count = clamped;
        m_baseOrdinal += excess;
        ++m_revision;
    } else if (m_ring.size() > clamped) {
        keel::Array<ConsoleLine> shrunk;
        shrunk.reserve(clamped);
        for (keel::usize i = 0u; i < m_count; ++i) {
            shrunk.push_back(keel::move(LineMut(i)));
        }
        m_ring = keel::move(shrunk);
        m_head = 0u;
    }
}

keel::String ConsoleBuffer::ExportPlainText(bool includePrefixes) const {
    keel::String out;
    for (keel::usize i = 0u; i < m_count; ++i) {
        if (i > 0u) {
            out.push_back('\n');
        }
        const ConsoleLine& ln = Line(i);
        if (includePrefixes && !ln.prefix.empty()) {
            out.append(ln.prefix.as_ref());
            out.push_back(' ');
        }
        if (!ln.prompt.empty()) {
            out.append(ln.prompt.as_ref());
        }
        out.append(ln.text.as_ref());
    }
    return out;
}

void ConsoleBuffer::SetInput(keel::StringRef text, keel::usize cursorPos) {
    keel::String clean;
    clean.reserve(text.size());
    keel::usize mappedCursor = 0u;
    const keel::usize clampedIn = keel::min(cursorPos, text.size());
    for (keel::usize i = 0u; i < text.size(); ++i) {
        if (i == clampedIn) {
            mappedCursor = clean.size();
        }
        if (text[i] == '\r') {
            if (i + 1u < text.size() && text[i + 1u] == '\n') {
                continue;
            }
            clean.push_back('\n');
        } else {
            clean.push_back(text[i]);
        }
    }
    if (clampedIn >= text.size()) {
        mappedCursor = clean.size();
    }
    m_input = keel::move(clean);
    m_cursor = ClampUtf8Pos(m_input.as_ref(), mappedCursor);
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
    keel::u64 seenClearEpoch{0u};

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
    bool historyJustRecalled{false};
    keel::usize historyIdx{0u};
    keel::String historyDraft{};
    keel::String historyPrefix{};
    keel::f32 preferredCaretX{-1.0f};

    struct PromptLineSpan {
        keel::usize startByte{0u};
        keel::usize lenBytes{0u};
    };
    keel::u64 cachedPromptLinesRev{0u};
    keel::Array<PromptLineSpan> promptLines{};

    Rect lastZoomBadgeRect{};
    bool zoomBadgeHovered{false};
    bool zoomBadgePressed{false};

    bool unreadBelow{false};
    Rect lastJumpPillRect{};
    bool jumpPillHovered{false};

    bool searchOpen{false};
    bool pendingSearchFocus{false};
    bool syncSearchEditBuffer{false};
    keel::String searchQuery{};
    keel::usize searchActiveIdx{0u};
    keel::u64 cachedSearchKey{0u};
    keel::Array<ConsoleSearchMatch> searchMatches{};
    Id lastSearchPanelId{Id::Null()};
    Id lastSearchInputId{Id::Null()};
    Rect lastSearchBarRect{};

    keel::u64 seenCompRev{0u};
    keel::usize compSelectedIdx{0u};
    keel::f32 compScrollY{0.0f};
    keel::i32 compHoveredIdx{-1};
    bool wasCompPopupOpen{false};
    Rect lastCompPopupRect{};
    Rect lastCompContentRect{};
    keel::f32 lastCompRowH{22.0f};
    keel::f32 lastMaxCompScroll{0.0f};

    bool pendingEnsureCaretX{false};
    bool pendingEnsureCaretY{false};
    bool pendingScrollBottom{false};
    bool wasShowingPrompt{false};

    keel::usize hoveredLocVisLine{0u};
    keel::usize hoveredLocStart{0u};
    keel::usize hoveredLocLen{0u};
    bool pressArmedLocationClick{false};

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

[[nodiscard]] keel::usize LinePrefixDisplayBytes(const ConsoleLine& ln, bool showPrefixes) noexcept {
    return (showPrefixes && !ln.prefix.empty()) ? (ln.prefix.size() + 1u) : 0u;
}

void EnsurePromptLines(const ConsoleBuffer& buffer, ConsolePersistState& st) {
    const keel::u64 rev = buffer.InputRevision();
    if (st.cachedPromptLinesRev == rev && !st.promptLines.empty()) {
        return;
    }
    st.cachedPromptLinesRev = rev;
    st.promptLines.clear();
    const keel::StringRef in = buffer.Input();
    keel::usize start = 0u;
    for (keel::usize i = 0u; i < in.size(); ++i) {
        if (in[i] == '\n') {
            st.promptLines.push_back(ConsolePersistState::PromptLineSpan{
                .startByte = start,
                .lenBytes = i - start
            });
            start = i + 1u;
        }
    }
    st.promptLines.push_back(ConsolePersistState::PromptLineSpan{
        .startByte = start,
        .lenBytes = in.size() - start
    });
}

[[nodiscard]] keel::usize PromptLineCount(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    bool showPrompt
) {
    if (!showPrompt) {
        return 0u;
    }
    EnsurePromptLines(buffer, st);
    return st.promptLines.size();
}

[[nodiscard]] ConsoleTextPos PromptByteToPos(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::usize filteredCount,
    keel::StringRef livePrompt,
    keel::StringRef contPrompt,
    keel::usize byteOff
) {
    EnsurePromptLines(buffer, st);
    const keel::usize clamped = keel::min(byteOff, buffer.Input().size());
    keel::usize subLine = 0u;
    for (keel::usize i = 0u; i < st.promptLines.size(); ++i) {
        if (st.promptLines[i].startByte <= clamped) {
            subLine = i;
        } else {
            break;
        }
    }
    const auto& sp = st.promptLines[subLine];
    const keel::usize colInLine = keel::min(clamped - sp.startByte, sp.lenBytes);
    const keel::usize pfxBytes = PromptLinePrefixBytes(livePrompt, contPrompt, subLine);
    return ConsoleTextPos{.line = filteredCount + subLine, .col = pfxBytes + colInLine};
}

[[nodiscard]] keel::usize PromptPosToByte(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::usize filteredCount,
    keel::StringRef livePrompt,
    keel::StringRef contPrompt,
    ConsoleTextPos pos
) {
    EnsurePromptLines(buffer, st);
    if (pos.line < filteredCount || st.promptLines.empty()) {
        return 0u;
    }
    const keel::usize subLine = keel::min(pos.line - filteredCount, st.promptLines.size() - 1u);
    const auto& sp = st.promptLines[subLine];
    const keel::usize pfxBytes = PromptLinePrefixBytes(livePrompt, contPrompt, subLine);
    const keel::usize colInLine = (pos.col > pfxBytes) ? keel::min(pos.col - pfxBytes, sp.lenBytes) : 0u;
    return ClampUtf8Pos(buffer.Input(), sp.startByte + colInLine);
}

[[nodiscard]] keel::f32 ComputeMaxPromptWidth(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    ICanvas* canvas,
    keel::StringRef livePrompt,
    keel::StringRef contPrompt,
    keel::f32 fontSize
) {
    EnsurePromptLines(buffer, st);
    const keel::StringRef in = buffer.Input();
    keel::f32 maxW = 0.0f;
    for (keel::usize i = 0u; i < st.promptLines.size(); ++i) {
        const auto& sp = st.promptLines[i];
        const keel::String pfx = ResolvePromptLinePrefix(livePrompt, contPrompt, i);
        const keel::f32 w = MeasureMonoWidth(canvas, pfx.as_ref(), fontSize) +
                            MeasureMonoWidth(canvas, in.substr(sp.startByte, sp.lenBytes), fontSize) + 18.0f;
        if (w > maxW) {
            maxW = w;
        }
    }
    return maxW;
}

[[nodiscard]] bool ResolvePromptBlockCommentBeforeLine(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::usize targetSubLine,
    const ConsoleOptions& opts
) {
    if (!opts.syntax.enabled || targetSubLine == 0u ||
        opts.syntax.blockCommentStart.empty() || opts.syntax.blockCommentEnd.empty()) {
        return false;
    }
    const keel::StringRef in = buffer.Input();
    if (in.find(opts.syntax.blockCommentStart) == keel::StringRef::npos) {
        return false;
    }
    EnsurePromptLines(buffer, st);
    bool inBlock = false;
    keel::Array<SyntaxToken> scratch;
    const keel::usize limit = keel::min(targetSubLine, st.promptLines.size());
    for (keel::usize i = 0u; i < limit; ++i) {
        const auto& sp = st.promptLines[i];
        opts.syntax.TokenizeLine(in.substr(sp.startByte, sp.lenBytes), scratch, inBlock);
    }
    return inBlock;
}

[[nodiscard]] keel::String BuildVisibleLineText(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::usize visIdx,
    bool showPrompt,
    keel::StringRef livePrompt,
    keel::StringRef contPrompt = {},
    bool showPrefixes = true
) {
    if (visIdx < st.filteredIndices.size()) {
        const keel::usize rawIdx = st.filteredIndices[visIdx];
        if (rawIdx >= buffer.LineCount()) {
            return {};
        }
        const ConsoleLine& ln = buffer.Line(rawIdx);
        const keel::usize pfxBytes = LinePrefixDisplayBytes(ln, showPrefixes);
        if (pfxBytes == 0u && ln.prompt.empty()) {
            return ln.text.clone();
        }
        keel::String out;
        out.reserve(pfxBytes + ln.prompt.size() + ln.text.size());
        if (pfxBytes > 0u) {
            out.append(ln.prefix.as_ref());
            out.push_back(' ');
        }
        if (!ln.prompt.empty()) {
            out.append(ln.prompt.as_ref());
        }
        out.append(ln.text.as_ref());
        return out;
    }
    if (showPrompt && visIdx >= st.filteredIndices.size()) {
        EnsurePromptLines(buffer, st);
        const keel::usize subLine = visIdx - st.filteredIndices.size();
        if (subLine < st.promptLines.size()) {
            const auto& sp = st.promptLines[subLine];
            keel::String out = ResolvePromptLinePrefix(livePrompt, contPrompt, subLine);
            out.append(buffer.Input().substr(sp.startByte, sp.lenBytes));
            return out;
        }
    }
    return {};
}

[[nodiscard]] bool ResolveConsoleLocationAtCol(
    const ConsoleBuffer& buffer,
    const ConsolePersistState& st,
    keel::usize visIdx,
    keel::StringRef visibleLineText,
    keel::usize probeCol,
    bool showPrefixes,
    ConsoleSourceLocMatch& outMatch
) noexcept {
    if (visIdx < st.filteredIndices.size()) {
        const keel::usize rawIdx = st.filteredIndices[visIdx];
        if (rawIdx < buffer.LineCount()) {
            const ConsoleLine& ln = buffer.Line(rawIdx);
            const keel::usize bodyStart = LinePrefixDisplayBytes(ln, showPrefixes) + ln.prompt.size();
            for (keel::usize i = 0u; i < ln.locations.size(); ++i) {
                const ConsoleLocationSpan& loc = ln.locations[i];
                if (loc.length == 0u || loc.file.empty()) {
                    continue;
                }
                const keel::usize visStart = bodyStart + loc.startCol;
                const keel::usize visEnd = keel::min(visStart + loc.length, visibleLineText.size());
                if (visEnd > visStart && probeCol >= visStart && probeCol <= visEnd) {
                    outMatch.startCol = visStart;
                    outMatch.length = visEnd - visStart;
                    outMatch.file = loc.file.as_ref();
                    outMatch.line = loc.line;
                    outMatch.column = loc.column;
                    outMatch.tooltip = loc.tooltip.as_ref();
                    const keel::StringRef labelSlice = visibleLineText.substr(visStart, visEnd - visStart);
                    outMatch.autoTooltip = loc.tooltip.empty() &&
                                           (labelSlice.find(loc.file.as_ref()) == keel::StringRef::npos);
                    return true;
                }
            }
        }
    }
    return FindSourceLocationAtCol(visibleLineText, probeCol, outMatch);
}

[[nodiscard]] keel::usize VisibleLineByteLength(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::usize visIdx,
    bool showPrompt,
    keel::StringRef livePrompt,
    keel::StringRef contPrompt = {},
    bool showPrefixes = true
) {
    if (visIdx < st.filteredIndices.size()) {
        const keel::usize rawIdx = st.filteredIndices[visIdx];
        if (rawIdx >= buffer.LineCount()) {
            return 0u;
        }
        const ConsoleLine& ln = buffer.Line(rawIdx);
        return LinePrefixDisplayBytes(ln, showPrefixes) + ln.prompt.size() + ln.text.size();
    }
    if (showPrompt && visIdx >= st.filteredIndices.size()) {
        EnsurePromptLines(buffer, st);
        const keel::usize subLine = visIdx - st.filteredIndices.size();
        if (subLine < st.promptLines.size()) {
            return PromptLinePrefixBytes(livePrompt, contPrompt, subLine) + st.promptLines[subLine].lenBytes;
        }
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
    st.cachedWrapKey = 0u;

    const keel::usize n = buffer.LineCount();
    st.filteredIndices.reserve(n);
    for (keel::usize i = 0u; i < n; ++i) {
        const ConsoleLine& ln = buffer.Line(i);
        if ((filterMask & ConsoleEntryFilterBit(ln.kind)) == 0u) {
            continue;
        }
        const keel::usize visSlot = st.filteredIndices.size();
        st.filteredIndices.push_back(i);

        auto countLineCodepoints = [](const ConsoleLine& l) noexcept -> keel::usize {
            return keel::utf8_codepoint_count(l.prefix) +
                   keel::utf8_codepoint_count(l.prompt) +
                   keel::utf8_codepoint_count(l.text);
        };
        const keel::usize cpLen = countLineCodepoints(ln);
        keel::usize insertAt = st.widestFilteredCount;
        for (keel::usize k = 0u; k < st.widestFilteredCount; ++k) {
            const ConsoleLine& other = buffer.Line(st.filteredIndices[st.widestFilteredSlots[k]]);
            if (cpLen > countLineCodepoints(other)) {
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
    keel::f32 fontSize,
    bool showPrefixes
) {
    if (st.widestFilteredCount == 0u) {
        return 0.0f;
    }
    const keel::u64 fontBits = keel::as<keel::u64>(keel::round_i32(fontSize * 64.0f));
    const keel::u64 key = keel::hash_args(
        buffer.Revision(),
        st.lastFilterMask,
        fontBits,
        showPrefixes,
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
        keel::f32 pfxW = 0.0f;
        if (showPrefixes && !ln.prefix.empty()) {
            pfxW = MeasureMonoWidth(canvas, ln.prefix.as_ref(), fontSize) + MeasureMonoWidth(canvas, " ", fontSize);
        }
        const keel::f32 w = pfxW +
                            MeasureMonoWidth(canvas, ln.prompt.as_ref(), fontSize) +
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
    keel::StringRef livePrompt,
    keel::StringRef contPrompt = {},
    bool showPrefixes = true
) {
    const keel::u64 key = keel::hash_args(
        buffer.Revision(),
        buffer.InputRevision(),
        st.lastFilterMask,
        st.searchQuery.as_ref(),
        showPrompt,
        livePrompt,
        contPrompt,
        showPrefixes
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

    const keel::usize totalVis = st.filteredIndices.size() + PromptLineCount(buffer, st, showPrompt);
    for (keel::usize vi = 0u; vi < totalVis; ++vi) {
        const keel::String full = BuildVisibleLineText(buffer, st, vi, showPrompt, livePrompt, contPrompt, showPrefixes);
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

[[nodiscard]] const SyntaxPalette& ResolveConsoleSyntaxPalette(
    const ConsoleOptions& opts,
    const UiTheme& theme
) noexcept {
    if (opts.syntaxPalette.has_value()) {
        return *opts.syntaxPalette;
    }
    if (opts.syntax.palette.has_value()) {
        return *opts.syntax.palette;
    }
    return theme.syntax;
}

[[nodiscard]] Color ResolveConsoleBackdrop(
    const ConsoleOptions& opts,
    bool hovered,
    bool pressed,
    bool disabled,
    const UiTheme& theme
) noexcept {
    const SyntaxPalette& synPal = ResolveConsoleSyntaxPalette(opts, theme);
    const Color defaultWell = (synPal.editorBg.a > 0u)
        ? synPal.editorBg
        : theme.palette.inputBackground;
    if (!opts.background.IsBackgroundEnabled(opts.style != FieldStyle::Borderless)) {
        return theme.palette.surface.WithAlpha(255u);
    }
    Color base = defaultWell;
    if (opts.style == FieldStyle::Filled) {
        base = (hovered && !disabled) ? theme.palette.surfaceActive : theme.palette.surfaceHover;
    } else if (opts.style == FieldStyle::Borderless) {
        base = theme.palette.surface;
    }
    if (opts.background.HasAny()) {
        base = theme.ResolveColor(opts.background, hovered, pressed, disabled, base);
    }
    return (base.a > 0u) ? base.WithAlpha(255u) : theme.palette.surface.WithAlpha(255u);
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
    keel::StringRef contPrompt{};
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
    keel::StringRef contPrompt,
    bool showPrefixes,
    ICanvas* canvas
) {
    if (!wordWrap) {
        st.cachedWrapKey = 0u;
        return;
    }
    const keel::usize totalVis = st.filteredIndices.size() + PromptLineCount(buffer, st, showPrompt);
    const keel::i32 widthQuarterDp = keel::round_i32(keel::max(48.0f, wrapAvailW) * 4.0f);
    const keel::i32 fontBits = keel::round_i32(fontSize * 64.0f);
    const keel::u64 key = keel::hash_args(
        buffer.Revision(),
        buffer.InputRevision(),
        st.lastFilterMask,
        widthQuarterDp,
        fontBits,
        showPrompt,
        showPrefixes,
        livePrompt,
        contPrompt,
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
        const keel::String full = BuildVisibleLineText(buffer, st, vi, showPrompt, livePrompt, contPrompt, showPrefixes);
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

[[nodiscard]] keel::u64 ComputeConsoleVisualHash(
    const ConsoleBuffer& buffer,
    const ConsolePersistState& st,
    const ConsoleRenderPayload& payload,
    bool hovered,
    bool focused
) noexcept {
    const bool cursorBlink = focused && payload.ctx != nullptr &&
                             payload.ctx->IsCursorVisible(payload.opts.cursorMode);
    const keel::u64 selHash = HasConsoleSelection(st)
        ? keel::hash_args(st.selAnchor.line, st.selAnchor.col, st.selActive.line, st.selActive.col)
        : keel::u64(0u);
    const keel::u64 padHash = payload.opts.padding.has_value()
        ? keel::hash_args(
            payload.opts.padding->left,
            payload.opts.padding->top,
            payload.opts.padding->right,
            payload.opts.padding->bottom
        )
        : keel::u64(0u);
    return keel::hash_args(
        buffer.Revision(),
        st.filteredIndices.size(),
        buffer.InputRevision(),
        buffer.Cursor(),
        buffer.HasCompletions(),
        payload.zoom,
        st.scrollX,
        st.scrollY,
        selHash,
        cursorBlink,
        hovered,
        focused,
        payload.effectiveDisabled,
        payload.showPrompt,
        payload.livePrompt,
        payload.contPrompt,
        payload.opts.showPrefixes,
        payload.opts.clickableLocations,
        payload.opts.style,
        payload.opts.status,
        padHash,
        reinterpret_cast<keel::usize>(payload.opts.syntaxHighlighter),
        reinterpret_cast<keel::usize>(payload.opts.outputHighlighter),
        payload.opts.syntaxPalette,
        payload.opts.promptVariant,
        payload.opts.diagnosticStyle,
        payload.opts.filterMask,
        payload.opts.wordWrap,
        st.hoveredLocVisLine,
        st.hoveredLocStart,
        st.hoveredLocLen,
        st.vscroll.hovered,
        st.vscroll.dragging,
        st.hscroll.hovered,
        st.hscroll.dragging,
        st.zoomBadgeHovered,
        st.zoomBadgePressed,
        st.unreadBelow,
        st.jumpPillHovered,
        st.searchOpen,
        st.searchActiveIdx,
        st.searchQuery.as_ref(),
        st.lastSearchBarRect.x,
        st.lastSearchBarRect.y,
        st.lastSearchBarRect.w,
        st.lastSearchBarRect.h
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

    // Self-heal filtered line table if `buffer` was mutated after `Console(...)` / `OnAfterLayout`
    const bool cleared = (st.seenClearEpoch != buffer.ClearEpoch());
    if (cleared || st.lastFilterRev != buffer.Revision() || st.lastFilterMask != opts.filterMask) {
        RebuildFilteredLines(buffer, st, opts.filterMask);
        if (cleared || buffer.Empty()) {
            st.seenClearEpoch = buffer.ClearEpoch();
            ClearConsoleSelection(st);
            st.scrollX = 0.0f;
            st.scrollY = 0.0f;
            st.lastMaxScrollY = 0.0f;
            st.unreadBelow = false;
            st.pendingScrollBottom = false;
        }
        if (st.searchOpen) {
            RebuildSearchMatches(buffer, st, p->showPrompt, p->livePrompt, p->contPrompt, opts.showPrefixes);
        }
    }
    const ThemePalette& pal = theme.palette;
    const bool directFocusedNow = !p->effectiveDisabled && (p->ctx != nullptr && p->ctx->IsFocused(p->id));
    const bool focusedNow = !p->effectiveDisabled && (p->ctx != nullptr && p->ctx->IsFocusWithin(p->id));
    const Padding pad = ResolveConsolePadding(opts, node->uiSize, theme);

    const SyntaxPalette& synPal = ResolveConsoleSyntaxPalette(opts, theme);
    const Color defaultEditorBg = theme.ResolveEditorSurface(synPal);
    const keel::f32 cornerR = theme.ResolveRadius(opts.border.radius, node->uiSize);
    const keel::f32 bevelInset = FieldFrame::ResolveContentInset(theme, opts.style, opts.border, &canvas);

    const FieldFrameParams frameParams{
        .rect = bounds,
        .style = opts.style,
        .status = opts.status,
        .background = opts.background,
        .border = opts.border,
        .defaultRadius = cornerR,
        .defaultStrokeWidth = 1.0f,
        .defaultBgOverride = (opts.style == FieldStyle::Default) ? defaultEditorBg : Color::Transparent(),
        .hovered = node->hovered,
        .focused = focusedNow,
        .active = node->pressed,
        .disabled = p->effectiveDisabled,
        .multilineWell = true
    };
    FieldFrame::DrawBackground(canvas, theme, frameParams);

    const Rect fullInner(
        bounds.x + bevelInset,
        bounds.y + bevelInset,
        keel::max(0.0f, bounds.w - bevelInset * 2.0f),
        keel::max(0.0f, bounds.h - bevelInset * 2.0f)
    );

    const Color effectiveBg = ResolveConsoleBackdrop(opts, node->hovered, node->pressed, p->effectiveDisabled, theme);
    const keel::usize filteredCount = st.filteredIndices.size();
    const keel::usize promptLineCount = PromptLineCount(buffer, st, p->showPrompt);
    const keel::usize totalVisLines = filteredCount + promptLineCount;
    const keel::f32 lineHeight = p->lineHeight;
    const keel::f32 fontSize = p->fontSize;
    const ScrollbarMetrics& sbMetrics = p->sbMetrics;
    const keel::f32 sbReserve = p->sbReserve;

    // Reuse cached wrapped visual segments when `opts.wordWrap` is enabled
    if (opts.wordWrap) {
        if (totalVisLines > 0u) {
            const keel::f32 wrapAvailW = keel::max(48.0f, bounds.w - pad.left - sbReserve);
            EnsureWrappedLayout(buffer, st, true, wrapAvailW, fontSize, p->showPrompt, p->livePrompt, p->contPrompt, opts.showPrefixes, &canvas);
        } else {
            st.wrappedRows.clear();
            st.lineFirstWrapRow.clear();
            st.cachedWrapKey = 0u;
        }
    }

    const keel::ArrayRef<ConsoleWrappedSegment> wrappedRows = st.wrappedRows.as_ref();
    const keel::usize renderRowCount = opts.wordWrap ? wrappedRows.size() : totalVisLines;
    const keel::f32 rawTotalH = keel::as<keel::f32>(renderRowCount) * lineHeight + pad.Vertical();
    keel::f32 contentW = opts.wordWrap ? 0.0f : p->contentW;
    if (!opts.wordWrap && st.cachedWidthKey == 0u) {
        const keel::f32 maxHistW = ComputeMaxHistoryWidth(buffer, st, &canvas, fontSize, opts.showPrefixes);
        const keel::f32 promptW = p->showPrompt
            ? ComputeMaxPromptWidth(buffer, st, &canvas, p->livePrompt, p->contPrompt, fontSize)
            : 0.0f;
        contentW = keel::max(maxHistW, promptW) + pad.Horizontal();
    }

    const bool estV = rawTotalH > fullInner.h + 0.5f;
    const bool needH = !opts.wordWrap && ((contentW + (estV ? sbReserve : 0.0f)) > fullInner.w + 0.5f);
    const keel::f32 totalH = rawTotalH + (needH ? sbReserve : 0.0f);
    const bool needV = totalH > fullInner.h + 0.5f;
    const keel::f32 vCorner = needH ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;
    const keel::f32 hCorner = needV ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;

    const ScrollbarGeometry vgeom = Scrollbar::ComputeVertical(
        fullInner,
        totalH,
        st.scrollY,
        sbMetrics,
        theme.scrollbarStyle,
        vCorner
    );
    const keel::f32 effContentW = opts.wordWrap ? 0.0f : (contentW + (vgeom.visible ? sbReserve : 0.0f));
    const ScrollbarGeometry hgeom = Scrollbar::ComputeHorizontal(
        fullInner,
        effContentW,
        opts.wordWrap ? 0.0f : st.scrollX,
        sbMetrics,
        theme.scrollbarStyle,
        hCorner
    );

    const keel::f32 rightInset = vgeom.visible ? sbReserve : pad.right;
    const keel::f32 bottomInset = hgeom.visible ? sbReserve : pad.bottom;
    const Rect textRect(
        bounds.x + pad.left,
        bounds.y + pad.top,
        keel::max(1.0f, bounds.w - pad.left - rightInset),
        keel::max(1.0f, bounds.h - pad.top - bottomInset)
    );

    const keel::f32 clipW = keel::max(
        0.0f,
        fullInner.w - (vgeom.visible ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f)
    );
    const keel::f32 clipH = keel::max(
        0.0f,
        fullInner.h - (hgeom.visible ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f)
    );
    const Rect innerClip(fullInner.x, fullInner.y, clipW, clipH);
    const keel::f32 effOuterRadius = FieldFrame::ResolveEffectiveRadius(theme, opts.style, opts.border, cornerR);
    const keel::f32 innerClipRadius = keel::max(0.0f, effOuterRadius - bevelInset);
    if (innerClipRadius > 0.5f) {
        canvas.PushRoundedClip(fullInner, innerClipRadius);
    } else {
        canvas.PushClip(fullInner);
    }
    canvas.PushClip(innerClip);

    const Color primaryInk = opts.text.color.HasAny()
        ? theme.ResolveColor(opts.text.color, false, false, p->effectiveDisabled, pal.textPrimary)
        : ((synPal.editorBg.a > 0u) ? theme.EnsureReadableInk(synPal.identifier, effectiveBg)
                                    : theme.EnsureReadableInk(pal.textPrimary, effectiveBg));
    const Color dangerAccent = (synPal.error.color.a > 0u)
        ? synPal.error.color.WithAlpha(255u)
        : theme.GetSemanticAccent(UiVariant::Danger);
    const Color warningAccent = (synPal.warning.color.a > 0u)
        ? synPal.warning.color.WithAlpha(255u)
        : theme.GetSemanticAccent(UiVariant::Warning);
    const Color errorInk   = theme.ResolveDiagnosticInk(DiagnosticSeverity::Error, synPal, effectiveBg);
    const Color warningInk = theme.ResolveDiagnosticInk(DiagnosticSeverity::Warning, synPal, effectiveBg);
    const Color infoInk    = theme.ResolveDiagnosticInk(DiagnosticSeverity::Info, synPal, effectiveBg);
    const Color mutedInk = theme.EnsureReadableInk(pal.textSecondary, effectiveBg);
    const Color livePromptCol = ResolvePromptColor(opts.promptVariant, effectiveBg, theme);

    const Color selBg = (synPal.selectionBg.a > 0u)
        ? synPal.selectionBg
        : pal.accent.WithAlphaF(0.28f);
    const bool isDarkConsole = effectiveBg.RelativeLuminance() < 0.25f;
    const Color searchHitBg = (synPal.searchMatchBg.a > 0u)
        ? synPal.searchMatchBg
        : warningAccent.WithAlphaF(isDarkConsole ? 0.30f : 0.26f);
    const Color searchActiveBg = (synPal.activeSearchMatchBg.a > 0u)
        ? synPal.activeSearchMatchBg
        : pal.accent.WithAlphaF(isDarkConsole ? 0.48f : 0.36f);
    const Color consoleCaretCol = (synPal.editorBg.a > 0u)
        ? theme.EnsureReadableAccent(pal.caret.WithAlpha(255u), effectiveBg, 3.0f)
        : pal.caret;
    const keel::f32 caretW = keel::clamp(keel::round(1.5f * p->zoom), 1.5f, 4.0f);

    if (renderRowCount == 0u) {
        if (!opts.emptyPlaceholder.empty()) {
            canvas.DrawTextBoxStyled(
                opts.emptyPlaceholder.text,
                Rect(textRect.x, textRect.y, textRect.w, lineHeight),
                fontSize,
                mutedInk.WithAlphaF(0.75f),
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
        keel::Array<SyntaxToken> blkScratch;
        const bool trackBlockComments =
            opts.syntax.enabled && opts.syntaxHighlighter == nullptr &&
            !opts.syntax.blockCommentStart.empty() && !opts.syntax.blockCommentEnd.empty();

        bool hasPromptBlkState = false;
        keel::usize trackedPromptSub = 0u;
        bool trackedPromptInBlk = false;

        keel::u32 trackedCmdGroup = 0u;
        keel::usize trackedCmdRaw = 0u;
        bool trackedCmdInBlk = false;

        const ConsoleTextPos promptCaretPos = p->showPrompt
            ? PromptByteToPos(buffer, st, filteredCount, p->livePrompt, p->contPrompt, buffer.Cursor())
            : ConsoleTextPos{};

        for (keel::usize rowIdx = firstVis; rowIdx < endVis; ++rowIdx) {
            const keel::f32 y = textRect.y + keel::as<keel::f32>(rowIdx) * lineHeight - clampedScrollY;
            const keel::usize vi = opts.wordWrap ? wrappedRows[rowIdx].visLineIdx : rowIdx;
            const keel::usize segByteStart = opts.wordWrap ? wrappedRows[rowIdx].byteStart : 0u;
            const bool isLivePrompt = (p->showPrompt && vi >= filteredCount && (vi - filteredCount) < promptLineCount);

            // 1. Cohesive diagnostic callout background + continuous left bar (for Error / Warning)
            //    Lines sharing `groupId` form a seamless block; distinct adjacent errors leave a crisp 2dp gap.
            if (!isLivePrompt && opts.diagnosticStyle == ConsoleDiagnosticStyle::Callout &&
                vi < filteredCount && st.filteredIndices[vi] < buffer.LineCount()) {
                const ConsoleLine& ln = buffer.Line(st.filteredIndices[vi]);
                if (ln.kind == ConsoleEntryKind::Error || ln.kind == ConsoleEntryKind::Warning) {
                    const bool isErr = (ln.kind == ConsoleEntryKind::Error);
                    const Color diagSeed = isErr ? dangerAccent : warningAccent;
                    const keel::f32 tintAlpha = isErr
                        ? (isDarkConsole ? 0.12f : 0.08f)
                        : (isDarkConsole ? 0.10f : 0.07f);

                    const bool isFirstSeg = opts.wordWrap ? wrappedRows[rowIdx].isFirstOfLine : true;
                    const bool isLastSeg = opts.wordWrap ? wrappedRows[rowIdx].isLastOfLine : true;
                    const bool samePrevGroup = !isFirstSeg || (
                        vi > 0u &&
                        st.filteredIndices[vi - 1u] < buffer.LineCount() &&
                        ln.groupId > 0u &&
                        buffer.Line(st.filteredIndices[vi - 1u]).groupId == ln.groupId &&
                        buffer.Line(st.filteredIndices[vi - 1u]).kind == ln.kind
                    );
                    const bool sameNextGroup = !isLastSeg || (
                        (vi + 1u) < filteredCount &&
                        st.filteredIndices[vi + 1u] < buffer.LineCount() &&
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

            const keel::String fullLine = BuildVisibleLineText(
                buffer, st, vi, p->showPrompt, p->livePrompt, p->contPrompt, opts.showPrefixes
            );
            const keel::usize segEnd = opts.wordWrap
                ? keel::min(fullLine.size(), segByteStart + wrappedRows[rowIdx].byteLen)
                : fullLine.size();

            // 2. Search match highlights (`Ctrl+F`)
            if (st.searchOpen && !st.searchMatches.empty()) {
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

            // 4. Unified Foreground Text, Prefix Gutter, Spans/Syntax, Hover Location Underline & Caret
            if (isLivePrompt) {
                const keel::usize subLine = vi - filteredCount;
                const auto& sp = st.promptLines[subLine];
                const keel::usize pfxLen = PromptLinePrefixBytes(p->livePrompt, p->contPrompt, subLine);
                const keel::StringRef lineBody = buffer.Input().substr(sp.startByte, sp.lenBytes);
                keel::f32 curX = drawBaseX;
                if (segByteStart < pfxLen) {
                    const keel::usize pEnd = keel::min(pfxLen, segEnd);
                    if (pEnd > segByteStart) {
                        const keel::StringRef pSlice = fullLine.as_ref().substr(segByteStart, pEnd - segByteStart);
                        const keel::f32 pw = MeasureMonoWidth(&canvas, pSlice, fontSize);
                        canvas.DrawTextBoxStyled(
                            pSlice,
                            Rect(curX, y, keel::max(1.0f, pw + 2.0f), lineHeight),
                            fontSize,
                            (subLine == 0u) ? livePromptCol : livePromptCol.WithAlphaF(0.78f),
                            FontStyle::Monospace,
                            0.0f,
                            0.5f
                        );
                        curX += pw;
                    }
                }
                if (segEnd > pfxLen) {
                    const keel::usize cStart = keel::max(segByteStart, pfxLen);
                    bool inBlk = false;
                    if (trackBlockComments) {
                        if (!hasPromptBlkState || subLine < trackedPromptSub) {
                            trackedPromptInBlk = ResolvePromptBlockCommentBeforeLine(buffer, st, subLine, opts);
                            trackedPromptSub = subLine;
                            hasPromptBlkState = true;
                        } else if (subLine > trackedPromptSub) {
                            const keel::StringRef curIn = buffer.Input();
                            for (keel::usize k = trackedPromptSub; k < subLine && k < st.promptLines.size(); ++k) {
                                const auto& ksp = st.promptLines[k];
                                opts.syntax.TokenizeLine(curIn.substr(ksp.startByte, ksp.lenBytes), blkScratch, trackedPromptInBlk);
                            }
                            trackedPromptSub = subLine;
                        }
                        inBlk = trackedPromptInBlk;
                    }
                    PopulateCommandSpans(lineBody, vi, opts, theme, spans, inBlk);
                    DrawSpannedSlice(
                        canvas,
                        lineBody,
                        cStart - pfxLen,
                        segEnd - cStart,
                        curX,
                        y,
                        lineHeight,
                        fontSize,
                        spans.as_ref(),
                        theme,
                        effectiveBg,
                        primaryInk
                    );
                }
                if (directFocusedNow && p->ctx->IsCursorVisible(opts.cursorMode) && promptCaretPos.line == vi) {
                    const keel::usize absCaret = promptCaretPos.col;
                    if (!opts.wordWrap ||
                        (absCaret >= segByteStart &&
                         (absCaret < segEnd || (absCaret == segEnd && segEnd == fullLine.size())))) {
                        const keel::f32 cx = drawBaseX + MeasureMonoWidth(
                            &canvas,
                            fullLine.as_ref().substr(segByteStart, absCaret - segByteStart),
                            fontSize
                        );
                        canvas.DrawRect(Rect(cx, y + 2.0f, caretW, lineHeight - 4.0f), consoleCaretCol);
                    }
                }
            } else if (segEnd > segByteStart && vi < filteredCount && st.filteredIndices[vi] < buffer.LineCount()) {
                const ConsoleLine& ln = buffer.Line(st.filteredIndices[vi]);
                const keel::usize leadPrefixLen = LinePrefixDisplayBytes(ln, opts.showPrefixes);
                const keel::usize promptStart = leadPrefixLen;
                const keel::usize bodyStart = leadPrefixLen + ln.prompt.size();
                keel::f32 curX = drawBaseX;

                // Optional leading timestamp/gutter prefix (`ConsoleLine::prefix`)
                if (segByteStart < leadPrefixLen) {
                    const keel::usize pfEnd = keel::min(leadPrefixLen, segEnd);
                    const keel::StringRef pfSlice = fullLine.as_ref().substr(segByteStart, pfEnd - segByteStart);
                    const keel::f32 pfw = MeasureMonoWidth(&canvas, pfSlice, fontSize);
                    canvas.DrawTextBoxStyled(
                        pfSlice,
                        Rect(curX, y, keel::max(1.0f, pfw + 2.0f), lineHeight),
                        fontSize,
                        mutedInk.WithAlphaF(0.82f),
                        FontStyle::Monospace,
                        0.0f,
                        0.5f
                    );
                    curX += pfw;
                }

                // Echoed command prompt (`ConsoleLine::prompt`)
                if (ln.kind == ConsoleEntryKind::Command && segEnd > promptStart && segByteStart < bodyStart) {
                    const keel::usize pr0 = keel::max(segByteStart, promptStart);
                    const keel::usize pr1 = keel::min(segEnd, bodyStart);
                    if (pr1 > pr0) {
                        const keel::StringRef prSlice = fullLine.as_ref().substr(pr0, pr1 - pr0);
                        const keel::f32 prw = MeasureMonoWidth(&canvas, prSlice, fontSize);
                        canvas.DrawTextBoxStyled(
                            prSlice,
                            Rect(curX, y, keel::max(1.0f, prw + 2.0f), lineHeight),
                            fontSize,
                            ResolvePromptColor(ln.promptVariant, effectiveBg, theme),
                            FontStyle::Monospace,
                            0.0f,
                            0.5f
                        );
                        curX += prw;
                    }
                }

                // Line body (`ConsoleLine::text` with syntax / ANSI / custom output spans)
                if (segEnd > bodyStart && !ln.text.empty()) {
                    const keel::usize b0 = keel::max(segByteStart, bodyStart);
                    if (ln.kind == ConsoleEntryKind::Command) {
                        bool cmdInBlk = false;
                        if (trackBlockComments && ln.groupId > 0u) {
                            const keel::usize rawIdx = st.filteredIndices[vi];
                            if (trackedCmdGroup != ln.groupId || rawIdx < trackedCmdRaw) {
                                keel::usize grpStart = rawIdx;
                                while (grpStart > 0u &&
                                       buffer.Line(grpStart - 1u).groupId == ln.groupId &&
                                       buffer.Line(grpStart - 1u).kind == ConsoleEntryKind::Command) {
                                    --grpStart;
                                }
                                trackedCmdGroup = ln.groupId;
                                trackedCmdRaw = rawIdx;
                                trackedCmdInBlk = false;
                                if (grpStart < rawIdx) {
                                    bool anyBlkStart = false;
                                    for (keel::usize k = grpStart; k < rawIdx; ++k) {
                                        if (buffer.Line(k).text.as_ref().find(opts.syntax.blockCommentStart) != keel::StringRef::npos) {
                                            anyBlkStart = true;
                                            break;
                                        }
                                    }
                                    if (anyBlkStart) {
                                        for (keel::usize k = grpStart; k < rawIdx; ++k) {
                                            opts.syntax.TokenizeLine(buffer.Line(k).text.as_ref(), blkScratch, trackedCmdInBlk);
                                        }
                                    }
                                }
                            } else if (rawIdx > trackedCmdRaw) {
                                for (keel::usize k = trackedCmdRaw; k < rawIdx; ++k) {
                                    opts.syntax.TokenizeLine(buffer.Line(k).text.as_ref(), blkScratch, trackedCmdInBlk);
                                }
                                trackedCmdRaw = rawIdx;
                            }
                            cmdInBlk = trackedCmdInBlk;
                        }
                        PopulateCommandSpans(ln.text.as_ref(), vi, opts, theme, spans, cmdInBlk);
                        DrawSpannedSlice(
                            canvas,
                            ln.text.as_ref(),
                            b0 - bodyStart,
                            segEnd - b0,
                            curX,
                            y,
                            lineHeight,
                            fontSize,
                            spans.as_ref(),
                            theme,
                            effectiveBg,
                            primaryInk
                        );
                    } else {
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
                        const keel::ArrayRef<TextSpan> outSpans = ResolveOutputSpans(ln, vi, opts, theme, spans);
                        DrawSpannedSlice(
                            canvas,
                            ln.text.as_ref(),
                            b0 - bodyStart,
                            segEnd - b0,
                            curX,
                            y,
                            lineHeight,
                            fontSize,
                            outSpans,
                            theme,
                            effectiveBg,
                            fg
                        );
                    }
                }

                // Subtle resting underline for explicit structured `ConsoleLocationSpan` hyperlinks
                if (opts.clickableLocations && !ln.locations.empty()) {
                    Color linkBaseFg = primaryInk;
                    switch (ln.kind) {
                        case ConsoleEntryKind::Error:   linkBaseFg = errorInk; break;
                        case ConsoleEntryKind::Warning: linkBaseFg = warningInk; break;
                        case ConsoleEntryKind::Info:    linkBaseFg = infoInk; break;
                        case ConsoleEntryKind::Muted:   linkBaseFg = mutedInk; break;
                        default:                        linkBaseFg = primaryInk; break;
                    }
                    const Color restCol = theme.EnsureReadableInk(linkBaseFg, effectiveBg).WithAlpha(92u);
                    for (keel::usize li = 0u; li < ln.locations.size(); ++li) {
                        const ConsoleLocationSpan& loc = ln.locations[li];
                        if (loc.length == 0u || loc.file.empty()) continue;
                        const keel::usize visLocStart = bodyStart + loc.startCol;
                        const keel::usize visLocEnd = visLocStart + loc.length;
                        if (st.hoveredLocLen > 0u && vi == st.hoveredLocVisLine &&
                            st.hoveredLocStart == visLocStart) {
                            continue; // drawn brightly by hover block below
                        }
                        const keel::usize u0 = keel::max(visLocStart, segByteStart);
                        const keel::usize u1 = keel::min(visLocEnd, segEnd);
                        if (u1 > u0) {
                            const keel::f32 ux0 = drawBaseX + MeasureMonoWidth(
                                &canvas, fullLine.as_ref().substr(segByteStart, u0 - segByteStart), fontSize
                            );
                            const keel::f32 ux1 = drawBaseX + MeasureMonoWidth(
                                &canvas, fullLine.as_ref().substr(segByteStart, u1 - segByteStart), fontSize
                            );
                            if (ux1 > ux0) {
                                canvas.DrawRect(Rect(ux0, y + lineHeight - 2.0f, ux1 - ux0, 1.0f), restCol);
                            }
                        }
                    }
                }

                // Hovered `file:line[:col]` link underline
                if (opts.clickableLocations && st.hoveredLocLen > 0u && vi == st.hoveredLocVisLine) {
                    const keel::usize u0 = keel::max(st.hoveredLocStart, segByteStart);
                    const keel::usize u1 = keel::min(st.hoveredLocStart + st.hoveredLocLen, segEnd);
                    if (u1 > u0) {
                        const keel::f32 ux0 = drawBaseX + MeasureMonoWidth(
                            &canvas, fullLine.as_ref().substr(segByteStart, u0 - segByteStart), fontSize
                        );
                        const keel::f32 ux1 = drawBaseX + MeasureMonoWidth(
                            &canvas, fullLine.as_ref().substr(segByteStart, u1 - segByteStart), fontSize
                        );
                        if (ux1 > ux0) {
                            const Color ucol = theme.EnsureReadableInk(pal.accent, effectiveBg);
                            canvas.DrawRect(Rect(ux0, y + lineHeight - 2.0f, ux1 - ux0, 1.25f), ucol);
                        }
                    }
                }
            }
        }
    }

    canvas.PopClip(); // innerClip

    // Scrollbars, floating Search Bar, Zoom Badge, and Jump-to-Bottom pill (clipped inside `fullInner` rounded clip)

    if (vgeom.visible) {
        Scrollbar::DrawVertical(canvas, vgeom, st.vscroll, sbMetrics, theme, Color::Transparent(), effectiveBg);
    }
    if (hgeom.visible) {
        Scrollbar::DrawHorizontal(canvas, hgeom, st.hscroll, sbMetrics, theme, Color::Transparent(), effectiveBg);
    }
    if (vgeom.visible && hgeom.visible) {
        const keel::f32 cw = sbMetrics.trackWidth + sbMetrics.margin;
        theme.Painter().DrawScrollbarCorner(
            canvas,
            theme,
            Rect(fullInner.Right() - cw, fullInner.Bottom() - cw, cw, cw)
        );
    }

    // Floating Zoom Reset Badge (`120%`)
    if (opts.enableZoom) {
        const Rect activeSearchRect = (st.searchOpen && opts.enableSearch) ? st.lastSearchBarRect : Rect{};
        const Rect zrect = ComputeZoomBadgeRect(
            bounds,
            p->zoom,
            vgeom.visible,
            sbReserve,
            activeSearchRect,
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

    canvas.PopClip(); // fullInner
    FieldFrame::DrawBorder(canvas, theme, frameParams);
}

struct ConsoleSyncFlags {
    bool revChanged{false};
    bool scrollChanged{false};
    bool focusChanged{false};
    bool zoomChanged{false};
};

ConsoleSyncFlags SyncConsoleBufferState(
    Context& ctx,
    Id id,
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    const ConsoleOptions& opts,
    bool forceReadOnly,
    bool effectiveDisabled
) {
    ConsoleSyncFlags flags{};

    // Sync ring-buffer trimming offset (`BaseOrdinal`) so active selection stays anchored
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

    const bool cleared = (buffer.ClearEpoch() != st.seenClearEpoch);
    if (cleared) {
        st.seenClearEpoch = buffer.ClearEpoch();
        ClearConsoleSelection(st);
        st.scrollX = 0.0f;
        st.scrollY = 0.0f;
        st.lastMaxScrollY = 0.0f;
        st.unreadBelow = false;
        st.pendingScrollBottom = false;
        st.lastBaseOrdinal = buffer.BaseOrdinal();
    }

    flags.revChanged = cleared || (st.lastFilterRev != buffer.Revision()) || (st.lastFilterMask != opts.filterMask);
    const bool wasPinnedAtBottom =
        cleared || st.pendingScrollBottom || (st.lastMaxScrollY <= 2.0f) || (st.scrollY >= st.lastMaxScrollY - 6.0f);
    if (flags.revChanged) {
        RebuildFilteredLines(buffer, st, opts.filterMask);
        if (buffer.Empty()) {
            ClearConsoleSelection(st);
            st.scrollX = 0.0f;
            st.scrollY = 0.0f;
            st.unreadBelow = false;
            st.pendingScrollBottom = false;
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
        flags.scrollChanged = true;
    }

    // Detect external programmatic `buffer.SetZoom(...)` calls and scale scroll proportionally
    if (!forceReadOnly && keel::abs(buffer.Zoom() - st.lastAppliedZoom) > 0.001f) {
        const keel::f32 targetZ = buffer.Zoom();
        const keel::f32 prevZ = st.lastAppliedZoom;
        const bool pinned =
            st.pendingScrollBottom || (st.lastMaxScrollY <= 1.0f) || (st.scrollY >= st.lastMaxScrollY - 4.0f);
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
        flags.zoomChanged = true;
    }

    if (buffer.FocusEpoch() != st.seenFocusEpoch) {
        st.seenFocusEpoch = buffer.FocusEpoch();
        if (!effectiveDisabled && !forceReadOnly) {
            ctx.RequestFocus(id, FocusReason::Keyboard);
        }
        flags.focusChanged = true;
    }

    return flags;
}

void EnsureConsoleCaretXVisible(
    const ConsoleBuffer& buffer,
    ConsolePersistState& st,
    keel::StringRef livePrompt,
    keel::StringRef contPrompt,
    keel::f32 fontSize,
    keel::f32 textRectW,
    keel::f32 maxScrollX,
    ICanvas* canvas
) {
    EnsurePromptLines(buffer, st);
    const ConsoleTextPos cpos = PromptByteToPos(buffer, st, 0u, livePrompt, contPrompt, buffer.Cursor());
    const keel::usize subLine = keel::min(cpos.line, st.promptLines.size() - 1u);
    const auto& sp = st.promptLines[subLine];
    const keel::String pfx = ResolvePromptLinePrefix(livePrompt, contPrompt, subLine);
    const keel::usize colInLine = (cpos.col > pfx.size()) ? keel::min(cpos.col - pfx.size(), sp.lenBytes) : 0u;
    const keel::f32 caretLocalX = MeasureMonoWidth(canvas, pfx.as_ref(), fontSize) +
                                  MeasureMonoWidth(canvas, buffer.Input().substr(sp.startByte, colInLine), fontSize);
    const keel::f32 margin = 20.0f;
    if (caretLocalX - st.scrollX > textRectW - margin) {
        st.scrollX = keel::clamp(caretLocalX - textRectW + margin, 0.0f, maxScrollX);
    } else if (caretLocalX < st.scrollX + 8.0f) {
        st.scrollX = keel::clamp(keel::max(0.0f, caretLocalX - margin), 0.0f, maxScrollX);
    }
}

[[nodiscard]] Rect ComputeConsoleJumpPillRect(
    Rect bounds,
    keel::f32 bottomInset,
    bool unreadBelow,
    keel::StringRef label,
    ICanvas* canvas,
    const UiTheme& theme
) {
    if (!unreadBelow || bounds.w <= 130.0f || bounds.h <= 48.0f) {
        return {};
    }
    const ComponentMetrics jcm = theme.GetMetrics(UiSize::Xs);
    const keel::f32 pw = MeasureUiWidth(canvas, label, jcm.fontSize) + 28.0f;
    const keel::f32 ph = keel::max(20.0f, jcm.defaultHeight);
    return Rect(
        bounds.Center().x - pw * 0.5f,
        bounds.Bottom() - bottomInset - ph - 6.0f,
        pw,
        ph
    );
}

ConsoleResponse RunConsoleImpl(
    Context& ctx,
    ConsoleBuffer& buffer,
    bool forceReadOnly,
    const ConsoleOptions& opts,
    keel::CallSite loc
) {
    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiTheme& theme = ctx.GetTheme();
    auto& st = ctx.GetOrCreateState<ConsolePersistState>(id);

    const bool interactivePrompt = !forceReadOnly && !opts.readOnly && opts.showPrompt;
    const keel::StringRef livePrompt = interactivePrompt ? opts.prompt.text : keel::StringRef{};
    const keel::StringRef contPrompt = interactivePrompt ? opts.continuationPrompt.text : keel::StringRef{};
    const keel::usize pfxLen = livePrompt.size();

    ctx.RegisterFocusable(id, effectiveDisabled);

    const bool wasPinnedBeforeSync =
        st.pendingScrollBottom || (st.lastMaxScrollY <= 2.0f) || (st.scrollY >= st.lastMaxScrollY - 6.0f);
    keel::discard(SyncConsoleBufferState(ctx, id, buffer, st, opts, forceReadOnly, effectiveDisabled));
    if (interactivePrompt && !st.wasShowingPrompt && wasPinnedBeforeSync) {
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
    st.pendingEnsureCaretY = true;
    };

    const keel::f32 zoom = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
    const keel::f32 baseFont = keel::max(10.0f, theme.ResolveFontSize(opts.text, TextRole::CodeMedium, activeSize));
    const keel::f32 fontSize = keel::round(baseFont * zoom * 2.0f) * 0.5f;
    const keel::f32 lineHeight = keel::max(fontSize + 4.0f, keel::round(theme.GetLineHeight(fontSize)));

    const keel::usize filteredCount = st.filteredIndices.size();
    const keel::usize promptLineIdx = filteredCount;
    const keel::usize promptLineCount = PromptLineCount(buffer, st, interactivePrompt);
    const keel::usize totalVisLines = filteredCount + promptLineCount;

    ICanvas* canvas = ctx.GetCanvas();
    const Padding pad = ResolveConsolePadding(opts, activeSize, theme);
    const keel::f32 maxHistW = opts.wordWrap ? 0.0f : ComputeMaxHistoryWidth(buffer, st, canvas, fontSize, opts.showPrefixes);
    const keel::f32 promptW = (!opts.wordWrap && interactivePrompt)
        ? ComputeMaxPromptWidth(buffer, st, canvas, livePrompt, contPrompt, fontSize)
        : 0.0f;
    const keel::f32 contentW = opts.wordWrap ? 0.0f : (keel::max(maxHistW, promptW) + pad.Horizontal());

    const ScrollbarMetrics sbMetrics = theme.GetScrollbar(activeSize);
    const keel::f32 sbReserve = keel::max(pad.right, sbMetrics.gutter + 2.0f);

    Response baseRes = ctx.Interact(id);
    const bool hadLayoutBounds = (baseRes.rect.w > 1.0f && baseRes.rect.h > 1.0f);
    ConsoleResponse res{};
    static_cast<Response&>(res) = baseRes;
    bool consoleDirectFocused = false;
    bool isFocused = false;
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
        res.rightClicked = false;
        res.doubleClicked = false;
    } else {
        consoleDirectFocused = ctx.IsFocused(id);
        isFocused = ctx.IsFocusWithin(id);
        res.focused = isFocused;
    }

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    // Sync Caret Tab-Completion popup state & process pointer interaction BEFORE scrollbars / body selection
    // so wheel events and item clicks inside an open completion popup are never stolen by the console body.
    const Vec2 mouse = ctx.GetMousePos();
    bool overCompPopup = false;
    bool acceptedCompClickNow = false;
    if (!effectiveDisabled && interactivePrompt && buffer.Completions().size() > 1u) {
        const keel::u64 curCompRev = ConsoleInternalAccess::CompletionRevision(buffer);
        if (st.seenCompRev != curCompRev) {
            st.seenCompRev = curCompRev;
            st.compSelectedIdx = 0u;
            st.compScrollY = 0.0f;
            st.compHoveredIdx = -1;
            st.wasCompPopupOpen = false;
            st.lastCompPopupRect = {};
            st.lastCompContentRect = {};
        } else if (st.wasCompPopupOpen && !ctx.IsPopupOpen(id)) {
            // Dismissed by BeginFrame outside-click
            buffer.ClearCompletions();
            st.wasCompPopupOpen = false;
            st.lastCompPopupRect = {};
            st.lastCompContentRect = {};
        }
    } else {
        if (st.wasCompPopupOpen && ctx.IsPopupOpen(id)) {
            ctx.ClosePopup();
        }
        st.wasCompPopupOpen = false;
        st.lastCompPopupRect = {};
        st.lastCompContentRect = {};
    }

    if (st.wasCompPopupOpen && st.lastCompPopupRect.w > 0.0f &&
        !effectiveDisabled && interactivePrompt && buffer.Completions().size() > 1u) {
        auto hitScope = ctx.ScopedOverlayHitCheck(id, OverlayLayer::Popup);
        const keel::ArrayRef<keel::String> cands = buffer.Completions();
        const keel::i32 prevCompHov = st.compHoveredIdx;
        st.compHoveredIdx = -1;
        if (st.lastCompPopupRect.Contains(mouse)) {
            overCompPopup = true;
            const Vec2 wheel = ctx.GetMouseWheel();
            if (keel::abs(wheel.y) > 0.001f && st.lastMaxCompScroll > 0.5f) {
                st.compScrollY = keel::clamp(
                    st.compScrollY - wheel.y * st.lastCompRowH * 2.0f,
                    0.0f,
                    st.lastMaxCompScroll
                );
                ctx.ConsumeMouseWheel();
                ctx.RequestRepaint(2);
            }
            if (st.lastCompContentRect.Contains(mouse) && st.lastCompRowH > 1.0f) {
                const keel::usize idx = keel::as<keel::usize>(
                    keel::max(0.0f, keel::floor((mouse.y - st.lastCompContentRect.y + st.compScrollY) / st.lastCompRowH))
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
                    st.lastCompPopupRect = {};
                    st.lastCompContentRect = {};
                    st.pendingEnsureCaretX = true;
                    acceptedCompClickNow = true;
                    res.inputChanged = true;
                    if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                }
                ctx.ConsumeMouseClick();
                ctx.RequestFocus(id, FocusReason::Pointer);
                ctx.RequestRepaint(2);
            } else if (ctx.IsMouseClicked(MouseButton::Right)) {
                buffer.ClearCompletions();
                st.wasCompPopupOpen = false;
                st.lastCompPopupRect = {};
                st.lastCompContentRect = {};
                if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                ctx.RequestRepaint(2);
            }
        } else if (ctx.IsMouseClicked(MouseButton::Left) || ctx.IsMouseClicked(MouseButton::Right)) {
            buffer.ClearCompletions();
            st.wasCompPopupOpen = false;
            st.lastCompPopupRect = {};
            st.lastCompContentRect = {};
            if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
            ctx.RequestRepaint(2);
        }
        if (st.compHoveredIdx != prevCompHov) {
            ctx.RequestRepaint(2);
        }
    }

    // Exact visual row count (uses unified cached `wrappedRows` when `opts.wordWrap` is active)
    keel::usize exactRowCount = totalVisLines;
    if (opts.wordWrap) {
        if (totalVisLines == 0u) {
            st.wrappedRows.clear();
            st.lineFirstWrapRow.clear();
            st.cachedWrapKey = 0u;
        } else if (res.rect.w > 48.0f) {
            const keel::f32 wrapAvailW = keel::max(48.0f, res.rect.w - pad.left - sbReserve);
            EnsureWrappedLayout(buffer, st, true, wrapAvailW, fontSize, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes, canvas);
            exactRowCount = st.wrappedRows.size();
        }
    }
    const keel::f32 contentH = keel::as<keel::f32>(exactRowCount) * lineHeight + pad.Vertical();

    // Primary + Mouse Wheel & 2-Finger Pinch Zoom (consumed before 2D scrollbars)
    if (!effectiveDisabled && opts.enableZoom) {
        const keel::f32 curZ = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
        const ZoomInputResult zr = InteractZoom(ctx, id, res.rect, curZ, {
            .minZoom = ConsoleBuffer::kMinZoom,
            .maxZoom = ConsoleBuffer::kMaxZoom,
            .defaultZoom = 1.0f,
            .step = ConsoleBuffer::kZoomStep,
            .mode = ZoomStepMode::LinearSnap,
            .enableKeyActions = false, // Handled in chronological key-event queue below
            .hovered = res.hovered
        });
        if (zr.zoomChanged) {
            applyZoomChange(zr.zoom, st.lastMaxScrollY);
        }
    }

    // Coupled 2D Scrollbars (`Horizontal` first so `Shift + Wheel` scrolls X)
    const keel::f32 inInset = FieldFrame::ResolveContentInset(theme, opts.style, opts.border, canvas);
    const Rect innerBox(
        res.rect.x + inInset,
        res.rect.y + inInset,
        keel::max(0.0f, res.rect.w - inInset * 2.0f),
        keel::max(0.0f, res.rect.h - inInset * 2.0f)
    );
    const bool estV = contentH > innerBox.h + 0.5f;
    const bool needH = !opts.wordWrap && ((contentW + (estV ? sbReserve : 0.0f)) > innerBox.w + 0.5f);
    const keel::f32 effTotalH = contentH + (needH ? sbReserve : 0.0f);
    const bool needV = effTotalH > innerBox.h + 0.5f;
    const keel::f32 vCorner = needH ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;
    const keel::f32 hCorner = needV ? (sbMetrics.trackWidth + sbMetrics.margin) : 0.0f;
    const keel::f32 effContentW = opts.wordWrap ? 0.0f : (contentW + (needV ? sbReserve : 0.0f));

    const keel::f32 prevScrollX = st.scrollX;
    const ScrollbarGeometry hgeom = Scrollbar::UpdateHorizontal(
        ctx,
        id,
        innerBox,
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
        innerBox,
        effTotalH,
        st.scrollY,
        st.vscroll,
        sbMetrics,
        res.rect,
        vCorner
    );
    st.lastMaxScrollY = vgeom.maxScroll;

    if (st.pendingScrollBottom) {
        if (hadLayoutBounds) {
            st.scrollY = vgeom.maxScroll;
            st.pendingScrollBottom = false;
            st.unreadBelow = false;
            ctx.RequestRepaint(2);
        }
    } else if (st.scrollY != prevScrollY || st.scrollX != prevScrollX) {
        if (st.scrollY >= vgeom.maxScroll - 6.0f) {
            st.unreadBelow = false;
        }
        ctx.RequestRepaint(2);
    }

    const keel::f32 rightInset = vgeom.visible ? sbReserve : pad.right;
    const keel::f32 bottomInset = hgeom.visible ? sbReserve : pad.bottom;
    const Rect textRect(
        res.rect.x + pad.left,
        res.rect.y + pad.top,
        keel::max(1.0f, res.rect.w - pad.left - rightInset),
        keel::max(1.0f, res.rect.h - pad.top - bottomInset)
    );

    if (st.pendingEnsureCaretX && interactivePrompt && !opts.wordWrap && hadLayoutBounds && textRect.w > 8.0f) {
        st.pendingEnsureCaretX = false;
        EnsureConsoleCaretXVisible(buffer, st, livePrompt, contPrompt, fontSize, textRect.w, hgeom.maxScroll, canvas);
    }

    // Search match rebuild & active match scroll helper
    if (st.searchOpen) {
        RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes);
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

    if (!st.searchOpen || !opts.enableSearch) {
        st.lastSearchBarRect = {};
        st.lastSearchPanelId = Id::Null();
        st.lastSearchInputId = Id::Null();
    } else if (st.lastSearchPanelId.IsValid()) {
        const Rect prevOv = ctx.GetPrevFrameBounds(st.lastSearchPanelId);
        if (prevOv.w > 0.0f) {
            st.lastSearchBarRect = prevOv;
        }
    }

    const keel::f32 curZoom = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
    st.lastZoomBadgeRect = opts.enableZoom
        ? ComputeZoomBadgeRect(res.rect, curZoom, vgeom.visible, sbReserve, st.lastSearchBarRect, canvas, theme)
        : Rect{};

    const keel::StringRef newOutputLabel = ctx.Tr("guikit.console.new_output", "New output");
    st.lastJumpPillRect = ComputeConsoleJumpPillRect(
        res.rect,
        bottomInset,
        st.unreadBelow,
        newOutputLabel,
        canvas,
        theme
    );

    // Hit-testing internal floating controls (Zoom Badge & Jump Pill; Search Bar is an AnchoredOverlay node)
    const bool overZoomBadge = !effectiveDisabled && res.hovered && !overCompPopup &&
                               st.lastZoomBadgeRect.w > 0.0f && st.lastZoomBadgeRect.Contains(mouse);
    const bool overJumpPill = !effectiveDisabled && res.hovered && !overCompPopup && !overZoomBadge &&
                              st.lastJumpPillRect.w > 0.0f && st.lastJumpPillRect.Contains(mouse);
    const bool overScrollbar =
        (vgeom.visible && vgeom.hitTrackRect.Contains(mouse)) ||
        (hgeom.visible && hgeom.hitTrackRect.Contains(mouse));

    if (st.zoomBadgeHovered != overZoomBadge) {
        st.zoomBadgeHovered = overZoomBadge;
        ctx.RequestRepaint(2);
    }
    if (st.jumpPillHovered != overJumpPill) {
        st.jumpPillHovered = overJumpPill;
        ctx.RequestRepaint(2);
    }

    if (!effectiveDisabled && res.hovered && !overScrollbar && !overCompPopup) {
        if (overZoomBadge || overJumpPill) {
            ctx.SetCursor(CursorType::Pointer);
        } else {
            ctx.SetCursor(CursorType::Text);
        }
    }

    if (!effectiveDisabled && overZoomBadge && ctx.IsMouseClicked(MouseButton::Left)) {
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
            const keel::String full = BuildVisibleLineText(
                buffer, st, seg.visLineIdx, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
            );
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
        const keel::String full = BuildVisibleLineText(
            buffer, st, lineIdx, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
        );
        const keel::f32 relX = (pt.x - textRect.x) + st.scrollX;
        const keel::usize col = HitTestMonoCol(canvas, full.as_ref(), relX, fontSize);
        return ConsoleTextPos{.line = lineIdx, .col = col};
    };

    // Hover & click detection for `file.ext:line[:col]` / `file.ext(line)` diagnostic references
    keel::usize nextLocLine = 0u;
    keel::usize nextLocStart = 0u;
    keel::usize nextLocLen = 0u;
    if (!effectiveDisabled && opts.clickableLocations && res.hovered && !overCompPopup &&
        !overScrollbar && !overZoomBadge && !overJumpPill &&
        !st.draggingSel && textRect.Contains(mouse)) {
        const ConsoleTextPos probe = hitTestTextPos(mouse);
        if (probe.line < filteredCount) {
            const keel::String probeLine = BuildVisibleLineText(
                buffer, st, probe.line, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
            );
            ConsoleSourceLocMatch hoveredLoc{};
            if (ResolveConsoleLocationAtCol(
                    buffer, st, probe.line, probeLine.as_ref(), probe.col, opts.showPrefixes, hoveredLoc
                )) {
                nextLocLine = probe.line;
                nextLocStart = hoveredLoc.startCol;
                nextLocLen = hoveredLoc.length;
                ctx.SetCursor(CursorType::Pointer);

                keel::StringRef tipText = hoveredLoc.tooltip;
                if (tipText.empty() && hoveredLoc.autoTooltip && !hoveredLoc.file.empty()) {
                    if (hoveredLoc.line > 0u && hoveredLoc.column > 0u) {
                        tipText = ctx.Format("{}:{}:{}", hoveredLoc.file, hoveredLoc.line, hoveredLoc.column);
                    } else if (hoveredLoc.line > 0u) {
                        tipText = ctx.Format("{}:{}", hoveredLoc.file, hoveredLoc.line);
                    } else {
                        tipText = hoveredLoc.file;
                    }
                }
                if (!tipText.empty()) {
                    Rect tipAnchor(mouse.x - 6.0f, mouse.y - 6.0f, 12.0f, 12.0f);
                    if (!opts.wordWrap && hoveredLoc.startCol + hoveredLoc.length <= probeLine.size()) {
                        const keel::f32 lx0 = textRect.x - st.scrollX + MeasureMonoWidth(
                            canvas, probeLine.as_ref().substr(0u, hoveredLoc.startCol), fontSize
                        );
                        const keel::f32 lx1 = textRect.x - st.scrollX + MeasureMonoWidth(
                            canvas, probeLine.as_ref().substr(0u, hoveredLoc.startCol + hoveredLoc.length), fontSize
                        );
                        const keel::f32 ly = textRect.y + keel::as<keel::f32>(probe.line) * lineHeight - st.scrollY;
                        if (lx1 > lx0) {
                            tipAnchor = Rect(lx0, ly, lx1 - lx0, lineHeight);
                        }
                    }
                    ctx.SetTooltip(tipText, tipAnchor);
                }
            }
        }
    }
    if (st.hoveredLocVisLine != nextLocLine || st.hoveredLocStart != nextLocStart || st.hoveredLocLen != nextLocLen) {
        st.hoveredLocVisLine = nextLocLine;
        st.hoveredLocStart = nextLocStart;
        st.hoveredLocLen = nextLocLen;
        ctx.RequestRepaint(2);
    }

    // Mouse Click & Drag Selection inside console body
    if (!effectiveDisabled && res.hovered && !overScrollbar && !overZoomBadge && !overJumpPill &&
        ctx.IsMouseClicked(MouseButton::Left)) {
        ctx.RequestFocus(id, FocusReason::Pointer);
        consoleDirectFocused = ctx.IsFocused(id);
        isFocused = ctx.IsFocusWithin(id);
        res.focused = isFocused;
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
        st.pressArmedLocationClick = (st.clickStreak == 1u && nextLocLen > 0u);

        if (st.clickStreak == 2u) {
            const keel::String line = BuildVisibleLineText(
                buffer, st, hit.line, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
            );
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
            if (interactivePrompt && hit.line >= promptLineIdx) {
                const keel::usize nextCur = PromptPosToByte(
                    buffer, st, filteredCount, livePrompt, contPrompt, ConsoleTextPos{.line = hit.line, .col = w1}
                );
                ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(buffer.Input()), nextCur);
                st.historyJustRecalled = false;
                st.preferredCaretX = -1.0f;
            }
        } else if (st.clickStreak >= 3u) {
            const keel::usize len = VisibleLineByteLength(
                buffer, st, hit.line, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
            );
            st.hasSel = true;
            st.selAnchor = ConsoleTextPos{.line = hit.line, .col = 0u};
            st.selActive = ConsoleTextPos{.line = hit.line, .col = len};
            st.draggingSel = false;
        } else {
            st.hasSel = true;
            st.selAnchor = hit;
            st.selActive = hit;
            st.draggingSel = true;
            if (interactivePrompt && hit.line >= promptLineIdx) {
                const keel::usize nextCur = PromptPosToByte(
                    buffer, st, filteredCount, livePrompt, contPrompt, hit
                );
                ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(buffer.Input()), nextCur);
                st.historyJustRecalled = false;
                st.preferredCaretX = -1.0f;
            }
        }
        ctx.ResetCursorBlink();
        ctx.RequestRepaint(2);
    }

    if (st.draggingSel) {
        if (ctx.IsTouchPanning()) {
            st.draggingSel = false;
            st.selActive = st.selAnchor;
        } else if (ctx.IsMouseDown(MouseButton::Left)) {
            const ConsoleTextPos hit = hitTestTextPos(mouse);
            st.selActive = hit;
            if (HasConsoleSelection(st)) {
                st.pressArmedLocationClick = false;
            }
            if (interactivePrompt && hit.line >= promptLineIdx) {
                const keel::usize nextCur = PromptPosToByte(
                    buffer, st, filteredCount, livePrompt, contPrompt, hit
                );
                ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(buffer.Input()), nextCur);
                st.historyJustRecalled = false;
                st.preferredCaretX = -1.0f;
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
                if (st.pressArmedLocationClick && opts.clickableLocations && res.hovered && textRect.Contains(mouse)) {
                    const ConsoleTextPos relHit = hitTestTextPos(mouse);
                    if (relHit.line < filteredCount) {
                        const keel::String relLine = BuildVisibleLineText(
                            buffer, st, relHit.line, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
                        );
                        ConsoleSourceLocMatch clickedMatch{};
                        if (ResolveConsoleLocationAtCol(
                                buffer, st, relHit.line, relLine.as_ref(), relHit.col, opts.showPrefixes, clickedMatch
                            )) {
                            res.locationClicked = true;
                            res.clickedFile = ctx.AllocString(clickedMatch.file);
                            res.clickedLine = clickedMatch.line;
                            res.clickedColumn = clickedMatch.column;
                        }
                    }
                }
            }
            st.pressArmedLocationClick = false;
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

        // When selection lies wholly inside the live multi-line prompt, extract clean editable code without prompt prefixes
        if (interactivePrompt && a.line >= promptLineIdx && b.line >= promptLineIdx) {
            const keel::usize s0 = PromptPosToByte(buffer, st, filteredCount, livePrompt, contPrompt, a);
            const keel::usize s1 = PromptPosToByte(buffer, st, filteredCount, livePrompt, contPrompt, b);
            if (s1 > s0 && s1 <= buffer.Input().size()) {
                return keel::String::from(buffer.Input().substr(s0, s1 - s0));
            }
            return {};
        }

        keel::String out;
        for (keel::usize l = a.line; l <= b.line; ++l) {
            const keel::String line = BuildVisibleLineText(
                buffer, st, l, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
            );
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
        if (a.line < promptLineIdx || b.line < promptLineIdx) {
            ClearConsoleSelection(st);
            return false;
        }
        const keel::StringRef curIn = buffer.Input();
        const keel::usize s0 = PromptPosToByte(buffer, st, filteredCount, livePrompt, contPrompt, a);
        const keel::usize s1 = PromptPosToByte(buffer, st, filteredCount, livePrompt, contPrompt, b);
        if (s1 > s0 && s1 <= curIn.size()) {
            keel::String next = keel::String::from(curIn.substr(0u, s0));
            next.append(curIn.substr(s1));
            ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), s0);
        }
        ClearConsoleSelection(st);
        return s1 > s0;
    };

    auto setPromptCaret = [&](keel::usize bytePos, bool extendSel, bool preservePreferredX = false) {
        const keel::StringRef curIn = buffer.Input();
        const keel::usize clamped = ClampUtf8Pos(curIn, bytePos);
        if (extendSel) {
            if (!st.hasSel) {
                st.hasSel = true;
                st.selAnchor = PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, buffer.Cursor());
            }
            st.selActive = PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, clamped);
        } else {
            ClearConsoleSelection(st);
        }
        ConsoleInternalAccess::MutateInputRaw(buffer, keel::String::from(curIn), clamped);
        st.historyJustRecalled = false;
        if (!preservePreferredX) {
            st.preferredCaretX = -1.0f;
        }
        st.pendingEnsureCaretX = true;
    st.pendingEnsureCaretY = true;
    };

    auto insertIntoPrompt = [&](keel::StringRef utf8) {
        if (utf8.empty() || !interactivePrompt) return;
        keel::discard(deletePromptSelectionIfAny());
        keel::String sanitized;
        keel::StringRef toInsert = utf8;
        const bool singleLine = (opts.multilineMode == ConsoleMultilineMode::SingleLine);
        if (utf8.find('\r') != keel::StringRef::npos || (singleLine && utf8.find('\n') != keel::StringRef::npos)) {
            sanitized.reserve(utf8.size());
            for (keel::usize i = 0u; i < utf8.size(); ++i) {
                if (utf8[i] == '\r') {
                    if (i + 1u < utf8.size() && utf8[i + 1u] == '\n') {
                        continue;
                    }
                    sanitized.push_back(singleLine ? ' ' : '\n');
                } else if (utf8[i] == '\n' && singleLine) {
                    sanitized.push_back(' ');
                } else {
                    sanitized.push_back(utf8[i]);
                }
            }
            toInsert = sanitized.as_ref();
        }
        if (toInsert.empty()) return;
        const keel::StringRef curIn = buffer.Input();
        const keel::usize safeCur = keel::min(buffer.Cursor(), curIn.size());
        keel::String next = keel::String::from(curIn.substr(0u, safeCur));
        next.append(toInsert);
        next.append(curIn.substr(safeCur));
        ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), safeCur + toInsert.size());
        st.browsingHistory = false;
        st.historyJustRecalled = false;
        st.preferredCaretX = -1.0f;
        st.pendingEnsureCaretX = true;
        st.pendingEnsureCaretY = true;
    };

    auto insertNewlineWithAutoIndent = [&]() {
        if (!interactivePrompt) return;
        keel::discard(deletePromptSelectionIfAny());
        const keel::StringRef curIn = buffer.Input();
        const keel::usize safeCur = keel::min(buffer.Cursor(), curIn.size());
        keel::usize lineStart = safeCur;
        while (lineStart > 0u && curIn[lineStart - 1u] != '\n') {
            --lineStart;
        }
        keel::usize indentEnd = lineStart;
        while (indentEnd < safeCur && (curIn[indentEnd] == ' ' || curIn[indentEnd] == '\t')) {
            ++indentEnd;
        }
        keel::String ins;
        ins.reserve(1u + (indentEnd - lineStart));
        ins.push_back('\n');
        if (indentEnd > lineStart) {
            ins.append(curIn.substr(lineStart, indentEnd - lineStart));
        }
        insertIntoPrompt(ins.as_ref());
    };

    bool scrollToPromptNow = acceptedCompClickNow;
    bool echoedLineNow = false;
    auto submitCommandText = [&](keel::StringRef cmdText) {
        const bool isBlank = IsConsoleBlankOrWhitespace(cmdText);
        if (!isBlank) {
            buffer.PushHistory(cmdText);
        }
        if (opts.autoEchoCommand) {
            buffer.AppendCommand(livePrompt, cmdText, opts.promptVariant, {}, contPrompt);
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
        st.historyJustRecalled = false;
        st.preferredCaretX = -1.0f;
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

        // Normalize CRLF / CR -> LF
        keel::String norm;
        norm.reserve(clip.size());
        bool hasNewline = false;
        for (keel::usize i = 0u; i < clip.size(); ++i) {
            if (clip[i] == '\r') {
                if (i + 1u < clip.size() && clip[i + 1u] == '\n') {
                    continue;
                }
                norm.push_back('\n');
                hasNewline = true;
            } else {
                if (clip[i] == '\n') {
                    hasNewline = true;
                }
                norm.push_back(clip[i]);
            }
        }
        if (norm.empty()) return;

        // Single-line clipboard text always inserts directly at caret without auto-executing
        if (!hasNewline) {
            insertIntoPrompt(norm.as_ref());
            scrollToPromptNow = true;
            res.inputChanged = true;
            return;
        }

        // Safe bracketed-paste mode: insert multi-line block into live prompt for inspection/editing before Enter
        if (opts.pasteMode == ConsolePasteMode::InsertBlock) {
            if (opts.multilineMode == ConsoleMultilineMode::SingleLine) {
                keel::String flat;
                flat.reserve(norm.size());
                for (keel::usize i = 0u; i < norm.size(); ++i) {
                    flat.push_back(norm[i] == '\n' ? ' ' : norm[i]);
                }
                norm = keel::move(flat);
            } else if (norm.size() > 1u && norm.back() == '\n' && !IsConsoleBlankOrWhitespace(norm.as_ref())) {
                // Trim a single trailing newline from whole-line editor copies to avoid a stray blank line
                norm.pop_back();
            }
            if (!norm.empty()) {
                insertIntoPrompt(norm.as_ref());
                scrollToPromptNow = true;
                res.inputChanged = true;
            }
            return;
        }

        // Statement-aware auto-execute paste mode: split into syntactically complete multi-line commands
        keel::discard(deletePromptSelectionIfAny());
        const keel::StringRef curIn = buffer.Input();
        const keel::usize safeCur = keel::min(buffer.Cursor(), curIn.size());
        keel::String combined;
        combined.reserve(curIn.size() + norm.size());
        combined.append(curIn.substr(0u, safeCur));
        combined.append(norm.as_ref());
        combined.append(curIn.substr(safeCur));

        buffer.ClearInput();
        ClearConsoleSelection(st);
        st.browsingHistory = false;
        st.historyJustRecalled = false;
        st.preferredCaretX = -1.0f;
        st.historyDraft.clear();
        st.historyPrefix.clear();
        st.scrollX = 0.0f;
        res.inputChanged = true;

        if (st.pendingPasteHead >= st.pendingPasteCommands.size()) {
            st.pendingPasteCommands.clear();
            st.pendingPasteHead = 0u;
        }

        keel::String accum;
        keel::usize start = 0u;
        for (keel::usize i = 0u; i < combined.size(); ++i) {
            if (combined[i] == '\n') {
                const keel::StringRef lineSlice = combined.as_ref().substr(start, i - start);
                if (!accum.empty()) {
                    accum.push_back('\n');
                }
                accum.append(lineSlice);
                if (IsConsoleBlankOrWhitespace(accum.as_ref())) {
                    if (opts.submitEmpty) {
                        st.pendingPasteCommands.push_back(keel::String{});
                    }
                    accum.clear();
                } else if (opts.multilineMode == ConsoleMultilineMode::SingleLine ||
                           IsConsoleInputComplete(opts, accum.as_ref())) {
                    st.pendingPasteCommands.push_back(keel::move(accum));
                    accum.clear();
                }
                start = i + 1u;
            }
        }
        const keel::StringRef tailSlice = combined.as_ref().substr(start);
        if (!accum.empty()) {
            if (!tailSlice.empty()) {
                accum.push_back('\n');
                accum.append(tailSlice);
            } else if (opts.multilineMode != ConsoleMultilineMode::SingleLine) {
                accum.push_back('\n');
            }
            st.pendingPasteTail = keel::move(accum);
        } else {
            st.pendingPasteTail = keel::String::from(tailSlice);
        }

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
                                          sa.line >= promptLineIdx && sb.line >= promptLineIdx;
                if (menu.Item(uiStr.cut, {.action = KeyAction::Cut, .disabled = !canCutPrompt})) {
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
            if (menu.Item(uiStr.copy, {.action = KeyAction::Copy, .icon = Icon::Copy(), .disabled = !hasSelNow})) {
                const keel::String sel = extractSelection();
                if (!sel.empty()) {
                    ctx.SetClipboardText(sel.as_ref());
                }
            }
            if (!forceReadOnly && !opts.readOnly) {
                if (menu.Item(uiStr.paste, {.action = KeyAction::Paste, .disabled = !interactivePrompt})) {
                    pasteClipboard();
                    ctx.RequestFocus(id, FocusReason::Pointer);
                }
            }
            if (menu.Item(uiStr.selectAll, {.action = KeyAction::SelectAll, .disabled = totalVisLines == 0u})) {
                const keel::usize lastLen = VisibleLineByteLength(
                    buffer, st, totalVisLines - 1u, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
                );
                st.hasSel = true;
                st.selAnchor = ConsoleTextPos{.line = 0u, .col = 0u};
                st.selActive = ConsoleTextPos{.line = totalVisLines - 1u, .col = lastLen};
                ctx.RequestRepaint(2);
            }
            if (opts.enableSearch) {
                menu.Separator();
                if (menu.Item(uiStr.findPlaceholder, {.action = KeyAction::Find, .icon = Icon::Search()})) {
                    st.searchOpen = true;
                    st.pendingSearchFocus = true;
                    st.syncSearchEditBuffer = true;
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                }
            }
            if (opts.enableZoom) {
                menu.Separator();
                const keel::f32 zNow = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
                if (menu.Item(ctx.Tr("guikit.console.zoom_in", "Zoom In"), {.action = KeyAction::ZoomIn, .disabled = zNow >= ConsoleBuffer::kMaxZoom - 0.005f})) {
                    applyZoomChange(zNow + ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                }
                if (menu.Item(ctx.Tr("guikit.console.zoom_out", "Zoom Out"), {.action = KeyAction::ZoomOut, .disabled = zNow <= ConsoleBuffer::kMinZoom + 0.005f})) {
                    applyZoomChange(zNow - ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                }
                if (menu.Item(uiStr.reset, {.action = KeyAction::ZoomReset, .disabled = keel::abs(zNow - 1.0f) <= 0.005f})) {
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
            if (opts.contextMenu) {
                menu.Separator();
                opts.contextMenu(menu);
            }
        }
    }

    // Composite Find shortcut (`Ctrl+F`) & F3/Shift+F3 navigation work across both direct Console focus and FocusWithin
    if (!effectiveDisabled && isFocused && opts.enableSearch) {
        if (ctx.ConsumeAction(KeyAction::Find)) {
            st.searchOpen = true;
            st.pendingSearchFocus = true;
            st.syncSearchEditBuffer = true;
            if (consoleDirectFocused && HasConsoleSelection(st)) {
                keel::String sel = extractSelection();
                if (!sel.empty() && sel.as_ref().find('\n') == keel::StringRef::npos) {
                    st.searchQuery = keel::move(sel);
                }
            }
            RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes);
            ctx.ResetCursorBlink();
            ctx.RequestRepaint(2);
        } else {
            const bool fNext = ctx.ConsumeAction(KeyAction::FindNext);
            const bool fPrev = !fNext && ctx.ConsumeAction(KeyAction::FindPrev);
            if (fNext || fPrev) {
                if (!st.searchOpen) {
                    st.searchOpen = true;
                    RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes);
                }
                if (!st.searchMatches.empty()) {
                    st.searchActiveIdx = fPrev
                        ? ((st.searchActiveIdx == 0u) ? (st.searchMatches.size() - 1u) : (st.searchActiveIdx - 1u))
                        : ((st.searchActiveIdx + 1u) % st.searchMatches.size());
                    scrollToSearchMatch(st.searchActiveIdx);
                }
            }
        }
    }

    // Create host `NodeType::Console` upfront so the child Find `AnchoredOverlay` attaches with zero frame lag
    Node* node = ctx.CreateNode(NodeType::Console, id, effectiveDisabled);
    node->clipChildren = (st.searchOpen && opts.enableSearch);
    Node* overlayNode = nullptr;

    if (st.searchOpen && opts.enableSearch) {
        const UiSize tbSize = UiSize::Xs;
        const ComponentMetrics& scm = theme.GetMetrics(tbSize);
        const keel::f32 ovPad = keel::max(3.0f, scm.itemGap * 0.60f);
        const keel::f32 ovGap = keel::max(2.0f, scm.itemGap * 0.45f);
        const keel::f32 ovRightMargin = (vgeom.visible ? sbReserve : 6.0f) + 4.0f;
        const keel::f32 ovTopMargin = 6.0f;
        const keel::f32 ovLeftMargin = 8.0f;
        const keel::f32 ovBottomMargin = 6.0f;
        const keel::f32 ovRad = theme.ResolveRadius(keel::kNullOpt, tbSize);

        ButtonOptions sqMeasureOpts{};
        sqMeasureOpts.icon = Icon::Close();
        sqMeasureOpts.square = true;
        const keel::f32 sqBtn = detail::Button::Measure(sqMeasureOpts, tbSize, canvas, theme).x;
        const keel::f32 countW = keel::round(scm.defaultHeight * 2.4f);
        const keel::f32 maxPanelW = 284.0f;
        const keel::f32 availPanelW = hadLayoutBounds
            ? keel::min(maxPanelW, keel::max(140.0f, res.rect.w - ovRightMargin - ovLeftMargin))
            : maxPanelW;
        const keel::f32 trailW = sqBtn * 3.0f + countW + ovGap * 4.0f;
        const keel::f32 findInputW = keel::max(
            scm.defaultHeight * 2.4f,
            availPanelW - ovPad * 2.0f - trailW
        );

        bool queryEdited = false;
        bool findEnterSubmitted = false;
        bool closeSearchRequested = false;

        ctx.PushContainer(node);
        {
            auto idScope = ctx.IdScope(id.value);
            auto ownerScope = ctx.ScopedFocusOwner(id, /*trapTab=*/false);

            const Id searchPanelId = ctx.MakeChildId(keel::CallSite::current());
            st.lastSearchPanelId = searchPanelId;

            if (auto ov = detail::BeginAnchoredOverlay(ctx, searchPanelId, {
                .align = detail::AnchoredOverlayAlign::TopRight,
                .hostMargin = Padding(ovLeftMargin, ovTopMargin, ovRightMargin, ovBottomMargin),
                .padding = Padding::All(ovPad),
                .gap = ovGap,
                .cornerRadius = ovRad,
                .size = tbSize,
                .direction = FlexDirection::Row
            })) {
                overlayNode = ov.GetNode();

                if (auto row = guikit::Row(ctx, {
                    .gap = ovGap,
                    .padding = Padding::All(0.0f),
                    .align = Alignment::Center,
                    .width = SizeMode::Fit,
                    .height = SizeMode::Fit
                })) {
                    {
                        auto trapScope = ctx.ScopedFocusOwner(searchPanelId, /*trapTab=*/true);
                        constexpr keel::CallSite kFindLoc = keel::CallSite::current();
                        const Id findInputId = ctx.PeekNextChildId(kFindLoc);
                        st.lastSearchInputId = findInputId;
                        if (st.pendingSearchFocus) {
                            ctx.BindFocusOwner(id, findInputId, /*trapTab=*/false);
                            ctx.BindFocusOwner(searchPanelId, findInputId, /*trapTab=*/true);
                            ctx.RequestFocus(findInputId, FocusReason::Keyboard);
                            st.pendingSearchFocus = false;
                        }
                        if (st.syncSearchEditBuffer) {
                            st.syncSearchEditBuffer = false;
                            if (ctx.IsFocused(findInputId) || ctx.HasActiveTextEdit(findInputId)) {
                                ctx.EnsureTextEdit(findInputId, st.searchQuery.as_ref(), /*multiline=*/false, effectiveDisabled);
                                ctx.SetTextEditBuffer(findInputId, st.searchQuery.as_ref());
                                ctx.SetTextEditCursor(findInputId, st.searchQuery.size(), 0u);
                            }
                        }
                        const Response findRes = guikit::InputField(ctx, st.searchQuery, {
                            .placeholder = uiStr.findPlaceholder,
                            .selectAllOnFocus = true,
                            .blurOnSubmit = false,
                            .blurOnCancel = false,
                            .showPlaceholderWhenFocused = true,
                            .disabled = effectiveDisabled,
                            .size = tbSize,
                            .width = AxisSize::Fixed(findInputW)
                        }, kFindLoc);
                        if (findRes.changed) {
                            queryEdited = true;
                        }
                        if (findRes.submitted) {
                            findEnterSubmitted = true;
                        }
                    }

                    if (queryEdited) {
                        RebuildSearchMatches(buffer, st, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes);
                        st.searchActiveIdx = 0u;
                        if (!st.searchMatches.empty()) {
                            scrollToSearchMatch(0u);
                        }
                        ctx.RequestRepaint(2);
                    }

                    char cntBuf[32]{};
                    const keel::StringRef cntStr = st.searchQuery.empty()
                        ? keel::StringRef("0/0")
                        : (st.searchMatches.empty()
                            ? keel::StringRef("0/0")
                            : keel::format_buf(cntBuf, "{}/{}", st.searchActiveIdx + 1u, st.searchMatches.size()));
                    const UiVariant cntVar = (!st.searchQuery.empty() && st.searchMatches.empty())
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
                        .icon = Icon::ChevronUp(),
                        .square = true,
                        .focusable = false,
                        .tooltip = ctx.FormatTooltip("Previous Match", KeyAction::FindPrev),
                        .disabled = effectiveDisabled || st.searchMatches.empty(),
                        .size = tbSize,
                        .style = ButtonStyle::Ghost
                    })) {
                        if (!st.searchMatches.empty()) {
                            st.searchActiveIdx = (st.searchActiveIdx == 0u)
                                ? (st.searchMatches.size() - 1u)
                                : (st.searchActiveIdx - 1u);
                            scrollToSearchMatch(st.searchActiveIdx);
                        }
                    }

                    if (guikit::Button(ctx, {
                        .icon = Icon::ChevronDown(),
                        .square = true,
                        .focusable = false,
                        .tooltip = ctx.FormatTooltip("Next Match", KeyAction::FindNext),
                        .disabled = effectiveDisabled || st.searchMatches.empty(),
                        .size = tbSize,
                        .style = ButtonStyle::Ghost
                    })) {
                        if (!st.searchMatches.empty()) {
                            st.searchActiveIdx = (st.searchActiveIdx + 1u) % st.searchMatches.size();
                            scrollToSearchMatch(st.searchActiveIdx);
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
                        closeSearchRequested = true;
                    }
                }
            }
        }
        ctx.PopContainer(node);

        consoleDirectFocused = !effectiveDisabled && ctx.IsFocused(id);
        isFocused = !effectiveDisabled && ctx.IsFocusWithin(id);
        res.focused = isFocused;

        if (findEnterSubmitted) {
            if (!st.searchMatches.empty()) {
                st.searchActiveIdx = (st.searchActiveIdx + 1u) % st.searchMatches.size();
                scrollToSearchMatch(st.searchActiveIdx);
            }
        } else if (st.lastSearchInputId.IsValid() && ctx.IsFocused(st.lastSearchInputId)) {
            KeyModifiers eMods{};
            if ((ctx.ConsumeKey(Key::Enter, eMods) || ctx.ConsumeKey(Key::NumpadEnter, eMods)) && eMods.shift) {
                if (!st.searchMatches.empty()) {
                    st.searchActiveIdx = (st.searchActiveIdx == 0u)
                        ? (st.searchMatches.size() - 1u)
                        : (st.searchActiveIdx - 1u);
                    scrollToSearchMatch(st.searchActiveIdx);
                }
            }
        }

        if (closeSearchRequested || (isFocused && !consoleDirectFocused && ctx.ConsumeAction(KeyAction::Cancel))) {
            st.searchOpen = false;
            st.pendingSearchFocus = false;
            st.lastSearchBarRect = {};
            node->clipChildren = false;
            if (overlayNode != nullptr && overlayNode->parent == node) {
                node->RemoveChild(overlayNode);
                overlayNode = nullptr;
            }
            ctx.RequestFocus(id, FocusReason::Keyboard);
            consoleDirectFocused = !effectiveDisabled && ctx.IsFocused(id);
            isFocused = !effectiveDisabled && ctx.IsFocusWithin(id);
            res.focused = isFocused;
            ctx.RequestRepaint(2);
        }
    }

    // Keyboard Zoom shortcuts (`Ctrl+=/-`, `Ctrl+0`) while composite FocusWithin is in Search InputField
    if (!effectiveDisabled && isFocused && !consoleDirectFocused && opts.enableZoom) {
        const keel::f32 zNow = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
        if (ctx.ConsumeAction(KeyAction::ZoomIn)) {
            applyZoomChange(zNow + ConsoleBuffer::kZoomStep, vgeom.maxScroll);
            ctx.RequestRepaint(2);
        } else if (ctx.ConsumeAction(KeyAction::ZoomOut)) {
            applyZoomChange(zNow - ConsoleBuffer::kZoomStep, vgeom.maxScroll);
            ctx.RequestRepaint(2);
        } else if (ctx.ConsumeAction(KeyAction::ZoomReset)) {
            applyZoomChange(1.0f, vgeom.maxScroll);
            ctx.RequestRepaint(2);
        }
    }

    // Direct Console REPL & Transcript Keyboard / Text Input Handling
    if (!effectiveDisabled && consoleDirectFocused) {
        const bool textWritable = interactivePrompt;
        ctx.RegisterCustomTextEdit(id, /*multiline=*/true, /*readOnly=*/!textWritable);
        if (textWritable && res.rect.w > 0.0f && res.rect.h > 0.0f) {
            const ConsoleTextPos cpos = PromptByteToPos(
                buffer, st, filteredCount, livePrompt, contPrompt, buffer.Cursor()
            );
            const keel::String cLine = BuildVisibleLineText(
                buffer, st, cpos.line, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
            );
            keel::f32 imeX = textRect.x - st.scrollX +
                             MeasureMonoWidth(canvas, cLine.as_ref().substr(0u, keel::min(cpos.col, cLine.size())), fontSize);
            keel::f32 imeY = textRect.y + keel::as<keel::f32>(cpos.line) * lineHeight - st.scrollY;
            if (opts.wordWrap && cpos.line + 1u < st.lineFirstWrapRow.size() && !st.wrappedRows.empty()) {
                const keel::usize r0 = st.lineFirstWrapRow[cpos.line];
                const keel::usize r1 = st.lineFirstWrapRow[cpos.line + 1u];
                keel::usize targetRow = r0;
                for (keel::usize r = r0; r < r1 && r < st.wrappedRows.size(); ++r) {
                    const ConsoleWrappedSegment& seg = st.wrappedRows[r];
                    if (cpos.col >= seg.byteStart && (cpos.col < seg.byteStart + seg.byteLen || r + 1u == r1)) {
                        targetRow = r;
                        break;
                    }
                }
                if (targetRow < st.wrappedRows.size()) {
                    const ConsoleWrappedSegment& seg = st.wrappedRows[targetRow];
                    const keel::usize clampedCol = keel::clamp(cpos.col, seg.byteStart, cLine.size());
                    imeX = textRect.x + MeasureMonoWidth(
                        canvas, cLine.as_ref().substr(seg.byteStart, clampedCol - seg.byteStart), fontSize
                    );
                    imeY = textRect.y + keel::as<keel::f32>(targetRow) * lineHeight - st.scrollY;
                }
            }
            const Rect caretTarget(
                keel::clamp(imeX, textRect.x, textRect.Right()),
                keel::clamp(imeY, textRect.y, keel::max(textRect.y, textRect.Bottom() - lineHeight)),
                2.0f,
                lineHeight
            );
            ctx.SetImeTargetRect(caretTarget);
        }

        if (interactivePrompt) {
            const keel::Array<keel::String> pendingText = ctx.ConsumePendingTextInput();
            for (keel::usize i = 0u; i < pendingText.size(); ++i) {
                if (!pendingText[i].empty()) {
                    insertIntoPrompt(pendingText[i].as_ref());
                    if (buffer.HasCompletions()) {
                        buffer.ClearCompletions();
                        st.wasCompPopupOpen = false;
                        if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                    }
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    res.inputChanged = true;
                }
            }
        } else {
            keel::discard(ctx.ConsumePendingTextInput());
        }

        ctx.ProcessPendingKeys([&](Key key, KeyModifiers mods) -> bool {
            // Tab-completion popup keyboard navigation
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
                if (ctx.MatchesAction(KeyAction::MoveDown, key, mods)) {
                    st.compSelectedIdx = (st.compSelectedIdx + 1u) % nComp;
                    ensureCompVisible();
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctx.MatchesAction(KeyAction::MoveUp, key, mods)) {
                    st.compSelectedIdx = (st.compSelectedIdx == 0u) ? (nComp - 1u) : (st.compSelectedIdx - 1u);
                    ensureCompVisible();
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctx.MatchesAction(KeyAction::Indent, key, mods) ||
                    ctx.MatchesAction(KeyAction::Confirm, key, mods)) {
                    ConsoleInternalAccess::AcceptCompletion(buffer, st.compSelectedIdx);
                    st.wasCompPopupOpen = false;
                    if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                    st.pendingEnsureCaretX = true;
                    scrollToPromptNow = true;
                    res.inputChanged = true;
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctx.MatchesAction(KeyAction::Cancel, key, mods)) {
                    buffer.ClearCompletions();
                    st.wasCompPopupOpen = false;
                    if (ctx.IsPopupOpen(id)) ctx.ClosePopup();
                    ctx.RequestRepaint(2);
                    return true;
                }
            }

            // Keyboard Zoom (`KeyAction::ZoomIn`, `ZoomOut`, `ZoomReset`)
            if (opts.enableZoom) {
                const keel::f32 zNow = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
                if (ctx.MatchesAction(KeyAction::ZoomIn, key, mods)) {
                    applyZoomChange(zNow + ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctx.MatchesAction(KeyAction::ZoomOut, key, mods)) {
                    applyZoomChange(zNow - ConsoleBuffer::kZoomStep, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                    return true;
                }
                if (ctx.MatchesAction(KeyAction::ZoomReset, key, mods)) {
                    applyZoomChange(1.0f, vgeom.maxScroll);
                    ctx.RequestRepaint(2);
                    return true;
                }
            }

            // Smart `KeyAction::Copy` / POSIX `Ctrl+C`: copy selection if non-empty, otherwise cancel paste queue / request interrupt
            const bool isCopyAction = ctx.MatchesAction(KeyAction::Copy, key, mods);
            const bool isPosixInterrupt = mods.ctrl && !mods.alt && !mods.shift && key == Key::C;
            if (isCopyAction || isPosixInterrupt) {
                if (HasConsoleSelection(st) && isCopyAction) {
                    const keel::String sel = extractSelection();
                    if (!sel.empty()) {
                        ctx.SetClipboardText(sel.as_ref());
                    }
                    return true;
                }
                if (!HasConsoleSelection(st)) {
                    ClearPendingPasteQueue(st);
                    if (opts.busy) {
                        res.interruptRequested = true;
                    }
                    return true;
                }
            }

            // `KeyAction::SelectAll`: first selects current prompt command (across all prompt lines), second selects entire console transcript
            if (ctx.MatchesAction(KeyAction::SelectAll, key, mods)) {
                const ConsoleTextPos promptStartPos = ConsoleTextPos{.line = promptLineIdx, .col = pfxLen};
                const ConsoleTextPos promptEndPos = interactivePrompt
                    ? PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, buffer.Input().size())
                    : promptStartPos;
                const bool promptAllSelected =
                    interactivePrompt && !buffer.Input().empty() && HasConsoleSelection(st) &&
                    ((st.selAnchor.line == promptStartPos.line && st.selAnchor.col == promptStartPos.col &&
                      st.selActive.line == promptEndPos.line && st.selActive.col == promptEndPos.col) ||
                     (st.selActive.line == promptStartPos.line && st.selActive.col == promptStartPos.col &&
                      st.selAnchor.line == promptEndPos.line && st.selAnchor.col == promptEndPos.col));
                if (interactivePrompt && !buffer.Input().empty() && !promptAllSelected) {
                    st.hasSel = true;
                    st.selAnchor = promptStartPos;
                    st.selActive = promptEndPos;
                    ConsoleInternalAccess::MutateInputRaw(
                        buffer,
                        keel::String::from(buffer.Input()),
                        buffer.Input().size()
                    );
                    st.historyJustRecalled = false;
                    st.preferredCaretX = -1.0f;
                    st.pendingEnsureCaretX = true;
                } else if (totalVisLines > 0u) {
                    const keel::usize curTotalVis = filteredCount + PromptLineCount(buffer, st, interactivePrompt);
                    const keel::usize lastLen = VisibleLineByteLength(
                        buffer, st, curTotalVis - 1u, interactivePrompt, livePrompt, contPrompt, opts.showPrefixes
                    );
                    st.hasSel = true;
                    st.selAnchor = ConsoleTextPos{.line = 0u, .col = 0u};
                    st.selActive = ConsoleTextPos{.line = curTotalVis - 1u, .col = lastLen};
                }
                ctx.RequestRepaint(2);
                return true;
            }

            // Page scrolling
            if (ctx.MatchesAction(KeyAction::MovePageUp, key, mods)) {
                st.scrollY = keel::max(0.0f, st.scrollY - keel::max(lineHeight, textRect.h - lineHeight));
                ctx.RequestRepaint(2);
                return true;
            }
            if (ctx.MatchesAction(KeyAction::MovePageDown, key, mods)) {
                st.scrollY = keel::min(vgeom.maxScroll, st.scrollY + keel::max(lineHeight, textRect.h - lineHeight));
                if (st.scrollY >= vgeom.maxScroll - 6.0f) {
                    st.unreadBelow = false;
                }
                ctx.RequestRepaint(2);
                return true;
            }

            if (!interactivePrompt) {
                if (st.searchOpen && ctx.MatchesAction(KeyAction::Cancel, key, mods)) {
                    st.searchOpen = false;
                    st.pendingSearchFocus = false;
                    st.lastSearchBarRect = {};
                    node->clipChildren = false;
                    if (overlayNode != nullptr && overlayNode->parent == node) {
                        node->RemoveChild(overlayNode);
                        overlayNode = nullptr;
                    }
                    ctx.RequestRepaint(2);
                    return true;
                }
                return false;
            }

            // Clipboard Paste (`KeyAction::Paste`)
            if (ctx.MatchesAction(KeyAction::Paste, key, mods)) {
                pasteClipboard();
                return true;
            }

            // Clipboard Cut (`KeyAction::Cut`)
            if (ctx.MatchesAction(KeyAction::Cut, key, mods)) {
                if (HasConsoleSelection(st)) {
                    const keel::String sel = extractSelection();
                    if (!sel.empty()) {
                        ctx.SetClipboardText(sel.as_ref());
                    }
                    if (deletePromptSelectionIfAny()) {
                        st.pendingEnsureCaretX = true;
                        st.pendingEnsureCaretY = true;
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        res.inputChanged = true;
                    }
                }
                return true;
            }

            // Multi-line Enter handling (`Shift+Enter` newline, `Primary+Enter` force-submit, `Enter` auto-continue/submit)
            if (key == Key::Enter || key == Key::NumpadEnter) {
                if (mods.shift && !mods.IsPrimary() && !mods.alt) {
                    if (opts.multilineMode != ConsoleMultilineMode::SingleLine) {
                        insertNewlineWithAutoIndent();
                        buffer.ClearCompletions();
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        res.inputChanged = true;
                    } else {
                        submitPromptCommand();
                    }
                    return true;
                }
                if (mods.IsPrimary() && !mods.alt) {
                    submitPromptCommand();
                    return true;
                }
                if (!mods.Any()) {
                    const bool shouldContinue =
                        (opts.multilineMode == ConsoleMultilineMode::Auto) &&
                        !IsConsoleInputComplete(opts, buffer.Input());
                    if (shouldContinue) {
                        insertNewlineWithAutoIndent();
                        buffer.ClearCompletions();
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        res.inputChanged = true;
                    } else {
                        submitPromptCommand();
                    }
                    return true;
                }
            }

            static constexpr KeyAction kPromptActions[] = {
                KeyAction::Confirm,
                KeyAction::Cancel,
                KeyAction::DeletePrevWord,
                KeyAction::DeletePrevChar,
                KeyAction::DeleteNextWord,
                KeyAction::DeleteNextChar,
                KeyAction::MoveWordLeft,
                KeyAction::SelectWordLeft,
                KeyAction::MoveLeft,
                KeyAction::SelectLeft,
                KeyAction::MoveWordRight,
                KeyAction::SelectWordRight,
                KeyAction::MoveRight,
                KeyAction::SelectRight,
                KeyAction::MoveLineStart,
                KeyAction::SelectLineStart,
                KeyAction::MoveLineEnd,
                KeyAction::SelectLineEnd,
                KeyAction::MoveDocStart,
                KeyAction::SelectDocStart,
                KeyAction::MoveDocEnd,
                KeyAction::SelectDocEnd,
                KeyAction::MoveUp,
                KeyAction::SelectUp,
                KeyAction::MoveDown,
                KeyAction::SelectDown,
                KeyAction::Indent
            };
            const KeyAction promptAct = ctx.ResolveActionIn(key, mods, kPromptActions);
            switch (promptAct) {
                case KeyAction::Confirm: {
                    const bool shouldContinue =
                        (opts.multilineMode == ConsoleMultilineMode::Auto) &&
                        !IsConsoleInputComplete(opts, buffer.Input());
                    if (shouldContinue) {
                        insertNewlineWithAutoIndent();
                        buffer.ClearCompletions();
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        res.inputChanged = true;
                    } else {
                        submitPromptCommand();
                    }
                    return true;
                }

                case KeyAction::Cancel:
                    if (st.searchOpen) {
                        st.searchOpen = false;
                        st.pendingSearchFocus = false;
                        st.lastSearchBarRect = {};
                        node->clipChildren = false;
                        if (overlayNode != nullptr && overlayNode->parent == node) {
                            node->RemoveChild(overlayNode);
                            overlayNode = nullptr;
                        }
                        ctx.RequestRepaint(2);
                    } else if (!buffer.Input().empty() || HasConsoleSelection(st)) {
                        buffer.ClearInput();
                        ClearConsoleSelection(st);
                        st.browsingHistory = false;
                        st.historyJustRecalled = false;
                        st.preferredCaretX = -1.0f;
                        st.historyPrefix.clear();
                        st.scrollX = 0.0f;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    return true;

                case KeyAction::DeletePrevChar:
                case KeyAction::DeletePrevWord: {
                    if (HasConsoleSelection(st)) {
                        if (deletePromptSelectionIfAny()) {
                            buffer.ClearCompletions();
                            st.browsingHistory = false;
                            st.historyJustRecalled = false;
                            st.preferredCaretX = -1.0f;
                            st.pendingEnsureCaretX = true;
                            st.pendingEnsureCaretY = true;
                            ctx.ResetCursorBlink();
                            ctx.RequestRepaint(2);
                            res.inputChanged = true;
                            return true;
                        }
                    }
                    const keel::StringRef curIn = buffer.Input();
                    if (buffer.Cursor() > 0u) {
                        const keel::usize delFrom = (promptAct == KeyAction::DeletePrevWord)
                            ? PrevWordPos(curIn, buffer.Cursor())
                            : PrevUtf8Pos(curIn, buffer.Cursor());
                        keel::String next = keel::String::from(curIn.substr(0u, delFrom));
                        next.append(curIn.substr(buffer.Cursor()));
                        ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), delFrom);
                        buffer.ClearCompletions();
                        st.browsingHistory = false;
                        st.historyJustRecalled = false;
                        st.preferredCaretX = -1.0f;
                        st.pendingEnsureCaretX = true;
                        st.pendingEnsureCaretY = true;
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        res.inputChanged = true;
                    }
                    return true;
                }

                case KeyAction::DeleteNextChar:
                case KeyAction::DeleteNextWord: {
                    if (HasConsoleSelection(st)) {
                        if (deletePromptSelectionIfAny()) {
                            buffer.ClearCompletions();
                            st.browsingHistory = false;
                            st.historyJustRecalled = false;
                            st.preferredCaretX = -1.0f;
                            st.pendingEnsureCaretX = true;
                            st.pendingEnsureCaretY = true;
                            ctx.ResetCursorBlink();
                            ctx.RequestRepaint(2);
                            res.inputChanged = true;
                            return true;
                        }
                    }
                    const keel::StringRef curIn = buffer.Input();
                    if (buffer.Cursor() < curIn.size()) {
                        const keel::usize delTo = (promptAct == KeyAction::DeleteNextWord)
                            ? NextWordPos(curIn, buffer.Cursor())
                            : NextUtf8Pos(curIn, buffer.Cursor());
                        keel::String next = keel::String::from(curIn.substr(0u, buffer.Cursor()));
                        next.append(curIn.substr(delTo));
                        ConsoleInternalAccess::MutateInputRaw(buffer, keel::move(next), buffer.Cursor());
                        buffer.ClearCompletions();
                        st.browsingHistory = false;
                        st.historyJustRecalled = false;
                        st.preferredCaretX = -1.0f;
                        st.pendingEnsureCaretX = true;
                        st.pendingEnsureCaretY = true;
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        res.inputChanged = true;
                    }
                    return true;
                }

                case KeyAction::MoveLeft:
                case KeyAction::SelectLeft:
                case KeyAction::MoveWordLeft:
                case KeyAction::SelectWordLeft: {
                    const bool byWord = (promptAct == KeyAction::MoveWordLeft || promptAct == KeyAction::SelectWordLeft);
                    const bool extSel = (promptAct == KeyAction::SelectLeft || promptAct == KeyAction::SelectWordLeft);
                    const keel::usize target = byWord
                        ? PrevWordPos(buffer.Input(), buffer.Cursor())
                        : PrevUtf8Pos(buffer.Input(), buffer.Cursor());
                    setPromptCaret(target, extSel);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    return true;
                }

                case KeyAction::MoveRight:
                case KeyAction::SelectRight:
                case KeyAction::MoveWordRight:
                case KeyAction::SelectWordRight: {
                    const bool byWord = (promptAct == KeyAction::MoveWordRight || promptAct == KeyAction::SelectWordRight);
                    const bool extSel = (promptAct == KeyAction::SelectRight || promptAct == KeyAction::SelectWordRight);
                    const keel::usize target = byWord
                        ? NextWordPos(buffer.Input(), buffer.Cursor())
                        : NextUtf8Pos(buffer.Input(), buffer.Cursor());
                    setPromptCaret(target, extSel);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    return true;
                }

                case KeyAction::MoveLineStart:
                case KeyAction::SelectLineStart: {
                    EnsurePromptLines(buffer, st);
                    const ConsoleTextPos cpos = PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, buffer.Cursor());
                    const keel::usize sub = (cpos.line >= filteredCount && (cpos.line - filteredCount) < st.promptLines.size())
                        ? (cpos.line - filteredCount)
                        : 0u;
                    setPromptCaret(st.promptLines[sub].startByte, promptAct == KeyAction::SelectLineStart);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    return true;
                }

                case KeyAction::MoveLineEnd:
                case KeyAction::SelectLineEnd: {
                    EnsurePromptLines(buffer, st);
                    const ConsoleTextPos cpos = PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, buffer.Cursor());
                    const keel::usize sub = (cpos.line >= filteredCount && (cpos.line - filteredCount) < st.promptLines.size())
                        ? (cpos.line - filteredCount)
                        : 0u;
                    const auto& sp = st.promptLines[sub];
                    setPromptCaret(sp.startByte + sp.lenBytes, promptAct == KeyAction::SelectLineEnd);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    return true;
                }

                case KeyAction::MoveDocStart:
                case KeyAction::SelectDocStart:
                    setPromptCaret(0u, promptAct == KeyAction::SelectDocStart);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    return true;

                case KeyAction::MoveDocEnd:
                case KeyAction::SelectDocEnd:
                    setPromptCaret(buffer.Input().size(), promptAct == KeyAction::SelectDocEnd);
                    ctx.ResetCursorBlink();
                    ctx.RequestRepaint(2);
                    return true;

                case KeyAction::MoveUp:
                case KeyAction::SelectUp: {
                    const bool extSel = (promptAct == KeyAction::SelectUp);
                    EnsurePromptLines(buffer, st);
                    const ConsoleTextPos cpos = PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, buffer.Cursor());
                    const keel::usize sub = (cpos.line >= filteredCount && (cpos.line - filteredCount) < st.promptLines.size())
                        ? (cpos.line - filteredCount)
                        : 0u;

                    // Inside a multi-line prompt: move caret up one line unless actively cycling history
                    if (sub > 0u && (extSel || !(st.browsingHistory && st.historyJustRecalled))) {
                        const auto& curSp = st.promptLines[sub];
                        const keel::usize curCol = keel::min(
                            buffer.Cursor() >= curSp.startByte ? (buffer.Cursor() - curSp.startByte) : 0u,
                            curSp.lenBytes
                        );
                        if (st.preferredCaretX < 0.0f) {
                            st.preferredCaretX = MeasureMonoWidth(
                                canvas,
                                buffer.Input().substr(curSp.startByte, curCol),
                                fontSize
                            );
                        }
                        const auto& prevSp = st.promptLines[sub - 1u];
                        const keel::usize targetCol = HitTestMonoCol(
                            canvas,
                            buffer.Input().substr(prevSp.startByte, prevSp.lenBytes),
                            st.preferredCaretX,
                            fontSize
                        );
                        setPromptCaret(prevSp.startByte + targetCol, extSel, /*preservePreferredX=*/true);
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        return true;
                    }

                    if (extSel) {
                        setPromptCaret(0u, true);
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        return true;
                    }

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
                                st.historyJustRecalled = true;
                                st.preferredCaretX = -1.0f;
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

                case KeyAction::MoveDown:
                case KeyAction::SelectDown: {
                    const bool extSel = (promptAct == KeyAction::SelectDown);
                    EnsurePromptLines(buffer, st);
                    const ConsoleTextPos cpos = PromptByteToPos(buffer, st, filteredCount, livePrompt, contPrompt, buffer.Cursor());
                    const keel::usize sub = (cpos.line >= filteredCount && (cpos.line - filteredCount) < st.promptLines.size())
                        ? (cpos.line - filteredCount)
                        : 0u;

                    // Inside a multi-line prompt: move caret down one line unless actively cycling history
                    if (sub + 1u < st.promptLines.size() && (extSel || !(st.browsingHistory && st.historyJustRecalled))) {
                        const auto& curSp = st.promptLines[sub];
                        const keel::usize curCol = keel::min(
                            buffer.Cursor() >= curSp.startByte ? (buffer.Cursor() - curSp.startByte) : 0u,
                            curSp.lenBytes
                        );
                        if (st.preferredCaretX < 0.0f) {
                            st.preferredCaretX = MeasureMonoWidth(
                                canvas,
                                buffer.Input().substr(curSp.startByte, curCol),
                                fontSize
                            );
                        }
                        const auto& nextSp = st.promptLines[sub + 1u];
                        const keel::usize targetCol = HitTestMonoCol(
                            canvas,
                            buffer.Input().substr(nextSp.startByte, nextSp.lenBytes),
                            st.preferredCaretX,
                            fontSize
                        );
                        setPromptCaret(nextSp.startByte + targetCol, extSel, /*preservePreferredX=*/true);
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        return true;
                    }

                    if (extSel) {
                        setPromptCaret(buffer.Input().size(), true);
                        ctx.ResetCursorBlink();
                        ctx.RequestRepaint(2);
                        return true;
                    }

                    if (st.browsingHistory) {
                        const keel::ArrayRef<keel::String> hist = buffer.History();
                        keel::usize idx = st.historyIdx + 1u;
                        bool found = false;
                        while (idx < hist.size()) {
                            if (st.historyPrefix.empty() ||
                                hist[idx].as_ref().starts_with(st.historyPrefix.as_ref())) {
                                st.historyIdx = idx;
                                st.historyJustRecalled = true;
                                st.preferredCaretX = -1.0f;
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
                            st.historyJustRecalled = false;
                            st.preferredCaretX = -1.0f;
                            st.historyPrefix.clear();
                        }
                        ClearConsoleSelection(st);
                        st.pendingEnsureCaretX = true;
                        scrollToPromptNow = true;
                        res.inputChanged = true;
                    }
                    return true;
                }

                case KeyAction::Indent:
                    res.completionRequested = true;
                    res.completionInput = ctx.AllocString(buffer.Input());
                    res.completionCursor = buffer.Cursor();
                    ctx.RequestRepaint(2);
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

    if (scrollToPromptNow) {
        if (hadLayoutBounds) {
            st.scrollY = vgeom.maxScroll;
        }
        st.pendingScrollBottom = true;
        st.unreadBelow = false;
        ctx.ResetCursorBlink();
        ctx.RequestRepaint(2);
    }

    // Create & populate `NodeType::Console` scene-graph node
    ConsoleOptions optsCopy = opts;
    optsCopy.contextMenu = nullptr;
    optsCopy.isInputComplete = nullptr;
    optsCopy.prompt = ctx.AllocText(opts.prompt);
    optsCopy.continuationPrompt = ctx.AllocText(opts.continuationPrompt);
    optsCopy.emptyPlaceholder = ctx.AllocText(opts.emptyPlaceholder);
    optsCopy.text = ctx.AllocText(opts.text);
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }

    const ControlSpec ctrl = EffectiveConsoleControl(optsCopy, activeSize, theme);

    auto* payload = ctx.AllocPayload<ConsoleRenderPayload>();
    payload->buffer = &buffer;
    payload->state = &st;
    payload->ctx = &ctx;
    payload->id = id;
    payload->opts = optsCopy;
    payload->livePrompt = optsCopy.prompt.text;
    payload->contPrompt = optsCopy.continuationPrompt.text;
    payload->showPrompt = interactivePrompt;
    payload->effectiveDisabled = effectiveDisabled;
    payload->zoom = forceReadOnly ? st.readOnlyZoom : buffer.Zoom();
    payload->fontSize = fontSize;
    payload->lineHeight = lineHeight;
    payload->contentW = contentW;
    payload->totalLinesF = keel::as<keel::f32>(filteredCount + PromptLineCount(buffer, st, interactivePrompt));
    payload->sbMetrics = sbMetrics;
    payload->sbReserve = sbReserve;
    payload->strings = uiStr;
    payload->newOutputLabel = ctx.AllocString(newOutputLabel);
    node->SetPayload(payload);
    node->visualHash = ComputeConsoleVisualHash(buffer, st, *payload, res.hovered, res.focused);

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

    // Synchronize post-`Console(...)` immediate-mode mutations (`if (resp.submitted) buffer.Clear()` /
    // `buffer.AppendOutput(...)` / `buffer.SetCompletions(...)` / `buffer.ScrollToBottom()` / `buffer.RequestFocus()`)
    // and materialize the Caret Tab-Completion Popup against solved `node->computedRect` with zero frame lag.
    const keel::u64 buildInRev = buffer.InputRevision();
    const keel::u64 buildCompRev = ConsoleInternalAccess::CompletionRevision(buffer);
    ctx.OnAfterLayout([node, overlayNode, payload, &ctx, &buffer, forceReadOnly, id, activeSize, hadLayoutBounds, buildInRev, buildCompRev]() {
        if (!node || !payload || !payload->state) return;
        ConsolePersistState& s = *payload->state;
        const Rect newSearchRect = (overlayNode != nullptr && s.searchOpen && payload->opts.enableSearch)
            ? overlayNode->computedRect
            : Rect{};
        const bool searchRectChanged =
            keel::abs(newSearchRect.x - s.lastSearchBarRect.x) > 0.05f ||
            keel::abs(newSearchRect.y - s.lastSearchBarRect.y) > 0.05f ||
            keel::abs(newSearchRect.w - s.lastSearchBarRect.w) > 0.05f ||
            keel::abs(newSearchRect.h - s.lastSearchBarRect.h) > 0.05f;
        s.lastSearchBarRect = newSearchRect;

        const bool clearPending  = (buffer.ClearEpoch() != s.seenClearEpoch);
        const bool revPending    = clearPending || (buffer.Revision() != s.lastFilterRev) || (s.lastFilterMask != payload->opts.filterMask);
        const bool inChanged     = (buffer.InputRevision() != buildInRev);
        const bool compChanged   = (ConsoleInternalAccess::CompletionRevision(buffer) != buildCompRev);
        const bool scrollPending = (buffer.ScrollToBottomEpoch() != s.seenScrollEpoch);
        const bool focusPending  = (buffer.FocusEpoch() != s.seenFocusEpoch);
        const bool zoomPending   = (!forceReadOnly && keel::abs(buffer.Zoom() - payload->zoom) > 0.001f);
        const bool wantCompPopup = !payload->effectiveDisabled && payload->showPrompt && buffer.Completions().size() > 1u;
        const bool needCloseComp = !wantCompPopup && s.wasCompPopupOpen;

        if (hadLayoutBounds && !revPending && !inChanged && !compChanged && !scrollPending &&
            !focusPending && !zoomPending && !s.pendingScrollBottom && !s.pendingEnsureCaretX &&
            !s.pendingEnsureCaretY && !wantCompPopup && !needCloseComp) {
            if (searchRectChanged) {
                const bool focusedAfter = !payload->effectiveDisabled && ctx.IsFocusWithin(id);
                node->visualHash = ComputeConsoleVisualHash(buffer, s, *payload, node->hovered, focusedAfter);
            }
            return;
        }

        const ConsoleSyncFlags sync = SyncConsoleBufferState(
            ctx, id, buffer, s, payload->opts, forceReadOnly, payload->effectiveDisabled
        );
        if (sync.focusChanged) {
            node->focused = !payload->effectiveDisabled && ctx.IsFocusVisible(id);
        }

        if (inChanged) {
            s.pendingEnsureCaretX = true;
            if (payload->opts.autoScroll) {
                s.pendingScrollBottom = true;
                s.unreadBelow = false;
            }
        }

        const UiTheme& th = ctx.GetTheme();
        if (sync.zoomChanged) {
            payload->zoom = s.lastAppliedZoom;
            const keel::f32 baseFs = keel::max(10.0f, th.ResolveFontSize(payload->opts.text, TextRole::CodeMedium, node->uiSize));
            payload->fontSize = keel::round(baseFs * payload->zoom * 2.0f) * 0.5f;
            payload->lineHeight = keel::max(payload->fontSize + 4.0f, keel::round(th.GetLineHeight(payload->fontSize)));
        }

        ICanvas* c = ctx.GetCanvas();
        const Padding postPad = ResolveConsolePadding(payload->opts, node->uiSize, th);
        const keel::usize filtCount = s.filteredIndices.size();
        const keel::usize visLines = filtCount + PromptLineCount(buffer, s, payload->showPrompt);
        payload->totalLinesF = keel::as<keel::f32>(visLines);

        if (!payload->opts.wordWrap) {
            const keel::f32 maxHistW = ComputeMaxHistoryWidth(
                buffer, s, c, payload->fontSize, payload->opts.showPrefixes
            );
            const keel::f32 prW = payload->showPrompt
                ? ComputeMaxPromptWidth(buffer, s, c, payload->livePrompt, payload->contPrompt, payload->fontSize)
                : 0.0f;
            payload->contentW = keel::max(maxHistW, prW) + postPad.Horizontal();
        } else {
            payload->contentW = 0.0f;
        }

        const Rect bounds = node->computedRect;
        if (bounds.w > 1.0f && bounds.h > 1.0f) {
            keel::usize rows = visLines;
            if (payload->opts.wordWrap) {
                if (visLines > 0u) {
                    const keel::f32 wrapW = keel::max(48.0f, bounds.w - postPad.left - payload->sbReserve);
                    EnsureWrappedLayout(
                        buffer, s, true, wrapW, payload->fontSize,
                        payload->showPrompt, payload->livePrompt, payload->contPrompt, payload->opts.showPrefixes, c
                    );
                    rows = s.wrappedRows.size();
                } else {
                    s.wrappedRows.clear();
                    s.lineFirstWrapRow.clear();
                    s.cachedWrapKey = 0u;
                }
            }
            const keel::f32 postInset = FieldFrame::ResolveContentInset(th, payload->opts.style, payload->opts.border, c);
            const Rect postInner(
                bounds.x + postInset,
                bounds.y + postInset,
                keel::max(0.0f, bounds.w - postInset * 2.0f),
                keel::max(0.0f, bounds.h - postInset * 2.0f)
            );
            const keel::f32 rawH = keel::as<keel::f32>(rows) * payload->lineHeight + postPad.Vertical();
            const bool estV = rawH > postInner.h + 0.5f;
            const bool needH = !payload->opts.wordWrap &&
                               ((payload->contentW + (estV ? payload->sbReserve : 0.0f)) > postInner.w + 0.5f);
            const keel::f32 totH = rawH + (needH ? payload->sbReserve : 0.0f);
            const bool needV = totH > postInner.h + 0.5f;
            const keel::f32 vCorner = needH ? (payload->sbMetrics.trackWidth + payload->sbMetrics.margin) : 0.0f;
            const keel::f32 hCorner = needV ? (payload->sbMetrics.trackWidth + payload->sbMetrics.margin) : 0.0f;
            const keel::f32 effContentW = payload->opts.wordWrap
                ? 0.0f
                : (payload->contentW + (needV ? payload->sbReserve : 0.0f));

            const ScrollbarGeometry hg = Scrollbar::ComputeHorizontal(
                postInner, effContentW, s.scrollX, payload->sbMetrics, th.scrollbarStyle, hCorner
            );
            const ScrollbarGeometry vg = Scrollbar::ComputeVertical(
                postInner, totH, s.scrollY, payload->sbMetrics, th.scrollbarStyle, vCorner
            );
            s.lastMaxScrollY = vg.maxScroll;
            if (s.pendingScrollBottom) {
                s.scrollY = vg.maxScroll;
                s.pendingScrollBottom = false;
                s.unreadBelow = false;
            } else {
                s.scrollY = keel::clamp(s.scrollY, 0.0f, vg.maxScroll);
            }
            s.scrollX = payload->opts.wordWrap ? 0.0f : keel::clamp(s.scrollX, 0.0f, hg.maxScroll);

            const keel::f32 rInset = vg.visible ? payload->sbReserve : postPad.right;
            const keel::f32 bInset = hg.visible ? payload->sbReserve : postPad.bottom;
            const Rect tRect(
                bounds.x + postPad.left,
                bounds.y + postPad.top,
                keel::max(1.0f, bounds.w - postPad.left - rInset),
                keel::max(1.0f, bounds.h - postPad.top - bInset)
            );

            if (s.pendingEnsureCaretX && payload->showPrompt && !payload->opts.wordWrap && tRect.w > 8.0f) {
                s.pendingEnsureCaretX = false;
                EnsureConsoleCaretXVisible(buffer, s, payload->livePrompt, payload->contPrompt, payload->fontSize, tRect.w, hg.maxScroll, c);
            }
            if (s.pendingEnsureCaretY && payload->showPrompt && tRect.h > 8.0f) {
                s.pendingEnsureCaretY = false;
                const ConsoleTextPos cpos = PromptByteToPos(
                    buffer, s, filtCount, payload->livePrompt, payload->contPrompt, buffer.Cursor()
                );
                keel::usize caretRow = cpos.line;
                if (payload->opts.wordWrap && cpos.line + 1u < s.lineFirstWrapRow.size() && !s.wrappedRows.empty()) {
                    const keel::usize r0 = s.lineFirstWrapRow[cpos.line];
                    const keel::usize r1 = s.lineFirstWrapRow[cpos.line + 1u];
                    caretRow = r0;
                    for (keel::usize r = r0; r < r1 && r < s.wrappedRows.size(); ++r) {
                        const ConsoleWrappedSegment& seg = s.wrappedRows[r];
                        if (cpos.col >= seg.byteStart && (cpos.col < seg.byteStart + seg.byteLen || r + 1u == r1)) {
                            caretRow = r;
                            break;
                        }
                    }
                }
                const keel::f32 caretTop = keel::as<keel::f32>(caretRow) * payload->lineHeight;
                if (caretTop < s.scrollY) {
                    s.scrollY = keel::clamp(caretTop, 0.0f, vg.maxScroll);
                } else if (caretTop + payload->lineHeight > s.scrollY + tRect.h) {
                    s.scrollY = keel::clamp(caretTop + payload->lineHeight - tRect.h, 0.0f, vg.maxScroll);
                }
                if (s.scrollY >= vg.maxScroll - 6.0f) {
                    s.unreadBelow = false;
                }
            }

            s.lastJumpPillRect = ComputeConsoleJumpPillRect(
                bounds,
                bInset,
                s.unreadBelow,
                !payload->newOutputLabel.empty() ? payload->newOutputLabel : keel::StringRef("New output"),
                c,
                th
            );

            if (wantCompPopup) {
                const keel::u64 curCompRev = ConsoleInternalAccess::CompletionRevision(buffer);
                if (s.seenCompRev != curCompRev) {
                    s.seenCompRev = curCompRev;
                    s.compSelectedIdx = 0u;
                    s.compScrollY = 0.0f;
                    s.compHoveredIdx = -1;
                }
                const keel::ArrayRef<keel::String> cands = buffer.Completions();
                if (s.compSelectedIdx >= cands.size()) {
                    s.compSelectedIdx = 0u;
                }

                const Transform2D localToParent = detail::NodeLocalTransform(node);
                const keel::f32 relScale = localToParent.scale;
                const ComponentMetrics ccm = th.GetMetrics(activeSize);
                const keel::f32 compFont = keel::max(11.0f, th.ResolveFontSize(UiText{}, TextRole::CodeMedium, activeSize)) * relScale;
                const keel::f32 compRowH = keel::max(22.0f, keel::round(compFont + 8.0f * relScale));
                keel::f32 maxCandW = 120.0f * relScale;
                for (keel::usize i = 0u; i < cands.size(); ++i) {
                    maxCandW = keel::max(maxCandW, MeasureMonoWidth(c, cands[i].as_ref(), compFont));
                }
                const keel::f32 popW = keel::clamp(keel::ceil(maxCandW + 28.0f * relScale), 148.0f * relScale, 380.0f * relScale);
                const keel::usize visRows = keel::min<keel::usize>(kMaxVisibleCompletions, cands.size());
                const keel::f32 popH = keel::as<keel::f32>(visRows) * compRowH + 8.0f * relScale;

                const keel::usize repStart = keel::min(ConsoleInternalAccess::ReplaceStart(buffer), buffer.Input().size());
                const ConsoleTextPos repPos = PromptByteToPos(
                    buffer, s, filtCount, payload->livePrompt, payload->contPrompt, repStart
                );
                const keel::usize pIdx = repPos.line;
                const keel::usize repSub = (pIdx >= filtCount && (pIdx - filtCount) < s.promptLines.size())
                    ? (pIdx - filtCount)
                    : 0u;
                const auto& repSpan = s.promptLines[repSub];
                const keel::String repPfx = ResolvePromptLinePrefix(payload->livePrompt, payload->contPrompt, repSub);
                const keel::usize repColInLine = (repPos.col > repPfx.size())
                    ? keel::min(repPos.col - repPfx.size(), repSpan.lenBytes)
                    : 0u;
                keel::f32 localAnchorX = tRect.x - s.scrollX +
                                         MeasureMonoWidth(c, repPfx.as_ref(), payload->fontSize) +
                                         MeasureMonoWidth(c, buffer.Input().substr(repSpan.startByte, repColInLine), payload->fontSize);
                keel::f32 localPromptY = tRect.y + keel::as<keel::f32>(pIdx) * payload->lineHeight - s.scrollY;
                if (payload->opts.wordWrap && pIdx + 1u < s.lineFirstWrapRow.size() && !s.wrappedRows.empty()) {
                    const keel::usize r0 = s.lineFirstWrapRow[pIdx];
                    const keel::usize r1 = s.lineFirstWrapRow[pIdx + 1u];
                    const keel::usize absRep = repPos.col;
                    const keel::String fullPr = BuildVisibleLineText(
                        buffer, s, pIdx, payload->showPrompt, payload->livePrompt, payload->contPrompt, payload->opts.showPrefixes
                    );
                    keel::usize targetRow = r0;
                    for (keel::usize r = r0; r < r1 && r < s.wrappedRows.size(); ++r) {
                        const ConsoleWrappedSegment& seg = s.wrappedRows[r];
                        const keel::usize segEnd = seg.byteStart + seg.byteLen;
                        if (absRep >= seg.byteStart && (absRep < segEnd || r + 1u == r1)) {
                            targetRow = r;
                            break;
                        }
                    }
                    if (targetRow < s.wrappedRows.size()) {
                        const ConsoleWrappedSegment& seg = s.wrappedRows[targetRow];
                        const keel::usize clampedRep = keel::clamp(absRep, seg.byteStart, fullPr.size());
                        localAnchorX = tRect.x + MeasureMonoWidth(
                            c,
                            fullPr.as_ref().substr(seg.byteStart, clampedRep - seg.byteStart),
                            payload->fontSize
                        );
                        localPromptY = tRect.y + keel::as<keel::f32>(targetRow) * payload->lineHeight - s.scrollY;
                    }
                }

                const Rect anchorInParent = localToParent.Apply(Rect(localAnchorX, localPromptY, 4.0f, payload->lineHeight));
                const Rect vp = ctx.GetPopupViewportRect();
                keel::f32 px = anchorInParent.x;
                keel::f32 py = anchorInParent.Bottom() + 3.0f * relScale;
                if (vp.w > 0.0f) {
                    px = keel::clamp(px, vp.x + 6.0f, keel::max(vp.x + 6.0f, vp.Right() - popW - 6.0f));
                }
                if (vp.h > 0.0f && py + popH > vp.Bottom() - 6.0f && anchorInParent.y - popH - 3.0f * relScale >= vp.y + 6.0f) {
                    py = anchorInParent.y - popH - 3.0f * relScale;
                }
                const Rect popupRect(keel::round(px), keel::round(py), popW, popH);
                const Rect contentR(popupRect.x + 4.0f, popupRect.y + 4.0f, popupRect.w - 8.0f, popupRect.h - 8.0f);
                const keel::f32 maxCompScroll = keel::max(0.0f, keel::as<keel::f32>(cands.size()) * compRowH - contentR.h);
                s.compScrollY = keel::clamp(s.compScrollY, 0.0f, maxCompScroll);

                s.lastCompPopupRect = popupRect;
                s.lastCompContentRect = contentR;
                s.lastCompRowH = compRowH;
                s.lastMaxCompScroll = maxCompScroll;
                s.wasCompPopupOpen = true;

                ctx.OpenPopup(id, popupRect, anchorInParent);
                ctx.RegisterOverlayHitRegion(id, popupRect, OverlayLayer::Popup);

                const keel::usize selIdx = s.compSelectedIdx;
                const keel::i32 hovIdx = s.compHoveredIdx;
                const keel::f32 scrollSnap = s.compScrollY;
                const keel::f32 popRadius = (ccm.cornerRadius + 2.0f) * relScale;
                keel::StringRef* arenaItems = ctx.GetArena().create_array<keel::StringRef>(cands.size());
                for (keel::usize i = 0u; i < cands.size(); ++i) {
                    arenaItems[i] = ctx.AllocString(cands[i].as_ref());
                }
                const keel::ArrayRef<keel::StringRef> itemsRef(arenaItems, cands.size());

                ctx.SetOpenPopupVisualHash(keel::hash_args(
                    popupRect.x,
                    popupRect.y,
                    popupRect.w,
                    popupRect.h,
                    selIdx,
                    hovIdx,
                    scrollSnap,
                    itemsRef.size(),
                    curCompRev
                ));

                ctx.RegisterOverlay([itemsRef, popupRect, contentR, compRowH, compFont, selIdx, hovIdx, scrollSnap, popRadius, th](ICanvas& oc) {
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
                    for (keel::usize i = 0u; i < itemsRef.size(); ++i) {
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
                        oc.DrawTextBoxStyled(
                            itemsRef[i],
                            Rect(rowR.x + 8.0f, rowR.y, keel::max(1.0f, rowR.w - 16.0f), rowR.h),
                            compFont,
                            fg,
                            FontStyle::Monospace,
                            0.0f,
                            0.5f
                        );
                    }
                    oc.PopClip();
                });
            } else {
                s.lastCompPopupRect = {};
                s.lastCompContentRect = {};
                if (s.wasCompPopupOpen) {
                    s.wasCompPopupOpen = false;
                    if (ctx.IsPopupOpen(id)) {
                        ctx.ClosePopup();
                    }
                }
            }
        } else if (needCloseComp) {
            s.wasCompPopupOpen = false;
            s.lastCompPopupRect = {};
            s.lastCompContentRect = {};
            if (ctx.IsPopupOpen(id)) {
                ctx.ClosePopup();
            }
        }

        if (s.searchOpen) {
            RebuildSearchMatches(buffer, s, payload->showPrompt, payload->livePrompt, payload->contPrompt, payload->opts.showPrefixes);
        }

        const bool focusedAfter = !payload->effectiveDisabled && ctx.IsFocusWithin(id);
        node->visualHash = ComputeConsoleVisualHash(buffer, s, *payload, node->hovered, focusedAfter);
        if (sync.revChanged || inChanged || compChanged || sync.scrollChanged || sync.focusChanged || sync.zoomChanged) {
            ctx.RequestRepaint(2);
        }
    });

    res.changed = res.submitted || res.inputChanged || res.cleared || res.locationClicked || echoedLineNow;
    res.searchOpen = st.searchOpen;
    res.searchMatchCount = st.searchOpen ? st.searchMatches.size() : 0u;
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
    keel::CallSite loc
) {
    return RunConsoleImpl(ctx, buffer, /*forceReadOnly=*/false, opts, loc);
}

ConsoleResponse detail::Console::RunReadOnly(
    Context& ctx,
    const ConsoleBuffer& buffer,
    const ConsoleOptions& opts,
    keel::CallSite loc
) {
    return RunConsoleImpl(ctx, const_cast<ConsoleBuffer&>(buffer), /*forceReadOnly=*/true, opts, loc);
}

} // namespace guikit
