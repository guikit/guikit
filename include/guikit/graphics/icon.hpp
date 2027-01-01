#pragma once

#include "guikit/core/geometry.hpp"
#include "guikit/graphics/color.hpp"
#include "keel/core.h"

namespace guikit {

class ICanvas;

/// Catalog of standard procedural vector icon glyphs.
enum class IconId : keel::u16 {
    None = 0,

    // Actions & Navigation
    Close,
    Check,
    Plus,
    Minus,
    ArrowLeft,
    ArrowRight,
    ArrowUp,
    ArrowDown,
    ChevronLeft,
    ChevronRight,
    ChevronUp,
    ChevronDown,

    // Media & Control
    Play,
    Pause,
    Stop,
    Refresh,

    // System & Tools
    Settings,
    Search,
    Edit,
    Trash,
    Copy,
    Folder,
    Save,
    Eye,
    EyeOff,
    Info,
    Warning,
    Flash,
    Error,
    Target,

    // IDE & Debugger
    DebugContinue,
    StepOver,
    StepInto,
    StepOut,
    Replace,
    ReplaceAll,
    SaveAs,
    RunSection,
    Expand,
    Collapse,
    ExternalLink,
    LineChart,
    Download,
    Heatmap,
    Swap,
    PanelLeft,
    PanelBottom,
    PanelRight,
    Table,
    CollapseAll,
    ExpandAll,
    ZoomActual,
    RotateCw,
    FlipHorizontal,
    FlipVertical
};

/// First-class Value Object representing an icon (procedural vector, asset file, or texture).
class Icon {
public:
    enum class SourceType : keel::u8 {
        None = 0,
        Builtin,    ///< Procedural vector shape drawn directly via ICanvas
        Asset,      ///< Full-color SVG / raster file path (preserves RGB, uses tint.a)
        AssetMask,  ///< Monochrome alpha-mask SVG / raster file path (tinted with widget ink)
        Texture     ///< Loaded GPU texture handle
    };

    constexpr Icon() noexcept = default;

    constexpr Icon(IconId id) noexcept
        : m_id(id)
        , m_type(id == IconId::None ? SourceType::None : SourceType::Builtin)
    {}

    // Factory methods
    [[nodiscard]] static Icon File(keel::StringRef path) noexcept {
        Icon ic;
        if (!path.empty()) {
            ic.m_type = SourceType::Asset;
            ic.m_path = path;
        }
        return ic;
    }

    [[nodiscard]] static Icon Mask(keel::StringRef path) noexcept {
        Icon ic;
        if (!path.empty()) {
            ic.m_type = SourceType::AssetMask;
            ic.m_path = path;
        }
        return ic;
    }

    [[nodiscard]] static Icon Texture(keel::u64 textureId, keel::f32 width, keel::f32 height) noexcept {
        Icon ic;
        ic.m_type = SourceType::Texture;
        ic.m_textureId = textureId;
        ic.m_texSize = {width, height};
        return ic;
    }

    // Ergonomic static helpers for built-in vector icons
    [[nodiscard]] static constexpr Icon Play()          noexcept { return Icon(IconId::Play); }
    [[nodiscard]] static constexpr Icon Pause()         noexcept { return Icon(IconId::Pause); }
    [[nodiscard]] static constexpr Icon Stop()          noexcept { return Icon(IconId::Stop); }
    [[nodiscard]] static constexpr Icon Refresh()       noexcept { return Icon(IconId::Refresh); }
    [[nodiscard]] static constexpr Icon Close()         noexcept { return Icon(IconId::Close); }
    [[nodiscard]] static constexpr Icon Check()         noexcept { return Icon(IconId::Check); }
    [[nodiscard]] static constexpr Icon Plus()          noexcept { return Icon(IconId::Plus); }
    [[nodiscard]] static constexpr Icon Minus()         noexcept { return Icon(IconId::Minus); }
    [[nodiscard]] static constexpr Icon Settings()      noexcept { return Icon(IconId::Settings); }
    [[nodiscard]] static constexpr Icon Search()        noexcept { return Icon(IconId::Search); }
    [[nodiscard]] static constexpr Icon Edit()          noexcept { return Icon(IconId::Edit); }
    [[nodiscard]] static constexpr Icon Trash()         noexcept { return Icon(IconId::Trash); }
    [[nodiscard]] static constexpr Icon Copy()          noexcept { return Icon(IconId::Copy); }
    [[nodiscard]] static constexpr Icon Folder()        noexcept { return Icon(IconId::Folder); }
    [[nodiscard]] static constexpr Icon Save()          noexcept { return Icon(IconId::Save); }
    [[nodiscard]] static constexpr Icon ArrowLeft()     noexcept { return Icon(IconId::ArrowLeft); }
    [[nodiscard]] static constexpr Icon ArrowRight()    noexcept { return Icon(IconId::ArrowRight); }
    [[nodiscard]] static constexpr Icon ArrowUp()       noexcept { return Icon(IconId::ArrowUp); }
    [[nodiscard]] static constexpr Icon ArrowDown()     noexcept { return Icon(IconId::ArrowDown); }
    [[nodiscard]] static constexpr Icon ChevronLeft()   noexcept { return Icon(IconId::ChevronLeft); }
    [[nodiscard]] static constexpr Icon ChevronRight()  noexcept { return Icon(IconId::ChevronRight); }
    [[nodiscard]] static constexpr Icon ChevronUp()     noexcept { return Icon(IconId::ChevronUp); }
    [[nodiscard]] static constexpr Icon ChevronDown()   noexcept { return Icon(IconId::ChevronDown); }
    [[nodiscard]] static constexpr Icon Eye()           noexcept { return Icon(IconId::Eye); }
    [[nodiscard]] static constexpr Icon EyeOff()        noexcept { return Icon(IconId::EyeOff); }
    [[nodiscard]] static constexpr Icon Info()          noexcept { return Icon(IconId::Info); }
    [[nodiscard]] static constexpr Icon Warning()       noexcept { return Icon(IconId::Warning); }
    [[nodiscard]] static constexpr Icon Flash()         noexcept { return Icon(IconId::Flash); }
    [[nodiscard]] static constexpr Icon Error()         noexcept { return Icon(IconId::Error); }
    [[nodiscard]] static constexpr Icon Target()        noexcept { return Icon(IconId::Target); }
    [[nodiscard]] static constexpr Icon DebugContinue() noexcept { return Icon(IconId::DebugContinue); }
    [[nodiscard]] static constexpr Icon StepOver()      noexcept { return Icon(IconId::StepOver); }
    [[nodiscard]] static constexpr Icon StepInto()      noexcept { return Icon(IconId::StepInto); }
    [[nodiscard]] static constexpr Icon StepOut()       noexcept { return Icon(IconId::StepOut); }
    [[nodiscard]] static constexpr Icon Replace()       noexcept { return Icon(IconId::Replace); }
    [[nodiscard]] static constexpr Icon ReplaceAll()    noexcept { return Icon(IconId::ReplaceAll); }
    [[nodiscard]] static constexpr Icon SaveAs()        noexcept { return Icon(IconId::SaveAs); }
    [[nodiscard]] static constexpr Icon RunSection()    noexcept { return Icon(IconId::RunSection); }
    [[nodiscard]] static constexpr Icon Expand()        noexcept { return Icon(IconId::Expand); }
    [[nodiscard]] static constexpr Icon Collapse()      noexcept { return Icon(IconId::Collapse); }
    [[nodiscard]] static constexpr Icon ExternalLink()  noexcept { return Icon(IconId::ExternalLink); }
    [[nodiscard]] static constexpr Icon LineChart()     noexcept { return Icon(IconId::LineChart); }
    [[nodiscard]] static constexpr Icon Download()      noexcept { return Icon(IconId::Download); }
    [[nodiscard]] static constexpr Icon Heatmap()       noexcept { return Icon(IconId::Heatmap); }
    [[nodiscard]] static constexpr Icon Swap()          noexcept { return Icon(IconId::Swap); }
    [[nodiscard]] static constexpr Icon PanelLeft()     noexcept { return Icon(IconId::PanelLeft); }
    [[nodiscard]] static constexpr Icon PanelBottom()   noexcept { return Icon(IconId::PanelBottom); }
    [[nodiscard]] static constexpr Icon PanelRight()    noexcept { return Icon(IconId::PanelRight); }
    [[nodiscard]] static constexpr Icon Table()         noexcept { return Icon(IconId::Table); }
    [[nodiscard]] static constexpr Icon CollapseAll()   noexcept { return Icon(IconId::CollapseAll); }
    [[nodiscard]] static constexpr Icon ExpandAll()     noexcept { return Icon(IconId::ExpandAll); }
    [[nodiscard]] static constexpr Icon ZoomActual()    noexcept { return Icon(IconId::ZoomActual); }
    [[nodiscard]] static constexpr Icon RotateCw()      noexcept { return Icon(IconId::RotateCw); }
    [[nodiscard]] static constexpr Icon FlipHorizontal()noexcept { return Icon(IconId::FlipHorizontal); }
    [[nodiscard]] static constexpr Icon FlipVertical()  noexcept { return Icon(IconId::FlipVertical); }

    // State queries
    [[nodiscard]] constexpr bool IsEmpty() const noexcept { return m_type == SourceType::None; }
    [[nodiscard]] constexpr bool IsValid() const noexcept { return m_type != SourceType::None; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return IsValid(); }

    [[nodiscard]] constexpr SourceType GetType() const noexcept { return m_type; }
    [[nodiscard]] constexpr IconId GetId() const noexcept { return m_id; }
    [[nodiscard]] constexpr keel::StringRef GetPath() const noexcept { return m_path; }

    /// Returns a copy with its asset path replaced (preserving Asset vs AssetMask).
    [[nodiscard]] constexpr Icon WithPath(keel::StringRef path) const noexcept {
        if (m_type == SourceType::AssetMask) return Mask(path);
        if (m_type == SourceType::Asset) return File(path);
        return *this;
    }

    [[nodiscard]] constexpr bool operator==(const Icon& other) const noexcept {
        if (m_type != other.m_type) return false;
        if (m_type == SourceType::None) return true;
        if (m_type == SourceType::Builtin) return m_id == other.m_id;
        if (m_type == SourceType::Asset || m_type == SourceType::AssetMask) return m_path == other.m_path;
        return m_textureId == other.m_textureId;
    }

    [[nodiscard]] constexpr bool operator!=(const Icon& other) const noexcept {
        return !(*this == other);
    }

    [[nodiscard]] constexpr bool operator==(IconId id) const noexcept {
        return m_type == SourceType::Builtin && m_id == id;
    }

    [[nodiscard]] constexpr bool operator!=(IconId id) const noexcept {
        return !(*this == id);
    }

    /// Renders this icon within the specified rectangular bounds using the given tint color.
    void Draw(ICanvas& canvas, Rect bounds, Color tint) const;
    void Render(ICanvas& canvas, Rect bounds, Color tint) const { Draw(canvas, bounds, tint); }

    template <typename H>
    friend constexpr void keel_hash(H& h, const Icon& ic) noexcept {
        h.add(ic.m_type, ic.m_id, ic.m_path, ic.m_textureId, ic.m_texSize);
    }

private:
    IconId m_id{IconId::None};
    SourceType m_type{SourceType::None};
    keel::StringRef m_path{};
    keel::u64 m_textureId{0};
    Vec2 m_texSize{0.0f, 0.0f};
};

} // namespace guikit
