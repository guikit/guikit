#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/sinks.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/style/theme.hpp"
#include "guikit/style/tokens.hpp"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit {

class Context;
struct Response;
namespace detail { struct Node; }

/// Layout and sizing specification for an interactive or visual `Control`
/// (either standalone or hosted inside an `Element` control slot).
struct ControlSpec {
    AxisSize width{};                                        ///< Requested horizontal sizing policy (`Auto`, `Fit`, `Stretch`, or `Fixed(dp)`)
    AxisSize height{};                                       ///< Requested vertical sizing policy (`Auto`, `Fit`, `Stretch`, or `Fixed(dp)`)
    SizeMode defaultWidthMode{SizeMode::Fit};                ///< Widget's natural horizontal fallback when `width` is `Auto`
    SizeMode defaultHeightMode{SizeMode::Fit};               ///< Widget's natural vertical fallback when `height` is `Auto`
    keel::Optional<keel::f32> minWidth{keel::kNullOpt};          ///< Optional minimum control width in logical dp
    keel::Optional<keel::f32> maxWidth{keel::kNullOpt};          ///< Optional maximum control width in logical dp
    keel::Optional<keel::f32> minHeight{keel::kNullOpt};         ///< Optional minimum control height in logical dp
    keel::Optional<keel::f32> maxHeight{keel::kNullOpt};         ///< Optional maximum control height in logical dp
    ElementLayout defaultLayout{ElementLayout::Stacked};     ///< Default parent Element layout when wrapped (Trailing for Switch/Checkbox/Radio, Leading for Knob, Stacked for others)
    keel::f32 labelGap{0.0f};                                    ///< Preferred vertical gap between parent Element label and control
    keel::f32 descGap{0.0f};                                     ///< Preferred vertical gap between control and parent Element description
    keel::f32 inlineGap{0.0f};                                   ///< Preferred horizontal gap in Inline layout
};

/// Foundational Control sizing and interaction binding helpers.
class Control {
public:
    /// Builds a `ControlSpec` from any widget `*Options` struct carrying flat
    /// `width`, `height`, `minWidth`, `maxWidth`, `minHeight`, and `maxHeight` fields.
    template <typename Opts>
    [[nodiscard]] static constexpr ControlSpec FromOptions(
        const Opts& opts,
        SizeMode defaultWidthMode = SizeMode::Fit,
        SizeMode defaultHeightMode = SizeMode::Fit,
        ElementLayout defaultLayout = ElementLayout::Stacked,
        keel::f32 labelGap = 0.0f,
        keel::f32 descGap = 0.0f,
        keel::f32 inlineGap = 0.0f
    ) noexcept {
        return ControlSpec{
            .width = opts.width,
            .height = opts.height,
            .defaultWidthMode = defaultWidthMode,
            .defaultHeightMode = defaultHeightMode,
            .minWidth = opts.minWidth,
            .maxWidth = opts.maxWidth,
            .minHeight = opts.minHeight,
            .maxHeight = opts.maxHeight,
            .defaultLayout = defaultLayout,
            .labelGap = labelGap,
            .descGap = descGap,
            .inlineGap = inlineGap
        };
    }

    /// Resolves effective horizontal `SizeMode` for a control in `ctx`
    /// (`Fixed(dp)` -> `Fixed`; explicit `Fit`/`Stretch` -> respected as-is;
    ///  `Auto` inside horizontal `Toolbar` -> `Fit`, otherwise `defaultMode`).
    [[nodiscard]] static SizeMode ResolveWidthMode(
        const Context& ctx,
        AxisSize width,
        SizeMode defaultMode = SizeMode::Stretch
    ) noexcept;

    /// Resolves effective vertical `SizeMode` (`Auto` -> `defaultMode`).
    [[nodiscard]] static constexpr SizeMode ResolveHeightMode(
        AxisSize height,
        SizeMode defaultMode = SizeMode::Fit
    ) noexcept {
        return height.ResolveMode(defaultMode);
    }

    /// Resolves effective proportional `flexGrow` weight along the parent container's main axis
    /// from `AxisSize::Stretch(weight)` (falling back to `fallbackFlexGrow` when no custom weight is set).
    [[nodiscard]] static keel::f32 ResolveFlexGrow(
        const detail::Node* parent,
        AxisSize width,
        AxisSize height,
        keel::f32 fallbackFlexGrow = 1.0f
    ) noexcept;

    [[nodiscard]] static keel::f32 ResolveFlexGrow(
        const Context& ctx,
        AxisSize width,
        AxisSize height,
        keel::f32 fallbackFlexGrow = 1.0f
    ) noexcept;

    /// Measures the control's dimensions given its natural `intrinsicSize`, applying
    /// `minWidth`, `minHeight`, and explicit `width` / `height` overrides in logical `dp`.
    [[nodiscard]] static Vec2 Measure(
        Vec2 intrinsicSize,
        const ControlSpec& spec,
        const UiTheme& theme
    ) noexcept;

    /// Forwards hover, press, and click interactions from an enclosing `NodeType::Element` container
    /// (e.g. clicking the label or description text) to toggle controls such as `Switch`, `Checkbox`, `Radio`, and `Knob`.
    static void ForwardParentElementInteraction(
        Context& ctx,
        bool disabled,
        Response& ioRes
    ) noexcept;

    /// Configures `node` sizing (`widthMode`, `heightMode`, `fixedWidth`, `fixedHeight`, `minWidth`, `minHeight`),
    /// binds to an enclosing `NodeType::Element` or `NodeType::TreeItem` when present, and adapts to parent container.
    static void SetupNode(
        Context& ctx,
        detail::Node* node,
        const ControlSpec& spec
    ) noexcept;

    /// Resolves foreground contrast ink when `node` sits transparently inside an accent-backed
    /// chrome surface (`HeaderBar` with active `accentCaption` and no custom background, or
    /// an active `TreeItem` with `solidSelectionHighlight`).
    /// Stops walking upward at the first ancestor that paints its own opaque surface.
    [[nodiscard]] static bool ResolveAmbientContrastInk(
        const detail::Node* node,
        const UiTheme& theme,
        Color& outPrimaryInk,
        Color& outSecondaryInk
    ) noexcept;
};

/// Zero-header concept for non-const duck-typed string_view-like targets (e.g. external `std::string_view`).
template <typename SV>
concept MutableForeignStringView =
    !keel::IsConst<keel::RemoveReference<SV>> &&
    !keel::IsSame<keel::RemoveCvRef<SV>, keel::StringRef> &&
    !keel::WritableString<SV> &&
    keel::IsTriviallyCopyable<keel::RemoveCvRef<SV>> &&
    requires(SV& sv, const char* d, keel::usize n) {
        typename keel::RemoveCvRef<SV>::traits_type;
        { sv.data() } -> keel::detail::ConvertibleTo<const char*>;
        { sv.size() } -> keel::detail::ConvertibleTo<keel::usize>;
        sv = keel::RemoveCvRef<SV>(d, n);
    };

template <typename T>
concept SpinBoxNumeric =
    !keel::IsConst<keel::RemoveReference<T>> &&
    !keel::IsSame<keel::Decay<T>, bool> &&
    (keel::IsIntegral<keel::Decay<T>> || keel::IsFloatingPoint<keel::Decay<T>>);

template <typename T>
concept SelectTarget =
    !keel::IsConst<keel::RemoveReference<T>> &&
    (IndexLike<T> ||
     keel::WritableString<T> ||
     keel::IsSame<keel::RemoveCvRef<T>, keel::StringRef> ||
     MutableForeignStringView<T>);

template <typename T>
concept SliderNumeric =
    !keel::IsConst<keel::RemoveReference<T>> &&
    !keel::IsSame<keel::Decay<T>, bool> &&
    (keel::IsIntegral<keel::Decay<T>> || keel::IsFloatingPoint<keel::Decay<T>>);

} // namespace guikit
