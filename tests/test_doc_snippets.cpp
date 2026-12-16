#include "guikit/guikit.hpp"
#include "keel/io.h"
#include "keel/static_array.h"

namespace {

keel::i32 g_failures = 0;

void CheckImpl(bool cond, keel::StringRef expr, keel::u32 line) {
    if (!cond) {
        keel::println("[FAIL] test_doc_snippets:{} -> {}", line, expr);
        ++g_failures;
    }
}

#define CHECK(expr) CheckImpl(static_cast<bool>(expr), #expr, __LINE__)

// 1. Canonical README Hero Card + AGENTS.md Audio Channel / Filter Stage / Zone Snippets
void TestReadmeAndAgentsCanonicalSnippets() {
    guikit::TestDriver drv({960.0f, 720.0f});

    keel::f32 thrustPct = 42.5f;
    bool autopilotEngaged = false;
    bool stageEnabled = true;
    keel::f32 gainDb = -6.0f;
    keel::f32 cutoffHz = 1200.0f;
    guikit::UiTheme previewTheme = guikit::UiTheme::Nord();

    auto EngageAutopilot = [&]() { autopilotEngaged = true; };

    drv.Mount([&](guikit::Context& ui) {
        if (auto root = guikit::Column(ui, {.gap = 12.0f, .padding = guikit::Padding::All(16.0f)})) {
            // --- README.md Hero Snippet ---
            if (auto card = guikit::Card(ui, {
                .gap = 12.0f,
                .padding = guikit::Padding::All(16.0f),
                .border = {.width = 1.0f, .radius = 8.0f}
            })) {
                guikit::Heading(ui, {
                    .label = "Mission Control",
                    .description = "Closed-loop attitude & thruster telemetry",
                    .icon = guikit::Icon::Play(),
                    .separator = guikit::HeadingSeparator::Bottom
                });
                if (auto el = guikit::Element(ui, {.label = "Main Thruster Output"})) {
                    guikit::Slider(ui, thrustPct, 0.0f, 100.0f, {.valueFormat = "{:.1f} %"});
                }
                if (guikit::Button(ui, "Engage Autopilot", {
                    .icon = guikit::Icon::Flash(),
                    .variant = guikit::UiVariant::Primary
                })) {
                    EngageAutopilot();
                }
            }

            // --- AGENTS.md Rule 1 & Rule 2 Snippets ---
            if (auto card = guikit::Card(ui, {.gap = 12.0f, .padding = guikit::Padding::All(16.0f)})) {
                guikit::Heading(ui, {.label = "Audio Channel", .separator = guikit::HeadingSeparator::Bottom});
                if (auto el = guikit::Element(ui, {.label = "Enable Stage"})) {
                    guikit::Switch(ui, stageEnabled);
                }
                if (auto el = guikit::Element(ui, {.label = "Gain", .badge = "dB"})) {
                    guikit::Slider(ui, gainDb, -60.0f, 12.0f, {.valueFormat = "{:.1f} dB"});
                }
                if (auto el = guikit::Element(ui, {
                    .label = "Cutoff Frequency",
                    .description = "Low-pass filter corner (-3 dB)",
                    .icon = guikit::Icon::Flash(),
                    .badge = "Hz",
                    .layout = guikit::ElementLayout::Leading
                })) {
                    guikit::SpinBox(ui, cutoffHz, 20.0f, 20000.0f, 10.0f, {.valueFormat = "{:.0f} Hz"});
                }
            }

            // --- AGENTS.md Rule 3 Zone Snippet ---
            if (auto zone = ui.Zone({
                .theme = previewTheme,
                .scale = ui.ScaleForZoom(1.0f),
                .density = 1.0f
            })) {
                if (auto device = guikit::Box(ui, {
                    .width = 240.0f,
                    .height = 64.0f,
                    .surface = guikit::SurfaceRole::Flat,
                    .clipChildren = true
                })) {
                    keel::discard(guikit::Button(ui, "Preview Action", {.size = guikit::UiSize::Sm}));
                }
            }
        }
    });

    CHECK(drv.Exists("Mission Control"));
    CHECK(drv.Exists("42.5 %"));
    CHECK(drv.Exists("-6.0 dB"));
    CHECK(drv.Exists("1200 Hz"));
    CHECK(drv.Exists("Preview Action"));
    CHECK(!autopilotEngaged);
    CHECK(drv.Click("Engage Autopilot"));
    CHECK(autopilotEngaged);
}

// 2. End-to-End TestDriver Coverage of Phases 1-3:
//    Full Key + KeyUp, KeyChord::Primary, Focus-Isolated Hover vs InputField, Nested PopoverButton, UiStrings
void TestDriverInputFocusOverlaysAndLocalization() {
    guikit::TestDriver drv({900.0f, 640.0f});

    guikit::UiStrings ruStrings{};
    ruStrings.treeFilterPlaceholder = "Поиск по дереву...";
    ruStrings.expandAll = "Развернуть";
    ruStrings.collapseAll = "Свернуть";
    drv.Ui().SetStrings(ruStrings);

    keel::SmallString<64> query{"init"};
    keel::i32 treeSel = 0;
    bool saveShortcutHit = false;
    bool f5ReleasedSeen = false;

    drv.Mount([&](guikit::Context& ui) {
        if (ui.ConsumeShortcut(guikit::KeyChord::Primary(guikit::Key::S))) {
            saveShortcutHit = true;
        }
        if (ui.IsKeyReleased(guikit::Key::F5)) {
            f5ReleasedSeen = true;
        }

        if (auto root = guikit::Column(ui, {.gap = 10.0f, .padding = guikit::Padding::All(16.0f), .height = guikit::SizeMode::Stretch})) {
            guikit::InputField(ui, query, {.placeholder = "Command"});

            // Nested autonomous PopoverButton portals
            if (auto outerPop = guikit::PopoverButton(ui, "Outer Popover")) {
                if (auto card = guikit::Card(ui, {.gap = 8.0f, .padding = guikit::Padding::All(12.0f), .surface = guikit::SurfaceRole::Popup})) {
                    guikit::Text(ui, "Outer Body");
                    if (auto innerPop = guikit::PopoverButton(ui, "Inner Popover")) {
                        if (auto innerCard = guikit::Card(ui, {.padding = guikit::Padding::All(10.0f), .surface = guikit::SurfaceRole::Popup})) {
                            guikit::Text(ui, "Inner Body");
                        }
                    }
                }
            }

            // Localized TreeView toolbar + hover-vs-focus isolation check
            if (auto tv = guikit::TreeView(ui, {
                .searchable = true,
                .showToolbar = true,
                .selectedIndex = treeSel,
                .height = 180.0f
            })) {
                keel::discard(tv.Leaf("Alpha Node"));
                keel::discard(tv.Leaf("Beta Node"));
            }
        }
    });

    // Localized UiStrings rendered automatically!
    CHECK(drv.Exists("Развернуть"));
    CHECK(drv.Exists("Свернуть"));
    CHECK(drv.Exists("Поиск по дереву..."));

    // Focus InputField, then merely HOVER over "Alpha Node" and press Down: TreeView MUST NOT hijack focus!
    CHECK(drv.Click("init"));
    CHECK(drv.MoveTo("Alpha Node"));
    drv.PressKey(guikit::Key::Down);
    CHECK(treeSel == 0);

    // Full Key::F5 KeyUp + KeyChord::Primary(Key::S)
    drv.PressKey(guikit::Key::F5);
    CHECK(f5ReleasedSeen);
    drv.PressChord(guikit::KeyChord::Primary(guikit::Key::S));
    CHECK(saveShortcutHit);

    // Nested Popover stack: Escape closes ONLY Inner Popover first, leaving Outer Popover open!
    CHECK(drv.Click("Outer Popover"));
    CHECK(drv.Exists("Outer Body"));
    CHECK(drv.Click("Inner Popover"));
    CHECK(drv.Exists("Inner Body"));

    drv.PressKey(guikit::Key::Escape);
    drv.Settle();
    CHECK(!drv.Exists("Inner Body"));
    CHECK(drv.Exists("Outer Body"));

    drv.PressKey(guikit::Key::Escape);
    drv.Settle();
    CHECK(!drv.Exists("Outer Body"));
}

// 3. End-to-End TestDriver Coverage of Phases 4-5:
//    TabBar::Tab, ContextMenuOnRightClick, CanvasWidget, Image(PixelRef), Drag&Drop, 50k Virtualized TreeView, Table::TextCell
void TestDriverErgonomicsDragDropAndVirtualization() {
    guikit::TestDriver drv({960.0f, 720.0f});

    keel::i32 activeTab = 0;
    bool contextDuplicateTriggered = false;
    bool customCanvasPainted = false;
    keel::u64 droppedPayload = 0;

    keel::StaticArray<keel::u32, 16> rgbaPixels{};
    rgbaPixels.fill(0xFF33AA55u);
    const guikit::PixelRef pixelImg(rgbaPixels, 4u, 4u);

    keel::usize rendered50kLeaves = 0;
    bool collapsedBranchRan = false;
    keel::i32 treeSortCol = -1;

    static const keel::StaticArray<guikit::TableColumn, 2> kCols = {{
        {.title = "Signal", .flex = 1.0f, .sortable = true},
        {.title = "Value",  .width = 100.0f}
    }};

    drv.Mount([&](guikit::Context& ui) {
        rendered50kLeaves = 0;
        if (auto root = guikit::VBox(ui, {.gap = 10.0f, .padding = guikit::Padding::All(12.0f), .height = guikit::SizeMode::Stretch})) {
            // Declarative TabBar with inline .Tab(...) panes
            if (auto bar = guikit::TabBar(ui, activeTab)) {
                if (auto t0 = bar.Tab("Workspace")) {
                    if (auto row = guikit::HBox(ui, {.gap = 12.0f, .align = guikit::Alignment::Center})) {
                        // Drag Source + Drop Target snippet (AGENTS.md Rule 7)
                        const auto srcBtn = guikit::Button(ui, "Task #77");
                        if (auto src = guikit::BeginDragSource(ui, srcBtn, {.preview = "Task #77"})) {
                            src.SetPayload<keel::u64>(77u);
                        }
                        const auto dstBtn = guikit::Button(ui, "Drop Inbox", {.style = guikit::ButtonStyle::Outline});
                        if (auto dst = guikit::BeginDropTarget(ui, dstBtn)) {
                            if (const auto* id = dst.AcceptPayload<keel::u64>()) {
                                droppedPayload = *id;
                            }
                        }

                        // Right-click ContextMenuOnRightClick
                        const auto ctxTarget = guikit::Button(ui, "Context Target");
                        if (auto menu = guikit::ContextMenuOnRightClick(ui, ctxTarget)) {
                            if (menu.Item("Duplicate Item")) {
                                contextDuplicateTriggered = true;
                            }
                        }

                        // Image(PixelRef) + CanvasWidget
                        keel::discard(guikit::Image(ui, pixelImg, {.contentVersion = 1u, .width = 24.0f, .height = 24.0f}));
                        keel::discard(guikit::CanvasWidget(
                            ui,
                            {.width = 48.0f, .height = 24.0f},
                            [&](guikit::ICanvas& c, guikit::Rect r, const guikit::Response&, const guikit::UiTheme& th) {
                                customCanvasPainted = true;
                                c.DrawRoundRect(r, 4.0f, th.palette.accent);
                            }
                        ));
                    }

                    // 50,000-row virtualized TreeView + O(0) collapsed branch culling
                    if (auto tv = guikit::TreeView(ui, kCols, {.sortColumn = treeSortCol, .height = 180.0f})) {
                        if (auto closed = tv.Item("Collapsed Vault", {.defaultOpen = false})) {
                            collapsedBranchRan = true;
                        } else if (auto cells = closed.RowCells()) {
                            guikit::Text(ui, "Locked");
                        }
                        if (auto live = tv.Item("Telemetry Stream", {.defaultOpen = true})) {
                            for (keel::usize i = 0; i < 50000u; ++i) {
                                if (auto leaf = tv.Leaf(ui.Format("Sample {}", i))) {
                                    ++rendered50kLeaves;
                                    guikit::Text(ui, "OK");
                                }
                            }
                        }
                    }
                }
                if (auto t1 = bar.Tab("Grid View")) {
                    if (auto tbl = guikit::Table(ui, kCols, {.totalRows = 3u, .reorderableColumns = true, .height = 160.0f})) {
                        for (keel::usize r = tbl.FirstVisibleRow(); r < tbl.EndVisibleRow(); ++r) {
                            if (auto row = tbl.Row(r)) {
                                tbl.TextCell(ui.Format("Ch-{}", r));
                                tbl.TextCell("1.00 V");
                            }
                        }
                    }
                }
            }
        }
    });

    CHECK(customCanvasPainted);
    CHECK(!collapsedBranchRan);
    CHECK(drv.Exists("Locked")); // Collapsed branch RowCells() rendered!
    CHECK(rendered50kLeaves > 2u && rendered50kLeaves < 40u); // 50,000 rows virtualized!

    // High-level Drag-and-Drop by visible widget label!
    CHECK(drv.Drag("Task #77", "Drop Inbox"));
    CHECK(droppedPayload == 77u);

    // High-level RightClick -> ContextMenu item click!
    CHECK(drv.RightClick("Context Target"));
    CHECK(drv.Exists("Duplicate Item"));
    CHECK(drv.Click("Duplicate Item"));
    CHECK(contextDuplicateTriggered);

    // Click sortable TreeView column header "Signal"
    CHECK(drv.Click("Signal"));
    CHECK(treeSortCol == 0);

    // Switch TabBar to "Grid View" and verify zero-Node Table::TextCell output!
    CHECK(drv.Click("Grid View"));
    CHECK(activeTab == 1);
    CHECK(drv.Exists("Ch-0"));
    CHECK(drv.Exists("1.00 V"));
}

// 4. Canonical Scene Snippet (AGENTS.md Rule 8)
void TestSceneDocSnippet() {
    guikit::TestDriver drv({640.0f, 360.0f});
    guikit::VectorPath wavePath;
    wavePath.MoveTo({-10.0f, 0.0f});
    wavePath.LineTo({0.0f, 5.0f});
    wavePath.LineTo({10.0f, 0.0f});

    drv.Mount([&](guikit::Context& ui) {
        const auto& pal = ui.GetThemePalette();
        if (auto sc = guikit::Scene(ui, {
            .worldBounds = guikit::Rect(-20.0f, -10.0f, 40.0f, 20.0f),
            .fitPadding = guikit::Padding(32.0f, 24.0f, 32.0f, 24.0f),
            .backgroundStyle = guikit::SceneBackground::Solid,
            .zoomable = false,
            .pannable = false,
            .showControls = false
        })) {
            sc.DrawPath(wavePath, {.strokeColor = pal.accent, .strokeWidthPx = 2.0f, .renderFill = false, .renderStroke = true});
            sc.DrawText("Origin (0, 0)", {0.0f, 0.0f}, 12.0f, pal.textPrimary, {
                .align = {0.5f, 0.0f},
                .offset = {0.0f, 6.0f}
            });
            if (auto it = sc.Item({.id = "marker0", .hitRect = guikit::Rect{-2.0f, -2.0f, 4.0f, 4.0f}, .draggable = true})) {
                sc.DrawCircle({0.0f, 0.0f}, it.IsHovered() ? 5.0f : 3.5f, pal.accent);
            }
        }
    });

    CHECK(drv.Exists("Origin (0, 0)"));
}

// 5. Post-v1.0.0 Polish Verification:
//    `.text` item unification, Switch(ui, label, val), CanvasWidget(ui, Vec2, fn), TableScope::NextRow(), and full UiStrings localization
void TestPolishV2TextSugarAndFullLocalization() {
    guikit::TestDriver drv({1280.0f, 1080.0f});

    guikit::UiStrings ru{};
    ru.pageOfFormat = "Стр. {} из {}";
    ru.fit = "Вписать";
    ru.reset = "Сброс";
    ru.flipHorizontal = "Отраз. Г";
    ru.flipVertical = "Отраз. В";
    ru.today = "Сегодня";
    ru.done = "Готово";
    ru.copy = "Копировать";
    drv.Ui().SetStrings(ru);

    bool telemetryOn = false;
    const bool lockedFlag = true;
    bool vecCanvasDrawn = false;
    keel::i32 page = 1; // 0-based page 1 -> 1-based page 2 of 5
    keel::i32 crumbIdx = -1;
    keel::usize emptyTableRowsVisited = 0;
    guikit::DateTime pickedDate{2026, 5, 14};
    keel::SmallString<128> codeSample{"int main() { return 0; }"};

    keel::StaticArray<keel::f32, 16> imgSamples{};
    for (keel::usize i = 0; i < imgSamples.size(); ++i) {
        imgSamples[i] = keel::as<keel::f32>(i) / 15.0f;
    }
    const auto imgData = guikit::ImageViewData::FromFloat(imgSamples, 4u, 4u, 1u, 1u);

    static const keel::StaticArray<guikit::BreadcrumbItem, 2> kCrumbs = {{
        {.text = "Root"},
        {.text = "Sensors"}
    }};
    static const keel::StaticArray<guikit::TableColumn, 1> kOneCol = {{
        {.title = "Item", .flex = 1.0f}
    }};

    drv.Mount([&](guikit::Context& ui) {
        emptyTableRowsVisited = 0;
        if (auto root = guikit::Column(ui, {.gap = 8.0f, .padding = guikit::Padding::All(10.0f), .height = guikit::SizeMode::Stretch})) {
            if (auto row1 = guikit::Row(ui, {.gap = 12.0f, .align = guikit::Alignment::Center})) {
                keel::discard(guikit::Switch(ui, "Enable Telemetry", telemetryOn));
                keel::discard(guikit::Switch(ui, "Read-Only Lock", lockedFlag));
                keel::discard(guikit::Breadcrumb(ui, crumbIdx, kCrumbs));
                keel::discard(guikit::CanvasWidget(
                    ui,
                    guikit::Vec2{96.0f, 28.0f},
                    [&](guikit::ICanvas& c, guikit::Rect r, const guikit::Response&, const guikit::UiTheme& th) {
                        vecCanvasDrawn = true;
                        c.DrawRect(r, th.palette.accent);
                    }
                ));
            }
            if (auto row2 = guikit::Row(ui, {.gap = 12.0f, .align = guikit::Alignment::Center})) {
                keel::discard(guikit::Pagination(ui, page, 5, {.showPageInfo = true, .width = guikit::SizeMode::Fit}));
                keel::discard(guikit::DatePicker(ui, pickedDate, {.width = 180.0f}));
            }

            if (auto mid = guikit::Row(ui, {.gap = 10.0f, .height = 760.0f})) {
                if (auto leftCol = guikit::Column(ui, {.gap = 8.0f, .width = 240.0f, .height = guikit::SizeMode::Stretch})) {
                    if (auto tbl = guikit::Table(ui, kOneCol, {.totalRows = 3u, .height = 140.0f})) {
                        while (auto r = tbl.NextRow()) {
                            tbl.TextCell(ui.Format("Next-{}", r.Index()));
                        }
                    }
                    if (auto emptyTbl = guikit::Table(ui, kOneCol, {.totalRows = 0u, .height = 80.0f})) {
                        while (auto r = emptyTbl.NextRow()) {
                            keel::unused(r);
                            ++emptyTableRowsVisited;
                        }
                    }
                    if (auto sc = guikit::Scene(ui, {.showControls = true, .height = 180.0f})) {
                        sc.DrawCircle({0.0f, 0.0f}, 4.0f, ui.GetThemePalette().accent);
                    }
                    keel::discard(guikit::TextArea(ui, codeSample, {.showCopyButton = true, .height = 120.0f}));
                }
                keel::discard(guikit::ImageView(ui, imgData, {.showSidebar = true, .showTopToolbar = true, .height = guikit::SizeMode::Stretch}));
            }
        }
    });

    CHECK(vecCanvasDrawn);
    CHECK(emptyTableRowsVisited == 0u);
    CHECK(drv.Exists("Enable Telemetry"));
    CHECK(drv.Exists("Read-Only Lock"));
    CHECK(drv.Exists("Sensors"));
    CHECK(drv.Exists("Next-0"));
    CHECK(drv.Exists("Next-2"));
    CHECK(drv.Exists("Стр. 2 из 5"));
    CHECK(drv.Exists("Вписать"));
    CHECK(drv.Exists("Отраз. Г"));
    CHECK(drv.Exists("Отраз. В"));
    CHECK(drv.Exists("Сброс"));
    CHECK(drv.Exists("Копировать"));

    CHECK(!telemetryOn);
    CHECK(drv.Click("Enable Telemetry"));
    CHECK(telemetryOn);

    // Open DatePicker popup and verify localized Today & Done buttons
    CHECK(drv.Click("2026-05-14"));
    CHECK(drv.Exists("Сегодня"));
}

void TestAgentsI18nDocSnippet() {
    static constexpr guikit::TranslationEntry kAppRu[] = {
        {"audio.save", "Сохранить"},
        {"status.copied", "В папку «{1}» скопирован «{0}»"},
        {"Open", "Открыть файл", "menu"}
    };
    static constexpr guikit::PluralEntry kAppPluralsRu[] = {
        {"files.selected", {
            .one = "Выбран {0} файл",
            .few = "Выбрано {0} файла",
            .many = "Выбрано {0} файлов",
            .other = "Выбрано {0} файла"
        }}
    };
    static const guikit::I18nCatalog kCatalogRu(kAppRu, kAppPluralsRu);

    guikit::TestDriver drv({640.0f, 360.0f});
    drv.Mount([&](guikit::Context& ui) {
        if (auto root = guikit::Column(ui, {.gap = 8.0f, .padding = guikit::Padding::All(12.0f)})) {
            if (auto zone = ui.Zone({.builtinLocale = guikit::BuiltinLocale::Russian, .catalog = &kCatalogRu})) {
                keel::discard(guikit::Button(ui, ui.TrOr("audio.save", "Save")));
                guikit::Text(ui, ui.Tr("status.copied", "telemetry.csv", "Archive"));
                guikit::Text(ui, ui.TrPlural("files.selected", 3));
                guikit::Text(ui, ui.TrCtx("menu", "Open"));
                guikit::Text(ui, ui.FormatNumber(12845.5, 2)); // "12 845,50"
            }
        }
    });

    CHECK(drv.Exists("Сохранить"));
    CHECK(drv.Exists("В папку «Archive» скопирован «telemetry.csv»"));
    CHECK(drv.Exists("Выбрано 3 файла"));
    CHECK(drv.Exists("Открыть файл"));
    CHECK(drv.Exists("12 845,50"));
}

} // namespace

int main() {
    keel::println("[TEST] Running GuiKit Documentation Snippets & TestDriver Suite...");
    TestReadmeAndAgentsCanonicalSnippets();
    TestDriverInputFocusOverlaysAndLocalization();
    TestDriverErgonomicsDragDropAndVirtualization();
    TestSceneDocSnippet();
    TestPolishV2TextSugarAndFullLocalization();
    TestAgentsI18nDocSnippet();

    if (g_failures == 0) {
        keel::println("[PASS] All documentation snippets & TestDriver checks passed!");
        return 0;
    }
    keel::println("[FAIL] {} failure(s) in test_doc_snippets", g_failures);
    return 1;
}
