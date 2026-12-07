#pragma once

#include "guikit/context.hpp"
#include "guikit/core/container_scope.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/ui_text.hpp"
#include "keel/core.h"

namespace guikit {

class Context;
class ICanvas;

/// Configuration options for a semantic `Element` form-field wrapper (`Label + [Control Slot] + Description`).
struct ElementOptions {
    UiText label{};                                           ///< Primary form-field label text
    UiText description{};                                     ///< Optional secondary description / helper text
    Icon icon{};                                              ///< Optional leading vector icon before label
    UiText badge{};                                           ///< Optional trailing pill badge after label (supports independent StateColor)
    keel::Optional<ElementLayout> layout{keel::kNullOpt};     ///< Text placement relative to control slot: Stacked, Top, Bottom, Leading, Trailing (nullopt = control default)
    Alignment align{Alignment::Start};                                ///< Horizontal alignment (Start, Center, End)
    AxisSize width{};                                         ///< Outer width sizing policy: `Auto` (from child control & layout), `Fit`, `Stretch`, or `Fixed(dp)`
    UiSize size{UiSize::Md};                                  ///< Own form-field typography/icon size
    UiText tooltip{};                                         ///< Optional hover tooltip text
    bool disabled{false};                                     ///< Whether the element and its child control(s) are rendered in a disabled state
    SlotHeight slotHeight{};                                  ///< Control-slot height floor (`Auto` = inherit from Zone, `Fit`, `Field`, or `Dp`)
};

/// RAII scope returned by `guikit::Element(...)`.
/// Wraps a control or layout container (`if (auto el = guikit::Element(ui, {...})) { guikit::Slider(ui, ...); }`).
/// For a standalone control-less label/badge/description leaf, use `guikit::FieldLabel(ui, {...})`.
class [[nodiscard]] ElementScope : public ContainerScope {
public:
    Response response{};

    ElementScope() noexcept : ContainerScope(nullptr, nullptr) {}
    ElementScope(Context* ctx, detail::Node* node, Response res) noexcept
        : ContainerScope(ctx, node), response(res) {}

    ElementScope(ElementScope&&) noexcept = default;
    ElementScope& operator=(ElementScope&&) noexcept = default;

    [[nodiscard]] explicit operator bool() const noexcept { return m_node != nullptr; }
    [[nodiscard]] const Response& GetResponse() const noexcept { return response; }
    [[nodiscard]] const Response* operator->() const noexcept { return &response; }
};

/// Resolved bounding rectangles for an `Element` (`Label + [Control Slot] + Description`).
struct ElementGeometry {
    Rect bounds{};
    Rect controlRect{};
    Rect labelRect{};
    Rect descRect{};
    keel::f32 measuredLabelW{0.0f};
    keel::f32 measuredDescW{0.0f};
    keel::f32 labelFontSize{14.0f};
    keel::f32 descFontSize{11.0f};
    bool hasLabel{false};
    bool hasDesc{false};
    bool hasExternal{false};
};

namespace detail {
/// Internal per-frame arena payload for `NodeType::Element`.
struct ElementPayload {
    ElementOptions opts{};
    ControlSpec firstChildSpec{};
    Response interactionRes{};
    mutable ICanvas* lastCanvas{nullptr};
    mutable const ICanvas* cachedMeasureCanvas{nullptr};
    mutable keel::f32 cachedMeasureAvailW{-2.0f};
    mutable Vec2 cachedMeasuredSize{0.0f, 0.0f};
    mutable Vec2 cachedRawBar{-1.0f, -1.0f};
    mutable ElementGeometry cachedGeom{};
    mutable bool hasMeasureCache{false};
    mutable bool hasRawBarCache{false};
    mutable bool hasCachedGeom{false};
    keel::u32 controlChildCount{0};
    bool anyChildStretchesW{false};
    bool anyChildStretchesH{false};
};
} // namespace detail

/// Low-level layout and typography specification for `Element`.
struct ElementSpec {
    UiText label{};                                       ///< Primary form-field label
    UiText description{};                                 ///< Optional secondary description / helper text
    Icon icon{};                                          ///< Optional leading vector icon before label
    UiText badge{};                                       ///< Optional trailing pill badge after label (supports independent StateColor)
    ElementLayout layout{ElementLayout::Stacked};         ///< Placement of text relative to control slot
    Alignment align{Alignment::Start};                            ///< Horizontal alignment (Start, Center, End)
    AxisSize width{SizeMode::Stretch};                    ///< Resolved outer horizontal sizing policy (`Stretch`, `Fit`, or `Fixed(dp)`)
    ControlSpec control{};                                ///< Combined specification for the inner control slot
    UiSize widgetSize{UiSize::Md};                        ///< Active UiSize token
    keel::f32 labelGap{6.0f};                                 ///< Vertical gap between label bar and control/description
    keel::f32 descGap{6.0f};                                  ///< Vertical gap between control/label and description
    keel::f32 inlineGap{10.0f};                               ///< Horizontal gap in Inline layout
    bool hasControl{true};                                ///< False for control-less Element; true when 1+ child controls are present
    bool disabled{false};                                 ///< Whether the element is disabled (dims text, icon, and badge)
    bool hovered{false};                                  ///< Whether the element is currently hovered
    bool active{false};                                   ///< Whether the element/control is currently active (pressed or focused)
    SlotHeight slotHeight{SlotHeight::Fit()};             ///< Resolved control-slot height floor (`Fit`, `Field`, or `Dp`)
    UiSize slotSize{UiSize::None};                        ///< Hosted control size token for `SlotHeight::Field()` (`None` = use `widgetSize`)
};

/// Semantic Form-Field `Element` (`Label + [Control Slot] + Description`).
namespace detail {

class Element {
public:
    /// Converts `ElementOptions` into a control-less `ElementSpec` for standalone measurement and rendering.
    [[nodiscard]] static ElementSpec MakeSpec(
        const ElementOptions& opts,
        UiSize activeSize,
        bool isDisabled,
        const UiTheme& theme,
        bool isHovered = false,
        bool isActive = false
    ) noexcept;

    /// Synchronizes an `Element` container node's `widthMode`, `heightMode`, `minWidth`, `minHeight`,
    /// interaction states, and `visualHash` with its attached child controls.
    static void SyncWithChildren(Context& ctx, Node* elNode) noexcept;

    /// Opens an `Element` scope that can wrap one or more child controls or act as a standalone label/badge element.
    static ElementScope Open(
        Context& ctx,
        const ElementOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    /// Immediate mode entry point for a standalone control-less `FieldLabel` (`Label + Badge + Description`).
    static Response Run(
        Context& ctx,
        const ElementOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    ) {
        ElementScope scope = Open(ctx, opts, loc);
        return scope.response;
    }

    /// Arrangement delegate for `NodeType::Element` nodes.
    static void Arrange(
        Node* node,
        const Rect& availableRect,
        const UiTheme& theme
    ) noexcept;

    /// Measures intrinsic dimensions of the element given `intrinsicControlSize` (ignored when `spec.hasControl == false`).
    static Vec2 Measure(
        Vec2 intrinsicControlSize,
        const ElementSpec& spec,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    ) noexcept;

    /// Measures intrinsic dimensions of a control-less `ElementSpec`.
    static Vec2 Measure(
        const ElementSpec& spec,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    ) noexcept {
        return Measure({0.0f, 0.0f}, spec, canvas, theme, availableWidth);
    }

    /// Measures intrinsic dimensions from `ElementOptions`.
    static Vec2 Measure(
        const ElementOptions& opts,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    ) noexcept {
        return Measure({0.0f, 0.0f}, MakeSpec(opts, size, opts.disabled, theme), canvas, theme, availableWidth);
    }

    /// Resolves bounding boxes for the control slot (or primary label bar), external label, and description within `bounds`.
    static ElementGeometry Resolve(
        Rect bounds,
        Vec2 intrinsicControlSize,
        const ElementSpec& spec,
        ICanvas* canvas,
        const UiTheme& theme
    ) noexcept;

    /// Resolves bounding boxes for a control-less element within `bounds`.
    static ElementGeometry Resolve(
        Rect bounds,
        const ElementSpec& spec,
        ICanvas* canvas,
        const UiTheme& theme
    ) noexcept {
        return Resolve(bounds, {0.0f, 0.0f}, spec, canvas, theme);
    }

    /// Renders the element's label, icon, badge, and description according to resolved geometry.
    static void RenderText(
        ICanvas& canvas,
        const ElementGeometry& geom,
        const ElementSpec& spec,
        const UiTheme& theme
    ) noexcept;

    /// Resolves geometry and renders a complete control-less `ElementSpec`.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        const ElementSpec& spec,
        const UiTheme& theme
    ) noexcept {
        if (bounds.w <= 0.0f || bounds.h <= 0.0f) return;
        const ElementGeometry geom = Resolve(bounds, {0.0f, 0.0f}, spec, &canvas, theme);
        RenderText(canvas, geom, spec, theme);
    }

    /// Resolves geometry and renders a complete control-less `ElementOptions`.
    static void Render(
        ICanvas& canvas,
        Rect bounds,
        const ElementOptions& opts,
        UiSize size,
        const UiTheme& theme,
        bool disabled = false,
        bool hovered = false,
        bool active = false
    ) noexcept {
        Render(canvas, bounds, MakeSpec(opts, size, disabled || opts.disabled, theme, hovered, active), theme);
    }

protected:
    [[nodiscard]] static keel::f32 ResolveLabelFontSize(const ElementSpec& spec, const UiTheme& theme) noexcept;
    [[nodiscard]] static keel::f32 ResolveDescFontSize(const ElementSpec& spec, const UiTheme& theme) noexcept;
    [[nodiscard]] static Vec2 MeasureLabelBar(
        const ElementSpec& spec,
        keel::f32 labelFontSize,
        ICanvas* canvas,
        const UiTheme& theme
    ) noexcept;
};

} // namespace detail

[[nodiscard]] inline ElementScope Element(
    Context& ui,
    ElementOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    return detail::Element::Open(ui, opts, loc);
}

/// Renders a standalone control-less form label/badge/description leaf (`Label + Badge + Description`) without opening a child scope.
inline Response FieldLabel(
    Context& ui,
    ElementOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    return detail::Element::Run(ui, opts, loc);
}

} // namespace guikit
