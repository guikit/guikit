#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "keel/core.h"
#include "keel/string.h"

namespace guikit {

/// Value kind exposed by interactive or display widgets during automation JSON snapshots.
enum class AutomationValueKind : keel::u8 {
    None = 0u,
    Bool = 1u,
    Int = 2u,
    Float = 3u,
    Text = 4u
};

/// Immutable per-frame widget metadata snapshot captured into `Context`'s side-table
/// ONLY when automation capture is active (`0 bytes` added to `detail::Node`, `0 ns` idle overhead).
struct AutomationWidgetMeta {
    AutomationValueKind kind{AutomationValueKind::None};
    bool boolVal{false};
    keel::i64 intVal{0};
    keel::f64 numVal{0.0};
    keel::f64 minVal{0.0};
    keel::f64 maxVal{0.0};
    keel::String textVal{};
    keel::FixedString<64> label{};
    keel::FixedString<64> extraInfo{};
};

/// Deferred semantic mutation consumed by the target widget during the next `OnRender(ui)` pass,
/// preserving exact immediate-mode `changed == true` semantics with zero dangling pointers.
struct PendingAutomationAction {
    enum class Kind : keel::u8 {
        None = 0u,
        SetFloat = 1u,
        SetInt = 2u,
        SetBool = 3u,
        SetText = 4u
    };

    Kind kind{Kind::None};
    Id id{Id::Null()};
    keel::f64 floatVal{0.0};
    keel::i64 intVal{0};
    bool boolVal{false};
    keel::String textVal{};
    bool consumed{false};
};

/// Filter & formatting options for `Context::BuildAutomationSnapshotJson(...)`.
struct AutomationSnapshotOptions {
    bool compact{true};
    bool includeAnomalies{true};
    keel::i32 maxDepth{64};
    Id filterId{Id::Null()};
    keel::StringRef filterType{};
    keel::StringRef filterText{};
    keel::StringRef filterTextContains{};
    keel::StringRef filterPathContains{};
};

/// Runtime renderer/window metadata supplied by `MainWindow` when generating a full JSON snapshot.
struct AutomationHostSnapshotInfo {
    keel::StringRef title{};
    keel::StringRef rendererName{};
    keel::FixedString<64> gpuBackendName{};
    keel::StringRef localeName{};
    keel::StringRef themePresetName{};
    bool gpu3dActive{false};
    bool vsyncEnabled{false};
    bool reactiveMode{false};
    bool gpuShadersEnabled{false};
    bool telemetryHudVisible{false};
    keel::f32 shellScale{1.0f};
    keel::f32 fps{0.0f};
    keel::f32 cpuMs{0.0f};
    keel::f32 gpuMs{0.0f};
};

/// Selector describing one or more UI nodes inside `ui.query` / `action.*`.
struct AutomationSelector {
    Id id{Id::Null()};
    keel::StringRef type{};
    keel::StringRef text{};
    keel::StringRef textContains{};
    keel::StringRef pathContains{};
    bool requireVisible{false};
    bool requireEnabled{false};
    bool hasCheckedFilter{false};
    bool checkedValue{false};
    bool hasFocusedFilter{false};
    bool focusedValue{false};
};

/// Resolved geometry & state record for a matched node in `Context::QueryAutomationNodes(...)`.
struct AutomationNodeHit {
    Id id{Id::Null()};
    Id parentScrollId{Id::Null()};
    Rect rectDp{};
    Rect clipDp{};
    Rect rectPx{};
    Vec2 scrollOffset{};
    Vec2 scrollContentSize{};
    bool visible{false};
    bool enabled{true};
    bool occluded{false};
    bool focused{false};
    bool checked{false};
    bool isScrollable{false};
    keel::FixedString<32> typeName{};
    keel::String path{};
    keel::String text{};
};

/// Pixel comparison summary returned by `gpu.compare_sw`.
struct GpuSwCompareResult {
    bool alreadySw{false};
    bool supported{false};
    keel::u32 width{0u};
    keel::u32 height{0u};
    keel::u32 threshold{4u};
    keel::u64 totalPixels{0u};
    keel::u64 diffPixels{0u};
    keel::f64 diffPercent{0.0};
    keel::u32 maxChannelDiff{0u};
    keel::f64 meanAbsDiff{0.0};
};

} // namespace guikit
