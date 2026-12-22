#include "guikit/text/text_util.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/text/rich_text.hpp"
#include "guikit/style/theme.hpp"
#include "keel/small_array.h"
#include "keel/utf8.h"
#include "keel/math.h"

namespace guikit {

namespace {

[[nodiscard]] inline bool IsUtf8LeadByte(keel::u8 b) noexcept {
    return keel::utf8_is_lead_byte(b);
}

[[nodiscard]] keel::usize NextUtf8CharBoundary(keel::StringRef text, keel::usize index) noexcept {
    return keel::utf8_next_boundary(text, index);
}

[[nodiscard]] keel::usize ClampUtf8PrefixLength(keel::StringRef text, keel::usize maxBytes) noexcept {
    if (text.size() <= maxBytes) {
        return text.size();
    }
    keel::usize len = maxBytes;
    while (len > 0 && !IsUtf8LeadByte(keel::as<keel::u8>(text[len]))) {
        --len;
    }
    return len;
}

[[nodiscard]] keel::f32 MeasureStyledWidthImpl(
    keel::StringRef text,
    keel::f32 fontSize,
    ICanvas* canvas,
    FontStyle style
) noexcept {
    if (text.empty() || fontSize <= 0.0f) {
        return 0.0f;
    }
    if (canvas) {
        const FontStyle effStyle = (style == FontStyle::Regular) ? canvas->GetDefaultFontStyle() : style;
        return (effStyle == FontStyle::Regular)
            ? canvas->MeasureText(text, fontSize).x
            : canvas->MeasureTextStyled(text, fontSize, effStyle).x;
    }
    const keel::f32 adv = (style == FontStyle::Monospace)
        ? kMonospaceCharAdvanceRatio
        : ((style == FontStyle::Bold || style == FontStyle::BoldItalic)
            ? (kDefaultCharAdvanceRatio * 1.04f)
            : kDefaultCharAdvanceRatio);
    return keel::as<keel::f32>(keel::utf8_codepoint_count(text)) * (fontSize * adv);
}

[[nodiscard]] keel::f32 MeasureStyledWidth(
    keel::StringRef text,
    keel::f32 fontSize,
    ICanvas* canvas,
    FontStyle style
) noexcept {
    return MeasureStyledWidthImpl(text, fontSize, canvas, style);
}

} // namespace

keel::f32 TextUtil::MeasureStyledWidth(
    keel::StringRef text,
    keel::f32 fontSize,
    ICanvas* canvas,
    FontStyle style
) noexcept {
    return MeasureStyledWidthImpl(text, fontSize, canvas, style);
}

keel::f32 TextUtil::MeasureWidth(
    keel::StringRef text,
    keel::f32 fontSize,
    ICanvas* canvas
) noexcept {
    if (text.empty() || fontSize <= 0.0f) {
        return 0.0f;
    }
    if (canvas) {
        return canvas->MeasureDefaultText(text, fontSize).x;
    }
    return keel::as<keel::f32>(keel::utf8_codepoint_count(text)) * (fontSize * kDefaultCharAdvanceRatio);
}

keel::f32 TextUtil::MeasureUiTextWidth(
    const UiText& text,
    keel::f32 fontSize,
    ICanvas* canvas
) noexcept {
    if (fontSize <= 0.0f) {
        return 0.0f;
    }
    if (text.wrap.rich) {
        const keel::f32 codeFs = fontSize * 0.92f;
        const FontStyle baseStyle = canvas ? canvas->GetDefaultFontStyle() : FontStyle::Regular;
        auto measureRich = [&](keel::StringRef sv) -> keel::f32 {
            if (sv.empty()) return 0.0f;
            return GetOrMeasureRichTextIntrinsicWidths(
                canvas, sv, fontSize, codeFs, baseStyle, 1.0f
            ).second;
        };
        keel::f32 maxW = measureRich(text.text);
        for (keel::StringRef var : text.variants) {
            if (!var.empty()) {
                maxW = keel::max(maxW, measureRich(var));
            }
        }
        return maxW;
    }
    keel::f32 maxW = MeasureWidth(text.text, fontSize, canvas);
    for (keel::StringRef var : text.variants) {
        if (!var.empty()) {
            maxW = keel::max(maxW, MeasureWidth(var, fontSize, canvas));
        }
    }
    return maxW;
}

keel::FixedString<256> TextUtil::TruncateWithEllipsis(
    keel::StringRef text,
    keel::f32 maxWidth,
    keel::f32 fontSize,
    ICanvas* canvas,
    FontStyle style
) {
    keel::FixedString<256> out{};
    if (text.empty() || maxWidth <= 0.0f || fontSize <= 0.0f) {
        return out;
    }

    if (MeasureStyledWidth(text, fontSize, canvas, style) <= maxWidth + kTextSubpixelTolerance) {
        const keel::usize safeLen = ClampUtf8PrefixLength(text, keel::FixedString<256>::capacity());
        out.set(keel::StringRef(text.data(), safeLen));
        return out;
    }

    const keel::f32 dotsW = MeasureStyledWidth("...", fontSize, canvas, style);
    if (dotsW >= maxWidth) {
        return out;
    }

    const keel::f32 targetW = maxWidth - dotsW;

    // Collect all valid UTF-8 character end offsets
    keel::SmallArray<keel::usize, 64> boundaries;
    boundaries.reserve(text.size() + 1);
    boundaries.push_back(0);
    for (keel::usize i = 1; i <= text.size(); ++i) {
        if (i == text.size() || IsUtf8LeadByte(keel::as<keel::u8>(text[i]))) {
            boundaries.push_back(i);
        }
    }

    // Binary search over character boundaries
    keel::usize low = 0;
    keel::usize high = boundaries.size() - 1;
    keel::usize bestIdx = 0;

    while (low <= high) {
        const keel::usize mid = low + (high - low) / 2;
        const keel::usize len = boundaries[mid];
        const keel::f32 w = MeasureStyledWidth(text.substr(0, len), fontSize, canvas, style);
        if (w <= targetW) {
            bestIdx = mid;
            low = mid + 1;
        } else {
            if (mid == 0) break;
            high = mid - 1;
        }
    }

    const keel::usize maxPrefix = keel::FixedString<256>::capacity() - 3;
    const keel::usize bestLen = ClampUtf8PrefixLength(text.substr(0, boundaries[bestIdx]), maxPrefix);
    out.set(keel::StringRef(text.data(), bestLen));
    out.append("...");
    return out;
}

keel::SmallArray<keel::StringRef, 16> TextUtil::WrapText(
    keel::StringRef text,
    keel::f32 maxWidth,
    keel::f32 fontSize,
    ICanvas* canvas
) {
    keel::SmallArray<keel::StringRef, 16> lines;
    if (text.empty() || maxWidth <= 0.0f || fontSize <= 0.0f) {
        return lines;
    }

    keel::usize lineStart = 0;
    keel::usize i = 0;
    const keel::usize n = text.size();

    while (i < n) {
        // Handle explicit newline
        if (text[i] == '\n') {
            lines.push_back(text.substr(lineStart, i - lineStart));
            ++i;
            lineStart = i;
            continue;
        }

        // Find next word
        while (i < n && (text[i] == ' ' || text[i] == '\t')) {
            ++i;
        }
        if (i >= n || text[i] == '\n') {
            continue;
        }

        const keel::usize wordStart = i;
        while (i < n && text[i] != ' ' && text[i] != '\t' && text[i] != '\n') {
            i = NextUtf8CharBoundary(text, i);
        }
        const keel::usize wordEnd = i;

        // Try candidate line from lineStart to wordEnd
        const keel::StringRef candidate = text.substr(lineStart, wordEnd - lineStart);
        const keel::f32 candW = MeasureWidth(candidate, fontSize, canvas);

        if (candW <= maxWidth) {
            // Word fits on current line, proceed to next word
            continue;
        }

        // Candidate does not fit
        if (wordStart > lineStart) {
            // Push previous content up to end of previous word
            keel::usize prevEnd = wordStart;
            while (prevEnd > lineStart && (text[prevEnd - 1] == ' ' || text[prevEnd - 1] == '\t')) {
                --prevEnd;
            }
            if (prevEnd > lineStart) {
                lines.push_back(text.substr(lineStart, prevEnd - lineStart));
            }
            lineStart = wordStart;

            // Check if word itself fits on the new line
            const keel::StringRef singleWord = text.substr(wordStart, wordEnd - wordStart);
            if (MeasureWidth(singleWord, fontSize, canvas) <= maxWidth) {
                continue;
            }
        }

        // Word is wider than maxWidth by itself: break it character by character
        keel::usize chunkStart = lineStart;
        while (chunkStart < wordEnd) {
            keel::usize chunkEnd = keel::min(NextUtf8CharBoundary(text, chunkStart), wordEnd);
            while (chunkEnd < wordEnd) {
                const keel::usize nextBoundary = keel::min(NextUtf8CharBoundary(text, chunkEnd), wordEnd);
                if (nextBoundary <= chunkEnd) {
                    break;
                }
                if (MeasureWidth(text.substr(chunkStart, nextBoundary - chunkStart), fontSize, canvas) > maxWidth) {
                    break;
                }
                chunkEnd = nextBoundary;
            }

            if (chunkEnd <= chunkStart) {
                chunkEnd = keel::min(NextUtf8CharBoundary(text, chunkStart), wordEnd);
            }

            if (chunkEnd < wordEnd) {
                lines.push_back(text.substr(chunkStart, chunkEnd - chunkStart));
                chunkStart = chunkEnd;
                lineStart = chunkStart;
            } else {
                lineStart = chunkStart;
                break;
            }
        }
    }

    if (lineStart < n) {
        lines.push_back(text.substr(lineStart));
    }

    return lines;
}

keel::f32 TextUtil::MeasureWrappedHeight(
    keel::StringRef text,
    keel::f32 maxWidth,
    keel::f32 fontSize,
    keel::f32 lineHeight,
    ICanvas* canvas
) {
    if (text.empty() || fontSize <= 0.0f || lineHeight <= 0.0f) {
        return 0.0f;
    }
    const auto lines = WrapText(text, maxWidth, fontSize, canvas);
    if (lines.empty()) {
        return lineHeight;
    }
    return keel::as<keel::f32>(lines.size()) * lineHeight;
}

keel::f32 TextUtil::MeasureUiTextHeight(
    const UiText& text,
    keel::f32 maxWidth,
    keel::f32 fontSize,
    keel::f32 lineHeight,
    ICanvas* canvas,
    const UiTheme* theme
) noexcept {
    if (!text.HasContentOrReserve() || fontSize <= 0.0f || lineHeight <= 0.0f) {
        return 0.0f;
    }

    keel::usize linesCount = keel::max<keel::usize>(1, text.wrap.minLines);

    if (text.wrap.rich && text.wrap.IsWordWrap()) {
        static const UiTheme defaultTheme = UiTheme::Dark();
        const UiTheme& activeTheme = theme ? *theme : defaultTheme;
        const keel::f32 baseLh = canvas ? canvas->GetLineHeight(fontSize) : (fontSize * kDefaultLineHeightMultiplier);
        const keel::f32 lhScale = (baseLh > 0.0f) ? (lineHeight / baseLh) : 1.0f;
        const FontStyle baseStyle = canvas ? canvas->GetDefaultFontStyle() : activeTheme.DefaultFontStyle();
        auto measureRichH = [&](keel::StringRef sv) -> keel::f32 {
            if (sv.empty()) return 0.0f;
            const keel::f32 effAvailW = (maxWidth > 0.0f) ? maxWidth : 100000.0f;
            auto flow = GetOrBuildRichTextFlow(canvas, sv, effAvailW, fontSize, fontSize * 0.92f, lhScale, activeTheme, 1.0f, baseStyle);
            return flow->height;
        };
        keel::f32 maxH = keel::max(keel::as<keel::f32>(linesCount) * lineHeight, measureRichH(text.text));
        for (keel::StringRef var : text.variants) {
            if (!var.empty()) {
                maxH = keel::max(maxH, measureRichH(var));
            }
        }
        if (text.wrap.maxLines > 0) {
            maxH = keel::min(maxH, keel::as<keel::f32>(text.wrap.maxLines) * lineHeight);
            maxH = keel::max(maxH, keel::as<keel::f32>(text.wrap.minLines) * lineHeight);
        }
        return maxH;
    }

    if (text.wrap.IsWordWrap()) {
        auto countLinesFor = [&](keel::StringRef sv) -> keel::usize {
            if (sv.empty()) {
                return 0;
            }
            if (maxWidth > 0.0f) {
                const auto wrapped = WrapText(sv, maxWidth, fontSize, canvas);
                return keel::max<keel::usize>(1, wrapped.size());
            }
            keel::usize count = 1;
            for (char ch : sv) {
                if (ch == '\n') {
                    ++count;
                }
            }
            return count;
        };

        linesCount = keel::max(linesCount, countLinesFor(text.text));
        for (keel::StringRef var : text.variants) {
            linesCount = keel::max(linesCount, countLinesFor(var));
        }

        if (text.wrap.maxLines > 0) {
            linesCount = keel::min<keel::usize>(linesCount, text.wrap.maxLines);
            linesCount = keel::max<keel::usize>(linesCount, text.wrap.minLines);
        }
    }

    return keel::as<keel::f32>(linesCount) * lineHeight;
}

void TextUtil::DrawUiText(
    ICanvas& canvas,
    const UiText& text,
    Rect bounds,
    keel::f32 fontSize,
    keel::f32 lineHeight,
    Color color,
    keel::f32 alignX,
    keel::f32 singleLineAlignY,
    const UiTheme* theme
) {
    if (text.empty() || bounds.w <= 0.0f || bounds.h <= 0.0f || fontSize <= 0.0f) {
        return;
    }

    const keel::f32 lh = (lineHeight > 0.0f) ? lineHeight : (fontSize * kDefaultLineHeightMultiplier);

    if (text.wrap.rich) {
        static const UiTheme defaultTheme = UiTheme::Dark();
        const UiTheme& activeTheme = theme ? *theme : defaultTheme;
        const keel::f32 baseLh = canvas.GetLineHeight(fontSize);
        const keel::f32 lhScale = (baseLh > 0.0f) ? (lh / baseLh) : 1.0f;
        const Alignment horizAlign = (alignX < 0.25f) ? Alignment::Start : ((alignX > 0.75f) ? Alignment::End : Alignment::Center);
        const keel::f32 effAvailW = text.wrap.IsWordWrap() ? bounds.w : 100000.0f;
        auto flow = GetOrBuildRichTextFlow(
            &canvas,
            text.text,
            effAvailW,
            fontSize,
            fontSize * 0.92f,
            lhScale,
            activeTheme,
            1.0f,
            canvas.GetDefaultFontStyle(),
            text.wrap.IsWordWrap() ? horizAlign : Alignment::Start
        );
        keel::f32 drawY = bounds.y;
        if (!text.wrap.IsWordWrap() && bounds.h > flow->height + kTextSubpixelTolerance) {
            drawY += (bounds.h - flow->height) * singleLineAlignY;
        }
        keel::f32 drawX = bounds.x;
        if (!text.wrap.IsWordWrap() && horizAlign != Alignment::Start) {
            drawX += (bounds.w - flow->width) * alignX;
        }
        const bool needsClip = (!text.wrap.IsWordWrap() && flow->width > bounds.w + kTextSubpixelTolerance) ||
                               (text.wrap.maxLines > 0 && flow->height > bounds.h + kTextSubpixelTolerance);
        if (needsClip) {
            canvas.PushClip(bounds);
        }
        RenderInlineFlowLayout(canvas, *flow, {drawX, drawY}, {drawX, drawY}, color, nullptr, nullptr, activeTheme);
        if (needsClip) {
            canvas.PopClip();
        }
        return;
    }

    if (!text.wrap.IsWordWrap()) {
        const Rect drawRect = (text.wrap.minLines > 1 && bounds.h > lh + kTextSubpixelTolerance)
            ? Rect(bounds.x, bounds.y, bounds.w, lh)
            : bounds;
        const keel::f32 effAlignY = (text.wrap.minLines > 1 && bounds.h > lh + kTextSubpixelTolerance)
            ? 0.5f
            : singleLineAlignY;

        const keel::usize nlPos = text.text.find('\n');
        const keel::StringRef firstLine = (nlPos != keel::kInvalidIndex)
            ? text.text.substr(0, nlPos)
            : text.text;

        if (nlPos != keel::kInvalidIndex) {
            const keel::usize copyLen = ClampUtf8PrefixLength(firstLine, keel::FixedString<256>::capacity() - 3);
            keel::FixedString<256> withDots(firstLine.data(), copyLen);
            withDots.append("...");
            if (MeasureWidth(withDots, fontSize, &canvas) <= drawRect.w + kTextSubpixelTolerance) {
                canvas.DrawDefaultTextBox(withDots, drawRect, fontSize, color, alignX, effAlignY);
            } else {
                const auto truncated = TruncateWithEllipsis(firstLine, drawRect.w, fontSize, &canvas);
                if (!truncated.empty()) {
                    canvas.DrawDefaultTextBox(truncated, drawRect, fontSize, color, alignX, effAlignY);
                }
            }
            return;
        }

        if (MeasureWidth(firstLine, fontSize, &canvas) <= drawRect.w + kTextSubpixelTolerance) {
            canvas.DrawDefaultTextBox(firstLine, drawRect, fontSize, color, alignX, effAlignY);
        } else {
            const auto truncated = TruncateWithEllipsis(firstLine, drawRect.w, fontSize, &canvas);
            if (!truncated.empty()) {
                canvas.DrawDefaultTextBox(truncated, drawRect, fontSize, color, alignX, effAlignY);
            }
        }
        return;
    }

    // Multi-line Word wrap mode
    const auto lines = WrapText(text.text, bounds.w, fontSize, &canvas);
    if (lines.empty()) {
        return;
    }

    const keel::usize heightFitLines = (lh > 0.0f)
        ? keel::as<keel::usize>(keel::max(1.0f, keel::floor((bounds.h + kTextSubpixelTolerance) / lh)))
        : lines.size();
    const keel::usize maxAllowedLines = (text.wrap.maxLines > 0)
        ? keel::min<keel::usize>(text.wrap.maxLines, heightFitLines)
        : heightFitLines;
    const keel::usize visibleCount = keel::min(lines.size(), maxAllowedLines);

    for (keel::usize i = 0; i < visibleCount; ++i) {
        const Rect lineRect(bounds.x, bounds.y + keel::as<keel::f32>(i) * lh, bounds.w, lh);
        if (i + 1 == visibleCount && lines.size() > visibleCount) {
            const keel::usize startOffset = keel::as<keel::usize>(lines[i].data() - text.text.data());
            const keel::StringRef tail = text.text.substr(startOffset);
            const keel::usize nlPos = tail.find('\n');
            const keel::StringRef paragraphSlice = (nlPos != keel::kInvalidIndex) ? tail.substr(0, nlPos) : tail;

            keel::FixedString<256> truncated;
            if (MeasureWidth(paragraphSlice, fontSize, &canvas) > bounds.w + kTextSubpixelTolerance) {
                truncated = TruncateWithEllipsis(paragraphSlice, bounds.w, fontSize, &canvas);
            } else {
                const keel::usize copyLen = ClampUtf8PrefixLength(paragraphSlice, keel::FixedString<256>::capacity() - 3);
                keel::FixedString<256> withDots(paragraphSlice.data(), copyLen);
                withDots.append("...");
                if (MeasureWidth(withDots, fontSize, &canvas) <= bounds.w + kTextSubpixelTolerance) {
                    truncated = withDots;
                } else {
                    truncated = TruncateWithEllipsis(paragraphSlice, bounds.w, fontSize, &canvas);
                }
            }
            if (!truncated.empty()) {
                canvas.DrawDefaultTextBox(truncated, lineRect, fontSize, color, alignX, 0.5f);
            }
        } else {
            canvas.DrawDefaultTextBox(lines[i], lineRect, fontSize, color, alignX, 0.5f);
        }
    }
}

keel::f32 TextUtil::MeasureAffixWidth(
    const UiAffix& affix,
    keel::f32 fontSize,
    keel::f32 iconSize,
    keel::f32 innerGap,
    ICanvas* canvas
) noexcept {
    const bool hasIcon = affix.icon.IsValid() && iconSize > 0.0f;
    const keel::f32 textW = affix.HasText() ? MeasureUiTextWidth(affix.text, fontSize, canvas) : 0.0f;
    keel::f32 w = 0.0f;
    if (hasIcon) {
        w += iconSize;
    }
    if (textW > 0.0f) {
        if (hasIcon) {
            w += innerGap;
        }
        w += textW;
    }
    return w;
}

keel::f32 TextUtil::DrawAffix(
    ICanvas& canvas,
    const UiAffix& affix,
    Rect rowBounds,
    keel::f32 fontSize,
    keel::f32 iconSize,
    Color textColor,
    Color iconColor,
    keel::f32 innerGap
) {
    const bool hasIcon = affix.icon.IsValid() && iconSize > 0.0f;
    const keel::f32 textW = affix.HasText() ? MeasureUiTextWidth(affix.text, fontSize, &canvas) : 0.0f;
    if (!hasIcon && textW <= 0.0f) {
        return 0.0f;
    }

    keel::f32 curX = rowBounds.x;
    if (affix.iconPlacement != Placement::Trailing) {
        if (hasIcon) {
            const Rect icRect(curX, rowBounds.y + (rowBounds.h - iconSize) * 0.5f, iconSize, iconSize);
            affix.icon.Draw(canvas, icRect, iconColor);
            curX += iconSize;
            if (textW > 0.0f) {
                curX += innerGap;
            }
        }
        if (textW > 0.0f) {
            if (!affix.text.empty()) {
                const Rect txtRect(curX, rowBounds.y, textW, rowBounds.h);
                canvas.DrawDefaultTextBox(affix.text.text, txtRect, fontSize, textColor, 0.0f, 0.5f);
            }
            curX += textW;
        }
    } else {
        if (textW > 0.0f) {
            if (!affix.text.empty()) {
                const Rect txtRect(curX, rowBounds.y, textW, rowBounds.h);
                canvas.DrawDefaultTextBox(affix.text.text, txtRect, fontSize, textColor, 0.0f, 0.5f);
            }
            curX += textW;
            if (hasIcon) {
                curX += innerGap;
            }
        }
        if (hasIcon) {
            const Rect icRect(curX, rowBounds.y + (rowBounds.h - iconSize) * 0.5f, iconSize, iconSize);
            affix.icon.Draw(canvas, icRect, iconColor);
            curX += iconSize;
        }
    }
    return curX - rowBounds.x;
}

keel::usize TextUtil::PrevCharBoundary(keel::StringRef text, keel::usize index) noexcept {
    return keel::utf8_prev_boundary(text, index);
}

keel::usize TextUtil::NextCharBoundary(keel::StringRef text, keel::usize index) noexcept {
    return keel::utf8_next_boundary(text, index);
}

keel::usize TextUtil::PrevWordBoundary(keel::StringRef text, keel::usize index) noexcept {
    return keel::utf8_prev_word_boundary(text, index);
}

keel::usize TextUtil::NextWordBoundary(keel::StringRef text, keel::usize index) noexcept {
    return keel::utf8_next_word_boundary(text, index);
}

void TextUtil::SelectWordAt(keel::StringRef text, keel::usize index, keel::usize& outStart, keel::usize& outEnd) noexcept {
    const keel::Utf8ByteRange bounds = keel::utf8_word_bounds_at(text, index);
    outStart = bounds.start;
    outEnd = bounds.end;
}

keel::usize TextUtil::HitTestIndex(
    keel::StringRef text,
    keel::f32 localX,
    keel::f32 fontSize,
    ICanvas* canvas
) noexcept {
    if (text.empty() || localX <= 0.0f || fontSize <= 0.0f) {
        return 0;
    }
    const keel::f32 totalW = MeasureWidth(text, fontSize, canvas);
    if (localX >= totalW) {
        return text.size();
    }

    // Collect valid UTF-8 character boundary indices
    keel::SmallArray<keel::usize, 64> boundaries;
    boundaries.reserve(text.size() + 1);
    boundaries.push_back(0);
    for (keel::usize i = 1; i <= text.size(); ++i) {
        if (i == text.size() || IsUtf8LeadByte(keel::as<keel::u8>(text[i]))) {
            boundaries.push_back(i);
        }
    }
    if (boundaries.size() <= 1) {
        return 0;
    }

    // Binary search for the character interval [boundaries[low], boundaries[low + 1]] containing localX
    keel::usize low = 0;
    keel::usize high = boundaries.size() - 1;
    while (low + 1 < high) {
        const keel::usize mid = low + (high - low) / 2;
        const keel::f32 w = MeasureWidth(text.substr(0, boundaries[mid]), fontSize, canvas);
        if (w <= localX) {
            low = mid;
        } else {
            high = mid;
        }
    }

    const keel::f32 w0 = MeasureWidth(text.substr(0, boundaries[low]), fontSize, canvas);
    const keel::f32 w1 = MeasureWidth(text.substr(0, boundaries[high]), fontSize, canvas);
    const keel::f32 midX = 0.5f * (w0 + w1);
    return (localX < midX) ? boundaries[low] : boundaries[high];
}

bool TextUtil::FindCaseInsensitive(
    keel::StringRef haystack,
    keel::StringRef needle,
    keel::usize& outBytePos,
    keel::usize& outByteLen
) noexcept {
    if (const auto range = keel::utf8_find_case_insensitive_range(haystack, needle)) {
        outBytePos = range->start;
        outByteLen = range->len();
        return true;
    }
    return false;
}

keel::usize TextUtil::FindCaseInsensitive(keel::StringRef haystack, keel::StringRef needle) noexcept {
    return keel::utf8_find_case_insensitive(haystack, needle);
}

void TextUtil::DrawHighlightedTextBox(
    ICanvas& canvas,
    keel::StringRef text,
    Rect bounds,
    keel::f32 fontSize,
    Color textColor,
    keel::usize matchPos,
    keel::usize matchLen,
    Color highlightFill,
    Color highlightBorder,
    keel::f32 pillRadius,
    keel::f32 alignY,
    FontStyle style
) {
    if (text.empty() || bounds.w <= 1.0f || bounds.h <= 1.0f || fontSize <= 0.0f) {
        return;
    }

    const FontStyle effStyle = (style == FontStyle::Regular) ? canvas.GetDefaultFontStyle() : style;
    const auto truncText = TruncateWithEllipsis(text, bounds.w, fontSize, &canvas, effStyle);
    if (truncText.empty()) {
        return;
    }

    if (matchPos != keel::kInvalidIndex &&
        matchLen > 0 &&
        matchPos < text.size() &&
        highlightFill.a > 0) {
        const keel::usize safeEnd = keel::min(text.size(), matchPos + matchLen);
        const keel::f32 x0 = bounds.x + (matchPos == 0
            ? 0.0f
            : canvas.MeasureTextStyled(text.substr(0, matchPos), fontSize, effStyle).x);
        const keel::f32 x1 = bounds.x + canvas.MeasureTextStyled(text.substr(0, safeEnd), fontSize, effStyle).x;

        if (x1 > x0 + 0.5f && x0 < bounds.Right()) {
            const keel::f32 clampedX1 = keel::min(x1, bounds.Right());
            if (clampedX1 > x0 + 0.5f) {
                const keel::f32 hlH = keel::round(fontSize * 1.30f);
                const Rect hlRect = Rect(
                    keel::round(x0 - 1.5f),
                    keel::round(bounds.y + (bounds.h - hlH) * alignY),
                    keel::round((clampedX1 - x0) + 3.0f),
                    hlH
                ).Intersect(bounds);
                if (hlRect.w > 0.0f && hlRect.h > 0.0f) {
                    canvas.DrawRoundRect(
                        hlRect,
                        pillRadius,
                        highlightFill,
                        highlightBorder,
                        (highlightBorder.a > 0) ? 1.0f : 0.0f
                    );
                }
            }
        }
    }

    canvas.DrawTextBoxStyled(truncText, bounds, fontSize, textColor, effStyle, 0.0f, alignY);
}

Vec2 TextUtil::ResolveRotatedPivot(
    Vec2 anchor,
    Vec2 unrotatedSize,
    keel::f32 alignX,
    keel::f32 alignY,
    keel::f32 angleDeg
) noexcept {
    const keel::f32 rad = keel::deg_to_rad(angleDeg);
    const keel::f32 c = keel::cos(rad);
    const keel::f32 s = keel::sin(rad);
    const keel::f32 lx = alignX * unrotatedSize.x;
    const keel::f32 ly = alignY * unrotatedSize.y;
    return Vec2(anchor.x - (lx * c - ly * s), anchor.y - (lx * s + ly * c));
}

Rect TextUtil::ComputeRotatedBounds(
    Vec2 pivot,
    Vec2 unrotatedSize,
    keel::f32 angleDeg
) noexcept {
    const keel::f32 w = keel::max(0.0f, unrotatedSize.x);
    const keel::f32 h = keel::max(0.0f, unrotatedSize.y);
    const keel::f32 rad = keel::deg_to_rad(angleDeg);
    const keel::f32 c = keel::cos(rad);
    const keel::f32 s = keel::sin(rad);
    const keel::f32 x1 = w * c;
    const keel::f32 y1 = w * s;
    const keel::f32 x2 = -h * s;
    const keel::f32 y2 = h * c;
    const keel::f32 x3 = x1 + x2;
    const keel::f32 y3 = y1 + y2;
    const keel::f32 minX = keel::min(keel::min(0.0f, x1), keel::min(x2, x3));
    const keel::f32 maxX = keel::max(keel::max(0.0f, x1), keel::max(x2, x3));
    const keel::f32 minY = keel::min(keel::min(0.0f, y1), keel::min(y2, y3));
    const keel::f32 maxY = keel::max(keel::max(0.0f, y1), keel::max(y2, y3));
    return Rect(pivot.x + minX, pivot.y + minY, maxX - minX, maxY - minY);
}

Rect TextUtil::DrawRotatedText(
    ICanvas& canvas,
    keel::StringRef text,
    Vec2 anchor,
    keel::f32 fontSize,
    Color color,
    FontStyle style,
    keel::f32 angleDeg,
    keel::f32 alignX,
    keel::f32 alignY
) {
    if (text.empty() || fontSize <= 0.0f) {
        return {};
    }
    const FontStyle effStyle = (style == FontStyle::Regular) ? canvas.GetDefaultFontStyle() : style;
    Vec2 sz = canvas.MeasureTextStyled(text, fontSize, effStyle);
    sz.y = keel::max(sz.y, canvas.GetLineHeight(fontSize));
    const Vec2 pivot = ResolveRotatedPivot(anchor, sz, alignX, alignY, angleDeg);
    canvas.DrawTextStyled(text, pivot, fontSize, color, effStyle, angleDeg);
    return ComputeRotatedBounds(pivot, sz, angleDeg);
}

} // namespace guikit
