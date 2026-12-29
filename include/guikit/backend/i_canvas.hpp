#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/graphics/color.hpp"
#include "guikit/graphics/font_style.hpp"
#include "guikit/graphics/glass.hpp"
#include "guikit/graphics/pixel_ref.hpp"
#include "keel/array.h"
#include "keel/optional.h"
#include "keel/sink.h"

namespace guikit {

class DrawList;

/// Anti-aliasing / subpixel smoothing mode for text rasterization.
enum class FontSmoothing : keel::u8 {
    Auto = 0,     ///< SubpixelRGB when canvas scale < 1.5, Grayscale on HiDPI (>= 1.5)
    Grayscale,    ///< 8-bit grayscale coverage anti-aliasing
    SubpixelRGB,  ///< 3x horizontal LCD subpixel anti-aliasing (RGB panel stripe)
    SubpixelBGR   ///< 3x horizontal LCD subpixel anti-aliasing (BGR panel stripe)
};

/// Outline grid-fitting hint level (honored by text rasterizer backends; ignored gracefully by outline-only fallbacks).
enum class FontHinting : keel::u8 {
    None = 0,     ///< Unhinted outlines + subpixel positioning (smooth zoom / animation)
    Light,        ///< Vertical-only auto-hinting + fractional advances (crisp baselines, Retina fidelity)
    Normal,       ///< Full horizontal & vertical stem snapping (maximum crispness on 1x displays)
    Auto          ///< Adaptive default (vertical-only Light hinting for uniform weight & spacing at all scales)
};

/// Engine-wide text rasterization and compositing quality settings.
struct TextRenderSettings {
    FontSmoothing smoothing{FontSmoothing::Auto};
    FontHinting hinting{FontHinting::Auto};
    bool gammaCorrectBlending{true};  ///< Perceptual text gamma + polarity-aware stem compositing
    keel::f32 contrast{1.0f};         ///< Stroke contrast multiplier [0.5 .. 2.0] (1.0 = neutral)
    keel::f32 stemDarkening{0.15f};   ///< Subtle coverage boost on small sizes [0.0 .. 0.5] (CoreText/DirectWrite style)

    [[nodiscard]] constexpr bool operator==(const TextRenderSettings& other) const noexcept = default;
};

/// Native 32-bit pixel format written by software/hybrid vector canvases into target memory.
enum class SurfacePixelFormat : keel::u8 {
    ABGR8888_Premul = 0, ///< 0xAABBGGRR premultiplied alpha (SDL_PIXELFORMAT_ABGR8888 on little-endian)
    ARGB8888_Premul = 1  ///< 0xAARRGGBB premultiplied alpha (SDL_PIXELFORMAT_ARGB8888 / Blend2D PRGB32)
};

/// Path command verbs for engine-agnostic 2D vector paths.
/// Values match standard vector rasterizer command encodings (Close=0, MoveTo=1, LineTo=2, CubicTo=3).
enum class PathVerb : keel::u8 {
    Close   = 0,
    MoveTo  = 1,
    LineTo  = 2,
    CubicTo = 3
};

/// Polygon interior winding rule (IHO S-52 / SVG / OGC standard).
enum class FillRule : keel::u8 {
    NonZero = 0, ///< Non-zero winding rule (exterior polygons without holes)
    EvenOdd = 1  ///< Even-odd alternating rule (polygons with interior island holes)
};

/// Engine-agnostic flat contiguous 2D vector path buffer.
/// Zero virtual call overhead during vertex assembly; reusable across frames via Clear().
struct VectorPath {
    keel::Array<PathVerb> verbs;
    keel::Array<Vec2> points;

    [[nodiscard]] VectorPath clone() const {
        VectorPath copy;
        copy.verbs = verbs.clone();
        copy.points = points.clone();
        return copy;
    }

    void Clear() noexcept {
        verbs.clear();
        points.clear();
    }

    void Reserve(keel::usize verbCap, keel::usize ptCap) {
        verbs.reserve(verbCap);
        points.reserve(ptCap);
    }

    void MoveTo(Vec2 p) {
        verbs.push_back(PathVerb::MoveTo);
        points.push_back(p);
    }

    void LineTo(Vec2 p) {
        verbs.push_back(PathVerb::LineTo);
        points.push_back(p);
    }

    void CubicTo(Vec2 c1, Vec2 c2, Vec2 p) {
        verbs.push_back(PathVerb::CubicTo);
        points.push_back(c1);
        points.push_back(c2);
        points.push_back(p);
    }

    void Close() {
        verbs.push_back(PathVerb::Close);
    }

    void AddClosedRing(keel::ArrayRef<Vec2> ring) {
        if (ring.size() < 3) return;
        verbs.push_back(PathVerb::MoveTo);
        points.push_back(ring[0]);
        for (keel::usize i = 1; i < ring.size(); ++i) {
            verbs.push_back(PathVerb::LineTo);
            points.push_back(ring[i]);
        }
        verbs.push_back(PathVerb::Close);
    }

    [[nodiscard]] bool Empty() const noexcept {
        return verbs.empty() || points.empty();
    }
};

/// Declarative fill and stroke style for ICanvas::DrawPath.
struct PathPaint {
    Color fillColor{0, 0, 0, 0};
    Color strokeColor{0, 0, 0, 0};
    keel::f32 strokeWidthPx{1.0f};
    FillRule fillRule{FillRule::NonZero};
    bool renderFill{false};
    bool renderStroke{false};
    bool dashed{false};
    keel::f32 dashOnPx{5.0f};
    keel::f32 dashOffPx{4.0f};
};

/// Multi-API fragment shader source bundle for hardware GPU underlay passes.
struct GpuShaderSource {
    keel::StringRef shaderId;     ///< Unique program cache key (e.g. "guikit.sonar.v1")
    keel::StringRef glslEs2;      ///< OpenGL 2.1 / OpenGL ES 2.0 / WebGL 1.0 & 2.0 fragment shader source
    keel::StringRef wgsl{};       ///< Optional WebGPU WGSL source
    keel::StringRef hlsl{};       ///< Optional Direct3D 11/12 HLSL source
    keel::StringRef msl{};        ///< Optional Apple Metal MSL source
};

/// Generic 16-byte aligned `float4` uniform register (`std140` / `cbuffer` layout).
struct GpuFloat4 {
    keel::f32 x{0.0f};
    keel::f32 y{0.0f};
    keel::f32 z{0.0f};
    keel::f32 w{0.0f};
};

/// Declarative, domain-agnostic descriptor for a 2D hardware GPU shader underlay pass.
struct GpuShaderPassDesc {
    keel::u64 widgetId{0};
    GpuShaderSource shader{};

    Rect plotRect{};
    Rect clipRect{};
    Color bgColor{0, 0, 0, 255};

    // 2D Data Texture (Slot 0: `u_DataTex`)
    keel::MdRef<keel::f32, 2> dataField{};    ///< Contiguous row-major [rows (texHeight) x cols (texWidth)] float field
    keel::u64 fullGeneration{0};              ///< Incremented when the full 2D grid changes
    keel::u64 sliceGeneration{0};             ///< Optional: incremented when a single row is written in a circular ring buffer
    keel::u32 headRow{0};                     ///< Optional: ring-buffer head row index [0 .. rows-1] for O(1) sub-row upload
    keel::f32 dataNormOffset{0.0f};           ///< Value mapped to 0.0 in RG16 upload (0.0 for [0..1] data, -140.0 for dB data)
    keel::f32 dataNormScale{1.0f};            ///< Span mapped to [0..1] in RG16 upload (1.0 for [0..1] data, 160.0 for dB data)

    // 1D Colormap LUT Texture (Slot 1: `u_LutTex`, 256 x 1 ABGR8888)
    keel::u8 colormapId{0};
    keel::ArrayRef<keel::u32> lutAbgr256{};   ///< Persistent 256-entry ABGR8888 LUT slice (zero-copy)

    // Standard 8 x float4 (128-byte std140) uniform parameter bank (`uniform vec4 u_Params[8]`)
    keel::StaticArray<GpuFloat4, 8> params{};
};

/// POD 2D vertex with per-vertex RGBA color for batched Gouraud/flat triangle meshes.
struct ColoredVertex2D {
    Vec2 pos{};
    Color color{0, 0, 0, 0};
};

/// POD 3D projected vertex for hardware depth-buffered 3D scene passes (`ICanvas::DrawScene3D`).
struct Vertex3D {
    Vec2 pos{};               ///< Logical canvas coordinates (dp)
    keel::f32 depth{0.0f};    ///< Normalized depth in [-1, 1]; larger = closer to observer
    Color color{0, 0, 0, 0};  ///< Per-vertex lit RGBA color
};

/// POD 3D depth-tested anti-aliased line segment for `ICanvas::DrawScene3D`.
struct Line3D {
    Vec2 p0{};
    Vec2 p1{};
    keel::f32 depth0{0.0f};
    keel::f32 depth1{0.0f};
    keel::f32 width{1.0f};    ///< Logical stroke width (dp)
    Color color{0, 0, 0, 0};
};

/// Descriptor for a hardware depth-buffered 3D scene pass (with software painter fallback on CPU canvases).
struct Scene3DPassDesc {
    Rect viewportRect{};                        ///< Logical 3D viewport bounds on canvas
    keel::ArrayRef<Vertex3D> opaqueVertices{};  ///< Vertex pool for opaque 3D triangles
    keel::ArrayRef<keel::u32> opaqueIndices{};  ///< Optional triangle indices (3*K); empty = non-indexed triples
    keel::ArrayRef<Line3D> lines{};             ///< Depth-tested anti-aliased 3D line segments
    keel::ArrayRef<Vertex3D> translucentTris{}; ///< Back-to-front pre-sorted non-indexed triples (3*M)
};

/// Optional capability interface for canvases supporting retained GPU offscreen layer caching (e.g. `GlEs3Canvas`).
/// Retrieved via `ICanvas::QueryRetainedLayerCanvas()`.
class IRetainedLayerCanvas {
public:
    virtual ~IRetainedLayerCanvas() = default;

    /// Returns true if a valid cached offscreen layer matching `(layerKey, stateHash, logicalSize, scale)` already exists.
    [[nodiscard]] virtual bool IsCachedLayerValid(
        keel::u64 layerKey,
        keel::u64 stateHash,
        Vec2 logicalSize,
        keel::f32 scale
    ) const noexcept = 0;

    /// Returns true if a valid cached offscreen layer matching `(layerKey, stateHash)` exists at any baked size,
    /// optionally reporting its baked physical pixel dimensions.
    [[nodiscard]] virtual bool IsCachedLayerValidScaled(
        keel::u64 /*layerKey*/,
        keel::u64 /*stateHash*/,
        keel::ValueSink<keel::u32> /*outBakedPxW*/ = {},
        keel::ValueSink<keel::u32> /*outBakedPxH*/ = {}
    ) const noexcept {
        return false;
    }

    /// Queues drawing a cached offscreen layer into `destRect` if it matches `(layerKey, stateHash, destRect.w, destRect.h)` at current pixel scale.
    [[nodiscard]] virtual bool DrawCachedLayer(keel::u64 layerKey, keel::u64 stateHash, Rect destRect) = 0;

    /// Queues drawing a cached offscreen layer stretched into `destRect` if `(layerKey, stateHash)` matches
    /// and each axis stretch factor stays within `[1.0f / maxScaleRatio, maxScaleRatio]`.
    [[nodiscard]] virtual bool DrawCachedLayerScaled(
        keel::u64 /*layerKey*/,
        keel::u64 /*stateHash*/,
        Rect /*destRect*/,
        keel::f32 /*maxScaleRatio*/ = 1.75f
    ) {
        return false;
    }

    /// Rasterizes `localCommands` (recorded in local `[0, 0, logicalSize.x, logicalSize.y]` coordinates) into the offscreen layer texture for `(layerKey, stateHash)` at current pixel scale.
    virtual bool BakeCachedLayer(keel::u64 layerKey, keel::u64 stateHash, Vec2 logicalSize, const DrawList& localCommands) = 0;

    /// Evicts a specific cached layer if present.
    virtual void InvalidateCachedLayer(keel::u64 layerKey) noexcept = 0;
};

/// Optional capability interface for canvases backed by a CPU 32-bit pixel surface (e.g. `ThorCanvas`).
/// Retrieved via `ICanvas::QueryCpuSurface()`.
class ICpuSurfaceCanvas {
public:
    virtual ~ICpuSurfaceCanvas() = default;

    /// Returns the native 32-bit pixel format written by this canvas into its target buffer.
    [[nodiscard]] virtual SurfacePixelFormat GetPixelFormat() const noexcept = 0;

    /// Binds an in-memory 32-bit pixel buffer as the rendering target.
    virtual void SetTarget(keel::u32* buffer, keel::u32 width, keel::u32 height, keel::u32 stride) = 0;

    /// Flushes pending draw commands and captures a physical pixel snapshot of `rect` for retained base-layer caching.
    virtual bool CaptureRegion(Rect rect, keel::Array<keel::u32>& outPixels, keel::u32& outW, keel::u32& outH) = 0;

    /// Flushes pending draw commands and blits a previously captured pixel snapshot directly into the target surface.
    virtual bool RestoreRegion(Rect rect, PixelRef pixels) = 0;
};

/// Optional capability interface for canvases supporting 2D hardware GPU shader underlay/overlay passes.
/// Retrieved via `ICanvas::QueryGpuPassRenderer()`.
class IGpuPassRenderer {
public:
    virtual ~IGpuPassRenderer() = default;

    /// Enables or disables GPU shader pass recording/execution on this canvas.
    virtual void SetGpuShadersEnabled(bool enabled) noexcept = 0;

    /// Returns true if GPU shader field rendering is active on this canvas.
    [[nodiscard]] virtual bool SupportsGpuShaders() const noexcept = 0;

    /// Returns true if one or more GPU shader passes were recorded in the current frame.
    [[nodiscard]] virtual bool HasActiveGpuPasses() const noexcept = 0;

    /// Returns recorded GPU shader underlay passes for the current frame (empty for inline GPU canvases).
    [[nodiscard]] virtual keel::ArrayRef<GpuShaderPassDesc> GetGpuShaderPasses() const noexcept {
        return {};
    }

    /// Queues or executes a generic 2D GPU shader pass and optionally punches a transparent hole in a CPU layer.
    virtual bool DrawGpuShaderPass(const GpuShaderPassDesc& pass, bool punchHole = true) = 0;
};

/// Abstract 2D vector, text, and image drawing sink for rendering backends.
/// Optional CPU framebuffer operations live in `ICpuSurfaceCanvas` (`QueryCpuSurface()`) and
/// optional GPU shader passes live in `IGpuPassRenderer` (`QueryGpuPassRenderer()`).
class ICanvas {
public:
    using GpuShaderSource = guikit::GpuShaderSource;
    using GpuFloat4 = guikit::GpuFloat4;
    using GpuShaderPassDesc = guikit::GpuShaderPassDesc;

    virtual ~ICanvas() = default;

    /// Queries optional CPU-surface capability (non-null for software/hybrid framebuffer canvases like `ThorCanvas`).
    [[nodiscard]] virtual ICpuSurfaceCanvas* QueryCpuSurface() noexcept { return nullptr; }
    [[nodiscard]] virtual const ICpuSurfaceCanvas* QueryCpuSurface() const noexcept { return nullptr; }

    /// Queries optional GPU shader pass capability (`ThorCanvas`, `GlEs3Canvas`, `NullCanvas`).
    [[nodiscard]] virtual IGpuPassRenderer* QueryGpuPassRenderer() noexcept { return nullptr; }
    [[nodiscard]] virtual const IGpuPassRenderer* QueryGpuPassRenderer() const noexcept { return nullptr; }

    /// Queries optional retained offscreen layer cache capability (non-null for GPU canvases like `GlEs3Canvas`).
    [[nodiscard]] virtual IRetainedLayerCanvas* QueryRetainedLayerCanvas() noexcept { return nullptr; }
    [[nodiscard]] virtual const IRetainedLayerCanvas* QueryRetainedLayerCanvas() const noexcept { return nullptr; }

    // Non-virtual capability forwarding helpers (zero vtable bloat)
    [[nodiscard]] bool UsesCpuFramebuffer() const noexcept { return QueryCpuSurface() != nullptr; }

    [[nodiscard]] SurfacePixelFormat GetPixelFormat() const noexcept {
        const auto* cpu = QueryCpuSurface();
        return cpu ? cpu->GetPixelFormat() : SurfacePixelFormat::ABGR8888_Premul;
    }

    void SetTarget(keel::u32* buffer, keel::u32 width, keel::u32 height, keel::u32 stride) {
        if (auto* cpu = QueryCpuSurface()) {
            cpu->SetTarget(buffer, width, height, stride);
        }
    }

    bool CaptureRegion(Rect rect, keel::Array<keel::u32>& outPixels, keel::u32& outW, keel::u32& outH) {
        auto* cpu = QueryCpuSurface();
        return cpu ? cpu->CaptureRegion(rect, outPixels, outW, outH) : false;
    }

    bool RestoreRegion(Rect rect, PixelRef pixels) {
        auto* cpu = QueryCpuSurface();
        return cpu ? cpu->RestoreRegion(rect, pixels) : false;
    }

    void SetGpuShadersEnabled(bool enabled) noexcept {
        if (auto* gpu = QueryGpuPassRenderer()) {
            gpu->SetGpuShadersEnabled(enabled);
        }
    }

    [[nodiscard]] bool SupportsGpuShaders() const noexcept {
        const auto* gpu = QueryGpuPassRenderer();
        return gpu ? gpu->SupportsGpuShaders() : false;
    }

    [[nodiscard]] bool HasActiveGpuPasses() const noexcept {
        const auto* gpu = QueryGpuPassRenderer();
        return gpu ? gpu->HasActiveGpuPasses() : false;
    }

    [[nodiscard]] keel::ArrayRef<GpuShaderPassDesc> GetGpuShaderPasses() const noexcept {
        const auto* gpu = QueryGpuPassRenderer();
        return gpu ? gpu->GetGpuShaderPasses() : keel::ArrayRef<GpuShaderPassDesc>{};
    }

    bool DrawGpuShaderPass(const GpuShaderPassDesc& pass, bool punchHole = true) {
        auto* gpu = QueryGpuPassRenderer();
        return gpu ? gpu->DrawGpuShaderPass(pass, punchHole) : false;
    }

    /// Loads a TrueType/OpenType font from a virtual asset path or filesystem path for the specified `FontStyle` slot.
    virtual bool LoadFontFile(keel::StringRef /*path*/, FontStyle /*style*/ = FontStyle::Regular) {
        return false;
    }

    /// Loads a TrueType/OpenType font directly from an in-memory buffer for the specified `FontStyle` slot.
    virtual bool LoadFontMemory(
        keel::StringRef /*name*/,
        keel::ArrayRef<keel::u8> /*data*/,
        FontStyle /*style*/ = FontStyle::Regular,
        keel::StringRef /*mimeType*/ = "ttf"
    ) {
        return false;
    }

    /// Appends a fallback font face from memory used when primary style faces lack a glyph (e.g. CJK, symbols, math).
    virtual bool AddFallbackFontMemory(
        keel::ArrayRef<keel::u8> /*data*/,
        bool /*copyData*/ = true
    ) {
        return false;
    }

    /// Clears all registered fallback font faces.
    virtual void ClearFallbackFonts() noexcept {}

    /// Prepares the canvas for a new frame with dimensions and optional DPI / UI scale factor.
    virtual void Begin(keel::u32 width, keel::u32 height, keel::f32 scale = 1.0f) = 0;

    /// Finalizes and commits all recorded rendering commands.
    virtual void End() = 0;

    /// Submits a recorded `DrawList` to this canvas (defaults to replaying commands in order).
    virtual void Submit(const DrawList& list);

    /// Returns the current number of physical pixels per logical unit, including any pushed transforms.
    [[nodiscard]] virtual keel::f32 GetScale() const noexcept = 0;

    /// Returns the composed affine transform mapping current logical coordinates directly
    /// into physical framebuffer pixels: `p_px = GetPixelTransform().Apply(p_logical)`.
    [[nodiscard]] virtual Transform2D GetPixelTransform() const noexcept {
        return Transform2D{GetScale(), Vec2{0.0f, 0.0f}};
    }

    /// Sets or overrides the current canvas scale factor.
    virtual void SetScale(keel::f32 scale) = 0;

    /// Enters a local coordinate system. Must be balanced by `PopTransform()`.
    virtual void PushTransform(const Transform2D& transform) = 0;

    /// Leaves the innermost transform pushed with `PushTransform()`.
    virtual void PopTransform() = 0;

    /// Human-readable backend identifier name (e.g. "ThorVG (Vector Software)", "OpenGL 3.3 Core (Native GPU)").
    [[nodiscard]] virtual keel::StringRef GetBackendName() const noexcept = 0;

    /// Clears the entire canvas surface or a targeted sub-rectangle to a specified background color.
    virtual void Clear(Color color, keel::Optional<Rect> rect = keel::kNullOpt) = 0;

    /// Returns true if this canvas natively clips arbitrary primitives against rounded-rectangle clips (`PushRoundedClip`).
    [[nodiscard]] virtual bool SupportsRoundedClip() const noexcept { return false; }

    /// Pushes a rectangular clipping boundary.
    virtual void PushClip(Rect clipRect) = 0;

    /// Pushes a rounded-rectangle clipping boundary (balanced by `PopClip()`).
    /// Backends without native rounded clipping fall back to rectangular `PushClip(clipRect)`.
    virtual void PushRoundedClip(Rect clipRect, keel::f32 cornerRadius) {
        keel::unused(cornerRadius);
        PushClip(clipRect);
    }

    /// Restores the previous clipping boundary.
    virtual void PopClip() = 0;

    /// Draws a solid axis-aligned rectangle.
    virtual void DrawRect(Rect rect, Color fill) = 0;

    /// Draws a rounded rectangle with optional fill, stroke, and corner radius.
    virtual void DrawRoundRect(
        Rect rect,
        keel::f32 radius,
        Color fill,
        Color stroke = Color(0, 0, 0, 0),
        keel::f32 strokeWidth = 0.0f
    ) = 0;

    /// Measures the dimensions of a single-line text string using backend font metrics.
    virtual Vec2 MeasureText(keel::StringRef text, keel::f32 fontSize) = 0;

    /// Measures the dimensions of a styled single-line text string (Bold, Italic, Monospace).
    virtual Vec2 MeasureTextStyled(keel::StringRef text, keel::f32 fontSize, FontStyle /*style*/) {
        return MeasureText(text, fontSize);
    }

    /// Returns the vertical typographic line height for the specified font size according to backend font metrics.
    [[nodiscard]] virtual keel::f32 GetLineHeight(keel::f32 fontSize) = 0;

    /// Draws a single-line text string with specified font size and color.
    virtual void DrawText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) = 0;

    /// Draws a single-line text string with typographic style and optional rotation angle in degrees.
    virtual void DrawTextStyled(
        keel::StringRef text,
        Vec2 pos,
        keel::f32 fontSize,
        Color color,
        FontStyle /*style*/,
        keel::f32 /*angleDeg*/ = 0.0f
    ) {
        DrawText(text, pos, fontSize, color);
    }

    /// Draws text constrained within a bounding rectangle with horizontal and vertical alignment factors [0..1].
    virtual void DrawTextBox(
        keel::StringRef text,
        Rect bounds,
        keel::f32 fontSize,
        Color color,
        keel::f32 alignX = 0.0f,
        keel::f32 alignY = 0.5f
    ) = 0;

    /// Draws styled text constrained within a bounding rectangle with horizontal and vertical alignment factors [0..1].
    virtual void DrawTextBoxStyled(
        keel::StringRef text,
        Rect bounds,
        keel::f32 fontSize,
        Color color,
        FontStyle /*style*/,
        keel::f32 alignX = 0.0f,
        keel::f32 alignY = 0.5f
    ) {
        DrawTextBox(text, bounds, fontSize, color, alignX, alignY);
    }

    /// Convenience overload of DrawTextBox with explicit FontStyle.
    void DrawTextBox(
        keel::StringRef text,
        Rect bounds,
        keel::f32 fontSize,
        Color color,
        keel::f32 alignX,
        keel::f32 alignY,
        FontStyle style
    ) {
        DrawTextBoxStyled(text, bounds, fontSize, color, style, alignX, alignY);
    }

    /// Sets the active default typographic style used by zone-scoped `MeasureDefaultText` / `DrawDefaultText*` / `DrawListRecorder` calls.
    void SetDefaultFontStyle(FontStyle style) noexcept { m_defaultFontStyle = style; }

    /// Returns the active default typographic style (`FontStyle::Regular` unless overridden by a `Monospace` theme/zone).
    [[nodiscard]] FontStyle GetDefaultFontStyle() const noexcept { return m_defaultFontStyle; }

    /// RAII scope guard temporarily overriding `GetDefaultFontStyle()` on a canvas (safe with `nullptr`).
    class ScopedDefaultFont {
    public:
        ScopedDefaultFont(ICanvas* canvas, FontStyle style) noexcept
            : m_canvas(canvas)
            , m_prev(canvas != nullptr ? canvas->GetDefaultFontStyle() : FontStyle::Regular) {
            if (m_canvas != nullptr) {
                m_canvas->SetDefaultFontStyle(style);
            }
        }
        ~ScopedDefaultFont() noexcept {
            if (m_canvas != nullptr) {
                m_canvas->SetDefaultFontStyle(m_prev);
            }
        }
        ScopedDefaultFont(const ScopedDefaultFont&) = delete;
        ScopedDefaultFont& operator=(const ScopedDefaultFont&) = delete;

    private:
        ICanvas* m_canvas{nullptr};
        FontStyle m_prev{FontStyle::Regular};
    };

    /// Measures single-line text using `GetDefaultFontStyle()` (`MeasureText` for `Regular`, `MeasureTextStyled` otherwise).
    [[nodiscard]] Vec2 MeasureDefaultText(keel::StringRef text, keel::f32 fontSize) {
        return (m_defaultFontStyle == FontStyle::Regular)
            ? MeasureText(text, fontSize)
            : MeasureTextStyled(text, fontSize, m_defaultFontStyle);
    }

    /// Draws single-line text using `GetDefaultFontStyle()`.
    void DrawDefaultText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) {
        if (m_defaultFontStyle == FontStyle::Regular) {
            DrawText(text, pos, fontSize, color);
        } else {
            DrawTextStyled(text, pos, fontSize, color, m_defaultFontStyle, 0.0f);
        }
    }

    /// Draws box-aligned text using `GetDefaultFontStyle()`.
    void DrawDefaultTextBox(
        keel::StringRef text,
        Rect bounds,
        keel::f32 fontSize,
        Color color,
        keel::f32 alignX = 0.0f,
        keel::f32 alignY = 0.5f
    ) {
        if (m_defaultFontStyle == FontStyle::Regular) {
            DrawTextBox(text, bounds, fontSize, color, alignX, alignY);
        } else {
            DrawTextBoxStyled(text, bounds, fontSize, color, m_defaultFontStyle, alignX, alignY);
        }
    }

    /// Draws a soft Gaussian drop shadow for a rounded rectangle.
    virtual void DrawShadow(
        Rect rect,
        keel::f32 cornerRadius,
        keel::f32 blurRadius,
        Vec2 offset = {0.0f, 4.0f},
        Color color = Color(0, 0, 0, 96),
        keel::f32 spread = 0.0f
    );

    /// Returns true if this canvas supports real-time GPU backdrop blur & refractive glass.
    [[nodiscard]] virtual bool SupportsBackdropBlur() const noexcept { return false; }

    /// Draws a frosted / refractive glass rounded rectangle sampling the live backdrop underneath.
    /// Default fallback for CPU / headless canvases renders a readable translucent tinted surface with specular rim.
    virtual void DrawGlassRect(Rect rect, keel::f32 radius, const GlassParams& params);

    /// Draws a rounded rectangle filled with a multi-stop Linear or Radial gradient and optional solid or gradient stroke.
    /// Default fallback renders an averaged-color rounded rectangle for minimal custom canvases.
    virtual void DrawGradientRoundRect(
        Rect rect,
        keel::f32 radius,
        const Gradient& fill,
        Color stroke = Color(0, 0, 0, 0),
        keel::f32 strokeWidth = 0.0f,
        keel::Optional<const Gradient&> strokeGradient = keel::kNullOpt
    );

    /// Draws a line segment between two points.
    virtual void DrawLine(Vec2 p1, Vec2 p2, Color color, keel::f32 strokeWidth = 1.0f) = 0;

    /// Draws a smooth circular arc (angles in radians: 0 = +X right, increasing clockwise in screen space).
    virtual void DrawArc(
        Vec2 center,
        keel::f32 radius,
        keel::f32 startAngleRad,
        keel::f32 endAngleRad,
        Color color,
        keel::f32 strokeWidth = 1.5f,
        bool roundCaps = true
    );

    /// Draws a filled and/or stroked triangle defined by three points.
    virtual void DrawTriangle(
        Vec2 p1,
        Vec2 p2,
        Vec2 p3,
        Color fill,
        Color stroke = Color(0, 0, 0, 0),
        keel::f32 strokeWidth = 0.0f
    ) {
        if (fill.a > 0) {
            DrawLine(p1, p2, fill, 1.0f);
            DrawLine(p2, p3, fill, 1.0f);
            DrawLine(p3, p1, fill, 1.0f);
        }
        if (stroke.a > 0 && strokeWidth > 0.0f) {
            DrawLine(p1, p2, stroke, strokeWidth);
            DrawLine(p2, p3, stroke, strokeWidth);
            DrawLine(p3, p1, stroke, strokeWidth);
        }
    }

    /// Draws a batch of non-indexed 2D triangles (`vertices.size()` multiple of 3) with per-vertex RGBA colors.
    virtual void DrawTriangles(keel::ArrayRef<ColoredVertex2D> vertices) {
        const keel::usize n = vertices.size();
        for (keel::usize i = 0u; i + 2u < n; i += 3u) {
            const Color& c0 = vertices[i].color;
            const Color& c1 = vertices[i + 1u].color;
            const Color& c2 = vertices[i + 2u].color;
            const Color avg(
                keel::as<keel::u8>((keel::u32(c0.r) + keel::u32(c1.r) + keel::u32(c2.r)) / 3u),
                keel::as<keel::u8>((keel::u32(c0.g) + keel::u32(c1.g) + keel::u32(c2.g)) / 3u),
                keel::as<keel::u8>((keel::u32(c0.b) + keel::u32(c1.b) + keel::u32(c2.b)) / 3u),
                keel::as<keel::u8>((keel::u32(c0.a) + keel::u32(c1.a) + keel::u32(c2.a)) / 3u)
            );
            DrawTriangle(vertices[i].pos, vertices[i + 1u].pos, vertices[i + 2u].pos, avg);
        }
    }

    /// Draws a 3D scene pass using a hardware depth buffer on GPU canvases or a software painter's-algorithm fallback on CPU canvases.
    virtual void DrawScene3D(const Scene3DPassDesc& scene);

    /// Draws an arbitrary 2D vector path (polygons with interior holes, compound polylines, Bezier curves).
    virtual void DrawPath(const VectorPath& path, const PathPaint& paint) {
        if (path.Empty()) return;
        const Color col = (paint.renderStroke && paint.strokeColor.a > 0) ? paint.strokeColor : paint.fillColor;
        const keel::f32 sw = (paint.renderStroke && paint.strokeWidthPx > 0.0f) ? paint.strokeWidthPx : 1.0f;
        if (col.a == 0) return;

        Vec2 startPt{};
        Vec2 curPt{};
        bool hasSubpath = false;
        keel::usize ptIdx = 0;
        const keel::usize numPts = path.points.size();
        for (PathVerb verb : path.verbs) {
            switch (verb) {
                case PathVerb::MoveTo:
                    if (ptIdx < numPts) {
                        startPt = path.points[ptIdx++];
                        curPt = startPt;
                        hasSubpath = true;
                    }
                    break;
                case PathVerb::LineTo:
                    if (ptIdx < numPts) {
                        const Vec2 nextPt = path.points[ptIdx++];
                        if (hasSubpath) {
                            DrawLine(curPt, nextPt, col, sw);
                        }
                        curPt = nextPt;
                        hasSubpath = true;
                    }
                    break;
                case PathVerb::CubicTo:
                    if (ptIdx + 2 < numPts) {
                        const Vec2 endPt = path.points[ptIdx + 2];
                        ptIdx += 3;
                        if (hasSubpath) {
                            DrawLine(curPt, endPt, col, sw);
                        }
                        curPt = endPt;
                        hasSubpath = true;
                    }
                    break;
                case PathVerb::Close:
                    if (hasSubpath) {
                        DrawLine(curPt, startPt, col, sw);
                        curPt = startPt;
                    }
                    break;
            }
        }
    }

    /// Queries the natural (unscaled) dimensions of a vector/raster image (SVG, PNG, JPG, or inline <svg>).
    virtual Vec2 GetImageSize(keel::StringRef /*source*/) {
        return {0.0f, 0.0f};
    }

    /// Draws a vector or raster image (SVG, PNG, JPG, or inline <svg>) stretched to `destRect`.
    virtual bool DrawImage(
        keel::StringRef /*source*/,
        Rect /*destRect*/,
        keel::f32 /*cornerRadius*/ = 0.0f,
        keel::u8 /*opacity*/ = 255
    ) {
        return false;
    }

    /// Draws a vector or raster image as a monochrome alpha mask filled with `tint`
    /// (the image's alpha channel defines the silhouette; source RGB channels are ignored).
    virtual bool DrawImageMask(
        keel::StringRef source,
        Rect destRect,
        Color tint,
        keel::f32 cornerRadius = 0.0f
    ) {
        return DrawImage(source, destRect, cornerRadius, tint.a);
    }

    /// Draws an in-memory 32-bit ABGR8888 2D raster view (`width x height`) stretched to `destRect`.
    virtual bool DrawPixels(
        PixelRef pixels,
        Rect destRect,
        keel::f32 cornerRadius = 0.0f,
        keel::u8 opacity = 255
    ) {
        keel::unused(cornerRadius);
        if (pixels.Empty() || opacity == 0 || destRect.w <= 0.0f || destRect.h <= 0.0f) {
            return false;
        }
        const keel::u32 width = pixels.Width();
        const keel::u32 height = pixels.Height();
        const keel::f32 cw = destRect.w / keel::as<keel::f32>(width);
        const keel::f32 ch = destRect.h / keel::as<keel::f32>(height);
        for (keel::u32 y = 0; y < height; ++y) {
            const keel::f32 ry = destRect.y + keel::as<keel::f32>(y) * ch;
            const auto row = pixels.Row(y);
            for (keel::u32 x = 0; x < width; ++x) {
                const keel::u32 px = row[x];
                const keel::u8 r = keel::as<keel::u8>(px & 0xFFu);
                const keel::u8 g = keel::as<keel::u8>((px >> 8) & 0xFFu);
                const keel::u8 b = keel::as<keel::u8>((px >> 16) & 0xFFu);
                const keel::u8 a = keel::as<keel::u8>(((px >> 24) & 0xFFu) * opacity / 255u);
                DrawRect(Rect(destRect.x + keel::as<keel::f32>(x) * cw, ry, cw + 0.5f, ch + 0.5f), Color(r, g, b, a));
            }
        }
        return true;
    }

    /// Returns true if `(cacheKey, generation)` is already resident in the backend's hardware texture
    /// cache with matching `(width, height)` (or any non-zero dimensions when `width == 0 && height == 0`),
    /// pinning it as used in the current frame so `DrawListRecorder` can skip copying pixel payloads.
    [[nodiscard]] virtual bool IsCachedPixelsValid(
        keel::u64 /*cacheKey*/,
        keel::u64 /*generation*/,
        keel::u32 /*width*/ = 0u,
        keel::u32 /*height*/ = 0u
    ) const noexcept {
        return false;
    }

    /// Draws an in-memory 32-bit ABGR8888 2D raster view identified by `(cacheKey, generation)`.
    /// GPU backends retain a hardware texture for `cacheKey` and skip re-uploading when `generation`
    /// and dimensions match; CPU backends fall back directly to `DrawPixels`.
    virtual bool DrawCachedPixels(
        keel::u64 cacheKey,
        keel::u64 generation,
        PixelRef pixels,
        Rect destRect,
        keel::f32 cornerRadius = 0.0f,
        keel::u8 opacity = 255
    ) {
        keel::unused(cacheKey, generation);
        return DrawPixels(pixels, destRect, cornerRadius, opacity);
    }

    /// Draws a hardware or memory texture (e.g. SDL_Texture* handle or image id).
    virtual void DrawTexture(
        keel::u64 /*textureId*/,
        Rect /*destRect*/,
        keel::Optional<Rect> /*srcRect*/ = keel::kNullOpt,
        Color /*tint*/ = Color(255, 255, 255, 255)
    ) {}

    /// Releases regenerable internal glyph, shape, image, and scratch caches when a canvas goes idle.
    virtual void TrimCaches() noexcept {}

    /// Reads physical framebuffer pixels `[x .. x+w) x [y .. y+h)` (top-left origin) as straight-alpha
    /// RGBA8888 (`0xAABBGGRR` on little-endian: byte 0 = R, 1 = G, 2 = B, 3 = A).
    [[nodiscard]] virtual bool ReadPixelsRgba(
        keel::u32 x,
        keel::u32 y,
        keel::u32 w,
        keel::u32 h,
        keel::MutArrayRef<keel::u32> outRgba
    ) {
        keel::unused(x, y, w, h, outRgba);
        return false;
    }

    /// Optional asynchronous hardware GPU frame execution time in milliseconds (e.g. via OpenGL `GL_TIME_ELAPSED`).
    /// Returns `keel::kNullOpt` on software canvases or when hardware timer queries are unavailable.
    [[nodiscard]] virtual keel::Optional<keel::f32> GetLastGpuFrameTimeMs() const noexcept {
        return keel::kNullOpt;
    }

    /// Returns the active text rasterizer backend name (e.g. "ThorVG", "FreeType", "keel::font").
    [[nodiscard]] virtual keel::StringRef GetTextEngineName() const noexcept { return "Default"; }

    /// Returns true if the active text rasterizer honors `TextRenderSettings::hinting`.
    [[nodiscard]] virtual bool SupportsFontHinting() const noexcept { return false; }

    /// Configures text anti-aliasing, hinting, gamma-corrected blending, contrast, and stem darkening.
    virtual void SetTextRenderSettings(const TextRenderSettings& /*settings*/) noexcept {}

    /// Returns the active text rendering quality settings.
    [[nodiscard]] virtual const TextRenderSettings& GetTextRenderSettings() const noexcept {
        static constexpr TextRenderSettings kDefault{};
        return kDefault;
    }

private:
    FontStyle m_defaultFontStyle{FontStyle::Regular};
};

} // namespace guikit
