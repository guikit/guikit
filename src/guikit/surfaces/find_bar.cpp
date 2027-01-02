#include "guikit/surfaces/find_bar.hpp"

#include "guikit/actions/button.hpp"
#include "guikit/display/text.hpp"
#include "guikit/engine/anchored_overlay.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/surfaces/box.hpp"
#include "keel/math.h"

namespace guikit {

namespace {

struct InlineBarMetrics {
    keel::f32 padX{8.0f};
    keel::f32 padY{4.0f};
    keel::f32 gap{4.0f};
    keel::f32 rowH{22.0f};
    keel::f32 sqBtn{22.0f};
};

[[nodiscard]] InlineBarMetrics ResolveInlineBarMetrics(
    const UiTheme& theme,
    ICanvas* canvas,
    UiSize tbSize
) noexcept {
    const ComponentMetrics& cm = theme.GetMetrics(tbSize);
    ButtonOptions sqMeasureOpts{};
    sqMeasureOpts.icon = Icon::Close();
    sqMeasureOpts.square = true;
    const Vec2 sqSz = detail::Button::Measure(sqMeasureOpts, tbSize, canvas, theme);
    const keel::f32 inputH = theme.GetInputField(tbSize).defaultHeight;

    InlineBarMetrics m{};
    m.padX = keel::max(8.0f, cm.itemGap);
    m.padY = keel::max(4.0f, keel::round(cm.itemGap * 0.65f));
    m.gap = keel::max(3.0f, keel::round(cm.itemGap * 0.55f));
    m.sqBtn = sqSz.x;
    m.rowH = keel::max(sqSz.y, inputH);
    return m;
}

void RenderEdgeHairline(Context& ui, const UiTheme& theme) {
    if (auto div = guikit::Box(ui, {
        .width = SizeMode::Stretch,
        .height = AxisSize::Fixed(1.0f),
        .background = theme.palette.borderSubtle
    })) {
        keel::discard(div);
    }
}

[[nodiscard]] constexpr detail::AnchoredOverlayAlign ToAnchoredOverlayAlign(FindBarPosition pos) noexcept {
    switch (pos) {
        case FindBarPosition::TopLeft:       return detail::AnchoredOverlayAlign::TopLeft;
        case FindBarPosition::TopCenter:     return detail::AnchoredOverlayAlign::TopCenter;
        case FindBarPosition::TopStretch:    return detail::AnchoredOverlayAlign::TopStretch;
        case FindBarPosition::BottomRight:   return detail::AnchoredOverlayAlign::BottomRight;
        case FindBarPosition::BottomLeft:    return detail::AnchoredOverlayAlign::BottomLeft;
        case FindBarPosition::BottomCenter:  return detail::AnchoredOverlayAlign::BottomCenter;
        case FindBarPosition::BottomStretch: return detail::AnchoredOverlayAlign::BottomStretch;
        case FindBarPosition::TopRight:
        case FindBarPosition::Auto:
        default:                             return detail::AnchoredOverlayAlign::TopRight;
    }
}

} // namespace

void FindBarResult::DetachNode(detail::Node*& ioOverlayNode) noexcept {
    if (ioOverlayNode != nullptr && ioOverlayNode->parent != nullptr) {
        ioOverlayNode->parent->RemoveChild(ioOverlayNode);
    }
    ioOverlayNode = nullptr;
}

void FindBarResult::DetachFromParent() noexcept {
    DetachNode(overlayNode);
}

void GoToBarResult::DetachNode(detail::Node*& ioOverlayNode) noexcept {
    FindBarResult::DetachNode(ioOverlayNode);
}

void GoToBarResult::DetachFromParent() noexcept {
    DetachNode(overlayNode);
}

keel::f32 MeasureInlineFindBarHeight(
    const UiTheme& theme,
    ICanvas* canvas,
    UiSize size,
    bool replaceOpen
) noexcept {
    const InlineBarMetrics m = ResolveInlineBarMetrics(theme, canvas, size);
    const keel::f32 rowsH = replaceOpen ? (m.rowH * 2.0f + m.gap) : m.rowH;
    // +1.0f accounts for the subtle bottom divider border
    return keel::ceil(rowsH + m.padY * 2.0f + 1.0f);
}

keel::f32 MeasureInlineGoToBarHeight(
    const UiTheme& theme,
    ICanvas* canvas,
    UiSize size
) noexcept {
    return MeasureInlineFindBarHeight(theme, canvas, size, false);
}

FindBarResult FindBar(
    Context& ui,
    keel::String& query,
    const FindBarOptions& opts,
    keel::CallSite loc
) {
    FindBarResult out{};
    const FindBarMode effMode = ResolveFindBarMode(opts.mode, ui.GetZone());
    const FindBarPosition effPos = ResolveFindBarPosition(opts.position, ui.GetZone());
    out.effectiveMode = effMode;
    out.effectivePosition = effPos;
    const bool isOverlay = (effMode == FindBarMode::Overlay);
    const bool isPersistent = (effMode == FindBarMode::PersistentBar);
    const bool isBottom = IsFindBarBottom(effPos);
    const bool isStretchOverlay = isOverlay && IsFindBarStretchOverlay(effPos);
    const bool useWideLayout = !isOverlay || isStretchOverlay;

    const UiTheme& theme = ui.GetTheme();
    const UiStrings& uiStrings = ui.GetStrings();
    const bool effDisabled = opts.disabled || ui.IsDisabled();
    const UiSize tbSize = opts.size;
    const ComponentMetrics& cm = theme.GetMetrics(tbSize);
    ICanvas* canvas = ui.GetCanvas();

    const InlineBarMetrics ibm = ResolveInlineBarMetrics(theme, canvas, tbSize);
    const keel::f32 padX = isOverlay ? keel::max(3.5f, cm.itemGap * 0.65f) : ibm.padX;
    const keel::f32 padY = isOverlay ? keel::max(3.5f, cm.itemGap * 0.65f) : ibm.padY;
    const keel::f32 gap = isOverlay ? keel::max(2.5f, cm.itemGap * 0.50f) : ibm.gap;
    const keel::f32 sqBtn = ibm.sqBtn;
    const keel::f32 rad = isOverlay ? theme.ResolveRadius(keel::kNullOpt, tbSize) : 0.0f;

    keel::f32 togglesWidth = 0.0f;
    for (keel::usize i = 0u; i < opts.toggles.size(); ++i) {
        const auto& tg = opts.toggles[i];
        if (tg.square) {
            togglesWidth += sqBtn + gap;
        } else {
            ButtonOptions mOpts{};
            mOpts.text = tg.text;
            mOpts.icon = tg.icon;
            mOpts.square = false;
            togglesWidth += detail::Button::Measure(mOpts, tbSize, canvas, theme).x + gap;
        }
    }

    const bool hasStatus = !opts.status.text.empty() || static_cast<bool>(opts.evaluateStatus);
    const keel::f32 countW = !hasStatus
        ? 0.0f
        : (opts.statusWidthDp > 0.0f ? opts.statusWidthDp : keel::round(cm.defaultHeight * 2.5f));
    const keel::f32 leadW = opts.showReplaceToggle ? (sqBtn + gap) : 0.0f;
    const keel::u32 actionBtnCount = (opts.showNavButtons ? 2u : 0u) + (isPersistent ? 0u : 1u);
    const keel::f32 navBtnsW = keel::as<keel::f32>(actionBtnCount) * (sqBtn + gap);
    const keel::f32 trailW = togglesWidth + (countW > 0.0f ? (countW + gap) : 0.0f) + navBtnsW;

    keel::f32 findInputW = 240.0f;
    if (isOverlay) {
        const keel::f32 maxPanelW = opts.maxPanelWidth > 0.0f
            ? opts.maxPanelWidth
            : (cm.defaultHeight * 14.5f);
        const keel::f32 availPanelW = opts.availableHostWidth > 1.0f
            ? keel::min(maxPanelW, keel::max(cm.defaultHeight * 6.5f, opts.availableHostWidth - cm.itemGap))
            : maxPanelW;
        findInputW = keel::max(cm.defaultHeight * 2.4f, availPanelW - padX * 2.0f - leadW - trailW);
    } else {
        const keel::f32 preferredW = opts.maxPanelWidth > 0.0f ? opts.maxPanelWidth : 260.0f;
        if (opts.availableHostWidth > 1.0f) {
            const keel::f32 maxFit = keel::max(cm.defaultHeight * 3.0f, opts.availableHostWidth - padX * 2.0f - leadW - trailW);
            findInputW = keel::min(preferredW, maxFit);
        } else {
            findInputW = preferredW;
        }
    }

    const Id overlayPanelId = opts.panelIdOverride.IsValid()
        ? opts.panelIdOverride
        : ui.MakeChildId(loc);
    out.panelId = overlayPanelId;

    bool findEnterSubmitted = false;
    bool replaceEnterSubmitted = false;

    auto renderContents = [&]() {
        FindBarStatus effStatus = opts.status;

        if (auto row1 = guikit::Row(ui, {
            .gap = gap,
            .padding = Padding::All(0.0f),
            .align = Alignment::Center,
            .width = useWideLayout ? AxisSize(SizeMode::Stretch) : AxisSize(SizeMode::Fit),
            .height = SizeMode::Fit
        })) {
            keel::discard(row1);
            if (opts.showReplaceToggle) {
                if (guikit::Button(ui, {
                    .icon = opts.replaceOpen ? Icon::ChevronDown() : Icon::ChevronRight(),
                    .active = opts.replaceOpen,
                    .square = true,
                    .focusable = false,
                    .tooltip = ui.FormatTooltip("Toggle Replace", KeyAction::Replace),
                    .disabled = effDisabled,
                    .size = tbSize,
                    .style = opts.replaceOpen ? ButtonStyle::Solid : ButtonStyle::Ghost,
                    .variant = opts.replaceOpen ? UiVariant::Primary : UiVariant::Default
                }).clicked) {
                    out.replaceToggleClicked = true;
                }
            }

            {
                auto trapScope = ui.ScopedFocusOwner(overlayPanelId, /*trapTab=*/!isPersistent);
                keel::discard(trapScope);
                constexpr keel::CallSite kFindLoc = keel::CallSite::current();
                const Id findInputId = ui.PeekNextChildId(kFindLoc);
                out.findInputId = findInputId;
                if (opts.requestFocus) {
                    if (opts.hostFocusId.IsValid()) {
                        ui.BindFocusOwner(opts.hostFocusId, findInputId, /*trapTab=*/false);
                    }
                    ui.BindFocusOwner(overlayPanelId, findInputId, /*trapTab=*/!isPersistent);
                    ui.RequestFocus(findInputId, FocusReason::Keyboard);
                }
                if (opts.requestFocus || opts.syncEditBuffer) {
                    if (ui.IsFocused(findInputId) || ui.HasActiveTextEdit(findInputId)) {
                        const keel::StringRef cur = ui.EnsureTextEdit(findInputId, query.as_ref(), /*multiline=*/false, effDisabled);
                        if (opts.syncEditBuffer) {
                            ui.SetTextEditBuffer(findInputId, query.as_ref());
                            ui.SetTextEditCursor(findInputId, query.size(), 0u);
                        } else {
                            ui.SetTextEditCursor(findInputId, cur.size(), 0u);
                        }
                    }
                }
                const UiText ph = opts.placeholder.empty() ? UiText(uiStrings.findPlaceholder) : opts.placeholder;
                const bool stretchInput = useWideLayout && opts.stretchInputInBar;
                InputFieldOptions inOpts{};
                inOpts.placeholder = ph;
                if (useWideLayout) {
                    inOpts.prefix = Icon::Search();
                }
                inOpts.clearable = isPersistent;
                inOpts.selectAllOnFocus = true;
                inOpts.blurOnSubmit = false;
                inOpts.blurOnCancel = false;
                inOpts.showPlaceholderWhenFocused = true;
                inOpts.disabled = effDisabled;
                inOpts.size = tbSize;
                inOpts.width = stretchInput ? AxisSize(SizeMode::Stretch) : AxisSize::Fixed(findInputW);

                const Response findRes = guikit::InputField(ui, query, inOpts, kFindLoc);
                out.findFocused = findRes.focused;
                if (findRes.changed) {
                    out.queryChanged = true;
                }
                if (findRes.submitted) {
                    findEnterSubmitted = true;
                }
                if (isPersistent && findRes.focused && ui.ConsumeAction(KeyAction::Cancel)) {
                    if (!query.empty()) {
                        query.clear();
                        ui.SetTextEditBuffer(findInputId, "");
                        ui.SetTextEditCursor(findInputId, 0u, 0u);
                        out.queryChanged = true;
                    } else {
                        out.blurRequested = true;
                    }
                    ui.RequestRepaint(2);
                }
            }

            for (keel::usize i = 0u; i < opts.toggles.size(); ++i) {
                auto tScope = ui.IdScope(keel::as<keel::u64>(i));
                keel::discard(tScope);
                const auto& tg = opts.toggles[i];
                if (guikit::Button(ui, {
                    .text = tg.text,
                    .icon = tg.icon,
                    .active = tg.active,
                    .square = tg.square,
                    .focusable = false,
                    .tooltip = tg.tooltip,
                    .disabled = effDisabled || tg.disabled,
                    .size = tbSize,
                    .style = tg.active ? ButtonStyle::Solid : ButtonStyle::Ghost,
                    .variant = tg.active ? UiVariant::Primary : UiVariant::Default
                }).clicked) {
                    out.clickedToggleIndex = keel::as<keel::i32>(i);
                }
            }

            if (opts.evaluateStatus) {
                effStatus = opts.evaluateStatus(out.queryChanged, out.clickedToggleIndex);
            }

            if (!effStatus.text.empty() && countW > 0.0f) {
                if (auto cntBox = guikit::Row(ui, {
                    .padding = Padding::All(0.0f),
                    .align = Alignment::Center,
                    .justify = Justify::Center,
                    .width = AxisSize::Fixed(countW),
                    .height = SizeMode::Fit
                })) {
                    keel::discard(cntBox);
                    guikit::Text(ui, effStatus.text, {
                        .role = TextRole::LabelSmall,
                        .variant = effStatus.variant
                    });
                }
            }

            if (opts.showNavButtons) {
                if (guikit::Button(ui, {
                    .icon = Icon::ArrowUp(),
                    .square = true,
                    .focusable = false,
                    .tooltip = ui.FormatTooltip("Previous Match", KeyAction::FindPrev),
                    .disabled = effDisabled || !effStatus.canPrev,
                    .size = tbSize,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                    out.prevRequested = true;
                }

                if (guikit::Button(ui, {
                    .icon = Icon::ArrowDown(),
                    .square = true,
                    .focusable = false,
                    .tooltip = ui.FormatTooltip("Next Match", KeyAction::FindNext),
                    .disabled = effDisabled || !effStatus.canNext,
                    .size = tbSize,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                    out.nextRequested = true;
                }
            }

            if (useWideLayout && !opts.stretchInputInBar && !isPersistent) {
                guikit::Spacer(ui);
            }

            if (!isPersistent) {
                if (guikit::Button(ui, {
                    .icon = Icon::Close(),
                    .square = true,
                    .focusable = false,
                    .tooltip = ui.FormatTooltip("Close", KeyAction::Cancel),
                    .disabled = effDisabled,
                    .size = tbSize,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                    out.closeRequested = true;
                }
            }
        }

        if (opts.replaceOpen && opts.replaceQuery != nullptr) {
            if (auto row2 = guikit::Row(ui, {
                .gap = gap,
                .padding = Padding(leadW, 0.0f, 0.0f, 0.0f),
                .align = Alignment::Center,
                .width = useWideLayout ? AxisSize(SizeMode::Stretch) : AxisSize(SizeMode::Fit),
                .height = SizeMode::Fit
            })) {
                keel::discard(row2);
                {
                    auto trapScope = ui.ScopedFocusOwner(overlayPanelId, /*trapTab=*/!isPersistent);
                    keel::discard(trapScope);
                    constexpr keel::CallSite kRepLoc = keel::CallSite::current();
                    const Id repInputId = ui.PeekNextChildId(kRepLoc);
                    out.replaceInputId = repInputId;
                    if (opts.requestReplaceFocus) {
                        if (opts.hostFocusId.IsValid()) {
                            ui.BindFocusOwner(opts.hostFocusId, repInputId, /*trapTab=*/false);
                        }
                        ui.BindFocusOwner(overlayPanelId, repInputId, /*trapTab=*/!isPersistent);
                        ui.RequestFocus(repInputId, FocusReason::Keyboard);
                    }
                    if (opts.requestReplaceFocus || opts.syncReplaceBuffer) {
                        if (ui.IsFocused(repInputId) || ui.HasActiveTextEdit(repInputId)) {
                            const keel::StringRef cur = ui.EnsureTextEdit(repInputId, opts.replaceQuery->as_ref(), /*multiline=*/false, effDisabled);
                            if (opts.syncReplaceBuffer) {
                                ui.SetTextEditBuffer(repInputId, opts.replaceQuery->as_ref());
                                ui.SetTextEditCursor(repInputId, opts.replaceQuery->size(), 0u);
                            } else {
                                ui.SetTextEditCursor(repInputId, cur.size(), 0u);
                            }
                        }
                    }
                    const bool stretchRepInput = useWideLayout && opts.stretchInputInBar;
                    const keel::f32 repInputW = isOverlay ? (findInputW + togglesWidth) : findInputW;
                    const UiText rph = opts.replacePlaceholder.empty()
                        ? UiText(uiStrings.replacePlaceholder)
                        : opts.replacePlaceholder;
                    const Response repRes = guikit::InputField(ui, *opts.replaceQuery, {
                        .placeholder = rph,
                        .selectAllOnFocus = true,
                        .blurOnSubmit = false,
                        .blurOnCancel = false,
                        .disabled = effDisabled,
                        .size = tbSize,
                        .width = stretchRepInput ? AxisSize(SizeMode::Stretch) : AxisSize::Fixed(repInputW)
                    }, kRepLoc);
                    out.replaceFocused = repRes.focused;
                    if (repRes.submitted) {
                        replaceEnterSubmitted = true;
                    }
                }

                if (guikit::Button(ui, {
                    .text = "1",
                    .icon = Icon::Replace(),
                    .focusable = false,
                    .tooltip = "Replace Next Match",
                    .disabled = effDisabled || !effStatus.canReplace,
                    .size = tbSize,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                    out.replaceOneRequested = true;
                }

                if (guikit::Button(ui, {
                    .text = uiStrings.replaceAll,
                    .icon = Icon::ReplaceAll(),
                    .focusable = false,
                    .tooltip = "Replace All Matches",
                    .disabled = effDisabled || !effStatus.canReplace,
                    .size = tbSize,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                    out.replaceAllRequested = true;
                }
            }
        }
    };

    if (!isOverlay && opts.inFlowContainer) {
        if (auto barCol = guikit::Column(ui, {
            .gap = 0.0f,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        })) {
            out.overlayNode = barCol.GetNode();
            if (isBottom) {
                RenderEdgeHairline(ui, theme);
            }
            if (auto barBox = guikit::Box(ui, {
                .direction = FlexDirection::Column,
                .gap = gap,
                .padding = Padding::Symmetric(padX, padY),
                .width = SizeMode::Stretch,
                .height = SizeMode::Fit,
                .background = theme.palette.surface
            })) {
                keel::discard(barBox);
                renderContents();
            }
            if (!isBottom) {
                RenderEdgeHairline(ui, theme);
            }
        }
    } else if (!isOverlay) {
        if (auto ov = detail::BeginAnchoredOverlay(ui, overlayPanelId, {
            .align = isBottom ? detail::AnchoredOverlayAlign::BottomStretch : detail::AnchoredOverlayAlign::TopStretch,
            .dockedBar = true,
            .hostMargin = isBottom
                ? Padding(opts.hostMargin.left, 0.0f, opts.hostMargin.right, opts.hostMargin.bottom)
                : Padding(opts.hostMargin.left, opts.hostMargin.top, opts.hostMargin.right, 0.0f),
            .padding = Padding::All(0.0f),
            .gap = 0.0f,
            .cornerRadius = 0.0f,
            .size = tbSize,
            .direction = FlexDirection::Column
        })) {
            out.overlayNode = ov.GetNode();
            if (isBottom) {
                RenderEdgeHairline(ui, theme);
            }
            if (auto barBox = guikit::Box(ui, {
                .direction = FlexDirection::Column,
                .gap = gap,
                .padding = Padding::Symmetric(padX, padY),
                .width = SizeMode::Stretch,
                .height = SizeMode::Fit
            })) {
                keel::discard(barBox);
                renderContents();
            }
            if (!isBottom) {
                RenderEdgeHairline(ui, theme);
            }
        }
    } else {
        if (auto ov = detail::BeginAnchoredOverlay(ui, overlayPanelId, {
            .align = ToAnchoredOverlayAlign(effPos),
            .dockedBar = false,
            .hostMargin = opts.hostMargin,
            .padding = Padding::Symmetric(padX, padY),
            .gap = gap,
            .cornerRadius = rad,
            .size = tbSize,
            .direction = FlexDirection::Column
        })) {
            out.overlayNode = ov.GetNode();
            renderContents();
        }
    }

    if (findEnterSubmitted) {
        out.nextRequested = true;
    } else if (out.findInputId.IsValid() && ui.IsFocused(out.findInputId)) {
        KeyModifiers eMods{};
        if ((ui.ConsumeKey(Key::Enter, eMods) || ui.ConsumeKey(Key::NumpadEnter, eMods)) && eMods.shift) {
            out.prevRequested = true;
        }
    }

    if (replaceEnterSubmitted) {
        out.replaceOneRequested = true;
    } else if (out.replaceInputId.IsValid() && ui.IsFocused(out.replaceInputId)) {
        KeyModifiers eMods{};
        if ((ui.ConsumeKey(Key::Enter, eMods) || ui.ConsumeKey(Key::NumpadEnter, eMods)) &&
            eMods.ctrl && eMods.alt) {
            out.replaceAllRequested = true;
        }
    }

    return out;
}

GoToBarResult GoToBar(
    Context& ui,
    keel::String& query,
    const GoToBarOptions& opts,
    keel::CallSite loc
) {
    GoToBarResult out{};
    FindBarMode effMode = ResolveFindBarMode(opts.mode, ui.GetZone());
    if (effMode == FindBarMode::PersistentBar) {
        effMode = FindBarMode::InlineBar;
    }
    const FindBarPosition effPos = ResolveFindBarPosition(opts.position, ui.GetZone());
    out.effectiveMode = effMode;
    out.effectivePosition = effPos;
    const bool isOverlay = (effMode == FindBarMode::Overlay);
    const bool isBottom = IsFindBarBottom(effPos);
    const bool isStretchOverlay = isOverlay && IsFindBarStretchOverlay(effPos);
    const bool useWideLayout = !isOverlay || isStretchOverlay;

    const UiTheme& theme = ui.GetTheme();
    const bool effDisabled = opts.disabled || ui.IsDisabled();
    const UiSize tbSize = opts.size;
    const ComponentMetrics& cm = theme.GetMetrics(tbSize);
    ICanvas* canvas = ui.GetCanvas();

    const InlineBarMetrics ibm = ResolveInlineBarMetrics(theme, canvas, tbSize);
    const keel::f32 padX = isOverlay ? keel::max(3.5f, cm.itemGap * 0.65f) : ibm.padX;
    const keel::f32 padY = isOverlay ? keel::max(3.5f, cm.itemGap * 0.65f) : ibm.padY;
    const keel::f32 gap = isOverlay ? keel::max(2.5f, cm.itemGap * 0.50f) : ibm.gap;
    const keel::f32 sqBtn = ibm.sqBtn;
    const keel::f32 rad = isOverlay ? theme.ResolveRadius(keel::kNullOpt, tbSize) : 0.0f;

    const keel::f32 maxPanelW = opts.maxPanelWidth > 0.0f
        ? opts.maxPanelWidth
        : (cm.defaultHeight * 14.5f);
    const keel::f32 availPanelW = opts.availableHostWidth > 1.0f
        ? keel::min(maxPanelW, keel::max(cm.defaultHeight * 6.5f, opts.availableHostWidth - cm.itemGap))
        : maxPanelW;
    const keel::f32 inputW = opts.inputWidthDp > 0.0f
        ? opts.inputWidthDp
        : (isOverlay
               ? keel::clamp(
                     cm.defaultHeight * 3.8f,
                     56.0f,
                     keel::max(56.0f, availPanelW - padX * 2.0f - sqBtn - gap * 2.0f)
                 )
               : 160.0f);

    const Id overlayPanelId = opts.panelIdOverride.IsValid()
        ? opts.panelIdOverride
        : ui.MakeChildId(loc);
    out.panelId = overlayPanelId;

    auto renderContents = [&]() {
        if (auto rowG = guikit::Row(ui, {
            .gap = gap,
            .padding = Padding::All(0.0f),
            .align = Alignment::Center,
            .width = useWideLayout ? AxisSize(SizeMode::Stretch) : AxisSize(SizeMode::Fit),
            .height = SizeMode::Fit
        })) {
            keel::discard(rowG);
            if (!opts.label.empty()) {
                guikit::Text(ui, opts.label, {
                    .role = TextRole::LabelSmall,
                    .variant = UiVariant::Secondary
                });
            }

            const bool stretchGoTo = useWideLayout && (opts.inputWidthDp <= 0.0f);
            {
                auto trapScope = ui.ScopedFocusOwner(overlayPanelId, /*trapTab=*/true);
                keel::discard(trapScope);
                constexpr keel::CallSite kGoToLoc = keel::CallSite::current();
                const Id gotoInputId = ui.PeekNextChildId(kGoToLoc);
                out.inputId = gotoInputId;
                if (opts.requestFocus) {
                    if (opts.hostFocusId.IsValid()) {
                        ui.BindFocusOwner(opts.hostFocusId, gotoInputId, /*trapTab=*/false);
                    }
                    ui.BindFocusOwner(overlayPanelId, gotoInputId, /*trapTab=*/true);
                    ui.RequestFocus(gotoInputId, FocusReason::Keyboard);
                }
                if (opts.requestFocus || opts.syncEditBuffer) {
                    if (ui.IsFocused(gotoInputId) || ui.HasActiveTextEdit(gotoInputId)) {
                        const keel::StringRef cur = ui.EnsureTextEdit(gotoInputId, query.as_ref(), /*multiline=*/false, effDisabled);
                        if (opts.syncEditBuffer) {
                            ui.SetTextEditBuffer(gotoInputId, query.as_ref());
                            ui.SetTextEditCursor(gotoInputId, query.size(), 0u);
                        } else {
                            ui.SetTextEditCursor(gotoInputId, cur.size(), 0u);
                        }
                    }
                }
                const Response gotoRes = guikit::InputField(ui, query, {
                    .placeholder = opts.placeholder,
                    .filter = opts.filter,
                    .selectAllOnFocus = true,
                    .blurOnSubmit = false,
                    .blurOnCancel = false,
                    .showPlaceholderWhenFocused = true,
                    .disabled = effDisabled,
                    .size = tbSize,
                    .width = stretchGoTo ? AxisSize(SizeMode::Stretch) : AxisSize::Fixed(inputW)
                }, kGoToLoc);
                out.focused = gotoRes.focused;
                out.changed = gotoRes.changed;
                out.submitted = gotoRes.submitted;
            }

            if (useWideLayout && !stretchGoTo) {
                guikit::Spacer(ui);
            }

            if (guikit::Button(ui, {
                .icon = Icon::Close(),
                .square = true,
                .focusable = false,
                .tooltip = ui.FormatTooltip("Close", KeyAction::Cancel),
                .disabled = effDisabled,
                .size = tbSize,
                .style = ButtonStyle::Ghost
            }).clicked) {
                out.closeRequested = true;
            }
        }
    };

    if (!isOverlay && opts.inFlowContainer) {
        if (auto barCol = guikit::Column(ui, {
            .gap = 0.0f,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        })) {
            out.overlayNode = barCol.GetNode();
            if (isBottom) {
                RenderEdgeHairline(ui, theme);
            }
            if (auto barBox = guikit::Box(ui, {
                .direction = FlexDirection::Column,
                .gap = gap,
                .padding = Padding::Symmetric(padX, padY),
                .width = SizeMode::Stretch,
                .height = SizeMode::Fit,
                .background = theme.palette.surface
            })) {
                keel::discard(barBox);
                renderContents();
            }
            if (!isBottom) {
                RenderEdgeHairline(ui, theme);
            }
        }
    } else if (!isOverlay) {
        if (auto ov = detail::BeginAnchoredOverlay(ui, overlayPanelId, {
            .align = isBottom ? detail::AnchoredOverlayAlign::BottomStretch : detail::AnchoredOverlayAlign::TopStretch,
            .dockedBar = true,
            .hostMargin = isBottom
                ? Padding(opts.hostMargin.left, 0.0f, opts.hostMargin.right, opts.hostMargin.bottom)
                : Padding(opts.hostMargin.left, opts.hostMargin.top, opts.hostMargin.right, 0.0f),
            .padding = Padding::All(0.0f),
            .gap = 0.0f,
            .cornerRadius = 0.0f,
            .size = tbSize,
            .direction = FlexDirection::Column
        })) {
            out.overlayNode = ov.GetNode();
            if (isBottom) {
                RenderEdgeHairline(ui, theme);
            }
            if (auto barBox = guikit::Box(ui, {
                .direction = FlexDirection::Column,
                .gap = gap,
                .padding = Padding::Symmetric(padX, padY),
                .width = SizeMode::Stretch,
                .height = SizeMode::Fit
            })) {
                keel::discard(barBox);
                renderContents();
            }
            if (!isBottom) {
                RenderEdgeHairline(ui, theme);
            }
        }
    } else {
        if (auto ov = detail::BeginAnchoredOverlay(ui, overlayPanelId, {
            .align = ToAnchoredOverlayAlign(effPos),
            .dockedBar = false,
            .hostMargin = opts.hostMargin,
            .padding = Padding::Symmetric(padX, padY),
            .gap = gap,
            .cornerRadius = rad,
            .size = tbSize,
            .direction = FlexDirection::Column
        })) {
            out.overlayNode = ov.GetNode();
            renderContents();
        }
    }

    return out;
}

} // namespace guikit
