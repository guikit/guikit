#pragma once

#include "guikit/app/main_window.hpp"
#include "guikit/context.hpp"
#include "guikit/core/navigation_history.hpp"
#include "guikit/fields/address_bar.hpp"
#include "guikit/overlays/folder_picker_modal.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/optional.h"
#include "keel/string.h"

namespace guikit {

/// Configuration options for `PathAddressBar`.
struct PathAddressBarOptions {
    keel::StringRef placeholder{"Working directory..."};
    keel::StringRef browseTooltip{"Choose folder..."};
    keel::StringRef virtualBrowseTooltip{"Choose folder (virtual filesystem)..."};
    keel::StringRef dialogTitle{"Choose Folder"};
    UiSize size = UiSize::Sm;
    AxisSize width = SizeMode::Stretch;
    bool validateExists = true;
    bool showNavigationButtons = true;
    bool showBrowseButton = true;
    keel::StringRef rootBoundary{};
    bool showHiddenFiles = false;
};

/// Reusable Explorer/IDE-style directory bar: `[<-] [->] [^] + Path Breadcrumbs/Autocomplete/MRU + [Browse]`,
/// with native folder dialog + built-in `FolderPickerModal` fallback and automatic dead-path MRU pruning.
class PathAddressBar {
public:
    using DirectorySelectedCallback = keel::Function<void(keel::StringRef normalizedDir)>;
    using BrowseVirtualCallback = keel::Function<void(keel::StringRef currentDir)>;

    /// Renders the address bar synced to `currentDir`.
    /// When `onOpenVirtualPicker` is empty, automatically renders an internal `FolderPickerModal` fallback.
    void Render(
        Context& ui,
        keel::StringRef currentDir,
        keel::Optional<MainWindow&> window = keel::kNullOpt,
        const PathAddressBarOptions& opts = {},
        DirectorySelectedCallback onDirectorySelected = {},
        BrowseVirtualCallback onOpenVirtualPicker = {}
    );

    /// Opens the native OS folder dialog (or invokes `onOpenVirtualPicker` / embedded `FolderPickerModal`)
    /// and passes the chosen normalized directory to `SelectDirectory(...)`.
    void PromptAndSelectDirectory(
        Context& ui,
        keel::StringRef currentDir,
        keel::Optional<MainWindow&> window = keel::kNullOpt,
        DirectorySelectedCallback onDirectorySelected = {},
        BrowseVirtualCallback onOpenVirtualPicker = {},
        keel::StringRef dialogTitle = "Choose Folder"
    );

    /// Validates (when `validateExists`) and emits `onDirectorySelected(normalizedDir)`.
    /// If the directory does not exist, prunes it from MRU, restores `m_pathInput`, and displays a Danger toast.
    void SelectDirectory(
        Context& ui,
        keel::StringRef dir,
        DirectorySelectedCallback onDirectorySelected = {},
        bool validateExists = true,
        bool updateInputText = false
    );

    /// Formats a normalized forward-slash path using the host OS separator (`\` on Windows, `/` elsewhere).
    [[nodiscard]] static keel::String FormatDisplayPath(keel::StringRef normalizedPath);

    [[nodiscard]] keel::StringRef CurrentPath() const noexcept { return m_rootPath.as_ref(); }
    [[nodiscard]] keel::StringRef RootBoundary() const noexcept { return m_rootBoundary.as_ref(); }
    void SetRootBoundary(keel::StringRef rootBoundary);
    [[nodiscard]] bool IsPickerOpen() const noexcept { return m_ownedPicker.IsOpen(); }

    [[nodiscard]] NavigationHistory& History() noexcept { return m_history; }
    [[nodiscard]] const NavigationHistory& History() const noexcept { return m_history; }

    [[nodiscard]] bool CanGoBack() const noexcept { return m_history.CanGoBack(); }
    [[nodiscard]] bool CanGoForward() const noexcept { return m_history.CanGoForward(); }

    [[nodiscard]] keel::ArrayRef<keel::String> RecentDirectories() const noexcept { return m_history.Recent(); }
    void SetRecentDirectories(keel::ArrayRef<keel::String> dirs);
    void RecordRecentDirectory(keel::StringRef dir);
    void ClearRecentDirectories() { m_history.SetRecent({}); }
    [[nodiscard]] keel::u64 HistoryRevision() const noexcept { return m_history.RecentRevision(); }

    [[nodiscard]] Id BackButtonId() const noexcept { return m_backBtnId; }
    [[nodiscard]] Id ForwardButtonId() const noexcept { return m_forwardBtnId; }
    [[nodiscard]] Id UpButtonId() const noexcept { return m_upBtnId; }
    [[nodiscard]] Id BrowseButtonId() const noexcept { return m_browseBtnId; }

private:
    struct CachedDirEntry {
        keel::String name{};
        keel::String normalizedPath{};
    };

    void SyncToDir(keel::StringRef currentDir);
    void RebuildSegments();
    void PopulateCompletions(keel::StringRef query, keel::Array<AddressBarEntry>& out);

    keel::String m_rootBoundary{};
    bool m_showHiddenFiles = false;
    keel::String m_rootPath{};
    keel::String m_pathInput{};
    keel::Array<keel::String> m_segmentLabels{};
    keel::Array<keel::String> m_segmentPaths{};
    keel::String m_completeCacheDir{};
    keel::Array<CachedDirEntry> m_completeCacheEntries{};
    NavigationHistory m_history{};
    FolderPickerModal m_ownedPicker{};
    Id m_backBtnId{};
    Id m_forwardBtnId{};
    Id m_upBtnId{};
    Id m_browseBtnId{};
    bool m_hasChildDirs = false;
};

} // namespace guikit
