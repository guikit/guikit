#include "guikit/input/keymap.hpp"

#include "guikit/core/assets.hpp"
#include "keel/fs.h"
#include "keel/json.h"

namespace guikit {

namespace {

using keel::json::JsonError;
using keel::json::JsonErrorCode;
using keel::json::MemberView;
using keel::json::ParseOptions;
using keel::json::ValueView;
using keel::json::WriteOptions;
using keel::json::Writer;

void WriteBindingField(Writer& w, keel::StringRef name, const KeyBinding& b) {
    if (!b.primary.IsValid() && !b.secondary.IsValid() && !b.tertiary.IsValid()) {
        w.field(name, nullptr);
        return;
    }
    if (!b.secondary.IsValid() && !b.tertiary.IsValid()) {
        const auto s = b.primary.ToCanonicalString();
        w.field(name, s.as_ref());
        return;
    }
    w.key(name);
    w.begin_array();
    if (b.primary.IsValid()) {
        const auto s = b.primary.ToCanonicalString();
        w.string_value(s.as_ref());
    }
    if (b.secondary.IsValid()) {
        const auto s = b.secondary.ToCanonicalString();
        w.string_value(s.as_ref());
    }
    if (b.tertiary.IsValid()) {
        const auto s = b.tertiary.ToCanonicalString();
        w.string_value(s.as_ref());
    }
    w.end_array();
}

[[nodiscard]] bool ParseChordValue(
    keel::StringRef src,
    ValueView v,
    KeyChord& out,
    JsonError& err
) noexcept {
    if (v.is_null()) {
        out = KeyChord{};
        return true;
    }
    const auto s = v.as_str();
    if (!s.has_value()) {
        err = v.error_at(JsonErrorCode::UnexpectedToken, src);
        return false;
    }
    const auto parsed = KeyChord::Parse(*s);
    if (!parsed.has_value()) {
        err = v.error_at(JsonErrorCode::InvalidLiteral, src);
        return false;
    }
    out = *parsed;
    return true;
}

[[nodiscard]] bool ParseBindingEntry(
    keel::StringRef src,
    ValueView v,
    KeyBinding& out,
    JsonError& err
) noexcept {
    out = KeyBinding{};
    if (v.is_null()) {
        return true;
    }
    if (v.is_string()) {
        return ParseChordValue(src, v, out.primary, err);
    }
    if (const auto arr = v.as_array(); arr.has_value()) {
        if (arr->size() > 3u) {
            err = (*arr)[3u].error_at(JsonErrorCode::UnexpectedToken, src);
            return false;
        }
        KeyChord slots[3]{};
        keel::usize written = 0u;
        for (keel::usize i = 0u; i < arr->size(); ++i) {
            KeyChord c{};
            if (!ParseChordValue(src, (*arr)[i], c, err)) {
                return false;
            }
            if (c.IsValid()) {
                slots[written++] = c;
            }
        }
        out.primary   = slots[0];
        out.secondary = slots[1];
        out.tertiary  = slots[2];
        return true;
    }
    if (const auto obj = v.as_object(); obj.has_value()) {
        for (const MemberView mv : *obj) {
            if (mv.key == "primary") {
                if (!ParseChordValue(src, mv.value, out.primary, err)) return false;
            } else if (mv.key == "secondary") {
                if (!ParseChordValue(src, mv.value, out.secondary, err)) return false;
            } else if (mv.key == "tertiary") {
                if (!ParseChordValue(src, mv.value, out.tertiary, err)) return false;
            } else {
                err = mv.value.error_at(JsonErrorCode::UnexpectedToken, src);
                return false;
            }
        }
        return true;
    }
    err = v.error_at(JsonErrorCode::UnexpectedToken, src);
    return false;
}

[[nodiscard]] bool ApplyBindingsObject(
    keel::StringRef src,
    keel::json::ObjectView obj,
    Keymap& km,
    bool allowTopLevelMeta,
    JsonError& err
) noexcept {
    for (const MemberView mv : obj) {
        if (allowTopLevelMeta && (mv.key == "$schema" || mv.key == "base" || mv.key == "bindings")) {
            continue;
        }
        const KeyAction act = ParseKeyAction(mv.key);
        if (act == KeyAction::None) {
            err = mv.value.error_at(JsonErrorCode::InvalidLiteral, src);
            return false;
        }
        KeyBinding binding{};
        if (!ParseBindingEntry(src, mv.value, binding, err)) {
            return false;
        }
        km.SetBinding(act, binding);
    }
    return true;
}

} // namespace

keel::String Keymap::ToJson(bool pretty) const {
    keel::String out;
    Writer w(out, WriteOptions{.pretty = pretty});
    w.begin_object();
    for (keel::usize i = 1u; i < kActionCount; ++i) {
        const KeyAction act = keel::from_underlying<KeyAction>(keel::as<keel::u8>(i));
        WriteBindingField(w, KeyActionName(act), GetBinding(act));
    }
    w.end_object();
    w.finish();
    return out;
}

keel::String Keymap::ToJsonDiff(bool pretty) const {
    const Keymap def = Default();
    keel::String out;
    Writer w(out, WriteOptions{.pretty = pretty});
    w.begin_object();
    for (keel::usize i = 1u; i < kActionCount; ++i) {
        const KeyAction act = keel::from_underlying<KeyAction>(keel::as<keel::u8>(i));
        const KeyBinding cur = GetBinding(act);
        if (cur != def.GetBinding(act)) {
            WriteBindingField(w, KeyActionName(act), cur);
        }
    }
    w.end_object();
    w.finish();
    return out;
}

keel::Result<Keymap, keel::json::JsonError> Keymap::FromJsonWithError(keel::StringRef jsonText) noexcept {
    auto docRes = keel::json::parse(jsonText, ParseOptions::jsonc());
    if (docRes.is_err()) {
        return docRes.error();
    }

    const ValueView root = docRes->root();
    const auto rootObj = root.as_object();
    if (!rootObj.has_value()) {
        return root.error_at(JsonErrorCode::UnexpectedToken, jsonText);
    }

    Keymap km = Default();
    if (const ValueView baseVal = (*rootObj)["base"]; baseVal.exists()) {
        const auto baseStr = baseVal.as_str();
        if (!baseStr.has_value()) {
            return baseVal.error_at(JsonErrorCode::UnexpectedToken, jsonText);
        }
        if (detail::AsciiEqIgnoreCase(*baseStr, "empty") || detail::AsciiEqIgnoreCase(*baseStr, "none")) {
            km = Keymap{};
        } else if (!detail::AsciiEqIgnoreCase(*baseStr, "default")) {
            return baseVal.error_at(JsonErrorCode::InvalidLiteral, jsonText);
        }
    }

    JsonError err{};
    if (!ApplyBindingsObject(jsonText, *rootObj, km, /*allowTopLevelMeta=*/true, err)) {
        return err;
    }

    if (const ValueView nested = (*rootObj)["bindings"]; nested.exists()) {
        const auto nestedObj = nested.as_object();
        if (!nestedObj.has_value()) {
            return nested.error_at(JsonErrorCode::UnexpectedToken, jsonText);
        }
        if (!ApplyBindingsObject(jsonText, *nestedObj, km, /*allowTopLevelMeta=*/false, err)) {
            return err;
        }
    }

    return km;
}

keel::Optional<Keymap> Keymap::FromJson(keel::StringRef jsonText) noexcept {
    auto res = FromJsonWithError(jsonText);
    if (res.is_err()) {
        return keel::kNullOpt;
    }
    return res.value();
}

keel::Result<Keymap, keel::json::JsonError> Keymap::LoadJsonFile(keel::StringRef path) noexcept {
    auto textRes = keel::fs_read_text(path);
    if (textRes.is_err()) {
        return JsonError(JsonErrorCode::IoError, 0u, 1u, 1u, textRes.error().os_error);
    }
    return FromJsonWithError(textRes->as_ref());
}

keel::Error Keymap::SaveJsonFile(keel::StringRef path, bool pretty, bool minimalDiff) const noexcept {
    keel::String text = minimalDiff ? ToJsonDiff(pretty) : ToJson(pretty);
    if (pretty && !text.ends_with('\n')) {
        text.push_back('\n');
    }
    return keel::fs_write_text_atomic(path, text.as_ref());
}

keel::Optional<Keymap> Keymap::LoadJsonAsset(keel::StringRef virtualPath) noexcept {
    const auto asset = Assets::Find(virtualPath);
    if (!asset.has_value() || asset->Empty()) {
        return keel::kNullOpt;
    }
    return FromJson(asset->AsStringView());
}

} // namespace guikit
