#pragma once

#include "guikit/core/sizing.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/style/state_color.hpp"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {

/// 6x3 Typographic Role Matrix (Material 3 scale extended for desktop/engineering).
enum class TextRole : keel::u8 {
    // Display (hero metrics, large gauges, KPI counters)
    DisplayLarge,   ///< 40px / LH 48px
    DisplayMedium,  ///< 32px / LH 40px
    DisplaySmall,   ///< 28px / LH 36px

    // Headline (primary window and screen titles)
    HeadlineLarge,  ///< 24px / LH 32px
    HeadlineMedium, ///< 22px / LH 28px
    HeadlineSmall,  ///< 20px / LH 26px

    // Title (section headers, card titles, modal titles)
    TitleLarge,     ///< 18px / LH 24px
    TitleMedium,    ///< 16px / LH 22px
    TitleSmall,     ///< 15px / LH 20px

    // Body (standard content, forms, table values)
    BodyLarge,      ///< 16px / LH 24px
    BodyMedium,     ///< 14px / LH 20px (Default)
    BodySmall,      ///< 13px / LH 18px (Dense)

    // Label (control captions, badges, toolbars, hints)
    LabelLarge,     ///< 14px / LH 18px
    LabelMedium,    ///< 12px / LH 16px
    LabelSmall,     ///< 11px / LH 14px

    // Code (monospace telemetry, registers, hex dumps, log traces)
    CodeLarge,      ///< 15px / LH 20px
    CodeMedium,     ///< 13px / LH 18px
    CodeSmall       ///< 11px / LH 15px
};

/// Unified font size specification for UiText.
/// Supports:
/// - Auto (`{}`): inherits the widget slot's default typographic size from `UiTheme`
/// - Explicit pixels (`TextSize::Px(14.0f)` or `14.0f` in `UiText`)
/// - Scale presets (`TextSize::Xs()`, `Sm()`, `Md()`, `Lg()`, `Xl()`, or `UiSize` in `UiText`)
/// - Typographic role (`TextRole::HeadlineSmall`, `TextRole::CodeSmall`, etc.)
struct TextSize {
    keel::f32 px{0.0f};                               ///< Explicit pixel size (> 0.0f overrides theme scale)
    UiSize preset{UiSize::None};                  ///< Relative scale preset (Xs, Sm, Md, Lg, Xl) resolved via UiTheme
    keel::Optional<TextRole> role{keel::kNullOpt}; ///< Optional typographic role (Display, Headline, Title, Body, Label, Code)

    constexpr TextSize() noexcept = default;
    constexpr TextSize(keel::f32 inPx) noexcept : px(inPx) {}
    constexpr TextSize(UiSize s) noexcept : preset(s) {}
    constexpr TextSize(TextRole r) noexcept : role(r) {}
    constexpr TextSize(TextRole r, UiSize s) noexcept : preset(s), role(r) {}

    [[nodiscard]] static constexpr TextSize Auto() noexcept { return {}; }
    [[nodiscard]] static constexpr TextSize Px(keel::f32 inPx) noexcept { return TextSize(inPx); }
    [[nodiscard]] static constexpr TextSize Xs() noexcept { return TextSize(UiSize::Xs); }
    [[nodiscard]] static constexpr TextSize Sm() noexcept { return TextSize(UiSize::Sm); }
    [[nodiscard]] static constexpr TextSize Md() noexcept { return TextSize(UiSize::Md); }
    [[nodiscard]] static constexpr TextSize Lg() noexcept { return TextSize(UiSize::Lg); }
    [[nodiscard]] static constexpr TextSize Xl() noexcept { return TextSize(UiSize::Xl); }

    [[nodiscard]] constexpr bool IsAuto() const noexcept {
        return px <= 0.0f && preset == UiSize::None && !role.has_value();
    }
    [[nodiscard]] constexpr bool HasValue() const noexcept {
        return !IsAuto();
    }

    [[nodiscard]] constexpr bool operator==(const TextSize& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const TextSize& s) noexcept {
        h.add(s.px, s.preset, s.role);
    }
};

/// Text wrapping, line count constraints, and vertical space reservation policy for UiText.
/// Pure C++20 aggregate supporting designated initializers (`{.minLines = 1, .maxLines = 2}`)
/// as well as semantic factory presets (`TextWrap::SingleLine()`, `TextWrap::Word()`, `TextWrap::Reserve(n)`, etc.).
struct TextWrap {
    keel::u8 minLines{0}; ///< Minimum reserved vertical lines (0 = collapse when empty, >=1 = always reserve height)
    keel::u8 maxLines{1}; ///< Maximum visible lines (1 = single-line with "...", 0 = unlimited word-wrap, >1 = word-wrap capped at maxLines)
    bool rich{false};    ///< Opt-in inline rich-text formatting (**bold**, *italic*, ~~strike~~, `code`, [link](url))

    /// Returns true if multi-line word wrapping is active (`maxLines == 0` unlimited or `maxLines > 1`).
    [[nodiscard]] constexpr bool IsWordWrap() const noexcept {
        return maxLines != 1;
    }

    /// Single-line mode with "..." truncation on overflow. Optionally reserves `reserveLines` when empty.
    [[nodiscard]] static constexpr TextWrap SingleLine(keel::u8 reserveLines = 0) noexcept {
        return {.minLines = reserveLines, .maxLines = 1};
    }

    /// Multi-line word-wrapping mode (`maxLines = 0` means unlimited lines).
    [[nodiscard]] static constexpr TextWrap Word(keel::u8 minReserved = 0, keel::u8 maxVisible = 0) noexcept {
        return {.minLines = minReserved, .maxLines = maxVisible};
    }

    /// Multi-line word-wrapped inline rich-text mode (`**bold**`, `*italic*`, `` `code` ``, `~~strike~~`).
    [[nodiscard]] static constexpr TextWrap Rich(keel::u8 minReserved = 0, keel::u8 maxVisible = 0) noexcept {
        return {.minLines = minReserved, .maxLines = maxVisible, .rich = true};
    }

    /// Single-line inline rich-text mode.
    [[nodiscard]] static constexpr TextWrap RichSingleLine(keel::u8 reserveLines = 0) noexcept {
        return {.minLines = reserveLines, .maxLines = 1, .rich = true};
    }

    /// Reserves vertical height for at least `n` lines even when the text is empty (prevents vertical layout shift).
    /// When `n == 1`, defaults to single-line mode with "..." truncation. When `n > 1`, enables word wrapping.
    [[nodiscard]] static constexpr TextWrap Reserve(keel::u8 n = 1) noexcept {
        return {.minLines = n, .maxLines = (n == 1) ? keel::u8(1) : keel::u8(0)};
    }

    /// Limits multi-line word wrapping to at most `n` lines (truncating the last visible line with "..."),
    /// while collapsing to 0 height when the text is empty.
    [[nodiscard]] static constexpr TextWrap Max(keel::u8 n) noexcept {
        return {.minLines = 0, .maxLines = n};
    }

    /// Reserves and caps height at exactly `n` lines (`minLines = n`, `maxLines = n`).
    [[nodiscard]] static constexpr TextWrap Fixed(keel::u8 n = 1) noexcept {
        return {.minLines = n, .maxLines = n};
    }

    [[nodiscard]] constexpr bool operator==(const TextWrap& other) const noexcept = default;

    template <typename H>
    friend constexpr void keel_hash(H& h, const TextWrap& w) noexcept {
        h.add(w.minLines, w.maxLines, w.rich);
    }
};

struct KEEL_LIFETIME_POINTER UiText;

namespace detail {
template <typename S>
concept UiStringLike =
    keel::IsConvertible<const S&, keel::StringRef> &&
    !keel::IsSame<keel::Decay<S>, UiText> &&
    !keel::IsSame<keel::Decay<S>, TextVariants>;

template <typename S>
concept UiStringViewLike =
    keel::IsSame<keel::Decay<S>, keel::StringRef> ||
    keel::IsConvertible<const S&, const char*> ||
    (keel::IsTriviallyCopyable<keel::Decay<S>> &&
     requires(const char* d, keel::usize n) {
         typename keel::Decay<S>::traits_type;
         keel::Decay<S>(d, n);
     });

template <typename S>
    requires UiStringLike<S>
[[nodiscard]] constexpr keel::StringRef ToUiStringView(const S& s) noexcept {
    if constexpr (keel::IsConvertible<const S&, const char*>) {
        const char* p = s;
        return p ? keel::StringRef(p) : keel::StringRef{};
    } else {
        return keel::StringRef(s);
    }
}

void AcceptTextVariants(TextVariants) noexcept;

template <typename T>
concept UiTextModifier =
    keel::IsSame<keel::Decay<T>, TextSize> ||
    keel::IsSame<keel::Decay<T>, keel::f32> ||
    keel::IsSame<keel::Decay<T>, UiSize> ||
    keel::IsSame<keel::Decay<T>, TextRole> ||
    keel::IsSame<keel::Decay<T>, StateColor> ||
    keel::IsSame<keel::Decay<T>, Color> ||
    keel::IsSame<keel::Decay<T>, UiVariant> ||
    requires(const T& v) { AcceptTextVariants(v); } ||
    keel::IsSame<keel::Decay<T>, TextWrap>;
} // namespace detail

/// Styled text wrapper combining text content with font size (`TextSize`), per-state color (`StateColor`),
/// wrapping/line reservation policy (`TextWrap`), and candidate width/height variants (`TextVariants`).
/// Implicitly constructible from string literals, `keel::StringRef`, `keel::String` (`ui.Format`), and external string types.
struct KEEL_LIFETIME_POINTER UiText {
    keel::StringRef text{};
    TextSize size{};
    StateColor color{};
    TextWrap wrap{};
    TextVariants variants{};

    constexpr void ApplyModifier(TextSize s) noexcept {
        if (s.px > 0.0f) size.px = s.px;
        if (s.preset != UiSize::None) size.preset = s.preset;
        if (s.role.has_value()) size.role = s.role;
    }
    constexpr void ApplyModifier(keel::f32 px) noexcept { size.px = px; }
    constexpr void ApplyModifier(UiSize s) noexcept { size.preset = s; }
    constexpr void ApplyModifier(TextRole r) noexcept { size.role = r; }
    constexpr void ApplyModifier(StateColor c) noexcept { color = c; }
    constexpr void ApplyModifier(Color c) noexcept { color = StateColor::FromColor(c); }
    constexpr void ApplyModifier(UiVariant v) noexcept { color = StateColor::FromTextVariant(v); }
    constexpr void ApplyModifier(TextVariants vars) noexcept { variants = vars; }
    constexpr void ApplyModifier(TextWrap w) noexcept {
        if (w.minLines > 0) wrap.minLines = w.minLines;
        wrap.maxLines = w.maxLines;
        if (w.rich) wrap.rich = true;
    }

    /// Convenience factory for inline rich-text (`**bold**`, `*italic*`, `` `code` ``, `~~strike~~`),
    /// defaulting to multi-line word wrap unless overridden by a `TextWrap` modifier.
    template <typename S, detail::UiTextModifier... Mods>
        requires detail::UiStringLike<S>
    [[nodiscard]] static constexpr UiText Rich(const S& s, const Mods&... mods) noexcept {
        UiText out;
        out.text = detail::ToUiStringView(s);
        out.wrap = TextWrap::Rich();
        (out.ApplyModifier(mods), ...);
        return out;
    }

    constexpr UiText() noexcept = default;
    constexpr UiText(const char* s) noexcept : text(s ? s : "") {}

    template <typename S>
        requires (detail::UiStringLike<S> && !keel::IsConvertible<const S&, const char*> && detail::UiStringViewLike<S>)
    constexpr UiText(const S& s) noexcept : text(keel::StringRef(s)) {}

    template <typename S>
        requires (detail::UiStringLike<S> && !keel::IsConvertible<const S&, const char*> && !detail::UiStringViewLike<S>)
    constexpr UiText(const S& s KEEL_LIFETIMEBOUND) noexcept : text(keel::StringRef(s)) {}

    template <detail::UiTextModifier... Mods>
        requires (sizeof...(Mods) >= 1)
    constexpr UiText(const Mods&... mods) noexcept {
        (ApplyModifier(mods), ...);
    }

    template <typename S, detail::UiTextModifier... Mods>
        requires (detail::UiStringLike<S> && detail::UiStringViewLike<S> && sizeof...(Mods) >= 1)
    constexpr UiText(const S& s, const Mods&... mods) noexcept : text(detail::ToUiStringView(s)) {
        (ApplyModifier(mods), ...);
    }

    template <typename S, detail::UiTextModifier... Mods>
        requires (detail::UiStringLike<S> && !detail::UiStringViewLike<S> && sizeof...(Mods) >= 1)
    constexpr UiText(const S& s KEEL_LIFETIMEBOUND, const Mods&... mods) noexcept : text(detail::ToUiStringView(s)) {
        (ApplyModifier(mods), ...);
    }

    // Explicit TextVariants constructors for braced-initializer-list deduction (e.g. {"text", {"A", "B"}})
    constexpr UiText(TextVariants vars KEEL_LIFETIMEBOUND) noexcept : variants(vars) {}
    constexpr UiText(UiVariant v, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(StateColor c, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : color(c), variants(vars) {}
    constexpr UiText(TextSize s, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : size(s), variants(vars) {}
    constexpr UiText(TextRole r, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : size(r), variants(vars) {}
    constexpr UiText(TextRole r, UiVariant v, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : size(r), color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(UiVariant v, TextRole r, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : size(r), color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(TextWrap w, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : wrap(w), variants(vars) {}
    constexpr UiText(UiVariant v, TextWrap w, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : color(StateColor::FromTextVariant(v)), wrap(w), variants(vars) {}

    constexpr UiText(keel::StringRef s, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), variants(vars) {}
    constexpr UiText(keel::StringRef s, UiVariant v, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(keel::StringRef s, StateColor c, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), color(c), variants(vars) {}
    constexpr UiText(keel::StringRef s, TextVariants vars KEEL_LIFETIMEBOUND, UiVariant v) noexcept : text(s), color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(keel::StringRef s, TextSize sz, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), size(sz), variants(vars) {}
    constexpr UiText(keel::StringRef s, TextRole r, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), size(r), variants(vars) {}
    constexpr UiText(keel::StringRef s, TextVariants vars KEEL_LIFETIMEBOUND, TextRole r) noexcept : text(s), size(r), variants(vars) {}
    constexpr UiText(keel::StringRef s, TextRole r, UiVariant v, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), size(r), color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(keel::StringRef s, UiVariant v, TextRole r, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), size(r), color(StateColor::FromTextVariant(v)), variants(vars) {}
    constexpr UiText(keel::StringRef s, TextWrap w, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), wrap(w), variants(vars) {}
    constexpr UiText(keel::StringRef s, UiVariant v, TextWrap w, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s), color(StateColor::FromTextVariant(v)), wrap(w), variants(vars) {}

    [[nodiscard]] constexpr UiText WithSize(TextSize s) const noexcept {
        UiText copy = *this;
        copy.size = s;
        return copy;
    }
    [[nodiscard]] constexpr UiText WithRole(TextRole r) const noexcept {
        UiText copy = *this;
        copy.size.role = r;
        return copy;
    }
    [[nodiscard]] constexpr UiText WithColor(StateColor c) const noexcept {
        UiText copy = *this;
        copy.color = c;
        return copy;
    }
    [[nodiscard]] constexpr UiText WithVariant(UiVariant v) const noexcept {
        UiText copy = *this;
        copy.color = StateColor::FromTextVariant(v);
        return copy;
    }
    [[nodiscard]] constexpr UiText WithWrap(TextWrap w) const noexcept {
        UiText copy = *this;
        copy.wrap = w;
        return copy;
    }
    [[nodiscard]] constexpr UiText WithLines(TextWrap w) const noexcept {
        UiText copy = *this;
        copy.wrap = w;
        return copy;
    }
    [[nodiscard]] constexpr UiText WithRich(bool r = true) const noexcept {
        UiText copy = *this;
        copy.wrap.rich = r;
        return copy;
    }
    [[nodiscard]] constexpr UiText Reserve(keel::u8 n = 1) const noexcept {
        return WithWrap(TextWrap::Reserve(n));
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return text.empty(); }
    /// Returns true if the text has visible characters, width/height candidate variants, or reserved minimum lines.
    [[nodiscard]] constexpr bool HasContentOrReserve() const noexcept {
        return !text.empty() || !variants.empty() || wrap.minLines > 0;
    }
    [[nodiscard]] constexpr keel::usize length() const noexcept { return text.size(); }
    [[nodiscard]] constexpr const char* data() const noexcept { return text.data(); }
    [[nodiscard]] constexpr operator keel::StringRef() const noexcept { return text; }

    [[nodiscard]] constexpr TextRole RoleOr(TextRole fallback) const noexcept {
        return size.role.value_or(fallback);
    }

    [[nodiscard]] constexpr bool operator==(const UiText& other) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(keel::StringRef sv) const noexcept { return text == sv; }
    [[nodiscard]] constexpr bool operator==(const char* s) const noexcept {
        return text == (s ? keel::StringRef(s) : keel::StringRef{});
    }
    template <typename S>
        requires (detail::UiStringLike<S> && !keel::IsSame<keel::Decay<S>, keel::StringRef> &&
                  !keel::IsConvertible<const S&, const char*>)
    [[nodiscard]] constexpr bool operator==(const S& s) const noexcept {
        return text == keel::StringRef(s);
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const UiText& t) noexcept {
        h.add(t.text, t.size, t.color, t.wrap, t.variants);
    }
};
static_assert(sizeof(UiText) <= 80, "UiText must remain compact (<= 80 bytes)");

/// Unified value token for leading/trailing affixes (.prefix and .suffix) supporting text, icon, or both.
struct KEEL_LIFETIME_POINTER UiAffix {
    UiText text{};
    Icon icon{};
    Placement iconPlacement{Placement::Leading}; ///< Leading: [Icon][Text], Trailing: [Text][Icon]

    constexpr UiAffix() noexcept = default;
    constexpr UiAffix(const char* s) noexcept : text(s) {}

    template <typename S>
        requires (detail::UiStringLike<S> && !keel::IsConvertible<const S&, const char*> && detail::UiStringViewLike<S>)
    constexpr UiAffix(const S& s) noexcept : text(s) {}

    template <typename S>
        requires (detail::UiStringLike<S> && !keel::IsConvertible<const S&, const char*> && !detail::UiStringViewLike<S>)
    constexpr UiAffix(const S& s KEEL_LIFETIMEBOUND) noexcept : text(s) {}

    constexpr UiAffix(UiText t) noexcept : text(t) {}
    constexpr UiAffix(Icon ic) noexcept : icon(ic) {}
    constexpr UiAffix(IconId id) noexcept : icon(id) {}

    template <detail::UiTextModifier... Mods>
        requires (sizeof...(Mods) >= 1)
    constexpr UiAffix(Mods... mods) noexcept : text(mods...) {}

    template <typename S, detail::UiTextModifier... Mods>
        requires (detail::UiStringLike<S> && sizeof...(Mods) >= 1)
    constexpr UiAffix(const S& s, Mods... mods) noexcept : text(s, mods...) {}

    // Icon + modifiers (e.g. {Icon::Settings(), UiVariant::Info})
    template <detail::UiTextModifier... Mods>
        requires (sizeof...(Mods) >= 1)
    constexpr UiAffix(Icon ic, Mods... mods) noexcept : text(mods...), icon(ic) {}

    // Icon + Text (Icon Leading): {Icon::Search(), "Filter", UiVariant::Secondary, ...}
    template <typename S, detail::UiTextModifier... Mods>
        requires (detail::UiStringLike<S>)
    constexpr UiAffix(Icon ic, const S& s, Mods... mods) noexcept
        : text(detail::ToUiStringView(s), mods...), icon(ic), iconPlacement(Placement::Leading) {}

    constexpr UiAffix(Icon ic, UiText t, Placement placement = Placement::Leading) noexcept
        : text(t), icon(ic), iconPlacement(placement) {}

    // Text + Icon (Icon Trailing): {"Pro", Icon::Check(), UiVariant::Warning, ...}
    template <typename S, detail::UiTextModifier... Mods>
        requires (detail::UiStringLike<S>)
    constexpr UiAffix(const S& s, Icon ic, Mods... mods) noexcept
        : text(detail::ToUiStringView(s), mods...), icon(ic), iconPlacement(Placement::Trailing) {}

    constexpr UiAffix(UiText t, Icon ic, Placement placement = Placement::Trailing) noexcept
        : text(t), icon(ic), iconPlacement(placement) {}

    // TextVariants support
    constexpr UiAffix(TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(vars) {}
    constexpr UiAffix(keel::StringRef s, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(s, vars) {}
    constexpr UiAffix(Icon ic, TextVariants vars KEEL_LIFETIMEBOUND) noexcept : text(vars), icon(ic), iconPlacement(Placement::Leading) {}

    [[nodiscard]] constexpr UiAffix WithIcon(Icon ic, Placement placement = Placement::Leading) const noexcept {
        UiAffix copy = *this;
        copy.icon = ic;
        copy.iconPlacement = placement;
        return copy;
    }
    [[nodiscard]] constexpr UiAffix WithText(UiText t) const noexcept {
        UiAffix copy = *this;
        copy.text = t;
        return copy;
    }
    [[nodiscard]] constexpr UiAffix WithColor(StateColor c) const noexcept {
        UiAffix copy = *this;
        copy.text.color = c;
        return copy;
    }
    [[nodiscard]] constexpr UiAffix WithVariant(UiVariant v) const noexcept {
        UiAffix copy = *this;
        copy.text.color = StateColor::FromTextVariant(v);
        return copy;
    }
    [[nodiscard]] constexpr UiAffix WithSize(TextSize s) const noexcept {
        UiAffix copy = *this;
        copy.text.size = s;
        return copy;
    }
    [[nodiscard]] constexpr UiAffix WithRole(TextRole r) const noexcept {
        UiAffix copy = *this;
        copy.text.size.role = r;
        return copy;
    }

    [[nodiscard]] constexpr bool empty() const noexcept {
        return text.empty() && !icon.IsValid();
    }
    [[nodiscard]] constexpr bool HasContentOrReserve() const noexcept {
        return text.HasContentOrReserve() || icon.IsValid();
    }
    [[nodiscard]] constexpr bool HasText() const noexcept {
        return !text.empty() || !text.variants.empty();
    }
    [[nodiscard]] constexpr bool HasIcon() const noexcept {
        return icon.IsValid();
    }

    [[nodiscard]] constexpr operator keel::StringRef() const noexcept { return text.text; }
    [[nodiscard]] constexpr operator const UiText&() const noexcept { return text; }

    [[nodiscard]] constexpr bool operator==(const UiAffix& other) const noexcept = default;
    [[nodiscard]] constexpr bool operator==(keel::StringRef sv) const noexcept {
        return !icon.IsValid() && text.text == sv;
    }
    [[nodiscard]] constexpr bool operator==(const char* s) const noexcept {
        return !icon.IsValid() && text == s;
    }
    template <typename S>
        requires (detail::UiStringLike<S> && !keel::IsSame<keel::Decay<S>, keel::StringRef> &&
                  !keel::IsConvertible<const S&, const char*>)
    [[nodiscard]] constexpr bool operator==(const S& s) const noexcept {
        return !icon.IsValid() && text.text == keel::StringRef(s);
    }
    [[nodiscard]] constexpr bool operator==(const Icon& ic) const noexcept {
        return text.empty() && icon == ic;
    }

    template <typename H>
    friend constexpr void keel_hash(H& h, const UiAffix& a) noexcept {
        h.add(a.text, a.icon, a.iconPlacement);
    }
};

} // namespace guikit
