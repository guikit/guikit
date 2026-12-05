# GuiKit

**GuiKit** (`v1.0.0`) is a modern, autonomous C++20 immediate-mode vector GUI and 2D visualization library for Native Desktop and WebAssembly. It features its own lightweight native platform & GPU rendering backend (**Win32 / X11 / Wayland / Emscripten + OpenGL ES 3.0 / GL 3.3 / WebGL2** via `guikit::native`) and built-in **`keel::font`** C++20 TrueType/OpenType glyph rasterizer (`guikit::text`), with **optional** **SDL3**, **ThorVG**, and **FreeType** backends.

👉 **[Live Interactive Demo (WebAssembly): https://guikit.github.io/demo/](https://guikit.github.io/demo/)**

> Looking for the full interactive showcase (**[`guikit/showroom`](https://github.com/guikit/showroom)** — `guikit_showroom` / `guikit_showroom_sdl`) combining all widgets and domain modules (GIS, Signal/Radar, Cockpit, BPMN)? See **[`guikit/bundle`](https://github.com/guikit/bundle)**.

## SAST Tools

[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

[PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) - static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

## Screenshots

![Workspace & Rich Markdown Engine](docs/screenshots/markdown_workspace.png)

---

## Key Highlights

- **Own Native Backend + Optional Backends**: Ships with GuiKit's own native windowing and hardware-accelerated **OpenGL ES 3.0 / GL 3.3 / WebGL2** 2D vector & GLSL shader backend (`guikit::native`) plus the zero-dependency **`keel::font`** TrueType/OpenType glyph rasterizer (`guikit::text`), while also offering **optional** **SDL3**, **ThorVG** CPU vector rasterizer (`guikit::sdl`), and **FreeType** backends.
- **100% Autonomous C++20 Immediate Mode**: Zero dependency on Dear ImGui and zero STL headers in public headers (built on [`keel`](https://github.com/keelcpp/keel)). Clean, composable free-function widget API (`guikit::Card`, `guikit::Button`, `guikit::Element`) using designated initializers, RAII container scopes, `ui.Zone(...)` ambient scoping, `keel::format` (`{}`) formatting, and reactive dirty-rectangle damage tracking:
  ```cpp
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
  ```
- **Type-Safe Internal Drag-and-Drop & Custom Vector Widgets**: Built-in zero-STL payload Drag-and-Drop (`BeginDragSource` / `BeginDropTarget` with `DropZone::Before`/`Inside`/`After` indicators and Escape cancellation) plus first-class `CanvasWidget`, `CanvasUnderlay`, and `CanvasOverlay` for custom `ICanvas` drawing.
- **Headless UI Testing (`guikit::TestDriver`) & Internationalization (`i18n`)**: Built-in deterministic headless UI automation driver (`Click("Save")`, `TypeText(...)`, `Drag(...)`, `PressChord(...)`) plus dependency-free `i18n` (`Locale`, `QueryOsLocaleTag`, `I18nCatalog` static `constexpr` slices & UTF-8 JSON loader, `{0}`/`{1}` positional arguments, CLDR cardinal plural rules, regional `NumberFormat` & `DateTimeFormat`, and `ui.Zone` subtree locales).
- **Zero-File Embedded Assets (Native + WebAssembly)**: Automatic build-time asset embedding (`guikit::Assets`) compiles fonts and icons directly into the binary so both Native and `.wasm` builds run as self-contained bundles.
- **Reactive Event Loop & Dirty Rect Tracking**: Sleeps at 0% CPU when idle and repaints only damaged screen regions at sub-millisecond frame times.

---

## Component Suite

### 1. Core Elements & Inputs
- **Structure & Display**: `Element` / `FieldLabel` (universal label / description / icon / badge form-field wrapper), `Heading` (`H1`–`H6` titles, subtitles, bottom & trailing separators), `Text` (semantic roles, variants & inline Markdown via `UiText::Rich`), `Image` (PNG/JPG/SVG assets, in-memory ABGR8888 `PixelRef`, and GPU `textureId`), `CanvasWidget` (`CanvasUnderlay` / `CanvasOverlay`), procedural vector `Icon` library
- **Buttons & Selection**: `Button` (with shorthand `Button(ui, "Save", opts)`), `PopoverButton`, `MenuButton`, `SplitButton`, `Switch` (standalone & labeled `Switch(ui, "Enable", flag)`), `Checkbox` (shorthand + indeterminate state), `Radio` (shorthand), `Segmented` (single-select, multi-select `SegmentedMask`, and scoped `Segmented(ui, opts)`)
- **Numeric, Metering & Steppers**: `Slider`, `RangeSlider`, `StepSlider`, `HybridSlider` (horizontal or vertical), `ProgressBar` (`ProgressBar(ui, ratio0to1, opts)`, smooth, discrete LED segments & indeterminate), `LevelMeter` (single/multi-channel dB VU meter with 3-zone coloring, peak-hold & clip LED), `Knob` (rotary dial with bipolar mode, radial ticks & arc), `SpinBox` (integer & float numeric steppers)
- **Text, Tags & Selection**: `InputField` (text, password & filtered numeric input), `Tag`, `TagInput`, `Select`, `ComboBox`, `Autocomplete`, `MultiSelect`
- **Pickers**: `ColorPicker` (2D HSV canvas, hue/alpha sliders, HEX input & swatches), `DatePicker` (`Date`, `DateTime`, and `Time` modes)

### 2. Layouts, Panels, Navigation & Overlays
- **Layout Solver**: `Row`, `Column`, `Wrap`, `Grid` (12-column responsive layout), `Spacer`, `Gap`, `Zone` (ambient theme, scale & density), `IdScope`
- **Surfaces & Containers**: `Box`, `HBox`, `VBox`, `Card`, `SplitView` (order-independent `First()`/`Second()` with `O(0)` collapsed culling), `DockArea` (binary split docking tree, tab groups, floating cards & layout serialization), `Accordion`, `ScrollArea`, `Sidebar`, `ActivityBar`, `BottomPanel`, `StatusBar`, `HeaderBar`, `MenuBar`, `Carousel`
- **Navigation**: `TabBar` (strip + inline `bar.Tab("General")` scoped panes), `Breadcrumb`, `Pagination`, `Toolbar`, `SidebarMenu`
- **Hierarchical & Virtualized Data**: `TreeView` (virtualized **50,000+ rows**, `tree.Item` with strict `O(0)` collapsed culling, `tree.Leaf`, `item.RowCells()`, unlimited columns, sorting & `multiSelect`), `Table` (virtualized **100,000+ rows**, `while (auto row = table.NextRow())`, zero-Node `table.TextCell`, `reorderableColumns`, frozen columns, sorting & `TableViewState`)
- **Overlays & Notifications**: `Modal` (stacked dialog portals with focus trap), `Popover` / `PopoverButton` (nested popover stack), `ContextMenu` / `ContextMenuOnRightClick`, `CommandPalette` (`Ctrl+K` fuzzy launcher), `Toast`, `BeginDragSource` / `BeginDropTarget`
- **Rich Content & 2D Canvas**: `Markdown` viewer (GFM tables, alerts, task lists, code blocks, images), `TextArea` / `CodeEditor` (Piece-Tree `TextDocument`, syntax highlighting, breakpoints, code folding, minimap, find/replace), `Scene` (infinite pan/zoom vector canvas with `DrawPath`, grid, rulers & draggable items), `ImageView` + `Histogram` (16-bit scientific & RGB image viewer)

---

## GuiKit Ecosystem

Platform backends, text rendering, and domain-specific visualization modules live in dedicated companion repositories:

| Repository | CMake Target | Components |
| :--- | :--- | :--- |
| **[`guikit/bundle`](https://github.com/guikit/bundle)** | `guikit::all` | Unified workspace combining all modules + full 40-screen interactive showcase (Desktop & WebAssembly) |
| **[`guikit/native`](https://github.com/guikit/native)** | `guikit::native` | GuiKit's own native platform windowing (Win32 / X11 / Wayland / Emscripten) & OpenGL ES 3.0 / GL 3.3 / WebGL2 2D vector renderer (zero SDL3, zero ThorVG) |
| **[`guikit/text`](https://github.com/guikit/text)** | `guikit::text` | Standalone glyph rasterizer & LRU glyph cache powered by built-in `keel::font` (TrueType/OpenType) with optional **FreeType** backend |
| **[`guikit/sdl`](https://github.com/guikit/sdl)** | `guikit::sdl` | *(Optional)* **SDL3** windowing, GLSL shader underlays & **ThorVG** CPU vector rasterizer backend |
| **[`guikit/geo`](https://github.com/guikit/geo)** | `guikit::geo` | Multi-CRS geodesy, GeoJSON I/O, S-52/ENC marine vector GIS engine, OSM tiles & `MapView` |
| **[`guikit/signal`](https://github.com/guikit/signal)** | `guikit::signal` | DSP Waveform + STFT Spectrogram (`SignalView`), Polar Sonar/Radar (`SonarView`), RTSA Waterfall (`WaterfallView`) |
| **[`guikit/cockpit`](https://github.com/guikit/cockpit)** | `guikit::cockpit` | Avionics Primary Flight Display (`AttitudeView`) & Automotive Instrument Cluster (`CarClusterView`) |
| **[`guikit/diagram`](https://github.com/guikit/diagram)** | `guikit::diagram` | Interactive BPMN 2.0 Modeler & Token Simulator (`BpmnEditor`) |

---

## Directory Structure

```text
guikit/
├── include/guikit/      # Public C++20 headers (zero-STL pure)
│   ├── backend/         # Abstract ICanvas, IPlatformWindow, NullCanvas & SystemDialogs interfaces
│   ├── core/            # Types, Key/Keymap, i18n/Locale, DragDrop, Control, Element, MainWindow, Assets, TextDocument
│   ├── style/           # Orthogonal ThemePalette × ChromeTokens × FillStyle, IStylePainter, FieldFrame
│   ├── graphics/        # Procedural vector Icons, DrawList & Colormaps
│   ├── layout/          # Flexbox & 12-column Grid solver (Row, Column, Wrap, Grid, SplitView, ScrollArea)
│   ├── surfaces/        # Structural containers (Box/HBox/VBox, Card, DockArea, Sidebar, BottomPanel...)
│   ├── overlays/        # Portals & popups (Modal, Popover, ContextMenu, CommandPalette, Toast)
│   ├── actions/         # Button, MenuButton, SplitButton, TabBar, Segmented, Breadcrumb, Pagination, SidebarMenu
│   ├── fields/          # InputField, TextArea, Select, MultiSelect, SpinBox, TagInput, ColorPicker, DatePicker
│   ├── controls/        # Checkbox, Radio, Switch, Slider, RangeSlider, HybridSlider, Knob
│   ├── display/         # Heading, Text, Image, CanvasWidget, ProgressBar, LevelMeter, Histogram, Readout, Tag, Separator
│   ├── views/           # Scene, ImageView, Table, TreeView, Markdown
│   ├── testing/         # Headless UI automation & assertion driver (TestDriver, TestDriverCanvas)
│   ├── context.hpp      # Primary immediate-mode UI Context
│   ├── core.hpp         # Core + all widgets + TestDriver umbrella header
│   └── guikit.hpp       # Master umbrella include & version macros (1.0.0)
├── src/guikit/          # Implementation units (.cpp)
├── examples/
│   └── headless/        # Zero-dependency headless example (guikit_headless)
├── assets/              # Embedded fonts and application icon
├── cmake/               # Asset embedding & guideline enforcement CMake helpers
├── tests/               # Automated unit tests (test_core, test_layout, test_context, test_doc_snippets, purity)
└── third_party/         # keel foundation library (0BSD)
```

---

## Quick Start & Building

### Prerequisites
- C++20 compiler (MSVC 2022+, Clang 15+, GCC 12+, or Emscripten for WebAssembly)
- CMake 3.21+
- Git
- **Linux (Ubuntu / Debian / Fedora / Arch)** — X11, Wayland, and OpenGL development headers required when building desktop windowing backends (`guikit::native` or optional `guikit::sdl`):
  ```bash
  ./scripts/linux/install-deps.sh
  ```

### Clone & Build Standalone Core
```bash
git clone --recursive https://github.com/guikit/guikit.git
cd guikit
cmake -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
./build/guikit_headless
```

For the full 40-screen **GuiKit Showroom** interactive showcase (`guikit_showroom` / `guikit_showroom_sdl`), native & optional SDL3/ThorVG/FreeType backends, and WebAssembly build/publish pipeline, clone [`guikit/bundle`](https://github.com/guikit/bundle).

---

## Integrating GuiKit into Your CMake Project

Add GuiKit via `add_subdirectory` or `FetchContent` and link against `guikit::core` (pure headless C++20 UI core) together with `guikit::native` (GuiKit's own native backend) or the optional `guikit::sdl` backend:

```cmake
include(FetchContent)
FetchContent_Declare(
    guikit
    GIT_REPOSITORY https://github.com/guikit/guikit.git
    GIT_TAG        main
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(guikit)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE guikit::guikit)
```

See [`examples/headless/main.cpp`](examples/headless/main.cpp) for a standalone starter example, and [`AGENTS.md`](AGENTS.md) for the complete architecture, component selection, and best-practices guide for developers and AI coding agents.

---

## License

BSD Zero Clause License (`0BSD`). See [LICENSE](LICENSE) for details.
