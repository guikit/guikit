#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/response.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/style/theme.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {

class Context;
class ICanvas;

/// Clean configuration options for rotary Knob / Dial widget.
struct KnobOptions {
    UiText valueFormat{};                            ///< Format string for value (e.g. "{:.1f} dB", "{:.0f} %"; empty = default numeric format)
    keel::Optional<keel::f64> step{keel::kNullOpt};     ///< Step quantization (defaults to 1.0 for integers, continuous for float/double)
    keel::Optional<keel::f64> defaultValue{keel::kNullOpt}; ///< Optional reset value on double-click
    keel::u32 tickCount{11};                         ///< Number of radial tick marks when showTicks is true (0 = auto from step or 11)
    bool showValue{true};                            ///< Whether to display current formatted value text
    bool showTicks{true};                            ///< Render radial scale tick marks around the dial
    bool showArc{true};                              ///< Render outer track & active value arc around the rotor
    bool bipolar{false};                             ///< Sweep active arc from center/zero instead of minimum
    Placement valuePlacement{Placement::Bottom};     ///< Value position relative to dial: Bottom, Top, Thumb (inside center), Leading, Trailing
    keel::Optional<keel::f32> diameter{keel::kNullOpt};  ///< Optional explicit dial diameter in logical dp (nullopt = auto from UiSize)
    UiText tooltip{};                                ///< Optional floating tooltip text on hover
    bool disabled{false};                            ///< Interaction suppression
    UiSize size{UiSize::Md};                         ///< Control size token (`Xs`..`Xl`, `Dp(...)`, `Factor(...)`)
    UiVariant variant{UiVariant::Default};           ///< Semantic accent variant (`Default` = theme accent, `Primary`, `Success`, `Warning`, `Danger`, `Info`)
    StateColor color{};                              ///< Per-state semantic accent color override
};

/// Autonomous rotary Knob widget logic (execution, measuring, and rendering).
namespace detail {

class Knob {
public:
    static Response Run(
        Context& ctx,
        keel::f64* doubleVal,
        keel::f32* floatVal,
        keel::i64* intVal,
        keel::f64 minVal,
        keel::f64 maxVal,
        const KnobOptions& opts = {},
        keel::SourceLocation loc = keel::SourceLocation::current()
    );

    static Vec2 Measure(
        const KnobOptions& opts,
        keel::StringRef valueText,
        UiSize size,
        ICanvas* canvas,
        const UiTheme& theme,
        keel::f32 availableWidth = 0.0f
    );
    static Vec2 Measure(
        const KnobOptions& opts,
        keel::StringRef valueText,
        UiSize size,
        ICanvas* canvas = nullptr,
        keel::f32 availableWidth = 0.0f
    );

    static void Render(
        ICanvas& canvas,
        Rect bounds,
        keel::f32 normalizedValue,
        keel::f32 normalizedOrigin,
        keel::StringRef valueText,
        const KnobOptions& opts,
        UiSize size,
        bool hovered,
        bool active,
        bool disabled,
        const UiTheme& theme,
        bool focused = false
    );
};

} // namespace detail

template <typename T>
concept KnobNumeric =
    !keel::IsConst<keel::RemoveReference<T>> &&
    !keel::IsSame<keel::Decay<T>, bool> &&
    (keel::IsIntegral<keel::Decay<T>> || keel::IsFloatingPoint<keel::Decay<T>>);

template <KnobNumeric T>
Response Knob(
    Context& ui,
    T& value,
    keel::TypeIdentity<T> min,
    keel::TypeIdentity<T> max,
    KnobOptions opts = {},
    keel::SourceLocation loc = keel::SourceLocation::current()
) {
    WidgetExecGuard guard(ui);
    if constexpr (keel::IsSame<keel::Decay<T>, keel::f64>) {
        return detail::Knob::Run(ui, &value, nullptr, nullptr, min, max, opts, loc);
    } else if constexpr (keel::IsSame<keel::Decay<T>, keel::f32>) {
        return detail::Knob::Run(ui, nullptr, &value, nullptr, keel::as<keel::f64>(min), keel::as<keel::f64>(max), opts, loc);
    } else if constexpr (keel::IsSame<keel::Decay<T>, keel::i64>) {
        return detail::Knob::Run(ui, nullptr, nullptr, &value, keel::as<keel::f64>(min), keel::as<keel::f64>(max), opts, loc);
    } else {
        keel::i64 valInt = keel::as<keel::i64>(value);
        Response res = detail::Knob::Run(ui, nullptr, nullptr, &valInt, keel::as<keel::f64>(min), keel::as<keel::f64>(max), opts, loc);
        if (res.changed) {
            value = keel::as<T>(valInt);
        }
        return res;
    }
}

} // namespace guikit
