#include "guikit/graphics/icon.hpp"
#include "keel/math.h"
#include "guikit/backend/i_canvas.hpp"

namespace guikit {

void Icon::Draw(ICanvas& canvas, Rect bounds, Color tint) const {
    if (m_type == SourceType::None || bounds.w <= 0.0f || bounds.h <= 0.0f || tint.a == 0) {
        return;
    }

    if (m_type == SourceType::Builtin) {
        const keel::f32 s = keel::min(bounds.w, bounds.h);
        const keel::f32 cx = bounds.x + bounds.w * 0.5f;
        const keel::f32 cy = bounds.y + bounds.h * 0.5f;
        const keel::f32 stroke = keel::max(1.5f, s * 0.12f);
        const keel::f32 hw = s * 0.5f;

        switch (m_id) {
            case IconId::Close: {
                const keel::f32 pad = s * 0.24f;
                canvas.DrawLine(Vec2(cx - hw + pad, cy - hw + pad), Vec2(cx + hw - pad, cy + hw - pad), tint, stroke);
                canvas.DrawLine(Vec2(cx + hw - pad, cy - hw + pad), Vec2(cx - hw + pad, cy + hw - pad), tint, stroke);
                break;
            }

            case IconId::Check: {
                canvas.DrawLine(Vec2(cx - s * 0.30f, cy + s * 0.05f), Vec2(cx - s * 0.05f, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.05f, cy + s * 0.30f), Vec2(cx + s * 0.35f, cy - s * 0.25f), tint, stroke);
                break;
            }

            case IconId::Plus: {
                const keel::f32 t = (s >= 11.0f) ? keel::max(2.0f, keel::round(s * 0.14f)) : 1.5f;
                const keel::f32 armLen = keel::max(2.0f, keel::round(s * 0.25f));
                const keel::f32 span = t + armLen * 2.0f;
                const keel::f32 vx = keel::round(cx - t * 0.5f);
                const keel::f32 hy = keel::round(cy - t * 0.5f);
                const keel::f32 hx0 = vx - armLen;
                const keel::f32 vy0 = hy - armLen;
                const keel::f32 r = t * 0.5f;
                canvas.DrawRoundRect(Rect(hx0, hy, span, t), r, tint);
                if (tint.a == 255) {
                    canvas.DrawRoundRect(Rect(vx, vy0, t, span), r, tint);
                } else {
                    canvas.DrawRect(Rect(vx, vy0, t, armLen), tint);
                    canvas.DrawRect(Rect(vx, hy + t, t, armLen), tint);
                }
                break;
            }

            case IconId::Minus: {
                const keel::f32 t = (s >= 11.0f) ? keel::max(2.0f, keel::round(s * 0.14f)) : 1.5f;
                const keel::f32 armLen = keel::max(2.0f, keel::round(s * 0.25f));
                const keel::f32 span = t + armLen * 2.0f;
                const keel::f32 vx = keel::round(cx - t * 0.5f);
                const keel::f32 hy = keel::round(cy - t * 0.5f);
                const keel::f32 hx0 = vx - armLen;
                canvas.DrawRoundRect(Rect(hx0, hy, span, t), t * 0.5f, tint);
                break;
            }

            case IconId::Play: {
                const Vec2 pTop(cx - s * 0.24f, cy - s * 0.32f);
                const Vec2 pBot(cx - s * 0.24f, cy + s * 0.32f);
                const Vec2 pRight(cx + s * 0.34f, cy);
                canvas.DrawTriangle(pTop, pBot, pRight, tint, tint, stroke * 0.65f);
                break;
            }

            case IconId::Pause: {
                const keel::f32 barW = keel::max(2.0f, s * 0.16f);
                const keel::f32 barH = s * 0.60f;
                const keel::f32 gap = s * 0.12f;
                canvas.DrawRect(Rect(cx - gap - barW, cy - barH * 0.5f, barW, barH), tint);
                canvas.DrawRect(Rect(cx + gap, cy - barH * 0.5f, barW, barH), tint);
                break;
            }

            case IconId::Stop: {
                const keel::f32 sz = s * 0.56f;
                canvas.DrawRoundRect(Rect(cx - sz * 0.5f, cy - sz * 0.5f, sz, sz), keel::max(1.5f, s * 0.10f), tint);
                break;
            }

            case IconId::Refresh: {
                const keel::f32 r = s * 0.31f;
                // Draw a 280-degree open circular arc (from +35 deg to +315 deg)
                constexpr keel::i32 kSegs = 12;
                const keel::f32 startAng = 0.610865f;  // 35 deg
                const keel::f32 endAng   = 5.497787f;  // 315 deg (-45 deg, top-right)
                Vec2 prevPt(cx + r * keel::cos(startAng), cy + r * keel::sin(startAng));
                for (keel::i32 i = 1; i <= kSegs; ++i) {
                    const keel::f32 t = keel::as<keel::f32>(i) / keel::as<keel::f32>(kSegs);
                    const keel::f32 ang = startAng + t * (endAng - startAng);
                    const Vec2 curPt(cx + r * keel::cos(ang), cy + r * keel::sin(ang));
                    canvas.DrawLine(prevPt, curPt, tint, stroke);
                    prevPt = curPt;
                }
                // Crisp arrowhead at endAng (top-right, pointing clockwise / down-right)
                const keel::f32 wing = s * 0.19f;
                canvas.DrawLine(prevPt, Vec2(prevPt.x - wing, prevPt.y - wing * 0.15f), tint, stroke);
                canvas.DrawLine(prevPt, Vec2(prevPt.x + wing * 0.12f, prevPt.y - wing), tint, stroke);
                break;
            }

            case IconId::ArrowLeft: {
                canvas.DrawLine(Vec2(cx - s * 0.30f, cy), Vec2(cx + s * 0.30f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.10f, cy - s * 0.22f), Vec2(cx - s * 0.30f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.10f, cy + s * 0.22f), Vec2(cx - s * 0.30f, cy), tint, stroke);
                break;
            }

            case IconId::ArrowRight: {
                canvas.DrawLine(Vec2(cx - s * 0.30f, cy), Vec2(cx + s * 0.30f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.10f, cy - s * 0.22f), Vec2(cx + s * 0.30f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.10f, cy + s * 0.22f), Vec2(cx + s * 0.30f, cy), tint, stroke);
                break;
            }

            case IconId::ArrowUp: {
                canvas.DrawLine(Vec2(cx, cy - s * 0.30f), Vec2(cx, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.22f, cy - s * 0.10f), Vec2(cx, cy - s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.22f, cy - s * 0.10f), Vec2(cx, cy - s * 0.30f), tint, stroke);
                break;
            }

            case IconId::ArrowDown: {
                canvas.DrawLine(Vec2(cx, cy - s * 0.30f), Vec2(cx, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.22f, cy + s * 0.10f), Vec2(cx, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.22f, cy + s * 0.10f), Vec2(cx, cy + s * 0.30f), tint, stroke);
                break;
            }

            case IconId::ChevronLeft: {
                canvas.DrawLine(Vec2(cx + s * 0.15f, cy - s * 0.28f), Vec2(cx - s * 0.15f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.15f, cy), Vec2(cx + s * 0.15f, cy + s * 0.28f), tint, stroke);
                break;
            }

            case IconId::ChevronRight: {
                canvas.DrawLine(Vec2(cx - s * 0.15f, cy - s * 0.28f), Vec2(cx + s * 0.15f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.15f, cy), Vec2(cx - s * 0.15f, cy + s * 0.28f), tint, stroke);
                break;
            }

            case IconId::ChevronDown: {
                canvas.DrawLine(Vec2(cx - s * 0.28f, cy - s * 0.15f), Vec2(cx, cy + s * 0.15f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy + s * 0.15f), Vec2(cx + s * 0.28f, cy - s * 0.15f), tint, stroke);
                break;
            }

            case IconId::ChevronUp: {
                canvas.DrawLine(Vec2(cx - s * 0.28f, cy + s * 0.15f), Vec2(cx, cy - s * 0.15f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.15f), Vec2(cx + s * 0.28f, cy + s * 0.15f), tint, stroke);
                break;
            }

            case IconId::Settings: {
                const keel::f32 rHub = s * 0.22f;
                const keel::f32 rTeeth = s * 0.38f;
                const keel::f32 toothStroke = keel::max(2.0f, stroke * 1.3f);

                // 6 radial gear teeth spaced at 60 degree intervals
                for (keel::i32 i = 0; i < 6; ++i) {
                    const keel::f32 angle = keel::as<keel::f32>(i) * 1.04719755f; // pi / 3
                    const keel::f32 ca = keel::cos(angle);
                    const keel::f32 sa = keel::sin(angle);
                    canvas.DrawLine(
                        Vec2(cx + rHub * 0.8f * ca, cy + rHub * 0.8f * sa),
                        Vec2(cx + rTeeth * ca, cy + rTeeth * sa),
                        tint,
                        toothStroke
                    );
                }

                // Gear hub ring
                canvas.DrawRoundRect(Rect(cx - rHub, cy - rHub, rHub * 2.0f, rHub * 2.0f), rHub, Color(0, 0, 0, 0), tint, stroke);

                // Central axle hole
                const keel::f32 rHole = s * 0.10f;
                canvas.DrawRoundRect(Rect(cx - rHole, cy - rHole, rHole * 2.0f, rHole * 2.0f), rHole, tint);
                break;
            }

            case IconId::Save: {
                const keel::f32 sz = s * 0.60f;
                canvas.DrawRoundRect(Rect(cx - sz * 0.5f, cy - sz * 0.5f, sz, sz), 2.0f, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawRect(Rect(cx - sz * 0.30f, cy - sz * 0.5f + stroke, sz * 0.60f, sz * 0.32f), tint);
                break;
            }

            case IconId::SaveAs: {
                // Floppy disk shifted top-left + crisp '+' badge in bottom-right corner
                const keel::f32 sz = s * 0.50f;
                const keel::f32 fx = cx - s * 0.36f;
                const keel::f32 fy = cy - s * 0.36f;
                canvas.DrawRoundRect(Rect(fx, fy, sz, sz), 1.8f, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawRect(Rect(fx + sz * 0.20f, fy + stroke, sz * 0.60f, sz * 0.32f), tint);

                const keel::f32 px = cx + s * 0.25f;
                const keel::f32 py = cy + s * 0.25f;
                const keel::f32 pr = s * 0.13f;
                canvas.DrawLine(Vec2(px - pr, py), Vec2(px + pr, py), tint, stroke);
                canvas.DrawLine(Vec2(px, py - pr), Vec2(px, py + pr), tint, stroke);
                break;
            }

            case IconId::RunSection: {
                // Section header divider (%%) + left code lines + filled Play triangle on the right
                canvas.DrawLine(Vec2(cx - s * 0.36f, cy - s * 0.28f), Vec2(cx + s * 0.34f, cy - s * 0.28f), tint, stroke * 1.15f);
                canvas.DrawLine(Vec2(cx - s * 0.36f, cy - s * 0.02f), Vec2(cx - s * 0.08f, cy - s * 0.02f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.36f, cy + s * 0.20f), Vec2(cx - s * 0.08f, cy + s * 0.20f), tint, stroke);

                const Vec2 pTop(cx + s * 0.02f, cy - s * 0.08f);
                const Vec2 pBot(cx + s * 0.02f, cy + s * 0.32f);
                const Vec2 pRight(cx + s * 0.36f, cy + s * 0.12f);
                canvas.DrawTriangle(pTop, pBot, pRight, tint, tint, stroke * 0.55f);
                break;
            }

            case IconId::Search: {
                const keel::f32 r = s * 0.22f;
                const Vec2 lCenter(cx - s * 0.08f, cy - s * 0.08f);
                canvas.DrawRoundRect(Rect(lCenter.x - r, lCenter.y - r, r * 2.0f, r * 2.0f), r, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawLine(Vec2(lCenter.x + r * 0.70f, lCenter.y + r * 0.70f), Vec2(cx + s * 0.32f, cy + s * 0.32f), tint, stroke);
                break;
            }

            case IconId::Trash: {
                canvas.DrawLine(Vec2(cx - s * 0.30f, cy - s * 0.22f), Vec2(cx + s * 0.30f, cy - s * 0.22f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.22f, cy - s * 0.22f), Vec2(cx - s * 0.18f, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.22f, cy - s * 0.22f), Vec2(cx + s * 0.18f, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.18f, cy + s * 0.30f), Vec2(cx + s * 0.18f, cy + s * 0.30f), tint, stroke);
                break;
            }

            case IconId::Folder: {
                canvas.DrawRoundRect(Rect(cx - s * 0.32f, cy - s * 0.16f, s * 0.64f, s * 0.44f), 2.0f, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.32f, cy - s * 0.16f), Vec2(cx - s * 0.12f, cy - s * 0.26f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.12f, cy - s * 0.26f), Vec2(cx + s * 0.06f, cy - s * 0.26f), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.06f, cy - s * 0.26f), Vec2(cx + s * 0.16f, cy - s * 0.16f), tint, stroke);
                break;
            }

            case IconId::Eye: {
                const keel::f32 r = s * 0.16f;
                canvas.DrawRoundRect(Rect(cx - r, cy - r, r * 2.0f, r * 2.0f), r, tint);
                canvas.DrawLine(Vec2(cx - s * 0.35f, cy), Vec2(cx, cy - s * 0.22f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.22f), Vec2(cx + s * 0.35f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.35f, cy), Vec2(cx, cy + s * 0.22f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy + s * 0.22f), Vec2(cx + s * 0.35f, cy), tint, stroke);
                break;
            }

            case IconId::EyeOff: {
                const keel::f32 r = s * 0.16f;
                canvas.DrawRoundRect(Rect(cx - r, cy - r, r * 2.0f, r * 2.0f), r, tint);
                canvas.DrawLine(Vec2(cx - s * 0.35f, cy), Vec2(cx, cy - s * 0.22f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.22f), Vec2(cx + s * 0.35f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.35f, cy), Vec2(cx, cy + s * 0.22f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy + s * 0.22f), Vec2(cx + s * 0.35f, cy), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.32f, cy - s * 0.32f), Vec2(cx + s * 0.32f, cy + s * 0.32f), tint, stroke);
                break;
            }

            case IconId::Edit: {
                // Diagonal pencil: body shaft + tip point + paper base
                canvas.DrawLine(Vec2(cx - s * 0.18f, cy + s * 0.18f), Vec2(cx + s * 0.20f, cy - s * 0.20f), tint, stroke * 1.4f);
                canvas.DrawLine(Vec2(cx - s * 0.18f, cy + s * 0.18f), Vec2(cx - s * 0.30f, cy + s * 0.30f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.30f, cy + s * 0.32f), Vec2(cx + s * 0.30f, cy + s * 0.32f), tint, stroke);
                break;
            }

            case IconId::Copy: {
                // Two overlapping document outlines
                canvas.DrawRoundRect(Rect(cx - s * 0.10f, cy - s * 0.30f, s * 0.40f, s * 0.46f), 1.5f, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawRoundRect(Rect(cx - s * 0.30f, cy - s * 0.10f, s * 0.40f, s * 0.46f), 1.5f, Color(0, 0, 0, 0), tint, stroke);
                break;
            }

            case IconId::Info: {
                const keel::f32 r = s * 0.40f;
                canvas.DrawRoundRect(Rect(cx - r, cy - r, r * 2.0f, r * 2.0f), r, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.04f), Vec2(cx, cy + s * 0.24f), tint, stroke * 1.2f);
                canvas.DrawRoundRect(Rect(cx - stroke * 0.6f, cy - s * 0.24f, stroke * 1.2f, stroke * 1.2f), stroke * 0.6f, tint);
                break;
            }

            case IconId::Warning: {
                canvas.DrawLine(Vec2(cx, cy - s * 0.38f), Vec2(cx - s * 0.40f, cy + s * 0.34f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.38f), Vec2(cx + s * 0.40f, cy + s * 0.34f), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.40f, cy + s * 0.34f), Vec2(cx + s * 0.40f, cy + s * 0.34f), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.12f), Vec2(cx, cy + s * 0.12f), tint, stroke * 1.15f);
                canvas.DrawRoundRect(Rect(cx - stroke * 0.6f, cy + s * 0.20f, stroke * 1.2f, stroke * 1.2f), stroke * 0.6f, tint);
                break;
            }

            case IconId::Flash: {
                canvas.DrawLine(Vec2(cx + s * 0.08f, cy - s * 0.38f), Vec2(cx - s * 0.22f, cy + s * 0.04f), tint, stroke * 1.1f);
                canvas.DrawLine(Vec2(cx - s * 0.22f, cy + s * 0.04f), Vec2(cx + s * 0.14f, cy + s * 0.04f), tint, stroke * 1.1f);
                canvas.DrawLine(Vec2(cx + s * 0.14f, cy + s * 0.04f), Vec2(cx - s * 0.08f, cy + s * 0.38f), tint, stroke * 1.1f);
                break;
            }

            case IconId::Error: {
                const keel::f32 r = s * 0.40f;
                canvas.DrawRoundRect(Rect(cx - r, cy - r, r * 2.0f, r * 2.0f), r, Color(0, 0, 0, 0), tint, stroke);
                canvas.DrawLine(Vec2(cx, cy - s * 0.22f), Vec2(cx, cy + s * 0.06f), tint, stroke * 1.2f);
                canvas.DrawRoundRect(Rect(cx - stroke * 0.6f, cy + s * 0.16f, stroke * 1.2f, stroke * 1.2f), stroke * 0.6f, tint);
                break;
            }

            case IconId::DebugContinue: {
                // VS Code Continue: Left vertical bar + Right filled play triangle
                const keel::f32 barW = keel::max(1.8f, stroke * 1.15f);
                const keel::f32 barH = s * 0.60f;
                canvas.DrawRoundRect(Rect(cx - s * 0.36f, cy - barH * 0.5f, barW, barH), barW * 0.5f, tint);
                const Vec2 pTop(cx - s * 0.12f, cy - s * 0.30f);
                const Vec2 pBot(cx - s * 0.12f, cy + s * 0.30f);
                const Vec2 pRight(cx + s * 0.36f, cy);
                canvas.DrawTriangle(pTop, pBot, pRight, tint, tint, stroke * 0.55f);
                break;
            }

            case IconId::StepOver: {
                // VS Code Step Over: Bottom dot + curved arc jumping over the dot with arrowhead on the right
                const keel::f32 dotR = keel::max(1.6f, s * 0.11f);
                canvas.DrawRoundRect(Rect(cx - dotR, cy + s * 0.24f - dotR, dotR * 2.0f, dotR * 2.0f), dotR, tint);

                const keel::f32 arcCy = cy + s * 0.08f;
                const keel::f32 arcR = s * 0.33f;
                constexpr keel::i32 kSegs = 8;
                const keel::f32 startAng = -2.65f; // ~ -152 deg (left-bottom)
                const keel::f32 endAng   = -0.49f; // ~ -28 deg (right-bottom)
                Vec2 prevPt(cx + arcR * keel::cos(startAng), arcCy + arcR * keel::sin(startAng));
                for (keel::i32 i = 1; i <= kSegs; ++i) {
                    const keel::f32 t = keel::as<keel::f32>(i) / keel::as<keel::f32>(kSegs);
                    const keel::f32 ang = startAng + t * (endAng - startAng);
                    const Vec2 curPt(cx + arcR * keel::cos(ang), arcCy + arcR * keel::sin(ang));
                    canvas.DrawLine(prevPt, curPt, tint, stroke);
                    prevPt = curPt;
                }
                const keel::f32 wing = s * 0.19f;
                canvas.DrawLine(prevPt, Vec2(prevPt.x - wing, prevPt.y - wing * 0.10f), tint, stroke);
                canvas.DrawLine(prevPt, Vec2(prevPt.x + wing * 0.08f, prevPt.y - wing), tint, stroke);
                break;
            }

            case IconId::StepInto: {
                // VS Code Step Into: Vertical arrow pointing down toward a bottom dot
                const keel::f32 dotR = keel::max(1.6f, s * 0.11f);
                canvas.DrawRoundRect(Rect(cx - dotR, cy + s * 0.27f - dotR, dotR * 2.0f, dotR * 2.0f), dotR, tint);

                const Vec2 tip(cx, cy + s * 0.07f);
                canvas.DrawLine(Vec2(cx, cy - s * 0.35f), tip, tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.21f, cy - s * 0.12f), tip, tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.21f, cy - s * 0.12f), tip, tint, stroke);
                break;
            }

            case IconId::StepOut: {
                // VS Code Step Out: Vertical arrow pointing up away from a bottom dot
                const keel::f32 dotR = keel::max(1.6f, s * 0.11f);
                canvas.DrawRoundRect(Rect(cx - dotR, cy + s * 0.27f - dotR, dotR * 2.0f, dotR * 2.0f), dotR, tint);

                const Vec2 tip(cx, cy - s * 0.35f);
                canvas.DrawLine(Vec2(cx, cy + s * 0.07f), tip, tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.21f, cy - s * 0.15f), tip, tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.21f, cy - s * 0.15f), tip, tint, stroke);
                break;
            }

            case IconId::Replace: {
                // Replace single: Top-left box + curved arrow pointing to bottom-right box
                canvas.DrawRoundRect(Rect(cx - s * 0.36f, cy - s * 0.34f, s * 0.34f, s * 0.24f), 1.5f, Color(0, 0, 0, 0), tint, stroke * 0.9f);
                canvas.DrawRoundRect(Rect(cx + s * 0.02f, cy + s * 0.10f, s * 0.34f, s * 0.24f), 1.5f, Color(0, 0, 0, 0), tint, stroke * 0.9f);
                canvas.DrawLine(Vec2(cx + s * 0.06f, cy - s * 0.22f), Vec2(cx + s * 0.22f, cy - s * 0.22f), tint, stroke * 0.9f);
                canvas.DrawLine(Vec2(cx + s * 0.22f, cy - s * 0.22f), Vec2(cx + s * 0.22f, cy + s * 0.02f), tint, stroke * 0.9f);
                canvas.DrawLine(Vec2(cx + s * 0.12f, cy - s * 0.08f), Vec2(cx + s * 0.22f, cy + s * 0.02f), tint, stroke * 0.9f);
                canvas.DrawLine(Vec2(cx + s * 0.32f, cy - s * 0.08f), Vec2(cx + s * 0.22f, cy + s * 0.02f), tint, stroke * 0.9f);
                break;
            }

            case IconId::ReplaceAll: {
                // Replace All: Stacked double boxes + arrow
                canvas.DrawRoundRect(Rect(cx - s * 0.36f, cy - s * 0.34f, s * 0.30f, s * 0.22f), 1.5f, Color(0, 0, 0, 0), tint, stroke * 0.85f);
                canvas.DrawRoundRect(Rect(cx - s * 0.02f, cy + s * 0.06f, s * 0.30f, s * 0.22f), 1.5f, Color(0, 0, 0, 0), tint, stroke * 0.85f);
                canvas.DrawRoundRect(Rect(cx + s * 0.08f, cy + s * 0.14f, s * 0.30f, s * 0.22f), 1.5f, Color(0, 0, 0, 0), tint, stroke * 0.85f);
                canvas.DrawLine(Vec2(cx + s * 0.02f, cy - s * 0.22f), Vec2(cx + s * 0.18f, cy - s * 0.22f), tint, stroke * 0.85f);
                canvas.DrawLine(Vec2(cx + s * 0.18f, cy - s * 0.22f), Vec2(cx + s * 0.18f, cy - s * 0.02f), tint, stroke * 0.85f);
                break;
            }

            case IconId::Target: {
                // Concentric ring + center dot (◎ — zero / tare / bullseye)
                const keel::f32 rOuter = s * 0.36f;
                const keel::f32 rDot = keel::max(1.6f, s * 0.11f);
                canvas.DrawRoundRect(
                    Rect(cx - rOuter, cy - rOuter, rOuter * 2.0f, rOuter * 2.0f),
                    rOuter,
                    Color::Transparent(),
                    tint,
                    stroke
                );
                canvas.DrawRoundRect(
                    Rect(cx - rDot, cy - rDot, rDot * 2.0f, rDot * 2.0f),
                    rDot,
                    tint
                );
                break;
            }

            case IconId::Expand: {
                // Opposing outward diagonal corner arrows (maximize / expand)
                const keel::f32 e = s * 0.36f;
                const keel::f32 b = s * 0.10f;
                const keel::f32 m = s * 0.08f;
                // Top-right outward arrow
                canvas.DrawLine(Vec2(cx + m, cy - m), Vec2(cx + e, cy - e), tint, stroke);
                canvas.DrawLine(Vec2(cx + b, cy - e), Vec2(cx + e, cy - e), tint, stroke);
                canvas.DrawLine(Vec2(cx + e, cy - e), Vec2(cx + e, cy - b), tint, stroke);
                // Bottom-left outward arrow
                canvas.DrawLine(Vec2(cx - m, cy + m), Vec2(cx - e, cy + e), tint, stroke);
                canvas.DrawLine(Vec2(cx - b, cy + e), Vec2(cx - e, cy + e), tint, stroke);
                canvas.DrawLine(Vec2(cx - e, cy + e), Vec2(cx - e, cy + b), tint, stroke);
                break;
            }

            case IconId::Collapse: {
                // Opposing inward diagonal corner arrows (restore / collapse)
                const keel::f32 e = s * 0.38f;
                const keel::f32 m = s * 0.08f;
                const keel::f32 a = s * 0.30f;
                // Top-right inward arrow
                canvas.DrawLine(Vec2(cx + e, cy - e), Vec2(cx + m, cy - m), tint, stroke);
                canvas.DrawLine(Vec2(cx + m, cy - m), Vec2(cx + a, cy - m), tint, stroke);
                canvas.DrawLine(Vec2(cx + m, cy - m), Vec2(cx + m, cy - a), tint, stroke);
                // Bottom-left inward arrow
                canvas.DrawLine(Vec2(cx - e, cy + e), Vec2(cx - m, cy + m), tint, stroke);
                canvas.DrawLine(Vec2(cx - m, cy + m), Vec2(cx - a, cy + m), tint, stroke);
                canvas.DrawLine(Vec2(cx - m, cy + m), Vec2(cx - m, cy + a), tint, stroke);
                break;
            }

            case IconId::ExternalLink: {
                // Open-in-window / pop-out: open square frame + top-right diagonal arrow
                const keel::f32 l = cx - s * 0.36f;
                const keel::f32 r = cx + s * 0.36f;
                const keel::f32 t = cy - s * 0.36f;
                const keel::f32 b = cy + s * 0.36f;
                const keel::f32 mid = s * 0.02f;
                // Left, bottom, partial top & partial right edges of the box
                canvas.DrawLine(Vec2(l, t + s * 0.14f), Vec2(l, b), tint, stroke);
                canvas.DrawLine(Vec2(l, b), Vec2(r - s * 0.14f, b), tint, stroke);
                canvas.DrawLine(Vec2(l, t + s * 0.14f), Vec2(cx - mid, t + s * 0.14f), tint, stroke);
                canvas.DrawLine(Vec2(r - s * 0.14f, b), Vec2(r - s * 0.14f, cy + mid), tint, stroke);
                // Outward arrow to top-right
                canvas.DrawLine(Vec2(cx - s * 0.04f, cy + s * 0.04f), Vec2(r, t), tint, stroke);
                canvas.DrawLine(Vec2(r - s * 0.28f, t), Vec2(r, t), tint, stroke);
                canvas.DrawLine(Vec2(r, t), Vec2(r, t + s * 0.28f), tint, stroke);
                break;
            }

            case IconId::LineChart: {
                // Crisp 4-point polyline sparkline (inline plot toggle)
                const Vec2 p0(cx - s * 0.38f, cy + s * 0.24f);
                const Vec2 p1(cx - s * 0.12f, cy - s * 0.10f);
                const Vec2 p2(cx + s * 0.10f, cy + s * 0.08f);
                const Vec2 p3(cx + s * 0.38f, cy - s * 0.28f);
                canvas.DrawLine(p0, p1, tint, stroke);
                canvas.DrawLine(p1, p2, tint, stroke);
                canvas.DrawLine(p2, p3, tint, stroke);
                break;
            }

            case IconId::Download: {
                // Downward arrow into bottom tray (export / save-as)
                const keel::f32 topY = cy - s * 0.36f;
                const keel::f32 tipY = cy + s * 0.14f;
                const keel::f32 trayY = cy + s * 0.36f;
                canvas.DrawLine(Vec2(cx, topY), Vec2(cx, tipY), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.22f, tipY - s * 0.20f), Vec2(cx, tipY), tint, stroke);
                canvas.DrawLine(Vec2(cx + s * 0.22f, tipY - s * 0.20f), Vec2(cx, tipY), tint, stroke);
                canvas.DrawLine(Vec2(cx - s * 0.34f, trayY), Vec2(cx + s * 0.34f, trayY), tint, stroke);
                break;
            }

            case IconId::Heatmap: {
                // 4-band perceptual color ramp bar (blue -> teal -> amber -> terracotta)
                const keel::f32 x0 = cx - s * 0.36f;
                const keel::f32 y0 = cy - s * 0.34f;
                const keel::f32 totalW = s * 0.72f;
                const keel::f32 h = s * 0.68f;
                const keel::f32 bandW = totalW * 0.25f;
                const Color bands[4] = {
                    Color(92, 134, 186, tint.a),
                    Color(76, 152, 152, tint.a),
                    Color(178, 138, 76, tint.a),
                    Color(186, 102, 74, tint.a)
                };
                for (keel::usize bi = 0u; bi < 4u; ++bi) {
                    canvas.DrawRect(
                        Rect(x0 + keel::as<keel::f32>(bi) * bandW, y0, bandW + 0.5f, h),
                        bands[bi]
                    );
                }
                break;
            }

            case IconId::Swap: {
                // Horizontal bidirectional swap arrows (top arrow right, bottom arrow left)
                const keel::f32 lx = cx - s * 0.36f;
                const keel::f32 rx = cx + s * 0.36f;
                const keel::f32 ty = cy - s * 0.18f;
                const keel::f32 by = cy + s * 0.18f;
                const keel::f32 ah = s * 0.15f;
                canvas.DrawLine(Vec2(lx, ty), Vec2(rx, ty), tint, stroke);
                canvas.DrawLine(Vec2(rx - ah, ty - ah), Vec2(rx, ty), tint, stroke);
                canvas.DrawLine(Vec2(rx - ah, ty + ah), Vec2(rx, ty), tint, stroke);
                canvas.DrawLine(Vec2(rx, by), Vec2(lx, by), tint, stroke);
                canvas.DrawLine(Vec2(lx + ah, by - ah), Vec2(lx, by), tint, stroke);
                canvas.DrawLine(Vec2(lx + ah, by + ah), Vec2(lx, by), tint, stroke);
                break;
            }

            case IconId::PanelLeft:
            case IconId::PanelRight:
            case IconId::PanelBottom: {
                // IDE layout panel toggle glyph (outer rounded frame + highlighted sidebar/bottom strip)
                const keel::f32 bw = s * 0.78f;
                const keel::f32 bh = s * 0.68f;
                const keel::f32 x0 = cx - bw * 0.5f;
                const keel::f32 y0 = cy - bh * 0.5f;
                const keel::f32 st = keel::max(1.25f, s * 0.095f);
                const keel::f32 rad = keel::max(1.5f, s * 0.13f);
                const Color stripFill = tint.WithAlphaF(0.32f);
                if (m_id == IconId::PanelLeft) {
                    const keel::f32 divX = x0 + bw * 0.35f;
                    canvas.DrawRect(Rect(x0 + st * 0.5f, y0 + st * 0.5f, divX - x0 - st * 0.5f, bh - st), stripFill);
                    canvas.DrawLine(Vec2(divX, y0 + st * 0.5f), Vec2(divX, y0 + bh - st * 0.5f), tint, st);
                } else if (m_id == IconId::PanelRight) {
                    const keel::f32 divX = x0 + bw * 0.65f;
                    canvas.DrawRect(Rect(divX, y0 + st * 0.5f, x0 + bw - divX - st * 0.5f, bh - st), stripFill);
                    canvas.DrawLine(Vec2(divX, y0 + st * 0.5f), Vec2(divX, y0 + bh - st * 0.5f), tint, st);
                } else {
                    const keel::f32 divY = y0 + bh * 0.62f;
                    canvas.DrawRect(Rect(x0 + st * 0.5f, divY, bw - st, y0 + bh - divY - st * 0.5f), stripFill);
                    canvas.DrawLine(Vec2(x0 + st * 0.5f, divY), Vec2(x0 + bw - st * 0.5f, divY), tint, st);
                }
                canvas.DrawRoundRect(Rect(x0, y0, bw, bh), rad, Color::Transparent(), tint, st);
                break;
            }

            case IconId::Table: {
                // Monochrome table/grid icon (header band + 2x2 data cells)
                const keel::f32 bw = s * 0.76f;
                const keel::f32 bh = s * 0.70f;
                const keel::f32 x0 = cx - bw * 0.5f;
                const keel::f32 y0 = cy - bh * 0.5f;
                const keel::f32 st = keel::max(1.2f, s * 0.09f);
                const keel::f32 rad = keel::max(1.5f, s * 0.12f);
                const keel::f32 hdrY = y0 + bh * 0.34f;
                const keel::f32 midY = y0 + bh * 0.67f;
                const keel::f32 midX = x0 + bw * 0.44f;
                canvas.DrawRect(Rect(x0 + st * 0.5f, y0 + st * 0.5f, bw - st, hdrY - y0 - st * 0.5f), tint.WithAlphaF(0.24f));
                canvas.DrawLine(Vec2(x0 + st * 0.5f, hdrY), Vec2(x0 + bw - st * 0.5f, hdrY), tint, st);
                canvas.DrawLine(Vec2(x0 + st * 0.5f, midY), Vec2(x0 + bw - st * 0.5f, midY), tint, st);
                canvas.DrawLine(Vec2(midX, hdrY), Vec2(midX, y0 + bh - st * 0.5f), tint, st);
                canvas.DrawRoundRect(Rect(x0, y0, bw, bh), rad, Color::Transparent(), tint, st);
                break;
            }

            case IconId::CollapseAll: {
                // Converging vertical chevrons (fold accordion sections inward: top v, bottom ^)
                const keel::f32 w = s * 0.26f;
                const keel::f32 outerY = s * 0.36f;
                const keel::f32 innerY = s * 0.11f;
                const keel::f32 st = keel::max(1.35f, s * 0.11f);
                canvas.DrawLine(Vec2(cx - w, cy - outerY), Vec2(cx, cy - innerY), tint, st);
                canvas.DrawLine(Vec2(cx, cy - innerY), Vec2(cx + w, cy - outerY), tint, st);
                canvas.DrawLine(Vec2(cx - w, cy + outerY), Vec2(cx, cy + innerY), tint, st);
                canvas.DrawLine(Vec2(cx, cy + innerY), Vec2(cx + w, cy + outerY), tint, st);
                break;
            }

            case IconId::ExpandAll: {
                // Diverging vertical chevrons (unfold accordion sections outward: top ^, bottom v)
                const keel::f32 w = s * 0.26f;
                const keel::f32 outerY = s * 0.36f;
                const keel::f32 innerY = s * 0.11f;
                const keel::f32 st = keel::max(1.35f, s * 0.11f);
                canvas.DrawLine(Vec2(cx - w, cy - innerY), Vec2(cx, cy - outerY), tint, st);
                canvas.DrawLine(Vec2(cx, cy - outerY), Vec2(cx + w, cy - innerY), tint, st);
                canvas.DrawLine(Vec2(cx - w, cy + innerY), Vec2(cx, cy + outerY), tint, st);
                canvas.DrawLine(Vec2(cx, cy + outerY), Vec2(cx + w, cy + innerY), tint, st);
                break;
            }

            case IconId::ZoomActual: {
                // Crisp "1:1" pixel-accurate glyph with subtle outer frame corners
                const keel::f32 st = keel::max(1.3f, s * 0.105f);
                const keel::f32 h1 = s * 0.23f;
                const keel::f32 lx = cx - s * 0.22f;
                const keel::f32 rx = cx + s * 0.22f;
                // Left '1'
                canvas.DrawLine(Vec2(lx, cy - h1), Vec2(lx, cy + h1), tint, st);
                canvas.DrawLine(Vec2(lx - s * 0.08f, cy - h1 * 0.55f), Vec2(lx, cy - h1), tint, st * 0.9f);
                // Center ':'
                const keel::f32 dotR = keel::max(1.1f, st * 0.6f);
                canvas.DrawRoundRect(Rect(cx - dotR, cy - s * 0.12f - dotR, dotR * 2.0f, dotR * 2.0f), dotR, tint);
                canvas.DrawRoundRect(Rect(cx - dotR, cy + s * 0.12f - dotR, dotR * 2.0f, dotR * 2.0f), dotR, tint);
                // Right '1'
                canvas.DrawLine(Vec2(rx, cy - h1), Vec2(rx, cy + h1), tint, st);
                canvas.DrawLine(Vec2(rx - s * 0.08f, cy - h1 * 0.55f), Vec2(rx, cy - h1), tint, st * 0.9f);
                // Outer corner brackets
                const keel::f32 bx = s * 0.39f;
                const keel::f32 by = s * 0.35f;
                const keel::f32 arm = s * 0.12f;
                const Color cornerCol = tint.WithAlphaF(0.65f);
                canvas.DrawLine(Vec2(cx - bx, cy - by + arm), Vec2(cx - bx, cy - by), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx - bx, cy - by), Vec2(cx - bx + arm, cy - by), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx + bx - arm, cy - by), Vec2(cx + bx, cy - by), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx + bx, cy - by), Vec2(cx + bx, cy - by + arm), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx - bx, cy + by - arm), Vec2(cx - bx, cy + by), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx - bx, cy + by), Vec2(cx - bx + arm, cy + by), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx + bx - arm, cy + by), Vec2(cx + bx, cy + by), cornerCol, st * 0.85f);
                canvas.DrawLine(Vec2(cx + bx, cy + by - arm), Vec2(cx + bx, cy + by), cornerCol, st * 0.85f);
                break;
            }

            case IconId::RotateCw: {
                // Bottom-left miniature frame + top-right 90-degree clockwise rotation arc & arrowhead
                const keel::f32 st = keel::max(1.3f, s * 0.105f);
                const Rect frm(cx - s * 0.36f, cy - s * 0.06f, s * 0.42f, s * 0.40f);
                canvas.DrawRoundRect(frm, keel::max(1.2f, s * 0.08f), tint.WithAlphaF(0.20f), tint, st);
                const Vec2 arcC(cx + s * 0.02f, cy - s * 0.02f);
                const keel::f32 r = s * 0.33f;
                constexpr keel::i32 kSegs = 8;
                const keel::f32 a0 = -2.356194f; // -135 deg (top-left)
                const keel::f32 a1 = 0.08f;      // +4.5 deg (right, pointing down)
                Vec2 prev(arcC.x + r * keel::cos(a0), arcC.y + r * keel::sin(a0));
                for (keel::i32 i = 1; i <= kSegs; ++i) {
                    const keel::f32 t = keel::as<keel::f32>(i) / keel::as<keel::f32>(kSegs);
                    const keel::f32 a = a0 + t * (a1 - a0);
                    const Vec2 cur(arcC.x + r * keel::cos(a), arcC.y + r * keel::sin(a));
                    canvas.DrawLine(prev, cur, tint, st);
                    prev = cur;
                }
                const keel::f32 wing = s * 0.15f;
                canvas.DrawLine(prev, Vec2(prev.x - wing, prev.y - wing * 0.85f), tint, st);
                canvas.DrawLine(prev, Vec2(prev.x + wing * 0.75f, prev.y - wing * 0.95f), tint, st);
                break;
            }

            case IconId::FlipHorizontal: {
                // Vertical mirror axis + left filled triangle & right mirrored outlined triangle
                const keel::f32 st = keel::max(1.2f, s * 0.095f);
                canvas.DrawLine(Vec2(cx, cy - s * 0.38f), Vec2(cx, cy - s * 0.16f), tint, st);
                canvas.DrawLine(Vec2(cx, cy - s * 0.06f), Vec2(cx, cy + s * 0.06f), tint, st);
                canvas.DrawLine(Vec2(cx, cy + s * 0.16f), Vec2(cx, cy + s * 0.38f), tint, st);
                const Vec2 l0(cx - s * 0.11f, cy - s * 0.26f);
                const Vec2 l1(cx - s * 0.11f, cy + s * 0.26f);
                const Vec2 l2(cx - s * 0.38f, cy + s * 0.26f);
                canvas.DrawTriangle(l0, l1, l2, tint.WithAlphaF(0.85f), tint, st * 0.8f);
                const Vec2 r0(cx + s * 0.11f, cy - s * 0.26f);
                const Vec2 r1(cx + s * 0.11f, cy + s * 0.26f);
                const Vec2 r2(cx + s * 0.38f, cy + s * 0.26f);
                canvas.DrawTriangle(r0, r1, r2, tint.WithAlphaF(0.18f), tint, st);
                break;
            }

            case IconId::FlipVertical: {
                // Horizontal mirror axis + top filled triangle & bottom mirrored outlined triangle
                const keel::f32 st = keel::max(1.2f, s * 0.095f);
                canvas.DrawLine(Vec2(cx - s * 0.38f, cy), Vec2(cx - s * 0.16f, cy), tint, st);
                canvas.DrawLine(Vec2(cx - s * 0.06f, cy), Vec2(cx + s * 0.06f, cy), tint, st);
                canvas.DrawLine(Vec2(cx + s * 0.16f, cy), Vec2(cx + s * 0.38f, cy), tint, st);
                const Vec2 t0(cx - s * 0.26f, cy - s * 0.11f);
                const Vec2 t1(cx + s * 0.26f, cy - s * 0.11f);
                const Vec2 t2(cx + s * 0.26f, cy - s * 0.38f);
                canvas.DrawTriangle(t0, t1, t2, tint.WithAlphaF(0.85f), tint, st * 0.8f);
                const Vec2 b0(cx - s * 0.26f, cy + s * 0.11f);
                const Vec2 b1(cx + s * 0.26f, cy + s * 0.11f);
                const Vec2 b2(cx + s * 0.26f, cy + s * 0.38f);
                canvas.DrawTriangle(b0, b1, b2, tint.WithAlphaF(0.18f), tint, st);
                break;
            }

            default:
                break;
        }
    } else if (m_type == SourceType::Asset && !m_path.empty()) {
        canvas.DrawImage(m_path, bounds, 0.0f, tint.a);
    } else if (m_type == SourceType::AssetMask && !m_path.empty()) {
        canvas.DrawImageMask(m_path, bounds, tint);
    } else if (m_type == SourceType::Texture && m_textureId != 0) {
        canvas.DrawTexture(m_textureId, bounds, keel::kNullOpt, tint);
    }
}

} // namespace guikit
