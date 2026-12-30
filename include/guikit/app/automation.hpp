#pragma once

#include "guikit/app/automation_types.hpp"
#include "guikit/backend/i_canvas.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/input/input_types.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"
#include "keel/sync.h"

namespace guikit {

class MainWindow;
class Context;

// ============================================================================
// Pure Wire Helpers: IEEE CRC32, Base64, and NDJSON JSON-RPC 2.0 Framing
// ============================================================================

/// Computes standard IEEE 802.3 CRC32 (matches `keel::compress::crc32`).
[[nodiscard]] keel::u32 AutomationCrc32(keel::ByteRef bytes, keel::u32 seed = 0u) noexcept;

/// Encodes raw bytes to standard Base64 (RFC 4648).
void AutomationBase64Encode(keel::ByteRef src, keel::String& out);

/// Decodes standard Base64 (RFC 4648) into raw bytes. Returns false on invalid input.
[[nodiscard]] bool AutomationBase64Decode(keel::StringRef src, keel::Array<keel::u8>& out);

/// Encodes straight-alpha RGBA8888 pixels (`0xAABBGGRR`, row-major top-left) to PNG bytes.
/// Returns false if `keel::imagefile` is unavailable or dimensions are invalid.
[[nodiscard]] bool AutomationEncodePng(
    keel::ArrayRef<keel::u32> rgbaPixels,
    keel::u32 width,
    keel::u32 height,
    keel::Array<keel::u8>& outPng
);

/// Stateful Newline-Delimited JSON (NDJSON) framing buffer shared by Desktop, cmdeck, and `guikit_ctl`.
class RemoteRpcSession {
public:
    static constexpr keel::usize kMaxLineBytes = 4u * 1024u * 1024u; // 4 MiB hard cap

    RemoteRpcSession() = default;

    void Reset() noexcept {
        m_rxBuf.clear();
        m_overflowed = false;
    }

    /// Feeds incoming stream bytes and appends every complete `\n`-delimited line (trimmed of `\r`).
    /// Returns false if a single line exceeded `kMaxLineBytes` (buffer is cleared to recover).
    bool FeedBytes(keel::ByteRef chunk, keel::Array<keel::String>& outLines);

    /// Formats a JSON-RPC 2.0 success response line ending with `\n`.
    static void FormatResultLine(keel::StringRef idRawJson, keel::StringRef resultRawJson, keel::String& outLine);

    /// Formats a JSON-RPC 2.0 error response line ending with `\n`.
    static void FormatErrorLine(
        keel::StringRef idRawJson,
        keel::i32 code,
        keel::StringRef message,
        keel::String& outLine
    );

private:
    keel::String m_rxBuf{};
    bool m_overflowed{false};
};

// ============================================================================
// GuiAutomationEngine: Thread-safe JSON-RPC 2.0 Controller for MainWindow
// ============================================================================

/// Platform-agnostic GUI introspection, synthetic input, semantic action, PNG screenshot,
/// and `GPU vs SwCanvas` pixel comparison engine bound to a `MainWindow`.
class GuiAutomationEngine {
public:
    using ResponseFn = keel::Function<void(keel::String)>;

    explicit GuiAutomationEngine(MainWindow& window) noexcept;
    ~GuiAutomationEngine() noexcept = default;

    GuiAutomationEngine(const GuiAutomationEngine&) = delete;
    GuiAutomationEngine& operator=(const GuiAutomationEngine&) = delete;

    /// Thread-safe: enqueues a JSON-RPC 2.0 request from a network/debug thread and wakes `MainWindow`.
    void EnqueueRpc(keel::String requestJson, ResponseFn onResponse);

    /// Thread-safe blocking RPC helper (waits up to `timeoutMs` for the UI thread to process the command).
    [[nodiscard]] keel::String ExecuteRpcBlocking(keel::StringRef requestJson, keel::u32 timeoutMs = 5000u);

    /// Executes a JSON-RPC 2.0 command synchronously on the UI thread (used by `GuiTestHarness` and frame drain).
    [[nodiscard]] keel::String ExecuteRpcOnUiThread(keel::StringRef requestJson);

    /// Called by `MainWindow::StepFrame()` on the UI thread to drain all queued RPC commands.
    void DrainQueuedOnUiThread();

    /// Called by `MainWindow::RenderFrame()` before `BeginFrame()` to enable per-frame metadata capture if needed.
    [[nodiscard]] bool PrepareFrameCapture() noexcept;

    /// Called by `MainWindow::RenderFrame()` right after `m_ui.EndFrame(*m_canvas)`.
    void OnFrameEnded(Context& ui, ICanvas& canvas);

    /// Captures the latest window framebuffer as straight-alpha RGBA8888 (`top-left` origin).
    [[nodiscard]] bool CaptureWindowRgba(
        keel::Array<keel::u32>& outRgba,
        keel::u32& outW,
        keel::u32& outH
    );

    /// Captures the latest window framebuffer and encodes it as PNG bytes.
    [[nodiscard]] bool CaptureWindowPng(
        keel::Array<keel::u8>& outPng,
        keel::u32& outW,
        keel::u32& outH
    );

    /// Runs a pixel-accurate comparison between the active canvas and an offscreen `SwCanvas`
    /// replaying the exact same solved `Context` tree without invoking `OnRender` again.
    [[nodiscard]] GpuSwCompareResult CompareActiveWithSw(
        keel::u32 threshold,
        keel::Optional<keel::Array<keel::u8>&> outDiffPng = keel::kNullOpt
    );

    /// Returns true if a deferred screenshot or `gpu.compare_sw` is pending for the next rendered frame.
    [[nodiscard]] bool HasPendingFrameWork() const noexcept;

private:
    struct QueuedRequest {
        keel::String json{};
        ResponseFn onResponse{};
    };

    void DispatchSingleCommand(keel::StringRef reqJson, keel::String& outResponseJson, bool fromUiPump);
    void HandleUiSnapshot(keel::StringRef idRaw, const void* paramsPtr, keel::String& out);
    void HandleUiQuery(keel::StringRef idRaw, const void* paramsPtr, keel::String& out);
    void HandleUiScreenshot(keel::StringRef idRaw, const void* paramsPtr, keel::String& out);
    void HandleGpuCompareSw(keel::StringRef idRaw, const void* paramsPtr, keel::String& out);
    void HandleInput(keel::StringRef idRaw, keel::StringRef method, const void* paramsPtr, keel::String& out);
    void HandleAction(keel::StringRef idRaw, keel::StringRef method, const void* paramsPtr, keel::String& out);
    void HandleApp(keel::StringRef idRaw, keel::StringRef method, const void* paramsPtr, keel::String& out);

    [[nodiscard]] AutomationHostSnapshotInfo GatherHostInfo() const;
    void StepUiFrames(keel::u32 count);

    MainWindow& m_window;
    mutable keel::Mutex m_mu{};
    keel::Array<QueuedRequest> m_queue{};
    bool m_captureNextFrame{false};
    bool m_inReplay{false};
};

// ============================================================================
// GuiTestHarness: In-Process Headless Automation Driver for CTest Suites
// ============================================================================

/// Lightweight in-process harness wrapping a headless `MainWindow` + `GuiAutomationEngine`
/// for deterministic JSON-RPC GUI testing without OS windows or TCP sockets.
class GuiTestHarness {
public:
    explicit GuiTestHarness(MainWindow& window) noexcept;
    ~GuiTestHarness() noexcept = default;

    /// Initializes the window if needed and renders `warmupFrames` initial frames.
    bool Initialize(keel::u32 warmupFrames = 2u);

    /// Advances the window by `count` frames synchronously.
    void StepFrames(keel::u32 count = 1u);

    /// Executes any JSON-RPC 2.0 request directly on the UI thread and returns the response JSON.
    [[nodiscard]] keel::String Rpc(keel::StringRef requestJson);

    /// Convenience wrappers returning raw JSON-RPC response strings.
    [[nodiscard]] keel::String Snapshot(bool compact = true);
    [[nodiscard]] keel::String ClickText(keel::StringRef text);
    [[nodiscard]] keel::String ClickId(Id id);
    [[nodiscard]] keel::String SetFloatValue(keel::StringRef labelOrText, keel::f64 value);
    [[nodiscard]] keel::String SetTextValue(Id id, keel::StringRef text);
    [[nodiscard]] bool CapturePng(keel::Array<keel::u8>& outPng, keel::u32& outW, keel::u32& outH);

    [[nodiscard]] MainWindow& Window() noexcept { return m_window; }
    [[nodiscard]] GuiAutomationEngine& Engine() noexcept;

private:
    MainWindow& m_window;
    keel::u64 m_nextId{1u};
};

} // namespace guikit
