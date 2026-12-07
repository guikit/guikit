# GuiKit Agent & Developer Guide (`AGENTS.md`)

This document is the authoritative architectural and API reference for AI coding agents and developers building applications with **GuiKit** (`v1.0.0`) or contributing to the **GuiKit** repository.

Always follow these idioms instead of inventing custom layout math, manual SDL/OpenGL loops, or ad-hoc widget wrappers.

---

## 1. Golden Rules (Do / Don't)

### Rule 1: Use `guikit::MainWindow` — Do NOT Write Manual SDL3 / OpenGL Loops
`MainWindow` encapsulates window creation, window icon loading (`iconAsset` / `SetWindowIcon(PixelRef)`), DPI scaling, reactive idle sleep (0% CPU when idle), dirty-rectangle damage tracking, opt-in developer shortcuts (`debugShortcuts`), and hardware GPU shader underlays. Both `guikit::native` and `guikit::sdl` auto-register symmetrically with `MainWindow`. When background threads produce new data, call `app.WakeUp()` (thread-safe, deduplicated).

```cpp
#include "guikit/guikit.hpp"

int main(int, char*[]) {
    bool enabled = true;
    keel::f32 gainDb = -6.0f;

    guikit::MainWindow app({
        .title = "My Application",
        .width = 1280,
        .height = 800
    });

    return app.Run([&](guikit::Context& ui) {
        if (auto card = guikit::Card(ui, {.gap = 12.0f, .padding = guikit::Padding::All(16.0f)})) {
            guikit::Heading(ui, {.label = "Audio Channel", .separator = guikit::HeadingSeparator::Bottom});
            if (auto el = guikit::Element(ui, {.label = "Enable Stage"})) {
                guikit::Switch(ui, enabled);
            }
            if (auto el = guikit::Element(ui, {.label = "Gain", .badge = "dB"})) {
                guikit::Slider(ui, gainDb, -60.0f, 12.0f, {.valueFormat = "{:.1f} dB"});
            }
        }
    });
}
```

### Rule 2: Unified Free-Function Widget API, `guikit::Element`, & Orthogonal Design System
Never manually nest `Column` + `Row` + `Text` just to attach a label, description, icon, or badge to controls:
- **Free-Function API**: All widgets, panels, and layouts are free functions taking `guikit::Context& ui` as the first argument (`guikit::Button(ui, ...)`, `guikit::Card(ui, ...)`, `guikit::InputField(ui, ...)`, `guikit::Row(ui, ...)`). Never add widget forwarding methods onto `guikit::Context`.
- **Ergonomic Shorthands & Unified `.text` / `.label` / `.title` Naming**:
  - `guikit::Button(ui, "Save", {.variant = UiVariant::Primary})`
  - `guikit::Checkbox(ui, "Enable Auto-Gain", autoGain)`
  - `guikit::Switch(ui, "Enable Telemetry", telemetry)`
  - `guikit::Radio(ui, "Linear", mode, FilterMode::Linear)`
  - `guikit::CanvasWidget(ui, Vec2{160.0f, 48.0f}, drawFn)`
  - `guikit::HBox(ui, opts)` / `guikit::VBox(ui, opts)` (flex-direction conveniences for `Box`)
  - `guikit::PopoverButton(ui, "Settings", opts)` & `guikit::ContextMenuOnRightClick(ui, resp, opts)` (zero external `bool open` state needed!)
  - **Strict 3-Tier Text Field Rule**:
    - `.text`: All interactive items, buttons, tabs, bars, menus, breadcrumbs, command palette items, and tree items (`ButtonOptions`, `TabItem`, `BreadcrumbItem`, `ActivityBarItem`, `ContextMenuItem`, `CommandPaletteItem`, `TreeItemOptions`, `ToolButtonOptions`, `SidebarMenuItemOptions`, `SegmentedOption`).
    - `.label`: External form-field / section / channel wrappers (`ElementOptions`, `HeadingOptions`, `AccordionOptions`, `ReadoutChannel`, `ReadoutUnit`).
    - `.title`: Windows, modals, panels, toasts, and table columns (`MainWindowConfig`, `ModalOptions`, `DockPanelOptions`, `TableColumn`, `ToastOptions`, `TextAreaOptions`).
- **`guikit::Element(ui, ...)` & `guikit::FieldLabel(ui, ...)`**: `Element` is a `[[nodiscard]]` single-slot form-field wrapper (`Label + [Control Slot] + Description`) with 5 `ElementLayout` placements (`Stacked`, `Top`, `Bottom`, `Leading`, `Trailing`) and `.slotHeight` (`SlotHeight::Auto()` / `Fit()` / `Field()` / `Dp(val)`). For standalone control-less labels, call `guikit::FieldLabel(ui, opts)`.
- **`guikit::Heading(ui, ...)`**: Standalone section header leaf widget (`HeadingLevel::H1`–`H6`, default `H3`, `HeadingLayout::Stacked`/`Overline`/`Inline`, `HeadingSeparator::None`/`Bottom`/`Trailing`).
- **Orthogonal Design System (`style/` layer) — Zero Ad-Hoc Styling**:
  - `ThemeSpec = ThemePreset/ThemePalette (Colors only) × ChromeStyle/ChromeTokens (16 structural tokens, 0 colors) × FillStyle (Solid | Soft | Outline | Gradient)`.
  - **Widget API Styling**:
    - `actions/` (`Button`, `ToolButton`, `MenuButton`, `SplitButton`, `PopoverButton`): `.style` (`ButtonStyle`: `Default`, `Solid`, `Soft`, `Outline`, `Ghost`), `.variant` (`UiVariant`), flat `.background` & `.border` overrides.
    - `fields/` (`InputField`, `TextArea`, `Select`, `MultiSelect`, `SpinBox`, `DatePicker`, `TagInput`, `ColorPicker`): `.style` (`FieldStyle`: `Default`, `Filled`, `Borderless`), `.status` (`UiVariant`), flat `.background` & `.border` overrides via shared `FieldFrame`.
    - `controls/` (`Switch`, `Checkbox`, `Radio`, `Slider`, `RangeSlider`, `StepSlider`, `HybridSlider`, `Knob`) & `display/` (`ProgressBar`, `LevelMeter`): `.variant` (`UiVariant`) + `.color` (`StateColor` override).
    - `surfaces/` & `display/Readout`: `.surface` (`SurfaceRole`: `None`, `Flat`, `Sunken`, `Raised`, `Popup`, `DockEdge`), flat `.background` & `.border` overrides (`CardOptions` also supports `.title` & `.active` frame captions via `IStylePainter::DrawSurfaceTitle`).
  - **Custom User-Space Styles (`IStylePainter` / `DefaultStylePainter`)**: Every method on `IStylePainter` accepts structured `*PaintParams` with zero out-reference parameters and exposes `Fingerprint()` for `DamageTracker`. Applications can implement bespoke visual styles purely in user code (zero library changes) by subclassing `DefaultStylePainter` and attaching it globally (`theme.SetStylePainter(&painter)`) or locally (`ui.Zone({.stylePainter = &painter, .typeface = UiTypeface::Monospace})`), optionally pairing with `UiTheme::overlayPalette` for independent dialog/menu palettes.
  - **No Ad-Hoc Chrome Checks in Widgets**: Element and shared frame implementations in `src/guikit/{actions,fields,controls,surfaces,overlays,display,views,layout}/`, `src/guikit/style/field_frame.cpp`, and `src/guikit/engine/scrollbar.cpp` must **never** reference `theme.chrome.*`, `ThemePreset::`, `ChromeStyle::`, `FrameTreatment::*`, `SurfaceDepth::*`, `ControlElevation::*`, `FocusIndicator::*`, or `TabChromeStyle::*`. All visual physics routes through `theme.Painter()` (`IStylePainter`), enforced by CTest `guikit_style_architecture_guard`.

```cpp
// GOOD: Section Heading + declarative Element form-field wrapper + keel::format syntax
guikit::Heading(ui, {.label = "Filter Stage", .level = guikit::HeadingLevel::H3, .separator = guikit::HeadingSeparator::Bottom});
if (auto el = guikit::Element(ui, {
    .label = "Cutoff Frequency",
    .description = "Low-pass filter corner (-3 dB)",
    .icon = guikit::Icon::Flash(),
    .badge = "Hz",
    .layout = guikit::ElementLayout::Leading
})) {
    guikit::SpinBox(ui, cutoffHz, 20.0f, 20000.0f, 10.0f, {.valueFormat = "{:.0f} Hz"});
}
```

### Rule 3: Flat Top-Level `.size` (`UiSize`), `.width`/`.height` (`AxisSize`), & `ui.Zone(...)`
- `UiSize` (`Xs`, `Sm`, `Md`, `Lg`, `Xl`, `UiSize::Dp(dp)`, `UiSize::Factor(f)`) is a direct property on controls (`Md` by default), NOT an ambient zone property.
- Ambient environment (`theme`, `locale`, `scale`, `density`, `slotHeight`, `typeface`, `stylePainter`, `debugBounds`, `inspectMode`) flows through `ui.Zone(ZoneOptions)` (e.g. `ui.Zone({.slotHeight = SlotHeight::Field()})` aligns compact `Switch`/`Checkbox` form rows to `InputField` height). `DamageTracker` automatically fingerprints active `Zone` themes, custom `IStylePainter::Fingerprint()`, typefaces, overlay palettes, scales, densities, radii, and borders — do NOT sprinkle defensive `ui.InvalidateAll()` calls after form controls!

```cpp
if (auto zone = ui.Zone({
    .theme = previewTheme,
    .scale = ui.ScaleForZoom(1.25f),
    .density = previewDensity,
    .debugBounds = showBounds
})) {
    if (auto device = guikit::Box(ui, {
        .width = 375.0f,
        .height = 784.0f,
        .surface = guikit::SurfaceRole::Flat,
        .clipChildren = true
    })) {
        (void)guikit::Button(ui, "Preview Action", {.size = guikit::UiSize::Sm});
    }
}
```

### Rule 4: `keel::format` (`{}`), `ui.Format(...)`, & Full Internationalization (`i18n`)
- **All `.valueFormat` options across `Slider`, `RangeSlider`, `HybridSlider`, `Knob`, `SpinBox`, `ProgressBar`, and `Pagination` use `keel::format` (`"{:.1f} dB"`, `"{:.0f}%"`)** — never C `printf` (`%.1f`).
- Use `ui.Format(fmt, args...)` and `ui.String(text)` for zero-heap per-frame strings allocated in the frame `keel::Arena`.
- **Internationalization (`guikit/core/i18n.hpp`)**:
  - Set application-wide locale & catalog on `MainWindowConfig` (`.locale = Locale::FromOs()`, `.catalog = &appCatalog`) or `ui.SetLocale(...)` / `ui.SetCatalog(...)`, and scope regional/language subtrees locally via `ui.Zone({.builtinLocale = ..., .numberFormat = ..., .dateTimeFormat = ..., .catalog = ...})` or `ui.Zone(localeObj)` / `ui.Zone({.locale = lvalueLocale})` (note: like `.theme`, `ZoneOptions::locale` is `Optional<const Locale&>` and binds to lvalues; use `.builtinLocale` or `ui.Zone(Locale::Russian(&cat))` for temporaries).
  - Translate application UI strings via `ui.Tr(key, args...)`, `ui.TrOr(key, fallback, args...)` (supports `{0}`, `{1}` positional reordering), `ui.TrPlural(key, count, args...)` (CLDR cardinal rules), and `ui.TrCtx(context, key, args...)` (homonym disambiguation) backed by zero-heap `constexpr` `TranslationEntry` / `PluralEntry` tables (isolated in dedicated locale modules like `src/guikit/core/locales/` and checked at compile time via `static_assert` with `ValidateCatalogSchema` / `ValidateCatalogParity` / `ValidatePluralCatalogSchema` / `ValidatePluralCatalogParity`) or runtime UTF-8 JSON (`I18nCatalog::LoadJson`).
  - Format numbers and dates regionally via `ui.FormatNumber(val, decimals)` (`NumberFormat`: `decimalSeparator`, `groupSeparator`) and `ui.FormatDate(y, m, d)` / `ui.FormatDateTime(...)` / `ui.FormatTime(...)` (`DateTimeFormat`: `DateOrder`, `dateSeparator`, `use24Hour`, `firstDayMonday`). `SpinBox`, `Readout`, `DatePicker`, `Slider`, `Knob`, `Pagination`, `Select`, and `TagInput` inherit active `Locale` formats & `UiStrings` automatically (with optional per-widget `.numberFormat` / `.dateTimeFormat` overrides).

```cpp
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
static_assert(guikit::ValidateCatalogSchema(kAppRu));
static_assert(guikit::ValidatePluralCatalogSchema(kAppPluralsRu));
static const guikit::I18nCatalog kCatalogRu(kAppRu, kAppPluralsRu);

if (auto zone = ui.Zone({.builtinLocale = guikit::BuiltinLocale::Russian, .catalog = &kCatalogRu})) {
    (void)guikit::Button(ui, ui.TrOr("audio.save", "Save"));
    guikit::Text(ui, ui.Tr("status.copied", "telemetry.csv", "Archive"));
    guikit::Text(ui, ui.TrPlural("files.selected", 3));
    guikit::Text(ui, ui.TrCtx("menu", "Open"));
    guikit::Text(ui, ui.FormatNumber(12845.5, 2)); // "12 845,50"
}
```

### Rule 5: `UiText::Rich(...)`, `guikit::Markdown(...)`, Custom `CanvasWidget`, & `Image(PixelRef)`
- All `UiText` parameters natively support cached inline Markdown (`**bold**`, `*italic*`, `` `code` ``, `~~strike~~`, `[link](url)`) via `UiText::Rich(...)`. For full GFM documents, call `guikit::Markdown(ui, source, opts)`.
- For custom 2D vector drawing inside layouts without touching `detail::Node` internals, use `guikit::CanvasWidget(ui, Vec2{w, h}, drawFn)` or `guikit::CanvasWidget(ui, opts, drawFn)` (callback `(ICanvas&, Rect, const Response&, const UiTheme&)`) or `guikit::CanvasUnderlay` / `guikit::CanvasOverlay` inside any open container.
- For dynamic CPU pixel buffers or external GPU textures, call `guikit::Image(ui, pixelRef, {.contentVersion = rev})` or `guikit::Image(ui, textureId, naturalSize, opts)`.

### Rule 6: Semantic `UiVariant`, `StateColor`, & Automatic Loop / Dynamic List IDs (`IdScope`)
- Use `.variant = UiVariant::Primary` (`Success`, `Warning`, `Danger`, `Info`, `Secondary`) and `ui.GetThemePalette()` instead of hardcoded RGB colors.
- Loop items are automatically disambiguated by child index (`MakeChildId`); when items can be inserted, deleted, or reordered dynamically, wrap each item in `if (auto id = ui.IdScope(item.stableKey)) { ... }`.

### Rule 7: Virtualized `TreeView`, `Table::TextCell`, & Type-Safe Internal Drag-and-Drop
- **`TreeView`**:
  - Use `tree.Item(label, opts)` for collapsible branches (`operator bool()` is `true` **strictly when expanded** — true `O(0)` subtree culling; emit branch row cells via `if (auto cells = item.RowCells()) { ... }`).
  - Use `tree.Leaf(label, opts)` for leaves (`operator bool()` is `true` only for the ~30 rows inside the virtualized viewport, scaling to **50,000+ rows**).
- **`Table`**:
  - Iterate visible rows concisely via `while (auto row = table.NextRow()) { table.TextCell(items[row.Index()].name); }` (or random-access `table.Row(r)`), use `.reorderableColumns = true` for interactive header drag reordering, and optional `TableViewState` for explicit state ownership.
- **Internal Drag-and-Drop (`guikit/input/drag_drop.hpp`)**:
  ```cpp
  const auto resp = guikit::Button(ui, item.name);
  if (auto src = guikit::BeginDragSource(ui, resp, {.preview = item.name})) {
      src.SetPayload<keel::u64>(item.id);
  }
  if (auto dst = guikit::BeginDropTarget(ui, resp, {.zones = guikit::DropZones::ReorderAndInside})) {
      if (const auto* droppedId = dst.AcceptPayload<keel::u64>()) {
          MoveItem(*droppedId, item.id, dst.Zone());
      }
  }
  ```

### Rule 8: `Scene` World Framing, `DrawPath`, & Draggable `SceneItem`s
- Pass `.worldBounds = Rect(minX, minY, spanX, spanY)` and `.fitPadding` on `guikit::Scene(ui, opts)` instead of manual viewport math; use `sc.DrawText(..., SceneTextOptions{.align = ..., .offset = ...})` and `sc.DrawPath(path, paint)`.
- Use `sc.Item({.id = ui.Format("pt{}", row), .hitRect = ..., .draggable = true})` for interactive handles.

### Rule 9: Headless UI Testing with `guikit::TestDriver` (`guikit/testing/test_driver.hpp`)
Write deterministic, backend-free UI unit and integration tests using `guikit::TestDriver`:
```cpp
guikit::TestDriver drv({800.0f, 600.0f});
bool saved = false;
drv.Mount([&](guikit::Context& ui) {
    if (guikit::Button(ui, "Save", {.variant = guikit::UiVariant::Primary})) {
        saved = true;
    }
});
CHECK(drv.Exists("Save"));
drv.Click("Save");
CHECK(saved);
```

### Rule 10: Semantic `KeyAction`, `Keymap` JSONC, & Closed-Menu Accelerators
- **Never hardcode shortcut strings or raw physical key checks** in widgets, menus, or application screens (`.shortcut = "..."` literals and direct `ConsumeShortcut(...)` calls are forbidden across the ecosystem by `guikit_style_architecture_guard` and `guikit_ecosystem_encapsulation_guard`).
- Attach `.action = KeyAction::Save` (or `.chord = KeyChord::Primary(Key::R)` for custom one-off chords) on `MenuItemOptions`, `ContextMenuItem`, and `CommandPaletteItem` — shortcut badges update automatically from `ui.GetKeymap()`, and closed `MenuBar` / `CommandPalette` items dispatch deferred accelerators without stealing keys from focused editors (`InputField`, `TextArea`, `CodeEditor`, `Console`).
- Inside custom widgets, resolve keys against a scoped candidate set via `ui.ResolveActionIn(key, mods, kAllowedActions)` (or `ui.ConsumeAction(...)`), check platform primary modifiers via `mods.IsPrimary()`, format dynamic tooltips via `ui.FormatTooltip(label, KeyAction::...)`, use `ui.RequestKeyCapture()` for interactive shortcut recorders, and persist user keymaps via `Keymap::ToJsonDiff()` / `Keymap::FromJsonWithError()` (JSON/JSONC).

---

## 2. Layout & Bar Scope Quick Reference

| Component | Usage | Key Methods / Options |
| :--- | :--- | :--- |
| `guikit::Row(ui, opts)` / `Column` / `Wrap` | Flex layout containers | `.gap`, `.runGap`, `.padding`, `.align`, `.justify`, `.width`, `.height`, `.flexGrow` |
| `guikit::Grid(ui, opts)` | 12-column responsive grid | `.columns = 12`, `.gap`, `.runGap`; children use `grid.Cell(span)` |
| `guikit::Box(ui, opts)` / `HBox` / `VBox` / `Card` | Styled surface containers | `.direction`, `.align`, `.justify`, `.surface`, `.background`, `.border`, `.padding`, `.gap` |
| `guikit::SplitView(ui, ratio, opts)` | Resizable 2-pane splitter | Order-independent `split.First()`, `split.Second()` (`O(0)` culling when collapsed) |
| `guikit::TabBar(ui, activeIdx, opts)` | Tab header + inline scoped panes | `if (auto tab = bar.Tab("General")) { ... }`, `bar.Action(...)`, `bar.Spacer()` |
| `Toolbar` / `SidebarMenu` / `ActivityBar` / `StatusBar` / `HeaderBar` | Unified bar scopes | `.Action(...)`, `.Toggle(...)`, `.Option(...)`, `.Spacer()`, `.Gap(dp)`, `.Separator()`, `scope->rect` |
| `MenuBar` / `ContextMenu` / `ContextMenuOnRightClick` | Cascading menus | `.Item(...)`, `.Checkbox(...)`, `.Radio(...)`, `.SubMenu(...)`, `.Section(...)`, `.Separator()` |

---

## 3. Repository Code Style & Conventions

1. **Zero-STL Public Headers (`keel` only) & Encapsulation**:
   - Public headers in `include/guikit/` must **never** include `<cstdint>`, `<cstddef>`, `<cmath>`, or STL headers (`<string>`, `<vector>`, `<span>`, `<optional>`, `<functional>`, etc.) and must never use raw C integers (`int`, `unsigned`, `size_t`) — use `keel::i32`, `keel::u32`, `keel::usize`, `keel::f32`, `keel::f64`, `keel::StringRef`, `keel::ArrayRef<T>`, `keel::Optional<T>`, and `"keel/math.h"`.
   - Headers and sources are layered into cohesive single-responsibility domains (`core/` for leaf UI primitives, `input/` for `input_types.hpp`, `keymap.hpp`, `drag_drop.hpp`, `text/` for `text_document.hpp`, `text_buffer.hpp`, `rich_text.hpp`, `text_util.hpp`, `graphics/`, `style/`, `backend/`, `engine/` for internal frame-graph subsystems, `layout/`..`views/` for the 8 widget classes including `layout/element.hpp`, `app/` for `main_window.hpp` & `shell_controls.hpp`, and `testing/`, plus `keel/sink.h` for `ValueSink`, `StringSink`, `ListSink`, `StringListSink`) with `"guikit/core.hpp"` and `"guikit/guikit.hpp"` as the official umbrellas — never reintroduce catch-all `types.hpp` / `sinks.hpp` / `tokens.hpp` headers or duplicate type aliases (`Align`, `Action`, `WidgetResponse`, `UiStyle`, `TextLines`).
   - Internal widget payloads, persistent states, and low-level layout/engine subsystems (`Node`, `Solver`, `DamageTracker`, `HitTestTree`, `OverlayManager`, `FocusManager`, `StateStore`, `TextBuffer`, `DebugInspector`) live inside `.cpp` files or `namespace guikit::detail` — never leak internal `*Data` / `*Payload` / `*PersistState` or engine subsystem types into public `namespace guikit`.
   - **Value Hashing & Cache Keys (`keel_hash`)**: Never write raw FNV-1a/Murmur magic-constant loops, manual `*KeyHash` boilerplate, or `sizeof(T)` byte-hashing on structs (which risks hashing padding bytes). Instead, define `template <typename H> friend constexpr void keel_hash(H& h, const MyType& v) noexcept { h.add(...); }` inside composite structs (automatically enabling `keel::Hash<MyType>` for `HashMap`/`HashSet`/`LruCache`) and compute fingerprints via `keel::hash_args(...)` and `keel::hash_append(state, ...)`.
   - Enforced automatically by CTest `guikit_header_purity_scan`, `guikit_style_architecture_guard`, `guikit_ecosystem_encapsulation_guard`, and `doc_snippets`.
2. **Symbol Naming**:
   - **Namespaces**: `snake_case` (`guikit`, `guikit::detail`).
   - **Classes, Structs, `enum class`, Enumerators, Free Widget Functions, Methods**: `PascalCase` (`Context`, `ButtonOptions`, `UiSize::Md`, `BeginDragSource`).
   - **Struct Fields, Parameters, Local Variables**: `camelCase`; **Private Members**: `m_camelCase`; **Constants**: `kPascalCase`.
3. **Building & Running All Core CTest Suites**:
   ```bash
   cmake -S . -B build
   cmake --build build --parallel
   ctest --test-dir build --output-on-failure --parallel
   ```
   Every new feature or API change must pass `test_core`, `test_layout`, `test_text_document`, `test_context`, `test_doc_snippets`, `guikit_header_purity_scan`, and `guikit_style_architecture_guard` with **0 warnings, 0 errors**.
