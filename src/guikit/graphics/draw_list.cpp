#include "guikit/graphics/draw_list.hpp"

#include "guikit/style/metrics.hpp"
#include "keel/algo.h"
#include "keel/memory.h"
#include "keel/utf8.h"

namespace guikit {

void ICanvas::Submit(const DrawList& list) {
    list.Replay(*this);
}

void ICanvas::DrawScene3D(const Scene3DPassDesc& scene) {
    if (scene.viewportRect.w <= 0.0f || scene.viewportRect.h <= 0.0f) return;
    if (scene.opaqueVertices.empty() && scene.lines.empty() && scene.translucentTris.empty()) return;

    struct FallbackPrim {
        keel::f32 depth{0.0f};
        bool isLine{false};
        keel::usize index{0u};
    };

    const keel::usize opaqueTriCount = scene.opaqueIndices.empty()
        ? (scene.opaqueVertices.size() / 3u)
        : (scene.opaqueIndices.size() / 3u);
    const keel::usize transTriCount = scene.translucentTris.size() / 3u;
    const keel::usize lineCount = scene.lines.size();

    keel::Array<FallbackPrim> order;
    order.reserve(opaqueTriCount + transTriCount + lineCount);

    for (keel::usize t = 0u; t < opaqueTriCount; ++t) {
        const keel::u32 i0 = scene.opaqueIndices.empty() ? keel::as<keel::u32>(t * 3u + 0u) : scene.opaqueIndices[t * 3u + 0u];
        const keel::u32 i1 = scene.opaqueIndices.empty() ? keel::as<keel::u32>(t * 3u + 1u) : scene.opaqueIndices[t * 3u + 1u];
        const keel::u32 i2 = scene.opaqueIndices.empty() ? keel::as<keel::u32>(t * 3u + 2u) : scene.opaqueIndices[t * 3u + 2u];
        if (i0 >= scene.opaqueVertices.size() || i1 >= scene.opaqueVertices.size() || i2 >= scene.opaqueVertices.size()) continue;
        const keel::f32 d = (scene.opaqueVertices[i0].depth + scene.opaqueVertices[i1].depth + scene.opaqueVertices[i2].depth) * (1.0f / 3.0f);
        order.push_back(FallbackPrim{d, false, t});
    }
    for (keel::usize l = 0u; l < lineCount; ++l) {
        const keel::f32 d = 0.5f * (scene.lines[l].depth0 + scene.lines[l].depth1);
        order.push_back(FallbackPrim{d, true, l});
    }

    keel::sort(order.begin(), order.end(), [](const FallbackPrim& a, const FallbackPrim& b) noexcept {
        return a.depth < b.depth;
    });

    PushClip(scene.viewportRect);
    keel::Array<ColoredVertex2D> triBatch;
    triBatch.reserve(3u * 64u);
    auto flushTriBatch = [&]() {
        if (!triBatch.empty()) {
            DrawTriangles(triBatch.as_ref());
            triBatch.clear();
        }
    };

    for (const FallbackPrim& fp : order) {
        if (!fp.isLine) {
            const keel::usize t = fp.index;
            const keel::u32 i0 = scene.opaqueIndices.empty() ? keel::as<keel::u32>(t * 3u + 0u) : scene.opaqueIndices[t * 3u + 0u];
            const keel::u32 i1 = scene.opaqueIndices.empty() ? keel::as<keel::u32>(t * 3u + 1u) : scene.opaqueIndices[t * 3u + 1u];
            const keel::u32 i2 = scene.opaqueIndices.empty() ? keel::as<keel::u32>(t * 3u + 2u) : scene.opaqueIndices[t * 3u + 2u];
            const Vertex3D& v0 = scene.opaqueVertices[i0];
            const Vertex3D& v1 = scene.opaqueVertices[i1];
            const Vertex3D& v2 = scene.opaqueVertices[i2];
            triBatch.push_back(ColoredVertex2D{v0.pos, v0.color});
            triBatch.push_back(ColoredVertex2D{v1.pos, v1.color});
            triBatch.push_back(ColoredVertex2D{v2.pos, v2.color});
        } else {
            flushTriBatch();
            const Line3D& ln = scene.lines[fp.index];
            DrawLine(ln.p0, ln.p1, ln.color, ln.width);
        }
    }
    for (keel::usize t = 0u; t < transTriCount; ++t) {
        const Vertex3D& v0 = scene.translucentTris[t * 3u + 0u];
        const Vertex3D& v1 = scene.translucentTris[t * 3u + 1u];
        const Vertex3D& v2 = scene.translucentTris[t * 3u + 2u];
        triBatch.push_back(ColoredVertex2D{v0.pos, v0.color});
        triBatch.push_back(ColoredVertex2D{v1.pos, v1.color});
        triBatch.push_back(ColoredVertex2D{v2.pos, v2.color});
    }
    flushTriBatch();
    PopClip();
}

void DrawList::Reset(keel::Arena* externalArena) noexcept {
    m_commands.clear();
    m_externalArena = externalArena;
    if (!m_externalArena) {
        m_ownedArena.reset();
    }
}

keel::StringRef DrawList::CopyString(keel::StringRef s) {
    if (s.empty()) {
        return {};
    }
    char* buf = ActiveArena().alloc_array<char>(s.size());
    if (!buf) {
        return {};
    }
    keel::mem_copy(buf, s.data(), s.size());
    return {buf, s.size()};
}

void DrawList::PushClear(Color color, keel::Optional<Rect> rect) {
    DrawCommand cmd{};
    cmd.type = DrawCommandType::Clear;
    cmd.color = color;
    cmd.flag = rect.has_value();
    if (rect.has_value()) {
        cmd.rect = *rect;
    }
    m_commands.push_back(cmd);
}

void DrawList::PushClip(Rect clipRect, keel::f32 cornerRadius) {
    DrawCommand cmd{};
    cmd.type = DrawCommandType::PushClip;
    cmd.rect = clipRect;
    cmd.p0 = cornerRadius;
    m_commands.push_back(cmd);
}

void DrawList::PopClip() {
    DrawCommand cmd{};
    cmd.type = DrawCommandType::PopClip;
    m_commands.push_back(cmd);
}

void DrawList::PushTransform(const Transform2D& transform) {
    DrawCommand cmd{};
    cmd.type = DrawCommandType::PushTransform;
    cmd.p0 = transform.scale;
    cmd.p1 = transform.offset.x;
    cmd.p2 = transform.offset.y;
    m_commands.push_back(cmd);
}

void DrawList::PopTransform() {
    DrawCommand cmd{};
    cmd.type = DrawCommandType::PopTransform;
    m_commands.push_back(cmd);
}

void DrawList::PushRect(Rect rect, Color fill) {
    if (fill.a == 0u || rect.w <= 0.0f || rect.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.rect = rect;
    cmd.color = fill;
    m_commands.push_back(cmd);
}

void DrawList::PushRoundRect(Rect rect, keel::f32 radius, Color fill, Color stroke, keel::f32 strokeWidth) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    if (fill.a == 0u && (stroke.a == 0u || strokeWidth <= 0.0f)) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawRoundRect;
    cmd.rect = rect;
    cmd.color = fill;
    cmd.strokeColor = stroke;
    cmd.p0 = radius;
    cmd.p1 = strokeWidth;
    m_commands.push_back(cmd);
}

void DrawList::PushShadow(Rect rect, keel::f32 cornerRadius, keel::f32 blurRadius, Vec2 offset, Color color, keel::f32 spread) {
    if (color.a == 0u || rect.w <= 0.0f || rect.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawShadow;
    cmd.rect = rect;
    cmd.color = color;
    cmd.p0 = cornerRadius;
    cmd.p1 = blurRadius;
    cmd.p2 = offset.x;
    cmd.p3 = offset.y;
    cmd.auxRect.x = spread;
    m_commands.push_back(cmd);
}

void DrawList::PushGlassRect(Rect rect, keel::f32 radius, const GlassParams& params) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    auto* payload = ActiveArena().alloc_array<GlassParams>(1u);
    if (!payload) return;
    *payload = params;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawGlassRect;
    cmd.rect = rect;
    cmd.p0 = radius;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushGradientRoundRect(
    Rect rect,
    keel::f32 radius,
    const Gradient& fill,
    Color stroke,
    keel::f32 strokeWidth,
    keel::Optional<const Gradient&> strokeGradient
) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    const bool hasFill = fill.HasVisibleColor();
    const bool hasStrokeGrad = (strokeGradient.has_value() && strokeGradient->HasVisibleColor());
    const bool hasStroke = (strokeWidth > 0.0f) && (stroke.a > 0u || hasStrokeGrad);
    if (!hasFill && !hasStroke) return;
    auto* payload = ActiveArena().alloc_array<DrawGradientPayload>(1u);
    if (!payload) return;
    payload->fill = fill;
    payload->hasStrokeGradient = hasStrokeGrad;
    if (hasStrokeGrad) {
        payload->strokeGradient = *strokeGradient;
    }
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawGradientRoundRect;
    cmd.rect = rect;
    cmd.strokeColor = stroke;
    cmd.p0 = radius;
    cmd.p1 = strokeWidth;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) {
    if (text.empty() || fontSize <= 0.0f || color.a == 0u) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawText;
    cmd.text = CopyString(text);
    cmd.rect = Rect(pos.x, pos.y, 0.0f, 0.0f);
    cmd.p0 = fontSize;
    cmd.color = color;
    m_commands.push_back(cmd);
}

void DrawList::PushTextStyled(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color, FontStyle style, keel::f32 angleDeg) {
    if (text.empty() || fontSize <= 0.0f || color.a == 0u) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawTextStyled;
    cmd.text = CopyString(text);
    cmd.rect = Rect(pos.x, pos.y, 0.0f, 0.0f);
    cmd.p0 = fontSize;
    cmd.p1 = angleDeg;
    cmd.fontStyle = style;
    cmd.color = color;
    m_commands.push_back(cmd);
}

void DrawList::PushTextBox(keel::StringRef text, Rect bounds, keel::f32 fontSize, Color color, keel::f32 alignX, keel::f32 alignY) {
    if (text.empty() || fontSize <= 0.0f || color.a == 0u || bounds.w <= 0.0f || bounds.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawTextBox;
    cmd.text = CopyString(text);
    cmd.rect = bounds;
    cmd.p0 = fontSize;
    cmd.p1 = alignX;
    cmd.p2 = alignY;
    cmd.color = color;
    m_commands.push_back(cmd);
}

void DrawList::PushTextBoxStyled(keel::StringRef text, Rect bounds, keel::f32 fontSize, Color color, FontStyle style, keel::f32 alignX, keel::f32 alignY) {
    if (text.empty() || fontSize <= 0.0f || color.a == 0u || bounds.w <= 0.0f || bounds.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawTextBoxStyled;
    cmd.text = CopyString(text);
    cmd.rect = bounds;
    cmd.p0 = fontSize;
    cmd.p1 = alignX;
    cmd.p2 = alignY;
    cmd.fontStyle = style;
    cmd.color = color;
    m_commands.push_back(cmd);
}

void DrawList::PushLine(Vec2 p1, Vec2 p2, Color color, keel::f32 strokeWidth) {
    if (color.a == 0u || strokeWidth <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawLine;
    cmd.rect = Rect(p1.x, p1.y, p2.x, p2.y);
    cmd.color = color;
    cmd.p0 = strokeWidth;
    m_commands.push_back(cmd);
}

void DrawList::PushArc(Vec2 center, keel::f32 radius, keel::f32 startAngleRad, keel::f32 endAngleRad, Color color, keel::f32 strokeWidth, bool roundCaps) {
    if (color.a == 0u || radius <= 0.0f || strokeWidth <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawArc;
    cmd.rect = Rect(center.x, center.y, radius, strokeWidth);
    cmd.p0 = startAngleRad;
    cmd.p1 = endAngleRad;
    cmd.flag = roundCaps;
    cmd.color = color;
    m_commands.push_back(cmd);
}

void DrawList::PushTriangle(Vec2 p1, Vec2 p2, Vec2 p3, Color fill, Color stroke, keel::f32 strokeWidth) {
    if (fill.a == 0u && (stroke.a == 0u || strokeWidth <= 0.0f)) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawTriangle;
    cmd.rect = Rect(p1.x, p1.y, p2.x, p2.y);
    cmd.auxRect = Rect(p3.x, p3.y, 0.0f, 0.0f);
    cmd.color = fill;
    cmd.strokeColor = stroke;
    cmd.p0 = strokeWidth;
    m_commands.push_back(cmd);
}

void DrawList::PushTriangles(keel::ArrayRef<ColoredVertex2D> vertices) {
    const keel::usize triVerts = (vertices.size() / 3u) * 3u;
    if (triVerts == 0u) return;
    keel::Arena& arena = ActiveArena();
    auto* payload = arena.alloc_array<DrawTrianglesPayload>(1u);
    ColoredVertex2D* buf = arena.alloc_array<ColoredVertex2D>(triVerts);
    if (!payload || !buf) return;
    keel::mem_copy(buf, vertices.data(), triVerts * sizeof(ColoredVertex2D));
    payload->vertices = keel::ArrayRef<ColoredVertex2D>(buf, triVerts);

    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawTriangles;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushScene3D(const Scene3DPassDesc& scene) {
    if (scene.viewportRect.w <= 0.0f || scene.viewportRect.h <= 0.0f) return;
    if (scene.opaqueVertices.empty() && scene.lines.empty() && scene.translucentTris.empty()) return;
    keel::Arena& arena = ActiveArena();
    auto* payload = arena.alloc_array<DrawScene3DPayload>(1u);
    if (!payload) return;
    Scene3DPassDesc copy{};
    copy.viewportRect = scene.viewportRect;
    if (!scene.opaqueVertices.empty()) {
        Vertex3D* buf = arena.alloc_array<Vertex3D>(scene.opaqueVertices.size());
        if (!buf) return;
        keel::mem_copy(buf, scene.opaqueVertices.data(), scene.opaqueVertices.size() * sizeof(Vertex3D));
        copy.opaqueVertices = keel::ArrayRef<Vertex3D>(buf, scene.opaqueVertices.size());
    }
    if (!scene.opaqueIndices.empty()) {
        keel::u32* buf = arena.alloc_array<keel::u32>(scene.opaqueIndices.size());
        if (!buf) return;
        keel::mem_copy(buf, scene.opaqueIndices.data(), scene.opaqueIndices.size() * sizeof(keel::u32));
        copy.opaqueIndices = keel::ArrayRef<keel::u32>(buf, scene.opaqueIndices.size());
    }
    if (!scene.lines.empty()) {
        Line3D* buf = arena.alloc_array<Line3D>(scene.lines.size());
        if (!buf) return;
        keel::mem_copy(buf, scene.lines.data(), scene.lines.size() * sizeof(Line3D));
        copy.lines = keel::ArrayRef<Line3D>(buf, scene.lines.size());
    }
    if (!scene.translucentTris.empty()) {
        Vertex3D* buf = arena.alloc_array<Vertex3D>(scene.translucentTris.size());
        if (!buf) return;
        keel::mem_copy(buf, scene.translucentTris.data(), scene.translucentTris.size() * sizeof(Vertex3D));
        copy.translucentTris = keel::ArrayRef<Vertex3D>(buf, scene.translucentTris.size());
    }
    payload->desc = copy;

    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawScene3D;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushCachedLayer(keel::u64 layerKey, keel::u64 stateHash, Rect destRect, keel::f32 maxScaleRatio) {
    if (destRect.w <= 0.0f || destRect.h <= 0.0f) return;
    auto* payload = ActiveArena().alloc_array<DrawCachedLayerPayload>(1u);
    if (!payload) return;
    payload->layerKey = layerKey;
    payload->stateHash = stateHash;
    payload->maxScaleRatio = maxScaleRatio;

    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawCachedLayer;
    cmd.rect = destRect;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushPath(const VectorPath& path, const PathPaint& paint) {
    if (path.Empty()) return;
    keel::Arena& arena = ActiveArena();
    auto* payload = arena.alloc_array<DrawPathPayload>(1u);
    if (!payload) return;

    const keel::usize nVerbs = path.verbs.size();
    const keel::usize nPts = path.points.size();
    PathVerb* verbsBuf = arena.alloc_array<PathVerb>(nVerbs);
    Vec2* ptsBuf = arena.alloc_array<Vec2>(nPts);
    if (!verbsBuf || !ptsBuf) return;

    keel::mem_copy(verbsBuf, path.verbs.data(), nVerbs * sizeof(PathVerb));
    keel::mem_copy(ptsBuf, path.points.data(), nPts * sizeof(Vec2));
    payload->verbs = keel::ArrayRef<PathVerb>(verbsBuf, nVerbs);
    payload->points = keel::ArrayRef<Vec2>(ptsBuf, nPts);
    payload->paint = paint;

    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawPath;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushImage(keel::StringRef source, Rect destRect, keel::f32 cornerRadius, keel::u8 opacity) {
    if (source.empty() || opacity == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawImage;
    cmd.text = CopyString(source);
    cmd.rect = destRect;
    cmd.p0 = cornerRadius;
    cmd.opacity = opacity;
    m_commands.push_back(cmd);
}

void DrawList::PushImageMask(keel::StringRef source, Rect destRect, Color tint, keel::f32 cornerRadius) {
    if (source.empty() || tint.a == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawImageMask;
    cmd.text = CopyString(source);
    cmd.rect = destRect;
    cmd.color = tint;
    cmd.p0 = cornerRadius;
    m_commands.push_back(cmd);
}

void DrawList::PushPixels(PixelRef pixels, Rect destRect, keel::f32 cornerRadius, keel::u8 opacity, bool copyPixels) {
    if (pixels.Empty() || opacity == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) return;
    PixelRef stored = pixels;
    if (copyPixels) {
        const keel::usize count = keel::as<keel::usize>(pixels.Width()) * pixels.Height();
        keel::u32* buf = ActiveArena().alloc_array<keel::u32>(count);
        if (!buf) return;
        if (pixels.RowStride() == pixels.Width()) {
            keel::mem_copy(buf, pixels.Data(), count * sizeof(keel::u32));
        } else {
            for (keel::u32 y = 0u; y < pixels.Height(); ++y) {
                const auto row = pixels.Row(y);
                keel::mem_copy(buf + keel::as<keel::usize>(y) * pixels.Width(), row.data(), pixels.Width() * sizeof(keel::u32));
            }
        }
        stored = PixelRef(keel::ArrayRef<keel::u32>(buf, count), pixels.Width(), pixels.Height());
    }
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawPixels;
    cmd.pixels = stored;
    cmd.rect = destRect;
    cmd.p0 = cornerRadius;
    cmd.opacity = opacity;
    m_commands.push_back(cmd);
}

void DrawList::PushCachedPixels(
    keel::u64 cacheKey,
    keel::u64 generation,
    PixelRef pixels,
    Rect destRect,
    keel::f32 cornerRadius,
    keel::u8 opacity,
    bool copyPixels
) {
    if (cacheKey == 0u) {
        PushPixels(pixels, destRect, cornerRadius, opacity, copyPixels);
        return;
    }
    if (opacity == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) return;
    keel::Arena& arena = ActiveArena();
    auto* payload = arena.alloc_array<DrawCachedPixelsPayload>(1u);
    if (!payload) return;
    payload->cacheKey = cacheKey;
    payload->generation = generation;

    PixelRef stored = pixels;
    if (copyPixels && !pixels.Empty()) {
        const keel::usize count = keel::as<keel::usize>(pixels.Width()) * pixels.Height();
        keel::u32* buf = arena.alloc_array<keel::u32>(count);
        if (!buf) return;
        if (pixels.RowStride() == pixels.Width()) {
            keel::mem_copy(buf, pixels.Data(), count * sizeof(keel::u32));
        } else {
            for (keel::u32 y = 0u; y < pixels.Height(); ++y) {
                const auto row = pixels.Row(y);
                keel::mem_copy(buf + keel::as<keel::usize>(y) * pixels.Width(), row.data(), pixels.Width() * sizeof(keel::u32));
            }
        }
        stored = PixelRef(keel::ArrayRef<keel::u32>(buf, count), pixels.Width(), pixels.Height());
    }

    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawCachedPixels;
    cmd.pixels = stored;
    cmd.rect = destRect;
    cmd.p0 = cornerRadius;
    cmd.opacity = opacity;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::PushTexture(keel::u64 textureId, Rect destRect, keel::Optional<Rect> srcRect, Color tint) {
    if (textureId == 0u || tint.a == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) return;
    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawTexture;
    cmd.handle = textureId;
    cmd.rect = destRect;
    cmd.flag = srcRect.has_value();
    if (srcRect.has_value()) {
        cmd.auxRect = *srcRect;
    }
    cmd.color = tint;
    m_commands.push_back(cmd);
}

void DrawList::PushGpuShaderPass(const GpuShaderPassDesc& pass, bool punchHole) {
    auto* payload = ActiveArena().alloc_array<DrawGpuPassPayload>(1u);
    if (!payload) return;
    payload->desc = pass;
    payload->desc.shader.shaderId = CopyString(pass.shader.shaderId);
    payload->desc.shader.glslEs2 = CopyString(pass.shader.glslEs2);
    payload->punchHole = punchHole;

    DrawCommand cmd{};
    cmd.type = DrawCommandType::DrawGpuShaderPass;
    cmd.payload = payload;
    m_commands.push_back(cmd);
}

void DrawList::Replay(ICanvas& target) const {
    const ICanvas::ScopedDefaultFont regFontScope(&target, FontStyle::Regular);
    VectorPath scratchPath;
    for (const DrawCommand& cmd : m_commands) {
        switch (cmd.type) {
            case DrawCommandType::Clear:
                target.Clear(cmd.color, cmd.flag ? keel::Optional<Rect>(cmd.rect) : keel::kNullOpt);
                break;
            case DrawCommandType::PushClip:
                if (cmd.p0 > 0.0f) {
                    target.PushRoundedClip(cmd.rect, cmd.p0);
                } else {
                    target.PushClip(cmd.rect);
                }
                break;
            case DrawCommandType::PopClip:
                target.PopClip();
                break;
            case DrawCommandType::PushTransform:
                target.PushTransform(Transform2D{cmd.p0, Vec2{cmd.p1, cmd.p2}});
                break;
            case DrawCommandType::PopTransform:
                target.PopTransform();
                break;
            case DrawCommandType::DrawRect:
                target.DrawRect(cmd.rect, cmd.color);
                break;
            case DrawCommandType::DrawRoundRect:
                target.DrawRoundRect(cmd.rect, cmd.p0, cmd.color, cmd.strokeColor, cmd.p1);
                break;
            case DrawCommandType::DrawShadow:
                target.DrawShadow(cmd.rect, cmd.p0, cmd.p1, Vec2{cmd.p2, cmd.p3}, cmd.color, cmd.auxRect.x);
                break;
            case DrawCommandType::DrawGlassRect:
                if (const auto* gp = static_cast<const GlassParams*>(cmd.payload)) {
                    target.DrawGlassRect(cmd.rect, cmd.p0, *gp);
                }
                break;
            case DrawCommandType::DrawGradientRoundRect:
                if (const auto* gp = static_cast<const DrawGradientPayload*>(cmd.payload)) {
                    target.DrawGradientRoundRect(
                        cmd.rect,
                        cmd.p0,
                        gp->fill,
                        cmd.strokeColor,
                        cmd.p1,
                        gp->hasStrokeGradient ? keel::Optional<const Gradient&>(gp->strokeGradient) : keel::kNullOpt
                    );
                }
                break;
            case DrawCommandType::DrawText:
                target.DrawText(cmd.text, Vec2{cmd.rect.x, cmd.rect.y}, cmd.p0, cmd.color);
                break;
            case DrawCommandType::DrawTextStyled:
                target.DrawTextStyled(cmd.text, Vec2{cmd.rect.x, cmd.rect.y}, cmd.p0, cmd.color, cmd.fontStyle, cmd.p1);
                break;
            case DrawCommandType::DrawTextBox:
                target.DrawTextBox(cmd.text, cmd.rect, cmd.p0, cmd.color, cmd.p1, cmd.p2);
                break;
            case DrawCommandType::DrawTextBoxStyled:
                target.DrawTextBoxStyled(cmd.text, cmd.rect, cmd.p0, cmd.color, cmd.fontStyle, cmd.p1, cmd.p2);
                break;
            case DrawCommandType::DrawLine:
                target.DrawLine(Vec2{cmd.rect.x, cmd.rect.y}, Vec2{cmd.rect.w, cmd.rect.h}, cmd.color, cmd.p0);
                break;
            case DrawCommandType::DrawArc:
                target.DrawArc(Vec2{cmd.rect.x, cmd.rect.y}, cmd.rect.w, cmd.p0, cmd.p1, cmd.color, cmd.rect.h, cmd.flag);
                break;
            case DrawCommandType::DrawTriangle:
                target.DrawTriangle(
                    Vec2{cmd.rect.x, cmd.rect.y},
                    Vec2{cmd.rect.w, cmd.rect.h},
                    Vec2{cmd.auxRect.x, cmd.auxRect.y},
                    cmd.color,
                    cmd.strokeColor,
                    cmd.p0
                );
                break;
            case DrawCommandType::DrawTriangles:
                if (const auto* payload = static_cast<const DrawTrianglesPayload*>(cmd.payload)) {
                    target.DrawTriangles(payload->vertices);
                }
                break;
            case DrawCommandType::DrawScene3D:
                if (const auto* payload = static_cast<const DrawScene3DPayload*>(cmd.payload)) {
                    target.DrawScene3D(payload->desc);
                }
                break;
            case DrawCommandType::DrawCachedLayer:
                if (const auto* payload = static_cast<const DrawCachedLayerPayload*>(cmd.payload)) {
                    if (auto* lc = target.QueryRetainedLayerCanvas()) {
                        if (payload->maxScaleRatio > 1.0f) {
                            keel::discard(lc->DrawCachedLayerScaled(payload->layerKey, payload->stateHash, cmd.rect, payload->maxScaleRatio));
                        } else {
                            keel::discard(lc->DrawCachedLayer(payload->layerKey, payload->stateHash, cmd.rect));
                        }
                    }
                }
                break;
            case DrawCommandType::DrawPath:
                if (const auto* payload = static_cast<const DrawPathPayload*>(cmd.payload)) {
                    scratchPath.Clear();
                    scratchPath.verbs.resize(payload->verbs.size());
                    scratchPath.points.resize(payload->points.size());
                    if (!payload->verbs.empty()) {
                        keel::mem_copy(scratchPath.verbs.data(), payload->verbs.data(), payload->verbs.size() * sizeof(PathVerb));
                    }
                    if (!payload->points.empty()) {
                        keel::mem_copy(scratchPath.points.data(), payload->points.data(), payload->points.size() * sizeof(Vec2));
                    }
                    target.DrawPath(scratchPath, payload->paint);
                }
                break;
            case DrawCommandType::DrawImage:
                keel::discard(target.DrawImage(cmd.text, cmd.rect, cmd.p0, cmd.opacity));
                break;
            case DrawCommandType::DrawImageMask:
                keel::discard(target.DrawImageMask(cmd.text, cmd.rect, cmd.color, cmd.p0));
                break;
            case DrawCommandType::DrawPixels:
                keel::discard(target.DrawPixels(cmd.pixels, cmd.rect, cmd.p0, cmd.opacity));
                break;
            case DrawCommandType::DrawCachedPixels:
                if (const auto* payload = static_cast<const DrawCachedPixelsPayload*>(cmd.payload)) {
                    keel::discard(target.DrawCachedPixels(payload->cacheKey, payload->generation, cmd.pixels, cmd.rect, cmd.p0, cmd.opacity));
                }
                break;
            case DrawCommandType::DrawTexture:
                target.DrawTexture(cmd.handle, cmd.rect, cmd.flag ? keel::Optional<Rect>(cmd.auxRect) : keel::kNullOpt, cmd.color);
                break;
            case DrawCommandType::DrawGpuShaderPass:
                if (const auto* payload = static_cast<const DrawGpuPassPayload*>(cmd.payload)) {
                    keel::discard(target.DrawGpuShaderPass(payload->desc, payload->punchHole));
                }
                break;
        }
    }
}

// =============================================================================
// DrawListRecorder
// =============================================================================

DrawListRecorder::DrawListRecorder(DrawList& list, ICanvas* target) noexcept
    : m_list(list)
    , m_target(target)
    , m_baseTransform(target ? target->GetPixelTransform() : Transform2D{1.0f, Vec2{0.0f, 0.0f}}) {
}

void DrawListRecorder::FlushToTarget() {
    if (!m_target) {
        return;
    }
    const auto cmds = m_list.Commands();
    if (m_flushedCount >= cmds.size()) {
        return;
    }
    // Replay only the newly recorded tail since the last flush
    const ICanvas::ScopedDefaultFont regFontScope(m_target, FontStyle::Regular);
    DrawList tail;
    VectorPath scratchPath;
    for (keel::usize i = m_flushedCount; i < cmds.size(); ++i) {
        const DrawCommand& cmd = cmds[i];
        switch (cmd.type) {
            case DrawCommandType::Clear:
                m_target->Clear(cmd.color, cmd.flag ? keel::Optional<Rect>(cmd.rect) : keel::kNullOpt);
                break;
            case DrawCommandType::PushClip:
                if (cmd.p0 > 0.0f) {
                    m_target->PushRoundedClip(cmd.rect, cmd.p0);
                } else {
                    m_target->PushClip(cmd.rect);
                }
                break;
            case DrawCommandType::PopClip:
                m_target->PopClip();
                break;
            case DrawCommandType::PushTransform:
                m_target->PushTransform(Transform2D{cmd.p0, Vec2{cmd.p1, cmd.p2}});
                break;
            case DrawCommandType::PopTransform:
                m_target->PopTransform();
                break;
            case DrawCommandType::DrawRect:
                m_target->DrawRect(cmd.rect, cmd.color);
                break;
            case DrawCommandType::DrawRoundRect:
                m_target->DrawRoundRect(cmd.rect, cmd.p0, cmd.color, cmd.strokeColor, cmd.p1);
                break;
            case DrawCommandType::DrawShadow:
                m_target->DrawShadow(cmd.rect, cmd.p0, cmd.p1, Vec2{cmd.p2, cmd.p3}, cmd.color, cmd.auxRect.x);
                break;
            case DrawCommandType::DrawGlassRect:
                if (const auto* gp = static_cast<const GlassParams*>(cmd.payload)) {
                    m_target->DrawGlassRect(cmd.rect, cmd.p0, *gp);
                }
                break;
            case DrawCommandType::DrawGradientRoundRect:
                if (const auto* gp = static_cast<const DrawGradientPayload*>(cmd.payload)) {
                    m_target->DrawGradientRoundRect(
                        cmd.rect,
                        cmd.p0,
                        gp->fill,
                        cmd.strokeColor,
                        cmd.p1,
                        gp->hasStrokeGradient ? keel::Optional<const Gradient&>(gp->strokeGradient) : keel::kNullOpt
                    );
                }
                break;
            case DrawCommandType::DrawText:
                m_target->DrawText(cmd.text, Vec2{cmd.rect.x, cmd.rect.y}, cmd.p0, cmd.color);
                break;
            case DrawCommandType::DrawTextStyled:
                m_target->DrawTextStyled(cmd.text, Vec2{cmd.rect.x, cmd.rect.y}, cmd.p0, cmd.color, cmd.fontStyle, cmd.p1);
                break;
            case DrawCommandType::DrawTextBox:
                m_target->DrawTextBox(cmd.text, cmd.rect, cmd.p0, cmd.color, cmd.p1, cmd.p2);
                break;
            case DrawCommandType::DrawTextBoxStyled:
                m_target->DrawTextBoxStyled(cmd.text, cmd.rect, cmd.p0, cmd.color, cmd.fontStyle, cmd.p1, cmd.p2);
                break;
            case DrawCommandType::DrawLine:
                m_target->DrawLine(Vec2{cmd.rect.x, cmd.rect.y}, Vec2{cmd.rect.w, cmd.rect.h}, cmd.color, cmd.p0);
                break;
            case DrawCommandType::DrawArc:
                m_target->DrawArc(Vec2{cmd.rect.x, cmd.rect.y}, cmd.rect.w, cmd.p0, cmd.p1, cmd.color, cmd.rect.h, cmd.flag);
                break;
            case DrawCommandType::DrawTriangle:
                m_target->DrawTriangle(
                    Vec2{cmd.rect.x, cmd.rect.y},
                    Vec2{cmd.rect.w, cmd.rect.h},
                    Vec2{cmd.auxRect.x, cmd.auxRect.y},
                    cmd.color,
                    cmd.strokeColor,
                    cmd.p0
                );
                break;
            case DrawCommandType::DrawTriangles:
                if (const auto* payload = static_cast<const DrawTrianglesPayload*>(cmd.payload)) {
                    m_target->DrawTriangles(payload->vertices);
                }
                break;
            case DrawCommandType::DrawScene3D:
                if (const auto* payload = static_cast<const DrawScene3DPayload*>(cmd.payload)) {
                    m_target->DrawScene3D(payload->desc);
                }
                break;
            case DrawCommandType::DrawCachedLayer:
                if (const auto* payload = static_cast<const DrawCachedLayerPayload*>(cmd.payload)) {
                    if (auto* lc = m_target->QueryRetainedLayerCanvas()) {
                        if (payload->maxScaleRatio > 1.0f) {
                            keel::discard(lc->DrawCachedLayerScaled(payload->layerKey, payload->stateHash, cmd.rect, payload->maxScaleRatio));
                        } else {
                            keel::discard(lc->DrawCachedLayer(payload->layerKey, payload->stateHash, cmd.rect));
                        }
                    }
                }
                break;
            case DrawCommandType::DrawPath:
                if (const auto* payload = static_cast<const DrawPathPayload*>(cmd.payload)) {
                    scratchPath.Clear();
                    scratchPath.verbs.resize(payload->verbs.size());
                    scratchPath.points.resize(payload->points.size());
                    if (!payload->verbs.empty()) {
                        keel::mem_copy(scratchPath.verbs.data(), payload->verbs.data(), payload->verbs.size() * sizeof(PathVerb));
                    }
                    if (!payload->points.empty()) {
                        keel::mem_copy(scratchPath.points.data(), payload->points.data(), payload->points.size() * sizeof(Vec2));
                    }
                    m_target->DrawPath(scratchPath, payload->paint);
                }
                break;
            case DrawCommandType::DrawImage:
                keel::discard(m_target->DrawImage(cmd.text, cmd.rect, cmd.p0, cmd.opacity));
                break;
            case DrawCommandType::DrawImageMask:
                keel::discard(m_target->DrawImageMask(cmd.text, cmd.rect, cmd.color, cmd.p0));
                break;
            case DrawCommandType::DrawPixels:
                keel::discard(m_target->DrawPixels(cmd.pixels, cmd.rect, cmd.p0, cmd.opacity));
                break;
            case DrawCommandType::DrawCachedPixels:
                if (const auto* payload = static_cast<const DrawCachedPixelsPayload*>(cmd.payload)) {
                    keel::discard(m_target->DrawCachedPixels(payload->cacheKey, payload->generation, cmd.pixels, cmd.rect, cmd.p0, cmd.opacity));
                }
                break;
            case DrawCommandType::DrawTexture:
                m_target->DrawTexture(cmd.handle, cmd.rect, cmd.flag ? keel::Optional<Rect>(cmd.auxRect) : keel::kNullOpt, cmd.color);
                break;
            case DrawCommandType::DrawGpuShaderPass:
                if (const auto* payload = static_cast<const DrawGpuPassPayload*>(cmd.payload)) {
                    keel::discard(m_target->DrawGpuShaderPass(payload->desc, payload->punchHole));
                }
                break;
        }
    }
    m_flushedCount = cmds.size();
}

SurfacePixelFormat DrawListRecorder::GetPixelFormat() const noexcept {
    return m_target ? m_target->GetPixelFormat() : SurfacePixelFormat::ABGR8888_Premul;
}

void DrawListRecorder::SetTarget(keel::u32* buffer, keel::u32 width, keel::u32 height, keel::u32 stride) {
    if (m_target) {
        m_target->SetTarget(buffer, width, height, stride);
    }
}

bool DrawListRecorder::CaptureRegion(Rect rect, keel::Array<keel::u32>& outPixels, keel::u32& outW, keel::u32& outH) {
    if (!m_target) return false;
    FlushToTarget();
    return m_target->CaptureRegion(rect, outPixels, outW, outH);
}

bool DrawListRecorder::RestoreRegion(Rect rect, PixelRef pixels) {
    if (!m_target) return false;
    FlushToTarget();
    return m_target->RestoreRegion(rect, pixels);
}

void DrawListRecorder::SetGpuShadersEnabled(bool enabled) noexcept {
    if (m_target) {
        m_target->SetGpuShadersEnabled(enabled);
    }
}

bool DrawListRecorder::SupportsGpuShaders() const noexcept {
    return m_target ? m_target->SupportsGpuShaders() : false;
}

bool DrawListRecorder::HasActiveGpuPasses() const noexcept {
    return m_hadGpuPass || (m_target ? m_target->HasActiveGpuPasses() : false);
}

keel::ArrayRef<GpuShaderPassDesc> DrawListRecorder::GetGpuShaderPasses() const noexcept {
    return m_target ? m_target->GetGpuShaderPasses() : keel::ArrayRef<GpuShaderPassDesc>{};
}

bool DrawListRecorder::DrawGpuShaderPass(const GpuShaderPassDesc& pass, bool punchHole) {
    if (!m_target || !m_target->SupportsGpuShaders()) {
        return false;
    }
    if (pass.shader.shaderId.empty() || pass.shader.glslEs2.empty() ||
        pass.dataField.empty() || pass.plotRect.w <= 0.0f || pass.plotRect.h <= 0.0f) {
        return false;
    }
    m_hadGpuPass = true;
    m_list.PushGpuShaderPass(pass, punchHole);
    return true;
}

bool DrawListRecorder::IsCachedLayerValid(keel::u64 layerKey, keel::u64 stateHash, Vec2 logicalSize, keel::f32 scale) const noexcept {
    const auto* lc = m_target ? m_target->QueryRetainedLayerCanvas() : nullptr;
    return lc && lc->IsCachedLayerValid(layerKey, stateHash, logicalSize, scale);
}

bool DrawListRecorder::IsCachedLayerValidScaled(keel::u64 layerKey, keel::u64 stateHash, keel::ValueSink<keel::u32> outBakedPxW, keel::ValueSink<keel::u32> outBakedPxH) const noexcept {
    const auto* lc = m_target ? m_target->QueryRetainedLayerCanvas() : nullptr;
    return lc && lc->IsCachedLayerValidScaled(layerKey, stateHash, outBakedPxW, outBakedPxH);
}

bool DrawListRecorder::DrawCachedLayer(keel::u64 layerKey, keel::u64 stateHash, Rect destRect) {
    const auto* lc = m_target ? m_target->QueryRetainedLayerCanvas() : nullptr;
    if (!lc || !lc->IsCachedLayerValid(layerKey, stateHash, Vec2{destRect.w, destRect.h}, GetScale())) {
        return false;
    }
    m_list.PushCachedLayer(layerKey, stateHash, destRect);
    return true;
}

bool DrawListRecorder::DrawCachedLayerScaled(keel::u64 layerKey, keel::u64 stateHash, Rect destRect, keel::f32 maxScaleRatio) {
    const auto* lc = m_target ? m_target->QueryRetainedLayerCanvas() : nullptr;
    if (!lc || destRect.w <= 0.5f || destRect.h <= 0.5f) {
        return false;
    }
    keel::u32 bakedW = 0u, bakedH = 0u;
    if (!lc->IsCachedLayerValidScaled(layerKey, stateHash, bakedW, bakedH) || bakedW == 0u || bakedH == 0u) {
        return false;
    }
    if (maxScaleRatio > 1.0f) {
        const keel::u32 pw = keel::as<keel::u32>(keel::max(1, keel::round_i32(destRect.w * GetScale())));
        const keel::u32 ph = keel::as<keel::u32>(keel::max(1, keel::round_i32(destRect.h * GetScale())));
        const keel::f32 rx = keel::as<keel::f32>(pw) / keel::as<keel::f32>(bakedW);
        const keel::f32 ry = keel::as<keel::f32>(ph) / keel::as<keel::f32>(bakedH);
        const keel::f32 invMax = 1.0f / maxScaleRatio;
        if (rx > maxScaleRatio || rx < invMax || ry > maxScaleRatio || ry < invMax) {
            return false;
        }
    }
    m_list.PushCachedLayer(layerKey, stateHash, destRect, maxScaleRatio);
    return true;
}

bool DrawListRecorder::BakeCachedLayer(keel::u64 layerKey, keel::u64 stateHash, Vec2 logicalSize, const DrawList& localCommands) {
    auto* lc = m_target ? m_target->QueryRetainedLayerCanvas() : nullptr;
    if (!lc) {
        return false;
    }
    const keel::f32 wantScale = GetScale();
    const keel::f32 targetScale = m_target->GetScale();
    if (wantScale > 0.0f && targetScale > 0.0f && keel::abs(wantScale - targetScale) > 1e-5f) {
        m_target->PushTransform(Transform2D{wantScale / targetScale, Vec2{0.0f, 0.0f}});
        const bool ok = lc->BakeCachedLayer(layerKey, stateHash, logicalSize, localCommands);
        m_target->PopTransform();
        return ok;
    }
    return lc->BakeCachedLayer(layerKey, stateHash, logicalSize, localCommands);
}

void DrawListRecorder::InvalidateCachedLayer(keel::u64 layerKey) noexcept {
    if (auto* lc = m_target ? m_target->QueryRetainedLayerCanvas() : nullptr) {
        lc->InvalidateCachedLayer(layerKey);
    }
}

void DrawListRecorder::Begin(keel::u32 /*width*/, keel::u32 /*height*/, keel::f32 scale) {
    m_baseTransform = Transform2D{(scale > 0.0f) ? scale : 1.0f, Vec2{0.0f, 0.0f}};
    m_xfScale = 1.0f;
    m_xfOffset = {0.0f, 0.0f};
    m_transformStack.clear();
    m_flushedCount = 0u;
    m_hadGpuPass = false;
}

void DrawListRecorder::End() {
    if (m_target && m_flushedCount > 0u) {
        FlushToTarget();
    }
}

void DrawListRecorder::PushTransform(const Transform2D& transform) {
    m_transformStack.push_back(TransformState{m_xfScale, m_xfOffset});
    const Transform2D combined = Transform2D{m_xfScale, m_xfOffset}.Then(transform);
    m_xfScale = combined.scale;
    m_xfOffset = combined.offset;
    m_list.PushTransform(transform);
}

void DrawListRecorder::PopTransform() {
    if (!m_transformStack.empty()) {
        const TransformState prev = m_transformStack.back();
        m_transformStack.pop_back();
        m_xfScale = prev.scale;
        m_xfOffset = prev.offset;
    }
    m_list.PopTransform();
}

void DrawListRecorder::Clear(Color color, keel::Optional<Rect> rect) {
    m_list.PushClear(color, rect);
}

void DrawListRecorder::PushClip(Rect clipRect) {
    m_list.PushClip(clipRect);
}

void DrawListRecorder::PushRoundedClip(Rect clipRect, keel::f32 cornerRadius) {
    m_list.PushClip(clipRect, cornerRadius);
}

void DrawListRecorder::PopClip() {
    m_list.PopClip();
}

void DrawListRecorder::DrawRect(Rect rect, Color fill) {
    m_list.PushRect(rect, fill);
}

void DrawListRecorder::DrawRoundRect(Rect rect, keel::f32 radius, Color fill, Color stroke, keel::f32 strokeWidth) {
    m_list.PushRoundRect(rect, radius, fill, stroke, strokeWidth);
}

void DrawListRecorder::DrawShadow(Rect rect, keel::f32 cornerRadius, keel::f32 blurRadius, Vec2 offset, Color color, keel::f32 spread) {
    m_list.PushShadow(rect, cornerRadius, blurRadius, offset, color, spread);
}

void DrawListRecorder::DrawGlassRect(Rect rect, keel::f32 radius, const GlassParams& params) {
    m_list.PushGlassRect(rect, radius, params);
}

void DrawListRecorder::DrawGradientRoundRect(
    Rect rect,
    keel::f32 radius,
    const Gradient& fill,
    Color stroke,
    keel::f32 strokeWidth,
    keel::Optional<const Gradient&> strokeGradient
) {
    m_list.PushGradientRoundRect(rect, radius, fill, stroke, strokeWidth, strokeGradient);
}

Vec2 DrawListRecorder::MeasureText(keel::StringRef text, keel::f32 fontSize) {
    const FontStyle defStyle = GetDefaultFontStyle();
    if (m_target) {
        const ICanvas::ScopedDefaultFont fontScope(m_target, defStyle);
        return (defStyle == FontStyle::Regular)
            ? m_target->MeasureText(text, fontSize)
            : m_target->MeasureTextStyled(text, fontSize, defStyle);
    }
    const keel::f32 advRatio = (defStyle == FontStyle::Monospace) ? kMonospaceCharAdvanceRatio : kDefaultCharAdvanceRatio;
    return {keel::as<keel::f32>(keel::utf8_codepoint_count(text)) * fontSize * advRatio, fontSize * kDefaultLineHeightMultiplier};
}

Vec2 DrawListRecorder::MeasureTextStyled(keel::StringRef text, keel::f32 fontSize, FontStyle style) {
    if (m_target) {
        const ICanvas::ScopedDefaultFont fontScope(m_target, style);
        return m_target->MeasureTextStyled(text, fontSize, style);
    }
    const keel::f32 advRatio = (style == FontStyle::Monospace) ? kMonospaceCharAdvanceRatio : kDefaultCharAdvanceRatio;
    return {keel::as<keel::f32>(keel::utf8_codepoint_count(text)) * fontSize * advRatio, fontSize * kDefaultLineHeightMultiplier};
}

keel::f32 DrawListRecorder::GetLineHeight(keel::f32 fontSize) {
    if (m_target) {
        const ICanvas::ScopedDefaultFont fontScope(m_target, GetDefaultFontStyle());
        return m_target->GetLineHeight(fontSize);
    }
    return fontSize * kDefaultLineHeightMultiplier;
}

void DrawListRecorder::DrawText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) {
    const FontStyle defStyle = GetDefaultFontStyle();
    if (defStyle == FontStyle::Regular) {
        m_list.PushText(text, pos, fontSize, color);
    } else {
        m_list.PushTextStyled(text, pos, fontSize, color, defStyle, 0.0f);
    }
}

void DrawListRecorder::DrawTextStyled(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color, FontStyle style, keel::f32 angleDeg) {
    m_list.PushTextStyled(text, pos, fontSize, color, style, angleDeg);
}

void DrawListRecorder::DrawTextBox(keel::StringRef text, Rect bounds, keel::f32 fontSize, Color color, keel::f32 alignX, keel::f32 alignY) {
    const FontStyle defStyle = GetDefaultFontStyle();
    if (defStyle == FontStyle::Regular) {
        m_list.PushTextBox(text, bounds, fontSize, color, alignX, alignY);
    } else {
        m_list.PushTextBoxStyled(text, bounds, fontSize, color, defStyle, alignX, alignY);
    }
}

void DrawListRecorder::DrawTextBoxStyled(keel::StringRef text, Rect bounds, keel::f32 fontSize, Color color, FontStyle style, keel::f32 alignX, keel::f32 alignY) {
    m_list.PushTextBoxStyled(text, bounds, fontSize, color, style, alignX, alignY);
}

void DrawListRecorder::DrawLine(Vec2 p1, Vec2 p2, Color color, keel::f32 strokeWidth) {
    m_list.PushLine(p1, p2, color, strokeWidth);
}

void DrawListRecorder::DrawArc(Vec2 center, keel::f32 radius, keel::f32 startAngleRad, keel::f32 endAngleRad, Color color, keel::f32 strokeWidth, bool roundCaps) {
    m_list.PushArc(center, radius, startAngleRad, endAngleRad, color, strokeWidth, roundCaps);
}

void DrawListRecorder::DrawTriangle(Vec2 p1, Vec2 p2, Vec2 p3, Color fill, Color stroke, keel::f32 strokeWidth) {
    m_list.PushTriangle(p1, p2, p3, fill, stroke, strokeWidth);
}

void DrawListRecorder::DrawTriangles(keel::ArrayRef<ColoredVertex2D> vertices) {
    m_list.PushTriangles(vertices);
}

void DrawListRecorder::DrawScene3D(const Scene3DPassDesc& scene) {
    m_list.PushScene3D(scene);
}

void DrawListRecorder::DrawPath(const VectorPath& path, const PathPaint& paint) {
    m_list.PushPath(path, paint);
}

Vec2 DrawListRecorder::GetImageSize(keel::StringRef source) {
    return m_target ? m_target->GetImageSize(source) : Vec2{0.0f, 0.0f};
}

bool DrawListRecorder::DrawImage(keel::StringRef source, Rect destRect, keel::f32 cornerRadius, keel::u8 opacity) {
    if (source.empty() || opacity == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) {
        return false;
    }
    if (m_target && m_target->GetBackendName() != "NullCanvas (Headless)") {
        const Vec2 sz = m_target->GetImageSize(source);
        if (sz.x <= 0.0f || sz.y <= 0.0f) {
            return false;
        }
    }
    m_list.PushImage(source, destRect, cornerRadius, opacity);
    return true;
}

bool DrawListRecorder::DrawImageMask(keel::StringRef source, Rect destRect, Color tint, keel::f32 cornerRadius) {
    if (source.empty() || tint.a == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) {
        return false;
    }
    if (m_target && m_target->GetBackendName() != "NullCanvas (Headless)") {
        const Vec2 sz = m_target->GetImageSize(source);
        if (sz.x <= 0.0f || sz.y <= 0.0f) {
            return false;
        }
    }
    m_list.PushImageMask(source, destRect, tint, cornerRadius);
    return true;
}

bool DrawListRecorder::DrawPixels(PixelRef pixels, Rect destRect, keel::f32 cornerRadius, keel::u8 opacity) {
    if (pixels.Empty() || opacity == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) {
        return false;
    }
    m_list.PushPixels(pixels, destRect, cornerRadius, opacity, true);
    return true;
}

bool DrawListRecorder::IsCachedPixelsValid(
    keel::u64 cacheKey,
    keel::u64 generation,
    keel::u32 width,
    keel::u32 height
) const noexcept {
    return m_target && m_target->IsCachedPixelsValid(cacheKey, generation, width, height);
}

bool DrawListRecorder::DrawCachedPixels(
    keel::u64 cacheKey,
    keel::u64 generation,
    PixelRef pixels,
    Rect destRect,
    keel::f32 cornerRadius,
    keel::u8 opacity
) {
    if (opacity == 0u || destRect.w <= 0.0f || destRect.h <= 0.0f) {
        return false;
    }
    if (cacheKey != 0u && m_target != nullptr) {
        const keel::u32 w = pixels.Empty() ? 0u : pixels.Width();
        const keel::u32 h = pixels.Empty() ? 0u : pixels.Height();
        if (m_target->IsCachedPixelsValid(cacheKey, generation, w, h)) {
            m_list.PushCachedPixels(cacheKey, generation, PixelRef{}, destRect, cornerRadius, opacity, false);
            return true;
        }
    }
    if (pixels.Empty()) {
        return false;
    }
    m_list.PushCachedPixels(cacheKey, generation, pixels, destRect, cornerRadius, opacity, true);
    return true;
}

void DrawListRecorder::DrawTexture(keel::u64 textureId, Rect destRect, keel::Optional<Rect> srcRect, Color tint) {
    m_list.PushTexture(textureId, destRect, srcRect, tint);
}

keel::StringRef DrawListRecorder::GetTextEngineName() const noexcept {
    return m_target ? m_target->GetTextEngineName() : keel::StringRef("DrawList");
}

bool DrawListRecorder::SupportsFontHinting() const noexcept {
    return m_target ? m_target->SupportsFontHinting() : false;
}

void DrawListRecorder::SetTextRenderSettings(const TextRenderSettings& settings) noexcept {
    if (m_target) {
        m_target->SetTextRenderSettings(settings);
    }
}

const TextRenderSettings& DrawListRecorder::GetTextRenderSettings() const noexcept {
    if (m_target) {
        return m_target->GetTextRenderSettings();
    }
    static constexpr TextRenderSettings kDefault{};
    return kDefault;
}

} // namespace guikit
