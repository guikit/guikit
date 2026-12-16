#include "guikit/fields/spin_box.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/text/text_util.hpp"
#include "guikit/style/field_frame.hpp"
#include "guikit/style/style_painter.hpp"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/number.h"
#include "keel/string.h"
#include "keel/utf8.h"

namespace guikit {

namespace detail {
struct SpinBoxData {
    SpinBoxOptions opts{};
    keel::StringRef displayText{};
    keel::f32 fillRatio{0.0f};
    keel::usize cursor{0};
    keel::usize selStart{0};
    keel::usize selEnd{0};
    keel::f32 scrollX{0.0f};
    keel::f32 cursorWidth{1.5f};
    bool cursorVisible{true};
    bool showStepBtns{true};
    bool stepMinusHovered{false};
    bool stepPlusHovered{false};
    bool stepMinusPressed{false};
    bool stepPlusPressed{false};
    bool stepMinusDisabled{false};
    bool stepPlusDisabled{false};
};
} // namespace detail
using detail::SpinBoxData;

namespace {

ControlSpec EffectiveSpinBoxControl(const SpinBoxOptions& opts, UiSize size, const UiTheme& theme) noexcept {
    const InputFieldMetrics& m = theme.GetInputField(size);
    return Control::FromOptions(
        opts,
        SizeMode::Stretch,
        SizeMode::Fit,
        ElementLayout::Stacked,
        m.labelGap,
        m.descGap,
        m.paddingX
    );
}

SpinBoxStepStyle ResolveEffectiveStepStyle(const SpinBoxOptions& opts) noexcept {
    if (!opts.stepButtons || opts.readOnly) {
        return SpinBoxStepStyle::None;
    }
    return opts.stepStyle;
}

struct InlineStepMetrics {
    keel::f32 btnSize{0.0f};
    keel::f32 btnGap{0.0f};
    keel::f32 padX{0.0f};
    keel::f32 sectionWidth{0.0f};
};

InlineStepMetrics ComputeInlineStepMetrics(const InputFieldMetrics& m, const UiTheme& /*theme*/) noexcept {
    InlineStepMetrics sm{};
    sm.btnSize = m.iconSize + 4.0f;
    sm.btnGap = 2.0f;
    sm.padX = keel::max(6.0f, keel::round(m.paddingX * 0.55f));
    sm.sectionWidth = sm.padX * 2.0f + sm.btnSize * 2.0f + sm.btnGap;
    return sm;
}

Vec2 MeasureSpinBox(
    keel::StringRef displayText,
    const SpinBoxOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme
) noexcept {
    const InputFieldMetrics& m = theme.GetInputField(size);
    const ControlSpec ctrl = EffectiveSpinBoxControl(opts, size, theme);
    const bool hasVariants = !opts.valueFormat.variants.empty();
    const SizeMode effWMode = opts.width.ResolveMode(SizeMode::Stretch);
    const SpinBoxStepStyle effStyle = ResolveEffectiveStepStyle(opts);
    const keel::f32 boxH = ctrl.height.IsFixed() ? ctrl.height.Dp() : m.defaultHeight;
    const keel::f32 extGap = 4.0f;
    const keel::f32 extBtnsW = (effStyle == SpinBoxStepStyle::Detached || effStyle == SpinBoxStepStyle::Split)
        ? (boxH + extGap) * 2.0f
        : 0.0f;

    auto addSpinChromeW = [&](keel::f32 contentW) noexcept -> keel::f32 {
        const keel::f32 affixInnerGap = 4.0f;
        keel::f32 totalW = m.paddingX * 2.0f + contentW + affixInnerGap;
        if (opts.prefix.HasContentOrReserve()) {
            const keel::f32 pFont = theme.ResolveFontSize(opts.prefix.text, TextRole::LabelMedium, size);
            const keel::f32 pW = TextUtil::MeasureAffixWidth(opts.prefix, pFont, m.iconSize, affixInnerGap, canvas);
            const keel::f32 pGap = (opts.prefix.HasIcon() && !opts.prefix.HasText()) ? 6.0f : 4.0f;
            totalW += pW + pGap;
        }
        if (opts.suffix.HasContentOrReserve()) {
            const keel::f32 sFont = theme.ResolveFontSize(opts.suffix.text, TextRole::LabelMedium, size);
            const keel::f32 sW = TextUtil::MeasureAffixWidth(opts.suffix, sFont, m.iconSize, affixInnerGap, canvas);
            totalW += sW + 6.0f;
        }
        if (effStyle == SpinBoxStepStyle::Inline) {
            totalW += ComputeInlineStepMetrics(m, theme).sectionWidth;
        } else if (effStyle == SpinBoxStepStyle::Detached || effStyle == SpinBoxStepStyle::Split) {
            totalW += extBtnsW;
        }
        return totalW;
    };

    const bool hasExplicitDpW = ctrl.width.IsFixed();
    keel::f32 boxW = m.defaultWidth + extBtnsW;
    if (hasExplicitDpW) {
        boxW = ctrl.width.Dp();
    } else if (effWMode != SizeMode::Stretch && hasVariants) {
        const keel::f32 inputFont = theme.ResolveFontSize(opts.valueFormat, TextRole::LabelMedium, size);
        keel::f32 contentW = 0.0f;
        for (keel::StringRef v : opts.valueFormat.variants) {
            if (!v.empty()) {
                contentW = keel::max(contentW, TextUtil::MeasureWidth(v, inputFont, canvas));
            }
        }
        boxW = addSpinChromeW(contentW);
    } else if (effWMode == SizeMode::Fit && (!displayText.empty() || !opts.valueFormat.text.empty())) {
        const keel::f32 inputFont = theme.ResolveFontSize(opts.valueFormat, TextRole::LabelMedium, size);
        const keel::f32 contentW = !displayText.empty()
            ? TextUtil::MeasureWidth(displayText, inputFont, canvas)
            : TextUtil::MeasureUiTextWidth(opts.valueFormat, inputFont, canvas);
        boxW = addSpinChromeW(contentW + 2.0f);
    }

    if (ctrl.minWidth.has_value()) {
        boxW = keel::max(*ctrl.minWidth, boxW);
    } else if (hasExplicitDpW || effWMode == SizeMode::Fit || (hasVariants && effWMode != SizeMode::Stretch)) {
        boxW = keel::max(boxH + extBtnsW, boxW);
    } else {
        boxW = keel::max(m.minWidth + extBtnsW, boxW);
    }
    return {boxW, boxH};
}

struct SpinBoxState {
    keel::f32 scrollX{0.0f};
    keel::f64 lastClickTime{-10.0};
    Vec2 lastClickPos{-1000.0f, -1000.0f};
    keel::i32 clickCount{0};
    bool draggingWord{false};
    keel::usize wordDragStart{0};
    keel::usize wordDragEnd{0};
    bool actionBtnDown{false};
    bool minusBtnDown{false};
    bool plusBtnDown{false};
    bool wasFocusedOnPress{false};
    keel::f64 repeatStartTime{0.0};
    keel::f64 lastRepeatTime{0.0};
};

struct SpinBoxRects {
    Rect boxRect{};
    Rect prefixRect{};
    Rect textRect{};
    Rect suffixRect{};
    Rect stepMinusRect{};
    Rect stepPlusRect{};
    keel::f32 stepSepX{0.0f};
};

SpinBoxRects ResolveSpinBoxRects(
    Rect bounds,
    const SpinBoxOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    bool showStepBtns
) noexcept {
    const InputFieldMetrics& m = theme.GetInputField(size);
    const SpinBoxStepStyle effStyle = showStepBtns ? ResolveEffectiveStepStyle(opts) : SpinBoxStepStyle::None;
    const keel::f32 extGap = 4.0f;
    const keel::f32 affixInnerGap = 4.0f;

    Rect boxRect = bounds;
    Rect prefixRect{};
    Rect suffixRect{};
    Rect stepMinusRect{};
    Rect stepPlusRect{};
    keel::f32 stepSepX = 0.0f;

    if (effStyle == SpinBoxStepStyle::Detached) {
        const keel::f32 btnH = bounds.h;
        const keel::f32 btnW = keel::min(btnH, keel::max(0.0f, (bounds.w - extGap * 2.0f) * 0.30f));
        stepPlusRect = Rect(bounds.Right() - btnW, bounds.y, btnW, btnH);
        stepMinusRect = Rect(stepPlusRect.x - extGap - btnW, bounds.y, btnW, btnH);
        boxRect = Rect(bounds.x, bounds.y, keel::max(0.0f, stepMinusRect.x - extGap - bounds.x), bounds.h);
    } else if (effStyle == SpinBoxStepStyle::Split) {
        const keel::f32 btnH = bounds.h;
        const keel::f32 btnW = keel::min(btnH, keel::max(0.0f, (bounds.w - extGap * 2.0f) * 0.30f));
        stepMinusRect = Rect(bounds.x, bounds.y, btnW, btnH);
        stepPlusRect = Rect(bounds.Right() - btnW, bounds.y, btnW, btnH);
        const keel::f32 boxX = stepMinusRect.Right() + extGap;
        boxRect = Rect(boxX, bounds.y, keel::max(0.0f, stepPlusRect.x - extGap - boxX), bounds.h);
    }

    keel::f32 leftX = boxRect.x + m.paddingX;
    if (opts.prefix.HasContentOrReserve()) {
        const keel::f32 pFont = theme.ResolveFontSize(opts.prefix.text, TextRole::LabelMedium, size);
        const keel::f32 pW = TextUtil::MeasureAffixWidth(opts.prefix, pFont, m.iconSize, affixInnerGap, canvas);
        prefixRect = Rect(leftX, boxRect.y, pW, boxRect.h);
        const keel::f32 pGap = (opts.prefix.HasIcon() && !opts.prefix.HasText()) ? 6.0f : 4.0f;
        leftX += pW + pGap;
    }

    keel::f32 rightX = boxRect.Right() - m.paddingX;
    if (effStyle == SpinBoxStepStyle::Inline) {
        const InlineStepMetrics sm = ComputeInlineStepMetrics(m, theme);
        const keel::f32 btnY = boxRect.y + (boxRect.h - sm.btnSize) * 0.5f;
        const keel::f32 plusX = boxRect.Right() - sm.padX - sm.btnSize;
        const keel::f32 minusX = plusX - sm.btnGap - sm.btnSize;
        stepPlusRect = Rect(plusX, btnY, sm.btnSize, sm.btnSize);
        stepMinusRect = Rect(minusX, btnY, sm.btnSize, sm.btnSize);
        stepSepX = minusX - sm.padX;
        rightX = stepSepX - m.paddingX;
    }

    if (opts.suffix.HasContentOrReserve()) {
        const keel::f32 sFont = theme.ResolveFontSize(opts.suffix.text, TextRole::LabelMedium, size);
        const keel::f32 sW = TextUtil::MeasureAffixWidth(opts.suffix, sFont, m.iconSize, affixInnerGap, canvas);
        rightX -= sW;
        suffixRect = Rect(rightX, boxRect.y, sW, boxRect.h);
        rightX -= 6.0f;
    }

    const keel::f32 availW = keel::max(0.0f, rightX - leftX);
    return SpinBoxRects{
        .boxRect = boxRect,
        .prefixRect = prefixRect,
        .textRect = Rect(leftX, boxRect.y, availW, boxRect.h),
        .suffixRect = suffixRect,
        .stepMinusRect = stepMinusRect,
        .stepPlusRect = stepPlusRect,
        .stepSepX = stepSepX
    };
}

keel::usize SnapToUtf8CodepointBoundary(keel::StringRef text, keel::usize idx) noexcept {
    return keel::utf8_clamp_boundary(text, idx);
}

keel::f64 ClampNumericValue(keel::f64 val, const SpinBoxOptions& opts) noexcept {
    if (opts.min.has_value()) {
        val = keel::max(val, *opts.min);
    }
    if (opts.max.has_value()) {
        val = keel::min(val, *opts.max);
    }
    return val;
}

keel::f64 ReadNumericValue(keel::f32* floatValue, keel::f64* doubleValue, keel::i64* intValue) noexcept {
    if (floatValue != nullptr) return keel::as<keel::f64>(*floatValue);
    if (doubleValue != nullptr) return *doubleValue;
    if (intValue != nullptr) return keel::as<keel::f64>(*intValue);
    return 0.0;
}

void WriteNumericValue(
    keel::f64 nextVal,
    keel::f32* floatValue,
    keel::f64* doubleValue,
    keel::i64* intValue,
    const SpinBoxOptions& opts
) noexcept {
    const keel::f64 clamped = ClampNumericValue(nextVal, opts);
    if (floatValue != nullptr) {
        *floatValue = keel::as<keel::f32>(clamped);
    } else if (doubleValue != nullptr) {
        *doubleValue = clamped;
    } else if (intValue != nullptr) {
        *intValue = keel::round_i64(clamped);
    }
}

[[nodiscard]] keel::usize MatchSpaceGroupSep(keel::StringRef text, keel::usize pos) noexcept {
    if (pos >= text.size()) {
        return 0u;
    }
    if (text[pos] == ' ') {
        return 1u;
    }
    if (pos + 1u < text.size() &&
        keel::as<keel::u8>(text[pos]) == 0xC2u &&
        keel::as<keel::u8>(text[pos + 1u]) == 0xA0u) {
        return 2u;
    }
    if (pos + 2u < text.size() &&
        keel::as<keel::u8>(text[pos]) == 0xE2u &&
        keel::as<keel::u8>(text[pos + 1u]) == 0x80u &&
        keel::as<keel::u8>(text[pos + 2u]) == 0xAFu) {
        return 3u;
    }
    return 0u;
}

keel::StringRef ExtractNumericPrefix(keel::StringRef text, bool allowFloat, char groupSep) noexcept {
    keel::usize start = 0u;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\t')) {
        ++start;
    }
    keel::usize i = start;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
        ++i;
    }
    bool hasDigits = false;
    bool prevDigit = false;
    while (i < text.size()) {
        const char c = text[i];
        if (c >= '0' && c <= '9') {
            hasDigits = true;
            prevDigit = true;
            ++i;
            continue;
        }
        if (allowFloat && (c == '.' || c == ',')) {
            prevDigit = false;
            ++i;
            continue;
        }
        if (prevDigit) {
            const keel::usize spLen = MatchSpaceGroupSep(text, i);
            if (spLen > 0u && (i + spLen) < text.size() &&
                text[i + spLen] >= '0' && text[i + spLen] <= '9') {
                prevDigit = false;
                i += spLen;
                continue;
            }
            if ((c == '\'' || (groupSep != '\0' && c == groupSep)) &&
                (i + 1u) < text.size() &&
                text[i + 1u] >= '0' && text[i + 1u] <= '9') {
                prevDigit = false;
                ++i;
                continue;
            }
        }
        break;
    }

    if (allowFloat && hasDigits && i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
        keel::usize expPos = i + 1u;
        if (expPos < text.size() && (text[expPos] == '+' || text[expPos] == '-')) {
            ++expPos;
        }
        if (expPos < text.size() && text[expPos] >= '0' && text[expPos] <= '9') {
            i = expPos + 1u;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
                ++i;
            }
        }
    }
    return hasDigits ? text.substr(start, i - start) : keel::StringRef{};
}

[[nodiscard]] keel::Optional<keel::f64> ParseLocalizedFloatPrefix(
    keel::StringRef text,
    const NumberFormat& nf
) noexcept {
    const char effDec = (nf.decimalSeparator != '\0') ? nf.decimalSeparator : '.';
    const char altDec = (effDec == ',') ? '.' : ',';
    const char grp = nf.groupSeparator;

    const keel::StringRef prefix = ExtractNumericPrefix(text, /*allowFloat=*/true, grp);
    if (prefix.empty()) {
        return keel::kNullOpt;
    }

    if (grp == altDec) {
        keel::usize effDecCount = 0u;
        keel::usize altDecCount = 0u;
        for (keel::usize i = 0u; i < prefix.size(); ++i) {
            if (prefix[i] == effDec) ++effDecCount;
            else if (prefix[i] == altDec) ++altDecCount;
        }
        if (effDecCount == 0u && altDecCount == 1u) {
            if (const auto parsed = keel::parse_f64_localized(prefix, keel::NumberSeparators{altDec, '\0'})) {
                return *parsed;
            }
        }
        if (const auto parsed = keel::parse_f64_localized(prefix, keel::NumberSeparators{effDec, grp})) {
            return *parsed;
        }
        return keel::kNullOpt;
    }

    const char effGrp = (grp != '\0') ? grp : ' ';
    if (const auto parsed = keel::parse_f64_localized(prefix, keel::NumberSeparators{effDec, effGrp})) {
        return *parsed;
    }
    if (const auto parsed = keel::parse_f64_localized(prefix, keel::NumberSeparators{altDec, effGrp})) {
        return *parsed;
    }
    return keel::kNullOpt;
}

[[nodiscard]] keel::Optional<keel::i64> ParseLocalizedIntPrefix(
    keel::StringRef text,
    const NumberFormat& nf
) noexcept {
    const char grp = nf.groupSeparator;
    const keel::StringRef prefix = ExtractNumericPrefix(text, /*allowFloat=*/false, grp);
    if (prefix.empty()) {
        return keel::kNullOpt;
    }
    if (grp != '\0') {
        if (const auto parsed = keel::parse_i64_localized(prefix, grp)) {
            return *parsed;
        }
    }
    if (const auto parsed = keel::parse_i64_localized(prefix, ' ')) {
        return *parsed;
    }
    return keel::kNullOpt;
}

void FormatNumericValue(
    char* valBuf,
    keel::usize bufSize,
    keel::f32* floatValue,
    keel::f64* doubleValue,
    keel::i64* intValue,
    const SpinBoxOptions& opts,
    const NumberFormat& nf
) noexcept {
    const keel::StringRef rawFmt = opts.valueFormat.text;
    if (floatValue != nullptr || doubleValue != nullptr) {
        const keel::f64 dv = (floatValue != nullptr) ? keel::as<keel::f64>(*floatValue) : *doubleValue;
        const keel::usize len = keel::format_buf(valBuf, bufSize, rawFmt.empty() ? "{:.2f}" : rawFmt, dv);
        ApplyNumberFormatInPlace(valBuf, len, nf);
    } else if (intValue != nullptr) {
        keel::discard(keel::format_buf(valBuf, bufSize, rawFmt.empty() ? "{}" : rawFmt, *intValue));
    }
}

} // namespace

Response detail::SpinBox::Run(
    Context& ctx,
    keel::f32* floatValue,
    keel::f64* doubleValue,
    keel::i64* intValue,
    const SpinBoxOptions& opts,
    keel::SourceLocation loc
) {

    const Id id = ctx.MakeChildId(loc);
    const UiSize activeSize = opts.size;
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const bool wasFocused = ctx.IsFocused(id) && !effectiveDisabled;

    ctx.RegisterFocusable(id, effectiveDisabled || opts.readOnly);

    Response res = ctx.Interact(id);
    if (effectiveDisabled) {
        res.clicked = false;
        res.hovered = false;
        res.pressed = false;
        res.focused = false;
    }

    const bool mouseJustPressed = res.hovered && ctx.IsMouseClicked() && !effectiveDisabled;
    if ((mouseJustPressed || res.clicked) && !effectiveDisabled) {
        ctx.RequestFocus(id);
    }

    const bool isFocused = ctx.IsFocused(id) && !effectiveDisabled;
    res.focused = isFocused;

    if (res.hovered && !opts.tooltip.empty()) {
        ctx.SetTooltip(opts.tooltip, res.rect);
    }

    SpinBoxOptions optsCopy = opts;
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);
    optsCopy.prefix = ctx.AllocAffix(opts.prefix);
    optsCopy.suffix = ctx.AllocAffix(opts.suffix);
    optsCopy.valueFormat = ctx.AllocText(opts.valueFormat);
    optsCopy.minusIcon = ctx.AllocIcon(opts.minusIcon);
    optsCopy.plusIcon = ctx.AllocIcon(opts.plusIcon);

    if (opts.min.has_value() || opts.max.has_value()) {
        WriteNumericValue(ReadNumericValue(floatValue, doubleValue, intValue), floatValue, doubleValue, intValue, opts);
    }

    const NumberFormat numFmt = opts.numberFormat.value_or(ctx.GetLocale().number);
    char valBuf[64]{};
    FormatNumericValue(valBuf, sizeof(valBuf), floatValue, doubleValue, intValue, optsCopy, numFmt);
    keel::StringRef valStr = valBuf;

    auto& state = ctx.GetOrCreateState<SpinBoxState>(id);
    if (!res.pressed && !mouseJustPressed) {
        state.actionBtnDown = false;
        state.minusBtnDown = false;
        state.plusBtnDown = false;
    }

    const UiTheme& theme = ctx.GetTheme();
    ICanvas* canvas = ctx.GetCanvas();
    const Rect refBounds = (res.rect.w > 0.0f && res.rect.h > 0.0f)
        ? res.rect
        : Rect({0.0f, 0.0f}, detail::SpinBox::Measure(valStr, optsCopy, activeSize, canvas, theme));

    const SpinBoxStepStyle effStepStyle = ResolveEffectiveStepStyle(optsCopy);
    const bool showStepBtns = (effStepStyle != SpinBoxStepStyle::None);
    SpinBoxRects rects = ResolveSpinBoxRects(refBounds, optsCopy, activeSize, canvas, theme, showStepBtns);

    const Vec2 mousePos = ctx.GetMousePos();
    const bool stepMinusHovered = showStepBtns && !effectiveDisabled && (res.hovered || res.pressed) && rects.stepMinusRect.Contains(mousePos);
    const bool stepPlusHovered = showStepBtns && !effectiveDisabled && (res.hovered || res.pressed) && rects.stepPlusRect.Contains(mousePos);

    keel::f64 stepClickDelta = 0.0;
    const keel::f64 stepVal = opts.step.value_or(1.0);
    const keel::f64 nowSec = ctx.GetCurrentTime();
    if (mouseJustPressed) {
        state.wasFocusedOnPress = wasFocused;
        state.minusBtnDown = false;
        state.plusBtnDown = false;

        if (stepMinusHovered) {
            state.actionBtnDown = true;
            state.minusBtnDown = true;
            state.repeatStartTime = nowSec;
            state.lastRepeatTime = nowSec;
            stepClickDelta = -stepVal;
            ctx.RequestRepaint(2);
        } else if (stepPlusHovered) {
            state.actionBtnDown = true;
            state.plusBtnDown = true;
            state.repeatStartTime = nowSec;
            state.lastRepeatTime = nowSec;
            stepClickDelta = stepVal;
            ctx.RequestRepaint(2);
        }
    } else if (res.pressed && state.actionBtnDown && !opts.readOnly && !effectiveDisabled) {
        ctx.RequestRepaint(2);
        const bool activeBtnHovered = (state.minusBtnDown && stepMinusHovered) || (state.plusBtnDown && stepPlusHovered);
        if (activeBtnHovered) {
            constexpr keel::f64 kRepeatInitialDelaySec = 0.40;
            constexpr keel::f64 kRepeatIntervalSec = 0.065;
            constexpr keel::f64 kFastRepeatDelaySec = 1.60;
            constexpr keel::f64 kFastRepeatIntervalSec = 0.032;
            const keel::f64 heldSec = nowSec - state.repeatStartTime;
            if (heldSec >= kRepeatInitialDelaySec) {
                const keel::f64 interval = (heldSec >= kFastRepeatDelaySec) ? kFastRepeatIntervalSec : kRepeatIntervalSec;
                if ((nowSec - state.lastRepeatTime) >= interval) {
                    state.lastRepeatTime = nowSec;
                    stepClickDelta = state.minusBtnDown ? -stepVal : stepVal;
                }
            }
        }
    }

    // Handle Up/Down key, mouse wheel, and stepper button stepping
    if (!opts.readOnly && !effectiveDisabled && (isFocused || res.hovered || stepClickDelta != 0.0)) {
        keel::f64 stepDelta = stepClickDelta;
        if (isFocused) {
            if (ctx.ConsumeKey(Key::Up)) {
                stepDelta += stepVal;
            }
            if (ctx.ConsumeKey(Key::Down)) {
                stepDelta -= stepVal;
            }
        }
        if ((isFocused || res.hovered) && keel::abs(ctx.GetMouseWheel().y) > 0.001f) {
            stepDelta += (ctx.GetMouseWheel().y > 0.0f ? stepVal : -stepVal);
            ctx.ConsumeMouseWheel();
        }

        if (stepDelta != 0.0) {
            const keel::f64 curVal = ReadNumericValue(floatValue, doubleValue, intValue);
            WriteNumericValue(curVal + stepDelta, floatValue, doubleValue, intValue, opts);
            FormatNumericValue(valBuf, sizeof(valBuf), floatValue, doubleValue, intValue, optsCopy, numFmt);
            valStr = valBuf;
            ctx.SetTextEditBuffer(id, valStr);
            res.changed = true;
        }
    }

    keel::usize cursor = 0;
    keel::usize selAnchor = 0;
    keel::StringRef displayText = valStr;

    if (isFocused || ctx.HasActiveTextEdit(id)) {
        keel::StringRef currentEditText = ctx.EnsureTextEdit(id, valStr, /*multiline=*/false, opts.readOnly);
        const Rect textRect = rects.textRect;
        const keel::f32 inputFont = theme.ResolveFontSize(optsCopy.valueFormat, TextRole::LabelMedium, activeSize);

        if ((mouseJustPressed || res.pressed) && !state.actionBtnDown) {
            const keel::f32 localX = (mousePos.x - textRect.x) + state.scrollX;
            keel::usize hitIdx = TextUtil::HitTestIndex(currentEditText, localX, inputFont, canvas);
            hitIdx = SnapToUtf8CodepointBoundary(currentEditText, hitIdx);

            if (mouseJustPressed) {
                const keel::f64 now = ctx.GetCurrentTime();
                const keel::f32 dist = (mousePos - state.lastClickPos).Length();
                if (wasFocused && (now - state.lastClickTime) <= 0.35 && dist <= 6.0f) {
                    state.clickCount += 1;
                } else {
                    state.clickCount = 1;
                }
                state.lastClickTime = now;
                state.lastClickPos = mousePos;

                if (state.clickCount == 1) {
                    state.draggingWord = false;
                    if (ctx.GetKeyModifiers().shift && wasFocused) {
                        const keel::usize anchor = ctx.GetTextEditAnchor(id);
                        ctx.SetTextEditCursor(id, hitIdx, anchor);
                    } else {
                        ctx.SetTextEditCursor(id, hitIdx, hitIdx);
                    }
                } else if (state.clickCount == 2) {
                    keel::usize wStart = 0;
                    keel::usize wEnd = 0;
                    TextUtil::SelectWordAt(currentEditText, hitIdx, wStart, wEnd);
                    wStart = SnapToUtf8CodepointBoundary(currentEditText, wStart);
                    wEnd = SnapToUtf8CodepointBoundary(currentEditText, wEnd);
                    state.draggingWord = true;
                    state.wordDragStart = wStart;
                    state.wordDragEnd = wEnd;
                    ctx.SetTextEditCursor(id, wEnd, wStart);
                } else {
                    state.draggingWord = false;
                    ctx.SetTextEditCursor(id, currentEditText.size(), 0);
                }
            } else if (res.pressed) {
                if (state.clickCount >= 3) {
                    ctx.SetTextEditCursor(id, currentEditText.size(), 0);
                } else if (state.draggingWord) {
                    keel::usize wStart = 0;
                    keel::usize wEnd = 0;
                    TextUtil::SelectWordAt(currentEditText, hitIdx, wStart, wEnd);
                    wStart = SnapToUtf8CodepointBoundary(currentEditText, wStart);
                    wEnd = SnapToUtf8CodepointBoundary(currentEditText, wEnd);
                    if (hitIdx < state.wordDragStart) {
                        ctx.SetTextEditCursor(id, wStart, state.wordDragEnd);
                    } else {
                        ctx.SetTextEditCursor(id, wEnd, state.wordDragStart);
                    }
                } else {
                    const keel::usize anchor = ctx.GetTextEditAnchor(id);
                    ctx.SetTextEditCursor(id, hitIdx, anchor);
                }
            }
        }

        bool changed = false;
        bool submitted = false;
        displayText = ctx.GetOrStartTextEdit(id, valStr, cursor, selAnchor, changed, submitted, /*multiline=*/false, opts.readOnly);

        if (changed || submitted) {
            state.lastClickTime = -10.0;
            state.clickCount = 0;
        }

        if (changed && !opts.readOnly) {
            if (floatValue != nullptr) {
                if (const auto d = ParseLocalizedFloatPrefix(displayText, numFmt)) {
                    *floatValue = keel::as<keel::f32>(ClampNumericValue(*d, opts));
                }
            } else if (doubleValue != nullptr) {
                if (const auto d = ParseLocalizedFloatPrefix(displayText, numFmt)) {
                    *doubleValue = ClampNumericValue(*d, opts);
                }
            } else if (intValue != nullptr) {
                if (const auto i = ParseLocalizedIntPrefix(displayText, numFmt)) {
                    const keel::f64 clamped = ClampNumericValue(keel::as<keel::f64>(*i), opts);
                    *intValue = keel::round_i64(clamped);
                }
            }
            res.changed = true;
        }

        if (submitted) {
            res.submitted = true;
            if (!opts.readOnly) {
                FormatNumericValue(valBuf, sizeof(valBuf), floatValue, doubleValue, intValue, optsCopy, numFmt);
                valStr = valBuf;
                ctx.SetTextEditBuffer(id, valStr);
                displayText = valStr;
                cursor = displayText.size();
                selAnchor = cursor;
            }
        }

        if (rects.textRect.w > 0.0f && isFocused) {
            const keel::usize safeCursor = keel::min(cursor, displayText.size());
            const keel::f32 cursorX = TextUtil::MeasureWidth(displayText.substr(0, safeCursor), inputFont, canvas);
            const keel::f32 fullTextW = TextUtil::MeasureWidth(displayText, inputFont, canvas);
            const keel::f32 visibleW = keel::max(0.0f, rects.textRect.w - 2.0f);

            if (cursorX < state.scrollX) {
                state.scrollX = cursorX;
            } else if (cursorX > state.scrollX + visibleW) {
                state.scrollX = cursorX - visibleW;
            }
            const keel::f32 maxScroll = keel::max(0.0f, fullTextW - visibleW);
            state.scrollX = keel::clamp(state.scrollX, 0.0f, maxScroll);
        } else if (!isFocused) {
            state.scrollX = 0.0f;
        }
    } else {
        state.scrollX = 0.0f;
    }

    const keel::usize selStart = keel::min(cursor, selAnchor);
    const keel::usize selEnd = keel::max(cursor, selAnchor);

    bool stepMinusDisabled = false;
    bool stepPlusDisabled = false;
    const keel::f64 curNum = ReadNumericValue(floatValue, doubleValue, intValue);
    if (showStepBtns) {
        if (opts.min.has_value() && curNum <= *opts.min + 1e-6) stepMinusDisabled = true;
        if (opts.max.has_value() && curNum >= *opts.max - 1e-6) stepPlusDisabled = true;
    }

    if (!effectiveDisabled) {
        if (res.pressed && !state.actionBtnDown) {
            ctx.SetCursor(CursorType::Text);
        } else if (state.actionBtnDown && !opts.readOnly) {
            const bool activeStepEnabled =
                (state.minusBtnDown && !stepMinusDisabled) ||
                (state.plusBtnDown && !stepPlusDisabled);
            if (activeStepEnabled) {
                ctx.SetCursor(CursorType::Pointer);
            }
        } else if (res.hovered) {
            if (stepMinusHovered || stepPlusHovered) {
                const bool stepEnabled = !opts.readOnly &&
                    ((stepMinusHovered && !stepMinusDisabled) || (stepPlusHovered && !stepPlusDisabled));
                if (stepEnabled) {
                    ctx.SetCursor(CursorType::Pointer);
                }
            } else if (rects.boxRect.Contains(mousePos)) {
                ctx.SetCursor(CursorType::Text);
            }
        }
    }

    keel::f32 fillRatio = 0.0f;
    if (opts.showFillBar && opts.min.has_value() && opts.max.has_value() && (*opts.max > *opts.min)) {
        fillRatio = keel::as<keel::f32>(keel::clamp((curNum - *opts.min) / (*opts.max - *opts.min), 0.0, 1.0));
    }

    const ControlSpec ctrl = EffectiveSpinBoxControl(optsCopy, activeSize, theme);
    Node* node = ctx.CreateNode(NodeType::SpinBox, id);

    auto* data = ctx.AllocPayload<SpinBoxData>();
    data->opts = optsCopy;
    data->displayText = ctx.AllocString(displayText);
    node->text = data->displayText;
    data->fillRatio = fillRatio;
    data->cursor = cursor;
    data->selStart = selStart;
    data->selEnd = selEnd;
    data->scrollX = state.scrollX;
    data->cursorVisible = isFocused && !opts.readOnly && ctx.IsCursorVisible(opts.cursorMode);
    data->cursorWidth = ctx.GetCursorConfig().width;
    data->showStepBtns = showStepBtns;
    data->stepMinusHovered = stepMinusHovered;
    data->stepPlusHovered = stepPlusHovered;
    data->stepMinusPressed = state.minusBtnDown && res.pressed;
    data->stepPlusPressed = state.plusBtnDown && res.pressed;
    data->stepMinusDisabled = stepMinusDisabled;
    data->stepPlusDisabled = stepPlusDisabled;
    node->SetPayload(data);
    node->visualHash = keel::hash_args(
        keel::as<keel::u8>(optsCopy.stepStyle),
        keel::as<keel::u8>(optsCopy.style),
        keel::as<keel::u8>(optsCopy.status),
        optsCopy.background,
        optsCopy.border,
        optsCopy.width,
        optsCopy.height,
        optsCopy.minWidth.value_or(0.0f),
        optsCopy.maxWidth.value_or(0.0f),
        optsCopy.minHeight.value_or(0.0f),
        optsCopy.maxHeight.value_or(0.0f),
        optsCopy.readOnly,
        optsCopy.stepButtons,
        optsCopy.showFillBar,
        data->displayText,
        data->fillRatio,
        data->cursor,
        data->selStart,
        data->selEnd,
        data->scrollX,
        data->showStepBtns,
        data->stepMinusHovered,
        data->stepPlusHovered,
        data->stepMinusPressed,
        data->stepPlusPressed,
        data->stepMinusDisabled,
        data->stepPlusDisabled,
        keel::as<keel::u8>(optsCopy.minusIcon.GetType()),
        keel::as<keel::u8>(optsCopy.minusIcon.GetId()),
        optsCopy.minusIcon.GetPath(),
        keel::as<keel::u8>(optsCopy.plusIcon.GetType()),
        keel::as<keel::u8>(optsCopy.plusIcon.GetId()),
        optsCopy.plusIcon.GetPath(),
        optsCopy.prefix,
        optsCopy.suffix,
        optsCopy.valueFormat
    );
    node->widthIndependentHeight = 1u;
    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& theme) noexcept -> Vec2 {
        const auto* d = n->As<SpinBoxData>();
        return detail::SpinBox::Measure(
            d ? d->displayText : keel::StringRef{},
            d ? d->opts : SpinBoxOptions{},
            n->uiSize,
            canvas,
            theme,
            availableWidth
        );
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& theme) noexcept {
        const auto* d = n->As<SpinBoxData>();
        detail::SpinBox::Render(
            canvas,
            n->computedRect,
            d ? d->displayText : keel::StringRef{},
            d ? d->opts : SpinBoxOptions{},
            n->uiSize,
            n->hovered,
            n->focused,
            d ? d->cursor : 0,
            n->disabled,
            d ? d->cursorVisible : false,
            d ? d->cursorWidth : 1.5f,
            theme,
            d ? d->selStart : 0,
            d ? d->selEnd : 0,
            d ? d->scrollX : 0.0f,
            d ? d->showStepBtns : false,
            d ? d->stepMinusHovered : false,
            d ? d->stepPlusHovered : false,
            d ? d->stepMinusDisabled : false,
            d ? d->stepPlusDisabled : false,
            d ? d->fillRatio : 0.0f,
            d ? d->stepMinusPressed : false,
            d ? d->stepPlusPressed : false
        );
    };

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = res.hovered;
    node->focused = isFocused;
    node->pressed = res.pressed;

    Control::SetupNode(ctx, node, ctrl);

    return res;
}

Vec2 detail::SpinBox::Measure(
    keel::StringRef displayText,
    const SpinBoxOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 /*availableWidth*/
) {
    const Vec2 boxDims = MeasureSpinBox(displayText, opts, size, canvas, theme);
    const ControlSpec ctrl = EffectiveSpinBoxControl(opts, size, theme);
    return Control::Measure(boxDims, ctrl, theme);
}

Vec2 detail::SpinBox::Measure(
    keel::StringRef displayText,
    const SpinBoxOptions& opts,
    UiSize size,
    ICanvas* canvas,
    keel::f32 availableWidth
) {
    static const UiTheme defaultTheme = UiTheme::Dark();
    return Measure(displayText, opts, size, canvas, defaultTheme, availableWidth);
}

void detail::SpinBox::Render(
    ICanvas& canvas,
    Rect bounds,
    keel::StringRef displayText,
    const SpinBoxOptions& opts,
    UiSize size,
    bool hovered,
    bool focused,
    keel::usize cursor,
    bool disabled,
    bool cursorVisible,
    keel::f32 cursorWidth,
    const UiTheme& theme,
    keel::usize selStart,
    keel::usize selEnd,
    keel::f32 scrollX,
    bool showStepBtns,
    bool stepMinusHovered,
    bool stepPlusHovered,
    bool stepMinusDisabled,
    bool stepPlusDisabled,
    keel::f32 fillRatio,
    bool stepMinusPressed,
    bool stepPlusPressed
) {
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) {
        return;
    }

    const InputFieldMetrics& m = theme.GetInputField(size);
    const SpinBoxStepStyle effStyle = showStepBtns ? ResolveEffectiveStepStyle(opts) : SpinBoxStepStyle::None;
    const SpinBoxRects rects = ResolveSpinBoxRects(bounds, opts, size, &canvas, theme, showStepBtns);
    const Rect boxRect = rects.boxRect;
    const bool isExternalStepBtns = (effStyle == SpinBoxStepStyle::Detached || effStyle == SpinBoxStepStyle::Split);
    const bool inputHovered = hovered && (!isExternalStepBtns || (!stepMinusHovered && !stepPlusHovered));

    const auto& pal = theme.palette;
    const bool hasBg = opts.background.IsBackgroundEnabled(opts.style != FieldStyle::Borderless);
    const bool hasStatus = (opts.status != UiVariant::Default);
    const Color accentCol = FieldFrame::ResolveAccent(theme, opts.status, disabled);

    Color textCol = opts.valueFormat.color.HasAny()
        ? theme.ResolveTextColor(opts.valueFormat, UiVariant::Default, disabled, inputHovered, focused)
        : (disabled ? pal.textPrimary.WithAlphaF(theme.disabledOpacity) : pal.textPrimary);
    Color unitCol = disabled ? pal.textSecondary.WithAlphaF(theme.disabledOpacity) : pal.textSecondary;

    FieldFrame::Draw(canvas, theme, FieldFrameParams{
        .rect = boxRect,
        .style = opts.style,
        .status = opts.status,
        .background = opts.background,
        .border = opts.border,
        .defaultRadius = m.cornerRadius,
        .defaultStrokeWidth = m.strokeWidth,
        .hovered = inputHovered,
        .focused = focused,
        .disabled = disabled
    });

    const keel::f32 radius = opts.border.radius.has_value() ? *opts.border.radius : m.cornerRadius;

    // Optional fill bar along the bottom inside the SpinBox input field
    if (opts.showFillBar && fillRatio > 0.001f) {
        const keel::f32 barH = 3.0f;
        const keel::f32 padX = keel::max(2.0f, radius * 0.35f);
        const keel::f32 maxBarW = keel::max(0.0f, boxRect.w - padX * 2.0f);
        const keel::f32 barW = maxBarW * keel::clamp(fillRatio, 0.0f, 1.0f);
        if (barW > 1.0f) {
            const Rect barRect(boxRect.x + padX, boxRect.Bottom() - barH - 1.5f, barW, barH);
            const Color barCol = disabled ? accentCol.WithAlphaF(theme.disabledOpacity) : accentCol.WithAlphaF(0.85f);
            canvas.DrawRoundRect(barRect, barH * 0.5f, barCol, Color::Transparent(), 0.0f);
        }
    }

    const Icon effMinusIcon = opts.minusIcon.IsValid() ? opts.minusIcon : Icon::Minus();
    const Icon effPlusIcon = opts.plusIcon.IsValid() ? opts.plusIcon : Icon::Plus();

    // External square (H x H) stepper buttons for Detached / Split styles
    if (isExternalStepBtns) {
        const keel::f32 baseStrokeW = (opts.border.width > 0.0f) ? opts.border.width : m.strokeWidth;
        const keel::f32 iconSz = keel::max(8.0f, m.iconSize);
        auto drawSquareStepBtn = [&](const Rect& btnRect, const Icon& ic, bool btnHov, bool btnPress, bool btnDis) {
            if (btnRect.w <= 0.0f || btnRect.h <= 0.0f) return;
            const bool effDis = disabled || btnDis;
            Color btnBg = hasBg ? pal.surface : Color::Transparent();
            if (hasBg && opts.background.HasAny() && !opts.background.IsSurface()) {
                btnBg = theme.ResolveColor(opts.background, btnHov && !effDis, btnPress && !effDis, effDis, btnBg);
            } else {
                if (!effDis) {
                    if (btnPress) {
                        btnBg = accentCol.WithAlphaF(0.28f);
                    } else if (btnHov) {
                        btnBg = pal.surfaceHover;
                    }
                }
                if (hasBg && opts.background.IsSurface() && opts.background.HasAlphaScale()) {
                    btnBg = btnBg.ScaleAlpha(opts.background.alphaScale);
                }
            }

            Color btnBorder = pal.inputBorder;
            if (!effDis) {
                if (btnPress) {
                    btnBorder = accentCol;
                } else if (btnHov) {
                    btnBorder = hasStatus ? accentCol.WithAlphaF(0.75f) : pal.borderHover;
                }
            }
            if (opts.border.color.HasAny()) {
                btnBorder = theme.ResolveColor(opts.border.color, btnHov && !effDis, btnPress && !effDis, effDis, btnBorder);
            }
            if (effDis) {
                btnBg = btnBg.WithAlphaF(theme.disabledOpacity);
                btnBorder = btnBorder.WithAlphaF(theme.disabledOpacity);
            }

            theme.Painter().DrawFrame(canvas, theme, FrameKind::Button, FramePaintParams{
                .rect = btnRect,
                .radius = radius,
                .explicitRadius = opts.border.radius.has_value(),
                .bg = btnBg,
                .border = btnBorder,
                .borderWidth = baseStrokeW,
                .hovered = btnHov && !effDis,
                .pressed = btnPress && !effDis,
                .disabled = effDis,
                .accent = accentCol
            });
            const keel::f32 shift = theme.Painter().GetButtonContentOffset(theme, btnPress, false, effDis);
            const Rect icRect(
                btnRect.x + (btnRect.w - iconSz) * 0.5f + shift,
                btnRect.y + (btnRect.h - iconSz) * 0.5f + shift,
                iconSz,
                iconSz
            );
            const Color icCol = effDis
                ? unitCol.WithAlphaF(theme.disabledOpacity)
                : ((btnHov || btnPress) ? (hasStatus ? accentCol : pal.textPrimary) : pal.textPrimary);
            ic.Draw(canvas, icRect, icCol);
        };

        drawSquareStepBtn(rects.stepMinusRect, effMinusIcon, stepMinusHovered, stepMinusPressed, stepMinusDisabled);
        drawSquareStepBtn(rects.stepPlusRect, effPlusIcon, stepPlusHovered, stepPlusPressed, stepPlusDisabled);
    }

    const keel::f32 inputFont = theme.ResolveFontSize(opts.valueFormat, TextRole::LabelMedium, size);
    const keel::f32 affixInnerGap = 4.0f;

    if (opts.prefix.HasContentOrReserve() && rects.prefixRect.w > 0.0f) {
        const keel::f32 pFont = theme.ResolveFontSize(opts.prefix.text, TextRole::LabelMedium, size);
        const Color pTextCol = theme.ResolveTextColor(opts.prefix.text, UiVariant::Secondary, disabled, inputHovered, focused);
        const Color pIconCol = opts.prefix.text.color.HasAny() ? pTextCol : unitCol;
        TextUtil::DrawAffix(canvas, opts.prefix, rects.prefixRect, pFont, m.iconSize, pTextCol, pIconCol, affixInnerGap);
    }

    if (effStyle == SpinBoxStepStyle::Inline) {
        const keel::f32 iconSz = keel::max(10.0f, m.iconSize);
        const keel::f32 btnRadius = 4.0f;
        const keel::f32 sepInsetY = 5.0f;

        auto drawInlineStepBtn = [&](const Rect& btnRect, const Icon& ic, bool btnHov, bool btnPress, bool btnDis) {
            if (btnRect.w <= 0.0f || btnRect.h <= 0.0f) return;
            const bool effDis = disabled || btnDis;
            Color btnBg = pal.surfaceHover.WithAlphaF(effDis ? 0.18f : 0.45f);
            Color btnBorder = pal.borderSubtle.WithAlphaF(effDis ? 0.25f : 0.65f);
            if (!effDis) {
                if (btnPress) {
                    btnBg = accentCol.WithAlphaF(0.28f);
                    btnBorder = accentCol;
                } else if (btnHov) {
                    btnBg = pal.surfaceHover;
                    btnBorder = hasStatus ? accentCol.WithAlphaF(0.75f) : pal.borderHover;
                }
            }
            theme.Painter().DrawFrame(canvas, theme, FrameKind::DropdownButton, FramePaintParams{
                .rect = btnRect,
                .radius = btnRadius,
                .bg = btnBg,
                .border = btnBorder,
                .borderWidth = 1.0f,
                .hovered = btnHov && !effDis,
                .pressed = btnPress && !effDis,
                .disabled = effDis,
                .accent = accentCol
            });
            const keel::f32 shift = theme.Painter().GetButtonContentOffset(theme, btnPress, false, effDis);
            const Rect icRect(
                btnRect.x + (btnRect.w - iconSz) * 0.5f + shift,
                btnRect.y + (btnRect.h - iconSz) * 0.5f + shift,
                iconSz,
                iconSz
            );
            const Color icCol = effDis
                ? unitCol.WithAlphaF(theme.disabledOpacity)
                : ((btnHov || btnPress) ? (hasStatus ? accentCol : pal.textPrimary) : pal.textPrimary);
            ic.Draw(canvas, icRect, icCol);
        };

        drawInlineStepBtn(rects.stepPlusRect, effPlusIcon, stepPlusHovered, stepPlusPressed, stepPlusDisabled);
        drawInlineStepBtn(rects.stepMinusRect, effMinusIcon, stepMinusHovered, stepMinusPressed, stepMinusDisabled);

        // Subtle vertical separator before stepper buttons
        theme.Painter().DrawDivider(
            canvas, theme,
            {rects.stepSepX, boxRect.y + sepInsetY},
            {rects.stepSepX, boxRect.Bottom() - sepInsetY},
            disabled ? pal.border.WithAlphaF(0.25f) : pal.border.WithAlphaF(0.65f),
            1.0f
        );
    }

    if (opts.suffix.HasContentOrReserve() && rects.suffixRect.w > 0.0f) {
        const keel::f32 sFont = theme.ResolveFontSize(opts.suffix.text, TextRole::LabelMedium, size);
        const Color sTextCol = theme.ResolveTextColor(opts.suffix.text, UiVariant::Secondary, disabled, hovered, focused);
        const Color sIconCol = opts.suffix.text.color.HasAny() ? sTextCol : unitCol;
        TextUtil::DrawAffix(canvas, opts.suffix, rects.suffixRect, sFont, m.iconSize, sTextCol, sIconCol, affixInnerGap);
    }

    const Rect textRect = rects.textRect;
    canvas.PushClip(textRect);

    if (focused && !disabled && selStart != selEnd && !displayText.empty()) {
        const keel::usize s0 = keel::min(keel::min(selStart, selEnd), displayText.size());
        const keel::usize s1 = keel::min(keel::max(selStart, selEnd), displayText.size());
        if (s1 > s0) {
            const keel::f32 x0 = textRect.x - scrollX + canvas.MeasureText(displayText.substr(0, s0), inputFont).x;
            const keel::f32 x1 = textRect.x - scrollX + canvas.MeasureText(displayText.substr(0, s1), inputFont).x;
            const keel::f32 selH = inputFont * 1.25f;
            const keel::f32 selY = boxRect.y + (boxRect.h - selH) * 0.5f;
            const Rect selRect(x0, selY, keel::max(1.0f, x1 - x0), selH);
            canvas.DrawRoundRect(selRect, 2.0f, pal.accent.WithAlpha(88), Color::Transparent(), 0.0f);
        }
    }

    if (!displayText.empty()) {
        if (focused || scrollX > 0.0f) {
            const keel::f32 fullW = keel::max(textRect.w, canvas.MeasureText(displayText, inputFont).x + 8.0f);
            const Rect scrolledRect(textRect.x - scrollX, textRect.y, fullW, textRect.h);
            canvas.DrawTextBox(displayText, scrolledRect, inputFont, textCol, 0.0f, 0.5f);
        } else {
            canvas.DrawTextBox(displayText, textRect, inputFont, textCol, 0.0f, 0.5f);
        }
    }

    if (focused && !disabled && !opts.readOnly && cursorVisible) {
        const keel::usize safeCursor = keel::min(cursor, displayText.size());
        const keel::StringRef sub = displayText.substr(0, safeCursor);
        const keel::f32 subW = canvas.MeasureText(sub, inputFont).x;
        const keel::f32 caretX = textRect.x - scrollX + subW;
        const keel::f32 caretH = inputFont * 1.15f;
        const keel::f32 caretY = boxRect.y + (boxRect.h - caretH) * 0.5f;
        canvas.DrawLine({caretX, caretY}, {caretX, caretY + caretH}, pal.caret, cursorWidth);
    }
    canvas.PopClip();
}

} // namespace guikit
