#include "markdown_internal.hpp"
#include "guikit/actions/button.hpp"
#include "guikit/display/text.hpp"
#include "guikit/engine/anchored_overlay.hpp"
#include "guikit/engine/control.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/graphics/pixel_grid.hpp"
#include "guikit/input/viewport_input.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/layout/scroll_area.hpp"

namespace guikit {

using namespace detail::md_impl;

namespace {

keel::u64 g_lastAnyMarkdownRunSeq = 0;

// --- Phase 3A: O(1) / O(K) Document Hit-Testing (Zero Layout, Zero Font Measurement) ---

MarkdownPassResult HitTestMarkdownLayout(
    const MarkdownDocumentLayout& layout,
    Rect outerBounds,
    Vec2 screenMousePos,
    keel::i32 activeCopiedBlock,
    bool interactiveTasks,
    bool showCopyButton,
    bool disabled,
    const keel::HashMap<keel::i32, bool>* taskOverrides
) noexcept {
    MarkdownPassResult out{};
    out.totalWidth = layout.totalWidth;
    out.totalHeight = layout.totalHeight;
    if (disabled || !outerBounds.Contains(screenMousePos)) {
        return out;
    }

    const Vec2 docOrigin = outerBounds.Pos();
    const Vec2 localMouse = screenMousePos - docOrigin;
    const keel::f32 s = layout.scale;

    for (const LinkHitRegion& lr : layout.linkRegions) {
        if (lr.localRect.Contains(localMouse)) {
            out.hoveredLink = lr.url;
            out.hoveredLinkRect = OffsetRect(lr.localRect, docOrigin);
            break;
        }
    }

    if (showCopyButton) {
        for (const CopyBtnHitRegion& cr : layout.copyRegions) {
            const keel::f32 copyBtnW = (activeCopiedBlock == cr.codeBlockIndex) ? (72.0f * s) : (56.0f * s);
            const keel::f32 copyBtnH = 20.0f * s;
            const Rect btnLocalRect(
                cr.boxLocalRect.Right() - copyBtnW - 6.0f * s,
                cr.boxLocalRect.y + (cr.headerH - copyBtnH) * 0.5f,
                copyBtnW,
                copyBtnH
            );
            if (btnLocalRect.Contains(localMouse)) {
                out.hoveredCopyBlock = cr.codeBlockIndex;
                out.hoveredCopyCode = cr.rawCode;
                break;
            }
        }
    }

    if (interactiveTasks) {
        for (const TaskHitRegion& tr : layout.taskRegions) {
            if (tr.localHitRect.Contains(localMouse)) {
                bool isChecked = tr.defaultChecked;
                if (taskOverrides) {
                    if (const bool* ov = taskOverrides->get(tr.taskIndex)) {
                        isChecked = *ov;
                    }
                }
                out.hoveredTaskIndex = tr.taskIndex;
                out.hoveredTaskCurrentState = isChecked;
                break;
            }
        }
    }

    return out;
}

[[nodiscard]] bool IsPointOverDocumentText(const DocumentTextMap& map, Vec2 localMouse) noexcept {
    for (const PositionedLine& ln : map.lines) {
        if (localMouse.y < ln.top || localMouse.y > ln.bottom) {
            continue;
        }
        const keel::usize endTok = keel::min(ln.firstToken + ln.tokenCount, map.tokens.size());
        for (keel::usize ti = ln.firstToken; ti < endTok; ++ti) {
            const PositionedToken& tok = map.tokens[ti];
            if (tok.rect.Contains(localMouse)) {
                return true;
            }
            // Bridge normal inter-word spaces on the same visual line without spanning table column gaps.
            if (ti + 1u < endTok) {
                const PositionedToken& nextTok = map.tokens[ti + 1u];
                const keel::f32 gap = nextTok.rect.x - tok.rect.Right();
                if (gap > 0.0f && gap <= tok.fontSize * 0.75f &&
                    localMouse.x >= tok.rect.Right() && localMouse.x <= nextTok.rect.x) {
                    return true;
                }
            }
        }
    }
    return false;
}

// --- Phase 3B: Zero-Layout Document Rendering with Viewport Frustum Culling ---

void RenderMarkdownDocumentLayout(
    ICanvas& canvas,
    const ParsedMarkdownDoc& doc,
    const MarkdownDocumentLayout& layout,
    Rect outerBounds,
    Rect visibleViewportRect,
    const MarkdownOptions& opts,
    const UiTheme& theme,
    Vec2 screenMousePos,
    keel::i32 hoveredCopyBlock,
    keel::i32 activeCopiedBlock,
    keel::i32 hoveredTaskIndex,
    keel::Optional<const RenderOverlayState&> overlay,
    keel::StringRef copyLabel = "Copy",
    keel::StringRef copiedLabel = "Copied"
) {
    const Vec2 docOrigin = outerBounds.Pos();
    const Vec2 localMouse = screenMousePos - docOrigin;
    const keel::f32 effZoom = layout.effZoom;
    const keel::f32 s = layout.scale;
    const keel::f32 bodyFs = (opts.bodyFontSize.has_value() ? *opts.bodyFontSize : theme.GetFontSize(TextRole::BodyMedium)) * effZoom;

    for (const BlockLayout& bl : layout.blocks) {
        if (bl.astBlockIndex >= doc.blocks.size()) continue;
        const MarkdownBlock& blk = doc.blocks[bl.astBlockIndex];
        const Rect screenBlk = OffsetRect(bl.localBounds, docOrigin);

        // O(1) Viewport Frustum Culling: skip any block completely outside the visible scroll viewport
        if (visibleViewportRect.h > 0.0f &&
            (screenBlk.Bottom() < visibleViewportRect.y - 2.0f || screenBlk.y > visibleViewportRect.Bottom() + 2.0f)) {
            continue;
        }

        switch (bl.kind) {
            case BlockKind::Divider: {
                const keel::f32 ly = screenBlk.y + screenBlk.h * 0.5f;
                canvas.DrawLine({screenBlk.x, ly}, {screenBlk.Right(), ly}, theme.palette.borderSubtle, 1.0f);
                break;
            }

            case BlockKind::Heading: {
                RenderInlineFlowLayout(
                    canvas,
                    bl.flow,
                    docOrigin + bl.flowLocalOrigin,
                    docOrigin,
                    theme.palette.textPrimary,
                    layout.textMap,
                    overlay,
                    theme,
                    localMouse
                );
                if (bl.hasHeadingDivider) {
                    const keel::f32 dy = docOrigin.y + bl.dividerLocalY;
                    canvas.DrawLine({screenBlk.x, dy}, {screenBlk.Right(), dy}, theme.palette.borderSubtle, 1.0f);
                }
                break;
            }

            case BlockKind::Paragraph: {
                RenderInlineFlowLayout(
                    canvas,
                    bl.flow,
                    docOrigin + bl.flowLocalOrigin,
                    docOrigin,
                    theme.palette.textPrimary,
                    layout.textMap,
                    overlay,
                    theme,
                    localMouse
                );
                break;
            }

            case BlockKind::Blockquote: {
                canvas.DrawRoundRect(screenBlk, bl.boxRadius, theme.palette.surfaceElevated.WithAlpha(140));
                canvas.DrawRoundRect(Rect(screenBlk.x, screenBlk.y, 4.0f * s, screenBlk.h), 2.0f * s, theme.palette.borderHover);
                RenderInlineFlowLayout(
                    canvas,
                    bl.flow,
                    docOrigin + bl.flowLocalOrigin,
                    docOrigin,
                    theme.palette.textSecondary,
                    layout.textMap,
                    overlay,
                    theme,
                    localMouse
                );
                break;
            }

            case BlockKind::Alert: {
                const PixelGrid pg = PixelGrid::From(canvas);
                const Color accent = AlertAccentColor(blk.alertKind, theme);
                const Rect snappedBlk = pg.SnapRect(screenBlk);
                canvas.DrawRoundRect(snappedBlk, bl.boxRadius, accent.WithAlpha(24), accent.WithAlpha(90), pg.UnitStepDp());
                canvas.DrawRoundRect(Rect(snappedBlk.x, snappedBlk.y, 4.0f * s, snappedBlk.h), 2.0f * s, accent);

                const Icon ic = AlertIcon(blk.alertKind);
                const keel::f32 icSz = 15.0f * s;
                ic.Render(canvas, Rect(screenBlk.x + bl.padX, screenBlk.y + bl.padY + (bl.headerH - icSz) * 0.5f, icSz, icSz), accent);

                const keel::f32 titleFs = theme.GetFontSize(TextRole::LabelLarge) * effZoom;
                canvas.DrawTextStyled(
                    blk.alertTitle,
                    {screenBlk.x + bl.padX + icSz + 8.0f * s, screenBlk.y + bl.padY + (bl.headerH - titleFs) * 0.5f},
                    titleFs,
                    accent,
                    FontStyle::Bold
                );

                RenderInlineFlowLayout(
                    canvas,
                    bl.flow,
                    docOrigin + bl.flowLocalOrigin,
                    docOrigin,
                    theme.palette.textPrimary,
                    layout.textMap,
                    overlay,
                    theme,
                    localMouse
                );
                break;
            }

            case BlockKind::ListItem: {
                bool isTaskChecked = (blk.taskState == 1);
                if (blk.taskIndex >= 0 && overlay && overlay->taskOverrides) {
                    if (const bool* ov = overlay->taskOverrides->get(blk.taskIndex)) {
                        isTaskChecked = *ov;
                    }
                }

                const Rect markerRect = OffsetRect(bl.markerLocalRect, docOrigin);
                if (blk.taskState >= 0) {
                    const bool cbHovered = (hoveredTaskIndex == blk.taskIndex && blk.taskIndex >= 0);
                    if (isTaskChecked) {
                        const Color checkInk = theme.ResolveOnFillInk(theme.palette.accent, theme.palette.accentText, 3.0f);
                        canvas.DrawRoundRect(markerRect, 3.0f * s, theme.palette.accent);
                        Icon::Check().Render(canvas, markerRect.Inset(2.0f * s), checkInk);
                    } else {
                        canvas.DrawRoundRect(
                            markerRect,
                            3.0f * s,
                            theme.palette.surfaceElevated,
                            cbHovered ? theme.palette.accent : theme.palette.borderHover,
                            cbHovered ? 1.5f : 1.2f
                        );
                    }
                } else if (blk.isOrderedList) {
                    char numBuf[16];
                    const keel::StringRef numStr = keel::format_buf(numBuf, "{}.", blk.listNumber);
                    canvas.DrawTextStyled(
                        numStr,
                        markerRect.Pos(),
                        bodyFs,
                        theme.palette.accent,
                        FontStyle::Bold
                    );
                } else {
                    canvas.DrawRoundRect(markerRect, markerRect.w * 0.5f, theme.palette.accent);
                }

                RenderInlineFlowLayout(
                    canvas,
                    bl.flow,
                    docOrigin + bl.flowLocalOrigin,
                    docOrigin,
                    isTaskChecked ? theme.palette.textSecondary : theme.palette.textPrimary,
                    layout.textMap,
                    overlay,
                    theme,
                    localMouse
                );
                break;
            }

            case BlockKind::CodeBlock: {
                const bool hasCustomBg = opts.codePalette.has_value() && opts.codePalette->editorBg.a > 0;
                const Color codeBg = hasCustomBg ? opts.codePalette->editorBg : theme.palette.surfaceElevated;
                const Color gutterBg = (opts.codePalette.has_value() && opts.codePalette->gutterBg.a > 0)
                    ? opts.codePalette->gutterBg
                    : theme.palette.surface;
                const Color defaultCodeCol = opts.codePalette.has_value()
                    ? opts.codePalette->identifier
                    : theme.palette.textPrimary;
                const Color lineNumCol = opts.codePalette.has_value()
                    ? opts.codePalette->comment
                    : theme.palette.textMuted;
                const Color wsColor = opts.codePalette.has_value()
                    ? opts.codePalette->comment.WithAlpha(110)
                    : theme.palette.textMuted.WithAlpha(110);

                const PixelGrid pg = PixelGrid::From(canvas);
                const Rect snappedBlk = pg.SnapRect(screenBlk);
                canvas.DrawRoundRect(snappedBlk, bl.boxRadius, codeBg, theme.palette.borderSubtle, pg.UnitStepDp());
                canvas.DrawRoundRect(Rect(snappedBlk.x, snappedBlk.y, snappedBlk.w, bl.headerH), bl.boxRadius, gutterBg);
                pg.DrawAlignedLine(
                    canvas,
                    {snappedBlk.x, snappedBlk.y + bl.headerH},
                    {snappedBlk.Right(), snappedBlk.y + bl.headerH},
                    theme.palette.borderSubtle,
                    1.0f
                );

                const keel::f32 lblFs = theme.GetFontSize(TextRole::LabelSmall) * effZoom;
                const keel::StringRef langLabel = blk.codeLang.empty() ? keel::StringRef("code") : blk.codeLang.as_ref();
                canvas.DrawTextStyled(
                    langLabel,
                    {screenBlk.x + bl.padX, screenBlk.y + (bl.headerH - lblFs) * 0.5f},
                    lblFs,
                    lineNumCol,
                    FontStyle::Bold
                );

                if (opts.showCopyButton) {
                    const bool isHov = (hoveredCopyBlock == blk.codeBlockIndex);
                    const bool isCopied = (activeCopiedBlock == blk.codeBlockIndex);
                    const keel::f32 copyBtnW = isCopied ? (72.0f * s) : (56.0f * s);
                    const keel::f32 copyBtnH = 20.0f * s;
                    const Rect copyBtnRect(
                        screenBlk.Right() - copyBtnW - 6.0f * s,
                        screenBlk.y + (bl.headerH - copyBtnH) * 0.5f,
                        copyBtnW,
                        copyBtnH
                    );
                    const Color okAccent = theme.GetSemanticAccent(UiVariant::Success);
                    const Color btnBg = isCopied
                        ? okAccent.WithAlpha(40)
                        : (isHov ? theme.palette.accent.WithAlpha(35) : codeBg);
                    const Color btnBorder = isCopied
                        ? okAccent
                        : (isHov ? theme.palette.accent : theme.palette.borderSubtle);
                    const Color btnText = isCopied
                        ? okAccent
                        : (isHov ? theme.palette.accent : defaultCodeCol);
                    const Rect snappedBtn = pg.SnapRect(copyBtnRect);
                    canvas.DrawRoundRect(snappedBtn, 4.0f * s, btnBg, btnBorder, pg.UnitStepDp());
                    canvas.DrawTextBox(
                        isCopied ? copiedLabel : copyLabel,
                        snappedBtn,
                        lblFs,
                        btnText,
                        0.5f,
                        0.5f
                    );
                }

                canvas.PushClip(Rect(screenBlk.x + 1.0f, screenBlk.y + bl.headerH + 1.0f, screenBlk.w - 2.0f, bl.bodyH - 2.0f));
                if (opts.codeLineNumbers) {
                    canvas.DrawRect(Rect(screenBlk.x, screenBlk.y + bl.headerH, bl.gutterW, bl.bodyH), gutterBg.WithAlpha(180));
                    canvas.DrawLine(
                        {screenBlk.x + bl.gutterW, screenBlk.y + bl.headerH},
                        {screenBlk.x + bl.gutterW, screenBlk.Bottom()},
                        theme.palette.borderSubtle,
                        1.0f
                    );
                }

                const keel::f32 screenCodeStartX = docOrigin.x + bl.codeStartX;
                const keel::f32 lineNumFs = theme.GetFontSize(TextRole::CodeSmall) * effZoom;

                for (const CodeVisualLineLayout& vline : bl.codeVisualLines) {
                    const keel::f32 screenLy = docOrigin.y + vline.localY;
                    const keel::f32 screenTextY = docOrigin.y + vline.textLocalY;

                    if (opts.codeLineNumbers && vline.isFirstSlice) {
                        char lnBuf[16];
                        const keel::StringRef lnStr = keel::format_buf(lnBuf, "%zu", vline.logicalLine + 1);
                        canvas.DrawTextBox(
                            lnStr,
                            Rect(screenBlk.x + 4.0f * s, screenLy, bl.gutterW - 10.0f * s, bl.codeLineH),
                            lineNumFs,
                            lineNumCol,
                            1.0f,
                            0.5f
                        );
                    }

                    const PositionedToken* tok = (vline.tokenIndex < layout.textMap.tokens.size())
                        ? &layout.textMap.tokens[vline.tokenIndex]
                        : nullptr;
                    if (tok) {
                        DrawTokenSelectionAndSearchHighlights(canvas, *tok, layout.textMap.plainText, overlay, theme, docOrigin);
                    }

                    if (opts.codeIndentGuides && vline.isFirstSlice && !vline.sliceStr.empty() && bl.spaceW > 0.0f) {
                        keel::usize leadSpaces = 0;
                        while (leadSpaces < vline.sliceStr.size() && vline.sliceStr[leadSpaces] == ' ') ++leadSpaces;
                        for (keel::usize col = 4; col <= leadSpaces; col += 4) {
                            const keel::f32 gx = keel::round(screenCodeStartX + keel::as<keel::f32>(col) * bl.spaceW);
                            canvas.DrawLine({gx, screenLy}, {gx, screenLy + bl.codeLineH}, theme.palette.borderSubtle.WithAlpha(90), 1.0f);
                        }
                    }

                    if (opts.codeShowWhitespace && !vline.sliceStr.empty() && bl.spaceW > 0.0f) {
                        const keel::f32 dotR = keel::max(1.2f, 1.4f * s);
                        const keel::f32 cy = screenLy + bl.codeLineH * 0.5f;
                        for (keel::usize c = 0; c < vline.sliceStr.size(); ++c) {
                            if (vline.sliceStr[c] == ' ') {
                                const keel::f32 cx = screenCodeStartX + (keel::as<keel::f32>(c) + 0.5f) * bl.spaceW;
                                canvas.DrawRoundRect(Rect(cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f), dotR, wsColor);
                            } else if (vline.sliceStr[c] == '\t') {
                                const keel::f32 x0 = screenCodeStartX + keel::as<keel::f32>(c) * bl.spaceW + 2.0f * s;
                                const keel::f32 x1 = screenCodeStartX + keel::as<keel::f32>(c + 1) * bl.spaceW - 2.0f * s;
                                if (x1 > x0) {
                                    canvas.DrawLine({x0, cy}, {x1, cy}, wsColor, 1.2f);
                                    canvas.DrawLine({x1 - 3.0f * s, cy - 2.5f * s}, {x1, cy}, wsColor, 1.2f);
                                    canvas.DrawLine({x1 - 3.0f * s, cy + 2.5f * s}, {x1, cy}, wsColor, 1.2f);
                                }
                            }
                        }
                    }

                    for (const CodeRenderSpan& sp : vline.renderSpans) {
                        canvas.DrawTextStyled(
                            sp.text,
                            {screenCodeStartX + sp.localOffsetX, screenTextY},
                            bl.codeFs,
                            sp.color,
                            FontStyle::Monospace
                        );
                    }

                    if (tok) {
                        DrawTokenCaretIfPresent(canvas, *tok, layout.textMap.plainText, overlay, theme, docOrigin);
                    }
                }
                canvas.PopClip();
                break;
            }

            case BlockKind::ImageBlock: {
                const PixelGrid pg = PixelGrid::From(canvas);
                const Rect imgRect = pg.SnapRect(OffsetRect(bl.imgLocalRect, docOrigin));
                if (opts.imageCheckerboard) {
                    detail::Image::DrawCheckerboard(canvas, imgRect, bl.imgRadius, theme, 10.0f);
                } else {
                    canvas.DrawRoundRect(imgRect, bl.imgRadius, theme.palette.surfaceElevated);
                }
                if (!canvas.DrawImage(blk.rawText, imgRect, bl.imgRadius, 255)) {
                    canvas.DrawTextBox(
                        blk.imageAlt.empty() ? blk.rawText.as_ref() : blk.imageAlt.as_ref(),
                        imgRect.Inset(8.0f),
                        theme.GetFontSize(TextRole::LabelMedium) * effZoom,
                        theme.palette.textMuted,
                        0.5f,
                        0.5f
                    );
                }
                canvas.DrawRoundRect(imgRect, bl.imgRadius, Color::Transparent(), theme.palette.borderSubtle, pg.UnitStepDp());

                if (!bl.flow.items.empty()) {
                    RenderInlineFlowLayout(
                        canvas,
                        bl.flow,
                        docOrigin + bl.flowLocalOrigin,
                        docOrigin,
                        theme.palette.textMuted,
                        layout.textMap,
                        overlay,
                        theme,
                        localMouse
                    );
                }
                break;
            }

            case BlockKind::Table: {
                if (bl.rowHeights.empty() || bl.colWidths.empty()) break;
                const PixelGrid pg = PixelGrid::From(canvas);
                canvas.DrawRoundRect(pg.SnapRect(screenBlk), bl.boxRadius, theme.palette.surface, theme.palette.borderSubtle, pg.UnitStepDp());

                const keel::usize numRows = bl.rowHeights.size();
                const keel::usize numCols = bl.colWidths.size();
                keel::f32 ry = screenBlk.y;

                for (keel::usize r = 0; r < numRows; ++r) {
                    const keel::f32 rowH = bl.rowHeights[r];
                    const Rect rowRect(screenBlk.x, ry, screenBlk.w, rowH);
                    if (r == 0) {
                        canvas.DrawRoundRect(rowRect, bl.boxRadius, theme.palette.surfaceElevated);
                    } else if (r % 2 == 1) {
                        canvas.DrawRect(rowRect.Inset(1.0f, 0.0f), theme.palette.surfaceElevated.WithAlpha(90));
                    }
                    if (r > 0) {
                        canvas.DrawLine({rowRect.x, ry}, {rowRect.Right(), ry}, theme.palette.borderSubtle, 1.0f);
                    }

                    for (keel::usize c = 0; c < numCols; ++c) {
                        const keel::f32 cx = docOrigin.x + bl.colX[c];
                        const keel::f32 cw = bl.colWidths[c];
                        if (c > 0) {
                            canvas.DrawLine({cx, ry}, {cx, ry + rowH}, theme.palette.borderSubtle, 1.0f);
                        }
                        if (r < bl.cellFlows.size() && c < bl.cellFlows[r].size() && !bl.cellFlows[r][c].items.empty()) {
                            canvas.PushClip(Rect(cx + 1.0f, ry + 1.0f, keel::max(1.0f, cw - 2.0f), keel::max(1.0f, rowH - 2.0f)));
                            RenderInlineFlowLayout(
                                canvas,
                                bl.cellFlows[r][c],
                                docOrigin + bl.cellFlowOrigins[r][c],
                                docOrigin,
                                theme.palette.textPrimary,
                                layout.textMap,
                                overlay,
                                theme,
                                localMouse
                            );
                            canvas.PopClip();
                        }
                    }
                    ry += rowH;
                }
                break;
            }
        }
    }
}

struct MarkdownState {
    keel::u64 docSourceHash{0};
    keel::i32 copiedBlockIndex{-1};
    keel::f32 zoom{1.0f};
    keel::Arc<const MarkdownDocumentLayout> cachedLayout{};

    // Selection & Cursor state
    keel::usize cursorOffset{0};
    keel::usize selAnchorOffset{0};
    bool isDraggingSelection{false};
    keel::f32 preferredCursorX{-1.0f};
    keel::String cachedSelectedText{};

    // Interactive Task List overrides
    keel::HashMap<keel::i32, bool> taskOverrides{};

    // In-document Search state
    bool searchBarOpen{false};
    bool pendingSearchFocus{false};
    bool syncSearchEditBuffer{false};
    Id lastSearchPanelId{Id::Null()};
    Id lastSearchInputId{Id::Null()};
    keel::String searchQuery{};
    keel::i32 activeSearchMatch{0};
    keel::u64 lastRunSeq{0};

    void TrimInactiveCaches() noexcept {
        cachedLayout.reset();
        cachedSelectedText = {};
        if (lastRunSeq == g_lastAnyMarkdownRunSeq) {
            ClearMarkdownThreadCaches();
        }
    }

    bool HasSelection() const noexcept {
        return cursorOffset != selAnchorOffset;
    }
    keel::usize SelMin() const noexcept {
        return keel::min(cursorOffset, selAnchorOffset);
    }
    keel::usize SelMax() const noexcept {
        return keel::max(cursorOffset, selAnchorOffset);
    }
};

MarkdownOptions CloneMarkdownOptionsWithoutCallbacks(const MarkdownOptions& src) noexcept {
    MarkdownOptions dst{};
    dst.align = src.align;
    dst.width = src.width;
    dst.height = src.height;
    dst.background = src.background;
    dst.border = src.border;
    dst.allowZoom = src.allowZoom;
    dst.zoom = src.zoom;
    dst.bodyFontSize = src.bodyFontSize;
    dst.headingScale = src.headingScale;
    dst.inlineCodeFontSize = src.inlineCodeFontSize;
    dst.codeFontSize = src.codeFontSize;
    dst.lineHeightScale = src.lineHeightScale;
    dst.documentPadding = src.documentPadding;
    dst.maxContentWidth = src.maxContentWidth;
    dst.blockGap = src.blockGap;
    dst.paragraphIndent = src.paragraphIndent;
    dst.listIndent = src.listIndent;
    dst.blockPadding = src.blockPadding;
    dst.blockRadius = src.blockRadius;
    dst.headingDividers = src.headingDividers;
    dst.codeLineNumbers = src.codeLineNumbers;
    dst.syntaxHighlight = src.syntaxHighlight;
    dst.showCopyButton = src.showCopyButton;
    dst.codeShowWhitespace = src.codeShowWhitespace;
    dst.codeIndentGuides = src.codeIndentGuides;
    dst.codePalette = src.codePalette;
    dst.imageCheckerboard = src.imageCheckerboard;
    dst.imageMaxHeight = src.imageMaxHeight;
    dst.imageRadius = src.imageRadius;
    dst.enableSelection = src.enableSelection;
    dst.enableSearch = src.enableSearch;
    dst.interactiveTasks = src.interactiveTasks;
    dst.searchQuery = src.searchQuery;
    dst.tooltip = src.tooltip;
    dst.disabled = src.disabled;
    return dst;
}

struct MarkdownPayload {
    keel::StringRef text{};
    MarkdownOptions opts{};
    keel::f32 zoom{1.0f};
    keel::i32 hoveredCopyBlock{-1};
    keel::i32 activeCopiedBlock{-1};
    keel::i32 hoveredTaskIndex{-1};
    bool hasSelection{false};
    keel::usize selMin{0};
    keel::usize selMax{0};
    bool showCaret{false};
    keel::usize caretOffset{0};
    keel::StringRef activeSearchQuery{};
    keel::i32 activeSearchMatch{-1};
    UiStrings strings{};
    const keel::HashMap<keel::i32, bool>* taskOverrides{nullptr};
    const MarkdownDocumentLayout* layout{nullptr};
    mutable ICanvas* lastCanvas{nullptr};
};

void ScrollMarkdownMatchIntoView(
    Context& ctx,
    bool hasPrevDocBounds,
    Rect prevDocUnclippedRect,
    const DocumentTextMap& textMap,
    keel::ArrayRef<SearchMatchRange> matches,
    keel::i32 activeMatchIdx,
    keel::f32 topOverlayReserve = 42.0f
) {
    if (!hasPrevDocBounds || matches.empty() || activeMatchIdx < 0 ||
        keel::as<keel::usize>(activeMatchIdx) >= matches.size() ||
        textMap.lines.empty()) {
        return;
    }
    for (Node* cur = ctx.GetCurrentContainer(); cur != nullptr; cur = cur->parent) {
        if (cur->scroll == nullptr || !cur->scroll->solverManaged || !cur->id.IsValid()) {
            continue;
        }
        const bool allowV = (cur->scroll->orientation == Orientation::Vertical ||
                             cur->scroll->orientation == Orientation::Both);
        if (!allowV) {
            continue;
        }
        const Rect scrollBounds = ctx.GetPrevFrameBounds(cur->id);
        if (scrollBounds.h <= 1.0f) {
            break;
        }
        const keel::usize li = FindLineForCharOffset(textMap, matches[keel::as<keel::usize>(activeMatchIdx)].start);
        if (li >= textMap.lines.size()) {
            break;
        }
        const PositionedLine& ln = textMap.lines[li];
        auto& scState = ctx.GetOrCreatePersistentState<detail::ScrollState>(cur->id);
        const keel::f32 padTop = cur->padding.top;
        const keel::f32 padBot = cur->padding.bottom;
        const keel::f32 viewH = keel::max(24.0f, scrollBounds.h - padTop - padBot);
        const keel::f32 docOffsetInScroll = prevDocUnclippedRect.y - (scrollBounds.y + padTop - scState.offset.y);
        const keel::f32 matchTop = docOffsetInScroll + ln.top;
        const keel::f32 matchBottom = docOffsetInScroll + ln.bottom;
        const keel::f32 topClear = keel::min(topOverlayReserve, viewH * 0.4f);
        const keel::f32 safeTop = scState.offset.y + topClear;
        const keel::f32 safeBottom = scState.offset.y + viewH - 8.0f;
        if (matchTop < safeTop) {
            scState.offset.y = keel::max(0.0f, matchTop - topClear);
        } else if (matchBottom > safeBottom) {
            scState.offset.y = keel::max(0.0f, matchBottom - (viewH - 8.0f));
        }
        cur->scroll->offset.y = scState.offset.y;
        ctx.RequestRepaint(2);
        break;
    }
}

} // namespace

MarkdownResponse detail::Markdown::Run(
    Context& ctx,
    keel::StringRef markdownText,
    const MarkdownOptions& opts,
    keel::CallSite loc
) {

    const Id id = ctx.MakeChildId(loc);
    const bool effectiveDisabled = opts.disabled || ctx.IsDisabled();
    const UiSize activeSize = opts.size;
    const UiTheme& theme = ctx.GetTheme();

    MarkdownOptions optsCopy = CloneMarkdownOptionsWithoutCallbacks(opts);
    if (optsCopy.width.IsAuto()) {
        optsCopy.width = Control::ResolveWidthMode(ctx, opts.width, SizeMode::Stretch);
    }
    optsCopy.searchQuery = ctx.AllocString(opts.searchQuery);
    optsCopy.tooltip = ctx.AllocText(opts.tooltip);

    auto& state = ctx.GetOrCreatePersistentState<MarkdownState>(id);
    state.lastRunSeq = ++g_lastAnyMarkdownRunSeq;
    const auto doc = GetOrParseMarkdown(markdownText);
    if (state.docSourceHash != doc->sourceHash) {
        state.docSourceHash = doc->sourceHash;
        state.cursorOffset = 0;
        state.selAnchorOffset = 0;
        state.preferredCursorX = -1.0f;
        state.taskOverrides.clear();
    }

    if (optsCopy.zoom != nullptr) {
        state.zoom = keel::clamp(*optsCopy.zoom, 0.5f, 3.0f);
    }

    if (optsCopy.enableSelection || optsCopy.enableSearch) {
        ctx.RegisterFocusable(id, effectiveDisabled);
    }

    Response baseRes = ctx.Interact(id);
    bool mdDirectFocused = !effectiveDisabled && ctx.IsFocused(id);
    bool isFocused = !effectiveDisabled && ctx.IsFocusWithin(id);
    baseRes.focused = isFocused;
    MarkdownResponse res{};
    static_cast<Response&>(res) = baseRes;

    // 1. Handle Smooth Zoom (2-Finger Pinch, Ctrl+Wheel & KeyAction::ZoomIn/ZoomOut/ZoomReset)
    if (optsCopy.allowZoom && !effectiveDisabled) {
        const ZoomInputResult zr = InteractZoom(ctx, id, baseRes.rect, state.zoom, {
            .minZoom = 0.5f,
            .maxZoom = 3.0f,
            .defaultZoom = 1.0f,
            .step = 0.10f,
            .mode = ZoomStepMode::LinearSnap,
            .hovered = baseRes.hovered,
            .focused = isFocused
        });
        if (zr.zoomChanged) {
            detail::ScrollArea::AnchorVerticalZoom(ctx, ctx.GetPrevUnclippedBounds(id), zr.focalPos.y, zr.scaleRatio);
            state.zoom = zr.zoom;
            if (optsCopy.zoom != nullptr) {
                *optsCopy.zoom = state.zoom;
            }
            res.changed = true;
        }
    }
    res.currentZoom = state.zoom;

    // 2. Resolve cached Document Layout & DocumentTextMap on previous unclipped bounds (O(1) on cache hit)
    ICanvas* hitCanvas = ctx.GetCanvas();
    Rect hitBounds = ctx.GetPrevUnclippedBounds(id);
    const bool hasPrevDocBounds = (hitBounds.w > 0.0f && hitBounds.h > 0.0f);
    if (hitBounds.w <= 0.0f) {
        hitBounds = Rect(0.0f, 0.0f, 520.0f, 400.0f);
    }
    const Rect ctrlRect = hitBounds;

    state.cachedLayout = GetOrBuildMarkdownLayout(hitCanvas, ctrlRect.w, doc, optsCopy, theme, state.zoom);
    const MarkdownDocumentLayout& layout = *state.cachedLayout;
    const DocumentTextMap& textMap = layout.textMap;

    const MarkdownPassResult hit = HitTestMarkdownLayout(
        layout,
        ctrlRect,
        baseRes.hovered ? ctx.GetMousePos() : Vec2{-100000.0f, -100000.0f},
        state.copiedBlockIndex,
        optsCopy.interactiveTasks,
        optsCopy.showCopyButton,
        effectiveDisabled,
        &state.taskOverrides
    );

    const keel::usize maxOffset = textMap.plainText.size();
    state.cursorOffset = keel::min(state.cursorOffset, maxOffset);
    state.selAnchorOffset = keel::min(state.selAnchorOffset, maxOffset);

    keel::i32 hoveredCopyBlock = hit.hoveredCopyBlock;

    // 3. Handle Links, Copy Button, Task Checkboxes, and Mouse Text Selection
    if (!effectiveDisabled) {
        if (baseRes.hovered) {
            if (!hit.hoveredLink.empty()) {
                ctx.SetTooltip(hit.hoveredLink, hit.hoveredLinkRect);
                if (baseRes.clicked) {
                    res.clickedLink = hit.hoveredLink;
                    res.changed = true;
                    if (opts.onLinkClick) {
                        opts.onLinkClick(hit.hoveredLink);
                    }
                }
            } else if (hit.hoveredCopyBlock >= 0) {
                if (baseRes.clicked) {
                    state.copiedBlockIndex = hit.hoveredCopyBlock;
                    res.copiedBlockIndex = hit.hoveredCopyBlock;
                    res.changed = true;
                    ctx.SetClipboardText(hit.hoveredCopyCode);
                }
            } else if (hit.hoveredTaskIndex >= 0 && optsCopy.interactiveTasks) {
                if (baseRes.clicked) {
                    const bool nextChecked = !hit.hoveredTaskCurrentState;
                    state.taskOverrides.put(hit.hoveredTaskIndex, nextChecked);
                    res.toggledTaskIndex = hit.hoveredTaskIndex;
                    res.toggledTaskChecked = nextChecked;
                    res.changed = true;
                    if (opts.onTaskToggle) {
                        opts.onTaskToggle(hit.hoveredTaskIndex, nextChecked);
                    }
                }
            } else if (!opts.tooltip.empty()) {
                ctx.SetTooltip(opts.tooltip, baseRes.rect);
            }
        }

        // Mouse click / double-click / drag selection (using document-local mouse coordinates)
        const bool clickedInteractiveSubElement =
            !hit.hoveredLink.empty() || hit.hoveredCopyBlock >= 0 || (hit.hoveredTaskIndex >= 0 && optsCopy.interactiveTasks);

        if (optsCopy.enableSelection && baseRes.hovered && ctx.IsMouseClicked() && !clickedInteractiveSubElement) {
            ctx.RequestFocus(id);
            const Vec2 localMouse = ctx.GetMousePos() - ctrlRect.Pos();
            const keel::usize hitOff = HitTestDocumentCharOffset(textMap, hitCanvas, localMouse);
            state.preferredCursorX = -1.0f;
            if (baseRes.doubleClicked) {
                TextUtil::SelectWordAt(textMap.plainText, hitOff, state.selAnchorOffset, state.cursorOffset);
                state.isDraggingSelection = false;
            } else {
                state.cursorOffset = hitOff;
                if (!ctx.GetKeyModifiers().shift) {
                    state.selAnchorOffset = hitOff;
                }
                state.isDraggingSelection = true;
            }
        } else if (state.isDraggingSelection) {
            if (ctx.IsTouchPanning()) {
                state.isDraggingSelection = false;
                state.cursorOffset = state.selAnchorOffset;
            } else if (ctx.IsMouseDown()) {
                const Vec2 localMouse = ctx.GetMousePos() - ctrlRect.Pos();
                state.cursorOffset = HitTestDocumentCharOffset(textMap, hitCanvas, localMouse);
                state.preferredCursorX = -1.0f;
            } else {
                state.isDraggingSelection = false;
            }
        }
        // Update mouse cursor shape for active selection drag, interactive elements, or selectable text
        if (state.isDraggingSelection) {
            ctx.SetCursor(CursorType::Text);
        } else if (baseRes.hovered) {
            if (clickedInteractiveSubElement) {
                ctx.SetCursor(CursorType::Pointer);
            } else if (optsCopy.enableSelection &&
                       IsPointOverDocumentText(textMap, ctx.GetMousePos() - ctrlRect.Pos())) {
                ctx.SetCursor(CursorType::Text);
            }
        }
    }

    // 4. Composite Search Bar (`AnchoredOverlay` + `InputField`) & Keyboard Actions
    bool scrollMatchNow = false;
    if ((isFocused || baseRes.hovered) && !effectiveDisabled && optsCopy.enableSearch) {
        if (ctx.ConsumeAction(KeyAction::Find)) {
            state.searchBarOpen = true;
            state.pendingSearchFocus = true;
            state.syncSearchEditBuffer = true;
            if (mdDirectFocused && state.HasSelection() && state.SelMax() <= textMap.plainText.size()) {
                const keel::StringRef selSlice = textMap.plainText.as_ref().substr(
                    state.SelMin(),
                    state.SelMax() - state.SelMin()
                );
                if (!selSlice.empty() && selSlice.size() <= 128u &&
                    selSlice.find('\n') == keel::StringRef::npos &&
                    selSlice.find('\r') == keel::StringRef::npos) {
                    state.searchQuery.assign(selSlice);
                    state.activeSearchMatch = 0;
                }
            }
            scrollMatchNow = true;
            ctx.ResetCursorBlink();
            ctx.RequestRepaint(2);
        }
    }

    if (isFocused && !effectiveDisabled && optsCopy.enableSearch) {
        const bool fNext = ctx.ConsumeAction(KeyAction::FindNext);
        const bool fPrev = !fNext && ctx.ConsumeAction(KeyAction::FindPrev);
        if (fNext || fPrev) {
            if (!state.searchBarOpen) {
                state.searchBarOpen = true;
            }
            state.activeSearchMatch += fPrev ? -1 : 1;
            scrollMatchNow = true;
            ctx.RequestRepaint(2);
        }
    }

    Node* node = ctx.CreateNode(NodeType::Markdown, id, effectiveDisabled);
    Node* overlayNode = nullptr;
    keel::Array<SearchMatchRange> matches;
    bool matchesComputed = false;
    keel::StringRef effectiveQuery{};

    auto recomputeMatches = [&]() {
        effectiveQuery = !optsCopy.searchQuery.empty()
            ? optsCopy.searchQuery
            : state.searchQuery.as_ref();
        matches = FindSearchMatches(textMap.plainText, effectiveQuery);
        matchesComputed = true;
        if (!matches.empty()) {
            const keel::i32 mCount = keel::as<keel::i32>(matches.size());
            if (state.activeSearchMatch < 0) {
                state.activeSearchMatch = ((state.activeSearchMatch % mCount) + mCount) % mCount;
            } else {
                state.activeSearchMatch = state.activeSearchMatch % mCount;
            }
        }
    };

    if (state.searchBarOpen && optsCopy.enableSearch) {
        const UiStrings& uiStr = ctx.GetStrings();
        const UiSize tbSize = UiSize::Xs;
        const ComponentMetrics& scm = theme.GetMetrics(tbSize);
        const keel::f32 ovPad = keel::max(3.0f, scm.itemGap * 0.60f);
        const keel::f32 ovGap = keel::max(2.0f, scm.itemGap * 0.45f);
        const keel::f32 ovRightMargin = 10.0f;
        const keel::f32 ovTopMargin = 8.0f;
        const keel::f32 ovLeftMargin = 8.0f;
        const keel::f32 ovBottomMargin = 8.0f;
        const keel::f32 ovRad = theme.ResolveRadius(keel::kNullOpt, tbSize);

        ButtonOptions sqMeasureOpts{};
        sqMeasureOpts.icon = Icon::Close();
        sqMeasureOpts.square = true;
        const keel::f32 sqBtn = detail::Button::Measure(sqMeasureOpts, tbSize, hitCanvas, theme).x;
        const keel::f32 countW = keel::round(scm.defaultHeight * 2.4f);
        const keel::f32 maxPanelW = 284.0f;
        const keel::f32 availPanelW = hasPrevDocBounds
            ? keel::min(maxPanelW, keel::max(140.0f, ctrlRect.w - ovRightMargin - ovLeftMargin))
            : maxPanelW;
        const keel::f32 trailW = sqBtn * 3.0f + countW + ovGap * 4.0f;
        const keel::f32 findInputW = keel::max(
            scm.defaultHeight * 2.4f,
            availPanelW - ovPad * 2.0f - trailW
        );

        bool closeSearchRequested = false;

        ctx.PushContainer(node);
        {
            auto idScope = ctx.IdScope(id.value);
            auto ownerScope = ctx.ScopedFocusOwner(id, /*trapTab=*/false);

            const Id searchPanelId = ctx.MakeChildId(keel::CallSite::current());
            state.lastSearchPanelId = searchPanelId;

            if (auto ov = detail::BeginAnchoredOverlay(ctx, searchPanelId, {
                .align = detail::AnchoredOverlayAlign::TopRight,
                .hostMargin = Padding(ovLeftMargin, ovTopMargin, ovRightMargin, ovBottomMargin),
                .padding = Padding::All(ovPad),
                .gap = ovGap,
                .cornerRadius = ovRad,
                .size = tbSize,
                .direction = FlexDirection::Row
            })) {
                overlayNode = ov.GetNode();

                if (auto row = guikit::Row(ctx, {
                    .gap = ovGap,
                    .padding = Padding::All(0.0f),
                    .align = Alignment::Center,
                    .width = SizeMode::Fit,
                    .height = SizeMode::Fit
                })) {
                    {
                        auto trapScope = ctx.ScopedFocusOwner(searchPanelId, /*trapTab=*/true);
                        constexpr keel::CallSite kFindLoc = keel::CallSite::current();
                        const Id findInputId = ctx.PeekNextChildId(kFindLoc);
                        state.lastSearchInputId = findInputId;
                        if (state.pendingSearchFocus) {
                            ctx.BindFocusOwner(id, findInputId, /*trapTab=*/false);
                            ctx.BindFocusOwner(searchPanelId, findInputId, /*trapTab=*/true);
                            ctx.RequestFocus(findInputId, FocusReason::Keyboard);
                            state.pendingSearchFocus = false;
                        }
                        if (state.syncSearchEditBuffer) {
                            state.syncSearchEditBuffer = false;
                            if (ctx.IsFocused(findInputId) || ctx.HasActiveTextEdit(findInputId)) {
                                ctx.EnsureTextEdit(findInputId, state.searchQuery.as_ref(), /*multiline=*/false, effectiveDisabled);
                                ctx.SetTextEditBuffer(findInputId, state.searchQuery.as_ref());
                                ctx.SetTextEditCursor(findInputId, state.searchQuery.size(), 0u);
                            }
                        }
                        const Response findRes = guikit::InputField(ctx, state.searchQuery, {
                            .placeholder = uiStr.findInDocumentPlaceholder,
                            .selectAllOnFocus = true,
                            .blurOnSubmit = false,
                            .blurOnCancel = false,
                            .showPlaceholderWhenFocused = true,
                            .disabled = effectiveDisabled,
                            .size = tbSize,
                            .width = AxisSize::Fixed(findInputW)
                        }, kFindLoc);
                        if (findRes.changed) {
                            state.activeSearchMatch = 0;
                            scrollMatchNow = true;
                            ctx.RequestRepaint(2);
                        }
                        if (findRes.submitted) {
                            state.activeSearchMatch += 1;
                            scrollMatchNow = true;
                            ctx.RequestRepaint(2);
                        } else if (ctx.IsFocused(findInputId)) {
                            KeyModifiers eMods{};
                            if ((ctx.ConsumeKey(Key::Enter, eMods) || ctx.ConsumeKey(Key::NumpadEnter, eMods)) && eMods.shift) {
                                state.activeSearchMatch -= 1;
                                scrollMatchNow = true;
                                ctx.RequestRepaint(2);
                            }
                        }
                    }

                    recomputeMatches();

                    char cntBuf[32]{};
                    const keel::StringRef cntStr = (effectiveQuery.empty() || matches.empty())
                        ? keel::StringRef("0/0")
                        : keel::format_buf(cntBuf, "{}/{}", state.activeSearchMatch + 1, keel::as<keel::i32>(matches.size()));
                    const UiVariant cntVar = (!effectiveQuery.empty() && matches.empty())
                        ? UiVariant::Danger
                        : UiVariant::Secondary;
                    if (auto cntBox = guikit::Row(ctx, {
                        .padding = Padding::All(0.0f),
                        .align = Alignment::Center,
                        .justify = Justify::Center,
                        .width = AxisSize::Fixed(countW),
                        .height = SizeMode::Fit
                    })) {
                        guikit::Text(ctx, cntStr, {
                            .role = TextRole::LabelSmall,
                            .variant = cntVar
                        });
                    }

                    if (guikit::Button(ctx, {
                        .icon = Icon::ChevronUp(),
                        .square = true,
                        .focusable = false,
                        .tooltip = ctx.FormatTooltip("Previous Match", KeyAction::FindPrev),
                        .disabled = effectiveDisabled || matches.empty(),
                        .size = tbSize,
                        .style = ButtonStyle::Ghost
                    })) {
                        state.activeSearchMatch -= 1;
                        recomputeMatches();
                        scrollMatchNow = true;
                    }

                    if (guikit::Button(ctx, {
                        .icon = Icon::ChevronDown(),
                        .square = true,
                        .focusable = false,
                        .tooltip = ctx.FormatTooltip("Next Match", KeyAction::FindNext),
                        .disabled = effectiveDisabled || matches.empty(),
                        .size = tbSize,
                        .style = ButtonStyle::Ghost
                    })) {
                        state.activeSearchMatch += 1;
                        recomputeMatches();
                        scrollMatchNow = true;
                    }

                    if (guikit::Button(ctx, {
                        .icon = Icon::Close(),
                        .square = true,
                        .focusable = false,
                        .tooltip = ctx.FormatTooltip("Close", KeyAction::Cancel),
                        .disabled = effectiveDisabled,
                        .size = tbSize,
                        .style = ButtonStyle::Ghost
                    })) {
                        closeSearchRequested = true;
                    }
                }
            }
        }
        ctx.PopContainer(node);

        mdDirectFocused = !effectiveDisabled && ctx.IsFocused(id);
        isFocused = !effectiveDisabled && ctx.IsFocusWithin(id);
        res.focused = isFocused;

        if (!effectiveDisabled && isFocused && !mdDirectFocused && ctx.ConsumeAction(KeyAction::Cancel)) {
            closeSearchRequested = true;
        } else if (!effectiveDisabled && mdDirectFocused && !state.HasSelection() && ctx.ConsumeAction(KeyAction::Cancel)) {
            closeSearchRequested = true;
        }

        if (closeSearchRequested) {
            state.searchBarOpen = false;
            state.pendingSearchFocus = false;
            if (overlayNode != nullptr) {
                node->RemoveChild(overlayNode);
                overlayNode = nullptr;
            }
            ctx.RequestFocus(id, FocusReason::Keyboard);
            mdDirectFocused = !effectiveDisabled && ctx.IsFocused(id);
            isFocused = !effectiveDisabled && ctx.IsFocusWithin(id);
            res.focused = isFocused;
            ctx.RequestRepaint(2);
        }
    }

    if (mdDirectFocused && !effectiveDisabled) {
        if (optsCopy.enableSelection) {
            auto moveCursorHoriz = [&](keel::usize newOff, bool extendSelection) {
                state.cursorOffset = keel::min(newOff, maxOffset);
                if (!extendSelection) {
                    state.selAnchorOffset = state.cursorOffset;
                }
                state.preferredCursorX = -1.0f;
                ctx.RequestRepaint(2);
            };

            auto moveCursorVert = [&](keel::i32 lineDelta, bool extendSelection) {
                if (textMap.lines.empty()) return;
                const keel::usize curLine = FindLineForCharOffset(textMap, state.cursorOffset);
                if (state.preferredCursorX < 0.0f) {
                    state.preferredCursorX = GetCursorXForOffset(textMap, hitCanvas, state.cursorOffset);
                }
                const keel::i32 targetLine = keel::clamp(
                    keel::as<keel::i32>(curLine) + lineDelta,
                    0,
                    keel::as<keel::i32>(textMap.lines.size()) - 1
                );
                const PositionedLine& ln = textMap.lines[keel::as<keel::usize>(targetLine)];
                const keel::f32 targetY = (ln.top + ln.bottom) * 0.5f;
                state.cursorOffset = HitTestDocumentCharOffset(textMap, hitCanvas, {state.preferredCursorX, targetY});
                if (!extendSelection) {
                    state.selAnchorOffset = state.cursorOffset;
                }
                ctx.RequestRepaint(2);
            };

            if (ctx.ConsumeAction(KeyAction::Copy)) {
                if (state.HasSelection()) {
                    const keel::usize s0 = state.SelMin();
                    const keel::usize s1 = state.SelMax();
                    ctx.SetClipboardText(textMap.plainText.as_ref().substr(s0, s1 - s0));
                }
            } else if (ctx.ConsumeAction(KeyAction::SelectAll)) {
                state.selAnchorOffset = 0;
                state.cursorOffset = maxOffset;
                state.preferredCursorX = -1.0f;
            } else if (ctx.ConsumeAction(KeyAction::Cancel)) {
                state.selAnchorOffset = state.cursorOffset;
            } else if (ctx.ConsumeAction(KeyAction::MoveLeft)) {
                if (state.HasSelection()) {
                    moveCursorHoriz(state.SelMin(), false);
                } else {
                    moveCursorHoriz(TextUtil::PrevCharBoundary(textMap.plainText, state.cursorOffset), false);
                }
            } else if (ctx.ConsumeAction(KeyAction::MoveRight)) {
                if (state.HasSelection()) {
                    moveCursorHoriz(state.SelMax(), false);
                } else {
                    moveCursorHoriz(TextUtil::NextCharBoundary(textMap.plainText, state.cursorOffset), false);
                }
            } else if (ctx.ConsumeAction(KeyAction::SelectLeft)) {
                moveCursorHoriz(TextUtil::PrevCharBoundary(textMap.plainText, state.cursorOffset), true);
            } else if (ctx.ConsumeAction(KeyAction::SelectRight)) {
                moveCursorHoriz(TextUtil::NextCharBoundary(textMap.plainText, state.cursorOffset), true);
            } else if (ctx.ConsumeAction(KeyAction::MoveWordLeft)) {
                moveCursorHoriz(TextUtil::PrevWordBoundary(textMap.plainText, state.cursorOffset), false);
            } else if (ctx.ConsumeAction(KeyAction::MoveWordRight)) {
                moveCursorHoriz(TextUtil::NextWordBoundary(textMap.plainText, state.cursorOffset), false);
            } else if (ctx.ConsumeAction(KeyAction::SelectWordLeft)) {
                moveCursorHoriz(TextUtil::PrevWordBoundary(textMap.plainText, state.cursorOffset), true);
            } else if (ctx.ConsumeAction(KeyAction::SelectWordRight)) {
                moveCursorHoriz(TextUtil::NextWordBoundary(textMap.plainText, state.cursorOffset), true);
            } else if (ctx.ConsumeAction(KeyAction::MoveUp)) {
                moveCursorVert(-1, false);
            } else if (ctx.ConsumeAction(KeyAction::MoveDown)) {
                moveCursorVert(1, false);
            } else if (ctx.ConsumeAction(KeyAction::SelectUp)) {
                moveCursorVert(-1, true);
            } else if (ctx.ConsumeAction(KeyAction::SelectDown)) {
                moveCursorVert(1, true);
            } else if (ctx.ConsumeAction(KeyAction::MovePageUp)) {
                moveCursorVert(-10, false);
            } else if (ctx.ConsumeAction(KeyAction::MovePageDown)) {
                moveCursorVert(10, false);
            } else if (ctx.ConsumeAction(KeyAction::SelectPageUp)) {
                moveCursorVert(-10, true);
            } else if (ctx.ConsumeAction(KeyAction::SelectPageDown)) {
                moveCursorVert(10, true);
            } else if (ctx.ConsumeAction(KeyAction::MoveLineStart)) {
                if (!textMap.lines.empty()) {
                    const keel::usize li = FindLineForCharOffset(textMap, state.cursorOffset);
                    moveCursorHoriz(textMap.lines[li].charStart, false);
                }
            } else if (ctx.ConsumeAction(KeyAction::MoveLineEnd)) {
                if (!textMap.lines.empty()) {
                    const keel::usize li = FindLineForCharOffset(textMap, state.cursorOffset);
                    moveCursorHoriz(textMap.lines[li].charEnd, false);
                }
            } else if (ctx.ConsumeAction(KeyAction::SelectLineStart)) {
                if (!textMap.lines.empty()) {
                    const keel::usize li = FindLineForCharOffset(textMap, state.cursorOffset);
                    moveCursorHoriz(textMap.lines[li].charStart, true);
                }
            } else if (ctx.ConsumeAction(KeyAction::SelectLineEnd)) {
                if (!textMap.lines.empty()) {
                    const keel::usize li = FindLineForCharOffset(textMap, state.cursorOffset);
                    moveCursorHoriz(textMap.lines[li].charEnd, true);
                }
            } else if (ctx.ConsumeAction(KeyAction::MoveDocStart)) {
                moveCursorHoriz(0, false);
            } else if (ctx.ConsumeAction(KeyAction::MoveDocEnd)) {
                moveCursorHoriz(maxOffset, false);
            } else if (ctx.ConsumeAction(KeyAction::SelectDocStart)) {
                moveCursorHoriz(0, true);
            } else if (ctx.ConsumeAction(KeyAction::SelectDocEnd)) {
                moveCursorHoriz(maxOffset, true);
            }
        }
    }

    // 5. Compute Search Matches & Selected Text for Response
    if (!matchesComputed) {
        recomputeMatches();
    }
    res.searchMatchCount = keel::as<keel::i32>(matches.size());
    res.activeSearchMatch = matches.empty() ? -1 : state.activeSearchMatch;

    if (scrollMatchNow && !matches.empty()) {
        ScrollMarkdownMatchIntoView(ctx, hasPrevDocBounds, ctrlRect, textMap, matches.as_ref(), state.activeSearchMatch);
    }

    if (state.HasSelection() && state.SelMax() <= textMap.plainText.size()) {
        state.cachedSelectedText.assign(textMap.plainText.as_ref().substr(state.SelMin(), state.SelMax() - state.SelMin()));
        res.selectedText = state.cachedSelectedText.as_ref();
    }

    // 6. Populate Node & Payload
    const bool showSearchHighlights = (state.searchBarOpen && optsCopy.enableSearch) || !optsCopy.searchQuery.empty();
    const keel::StringRef highlightQuery = showSearchHighlights ? effectiveQuery : keel::StringRef{};
    auto* payload = ctx.AllocPayload<MarkdownPayload>();
    payload->text = ctx.AllocString(markdownText);
    payload->opts = CloneMarkdownOptionsWithoutCallbacks(optsCopy);
    payload->zoom = state.zoom;
    payload->hoveredCopyBlock = hoveredCopyBlock;
    payload->activeCopiedBlock = state.copiedBlockIndex;
    payload->hoveredTaskIndex = hit.hoveredTaskIndex;
    payload->hasSelection = optsCopy.enableSelection && state.HasSelection();
    payload->selMin = state.SelMin();
    payload->selMax = state.SelMax();
    payload->showCaret = optsCopy.enableSelection && mdDirectFocused;
    payload->caretOffset = state.cursorOffset;
    payload->activeSearchQuery = ctx.AllocString(highlightQuery);
    payload->activeSearchMatch = showSearchHighlights ? res.activeSearchMatch : -1;
    payload->strings = ctx.GetStrings();
    payload->taskOverrides = &state.taskOverrides;
    payload->layout = state.cachedLayout.get();
    payload->lastCanvas = ctx.GetCanvas();
    node->SetPayload(payload);

    node->visualHash = keel::hash_args(
        doc->sourceHash,
        state.zoom,
        keel::as<keel::u8>(optsCopy.align),
        optsCopy.width,
        optsCopy.height,
        optsCopy.background,
        optsCopy.border,
        optsCopy.bodyFontSize.value_or(-1.0f),
        optsCopy.headingScale,
        optsCopy.inlineCodeFontSize.value_or(-1.0f),
        optsCopy.codeFontSize.value_or(-1.0f),
        optsCopy.lineHeightScale,
        optsCopy.documentPadding,
        optsCopy.maxContentWidth.value_or(-1.0f),
        optsCopy.blockGap,
        optsCopy.paragraphIndent,
        optsCopy.listIndent,
        optsCopy.blockPadding,
        optsCopy.blockRadius,
        optsCopy.headingDividers,
        optsCopy.codeLineNumbers,
        optsCopy.syntaxHighlight,
        optsCopy.showCopyButton,
        optsCopy.codeShowWhitespace,
        optsCopy.codeIndentGuides,
        optsCopy.codePalette.has_value() ? optsCopy.codePalette->editorBg.ToUint32() : 0u,
        optsCopy.codePalette.has_value() ? optsCopy.codePalette->keyword.ToUint32() : 0u,
        optsCopy.imageCheckerboard,
        optsCopy.imageMaxHeight,
        optsCopy.imageRadius,
        hoveredCopyBlock,
        hit.hoveredTaskIndex,
        state.copiedBlockIndex,
        payload->hasSelection,
        payload->selMin,
        payload->selMax,
        payload->showCaret,
        payload->caretOffset,
        payload->activeSearchQuery,
        payload->activeSearchMatch,
        state.taskOverrides.size(),
        activeSize,
        effectiveDisabled
    );

    node->measureFn = [](const Node* n, keel::f32 availableWidth, ICanvas* canvas, const UiTheme& th) noexcept -> Vec2 {
        const auto* p = n->As<MarkdownPayload>();
        if (!p) return {0.0f, 0.0f};
        if (canvas) {
            p->lastCanvas = canvas;
        }
        if (availableWidth <= 0.0f && p->layout != nullptr) {
            const keel::f32 finalH = p->opts.height.IsFixed()
                ? p->opts.height.Dp()
                : p->layout->totalHeight;
            return {keel::max(p->layout->outerWidth, p->layout->totalWidth), finalH};
        }
        MarkdownOptions mOpts = CloneMarkdownOptionsWithoutCallbacks(p->opts);
        if (n->widthMode == SizeMode::Stretch && !mOpts.width.IsFixed()) {
            mOpts.width = SizeMode::Stretch;
        }
        keel::f32 z = p->zoom;
        mOpts.zoom = z;
        return detail::Markdown::Measure(p->text, mOpts, n->uiSize, canvas ? canvas : p->lastCanvas, th, availableWidth);
    };
    node->renderFn = [](const Node* n, ICanvas& canvas, const UiTheme& th) noexcept {
        const auto* p = n->As<MarkdownPayload>();
        if (!p) return;

        if (p->opts.background.IsBackgroundEnabled(false) || p->opts.border.color.HasAny() || p->opts.border.width > 0.0f) {
            const bool interactiveBg = !p->opts.background.IsSurface();
            const Color bgCol = p->opts.background.IsBackgroundEnabled(false)
                ? th.ResolveColor(p->opts.background, interactiveBg && n->hovered, interactiveBg && n->pressed, n->disabled, th.palette.surface)
                : Color::Transparent();
            const Color bCol = th.ResolveColor(p->opts.border.color, n->hovered, n->pressed, n->disabled, th.palette.border);
            const keel::f32 bW = (p->opts.border.width > 0.0f) ? p->opts.border.width : (p->opts.border.color.HasAny() ? 1.0f : 0.0f);
            const keel::f32 bR = p->opts.border.radius.has_value() ? *p->opts.border.radius : 0.0f;
            const PixelGrid pg = PixelGrid::From(canvas);
            canvas.DrawRoundRect(pg.SnapRect(n->computedRect), bR, bgCol, bCol, pg.StrokeDp(bW));
        }

        const Rect ctrlRect = n->computedRect;

        // Compute visible viewport rect in the Markdown node's local space by intersecting with clipping ancestors,
        // transforming across any scaled Zone boundaries so O(1) block frustum culling never clips visible blocks.
        Rect visibleRect = ctrlRect;
        Transform2D nodeToAnc{};
        for (const Node* cur = n; cur->parent != nullptr; cur = cur->parent) {
            const keel::f32 relScale = cur->GetRelativeScale();
            if (relScale > 0.0f && keel::abs(relScale - 1.0f) > 1e-6f) {
                const Transform2D localToParent = Transform2D::ScaleAbout(
                    Vec2{cur->computedRect.x, cur->computedRect.y},
                    relScale
                );
                nodeToAnc = localToParent.Then(nodeToAnc);
            }
            const Node* anc = cur->parent;
            if (anc->clipChildren) {
                const Rect ancLocalRect = nodeToAnc.IsIdentity()
                    ? anc->computedRect
                    : nodeToAnc.Invert(anc->computedRect);
                visibleRect = visibleRect.Intersect(ancLocalRect);
            }
        }

        keel::Arc<const MarkdownDocumentLayout> layoutHolder;
        const MarkdownDocumentLayout& layout =
            (p->layout != nullptr && keel::abs(p->layout->outerWidth - ctrlRect.w) < 1.0f)
                ? *p->layout
                : *(layoutHolder = GetOrBuildMarkdownLayout(&canvas, ctrlRect.w, GetOrParseMarkdown(p->text), p->opts, th, p->zoom));
        const ParsedMarkdownDoc& parsedDoc = *layout.doc;

        RenderOverlayState overlay{};
        overlay.hasSelection = p->hasSelection;
        overlay.selMin = p->selMin;
        overlay.selMax = p->selMax;
        overlay.showCaret = p->showCaret;
        overlay.caretOffset = p->caretOffset;
        overlay.activeSearchMatch = p->activeSearchMatch;
        overlay.taskOverrides = p->taskOverrides
            ? keel::Optional<const keel::HashMap<keel::i32, bool>&>(*p->taskOverrides)
            : keel::kNullOpt;

        keel::Array<SearchMatchRange> matches;
        if (!p->activeSearchQuery.empty()) {
            matches = FindSearchMatches(layout.textMap.plainText, p->activeSearchQuery);
            overlay.searchMatches = matches;
        }

        RenderMarkdownDocumentLayout(
            canvas,
            parsedDoc,
            layout,
            ctrlRect,
            visibleRect,
            p->opts,
            th,
            {-100000.0f, -100000.0f},
            p->hoveredCopyBlock,
            p->activeCopiedBlock,
            p->hoveredTaskIndex,
            overlay,
            p->strings.copy,
            p->strings.copied
        );
    };

    node->uiSize = activeSize;
    node->disabled = effectiveDisabled;
    node->hovered = baseRes.hovered;
    node->pressed = baseRes.pressed;
    node->focused = isFocused;

    ControlSpec ctrlSpec{};
    ctrlSpec.width = optsCopy.width;
    ctrlSpec.height = optsCopy.height;
    ctrlSpec.defaultWidthMode = SizeMode::Stretch;
    Control::SetupNode(ctx, node, ctrlSpec);
    if ((!node->parent || node->parent->type != NodeType::Element) &&
        optsCopy.height.ResolveMode(SizeMode::Fit) == SizeMode::Fit &&
        node->heightMode == SizeMode::Stretch) {
        node->heightMode = SizeMode::Fit;
    }

    return res;
}

Vec2 detail::Markdown::Measure(
    keel::StringRef markdownText,
    const MarkdownOptions& opts,
    UiSize size,
    ICanvas* canvas,
    const UiTheme& theme,
    keel::f32 availableWidth
) {
    keel::unused(size);
    const auto doc = GetOrParseMarkdown(markdownText);
    const keel::f32 effZoom = (opts.zoom != nullptr) ? keel::clamp(*opts.zoom, 0.5f, 3.0f) : 1.0f;

    keel::f32 ctrlW = (availableWidth > 0.0f) ? availableWidth : 520.0f;
    if (opts.width.IsFixed()) {
        ctrlW = opts.width.Dp();
    } else if (opts.width.ResolveMode(SizeMode::Stretch) == SizeMode::Stretch && availableWidth > 0.0f) {
        ctrlW = availableWidth;
    }

    const auto layout = GetOrBuildMarkdownLayout(canvas, ctrlW, doc, opts, theme, effZoom);

    const keel::f32 finalH = opts.height.IsFixed()
        ? opts.height.Dp()
        : layout->totalHeight;
    return { keel::max(ctrlW, layout->totalWidth), finalH };
}

void detail::Markdown::Render(
    ICanvas& canvas,
    Rect bounds,
    keel::StringRef markdownText,
    const MarkdownOptions& opts,
    UiSize size,
    Vec2 mousePos,
    keel::i32 hoveredCopyBlock,
    keel::i32 activeCopiedBlock,
    bool disabled,
    const UiTheme& theme
) {
    keel::unused(size);
    if (bounds.w <= 0.0f || bounds.h <= 0.0f) return;

    if (opts.background.IsBackgroundEnabled(false) || opts.border.color.HasAny() || opts.border.width > 0.0f) {
        const Color bgCol = opts.background.IsBackgroundEnabled(false)
            ? theme.ResolveColor(opts.background, false, false, disabled, theme.palette.surface)
            : Color::Transparent();
        const Color bCol = theme.ResolveColor(opts.border.color, false, false, disabled, theme.palette.border);
        const keel::f32 bW = (opts.border.width > 0.0f) ? opts.border.width : (opts.border.color.HasAny() ? 1.0f : 0.0f);
        const keel::f32 bR = opts.border.radius.has_value() ? *opts.border.radius : 0.0f;
        const PixelGrid pg = PixelGrid::From(canvas);
        canvas.DrawRoundRect(pg.SnapRect(bounds), bR, bgCol, bCol, pg.StrokeDp(bW));
    }

    const auto doc = GetOrParseMarkdown(markdownText);
    const keel::f32 effZoom = (opts.zoom != nullptr) ? keel::clamp(*opts.zoom, 0.5f, 3.0f) : 1.0f;

    const auto layout = GetOrBuildMarkdownLayout(&canvas, bounds.w, doc, opts, theme, effZoom);
    const MarkdownPassResult hit = HitTestMarkdownLayout(
        *layout,
        bounds,
        mousePos,
        activeCopiedBlock,
        opts.interactiveTasks,
        opts.showCopyButton,
        disabled,
        nullptr
    );

    RenderMarkdownDocumentLayout(
        canvas,
        *doc,
        *layout,
        bounds,
        bounds,
        opts,
        theme,
        mousePos,
        (hoveredCopyBlock >= 0) ? hoveredCopyBlock : hit.hoveredCopyBlock,
        activeCopiedBlock,
        hit.hoveredTaskIndex,
        keel::kNullOpt
    );
}

} // namespace guikit
