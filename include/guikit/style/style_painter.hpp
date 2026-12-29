#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/style/chrome_tokens.hpp"
#include "guikit/style/palette.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/math.h"
#include "keel/optional.h"

namespace guikit {

class ICanvas;

/// Semantic role of an interactive control frame passed to `IStylePainter::DrawFrame`.
/// (Container/panel/popup surfaces use `DrawSurfaceBg` / `DrawSurfaceFrame` with `SurfaceRole`.)
enum class FrameKind : keel::u8 {
    Input = 0,       ///< Editable text field / select box (sunken in Classic3D, bottom-accent in Fluent)
    Button,          ///< Push button (raised, sunken when pressed/active)
    ToolbarButton,   ///< Flat ghost toolbar / chrome button (thin bevel on hover/active in Classic3D)
    Badge,           ///< Tag / heading badge / status cell
    DropdownButton,  ///< Embedded field trigger button (Select chevron, DatePicker, SpinBox steppers)
    Keycap           ///< Keyboard shortcut keycap pill (raised 1px 3D key in Classic3D, subtle bordered pill otherwise)
};

/// Tri-state selection value passed to `IStylePainter::DrawCheckbox`.
enum class CheckState : keel::u8 {
    Unchecked = 0,
    Checked,
    Indeterminate
};

/// Chrome-driven layout & geometry metrics returned by `IStylePainter::GetChromeMetrics`.
struct ChromeMetrics {
    keel::f32  buttonPressOffset{0.0f};      ///< Pressed/active button content shift in dp
    keel::f32  frameBevelInset{0.0f};        ///< Inner frame/bevel inset in dp (e.g. 2.0f for Bevel3D)
    keel::f32  tabGapOverride{-1.0f};        ///< Explicit TabBar gap in dp (< 0 uses theme default)
    keel::f32  sliderTrackMinHeight{0.0f};   ///< Minimum slider track thickness in dp (e.g. 6.0f for Bevel3D double-bevel groove)
    keel::f32  progressBarMinHeight{0.0f};   ///< Minimum progress bar thickness in dp
    keel::f32  progressBarHeightBonus{0.0f}; ///< Extra progress bar thickness in dp (e.g. segmented 3D well)
    BadgeShape badgeShape{BadgeShape::Pill}; ///< Badge/tag corner rounding policy
    bool       solidSelectionHighlight{false}; ///< True when selected rows use solid accent fill requiring accentText foreground
    bool       recessedRegions{false};         ///< True when dialog/overlay inputs & lists render as inset sunken wells (Bevel3D)
    bool       suppressFocusRing{false};       ///< True when focus uses color/bracket shift (`FocusStyle::ColorOnly`) instead of outer border rings
    bool       csdWindowFrame{false};          ///< True when theme draws its own outer CSD window frame (`SurfaceRole::Window`)
    bool       recessedStatusCells{false};     ///< True when StatusBar segments render as individual thin sunken 3D cells (Bevel3D)
    bool       fieldHoverSurfaceFill{true};    ///< True when hovering a default input swaps `inputBackground` to `surface`
};

/// Tab bar chrome style passed to `IStylePainter::DrawTabChrome` without pulling action headers into style/.
enum class TabChromeStyle : keel::u8 {
    Underline = 0,
    Card,
    Pill,
    Folder
};

/// Parameters describing a container/overlay/view surface rendered via `DrawSurfaceBg` / `DrawSurfaceFrame` / `DrawSurfaceTitle`.
struct SurfacePaintParams {
    Rect        rect{};
    SurfaceRole role{SurfaceRole::Flat};
    DockSeam    dockSeam{DockSeam::None};
    keel::f32   radius{0.0f};
    bool        explicitRadius{false};
    Color       bg{Color::Transparent()};
    Color       border{Color::Transparent()};
    keel::f32   borderWidth{0.0f};
    bool        explicitBorder{false};
    Elevation   elevation{Elevation::None};
    keel::f32   shadowScale{1.0f};
    keel::Optional<const Gradient&> bgGradient{keel::kNullOpt};     ///< Optional explicit per-surface background gradient (arena/stack lifetime)
    keel::Optional<const Gradient&> borderGradient{keel::kNullOpt}; ///< Optional explicit per-surface border gradient (arena/stack lifetime)
    keel::StringRef title{};                 ///< Optional caption drawn into the top border (`CardOptions::title`; group box / text-mode panel title)
    bool        active{false};               ///< True when the surface represents the active pane (highlights `title` caption in `BoxLine` / group-box chrome)
};

/// Two-phase pass selector for `IStylePainter::DrawFrame` (mirrors `DrawSurfaceBg` / `DrawSurfaceFrame` for composite controls).
enum class FramePaintLayer : keel::u8 {
    All = 0,        ///< Single-pass shadow + background fill + border/bevel/focus indicator (default)
    Background = 1, ///< Shadow + background fill only (drawn beneath clipped interior sub-surfaces)
    Border = 2      ///< Border / 3D bevel / bottom accent / focus indicator only (drawn on top of interior sub-surfaces)
};

/// Parameters describing a generic control frame for `IStylePainter::DrawFrame`.
struct FramePaintParams {
    Rect      rect{};
    keel::f32 radius{0.0f};
    bool      explicitRadius{false};
    Color     bg{Color::Transparent()};
    Color     border{Color::Transparent()};
    keel::f32 borderWidth{0.0f};
    bool      explicitBorder{false};
    bool      borderless{false};           ///< True for `FieldStyle::Borderless` inputs without explicit border overrides
    bool      hovered{false};
    bool      pressed{false};
    bool      active{false};
    bool      focused{false};
    bool      disabled{false};
    Elevation elevation{Elevation::None};
    keel::f32 shadowScale{1.0f};
    Color     accent{Color::Transparent()}; ///< Optional semantic accent color (used e.g. by Fluent BottomAccent focus bar)
    bool      hasStatusAccent{false};       ///< True when field has an active semantic status (Success/Warning/Danger/Info)
    keel::Optional<const Gradient&> bgGradient{keel::kNullOpt};     ///< Optional explicit per-control background gradient
    keel::Optional<const Gradient&> borderGradient{keel::kNullOpt}; ///< Optional explicit per-control border gradient
    FramePaintLayer layer{FramePaintLayer::All}; ///< Two-phase pass selector (`All` by default)
    bool      multilineWell{false};        ///< True for multi-line editor / console wells (`TextArea`, `Console`) vs single-line input cells
};

/// Parameters describing an embedded right-side field trigger button (`Select`, `MultiSelect`, `DatePicker`, `ColorPicker`).
struct FieldButtonPaintParams {
    Rect      fieldRect{};
    Icon      icon{};
    keel::f32 paddingX{8.0f};
    keel::f32 iconSize{14.0f};
    keel::f32 cornerRadius{0.0f};
    bool      explicitRadius{false};
    bool      hovered{false};
    bool      pressed{false};
    bool      active{false};
    bool      disabled{false};
    bool      showHoverPill{true};
    Color     fallbackIconColor{Color::Transparent()};
};

/// Parameters describing a checkbox control (frame + check/indeterminate mark) for `IStylePainter::DrawCheckbox`.
struct CheckboxPaintParams {
    Rect       rect{};
    keel::f32  cornerRadius{0.0f};
    Color      fill{Color::Transparent()};
    Color      stroke{Color::Transparent()};
    keel::f32  strokeWidth{1.5f};
    Color      markColor{Color::Transparent()};
    keel::f32  markStrokeWidth{0.0f}; ///< <= 0 derives proportional stroke thickness from `rect.w`
    CheckState state{CheckState::Unchecked};
    bool       pressed{false};
    bool       focused{false};
    bool       disabled{false};
    bool       onSolidHighlight{false}; ///< True when embedded inside a solid-accent selected row (`MultiSelect` / `TreeView`)
};

/// Parameters describing a radio button (outer ring + active center dot) for `IStylePainter::DrawRadio`.
struct RadioPaintParams {
    Vec2      center{};
    keel::f32 radius{0.0f};
    Color     fill{Color::Transparent()};
    Color     stroke{Color::Transparent()};
    keel::f32 strokeWidth{1.5f};
    Color     dotColor{Color::Transparent()};
    bool      checked{false};
    bool      pressed{false};
    bool      focused{false};
    bool      disabled{false};
};

/// Parameters describing a toggle switch (track + thumb knob) for `IStylePainter::DrawSwitch`.
struct SwitchPaintParams {
    Rect      trackRect{};
    keel::f32 knobDiameter{0.0f};
    keel::f32 knobPadding{2.0f};
    Color     trackFill{Color::Transparent()};
    Color     trackStroke{Color::Transparent()};
    keel::f32 strokeWidth{0.0f};
    Color     knobFill{Color::Transparent()};
    bool      checked{false};
    bool      focused{false};
    bool      disabled{false};
    keel::f32 themeRadius{0.0f};
};

/// Parameters describing a slider track groove and active fill span for `IStylePainter::DrawSliderTrack`.
struct SliderTrackPaintParams {
    Rect      trackRect{};
    Rect      fillRect{};
    bool      vertical{false};
    bool      hasFill{false};
    Color     trackBg{Color::Transparent()};
    Color     trackBorder{Color::Transparent()};
    Color     fillColor{Color::Transparent()};
    keel::f32 cornerRadius{0.0f};
    bool      explicitColor{false};
};

/// Unified parameters for `IStylePainter::DrawSliderThumb`.
struct SliderThumbPaintParams {
    Vec2      center{};
    keel::f32 thumbSize{13.5f};
    bool      vertical{false};
    Color     accent{Color::Transparent()}; ///< Semantic active/accent color for this slider (falls back to `palette.accent`)
    bool      hovered{false};
    bool      active{false};
    bool      focused{false};
    bool      disabled{false};
    keel::f32 cornerRadius{0.0f};
};

/// Parameters describing a discrete slider tick mark for `IStylePainter::DrawSliderTick`.
struct SliderTickPaintParams {
    Vec2      center{};
    keel::f32 crossCoord{0.0f};
    bool      vertical{false};
    keel::f32 tickSize{4.0f};
    keel::f32 thumbSize{13.5f};
    Color     color{Color::Transparent()};
    bool      disabled{false};
};

/// Parameters describing a continuous, indeterminate, or segmented progress bar for `IStylePainter::DrawProgressBar`.
struct ProgressBarPaintParams {
    Rect      trackRect{};
    keel::f32 ratio{0.0f};
    bool      vertical{false};
    bool      indeterminate{false};
    keel::f32 animPhase{0.0f};
    Color     trackBg{Color::Transparent()};
    Color     trackBorder{Color::Transparent()};
    Color     fillColor{Color::Transparent()};
    keel::f32 cornerRadius{0.0f};
    bool      disabled{false};
};

/// Parameters describing a single `TabBar` item chrome for `IStylePainter::DrawTabChrome`.
struct TabPaintParams {
    Rect           bounds{};
    TabChromeStyle style{TabChromeStyle::Underline};
    bool           active{false};
    bool           hovered{false};
    bool           focused{false};
    bool           disabled{false};
    bool           showSeparator{false};
    Color          accentColor{Color::Transparent()};
    Color          pillActiveColor{Color::Transparent()};
    keel::f32      radius{0.0f};
};

/// Parameters describing a `MenuBar` top-level trigger item for `IStylePainter::DrawMenuBarTrigger`.
struct MenuBarTriggerPaintParams {
    Rect      rect{};
    keel::f32 radius{0.0f};
    bool      hovered{false};
    bool      open{false};
    bool      disabled{false};
};

/// Resolved foreground ink & content offset returned by `IStylePainter::DrawMenuBarTrigger`.
struct MenuBarTriggerResult {
    Color textColor{};
    Vec2  textShift{};
};

/// Parameters describing an interactive list/menu/table/sidebar row highlight for `IStylePainter::DrawSelectionHighlight`.
struct SelectionPaintParams {
    Rect      rect{};
    keel::f32 radius{0.0f};
    bool      hovered{false};
    bool      selected{false};
    bool      subExpanded{false};
    bool      isDanger{false};
    bool      disabled{false};
    Color     dangerColor{Color::Transparent()};
    Color     hostBg{Color::Transparent()};
};

/// Parameters describing a scrollbar's layout and interactive state for `IStylePainter::DrawScrollbar`.
struct ScrollbarPaintParams {
    Rect      barRect{};
    Rect      trackRect{};
    Rect      thumbRect{};
    Rect      startButtonRect{};
    Rect      endButtonRect{};
    bool      horizontal{false};
    bool      hasButtons{false};
    bool      hovered{false};
    bool      thumbHovered{false};
    bool      dragging{false};
    bool      startHovered{false};
    bool      startPressed{false};
    bool      endHovered{false};
    bool      endPressed{false};
    keel::f32 cornerRadius{0.0f};
    Color     accentColor{Color::Transparent()};
    Color     hostBg{Color::Transparent()}; ///< Optional host surface behind the scrollbar (adapts contrast on cross-polarity editor/console themes)
};

/// Parameters describing an interactive `SplitView` / `DockArea` resize sash for `IStylePainter::DrawSplitSash`.
struct SplitSashPaintParams {
    Rect rect{};
    bool verticalBar{true}; ///< True for a vertical sash bar separating left/right panes (`Orientation::Horizontal`)
    bool showGrip{true};
    bool hovered{false};
    bool dragging{false};
    bool disabled{false};
};

/// Parameters describing a tree branch expander glyph for `IStylePainter::DrawTreeExpander`.
struct TreeExpanderPaintParams {
    Rect  rect{};
    bool  expanded{false};
    bool  hovered{false};
    bool  selected{false};
    bool  disabled{false};
    Color fallbackColor{Color::Transparent()};
};

/// Direction of a dockable panel collapse/expand edge toggle arrow (`BottomPanel` / `Sidebar`).
enum class PanelToggleDirection : keel::u8 {
    Up = 0,
    Down,
    Left,
    Right
};

/// Parameters describing an edge collapse/expand toggle button for `IStylePainter::DrawPanelToggle`.
struct PanelTogglePaintParams {
    Rect                 rect{};
    PanelToggleDirection direction{PanelToggleDirection::Down};
    bool                 hovered{false};
    bool                 pressed{false};
    bool                 highlighted{false};
    keel::f32            scale{1.0f};
};

/// Parameters describing a single Table column header cell for `IStylePainter::DrawTableHeaderCell`.
struct TableHeaderCellPaintParams {
    Rect rect{};
    bool hovered{false};
    bool pressed{false};
    bool sorted{false};
    bool sortable{false};
    bool dividerActive{false};
    bool showRightDivider{true};
    bool isFrozenSeam{false};
};

/// Semantic kind of a CSD window control button rendered by `IStylePainter::DrawWindowControlButton`.
enum class WindowControlKind : keel::u8 {
    Minimize = 0,
    Maximize,
    Close,
    PopOut,
    Redock,
    Custom
};

/// Chrome-driven layout & color metrics for `guikit::HeaderBar` returned by `IStylePainter::GetHeaderBarMetrics`.
struct HeaderBarChromeMetrics {
    Color     titleColor{};
    Color     subtitleColor{};
    keel::f32 defaultHeightDelta{0.0f}; ///< Optional height adjustment in dp (e.g. -6.0f for compact Classic3D title bar)
    keel::f32 controlBtnWidth{38.0f};
    keel::f32 controlBtnHeight{0.0f};   ///< <= 0 means barHeight - 6.0f
    keel::f32 controlGap{6.0f};
    keel::f32 closeExtraGap{0.0f};      ///< Extra separation before Close button (e.g. Classic 98 `[ _ ][ □ ]  [ × ]`)
    keel::f32 leftEdgePadding{8.0f};
    keel::f32 rightEdgePadding{4.0f};
    keel::f32 bottomMargin{0.0f};       ///< Unpainted face shelf below active caption strip when bottom border is drawn (e.g. 2dp in Bevel3D)
    bool      accentCaption{false};     ///< True when header renders a solid/gradient accent title bar (e.g. Bevel3D)

    /// Resolves `{width, height}` of a right/trailing caption button so standalone window controls,
    /// modal `HeaderBarScope::CaptionButton`, and `DockArea` expanded/floating headers share identical geometry.
    [[nodiscard]] Vec2 ResolveControlSize(
        keel::f32 visibleBarHeight,
        bool isWindowControlGroup = false,
        keel::f32 minAutoHeight = 24.0f
    ) const noexcept {
        const keel::f32 h = (controlBtnHeight > 0.0f)
            ? controlBtnHeight
            : keel::min(visibleBarHeight, keel::max(minAutoHeight, visibleBarHeight - 6.0f));
        const keel::f32 w = (isWindowControlGroup || controlBtnHeight > 0.0f || accentCaption)
            ? controlBtnWidth
            : keel::min(controlBtnWidth, h + 4.0f);
        return {w, h};
    }
};

/// Parameters describing a `HeaderBar` background & bottom border for `IStylePainter::DrawHeaderBar`.
struct HeaderBarPaintParams {
    Rect      rect{};
    Color     bg{Color::Transparent()};
    bool      explicitBg{false};
    Color     borderColor{Color::Transparent()};
    keel::f32 borderWidth{1.0f};
    keel::f32 topRadius{0.0f};
    bool      drawBottomBorder{true};
    bool      focused{true};
    keel::f32 topFrameOverlap{0.0f}; ///< Optional OS top border overlap in logical dp (e.g. Win11 CSD top border)
};

/// Parameters describing a CSD window control button for `IStylePainter::DrawWindowControlButton`.
struct WindowControlPaintParams {
    Rect              rect{};
    WindowControlKind kind{WindowControlKind::Minimize};
    bool              maximized{false};
    bool              focused{true};
    bool              macStyle{false};
    bool              hovered{false};
    bool              pressed{false};
    bool              disabled{false};
    Icon              icon{};
};

/// Pluggable look-and-feel style painter interface (analogous to Qt QStyle / Flutter ThemeExtension).
///
/// All 8 element classes delegate visual physics (shadows, fills, borders, 3D bevels, directional 1px lighting,
/// bottom-accent fields, selection bars, dividers, tabs, toggles, sliders, progress bars, badges, scrollbars)
/// to `theme.Painter()`, reading strictly from `theme.palette`, `theme.bevel`, and `theme.chrome`.
/// Custom styles can subclass `DefaultStylePainter` in application code and attach via `theme.SetStylePainter(&painter)`
/// or `ui.Zone({.stylePainter = &painter})`.
class IStylePainter {
public:
    virtual ~IStylePainter() noexcept = default;

    /// Optional state fingerprint mixed into `DamageTracker` for stateful custom painters whose internal configuration mutates at runtime.
    [[nodiscard]] virtual keel::u64 Fingerprint() const noexcept { return 0u; }

    /// Draws the background & elevation shadow of a container/overlay/view surface (before children).
    virtual void DrawSurfaceBg(
        ICanvas& canvas,
        const UiTheme& theme,
        const SurfacePaintParams& p
    ) const = 0;

    /// Draws the outer border / 3D bevel / directional lighting / dock seam of a surface (after children).
    virtual void DrawSurfaceFrame(
        ICanvas& canvas,
        const UiTheme& theme,
        const SurfacePaintParams& p
    ) const = 0;

    /// Draws an optional surface caption (`SurfacePaintParams::title`) notched into or across the top frame edge.
    virtual void DrawSurfaceTitle(
        ICanvas& canvas,
        const UiTheme& theme,
        const SurfacePaintParams& p
    ) const = 0;

    /// Returns extra top content padding in dp reserved when a surface specifies a non-empty `title` (`CardOptions::title`).
    [[nodiscard]] virtual keel::f32 GetSurfaceTitleTopInset(
        const UiTheme& theme,
        SurfaceRole role,
        keel::f32 captionLineHeight
    ) const noexcept = 0;

    /// Returns the structural 4-sided frame thickness in logical dp consumed inward from `rect` to the inner client area
    /// (0 when `role == SurfaceRole::DockEdge && dockSeam != DockSeam::None` because only a 1-sided seam is drawn).
    [[nodiscard]] virtual keel::f32 GetSurfaceFrameInset(
        const UiTheme& theme,
        SurfaceRole role,
        keel::f32 borderWidth = 1.0f,
        bool roundedOverride = false,
        DockSeam dockSeam = DockSeam::None
    ) const noexcept {
        keel::unused(theme);
        keel::unused(roundedOverride);
        if (role == SurfaceRole::None || (role == SurfaceRole::DockEdge && dockSeam != DockSeam::None) || borderWidth <= 0.0f) {
            return 0.0f;
        }
        return borderWidth;
    }

    /// Convenience helper drawing a self-contained surface (`DrawSurfaceBg` followed by `DrawSurfaceFrame`).
    void DrawSurface(
        ICanvas& canvas,
        const UiTheme& theme,
        const SurfacePaintParams& p
    ) const {
        DrawSurfaceBg(canvas, theme, p);
        DrawSurfaceFrame(canvas, theme, p);
    }

    /// Draws elevation shadow, fill background, border/bevel/lighting, and focus indicator for a control frame.
    virtual void DrawFrame(
        ICanvas& canvas,
        const UiTheme& theme,
        FrameKind kind,
        const FramePaintParams& p
    ) const = 0;

    /// Returns chrome-driven geometry & sizing metrics for the active theme.
    [[nodiscard]] virtual ChromeMetrics GetChromeMetrics(
        const UiTheme& theme
    ) const noexcept = 0;

    /// Returns horizontal/vertical content press-shift in dp for buttons/triggers.
    [[nodiscard]] keel::f32 GetButtonContentOffset(
        const UiTheme& theme,
        bool pressed,
        bool active,
        bool disabled
    ) const noexcept {
        return (!disabled && (pressed || active)) ? GetChromeMetrics(theme).buttonPressOffset : 0.0f;
    }

    /// Returns resolved horizontal gap between consecutive `TabBar` items.
    [[nodiscard]] keel::f32 GetTabGap(
        const UiTheme& theme,
        keel::f32 fallbackGap
    ) const noexcept {
        const keel::f32 overrideGap = GetChromeMetrics(theme).tabGapOverride;
        return (overrideGap >= 0.0f) ? overrideGap : fallbackGap;
    }

    /// Returns effective slider track thickness in dp for the active chrome.
    [[nodiscard]] keel::f32 GetSliderTrackHeight(
        const UiTheme& theme,
        keel::f32 defaultHeight
    ) const noexcept {
        if (theme.sliderStyle.trackHeight > 0.0f) {
            return defaultHeight;
        }
        const ChromeMetrics m = GetChromeMetrics(theme);
        return (m.sliderTrackMinHeight > 0.0f)
            ? keel::max(defaultHeight, m.sliderTrackMinHeight)
            : defaultHeight;
    }

    /// Returns effective progress bar thickness in dp for the active chrome.
    [[nodiscard]] keel::f32 GetProgressBarThickness(
        const UiTheme& theme,
        keel::f32 defaultThickness
    ) const noexcept {
        const ChromeMetrics m = GetChromeMetrics(theme);
        if (m.progressBarMinHeight > 0.0f || m.progressBarHeightBonus > 0.0f) {
            return keel::max(defaultThickness + m.progressBarHeightBonus, m.progressBarMinHeight);
        }
        return defaultThickness;
    }

    /// Returns effective badge/tag corner radius in dp honoring `chrome.badgeShape`.
    [[nodiscard]] keel::f32 GetBadgeRadius(
        const UiTheme& theme,
        keel::f32 height,
        keel::f32 defaultRadius,
        bool pill
    ) const noexcept {
        const BadgeShape shape = GetChromeMetrics(theme).badgeShape;
        if (shape == BadgeShape::Sharp) return 0.0f;
        if (pill && shape == BadgeShape::Pill) return height * 0.5f;
        return defaultRadius;
    }

    /// Draws an embedded right-side field trigger button and its glyph, returning the remaining `rightX` for field content.
    [[nodiscard]] virtual keel::f32 DrawFieldButton(
        ICanvas& canvas,
        const UiTheme& theme,
        const FieldButtonPaintParams& p
    ) const = 0;

    /// Draws a floating dropdown list surface (e.g., Select/Autocomplete/MultiSelect popup) according to active chrome.
    virtual void DrawDropdownSurface(
        ICanvas& canvas,
        const UiTheme& theme,
        Rect popupRect,
        keel::f32 cornerRadius
    ) const = 0;

    /// Draws a single discrete slider tick mark (below/beside track for `Pointer3D` scaled to `thumbSize`, centered dot otherwise).
    virtual void DrawSliderTick(
        ICanvas& canvas,
        const UiTheme& theme,
        const SliderTickPaintParams& p
    ) const = 0;

    /// Draws a horizontal or vertical divider / separator line (hairline, etched 3D groove, or bold stroke).
    virtual void DrawDivider(
        ICanvas& canvas,
        const UiTheme& theme,
        Vec2 p0,
        Vec2 p1,
        Color fallbackColor,
        keel::f32 thickness = 1.0f
    ) const = 0;

    /// Draws control label text with theme-appropriate disabled treatment (opacity or 3D embossed).
    virtual void DrawControlText(
        ICanvas& canvas,
        const UiTheme& theme,
        keel::StringRef text,
        Rect rect,
        keel::f32 fontSize,
        Color color,
        bool disabled,
        keel::f32 alignX = 0.5f,
        keel::f32 alignY = 0.5f
    ) const = 0;

    /// Draws a slider / step-slider track groove and optional active fill segment.
    virtual void DrawSliderTrack(
        ICanvas& canvas,
        const UiTheme& theme,
        const SliderTrackPaintParams& p
    ) const = 0;

    /// Draws a slider / step-slider / range-slider thumb knob according to `theme.sliderStyle.thumbShape`.
    virtual void DrawSliderThumb(
        ICanvas& canvas,
        const UiTheme& theme,
        const SliderThumbPaintParams& p
    ) const = 0;

    /// Draws a continuous, indeterminate, or segmented progress bar.
    virtual void DrawProgressBar(
        ICanvas& canvas,
        const UiTheme& theme,
        const ProgressBarPaintParams& p
    ) const = 0;

    /// Draws a toggle switch track and sliding thumb knob.
    virtual void DrawSwitch(
        ICanvas& canvas,
        const UiTheme& theme,
        const SwitchPaintParams& p
    ) const = 0;

    /// Draws a checkbox control (outer frame + checked/indeterminate mark).
    virtual void DrawCheckbox(
        ICanvas& canvas,
        const UiTheme& theme,
        const CheckboxPaintParams& p
    ) const = 0;

    /// Draws a radio button control (outer ring + active center dot).
    virtual void DrawRadio(
        ICanvas& canvas,
        const UiTheme& theme,
        const RadioPaintParams& p
    ) const = 0;

    /// Draws the baseline separator along a `TabBar`.
    virtual void DrawTabBarBaseline(
        ICanvas& canvas,
        const UiTheme& theme,
        Rect barRect
    ) const = 0;

    /// Draws the background chrome of a single `TabBar` item and returns vertical content shift.
    [[nodiscard]] virtual keel::f32 DrawTabChrome(
        ICanvas& canvas,
        const UiTheme& theme,
        const TabPaintParams& p
    ) const = 0;

    /// Draws a `MenuBar` top-level trigger background/border and returns the resolved text color & content shift.
    [[nodiscard]] virtual MenuBarTriggerResult DrawMenuBarTrigger(
        ICanvas& canvas,
        const UiTheme& theme,
        const MenuBarTriggerPaintParams& p
    ) const = 0;

    /// Draws a row highlight for menus, dropdown lists, command palettes, sidebars, tables, and trees.
    /// Returns true when the row uses solid accent highlight requiring `palette.accentText` foreground.
    [[nodiscard]] virtual bool DrawSelectionHighlight(
        ICanvas& canvas,
        const UiTheme& theme,
        const SelectionPaintParams& p
    ) const = 0;

    /// Draws a compact badge / counter pill (respecting `chrome.badgeShape` and `chrome.frame`).
    virtual void DrawBadge(
        ICanvas& canvas,
        const UiTheme& theme,
        Rect rect,
        Color bg,
        Color border,
        keel::f32 borderWidth,
        keel::f32 fallbackRadius
    ) const = 0;

    /// Draws a vertical or horizontal scrollbar (track, thumb, optional grip, and optional stepper buttons).
    virtual void DrawScrollbar(
        ICanvas& canvas,
        const UiTheme& theme,
        const ScrollbarPaintParams& p
    ) const = 0;

    /// Draws the bottom-right corner filler square where vertical and horizontal scrollbars intersect.
    virtual void DrawScrollbarCorner(
        ICanvas& canvas,
        const UiTheme& theme,
        Rect cornerRect
    ) const = 0;

    /// Draws an interactive SplitView / DockArea resize sash and optional grip handle according to active chrome.
    virtual void DrawSplitSash(
        ICanvas& canvas,
        const UiTheme& theme,
        const SplitSashPaintParams& p
    ) const = 0;

    /// Draws a dockable panel collapse/expand edge toggle button (`BottomPanel` / `Sidebar`) according to active chrome.
    virtual void DrawPanelToggle(
        ICanvas& canvas,
        const UiTheme& theme,
        const PanelTogglePaintParams& p
    ) const = 0;

    /// Draws a single Table column header cell (background, 3D bevel or flat divider) according to active chrome.
    virtual void DrawTableHeaderCell(
        ICanvas& canvas,
        const UiTheme& theme,
        const TableHeaderCellPaintParams& p
    ) const = 0;

    /// Draws a tree branch expander glyph (`[+]`/`[-]` box in Classic3D/Terminal, chevron arrows otherwise).
    virtual void DrawTreeExpander(
        ICanvas& canvas,
        const UiTheme& theme,
        const TreeExpanderPaintParams& p
    ) const = 0;

    /// Returns chrome-driven geometry & foreground ink tokens for `guikit::HeaderBar`.
    [[nodiscard]] virtual HeaderBarChromeMetrics GetHeaderBarMetrics(
        const UiTheme& theme,
        bool focused
    ) const noexcept = 0;

    /// Draws the `HeaderBar` surface (classic 3D accent gradient bar, glass, luminous, text-mode, or modern strip) and bottom seam.
    virtual void DrawHeaderBar(
        ICanvas& canvas,
        const UiTheme& theme,
        const HeaderBarPaintParams& p
    ) const = 0;

    /// Draws a CSD window control button (`Minimize`, `Maximize/Restore`, `Close`) in the active chrome style.
    virtual void DrawWindowControlButton(
        ICanvas& canvas,
        const UiTheme& theme,
        const WindowControlPaintParams& p
    ) const = 0;

    /// Draws a bottom-right window/panel corner sizing grip according to active chrome.
    virtual void DrawResizeGrip(
        ICanvas& canvas,
        const UiTheme& theme,
        Rect rect
    ) const {
        keel::unused(canvas, theme, rect);
    }
};

/// Built-in default look-and-feel painter supporting all `ChromeStyle`, `ChromeTokens`, and `FillStyle` modes
/// (`Modern`, `Fluent`, `Classic3D`, `Brutalist`, `Glass`, `Luminous`, `Terminal` across any `ThemePalette`).
/// Subclass this painter to override only specific control primitives while keeping default behavior.
class DefaultStylePainter : public IStylePainter {
public:
    ~DefaultStylePainter() noexcept override = default;

    void DrawSurfaceBg(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p) const override;
    void DrawSurfaceFrame(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p) const override;
    void DrawSurfaceTitle(ICanvas& canvas, const UiTheme& theme, const SurfacePaintParams& p) const override;
    [[nodiscard]] keel::f32 GetSurfaceTitleTopInset(const UiTheme& theme, SurfaceRole role, keel::f32 captionLineHeight) const noexcept override;
    [[nodiscard]] keel::f32 GetSurfaceFrameInset(const UiTheme& theme, SurfaceRole role, keel::f32 borderWidth = 1.0f, bool roundedOverride = false, DockSeam dockSeam = DockSeam::None) const noexcept override;
    void DrawFrame(ICanvas& canvas, const UiTheme& theme, FrameKind kind, const FramePaintParams& p) const override;
    [[nodiscard]] ChromeMetrics GetChromeMetrics(const UiTheme& theme) const noexcept override;
    [[nodiscard]] keel::f32 DrawFieldButton(ICanvas& canvas, const UiTheme& theme, const FieldButtonPaintParams& p) const override;
    void DrawDropdownSurface(ICanvas& canvas, const UiTheme& theme, Rect popupRect, keel::f32 cornerRadius) const override;
    void DrawSliderTick(ICanvas& canvas, const UiTheme& theme, const SliderTickPaintParams& p) const override;
    void DrawDivider(ICanvas& canvas, const UiTheme& theme, Vec2 p0, Vec2 p1, Color fallbackColor, keel::f32 thickness = 1.0f) const override;
    void DrawControlText(ICanvas& canvas, const UiTheme& theme, keel::StringRef text, Rect rect, keel::f32 fontSize, Color color, bool disabled, keel::f32 alignX = 0.5f, keel::f32 alignY = 0.5f) const override;
    void DrawSliderTrack(ICanvas& canvas, const UiTheme& theme, const SliderTrackPaintParams& p) const override;
    void DrawSliderThumb(ICanvas& canvas, const UiTheme& theme, const SliderThumbPaintParams& p) const override;
    void DrawProgressBar(ICanvas& canvas, const UiTheme& theme, const ProgressBarPaintParams& p) const override;
    void DrawSwitch(ICanvas& canvas, const UiTheme& theme, const SwitchPaintParams& p) const override;
    void DrawCheckbox(ICanvas& canvas, const UiTheme& theme, const CheckboxPaintParams& p) const override;
    void DrawRadio(ICanvas& canvas, const UiTheme& theme, const RadioPaintParams& p) const override;
    void DrawTabBarBaseline(ICanvas& canvas, const UiTheme& theme, Rect barRect) const override;
    [[nodiscard]] keel::f32 DrawTabChrome(ICanvas& canvas, const UiTheme& theme, const TabPaintParams& p) const override;
    [[nodiscard]] MenuBarTriggerResult DrawMenuBarTrigger(ICanvas& canvas, const UiTheme& theme, const MenuBarTriggerPaintParams& p) const override;
    [[nodiscard]] bool DrawSelectionHighlight(ICanvas& canvas, const UiTheme& theme, const SelectionPaintParams& p) const override;
    void DrawBadge(ICanvas& canvas, const UiTheme& theme, Rect rect, Color bg, Color border, keel::f32 borderWidth, keel::f32 fallbackRadius) const override;
    void DrawScrollbar(ICanvas& canvas, const UiTheme& theme, const ScrollbarPaintParams& p) const override;
    void DrawScrollbarCorner(ICanvas& canvas, const UiTheme& theme, Rect cornerRect) const override;
    void DrawSplitSash(ICanvas& canvas, const UiTheme& theme, const SplitSashPaintParams& p) const override;
    void DrawPanelToggle(ICanvas& canvas, const UiTheme& theme, const PanelTogglePaintParams& p) const override;
    void DrawTableHeaderCell(ICanvas& canvas, const UiTheme& theme, const TableHeaderCellPaintParams& p) const override;
    void DrawTreeExpander(ICanvas& canvas, const UiTheme& theme, const TreeExpanderPaintParams& p) const override;
    [[nodiscard]] HeaderBarChromeMetrics GetHeaderBarMetrics(const UiTheme& theme, bool focused) const noexcept override;
    void DrawHeaderBar(ICanvas& canvas, const UiTheme& theme, const HeaderBarPaintParams& p) const override;
    void DrawWindowControlButton(ICanvas& canvas, const UiTheme& theme, const WindowControlPaintParams& p) const override;
    void DrawResizeGrip(ICanvas& canvas, const UiTheme& theme, Rect rect) const override;

    // Reusable low-level 3D bevel helpers exposed to subclasses
    static void DrawBevelFrame(ICanvas& canvas, Rect r, const BevelPalette& c, bool sunken = false, bool thin = false);
    static void DrawBevelWindowFrame(ICanvas& canvas, Rect r, Color faceColor, const BevelPalette& c);
    static void DrawBevelResizeGrip(ICanvas& canvas, Rect r, const BevelPalette& c);
    static void DrawBevelEtchedFrame(ICanvas& canvas, Rect r, const BevelPalette& c);
    static void DrawBevelDividerH(ICanvas& canvas, keel::f32 x0, keel::f32 x1, keel::f32 y, const BevelPalette& c);
    static void DrawBevelDividerV(ICanvas& canvas, keel::f32 x, keel::f32 y0, keel::f32 y1, const BevelPalette& c);
    static void DrawBevelSliderThumb(ICanvas& canvas, Vec2 center, keel::f32 thumbSize, bool vertical, Color fill, const BevelPalette& c, Color focusRing, bool focused);
};

/// Returns the process-wide default `DefaultStylePainter` singleton.
[[nodiscard]] const IStylePainter& GetDefaultStylePainter() noexcept;

} // namespace guikit
