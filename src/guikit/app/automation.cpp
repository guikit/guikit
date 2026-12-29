#include "guikit/app/automation.hpp"

#include "guikit/app/main_window.hpp"
#include "guikit/backend/vector_backend.hpp"
#include "guikit/context.hpp"
#include "guikit/engine/node.hpp"
#include "guikit/input/keymap.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "keel/format.h"
#include "keel/json.h"
#include "keel/math.h"
#include "keel/time.h"
#if defined(GUIKIT_HAS_KEEL_IMAGEFILE) && GUIKIT_HAS_KEEL_IMAGEFILE
#include "keel/imagefile.h"
#endif

namespace guikit {

// ============================================================================
// Pure Wire Helpers: IEEE CRC32, Base64, PNG Encoding, and NDJSON Framing
// ============================================================================

keel::u32 AutomationCrc32(keel::ByteRef bytes, keel::u32 seed) noexcept {
    keel::u32 crc = ~seed;
    for (keel::usize i = 0u; i < bytes.size(); ++i) {
        crc ^= keel::as<keel::u32>(bytes[i]);
        for (keel::u32 b = 0u; b < 8u; ++b) {
            const keel::u32 mask = 0u - (crc & 1u);
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void AutomationBase64Encode(keel::ByteRef src, keel::String& out) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const keel::usize n = src.size();
    out.reserve(out.size() + ((n + 2u) / 3u) * 4u);
    keel::usize i = 0u;
    while (i + 3u <= n) {
        const keel::u32 v = (keel::as<keel::u32>(src[i]) << 16u) |
                            (keel::as<keel::u32>(src[i + 1u]) << 8u) |
                            keel::as<keel::u32>(src[i + 2u]);
        out.push_back(kAlphabet[(v >> 18u) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 12u) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 6u) & 0x3Fu]);
        out.push_back(kAlphabet[v & 0x3Fu]);
        i += 3u;
    }
    if (i < n) {
        keel::u32 v = keel::as<keel::u32>(src[i]) << 16u;
        if (i + 1u < n) v |= keel::as<keel::u32>(src[i + 1u]) << 8u;
        out.push_back(kAlphabet[(v >> 18u) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 12u) & 0x3Fu]);
        out.push_back((i + 1u < n) ? kAlphabet[(v >> 6u) & 0x3Fu] : '=');
        out.push_back('=');
    }
}

namespace {

[[nodiscard]] keel::i32 DecodeBase64Char(char c) noexcept {
    if (c >= 'A' && c <= 'Z') return keel::as<keel::i32>(c - 'A');
    if (c >= 'a' && c <= 'z') return keel::as<keel::i32>(c - 'a') + 26;
    if (c >= '0' && c <= '9') return keel::as<keel::i32>(c - '0') + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

[[nodiscard]] bool AsciiEqIcase(keel::StringRef a, keel::StringRef b) noexcept {
    if (a.size() != b.size()) return false;
    for (keel::usize i = 0u; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = keel::as<char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = keel::as<char>(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

[[nodiscard]] bool ContainsSubstr(keel::StringRef hay, keel::StringRef needle) noexcept {
    if (needle.empty()) return true;
    if (hay.size() < needle.size()) return false;
    return hay.find(needle) != keel::kInvalidIndex;
}

[[nodiscard]] bool ParseHexId(keel::StringRef s, Id& outId) noexcept {
    if (s.empty()) return false;
    keel::StringRef clean = s;
    if (clean.starts_with("0x") || clean.starts_with("0X")) {
        clean = clean.substr(2u);
    }
    auto res = keel::parse_u64(clean, 16);
    if (res.is_err()) return false;
    outId = Id(res.value());
    return outId.IsValid();
}

void FormatHexId(Id id, keel::FixedString<24>& out) noexcept {
    char buf[24]{};
    const keel::StringRef ref = keel::format_buf(buf, "0x{:x}", id.value);
    out.assign(ref);
}

[[nodiscard]] keel::StringRef ValueKindName(AutomationValueKind k) noexcept {
    switch (k) {
        case AutomationValueKind::Bool:  return "bool";
        case AutomationValueKind::Int:   return "int";
        case AutomationValueKind::Float: return "float";
        case AutomationValueKind::Text:  return "text";
        case AutomationValueKind::None:  return "none";
    }
    return "none";
}

[[nodiscard]] keel::StringRef NodeCategoryName(detail::NodeCategory c) noexcept {
    switch (c) {
        case detail::NodeCategory::Layout:    return "Layout";
        case detail::NodeCategory::Container: return "Container";
        case detail::NodeCategory::Widget:    return "Widget";
        case detail::NodeCategory::Spacer:    return "Spacer";
    }
    return "Widget";
}

[[nodiscard]] bool IsFiniteRect(const Rect& r) noexcept {
    return keel::is_finite(r.x) && keel::is_finite(r.y) && keel::is_finite(r.w) && keel::is_finite(r.h);
}

[[nodiscard]] keel::String ExtractIdRawJson(const keel::json::Value& root) {
    keel::String out;
    const auto* idVal = root.find("id");
    if (!idVal || idVal->is_null()) {
        out.assign("null");
        return out;
    }
    keel::json::Writer w(out);
    if (idVal->is_string()) w.string_value(idVal->str_or());
    else if (idVal->is_uint()) w.uint_value(idVal->u64_or());
    else if (idVal->is_int()) w.int_value(idVal->i64_or());
    else w.null_value();
    w.finish();
    return out;
}

[[nodiscard]] Key ParseKeyName(keel::StringRef name) noexcept {
    if (AsciiEqIcase(name, "Enter") || AsciiEqIcase(name, "Return")) return Key::Enter;
    if (AsciiEqIcase(name, "Escape") || AsciiEqIcase(name, "Esc")) return Key::Escape;
    if (AsciiEqIcase(name, "Tab")) return Key::Tab;
    if (AsciiEqIcase(name, "Space")) return Key::Space;
    if (AsciiEqIcase(name, "Backspace")) return Key::Backspace;
    if (AsciiEqIcase(name, "Delete") || AsciiEqIcase(name, "Del")) return Key::Delete;
    if (AsciiEqIcase(name, "Left")) return Key::Left;
    if (AsciiEqIcase(name, "Right")) return Key::Right;
    if (AsciiEqIcase(name, "Up")) return Key::Up;
    if (AsciiEqIcase(name, "Down")) return Key::Down;
    if (AsciiEqIcase(name, "Home")) return Key::Home;
    if (AsciiEqIcase(name, "End")) return Key::End;
    if (AsciiEqIcase(name, "PageUp")) return Key::PageUp;
    if (AsciiEqIcase(name, "PageDown")) return Key::PageDown;
    if (AsciiEqIcase(name, "F1")) return Key::F1;
    if (AsciiEqIcase(name, "F2")) return Key::F2;
    if (AsciiEqIcase(name, "F3")) return Key::F3;
    if (AsciiEqIcase(name, "F4")) return Key::F4;
    if (AsciiEqIcase(name, "F5")) return Key::F5;
    if (AsciiEqIcase(name, "F6")) return Key::F6;
    if (AsciiEqIcase(name, "F7")) return Key::F7;
    if (AsciiEqIcase(name, "F8")) return Key::F8;
    if (AsciiEqIcase(name, "F9")) return Key::F9;
    if (AsciiEqIcase(name, "F10")) return Key::F10;
    if (AsciiEqIcase(name, "F11")) return Key::F11;
    if (AsciiEqIcase(name, "F12")) return Key::F12;
    if (name.size() == 1u) {
        char c = name[0];
        if (c >= 'a' && c <= 'z') c = keel::as<char>(c - ('a' - 'A'));
        if (c >= 'A' && c <= 'Z') {
            return keel::from_underlying<Key>(keel::as<keel::u16>(keel::to_underlying(Key::A) + (c - 'A')));
        }
        if (c >= '0' && c <= '9') {
            return keel::from_underlying<Key>(keel::as<keel::u16>(keel::to_underlying(Key::Digit0) + (c - '0')));
        }
    }
    return Key::None;
}

void ParseSelectorFromJson(const keel::json::Value* obj, AutomationSelector& outSel, bool allowTextField = true) noexcept {
    if (!obj || !obj->is_object()) return;
    if (const auto* idV = obj->find("id")) {
        if (idV->is_string()) {
            keel::discard(ParseHexId(idV->str_or(), outSel.id));
        } else if (idV->is_uint()) {
            outSel.id = Id(idV->u64_or());
        }
    }
    if (const auto* v = obj->find("type")) outSel.type = v->str_or();
    if (allowTextField) {
        if (const auto* v = obj->find("text")) outSel.text = v->str_or();
    }
    if (const auto* v = obj->find("text_contains")) outSel.textContains = v->str_or();
    if (const auto* v = obj->find("path_contains")) outSel.pathContains = v->str_or();
    if (const auto* v = obj->find("visible")) outSel.requireVisible = v->bool_or(false);
    if (const auto* v = obj->find("enabled")) outSel.requireEnabled = v->bool_or(false);
    if (const auto* v = obj->find("checked")) {
        outSel.hasCheckedFilter = true;
        outSel.checkedValue = v->bool_or(false);
    }
    if (const auto* v = obj->find("focused")) {
        outSel.hasFocusedFilter = true;
        outSel.focusedValue = v->bool_or(false);
    }
}

void WriteNodeHitJson(keel::json::Writer& w, const AutomationNodeHit& h) {
    keel::FixedString<24> idHex;
    FormatHexId(h.id, idHex);
    w.begin_object();
    w.field("id", idHex.as_ref());
    w.field("type", h.typeName.as_ref());
    w.field("path", h.path.as_ref());
    if (!h.text.empty()) w.field("text", h.text.as_ref());
    w.key("rectDp");
    w.begin_array();
    w.float_value(h.rectDp.x); w.float_value(h.rectDp.y);
    w.float_value(h.rectDp.w); w.float_value(h.rectDp.h);
    w.end_array();
    w.key("rectPx");
    w.begin_array();
    w.float_value(h.rectPx.x); w.float_value(h.rectPx.y);
    w.float_value(h.rectPx.w); w.float_value(h.rectPx.h);
    w.end_array();
    w.field("visible", h.visible);
    w.field("enabled", h.enabled);
    w.field("occluded", h.occluded);
    w.field("focused", h.focused);
    w.field("checked", h.checked);
    w.end_object();
}

} // namespace

bool AutomationBase64Decode(keel::StringRef src, keel::Array<keel::u8>& out) {
    out.clear();
    keel::u32 buf = 0u;
    keel::u32 bits = 0u;
    for (keel::usize i = 0u; i < src.size(); ++i) {
        const char c = src[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '=') break;
        const keel::i32 v = DecodeBase64Char(c);
        if (v < 0) return false;
        buf = (buf << 6u) | keel::as<keel::u32>(v);
        bits += 6u;
        if (bits >= 8u) {
            bits -= 8u;
            out.push_back(keel::as<keel::u8>((buf >> bits) & 0xFFu));
        }
    }
    return true;
}

bool AutomationEncodePng(
    keel::ArrayRef<keel::u32> rgbaPixels,
    keel::u32 width,
    keel::u32 height,
    keel::Array<keel::u8>& outPng
) {
    outPng.clear();
#if defined(GUIKIT_HAS_KEEL_IMAGEFILE) && GUIKIT_HAS_KEEL_IMAGEFILE
    if (width == 0u || height == 0u) return false;
    const keel::usize needed = keel::as<keel::usize>(width) * keel::as<keel::usize>(height);
    if (rgbaPixels.size() < needed) return false;
    keel::imagefile::ImageView view{};
    view.width = width;
    view.height = height;
    view.channels = 4u;
    view.sample_type = keel::imagefile::SampleType::U8;
    view.row_stride_bytes = keel::as<keel::usize>(width) * 4u;
    view.pixels = keel::ByteRef(reinterpret_cast<const keel::u8*>(rgbaPixels.data()), needed * 4u);
    auto res = keel::imagefile::encode_png(view);
    if (res.is_err()) return false;
    outPng = keel::move(res.value());
    return !outPng.empty();
#else
    keel::unused(rgbaPixels, width, height);
    return false;
#endif
}

bool RemoteRpcSession::FeedBytes(keel::ByteRef chunk, keel::Array<keel::String>& outLines) {
    bool ok = true;
    for (keel::usize i = 0u; i < chunk.size(); ++i) {
        const char c = keel::as<char>(chunk[i]);
        if (c == '\n') {
            if (!m_overflowed) {
                while (!m_rxBuf.empty() && m_rxBuf.back() == '\r') {
                    m_rxBuf.pop_back();
                }
                if (!m_rxBuf.empty()) {
                    outLines.push_back(keel::move(m_rxBuf));
                    m_rxBuf.clear();
                }
            } else {
                m_rxBuf.clear();
                m_overflowed = false;
            }
            continue;
        }
        if (m_overflowed) continue;
        if (m_rxBuf.size() >= kMaxLineBytes) {
            m_rxBuf.clear();
            m_overflowed = true;
            ok = false;
            continue;
        }
        m_rxBuf.push_back(c);
    }
    return ok;
}

void RemoteRpcSession::FormatResultLine(
    keel::StringRef idRawJson,
    keel::StringRef resultRawJson,
    keel::String& outLine
) {
    outLine.clear();
    outLine.append("{\"jsonrpc\":\"2.0\",\"id\":");
    outLine.append(idRawJson.empty() ? keel::StringRef("null") : idRawJson);
    outLine.append(",\"result\":");
    outLine.append(resultRawJson.empty() ? keel::StringRef("null") : resultRawJson);
    outLine.append("}\n");
}

void RemoteRpcSession::FormatErrorLine(
    keel::StringRef idRawJson,
    keel::i32 code,
    keel::StringRef message,
    keel::String& outLine
) {
    outLine.clear();
    keel::json::Writer w(outLine);
    w.begin_object();
    w.field("jsonrpc", "2.0");
    w.key("id");
    w.raw_json(idRawJson.empty() ? keel::StringRef("null") : idRawJson);
    w.key("error");
    w.begin_object();
    w.field("code", code);
    w.field("message", message);
    w.end_object();
    w.end_object();
    w.finish();
    outLine.push_back('\n');
}

// ============================================================================
// Context Automation Methods (Tree Serialization, Queries, Semantic Actions)
// ============================================================================

namespace {

AutomationWidgetMeta& GetOrPutMeta(keel::HashMap<Id, AutomationWidgetMeta>& map, Id id) {
    if (auto* existing = map.get(id)) {
        return *existing;
    }
    map.put(id, AutomationWidgetMeta{});
    return *map.get(id);
}

} // namespace

void Context::RecordAutomationLabelSlow(Id id, keel::StringRef label) {
    if (!id.IsValid()) return;
    AutomationWidgetMeta& m = GetOrPutMeta(m_automationMeta, id);
    m.label.assign(label);
}

void Context::RecordAutomationBoolSlow(Id id, bool val) {
    if (!id.IsValid()) return;
    AutomationWidgetMeta& m = GetOrPutMeta(m_automationMeta, id);
    m.kind = AutomationValueKind::Bool;
    m.boolVal = val;
}

void Context::RecordAutomationIntSlow(Id id, keel::i64 val, keel::i64 minV, keel::i64 maxV) {
    if (!id.IsValid()) return;
    AutomationWidgetMeta& m = GetOrPutMeta(m_automationMeta, id);
    m.kind = AutomationValueKind::Int;
    m.intVal = val;
    m.minVal = keel::as<keel::f64>(minV);
    m.maxVal = keel::as<keel::f64>(maxV);
}

void Context::RecordAutomationFloatSlow(Id id, keel::f64 val, keel::f64 minV, keel::f64 maxV) {
    if (!id.IsValid()) return;
    AutomationWidgetMeta& m = GetOrPutMeta(m_automationMeta, id);
    m.kind = AutomationValueKind::Float;
    m.numVal = val;
    m.minVal = minV;
    m.maxVal = maxV;
}

void Context::RecordAutomationTextSlow(Id id, keel::StringRef text) {
    if (!id.IsValid()) return;
    AutomationWidgetMeta& m = GetOrPutMeta(m_automationMeta, id);
    m.kind = AutomationValueKind::Text;
    m.textVal.assign(text);
}

void Context::RecordAutomationExtraSlow(Id id, keel::StringRef extra) {
    if (!id.IsValid()) return;
    AutomationWidgetMeta& m = GetOrPutMeta(m_automationMeta, id);
    m.extraInfo.assign(extra);
}

void Context::EnqueueAutomationAction(PendingAutomationAction action) {
    if (!action.id.IsValid() || action.kind == PendingAutomationAction::Kind::None) return;
    action.consumed = false;
    m_pendingAutomationActions.push_back(keel::move(action));
    RequestRepaint(3);
}

bool Context::ConsumeAutomationFloat(Id id, keel::f32& ioVal, keel::f32 minV, keel::f32 maxV) noexcept {
    keel::f64 tmp = keel::as<keel::f64>(ioVal);
    if (!ConsumeAutomationFloat(id, tmp, keel::as<keel::f64>(minV), keel::as<keel::f64>(maxV))) {
        return false;
    }
    ioVal = keel::as<keel::f32>(tmp);
    return true;
}

bool Context::ConsumeAutomationFloat(Id id, keel::f64& ioVal, keel::f64 minV, keel::f64 maxV) noexcept {
    for (keel::usize i = 0u; i < m_pendingAutomationActions.size(); ++i) {
        auto& a = m_pendingAutomationActions[i];
        if (a.consumed || a.id != id || a.kind != PendingAutomationAction::Kind::SetFloat) continue;
        const keel::f64 lo = keel::min(minV, maxV);
        const keel::f64 hi = keel::max(minV, maxV);
        ioVal = (hi > lo) ? keel::clamp(a.floatVal, lo, hi) : a.floatVal;
        a.consumed = true;
        m_pendingAutomationActions.remove_at(i);
        RequestRepaint(3);
        return true;
    }
    return false;
}

bool Context::ConsumeAutomationInt(Id id, keel::i32& ioVal, keel::i32 minV, keel::i32 maxV) noexcept {
    for (keel::usize i = 0u; i < m_pendingAutomationActions.size(); ++i) {
        auto& a = m_pendingAutomationActions[i];
        if (a.consumed || a.id != id || a.kind != PendingAutomationAction::Kind::SetInt) continue;
        keel::i64 v = a.intVal;
        if (maxV >= minV) {
            v = keel::clamp(v, keel::as<keel::i64>(minV), keel::as<keel::i64>(maxV));
        }
        ioVal = keel::as<keel::i32>(v);
        a.consumed = true;
        m_pendingAutomationActions.remove_at(i);
        RequestRepaint(3);
        return true;
    }
    return false;
}

bool Context::ConsumeAutomationInt(Id id, keel::usize& ioVal, keel::usize minV, keel::usize maxV) noexcept {
    keel::i32 tmp = keel::as<keel::i32>(ioVal);
    if (!ConsumeAutomationInt(id, tmp, keel::as<keel::i32>(minV), keel::as<keel::i32>(maxV))) {
        return false;
    }
    ioVal = keel::as<keel::usize>(keel::max(0, tmp));
    return true;
}

bool Context::ConsumeAutomationBool(Id id, bool& ioVal) noexcept {
    for (keel::usize i = 0u; i < m_pendingAutomationActions.size(); ++i) {
        auto& a = m_pendingAutomationActions[i];
        if (a.consumed || a.id != id || a.kind != PendingAutomationAction::Kind::SetBool) continue;
        ioVal = a.boolVal;
        a.consumed = true;
        m_pendingAutomationActions.remove_at(i);
        RequestRepaint(3);
        return true;
    }
    return false;
}

bool Context::ConsumeAutomationText(Id id, keel::String& ioText) noexcept {
    for (keel::usize i = 0u; i < m_pendingAutomationActions.size(); ++i) {
        auto& a = m_pendingAutomationActions[i];
        if (a.consumed || a.id != id || a.kind != PendingAutomationAction::Kind::SetText) continue;
        ioText.assign(a.textVal.as_ref());
        a.consumed = true;
        m_pendingAutomationActions.remove_at(i);
        RequestRepaint(3);
        return true;
    }
    return false;
}

bool Context::ConsumeAutomationText(Id id, keel::StringSink sink) noexcept {
    for (keel::usize i = 0u; i < m_pendingAutomationActions.size(); ++i) {
        auto& a = m_pendingAutomationActions[i];
        if (a.consumed || a.id != id || a.kind != PendingAutomationAction::Kind::SetText) continue;
        sink.assign(a.textVal.as_ref());
        a.consumed = true;
        m_pendingAutomationActions.remove_at(i);
        RequestRepaint(3);
        return true;
    }
    return false;
}

void Context::ReplayCurrentFrameToCanvas(ICanvas& altCanvas) {
    if (!m_root || m_viewportSize.x <= 0.0f || m_viewportSize.y <= 0.0f) return;
    const keel::u32 vpW = keel::as<keel::u32>(m_viewportSize.x);
    const keel::u32 vpH = keel::as<keel::u32>(m_viewportSize.y);
    const Vec2 logicalSize = m_viewportSize / keel::max(0.1f, m_pixelsPerDp);
    const Rect dirty(0.0f, 0.0f, logicalSize.x, logicalSize.y);

    altCanvas.SetDefaultFontStyle(m_theme.DefaultFontStyle());
    altCanvas.Begin(vpW, vpH, m_pixelsPerDp);
    altCanvas.PushClip(dirty);
    altCanvas.Clear(m_clearColor);
    RenderNodeRecursive(m_root, altCanvas, dirty, m_theme);

    auto invokeOv = [&](const detail::OverlayPass& pass) {
        const ICanvas::ScopedDefaultFont fontScope(&altCanvas, pass.defaultFontStyle);
        const bool transformed = !pass.space.IsIdentity();
        if (transformed) altCanvas.PushTransform(pass.space);
        const Transform2D* prevOv = m_spaceOverride;
        m_spaceOverride = &pass.space;
        pass.invoke(pass.ctx, altCanvas);
        m_spaceOverride = prevOv;
        if (transformed) altCanvas.PopTransform();
    };
    auto runLayer = [&](OverlayLayer layer) {
        for (const auto& pass : m_overlays.GetOverlayPasses()) {
            if (pass.layer != layer) continue;
            if (pass.clipRect.w > 0.0f && pass.clipRect.h > 0.0f) {
                if (!pass.clipRect.Intersects(dirty)) continue;
                altCanvas.PushClip(pass.clipRect);
                invokeOv(pass);
                altCanvas.PopClip();
            } else {
                invokeOv(pass);
            }
        }
    };

    runLayer(OverlayLayer::Panel);
    RenderModalsRecursive(m_root, altCanvas, dirty, m_theme);
    runLayer(OverlayLayer::Portal);
    runLayer(OverlayLayer::Popup);
    runLayer(OverlayLayer::Notification);
    if (m_lastEndFrameHasTooltip) {
        m_overlays.RenderTooltipOverlay(altCanvas, logicalSize, m_mousePos, m_theme);
    }
    if (m_lastEndFrameDebugBounds) {
        m_inspector.RenderDebugBounds(m_root, altCanvas, m_theme);
    }
    if (m_lastEndFrameInspectMode) {
        m_inspector.RenderInspectOverlay(m_root, altCanvas, logicalSize, m_mousePos, m_theme, m_hitTree);
    }
    altCanvas.PopClip();
    altCanvas.End();
}

void Context::BuildAutomationSnapshotJson(
    keel::String& outJson,
    const AutomationSnapshotOptions& opts,
    const AutomationHostSnapshotInfo& hostInfo
) const {
    outJson.clear();
    keel::json::Writer w(outJson);
    const Vec2 logicalSize = m_viewportSize / keel::max(0.1f, m_pixelsPerDp);
    const bool hasModal = m_overlays.HasCurrFrameModals() || m_overlays.GetPrevFrameModalId().IsValid();
    const Id focusedId = m_focus.GetFocusedId();

    struct AnomalyRec {
        keel::FixedString<24> kind{};
        keel::FixedString<24> nodeId{};
        keel::String detail{};
    };
    keel::Array<AnomalyRec> anomalies;

    w.begin_object();
    w.field("frameIndex", m_frameIndex);
    w.key("window");
    w.begin_object();
    w.field("title", hostInfo.title);
    w.field("logicalW", logicalSize.x);
    w.field("logicalH", logicalSize.y);
    w.field("physicalW", m_viewportSize.x);
    w.field("physicalH", m_viewportSize.y);
    w.field("dpiScale", m_displayScale);
    w.field("shellScale", hostInfo.shellScale);
    w.field("pixelsPerDp", m_pixelsPerDp);
    w.field("renderer", hostInfo.rendererName);
    w.field("gpuBackend", hostInfo.gpuBackendName.as_ref());
    w.field("gpu3d", hostInfo.gpu3dActive);
    w.field("vsync", hostInfo.vsyncEnabled);
    w.field("reactive", hostInfo.reactiveMode);
    w.field("gpuShaders", hostInfo.gpuShadersEnabled);
    w.field("telemetryHud", hostInfo.telemetryHudVisible);
    w.field("theme", hostInfo.themePresetName);
    w.field("darkMode", IsDarkMode());
    w.field("locale", hostInfo.localeName);
    w.end_object();

    w.key("metrics");
    w.begin_object();
    w.field("fps", hostInfo.fps);
    w.field("cpuMs", hostInfo.cpuMs);
    w.field("gpuMs", hostInfo.gpuMs);
    w.field("dirtyRects", keel::as<keel::u64>(m_damage.GetDirtyRects().size()));
    w.field("fullRepaint", m_damage.IsFullRepaint());
    w.end_object();

    keel::FixedString<24> focusHex;
    FormatHexId(focusedId, focusHex);
    w.field("focusedId", focusedId.IsValid() ? focusHex.as_ref() : keel::StringRef(""));
    w.field("hasModal", hasModal);
    w.field("hasPopup", m_overlays.GetOpenPopupId().IsValid());
    w.field("needsRepaint", NeedsRepaint());

    keel::u64 nodeCount = 0u;
    auto writeNode = [&](auto&& self, const detail::Node* n, keel::i32 depth,
                         const Rect& parentClip, const Transform2D& parentSpace,
                         keel::String& pathBuf) -> void {
        if (!n) return;
        ++nodeCount;
        const Transform2D space = detail::NodeSpace(n, parentSpace);
        const Rect rectDp = space.Apply(n->computedRect);
        const Rect rectPx(
            rectDp.x * m_pixelsPerDp,
            rectDp.y * m_pixelsPerDp,
            rectDp.w * m_pixelsPerDp,
            rectDp.h * m_pixelsPerDp
        );
        const Rect visClip = n->IsGlobalPortal()
            ? Rect(0.0f, 0.0f, logicalSize.x, logicalSize.y)
            : parentClip;
        const Rect clipped = rectDp.Intersect(visClip);
        const bool visible = (clipped.w > 0.0f && clipped.h > 0.0f);
        const bool occluded = hasModal && !n->IsGlobalPortal() &&
                              !m_focus.IsInsideModal(m_overlays.GetPrevFrameModalId(), n->id);

        const keel::usize savedPathLen = pathBuf.size();
        if (!pathBuf.empty()) pathBuf.push_back('/');
        pathBuf.append(n->GetTypeName());
        const AutomationWidgetMeta* meta = n->id.IsValid() ? m_automationMeta.get(n->id) : nullptr;
        const keel::StringRef label = !n->text.empty()
            ? n->text
            : (meta && !meta->label.empty() ? meta->label.as_ref() : keel::StringRef{});
        if (!label.empty()) {
            pathBuf.push_back('[');
            pathBuf.append(label);
            pathBuf.push_back(']');
        }

        if (opts.includeAnomalies) {
            keel::FixedString<24> nid;
            FormatHexId(n->id, nid);
            if (!IsFiniteRect(rectDp)) {
                anomalies.push_back(AnomalyRec{"non_finite_rect", nid, pathBuf.clone()});
            } else if (n->GetCategory() == detail::NodeCategory::Widget &&
                       n->type != detail::NodeType::Spacer &&
                       n->type != detail::NodeType::Separator &&
                       n->type != detail::NodeType::Custom &&
                       (rectDp.w <= 0.0f || rectDp.h <= 0.0f) &&
                       n->parent && n->parent->computedRect.w > 0.0f && n->parent->computedRect.h > 0.0f) {
                anomalies.push_back(AnomalyRec{"zero_size_widget", nid, pathBuf.clone()});
            } else if (n->type == detail::NodeType::Text &&
                       !n->text.empty() &&
                       rectDp.w > 0.0f &&
                       n->parent && !n->parent->IsScrollable() && n->parent->clipChildren &&
                       (rectDp.Right() > visClip.Right() + 2.0f || rectDp.Bottom() > visClip.Bottom() + 2.0f)) {
                anomalies.push_back(AnomalyRec{"clipped_overflow", nid, pathBuf.clone()});
            }
        }

        const bool filterOk =
            (!opts.filterId.IsValid() || n->id == opts.filterId) &&
            (opts.filterType.empty() || AsciiEqIcase(n->GetTypeName(), opts.filterType)) &&
            (opts.filterText.empty() || label == opts.filterText) &&
            (opts.filterTextContains.empty() || ContainsSubstr(label, opts.filterTextContains)) &&
            (opts.filterPathContains.empty() || ContainsSubstr(pathBuf.as_ref(), opts.filterPathContains));

        const bool emitSelf = filterOk && depth <= opts.maxDepth;
        if (emitSelf) {
            w.begin_object();
            keel::FixedString<24> idHex;
            FormatHexId(n->id, idHex);
            w.field("id", idHex.as_ref());
            w.field("type", n->GetTypeName());
            if (!opts.compact) {
                w.field("category", NodeCategoryName(n->GetCategory()));
                w.field("path", pathBuf.as_ref());
            }
            if (!label.empty()) w.field("text", label);

            w.key("rectDp");
            w.begin_array();
            w.float_value(rectDp.x); w.float_value(rectDp.y);
            w.float_value(rectDp.w); w.float_value(rectDp.h);
            w.end_array();

            if (!opts.compact) {
                w.key("rectPx");
                w.begin_array();
                w.float_value(rectPx.x); w.float_value(rectPx.y);
                w.float_value(rectPx.w); w.float_value(rectPx.h);
                w.end_array();
                w.key("clipDp");
                w.begin_array();
                w.float_value(visClip.x); w.float_value(visClip.y);
                w.float_value(visClip.w); w.float_value(visClip.h);
                w.end_array();
            }

            w.field("visible", visible);
            if (!opts.compact || n->disabled) w.field("enabled", !n->disabled);
            if (occluded) w.field("occluded", true);
            if (n->focused || (n->id.IsValid() && n->id == focusedId)) w.field("focused", true);
            if (n->checked) w.field("checked", true);
            if (!opts.compact && n->hovered) w.field("hovered", true);
            if (!opts.compact && n->pressed) w.field("pressed", true);
            if (!opts.compact && n->active) w.field("active", true);

            if (n->scroll) {
                w.key("scroll");
                w.begin_object();
                w.field("x", n->scroll->offset.x);
                w.field("y", n->scroll->offset.y);
                w.field("contentW", n->scroll->contentSize.x);
                w.field("contentH", n->scroll->contentSize.y);
                w.end_object();
            }

            if (meta && meta->kind != AutomationValueKind::None) {
                w.key("value");
                w.begin_object();
                w.field("kind", ValueKindName(meta->kind));
                switch (meta->kind) {
                    case AutomationValueKind::Bool:
                        w.field("val", meta->boolVal);
                        break;
                    case AutomationValueKind::Int:
                        w.field("val", meta->intVal);
                        w.field("min", meta->minVal);
                        w.field("max", meta->maxVal);
                        break;
                    case AutomationValueKind::Float:
                        w.field("val", meta->numVal);
                        w.field("min", meta->minVal);
                        w.field("max", meta->maxVal);
                        break;
                    case AutomationValueKind::Text:
                        w.field("val", meta->textVal.as_ref());
                        break;
                    case AutomationValueKind::None:
                        break;
                }
                if (!meta->extraInfo.empty()) w.field("extra", meta->extraInfo.as_ref());
                w.end_object();
            } else if (meta && !meta->extraInfo.empty()) {
                w.field("extra", meta->extraInfo.as_ref());
            }

            if (n->firstChild && depth < opts.maxDepth) {
                w.key("children");
                w.begin_array();
                const Rect childClip = n->clipChildren
                    ? detail::GetNodeContentClipRect(n, m_theme).Intersect(visClip)
                    : visClip;
                for (const detail::Node* ch = n->firstChild; ch != nullptr; ch = ch->nextSibling) {
                    self(self, ch, depth + 1, childClip, space, pathBuf);
                }
                w.end_array();
            }
            w.end_object();
        } else if (n->firstChild && depth < opts.maxDepth) {
            const Rect childClip = n->clipChildren
                ? detail::GetNodeContentClipRect(n, m_theme).Intersect(visClip)
                : visClip;
            for (const detail::Node* ch = n->firstChild; ch != nullptr; ch = ch->nextSibling) {
                self(self, ch, depth + 1, childClip, space, pathBuf);
            }
        }

        pathBuf.resize(savedPathLen);
    };

    const bool hasAnyFilter =
        opts.filterId.IsValid() || !opts.filterType.empty() || !opts.filterText.empty() ||
        !opts.filterTextContains.empty() || !opts.filterPathContains.empty();

    keel::String pathBuf;
    const Rect rootClip(0.0f, 0.0f, logicalSize.x, logicalSize.y);
    if (hasAnyFilter) {
        w.key("matches");
        w.begin_array();
        if (m_root) writeNode(writeNode, m_root, 0, rootClip, Transform2D{}, pathBuf);
        w.end_array();
    } else {
        w.key("root");
        if (m_root) writeNode(writeNode, m_root, 0, rootClip, Transform2D{}, pathBuf);
        else w.null_value();
    }

    w.field("nodeCount", nodeCount);
    w.key("anomalies");
    w.begin_array();
    for (keel::usize i = 0u; i < anomalies.size() && i < 64u; ++i) {
        w.begin_object();
        w.field("kind", anomalies[i].kind.as_ref());
        w.field("id", anomalies[i].nodeId.as_ref());
        w.field("path", anomalies[i].detail.as_ref());
        w.end_object();
    }
    w.end_array();
    w.end_object();
    w.finish();
}

void Context::QueryAutomationNodes(
    const AutomationSelector& selector,
    keel::Array<AutomationNodeHit>& outHits
) const {
    outHits.clear();
    if (!m_root) return;
    const Vec2 logicalSize = m_viewportSize / keel::max(0.1f, m_pixelsPerDp);
    const Rect rootClip(0.0f, 0.0f, logicalSize.x, logicalSize.y);
    const bool hasModal = m_overlays.HasCurrFrameModals() || m_overlays.GetPrevFrameModalId().IsValid();
    const Id focusedId = m_focus.GetFocusedId();

    keel::String pathBuf;
    auto walk = [&](auto&& self, const detail::Node* n, const Rect& parentClip,
                    const Transform2D& parentSpace, Id scrollId) -> void {
        if (!n) return;
        const Transform2D space = detail::NodeSpace(n, parentSpace);
        const Rect rectDp = space.Apply(n->computedRect);
        const Rect visClip = n->IsGlobalPortal() ? rootClip : parentClip;
        const Rect clipped = rectDp.Intersect(visClip);
        const bool visible = (clipped.w > 0.0f && clipped.h > 0.0f);
        const bool occluded = hasModal && !n->IsGlobalPortal() &&
                              !m_focus.IsInsideModal(m_overlays.GetPrevFrameModalId(), n->id);

        const keel::usize savedLen = pathBuf.size();
        if (!pathBuf.empty()) pathBuf.push_back('/');
        pathBuf.append(n->GetTypeName());
        const AutomationWidgetMeta* meta = n->id.IsValid() ? m_automationMeta.get(n->id) : nullptr;
        const keel::StringRef metaLabel = (meta && !meta->label.empty()) ? meta->label.as_ref() : keel::StringRef{};
        const keel::StringRef label = !metaLabel.empty() ? metaLabel : n->text;
        if (!label.empty()) {
            pathBuf.push_back('[');
            pathBuf.append(label);
            pathBuf.push_back(']');
        }

        const bool isFocused = n->focused || (n->id.IsValid() && n->id == focusedId);
        const bool textMatches = selector.text.empty() || n->text == selector.text || metaLabel == selector.text;
        const bool textContainsMatches = selector.textContains.empty() ||
                                         ContainsSubstr(n->text, selector.textContains) ||
                                         ContainsSubstr(metaLabel, selector.textContains);
        const bool match =
            (!selector.id.IsValid() || n->id == selector.id) &&
            (selector.type.empty() || AsciiEqIcase(n->GetTypeName(), selector.type)) &&
            textMatches &&
            textContainsMatches &&
            (selector.pathContains.empty() || ContainsSubstr(pathBuf.as_ref(), selector.pathContains)) &&
            (!selector.requireVisible || visible) &&
            (!selector.requireEnabled || !n->disabled) &&
            (!selector.hasCheckedFilter || n->checked == selector.checkedValue) &&
            (!selector.hasFocusedFilter || isFocused == selector.focusedValue);

        if (match && n->id.IsValid()) {
            AutomationNodeHit hit{};
            hit.id = n->id;
            hit.parentScrollId = scrollId;
            hit.rectDp = rectDp;
            hit.clipDp = visClip;
            hit.rectPx = Rect(
                rectDp.x * m_pixelsPerDp,
                rectDp.y * m_pixelsPerDp,
                rectDp.w * m_pixelsPerDp,
                rectDp.h * m_pixelsPerDp
            );
            hit.visible = visible;
            hit.enabled = !n->disabled;
            hit.occluded = occluded;
            hit.focused = isFocused;
            hit.checked = n->checked;
            hit.isScrollable = n->IsScrollable();
            if (n->scroll) {
                hit.scrollOffset = n->scroll->offset;
                hit.scrollContentSize = n->scroll->contentSize;
            }
            hit.typeName.assign(n->GetTypeName());
            hit.path = pathBuf.clone();
            hit.text.assign(label);
            outHits.push_back(keel::move(hit));
        }

        const Id nextScrollId = n->IsScrollable() ? n->id : scrollId;
        const Rect childClip = n->clipChildren
            ? detail::GetNodeContentClipRect(n, m_theme).Intersect(visClip)
            : visClip;
        for (const detail::Node* ch = n->firstChild; ch != nullptr; ch = ch->nextSibling) {
            self(self, ch, childClip, space, nextScrollId);
        }
        pathBuf.resize(savedLen);
    };

    walk(walk, m_root, rootClip, Transform2D{}, Id::Null());
}

bool Context::ScrollContainerToReveal(Id scrollId, Rect targetRectDp) noexcept {
    if (!m_root || !scrollId.IsValid()) return false;
    detail::Node* found = nullptr;
    auto findNode = [&](auto&& self, detail::Node* n) noexcept -> void {
        if (!n || found) return;
        if (n->id == scrollId) {
            found = n;
            return;
        }
        for (detail::Node* ch = n->firstChild; ch != nullptr; ch = ch->nextSibling) {
            self(self, ch);
        }
    };
    findNode(findNode, m_root);
    if (!found || !found->scroll) return false;

    const Rect vp = detail::GetNodeContentClipRect(found, m_theme);
    auto* scrollState = m_stateStore.FindMutable<detail::ScrollState>(scrollId, m_frameIndex, m_currentTimeSec);
    Vec2 nextOff = scrollState ? scrollState->offset : found->scroll->offset;
    bool moved = false;
    if (targetRectDp.y < vp.y) {
        nextOff.y = keel::max(0.0f, nextOff.y - (vp.y - targetRectDp.y + 8.0f));
        moved = true;
    } else if (targetRectDp.Bottom() > vp.Bottom()) {
        nextOff.y += (targetRectDp.Bottom() - vp.Bottom() + 8.0f);
        moved = true;
    }
    if (targetRectDp.x < vp.x) {
        nextOff.x = keel::max(0.0f, nextOff.x - (vp.x - targetRectDp.x + 8.0f));
        moved = true;
    } else if (targetRectDp.Right() > vp.Right()) {
        nextOff.x += (targetRectDp.Right() - vp.Right() + 8.0f);
        moved = true;
    }
    const keel::f32 maxX = keel::max(0.0f, found->scroll->contentSize.x - vp.w);
    const keel::f32 maxY = keel::max(0.0f, found->scroll->contentSize.y - vp.h);
    nextOff.x = keel::clamp(nextOff.x, 0.0f, maxX);
    nextOff.y = keel::clamp(nextOff.y, 0.0f, maxY);
    if (scrollState) scrollState->offset = nextOff;
    found->scroll->offset = nextOff;
    RequestRepaint(2);
    InvalidateAll();
    return moved;
}

// ============================================================================
// GuiAutomationEngine
// ============================================================================

GuiAutomationEngine::GuiAutomationEngine(MainWindow& window) noexcept
    : m_window(window) {}

void GuiAutomationEngine::EnqueueRpc(keel::String requestJson, ResponseFn onResponse) {
    {
        keel::LockGuard<keel::Mutex> lk(m_mu);
        m_queue.push_back(QueuedRequest{keel::move(requestJson), keel::move(onResponse)});
    }
    m_window.WakeUp();
}

keel::String GuiAutomationEngine::ExecuteRpcBlocking(keel::StringRef requestJson, keel::u32 timeoutMs) {
    keel::Mutex doneMu;
    bool done = false;
    keel::String resp;

    EnqueueRpc(keel::String::from(requestJson), [&](keel::String r) {
        keel::LockGuard<keel::Mutex> lk(doneMu);
        resp = keel::move(r);
        done = true;
    });

    const keel::u64 startNs = keel::monotonic_ns();
    const keel::u64 limitNs = keel::as<keel::u64>(timeoutMs) * 1000000ULL;
    for (;;) {
        {
            keel::LockGuard<keel::Mutex> lk(doneMu);
            if (done) return resp;
        }
        if (keel::monotonic_ns() - startNs >= limitNs) {
            keel::String err;
            RemoteRpcSession::FormatErrorLine("null", -32000, "UI thread RPC timeout", err);
            return err;
        }
        keel::sleep_ms(1u);
    }
}

keel::String GuiAutomationEngine::ExecuteRpcOnUiThread(keel::StringRef requestJson) {
    keel::String out;
    DispatchSingleCommand(requestJson, out, false);
    return out;
}

void GuiAutomationEngine::DrainQueuedOnUiThread() {
    keel::Array<QueuedRequest> batch;
    {
        keel::LockGuard<keel::Mutex> lk(m_mu);
        if (m_queue.empty()) return;
        batch = keel::move(m_queue);
        m_queue.clear();
    }
    for (keel::usize i = 0u; i < batch.size(); ++i) {
        keel::String resp;
        DispatchSingleCommand(batch[i].json.as_ref(), resp, true);
        if (batch[i].onResponse) {
            batch[i].onResponse(keel::move(resp));
        }
    }
}

bool GuiAutomationEngine::PrepareFrameCapture() noexcept {
    return m_captureNextFrame;
}

void GuiAutomationEngine::OnFrameEnded(Context&, ICanvas&) {
    if (m_inReplay) return;
    m_captureNextFrame = false;
}

bool GuiAutomationEngine::HasPendingFrameWork() const noexcept {
    keel::LockGuard<keel::Mutex> lk(m_mu);
    return !m_queue.empty() || m_captureNextFrame;
}

AutomationHostSnapshotInfo GuiAutomationEngine::GatherHostInfo() const {
    AutomationHostSnapshotInfo info{};
    info.title = m_window.GetTitle();
    info.shellScale = m_window.GetShellScale();
    info.vsyncEnabled = m_window.IsVsyncEnabled();
    info.reactiveMode = m_window.IsReactiveMode();
    info.gpuShadersEnabled = m_window.IsGpuShadersEnabled();
    info.telemetryHudVisible = m_window.IsTelemetryHudVisible();
    info.fps = m_window.GetMetrics().GetFps();
    info.cpuMs = m_window.GetMetrics().GetCpuTimeMs();
    info.gpuMs = m_window.GetMetrics().GetGpuTimeMs();
    info.localeName = m_window.GetLocale().tag.as_ref();
    info.themePresetName = m_window.IsShellLightMode() ? "Light" : "Dark";
    if (const auto* win = m_window.GetPlatformWindow()) {
        PlatformDiagnostics diag{};
        win->QueryPlatformDiagnostics(diag);
        info.gpu3dActive = diag.gpu3dActive;
        info.rendererName = m_window.GetCanvas().GetBackendName();
        info.gpuBackendName.assign(diag.gpuBackendName.empty() ? info.rendererName : diag.gpuBackendName.as_ref());
    } else {
        info.rendererName = m_window.GetCanvas().GetBackendName();
        info.gpuBackendName.assign(info.rendererName);
    }
    return info;
}

void GuiAutomationEngine::StepUiFrames(keel::u32 count) {
    for (keel::u32 i = 0u; i < count; ++i) {
        m_window.GetUi().RequestRepaint(1);
        m_window.StepRenderFrameNow();
    }
}

bool GuiAutomationEngine::CaptureWindowRgba(
    keel::Array<keel::u32>& outRgba,
    keel::u32& outW,
    keel::u32& outH
) {
    return m_window.ReadFramebufferRgba(outRgba, outW, outH);
}

bool GuiAutomationEngine::CaptureWindowPng(
    keel::Array<keel::u8>& outPng,
    keel::u32& outW,
    keel::u32& outH
) {
    keel::Array<keel::u32> rgba;
    if (!CaptureWindowRgba(rgba, outW, outH)) return false;
    return AutomationEncodePng(rgba.as_ref(), outW, outH, outPng);
}

GpuSwCompareResult GuiAutomationEngine::CompareActiveWithSw(
    keel::u32 threshold,
    keel::Optional<keel::Array<keel::u8>&> outDiffPng
) {
    GpuSwCompareResult res{};
    res.threshold = threshold;
    ICanvas& active = m_window.GetCanvas();
    if (active.QueryCpuSurface() != nullptr) {
        res.alreadySw = true;
        res.supported = true;
        keel::Array<keel::u32> px;
        if (CaptureWindowRgba(px, res.width, res.height)) {
            res.totalPixels = keel::as<keel::u64>(res.width) * keel::as<keel::u64>(res.height);
        }
        return res;
    }

    keel::Array<keel::u32> gpuRgba;
    if (!CaptureWindowRgba(gpuRgba, res.width, res.height) || res.width == 0u || res.height == 0u) {
        return res;
    }

    auto swCanvas = CreateVectorCanvas(true);
    if (!swCanvas || !swCanvas->QueryCpuSurface()) {
        return res;
    }
    const keel::usize n = keel::as<keel::usize>(res.width) * keel::as<keel::usize>(res.height);
    keel::Array<keel::u32> swTarget;
    swTarget.resize(n, 0u);
    swCanvas->QueryCpuSurface()->SetTarget(swTarget.data(), res.width, res.height, res.width);

    m_inReplay = true;
    m_window.GetUi().ReplayCurrentFrameToCanvas(*swCanvas);
    m_inReplay = false;

    keel::Array<keel::u32> swRgba;
    swRgba.resize(n, 0u);
    if (!swCanvas->ReadPixelsRgba(0u, 0u, res.width, res.height, swRgba.as_mut_ref())) {
        return res;
    }

    res.supported = true;
    res.totalPixels = keel::as<keel::u64>(n);
    keel::u64 sumAbs = 0u;
    keel::Array<keel::u32> diffImg;
    if (outDiffPng) diffImg.resize(n, 0xFF000000u);

    for (keel::usize i = 0u; i < n; ++i) {
        const keel::u32 a = gpuRgba[i];
        const keel::u32 b = swRgba[i];
        keel::u32 pxMax = 0u;
        for (keel::u32 ch = 0u; ch < 4u; ++ch) {
            const keel::u32 va = (a >> (ch * 8u)) & 0xFFu;
            const keel::u32 vb = (b >> (ch * 8u)) & 0xFFu;
            const keel::u32 d = (va > vb) ? (va - vb) : (vb - va);
            sumAbs += d;
            if (d > pxMax) pxMax = d;
        }
        if (pxMax > res.maxChannelDiff) res.maxChannelDiff = pxMax;
        if (pxMax > threshold) ++res.diffPixels;
        if (outDiffPng) {
            const keel::u32 heat = keel::min<keel::u32>(255u, pxMax * 4u);
            diffImg[i] = (pxMax > threshold)
                ? (0xFF000000u | (0u << 16u) | ((255u - heat) << 8u) | heat)
                : (0xFF000000u | ((a & 0xFFu) >> 2u) | (((a >> 8u) & 0xFFu) >> 2u << 8u) | (((a >> 16u) & 0xFFu) >> 2u << 16u));
        }
    }
    res.diffPercent = (res.totalPixels > 0u)
        ? (keel::as<keel::f64>(res.diffPixels) * 100.0 / keel::as<keel::f64>(res.totalPixels))
        : 0.0;
    res.meanAbsDiff = (res.totalPixels > 0u)
        ? (keel::as<keel::f64>(sumAbs) / keel::as<keel::f64>(res.totalPixels * 4u))
        : 0.0;

    if (outDiffPng) {
        keel::discard(AutomationEncodePng(diffImg.as_ref(), res.width, res.height, *outDiffPng));
    }
    return res;
}

void GuiAutomationEngine::DispatchSingleCommand(
    keel::StringRef reqJson,
    keel::String& outResponseJson,
    bool
) {
    auto parsed = keel::json::parse_value(reqJson);
    if (parsed.is_err() || !parsed.value().is_object()) {
        RemoteRpcSession::FormatErrorLine("null", -32700, "Invalid JSON-RPC request", outResponseJson);
        return;
    }
    const keel::json::Value& root = parsed.value();
    const keel::String idRaw = ExtractIdRawJson(root);
    const auto* methodVal = root.find("method");
    if (!methodVal || !methodVal->is_string()) {
        RemoteRpcSession::FormatErrorLine(idRaw.as_ref(), -32600, "Missing string 'method'", outResponseJson);
        return;
    }
    const keel::StringRef method = methodVal->str_or();
    const keel::json::Value* params = root.find("params");

    if (method == "ui.snapshot") {
        HandleUiSnapshot(idRaw.as_ref(), params, outResponseJson);
    } else if (method == "ui.query") {
        HandleUiQuery(idRaw.as_ref(), params, outResponseJson);
    } else if (method == "ui.screenshot") {
        HandleUiScreenshot(idRaw.as_ref(), params, outResponseJson);
    } else if (method == "gpu.compare_sw") {
        HandleGpuCompareSw(idRaw.as_ref(), params, outResponseJson);
    } else if (method.starts_with("input.")) {
        HandleInput(idRaw.as_ref(), method, params, outResponseJson);
    } else if (method.starts_with("action.")) {
        HandleAction(idRaw.as_ref(), method, params, outResponseJson);
    } else if (method.starts_with("app.")) {
        HandleApp(idRaw.as_ref(), method, params, outResponseJson);
    } else {
        RemoteRpcSession::FormatErrorLine(idRaw.as_ref(), -32601, "Unknown automation method", outResponseJson);
    }
}

void GuiAutomationEngine::HandleUiSnapshot(keel::StringRef idRaw, const void* paramsPtr, keel::String& out) {
    const auto* p = static_cast<const keel::json::Value*>(paramsPtr);
    AutomationSnapshotOptions opts{};
    if (p && p->is_object()) {
        if (const auto* v = p->find("compact")) opts.compact = v->bool_or(true);
        if (const auto* v = p->find("includeAnomalies")) opts.includeAnomalies = v->bool_or(true);
        if (const auto* v = p->find("maxDepth")) opts.maxDepth = v->i32_or(64);
        if (const auto* v = p->find("type")) opts.filterType = v->str_or();
        if (const auto* v = p->find("text")) opts.filterText = v->str_or();
        if (const auto* v = p->find("text_contains")) opts.filterTextContains = v->str_or();
        if (const auto* v = p->find("path_contains")) opts.filterPathContains = v->str_or();
        if (const auto* v = p->find("id")) {
            if (v->is_string()) keel::discard(ParseHexId(v->str_or(), opts.filterId));
            else if (v->is_uint()) opts.filterId = Id(v->u64_or());
        }
    }
    m_captureNextFrame = true;
    StepUiFrames(1u);
    keel::String resultJson;
    m_window.GetUi().BuildAutomationSnapshotJson(resultJson, opts, GatherHostInfo());
    RemoteRpcSession::FormatResultLine(idRaw, resultJson.as_ref(), out);
}

void Context::QueryAutomationAnomaliesJson(keel::String& outJson) const {
    outJson.clear();
    keel::json::Writer w(outJson);
    const Vec2 logicalSize = m_viewportSize / keel::max(0.1f, m_pixelsPerDp);
    const Rect rootClip(0.0f, 0.0f, logicalSize.x, logicalSize.y);

    struct AnomalyEntry {
        keel::FixedString<24> kind{};
        keel::FixedString<24> nodeId{};
        keel::FixedString<32> typeName{};
        keel::String path{};
        Rect rectDp{};
    };
    keel::Array<AnomalyEntry> list;

    if (m_root) {
        keel::String pathBuf;
        auto walk = [&](auto&& self, const detail::Node* n, const Rect& parentClip,
                        const Transform2D& parentSpace) -> void {
            if (!n) return;
            const Transform2D space = detail::NodeSpace(n, parentSpace);
            const Rect rectDp = space.Apply(n->computedRect);
            const Rect visClip = n->IsGlobalPortal() ? rootClip : parentClip;

            const keel::usize savedLen = pathBuf.size();
            if (!pathBuf.empty()) pathBuf.push_back('/');
            pathBuf.append(n->GetTypeName());
            const AutomationWidgetMeta* meta = n->id.IsValid() ? m_automationMeta.get(n->id) : nullptr;
            const keel::StringRef label = !n->text.empty()
                ? n->text
                : (meta && !meta->label.empty() ? meta->label.as_ref() : keel::StringRef{});
            if (!label.empty()) {
                pathBuf.push_back('[');
                pathBuf.append(label);
                pathBuf.push_back(']');
            }

            keel::FixedString<24> nid;
            FormatHexId(n->id, nid);
            if (!IsFiniteRect(rectDp)) {
                list.push_back(AnomalyEntry{"non_finite_rect", nid, n->GetTypeName(), pathBuf.clone(), rectDp});
            } else if (n->GetCategory() == detail::NodeCategory::Widget &&
                       n->type != detail::NodeType::Spacer &&
                       n->type != detail::NodeType::Separator &&
                       n->type != detail::NodeType::Custom &&
                       (rectDp.w <= 0.0f || rectDp.h <= 0.0f) &&
                       n->parent && n->parent->computedRect.w > 0.0f && n->parent->computedRect.h > 0.0f) {
                list.push_back(AnomalyEntry{"zero_size_widget", nid, n->GetTypeName(), pathBuf.clone(), rectDp});
            } else if (n->type == detail::NodeType::Text &&
                       !n->text.empty() &&
                       rectDp.w > 0.0f &&
                       n->parent && !n->parent->IsScrollable() && n->parent->clipChildren &&
                       (rectDp.Right() > visClip.Right() + 2.0f || rectDp.Bottom() > visClip.Bottom() + 2.0f)) {
                list.push_back(AnomalyEntry{"clipped_overflow", nid, n->GetTypeName(), pathBuf.clone(), rectDp});
            }

            const Rect childClip = n->clipChildren
                ? detail::GetNodeContentClipRect(n, m_theme).Intersect(visClip)
                : visClip;
            // Check sibling overlap among direct visible widgets inside Row/Column.
            if (n->type == detail::NodeType::Row || n->type == detail::NodeType::Column) {
                for (const detail::Node* a = n->firstChild; a != nullptr; a = a->nextSibling) {
                    if (a->IsGlobalPortal() || a->GetCategory() != detail::NodeCategory::Widget) continue;
                    if (a->type == detail::NodeType::Spacer || a->type == detail::NodeType::Separator) continue;
                    const Rect ra = detail::NodeSpace(a, space).Apply(a->computedRect);
                    if (ra.w <= 0.0f || ra.h <= 0.0f || !IsFiniteRect(ra)) continue;
                    for (const detail::Node* b = a->nextSibling; b != nullptr; b = b->nextSibling) {
                        if (b->IsGlobalPortal() || b->GetCategory() != detail::NodeCategory::Widget) continue;
                        if (b->type == detail::NodeType::Spacer || b->type == detail::NodeType::Separator) continue;
                        const Rect rb = detail::NodeSpace(b, space).Apply(b->computedRect);
                        if (rb.w <= 0.0f || rb.h <= 0.0f || !IsFiniteRect(rb)) continue;
                        const Rect inter = ra.Intersect(rb);
                        if (inter.w > 2.0f && inter.h > 2.0f) {
                            keel::FixedString<24> aid;
                            FormatHexId(a->id, aid);
                            list.push_back(AnomalyEntry{"sibling_overlap", aid, a->GetTypeName(), pathBuf.clone(), inter});
                        }
                    }
                }
            }

            for (const detail::Node* ch = n->firstChild; ch != nullptr; ch = ch->nextSibling) {
                self(self, ch, childClip, space);
            }
            pathBuf.resize(savedLen);
        };
        walk(walk, m_root, rootClip, Transform2D{});
    }

    w.begin_object();
    w.field("count", keel::as<keel::u64>(list.size()));
    w.key("anomalies");
    w.begin_array();
    for (keel::usize i = 0u; i < list.size(); ++i) {
        w.begin_object();
        w.field("kind", list[i].kind.as_ref());
        w.field("id", list[i].nodeId.as_ref());
        w.field("type", list[i].typeName.as_ref());
        w.field("path", list[i].path.as_ref());
        w.key("rectDp");
        w.begin_array();
        w.float_value(list[i].rectDp.x);
        w.float_value(list[i].rectDp.y);
        w.float_value(list[i].rectDp.w);
        w.float_value(list[i].rectDp.h);
        w.end_array();
        w.end_object();
    }
    w.end_array();
    w.end_object();
    w.finish();
}

void GuiAutomationEngine::HandleUiQuery(keel::StringRef idRaw, const void* paramsPtr, keel::String& out) {
    const auto* p = static_cast<const keel::json::Value*>(paramsPtr);
    if (p && p->is_object() && p->find("anomalies") && p->find("anomalies")->bool_or(false)) {
        m_captureNextFrame = true;
        StepUiFrames(1u);
        keel::String res;
        m_window.GetUi().QueryAutomationAnomaliesJson(res);
        RemoteRpcSession::FormatResultLine(idRaw, res.as_ref(), out);
        return;
    }
    AutomationSelector sel{};
    ParseSelectorFromJson(p, sel);
    m_captureNextFrame = true;
    StepUiFrames(1u);
    keel::Array<AutomationNodeHit> hits;
    m_window.GetUi().QueryAutomationNodes(sel, hits);
    keel::String res;
    keel::json::Writer w(res);
    w.begin_object();
    w.field("count", keel::as<keel::u64>(hits.size()));
    w.key("nodes");
    w.begin_array();
    for (keel::usize i = 0u; i < hits.size(); ++i) {
        WriteNodeHitJson(w, hits[i]);
    }
    w.end_array();
    w.end_object();
    w.finish();
    RemoteRpcSession::FormatResultLine(idRaw, res.as_ref(), out);
}

void GuiAutomationEngine::HandleUiScreenshot(keel::StringRef idRaw, const void*, keel::String& out) {
    StepUiFrames(1u);
    keel::Array<keel::u8> png;
    keel::u32 width = 0u;
    keel::u32 height = 0u;
    if (!CaptureWindowPng(png, width, height)) {
        RemoteRpcSession::FormatErrorLine(idRaw, -32002, "Screenshot readback/PNG encoding unavailable", out);
        return;
    }
    const keel::u32 crc = AutomationCrc32(keel::ByteRef(png.data(), png.size()));
    keel::String b64;
    AutomationBase64Encode(keel::ByteRef(png.data(), png.size()), b64);
    keel::String res;
    keel::json::Writer w(res);
    w.begin_object();
    w.field("width", width);
    w.field("height", height);
    w.field("byteSize", keel::as<keel::u64>(png.size()));
    w.field("crc32", crc);
    w.field("format", "png");
    w.field("pngBase64", b64.as_ref());
    w.end_object();
    w.finish();
    RemoteRpcSession::FormatResultLine(idRaw, res.as_ref(), out);
}

void GuiAutomationEngine::HandleGpuCompareSw(keel::StringRef idRaw, const void* paramsPtr, keel::String& out) {
    const auto* p = static_cast<const keel::json::Value*>(paramsPtr);
    const keel::u32 threshold = (p && p->is_object()) ? p->find("threshold") ? p->find("threshold")->u32_or(4u) : 4u : 4u;
    const bool includeDiffPng = (p && p->is_object() && p->find("includeDiffPng")) ? p->find("includeDiffPng")->bool_or(false) : false;

    StepUiFrames(1u);
    keel::Array<keel::u8> diffPng;
    const GpuSwCompareResult cmp = CompareActiveWithSw(
        threshold,
        includeDiffPng ? keel::Optional<keel::Array<keel::u8>&>(diffPng) : keel::kNullOpt
    );

    keel::String res;
    keel::json::Writer w(res);
    w.begin_object();
    w.field("supported", cmp.supported);
    w.field("alreadySw", cmp.alreadySw);
    w.field("width", cmp.width);
    w.field("height", cmp.height);
    w.field("threshold", cmp.threshold);
    w.field("totalPixels", cmp.totalPixels);
    w.field("diffPixels", cmp.diffPixels);
    w.field("diffPercent", cmp.diffPercent);
    w.field("maxChannelDiff", cmp.maxChannelDiff);
    w.field("meanAbsDiff", cmp.meanAbsDiff);
    if (includeDiffPng && !diffPng.empty()) {
        keel::String b64;
        AutomationBase64Encode(keel::ByteRef(diffPng.data(), diffPng.size()), b64);
        w.field("diffPngBase64", b64.as_ref());
    }
    w.end_object();
    w.finish();
    RemoteRpcSession::FormatResultLine(idRaw, res.as_ref(), out);
}

void GuiAutomationEngine::HandleInput(
    keel::StringRef idRaw,
    keel::StringRef method,
    const void* paramsPtr,
    keel::String& out
) {
    const auto* p = static_cast<const keel::json::Value*>(paramsPtr);
    Context& ui = m_window.GetUi();
    const keel::f32 scale = keel::max(0.1f, ui.GetPixelsPerDp());
    auto getBtn = [&]() -> MouseButton {
        if (p && p->is_object()) {
            if (const auto* bv = p->find("button")) {
                const keel::StringRef bs = bv->str_or("left");
                if (AsciiEqIcase(bs, "right")) return MouseButton::Right;
                if (AsciiEqIcase(bs, "middle")) return MouseButton::Middle;
            }
        }
        return MouseButton::Left;
    };
    auto toPx = [&](keel::f32 x, keel::f32 y, bool isPx) -> Vec2 {
        return isPx ? Vec2{x, y} : Vec2{x * scale, y * scale};
    };

    if (method == "input.mouse_move" && p && p->is_object()) {
        const bool isPx = p->find("px") ? p->find("px")->bool_or(false) : false;
        const keel::f32 x = p->find("x") ? p->find("x")->f32_or(0.0f) : 0.0f;
        const keel::f32 y = p->find("y") ? p->find("y")->f32_or(0.0f) : 0.0f;
        ui.OnMouseMove(toPx(x, y, isPx));
        StepUiFrames(1u);
    } else if (method == "input.mouse_down") {
        ui.OnMouseDown(getBtn());
        StepUiFrames(1u);
    } else if (method == "input.mouse_up") {
        ui.OnMouseUp(getBtn());
        StepUiFrames(1u);
    } else if (method == "input.click" && p && p->is_object()) {
        const bool isPx = p->find("px") ? p->find("px")->bool_or(false) : false;
        if (p->find("x") && p->find("y")) {
            ui.OnMouseMove(toPx(p->find("x")->f32_or(0.0f), p->find("y")->f32_or(0.0f), isPx));
            StepUiFrames(1u);
        }
        const MouseButton btn = getBtn();
        const keel::u32 count = p->find("count") ? keel::clamp(p->find("count")->u32_or(1u), 1u, 3u) : 1u;
        for (keel::u32 i = 0u; i < count; ++i) {
            ui.OnMouseDown(btn);
            StepUiFrames(1u);
            ui.OnMouseUp(btn);
            StepUiFrames(1u);
        }
    } else if (method == "input.drag" && p && p->is_object()) {
        const bool isPx = p->find("px") ? p->find("px")->bool_or(false) : false;
        const Vec2 a = toPx(p->find("x0") ? p->find("x0")->f32_or(0.0f) : 0.0f,
                            p->find("y0") ? p->find("y0")->f32_or(0.0f) : 0.0f, isPx);
        const Vec2 b = toPx(p->find("x1") ? p->find("x1")->f32_or(0.0f) : 0.0f,
                            p->find("y1") ? p->find("y1")->f32_or(0.0f) : 0.0f, isPx);
        const keel::u32 steps = p->find("steps") ? keel::clamp(p->find("steps")->u32_or(6u), 1u, 60u) : 6u;
        ui.OnMouseMove(a);
        StepUiFrames(1u);
        ui.OnMouseDown(getBtn());
        StepUiFrames(1u);
        for (keel::u32 s = 1u; s <= steps; ++s) {
            const keel::f32 t = keel::as<keel::f32>(s) / keel::as<keel::f32>(steps);
            ui.OnMouseMove(Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
            StepUiFrames(1u);
        }
        ui.OnMouseUp(getBtn());
        StepUiFrames(1u);
    } else if (method == "input.wheel" && p && p->is_object()) {
        ui.OnMouseWheel(
            p->find("dx") ? p->find("dx")->f32_or(0.0f) : 0.0f,
            p->find("dy") ? p->find("dy")->f32_or(0.0f) : 0.0f
        );
        StepUiFrames(2u);
    } else if (method == "input.key" && p && p->is_object()) {
        const keel::StringRef keyName = p->find("key") ? p->find("key")->str_or() : keel::StringRef{};
        const Key key = ParseKeyName(keyName);
        if (key == Key::None) {
            RemoteRpcSession::FormatErrorLine(idRaw, -32602, "Unknown key name", out);
            return;
        }
        KeyModifiers mods{};
        if (const auto* v = p->find("ctrl")) mods.ctrl = v->bool_or(false);
        if (const auto* v = p->find("shift")) mods.shift = v->bool_or(false);
        if (const auto* v = p->find("alt")) mods.alt = v->bool_or(false);
        if (const auto* v = p->find("super")) mods.super = v->bool_or(false);
        const keel::StringRef mode = p->find("action") ? p->find("action")->str_or("press") : "press";
        if (mode == "down" || mode == "press") {
            ui.OnKeyDown(key, mods);
            StepUiFrames(1u);
        }
        if (mode == "up" || mode == "press") {
            ui.OnKeyUp(key, mods);
            StepUiFrames(1u);
        }
    } else if (method == "input.text" && p && p->is_object()) {
        const keel::StringRef text = p->find("text") ? p->find("text")->str_or() : keel::StringRef{};
        ui.OnTextInput(text);
        StepUiFrames(2u);
    } else {
        RemoteRpcSession::FormatErrorLine(idRaw, -32601, "Unknown input method or missing params", out);
        return;
    }

    RemoteRpcSession::FormatResultLine(idRaw, "{\"ok\":true}", out);
}

void GuiAutomationEngine::HandleAction(
    keel::StringRef idRaw,
    keel::StringRef method,
    const void* paramsPtr,
    keel::String& out
) {
    const auto* p = static_cast<const keel::json::Value*>(paramsPtr);
    if (!p || !p->is_object()) {
        RemoteRpcSession::FormatErrorLine(idRaw, -32602, "Missing params object", out);
        return;
    }
    Context& ui = m_window.GetUi();
    AutomationSelector sel{};
    const auto* selObj = p->find("selector");
    ParseSelectorFromJson(selObj ? selObj : p, sel, selObj != nullptr || method != "action.set_text");
    m_captureNextFrame = true;
    StepUiFrames(1u);
    keel::Array<AutomationNodeHit> hits;
    ui.QueryAutomationNodes(sel, hits);
    if (hits.empty()) {
        RemoteRpcSession::FormatErrorLine(idRaw, -32004, "No widget matched selector", out);
        return;
    }
    AutomationNodeHit target = keel::move(hits[0]);

    if (method == "action.click") {
        AutomationNodeHit effective = keel::move(target);
        if (!effective.visible && effective.parentScrollId.IsValid()) {
            keel::discard(ui.ScrollContainerToReveal(effective.parentScrollId, effective.rectDp));
            m_captureNextFrame = true;
            StepUiFrames(2u);
            ui.QueryAutomationNodes(AutomationSelector{.id = effective.id}, hits);
            if (!hits.empty()) effective = keel::move(hits[0]);
        }
        if (effective.occluded) {
            RemoteRpcSession::FormatErrorLine(idRaw, -32005, "Target widget is occluded by a modal", out);
            return;
        }
        const Rect vis = effective.rectDp.Intersect(effective.clipDp);
        const Vec2 centerDp = (vis.w > 0.0f && vis.h > 0.0f)
            ? Vec2{vis.x + vis.w * 0.5f, vis.y + vis.h * 0.5f}
            : Vec2{effective.rectDp.x + effective.rectDp.w * 0.5f, effective.rectDp.y + effective.rectDp.h * 0.5f};
        const keel::f32 scale = keel::max(0.1f, ui.GetPixelsPerDp());
        ui.OnMouseMove(Vec2{centerDp.x * scale, centerDp.y * scale});
        StepUiFrames(1u);
        ui.OnMouseDown(MouseButton::Left);
        StepUiFrames(1u);
        ui.OnMouseUp(MouseButton::Left);
        StepUiFrames(2u);
    } else if (method == "action.set_value") {
        const auto* valV = p->find("value");
        if (!valV || (!valV->is_number() && !valV->is_bool())) {
            RemoteRpcSession::FormatErrorLine(idRaw, -32602, "Missing numeric or bool 'value'", out);
            return;
        }
        PendingAutomationAction act{};
        act.id = target.id;
        if (valV->is_bool()) {
            act.kind = PendingAutomationAction::Kind::SetBool;
            act.boolVal = valV->bool_or(false);
        } else {
            // Enqueue SetFloat; if target is int-based (Segmented/Select/StepSlider), also allow SetInt
            const keel::StringRef tn = target.typeName.as_ref();
            if (tn == "Segmented" || tn == "Select" || tn == "StepSlider" || tn == "TabBar") {
                act.kind = PendingAutomationAction::Kind::SetInt;
                act.intVal = valV->i64_or(keel::round_i64(valV->f64_or(0.0)));
            } else {
                act.kind = PendingAutomationAction::Kind::SetFloat;
                act.floatVal = valV->f64_or(0.0);
            }
        }
        ui.EnqueueAutomationAction(keel::move(act));
        StepUiFrames(2u);
    } else if (method == "action.set_text") {
        const auto* txtV = p->find("text");
        if (!txtV || !txtV->is_string()) {
            RemoteRpcSession::FormatErrorLine(idRaw, -32602, "Missing string 'text'", out);
            return;
        }
        PendingAutomationAction act{};
        act.id = target.id;
        act.kind = PendingAutomationAction::Kind::SetText;
        act.textVal.assign(txtV->str_or());
        ui.EnqueueAutomationAction(keel::move(act));
        StepUiFrames(2u);
    } else if (method == "action.toggle") {
        PendingAutomationAction act{};
        act.id = target.id;
        act.kind = PendingAutomationAction::Kind::SetBool;
        act.boolVal = !target.checked;
        ui.EnqueueAutomationAction(keel::move(act));
        StepUiFrames(2u);
    } else if (method == "action.select") {
        PendingAutomationAction act{};
        act.id = target.id;
        if (const auto* idxV = p->find("index"); idxV && idxV->is_number()) {
            act.kind = PendingAutomationAction::Kind::SetInt;
            act.intVal = idxV->i64_or(0);
        } else if (const auto* optV = p->find("option"); optV && optV->is_string()) {
            act.kind = PendingAutomationAction::Kind::SetText;
            act.textVal.assign(optV->str_or());
        } else if (const auto* valV = p->find("value")) {
            if (valV->is_string()) {
                act.kind = PendingAutomationAction::Kind::SetText;
                act.textVal.assign(valV->str_or());
            } else if (valV->is_number()) {
                act.kind = PendingAutomationAction::Kind::SetInt;
                act.intVal = valV->i64_or(0);
            } else {
                RemoteRpcSession::FormatErrorLine(idRaw, -32602, "Invalid 'value' for action.select", out);
                return;
            }
        } else {
            RemoteRpcSession::FormatErrorLine(idRaw, -32602, "Missing 'index' or 'option' for action.select", out);
            return;
        }
        ui.EnqueueAutomationAction(keel::move(act));
        StepUiFrames(2u);
    } else if (method == "action.scroll_to") {
        if (target.parentScrollId.IsValid()) {
            keel::discard(ui.ScrollContainerToReveal(target.parentScrollId, target.rectDp));
            StepUiFrames(2u);
        }
    } else {
        RemoteRpcSession::FormatErrorLine(idRaw, -32601, "Unknown action method", out);
        return;
    }

    keel::String res;
    keel::json::Writer w(res);
    w.begin_object();
    w.field("ok", true);
    w.key("target");
    WriteNodeHitJson(w, target);
    w.end_object();
    w.finish();
    RemoteRpcSession::FormatResultLine(idRaw, res.as_ref(), out);
}

void GuiAutomationEngine::HandleApp(
    keel::StringRef idRaw,
    keel::StringRef method,
    const void* paramsPtr,
    keel::String& out
) {
    const auto* p = static_cast<const keel::json::Value*>(paramsPtr);
    if (method == "app.step_frames" || method == "app.step") {
        keel::u32 count = 1u;
        if (p && p->is_object()) {
            if (const auto* cv = p->find("count")) count = keel::clamp(cv->u32_or(1u), 1u, 120u);
            else if (const auto* fv = p->find("frames")) count = keel::clamp(fv->u32_or(1u), 1u, 120u);
        }
        StepUiFrames(count);
        RemoteRpcSession::FormatResultLine(idRaw, "{\"ok\":true}", out);
        return;
    }
    if (method == "app.close") {
        m_window.Close();
        RemoteRpcSession::FormatResultLine(idRaw, "{\"ok\":true}", out);
        return;
    }
    if (method == "app.set_state" && p && p->is_object()) {
        if (const auto* v = p->find("toggleRenderer"); v && v->bool_or(false)) {
            keel::discard(m_window.ToggleRendererBackend());
        }
        if (const auto* v = p->find("vsync")) m_window.SetVsyncEnabled(v->bool_or(true));
        if (const auto* v = p->find("reactiveMode")) m_window.SetReactiveMode(v->bool_or(true));
        if (const auto* v = p->find("gpuShaders")) m_window.SetGpuShadersEnabled(v->bool_or(true));
        if (const auto* v = p->find("shellScale")) m_window.SetShellScale(v->f32_or(1.0f));
        if (const auto* v = p->find("darkMode")) m_window.SetShellLightMode(!v->bool_or(true));
        if (const auto* v = p->find("telemetryHud")) m_window.SetTelemetryHudVisible(v->bool_or(false));
        if (const auto* v = p->find("debugBounds")) m_window.GetUi().SetDebugBounds(v->bool_or(false));
        if (const auto* v = p->find("inspectMode")) m_window.GetUi().SetInspectMode(v->bool_or(false));
        StepUiFrames(2u);
    }
    if (method == "app.get_state" || method == "app.set_state") {
        const AutomationHostSnapshotInfo info = GatherHostInfo();
        keel::String res;
        keel::json::Writer w(res);
        w.begin_object();
        w.field("title", info.title);
        w.field("width", m_window.GetWidth());
        w.field("height", m_window.GetHeight());
        w.field("dpiScale", m_window.GetDpiScale());
        w.field("shellScale", info.shellScale);
        w.field("renderer", info.rendererName);
        w.field("gpuBackend", info.gpuBackendName.as_ref());
        w.field("gpu3d", info.gpu3dActive);
        w.field("vsync", info.vsyncEnabled);
        w.field("reactiveMode", info.reactiveMode);
        w.field("gpuShaders", info.gpuShadersEnabled);
        w.field("darkMode", !m_window.IsShellLightMode());
        w.field("telemetryHud", info.telemetryHudVisible);
        w.field("locale", info.localeName);
        w.field("fps", info.fps);
        w.field("cpuMs", info.cpuMs);
        w.field("gpuMs", info.gpuMs);
        w.end_object();
        w.finish();
        RemoteRpcSession::FormatResultLine(idRaw, res.as_ref(), out);
        return;
    }
    RemoteRpcSession::FormatErrorLine(idRaw, -32601, "Unknown app method", out);
}

// ============================================================================
// GuiTestHarness
// ============================================================================

GuiTestHarness::GuiTestHarness(MainWindow& window) noexcept
    : m_window(window) {}

bool GuiTestHarness::Initialize(keel::u32 warmupFrames) {
    if (!m_window.IsRunning() && !m_window.Initialize()) {
        return false;
    }
    StepFrames(warmupFrames);
    return true;
}

void GuiTestHarness::StepFrames(keel::u32 count) {
    for (keel::u32 i = 0u; i < count; ++i) {
        m_window.GetUi().RequestRepaint(1);
        m_window.StepRenderFrameNow();
    }
}

GuiAutomationEngine& GuiTestHarness::Engine() noexcept {
    return m_window.GetAutomation();
}

keel::String GuiTestHarness::Rpc(keel::StringRef requestJson) {
    return Engine().ExecuteRpcOnUiThread(requestJson);
}

keel::String GuiTestHarness::Snapshot(bool compact) {
    keel::String req;
    keel::json::Writer w(req);
    w.begin_object();
    w.field("jsonrpc", "2.0");
    w.field("id", m_nextId++);
    w.field("method", "ui.snapshot");
    w.key("params");
    w.begin_object();
    w.field("compact", compact);
    w.end_object();
    w.end_object();
    w.finish();
    return Rpc(req.as_ref());
}

keel::String GuiTestHarness::ClickText(keel::StringRef text) {
    keel::String req;
    keel::json::Writer w(req);
    w.begin_object();
    w.field("jsonrpc", "2.0");
    w.field("id", m_nextId++);
    w.field("method", "action.click");
    w.key("params");
    w.begin_object();
    w.field("text", text);
    w.end_object();
    w.end_object();
    w.finish();
    return Rpc(req.as_ref());
}

keel::String GuiTestHarness::ClickId(Id id) {
    keel::FixedString<24> hex;
    FormatHexId(id, hex);
    keel::String req;
    keel::json::Writer w(req);
    w.begin_object();
    w.field("jsonrpc", "2.0");
    w.field("id", m_nextId++);
    w.field("method", "action.click");
    w.key("params");
    w.begin_object();
    w.field("id", hex.as_ref());
    w.end_object();
    w.end_object();
    w.finish();
    return Rpc(req.as_ref());
}

keel::String GuiTestHarness::SetFloatValue(keel::StringRef labelOrText, keel::f64 value) {
    keel::String req;
    keel::json::Writer w(req);
    w.begin_object();
    w.field("jsonrpc", "2.0");
    w.field("id", m_nextId++);
    w.field("method", "action.set_value");
    w.key("params");
    w.begin_object();
    w.field("text", labelOrText);
    w.field("value", value);
    w.end_object();
    w.end_object();
    w.finish();
    return Rpc(req.as_ref());
}

keel::String GuiTestHarness::SetTextValue(Id id, keel::StringRef text) {
    keel::FixedString<24> hex;
    FormatHexId(id, hex);
    keel::String req;
    keel::json::Writer w(req);
    w.begin_object();
    w.field("jsonrpc", "2.0");
    w.field("id", m_nextId++);
    w.field("method", "action.set_text");
    w.key("params");
    w.begin_object();
    w.field("id", hex.as_ref());
    w.field("text", text);
    w.end_object();
    w.end_object();
    w.finish();
    return Rpc(req.as_ref());
}

bool GuiTestHarness::CapturePng(keel::Array<keel::u8>& outPng, keel::u32& outW, keel::u32& outH) {
    return Engine().CaptureWindowPng(outPng, outW, outH);
}

} // namespace guikit
