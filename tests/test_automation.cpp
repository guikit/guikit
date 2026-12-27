#include "guikit/actions/button.hpp"
#include "guikit/actions/segmented.hpp"
#include "guikit/app/automation.hpp"
#include "guikit/app/main_window.hpp"
#include "guikit/controls/slider.hpp"
#include "guikit/controls/switch.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "keel/io.h"
#include "keel/json.h"
#include "keel/static_array.h"

namespace {

keel::i32 g_failures = 0;

void Check(bool cond, keel::StringRef msg) noexcept {
    if (!cond) {
        keel::eprintln("[FAIL] {}", msg);
        ++g_failures;
    }
}

class AutomationMockWindow final : public guikit::IPlatformWindow {
public:
    explicit AutomationMockWindow(keel::i32 w, keel::i32 h) : m_w(w), m_h(h) {}
    bool Create(const guikit::PlatformWindowDesc&, guikit::Context&, guikit::WindowHostCallbacks) override { return true; }
    void Destroy() noexcept override {}
    bool PumpEvents(guikit::Context&, bool, keel::i32) override { return true; }
    [[nodiscard]] keel::i32 GetFramebufferWidth() const noexcept override { return m_w; }
    [[nodiscard]] keel::i32 GetFramebufferHeight() const noexcept override { return m_h; }
    [[nodiscard]] keel::i32 GetLogicalWidth() const noexcept override { return m_w; }
    [[nodiscard]] keel::i32 GetLogicalHeight() const noexcept override { return m_h; }
    [[nodiscard]] keel::f32 GetDpiScale() const noexcept override { return 1.0f; }
    [[nodiscard]] keel::StringRef GetPlatformName() const noexcept override { return "mock-auto"; }
private:
    keel::i32 m_w = 640;
    keel::i32 m_h = 480;
};

class PixelMockCanvas final : public guikit::ICanvas, public guikit::ICpuSurfaceCanvas {
public:
    [[nodiscard]] guikit::ICpuSurfaceCanvas* QueryCpuSurface() noexcept override { return this; }
    [[nodiscard]] const guikit::ICpuSurfaceCanvas* QueryCpuSurface() const noexcept override { return this; }
    [[nodiscard]] guikit::SurfacePixelFormat GetPixelFormat() const noexcept override {
        return guikit::SurfacePixelFormat::ABGR8888_Premul;
    }
    void SetTarget(keel::u32* buf, keel::u32 w, keel::u32 h, keel::u32 stride) override {
        m_buf = buf; m_w = w; m_h = h; m_stride = stride;
    }
    bool CaptureRegion(guikit::Rect, keel::Array<keel::u32>&, keel::u32&, keel::u32&) override { return false; }
    bool RestoreRegion(guikit::Rect, guikit::PixelRef) override { return false; }
    void Begin(keel::u32 w, keel::u32 h, keel::f32 scale = 1.0f) override { m_w = w; m_h = h; m_scale = scale; }
    void End() override {}
    [[nodiscard]] keel::f32 GetScale() const noexcept override { return m_scale; }
    void SetScale(keel::f32 s) override { m_scale = s; }
    void PushTransform(const guikit::Transform2D&) override {}
    void PopTransform() override {}
    [[nodiscard]] keel::StringRef GetBackendName() const noexcept override { return "pixel-mock"; }
    void Clear(guikit::Color c, keel::Optional<guikit::Rect>) override {
        if (!m_buf) return;
        const keel::u32 px = (keel::as<keel::u32>(c.a) << 24u) | (keel::as<keel::u32>(c.b) << 16u) |
                             (keel::as<keel::u32>(c.g) << 8u) | keel::as<keel::u32>(c.r);
        for (keel::u32 y = 0u; y < m_h; ++y) {
            for (keel::u32 x = 0u; x < m_w; ++x) m_buf[keel::as<keel::usize>(y) * m_stride + x] = px;
        }
    }
    void PushClip(guikit::Rect) override {}
    void PopClip() override {}
    void DrawRect(guikit::Rect, guikit::Color) override {}
    void DrawRoundRect(guikit::Rect, keel::f32, guikit::Color, guikit::Color, keel::f32) override {}
    void DrawLine(guikit::Vec2, guikit::Vec2, guikit::Color, keel::f32) override {}
    guikit::Vec2 MeasureText(keel::StringRef text, keel::f32 fontSize) override {
        return {keel::as<keel::f32>(text.size()) * fontSize * 0.5f, fontSize * 1.2f};
    }
    [[nodiscard]] keel::f32 GetLineHeight(keel::f32 fontSize) override { return fontSize * 1.2f; }
    void DrawText(keel::StringRef, guikit::Vec2, keel::f32, guikit::Color) override {}
    void DrawTextBox(keel::StringRef, guikit::Rect, keel::f32, guikit::Color, keel::f32, keel::f32) override {}
    [[nodiscard]] bool ReadPixelsRgba(keel::u32 x, keel::u32 y, keel::u32 w, keel::u32 h, keel::MutArrayRef<keel::u32> out) override {
        if (!m_buf || x + w > m_w || y + h > m_h || out.size() < keel::as<keel::usize>(w) * h) return false;
        for (keel::u32 r = 0u; r < h; ++r) {
            for (keel::u32 c = 0u; c < w; ++c) {
                out[keel::as<keel::usize>(r) * w + c] = m_buf[keel::as<keel::usize>(y + r) * m_stride + x + c];
            }
        }
        return true;
    }
private:
    keel::u32* m_buf = nullptr;
    keel::u32 m_w = 0u;
    keel::u32 m_h = 0u;
    keel::u32 m_stride = 0u;
    keel::f32 m_scale = 1.0f;
};

void TestWireHelpers() {
    const keel::u8 payload[] = {'H', 'e', 'l', 'l', 'o', ',', ' ', 'G', 'u', 'i', 'K', 'i', 't', '!'};
    const keel::u32 crc = guikit::AutomationCrc32(keel::ByteRef(payload, sizeof(payload)));
    Check(crc != 0u, "CRC32 non-zero");

    keel::String b64;
    guikit::AutomationBase64Encode(keel::ByteRef(payload, sizeof(payload)), b64);
    keel::Array<keel::u8> decoded;
    Check(guikit::AutomationBase64Decode(b64.as_ref(), decoded), "Base64 decode succeeds");
    Check(decoded.size() == sizeof(payload), "Base64 length matches");
    Check(guikit::AutomationCrc32(keel::ByteRef(decoded.data(), decoded.size())) == crc, "Base64 CRC32 matches");

    guikit::RemoteRpcSession sess;
    keel::Array<keel::String> lines;
    const keel::StringRef part1 = "{\"id\":1}\r\n{\"id\":2";
    const keel::StringRef part2 = "}\n";
    Check(sess.FeedBytes(keel::ByteRef(reinterpret_cast<const keel::u8*>(part1.data()), part1.size()), lines), "Feed part1");
    Check(lines.size() == 1u && lines[0].as_ref() == "{\"id\":1}", "NDJSON line 1 parsed");
    Check(sess.FeedBytes(keel::ByteRef(reinterpret_cast<const keel::u8*>(part2.data()), part2.size()), lines), "Feed part2");
    Check(lines.size() == 2u && lines[1].as_ref() == "{\"id\":2}", "NDJSON line 2 reassembled");
}

void TestGuiTestHarnessEndToEnd() {
    guikit::MainWindowConfig cfg{};
    cfg.width = 640;
    cfg.height = 480;
    cfg.highDpi = false;
    cfg.iconAsset = "";
    cfg.reactiveMode = false;

    guikit::MainWindow win(
        cfg,
        keel::make_unique<AutomationMockWindow>(640, 480),
        keel::make_unique<PixelMockCanvas>(),
        guikit::GraphicsApi::None
    );

    keel::i32 clicks = 0;
    keel::f32 freq = 440.0f;
    bool freqChanged = false;
    bool enabled = false;
    bool switchChanged = false;
    keel::usize tab = 0u;
    keel::String name = keel::String::from("Init");
    bool nameChanged = false;
    guikit::Id inputId = guikit::Id::Null();

    win.SetRenderCallback([&](guikit::Context& ui) {
        if (auto col = guikit::Column(ui, {.gap = 8.0f, .padding = guikit::Padding::All(12.0f)})) {
            if (guikit::Button(ui, "Apply Now")) ++clicks;
            if (guikit::Slider(ui, freq, 100.0f, 1000.0f, {.textLeft = "Freq"})) freqChanged = true;
            if (guikit::Switch(ui, enabled, {.textRight = "Power"})) switchChanged = true;
            const keel::StringRef tabs[3] = {"One", "Two", "Three"};
            keel::discard(guikit::Segmented(ui, tab, keel::ArrayRef<keel::StringRef>(tabs, 3u)));
            auto ir = guikit::InputField(ui, name);
            inputId = ir.id;
            if (ir.changed) nameChanged = true;
            if (auto sa = guikit::ScrollArea(ui, {.height = 60.0f})) {
                for (keel::i32 i = 0; i < 8; ++i) {
                    if (guikit::Button(ui, ui.Format("ScrollBtn{}", i))) ++clicks;
                }
            }
        }
    });

    guikit::GuiTestHarness harness(win);
    Check(harness.Initialize(2u), "GuiTestHarness Initialize");

    // 1. Snapshot JSON
    const keel::String snapJson = harness.Snapshot(false);
    auto snapDoc = keel::json::parse_value(snapJson.as_ref());
    Check(snapDoc.is_ok() && snapDoc.value().find("result") != nullptr, "ui.snapshot returns valid JSON-RPC result");

    // 2. Semantic click by text
    const keel::String clickRes = harness.ClickText("Apply Now");
    Check(clickRes.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "action.click Apply Now ok");
    Check(clicks == 1, "Apply Now click incremented counter");

    // 3. Semantic slider value change triggers changed == true
    const keel::String valRes = harness.SetFloatValue("Freq", 777.0);
    Check(valRes.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "action.set_value Freq ok");
    Check(freqChanged && freq > 776.0f && freq < 778.0f, "Slider Freq updated and returned changed=true");

    // 4. Semantic text input mutation triggers changed == true
    Check(inputId.IsValid(), "InputField id captured");
    const keel::String txtRes = harness.SetTextValue(inputId, "RemoteDebug");
    Check(txtRes.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "action.set_text ok");
    Check(nameChanged && name.as_ref() == "RemoteDebug", "InputField updated and returned changed=true");

    // 5. Auto-scroll + click deep button inside ScrollArea
    const keel::String scrollClick = harness.ClickText("ScrollBtn7");
    Check(scrollClick.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "action.click auto-scroll ScrollBtn7 ok");
    Check(clicks == 2, "ScrollBtn7 click incremented counter");

    // 6. Toggle switch via query + action.toggle
    const keel::String qSw = harness.Rpc("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"ui.query\",\"params\":{\"type\":\"Switch\"}}");
    auto qDoc = keel::json::parse_value(qSw.as_ref());
    Check(qDoc.is_ok(), "ui.query Switch parsed");
    if (qDoc.is_ok()) {
        const auto* nodes = qDoc.value().find("result") ? qDoc.value().find("result")->find("nodes") : nullptr;
        Check(nodes && nodes->is_array() && nodes->size() == 1u, "ui.query found 1 Switch");
        if (nodes && nodes->is_array() && nodes->size() == 1u) {
            const keel::StringRef swId = (*nodes)[0u].find("id")->str_or();
            keel::String tReq;
            tReq.append("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"action.toggle\",\"params\":{\"id\":\"");
            tReq.append(swId);
            tReq.append("\"}}");
            const keel::String tRes = harness.Rpc(tReq.as_ref());
            Check(tRes.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "action.toggle Switch ok");
            Check(switchChanged && enabled, "Switch toggled and returned changed=true");
        }
    }

    // 7. PNG screenshot
    keel::Array<keel::u8> png;
    keel::u32 pw = 0u, ph = 0u;
    Check(harness.CapturePng(png, pw, ph), "CapturePng succeeded");
    Check(pw == 640u && ph == 480u, "Screenshot dimensions 640x480");
    Check(png.size() >= 8u && png[0] == 0x89u && png[1] == 'P' && png[2] == 'N' && png[3] == 'G', "Valid PNG magic");

    // 8. gpu.compare_sw (alreadySw path)
    const keel::String cmpRes = harness.Rpc("{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"gpu.compare_sw\"}");
    Check(cmpRes.as_ref().find("\"alreadySw\":true") != keel::kInvalidIndex, "gpu.compare_sw reports alreadySw on CPU canvas");

    // 9. ui.query anomalies mode returns anomalies array, not normal nodes
    const keel::String anomRes = harness.Rpc("{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"ui.query\",\"params\":{\"anomalies\":true}}");
    Check(anomRes.as_ref().find("\"anomalies\":[") != keel::kInvalidIndex, "ui.query anomalies returns anomalies array");
    Check(anomRes.as_ref().find("\"nodes\":[") == keel::kInvalidIndex, "ui.query anomalies omits normal nodes list");

    // 10. action.select by option label on Segmented
    const keel::String selRes = harness.Rpc("{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"action.select\",\"params\":{\"type\":\"Segmented\",\"option\":\"Three\"}}");
    Check(selRes.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "action.select Segmented option=Three ok");
    Check(tab == 2u, "Segmented tab updated to index 2 (Three)");

    // 11. app.step alias accepted
    const keel::String stepRes = harness.Rpc("{\"jsonrpc\":\"2.0\",\"id\":14,\"method\":\"app.step\",\"params\":{\"frames\":2}}");
    Check(stepRes.as_ref().find("\"ok\":true") != keel::kInvalidIndex, "app.step alias ok");

    win.Shutdown();
}

} // namespace

int main() {
    TestWireHelpers();
    TestGuiTestHarnessEndToEnd();
    if (g_failures == 0) {
        keel::println("[PASS] test_automation");
        return 0;
    }
    keel::eprintln("[FAIL] test_automation: {} failure(s)", g_failures);
    return 1;
}
