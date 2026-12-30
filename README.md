<p align="center">
  <img src="docs/screenshots/guikit_logo.png" alt="guikit logo" width="88" height="88">
</p>

<h1 align="center">guikit</h1>

<p align="center">
  <strong>Zero-dependency, zero-STL C++20 UI &amp; 2D visualization engine</strong><br>
  Own native windowing (Win32 · X11 · Wayland · WebAssembly · Android), GPU &amp; SIMD CPU vector renderers, and built-in TrueType LCD font rasterizer.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-0BSD-2ea44f.svg" alt="License: 0BSD"></a>
  <a href="https://en.cppreference.com/w/cpp/20"><img src="https://img.shields.io/badge/C%2B%2B-20-00599C.svg" alt="C++20"></a>
  <a href="AGENTS.md"><img src="https://img.shields.io/badge/dependencies-zero-0e7490.svg" alt="Zero Dependencies"></a>
  <a href="https://guikit.github.io/demo/"><img src="https://img.shields.io/badge/live_demo-WebAssembly-3b82f6.svg" alt="Live WebAssembly Demo"></a>
  <a href="https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source"><img src="https://img.shields.io/badge/PVS--Studio-SAST_Verified-01a8e5.svg" alt="PVS-Studio SAST Verified"></a>
</p>

<p align="center">
  <a href="https://guikit.github.io/demo/"><strong>▶ Launch Live 42-Screen Demo in Browser (WebAssembly)</strong></a>
  &nbsp;·&nbsp;
  <a href="https://github.com/guikit/bundle">Ecosystem Bundle</a>
  &nbsp;·&nbsp;
  <a href="https://github.com/guikit/mobile">Mobile (Android / iOS)</a>
  &nbsp;·&nbsp;
  <a href="AGENTS.md">Architecture &amp; API Guide</a>
</p>

---

<p align="center">
  <a href="https://guikit.github.io/demo/">
    <img src="docs/screenshots/markdown_workspace.png" alt="GuiKit Rich Markdown Studio & Live Inspector" width="100%">
  </a>
</p>

<table>
  <tr>
    <td align="center" width="50%">
      <strong>S-52 / ENC Marine Vector GIS (<code>guikit::geo</code>)</strong><br>
      <a href="https://guikit.github.io/demo/"><img src="https://raw.githubusercontent.com/guikit/geo/main/docs/screenshots/gis_chart.png" alt="Marine GIS Chart" width="100%"></a>
    </td>
    <td align="center" width="50%">
      <strong>360° PPI Sonar &amp; Target Tracking (<code>guikit::signal</code>)</strong><br>
      <a href="https://guikit.github.io/demo/"><img src="https://raw.githubusercontent.com/guikit/signal/main/docs/screenshots/sonar_radar.png" alt="PPI 360 Sonar Radar" width="100%"></a>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>Avionics Primary Flight Display (<code>guikit::cockpit</code>)</strong><br>
      <a href="https://guikit.github.io/demo/"><img src="https://raw.githubusercontent.com/guikit/cockpit/main/docs/screenshots/attitude_pfd.png" alt="Avionics Attitude PFD" width="100%"></a>
    </td>
    <td align="center" width="50%">
      <strong>Automotive Instrument Cluster &amp; ADAS (<code>guikit::cockpit</code>)</strong><br>
      <a href="https://guikit.github.io/demo/"><img src="https://raw.githubusercontent.com/guikit/cockpit/main/docs/screenshots/car_cluster.png" alt="Automotive Instrument Cluster" width="100%"></a>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>RTSA Spectral Waterfall (<code>guikit::signal</code>)</strong><br>
      <a href="https://guikit.github.io/demo/"><img src="https://raw.githubusercontent.com/guikit/signal/main/docs/screenshots/waterfall_view.png" alt="RTSA Spectral Waterfall" width="100%"></a>
    </td>
    <td align="center" width="50%">
      <strong>BPMN 2.0 Modeler &amp; Token Sim (<code>guikit::diagram</code>)</strong><br>
      <a href="https://guikit.github.io/demo/"><img src="https://raw.githubusercontent.com/guikit/diagram/main/docs/screenshots/bpmn_modeler.png" alt="BPMN 2.0 Modeler" width="100%"></a>
    </td>
  </tr>
</table>

<p align="center">
  <sub>Every screen above runs natively on Desktop &amp; Mobile and live in your browser at <a href="https://guikit.github.io/demo/"><strong>guikit.github.io/demo</strong></a> — compiled with zero SDL, zero FreeType, and zero ThorVG.</sub>
</p>

---

## Why GuiKit?

**GuiKit** (`v1.0.0`) is an autonomous C++20 immediate-mode vector GUI and domain visualization framework built from scratch without Dear ImGui, Qt, Electron, or heavy third-party graphics/font stacks.

| Dimension | What Ships in GuiKit |
| :--- | :--- |
| **Dependencies & Header Purity** | **Zero** external C/C++ dependencies in the native stack. **Zero STL headers** (`<vector>`, `<string>`, `<functional>`, etc.) in public headers — built on [`keel`](https://github.com/keelcpp/keel) and enforced in CI (`guikit_header_purity_scan`). |
| **GPU & CPU Rendering** | Instanced SDF & 2D vector GPU renderer (**OpenGL 3.3 Core / OpenGL ES 3.0 / WebGL 2.0** via `guikit::gl`, Dual-Kawase backdrop glass blur, dual-source LCD blending) + pure **SIMD CPU software rasterizer** (`guikit::sw` for GPU-less embedded/headless targets) + optional **SDL3 / ThorVG**. |
| **Built-In Font Engine** | Dependency-free **`keel::font`** C++20 TrueType/OpenType/Variable-Font rasterizer (`guikit::text`) with blue-zone autohinting, stem snapping, 4 subpixel phases, and **3× LCD subpixel AA** (optional FreeType backend). |
| **Idle & Frame Performance** | Event-driven reactive loop (**0% CPU when idle**), arena-allocated per-frame layout (zero heap churn in hot paths), dirty-rectangle & retained-layer damage tracking (`< 1.5 ms` at 1440p HiDPI on integrated GPUs). |
| **Large-Scale Data & Docking** | Virtualized **`Table` (100,000+ rows)** and **`TreeView` (50,000+ nodes** with `O(0)` collapsed culling), binary-split **`DockArea`** with layout serialization, `CommandPalette`, and infinite pan/zoom **`Scene`**. |
| **Testing, i18n & License** | Deterministic headless **`guikit::TestDriver`** (`Click`, `TypeText`, `Drag` without a GPU), zero-heap **`i18n`** (`constexpr` catalogs + CLDR plural rules), JSONC **`Keymap`**, and **`0BSD`** license (zero attribution friction for commercial & embedded firmware). |

---

## Clean, Type-Safe C++20 API

No markup macros, no codegen step, and no stringly-typed property bags — just C++20 designated initializers, RAII container scopes, and an orthogonal `ThemePalette × ChromeTokens × FillStyle` design system:

```cpp
#include "guikit/guikit.hpp"

int main(int, char*[]) {
    bool autopilot = false;
    keel::f32 thrustPct = 72.5f;

    guikit::MainWindow app({
        .title = "Mission Control",
        .width = 1280,
        .height = 800
    });

    return app.Run([&](guikit::Context& ui) {
        if (auto card = guikit::Card(ui, {
            .gap = 12.0f,
            .padding = guikit::Padding::All(16.0f),
            .border = {.width = 1.0f, .radius = 8.0f}
        })) {
            guikit::Heading(ui, {
                .label = "Propulsion Telemetry",
                .description = "Closed-loop attitude & thruster control",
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
                autopilot = !autopilot;
            }
        }
    });
}
```

### Key Architectural Highlights

- **Orthogonal 3-Axis Design System & Custom `IStylePainter`**: Compose `ThemePalette` (colors) × `ChromeTokens` (structural tokens, 0 colors, including `Glass` Dual-Kawase backdrop blur & `Terminal`) × `FillStyle` (`Solid | Soft | Outline | Gradient`), or subclass `DefaultStylePainter` locally via `ui.Zone({.stylePainter = &painter, .scale = ..., .density = ...})`.
- **Type-Safe Drag-and-Drop & Custom Vector Drawing**: Built-in zero-STL payload Drag-and-Drop (`BeginDragSource` / `BeginDropTarget` with `DropZone::Before`/`Inside`/`After` indicators) plus `CanvasWidget`, `CanvasUnderlay`, and `CanvasOverlay` for custom `ICanvas` rendering.
- **Headless UI Automation (`guikit::TestDriver`) & `i18n`**: Write deterministic unit tests (`drv.Click("Save")`, `drv.TypeText(...)`) with zero window/GPU setup, and localize subtrees via `ui.Tr`, `ui.TrPlural` (CLDR cardinal rules), regional `NumberFormat`, and `DateTimeFormat`.
- **Self-Contained Native & WebAssembly Bundles**: Build-time asset embedding (`guikit::Assets`) compiles fonts, icons, and data directly into the binary — producing a single portable `.exe` or `.wasm` with zero loose runtime files.

---

## Component Suite

### 1. Core Elements & Inputs
- **Structure & Display**: `Element` / `FieldLabel` (universal label / description / icon / badge form-field wrapper), `Heading` (`H1`–`H6` titles, subtitles, bottom & trailing separators), `Text` (semantic roles, variants & inline Markdown via `UiText::Rich`), `Image` (PNG/JPG/SVG assets, in-memory ABGR8888 `PixelRef`, and GPU `textureId`), `CanvasWidget` (`CanvasUnderlay` / `CanvasOverlay`), procedural vector `Icon` library
- **Buttons & Selection**: `Button` (shorthand `Button(ui, "Save", opts)`), `PopoverButton`, `MenuButton`, `SplitButton`, `Switch`, `Checkbox` (with indeterminate state), `Radio`, `Segmented` (single-select, multi-select `SegmentedMask`, and scoped `Segmented(ui, opts)`)
- **Numeric, Metering & Steppers**: `Slider`, `RangeSlider`, `StepSlider`, `HybridSlider`, `ProgressBar` (smooth, discrete LED segments & indeterminate), `LevelMeter` (multi-channel dB VU meter with 3-zone coloring, peak-hold & clip LED), `Knob` (rotary dial with bipolar mode & radial ticks), `SpinBox`
- **Text, Tags & Pickers**: `InputField` (text, password & numeric), `AddressBar` / `PathAddressBar`, `Tag`, `TagInput`, `Select`, `ComboBox`, `Autocomplete`, `MultiSelect`, `ColorPicker` (2D HSV, HEX & swatches), `DatePicker` (`Date`, `DateTime`, `Time`)

### 2. Layouts, Panels, Virtualized Views & Overlays
- **Layout Solver**: `Row`, `Column`, `Wrap`, `Grid` (12-column responsive layout), `Spacer`, `Gap`, `Zone` (ambient theme, locale, scale & density), `IdScope`
- **Surfaces & Docking**: `Box`, `HBox`, `VBox`, `Card`, `SplitView` (order-independent `First()`/`Second()` with `O(0)` collapsed culling), `DockArea` (binary split docking tree, tab groups, floating cards & layout serialization), `Accordion`, `ScrollArea`, `Sidebar`, `ActivityBar`, `BottomPanel`, `StatusBar`, `HeaderBar`, `MenuBar`, `Toolbar`, `Carousel`
- **Navigation**: `TabBar` (strip + inline `bar.Tab("General")` scoped panes), `Breadcrumb`, `Pagination`, `SidebarMenu`
- **Hierarchical & Virtualized Data**: `TreeView` (virtualized **50,000+ rows**, `O(0)` collapsed culling, multi-column & sorting), `Table` & `DataGrid` (virtualized **100,000+ rows**, zero-Node `table.TextCell`, reorderable & frozen columns, sorting), `FileExplorer`
- **Overlays & System Integration**: `Modal` (stacked dialog portals with focus trap), `Popover`, `ContextMenu` / `ContextMenuOnRightClick`, `CommandPalette` (`Ctrl+K` fuzzy launcher), `Toast`, native OS `ShowFileDialog` / `ShowMessageBox` + virtual VFS file/folder picker modals
- **Rich Content & 2D Canvas**: `Markdown` viewer (GFM tables, alerts, task lists, code blocks, images), `TextArea` / `CodeEditor` (Piece-Tree `TextDocument`, syntax highlighting, breakpoints, code folding, minimap, find/replace), `Console`, `Scene` (infinite pan/zoom vector canvas), `ImageView` + `Histogram` (16-bit scientific & RGB image viewer)

---

## GuiKit Ecosystem

Platform backends, renderers, typography, mobile hardware bridges, and domain visualization engines live in modular companion repositories (all unified in **[`guikit/bundle`](https://github.com/guikit/bundle)**):

| Repository | CMake Target | Scope |
| :--- | :--- | :--- |
| **[`guikit/bundle`](https://github.com/guikit/bundle)** | `guikit::all` | Unified workspace combining all modules + full **GuiKit Showroom** interactive studio (Desktop & WebAssembly) |
| **[`guikit/native`](https://github.com/guikit/native)** | `guikit::native` | Zero-dependency native windowing (**Win32 / X11 / Wayland / Emscripten / Android NDK**) with CSD, IME & clipboard |
| **[`guikit/gl`](https://github.com/guikit/gl)** | `guikit::gl` | Hardware-accelerated **OpenGL ES 3.0 / GL 3.3 Core / WebGL 2.0** instanced SDF & vector `ICanvas` (zero `glad`/`glew`) |
| **[`guikit/sw`](https://github.com/guikit/sw)** | `guikit::sw` | Pure **SIMD CPU software rasterizer** (`SwCanvas`) for GPU-less embedded Linux, VMs & deterministic rendering |
| **[`guikit/text`](https://github.com/guikit/text)** | `guikit::text` | Standalone glyph rasterizer & LRU atlas powered by built-in **`keel::font`** (TrueType/OpenType/LCD) or optional **FreeType** |
| **[`guikit/sdl`](https://github.com/guikit/sdl)** | `guikit::sdl` | *(Optional)* **SDL3** windowing, GLSL shader underlays & **ThorVG** CPU vector rasterizer backend |
| **[`guikit/plot`](https://github.com/guikit/plot)** | `guikit::plot` | Scientific 2D/3D plotting workbench (Cartesian, Statistical, Heatmap/Contour, Polar, 3D Surface/Mesh + SVG/PNG export) |
| **[`guikit/geo`](https://github.com/guikit/geo)** | `guikit::geo` | Multi-CRS geodesy, GeoJSON I/O, **S-52/ENC marine vector GIS engine**, OSM tiles & `MapView` |
| **[`guikit/signal`](https://github.com/guikit/signal)** | `guikit::signal` | DSP Waveform + STFT Spectrogram (`SignalView`), Polar Sonar/Radar (`SonarView`), RTSA Waterfall (`WaterfallView`) |
| **[`guikit/cockpit`](https://github.com/guikit/cockpit)** | `guikit::cockpit` | Avionics Primary Flight Display (`AttitudeView`) & Automotive Instrument Cluster (`CarClusterView`) |
| **[`guikit/diagram`](https://github.com/guikit/diagram)** | `guikit::diagram` | Interactive **BPMN 2.0 Modeler** & Token Simulator (`BpmnEditor`) |
| **[`guikit/mobile`](https://github.com/guikit/mobile)** | `guikit::mobile` | **Android NDK & iOS** framework (9-DOF IMU, Camera2, AAudio FFT, GNSS, Haptics) + Desktop Mobile Workstation Simulator |

---

## Directory Structure

```text
guikit/
├── include/guikit/      # Public C++20 headers (zero-STL pure)
│   ├── backend/         # Abstract ICanvas, IPlatformWindow, NullCanvas & SystemDialogs interfaces
│   ├── core/            # Leaf primitives, i18n/Locale, Assets, FrameMetrics
│   ├── input/           # InputTypes, semantic KeyAction/Keymap (JSONC), type-safe DragDrop
│   ├── text/            # Piece-Tree TextDocument, TextBuffer, RichText
│   ├── style/           # Orthogonal ThemePalette × ChromeTokens × FillStyle, IStylePainter, FieldFrame
│   ├── graphics/        # Procedural vector Icons, DrawList & Colormaps
│   ├── layout/          # Flexbox & 12-column Grid solver (Row, Column, Wrap, Grid, SplitView, ScrollArea, Element)
│   ├── surfaces/        # Structural containers (Box/HBox/VBox, Card, DockArea, Sidebar, BottomPanel...)
│   ├── overlays/        # Portals & popups (Modal, Popover, ContextMenu, CommandPalette, Toast)
│   ├── actions/         # Button, MenuButton, SplitButton, TabBar, Segmented, Breadcrumb, Pagination, SidebarMenu
│   ├── fields/          # InputField, TextArea, Select, MultiSelect, SpinBox, TagInput, ColorPicker, DatePicker
│   ├── controls/        # Checkbox, Radio, Switch, Slider, RangeSlider, HybridSlider, Knob
│   ├── display/         # Heading, Text, Image, CanvasWidget, ProgressBar, LevelMeter, Histogram, Readout, Tag
│   ├── views/           # Scene, ImageView, Table, DataGrid, TreeView, FileExplorer, Console, Markdown
│   ├── app/             # MainWindow & ShellControls
│   ├── testing/         # Headless UI automation & assertion driver (TestDriver)
│   ├── context.hpp      # Primary immediate-mode UI Context
│   ├── core.hpp         # Core + all widgets + TestDriver umbrella header
│   └── guikit.hpp       # Master umbrella include & version macros (1.0.0)
├── src/guikit/          # Implementation units (.cpp)
├── examples/headless/   # Zero-dependency headless starter (guikit_headless)
├── assets/              # Embedded fonts and application icon
├── cmake/               # Asset embedding & header-purity / style-guard CMake helpers
├── tests/               # Automated CTest suites (unit, layout, context, doc snippets, purity & architecture guards)
└── third_party/         # keel foundation library (0BSD)
```

---

## Quick Start & Building

### Prerequisites
- C++20 compiler (MSVC 2022+, Clang 15+, GCC 12+, or Emscripten for WebAssembly)
- CMake 3.21+ and Git
- **Linux (Ubuntu / Debian / Fedora / Arch)** — X11, Wayland, and OpenGL development headers when building desktop windowing backends:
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

To build and run the full **GuiKit Showroom** desktop showcase (`guikit_showroom`) with all visualization modules and WebAssembly packaging scripts, clone **[`guikit/bundle`](https://github.com/guikit/bundle)**:
```bash
git clone --recursive https://github.com/guikit/bundle.git
cd bundle
./scripts/linux/native-build.sh && ./scripts/linux/native-run.sh   # Linux (scripts\windows\native-build.cmd on Windows)
```

### Integrating GuiKit via CMake `FetchContent`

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

See [`examples/headless/main.cpp`](examples/headless/main.cpp) for a minimal starter and [`AGENTS.md`](AGENTS.md) for the complete architecture, widget catalog, and best-practices reference.

---

## Static Analysis (SAST)

[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

Verified with [PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) — static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

---

## License

BSD Zero Clause License ([`0BSD`](LICENSE)) — free for commercial, proprietary, embedded, and open-source use without attribution requirements.
