#pragma once

#include "guikit/fields/select.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/internal_aliases.hpp"
#include "guikit/engine/scrollbar.hpp"
#include "guikit/style/field_frame.hpp"
#include "guikit/style/style_painter.hpp"
#include "guikit/text/text_util.hpp"
#include "keel/core.h"
#include "keel/format.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace guikit::detail::select_impl {

struct SelectChipVisual {
    UiText text{};
    UiAffix prefix{};
    keel::usize itemIndex{0};
    bool removeHovered{false};
};

struct SelectData {
    static constexpr keel::usize kMaxChips = 16;

    SelectOptions opts{};
    UiText displayText{};
    UiText fullDisplayText{};
    UiText compactDisplayText{};
    keel::usize cursor{0};
    keel::usize selStart{0};
    keel::usize selEnd{0};
    keel::f32 scrollX{0.0f};
    keel::f32 cursorWidth{1.5f};
    keel::f32 naturalWidth{0.0f};
    keel::f32 expandedWidth{0.0f};
    keel::f32 compactWidth{0.0f};
    bool isEditing{false};
    bool cursorVisible{false};
    bool showClearBtn{false};
    bool clearHovered{false};
    bool chevronHovered{false};
    bool isMulti{false};
    keel::StaticArray<SelectChipVisual, kMaxChips> chips{};
    keel::usize chipCount{0};
    keel::usize totalSelectedCount{0};
};

ControlSpec EffectiveSelectControl(const SelectOptions& opts, UiSize size, const UiTheme& theme) noexcept;
Vec2 MeasureSelectBox(const SelectOptions& opts, UiSize size, const UiTheme& theme) noexcept;
keel::usize SnapToUtf8CodepointBoundary(keel::StringRef text, keel::usize idx) noexcept;
bool FindCaseInsensitiveSubstring(
    keel::StringRef haystack,
    keel::StringRef needle,
    keel::usize& outBytePos,
    keel::usize& outByteLen
) noexcept;
bool ContainsCaseInsensitive(keel::StringRef haystack, keel::StringRef needle) noexcept;
bool MatchesSelectFilter(const SelectItem& item, keel::StringRef query) noexcept;

struct SelectBoxRects {
    Rect boxRect{};
    Rect textRect{};
    Rect clearRect{};
    Rect chevronRect{};
};

inline constexpr keel::f32 kSelectPopupOuterPadX = 4.0f;
inline constexpr keel::f32 kSelectPopupOuterPadY = 4.0f;
inline constexpr keel::f32 kSelectPopupCheckGap = 6.0f;
inline constexpr keel::f32 kMultiSelectCheckboxSize = 14.0f;
inline constexpr keel::f32 kMultiSelectCheckboxGap = 8.0f;

struct SelectPopupLayout {
    keel::f32 outerPadX{kSelectPopupOuterPadX};
    keel::f32 outerPadY{kSelectPopupOuterPadY};
    keel::f32 popInset{1.0f};
    keel::f32 rightPad{kSelectPopupOuterPadX};
    keel::f32 innerPadX{4.0f};
    keel::f32 itemW{0.0f};
    keel::f32 viewportH{0.0f};
    keel::f32 maxScrollY{0.0f};
    bool hasScrollbar{false};
};

SelectPopupLayout ResolveSelectPopupLayout(
    Rect popupRect,
    keel::f32 totalContentH,
    UiSize size,
    const UiTheme& theme
) noexcept;

Rect ComputeSelectPopupRect(
    Rect boxRect,
    keel::f32 fallbackW,
    keel::f32 maxPopupRowContentW,
    keel::f32 emptyTextW,
    bool showEmptyState,
    keel::usize rowCount,
    const SelectOptions& opts,
    UiSize size,
    const UiTheme& theme,
    Rect viewport
) noexcept;


SelectBoxRects ResolveSelectBoxRects(
    Rect bounds,
    const UiAffix& activePrefix,
    const UiAffix& activeSuffix,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    bool showClearBtn
) noexcept;

} // namespace guikit::detail::select_impl
