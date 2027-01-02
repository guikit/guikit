#pragma once

#include "guikit/context.hpp"
#include "guikit/core/geometry.hpp"
#include "guikit/core/id.hpp"
#include "guikit/graphics/icon.hpp"
#include "guikit/overlays/context_menu.hpp"
#include "keel/arena.h"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/fs_watch.h"
#include "keel/function.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace guikit {

enum class FileExplorerSortKey : keel::u8 {
    Name = 0u,
    DateModified,
    Type,
    Size
};

enum class FileExplorerGroupMode : keel::u8 {
    None = 0u,
    Type,
    Size
};

/// Host-supplied visual customization for a single filesystem entry.
struct FileExplorerItemVisual {
    Icon icon{};
    keel::StringRef badge{};
    keel::StringRef typeLabel{};
    keel::usize typeGroupBucket = 4u;
};

/// Customization options and domain extension hooks for `FileExplorer`.
struct FileExplorerOptions {
    bool windowLayout = false;
    FindBarMode findBarMode{FindBarMode::PersistentBar};
    FindBarPosition findBarPosition{FindBarPosition::Auto};
    keel::StringRef windowMetricsText{};
    keel::StringRef defaultNewFileStem{"file"};
    keel::StringRef defaultNewFileExt{".txt"};
    bool alwaysNumberNewFile = true;
    keel::StringRef newFilePlaceholder{"file1.txt"};
    keel::StringRef openFolderLabel{"Open Folder"};
    keel::StringRef openFileLabel{"Open"};
    keel::StringRef openInExplorerDirLabel{};
    keel::StringRef revealInExplorerItemLabel{};
    keel::StringRef openRootInExplorerLabel{};
    keel::StringRef openParentInExplorerLabel{};
    keel::StringRef openRootSurfaceLabel{};
    keel::StringRef emptyText{"Folder is empty"};
    keel::StringRef noMatchText{"No matching files"};

    keel::Function<FileExplorerItemVisual(
        keel::StringRef fullPath,
        keel::StringRef name,
        bool isDir,
        bool showTypeColumn,
        keel::Arena& arena
    )> resolveItemVisual{};
    keel::Function<keel::StringRef(keel::usize bucket)> resolveTypeGroupTitle{};
    keel::Function<keel::StringRef(keel::StringRef fullPath, keel::StringRef ext)> initialNewFileContent{};
    keel::Function<bool(keel::StringRef fullPath, keel::StringRef ext)> isEditableFile{};
    keel::Function<bool(keel::StringRef fullPath, keel::StringRef ext)> onActivateFile{};
    keel::Function<void(keel::StringRef fullPath)> onOpenFile{};
    keel::Function<void(keel::StringRef newRootDir)> onDirectoryChanged{};
    keel::Function<void()> onOpenRootSurface{};
    keel::Function<void()> onFilesystemMutated{};
    keel::Function<void(
        MenuScope& menu,
        keel::StringRef fullPath,
        keel::StringRef name,
        bool isDir
    )> onExtendItemOpenMenu{};
    keel::Function<void(MenuScope& menu, keel::StringRef rootDir)> onExtendBackgroundTopMenu{};
    keel::StringRef rootBoundary{};
};

/// Reusable virtualized filesystem explorer widget with reactive watching,
/// OS/in-app Cut/Copy/Paste, Rename/Delete/New modals, metadata columns, sorting, and grouping.
class FileExplorer {
public:
    using ClipboardChangedCallback = keel::Function<void(const FileClipboardData&)>;
    using PathRelocatedCallback = keel::Function<void(keel::StringRef oldPath, keel::StringRef newPath, bool isDir)>;
    using PathDeletedCallback = keel::Function<void(keel::StringRef deletedPath, bool isDir)>;

    /// Cached directory tree node owned by `FileExplorer`.
    struct CachedDirNode {
        keel::String name{};
        keel::String fullPath{};
        keel::u64 sizeBytes = 0u;
        keel::i64 mtimeNs = 0;
        bool isDir = false;
        bool expanded = false;
        bool loaded = false;
        keel::Array<keel::Arc<CachedDirNode>> children{};
    };

    void SetSharedClipboard(FileClipboardData* sharedClip, ClipboardChangedCallback onChanged = {});
    void SetPathRelocatedCallback(PathRelocatedCallback onRelocated);
    void SetPathDeletedCallback(PathDeletedCallback onDeleted);

    void SetInternalWatcherEnabled(bool enabled) noexcept;
    void SetWatcherWakeCallback(keel::CoalescedFileWatcher::WakeFn wake);
    void ClearWatcherDirty() noexcept;

    [[nodiscard]] const FileClipboardData& Clipboard() const noexcept {
        return (m_sharedClipboard != nullptr) ? *m_sharedClipboard : m_ownedClipboard;
    }
    [[nodiscard]] bool HasActiveCut() const noexcept {
        const FileClipboardData& clip = Clipboard();
        return clip.op == FileClipboardOp::Cut && clip.HasFiles();
    }
    void ClearActiveCut() noexcept;

    void Refresh() noexcept { m_needsReload = true; }
    void RevealFile(keel::StringRef fullPath, keel::StringRef awaitRootDir = {});

    void Render(Context& ui, keel::StringRef rootDir, const FileExplorerOptions& opts = {});

    [[nodiscard]] keel::i32 SelectedRowIndex() const noexcept { return m_selectedRowIdx; }
    [[nodiscard]] keel::StringRef SelectedPath() const noexcept { return m_selectedNodePath.as_ref(); }
    [[nodiscard]] bool IsSubModalOpen() const noexcept {
        return m_newFileOpen || m_newFolderOpen || m_renameOpen || m_deleteConfirmOpen;
    }
    [[nodiscard]] keel::StringRef DisplayedPath() const noexcept { return m_rootPath.as_ref(); }

    [[nodiscard]] bool ShowDateModified() const noexcept { return m_showDateModified; }
    void SetShowDateModified(bool show) noexcept { m_showDateModified = show; }

    [[nodiscard]] bool ShowType() const noexcept { return m_showType; }
    void SetShowType(bool show) noexcept { m_showType = show; }

    [[nodiscard]] bool ShowSize() const noexcept { return m_showSize; }
    void SetShowSize(bool show) noexcept { m_showSize = show; }

    [[nodiscard]] bool ShowHiddenFiles() const noexcept { return m_showHiddenFiles; }
    void SetShowHiddenFiles(bool show) noexcept { m_showHiddenFiles = show; }

    [[nodiscard]] FileExplorerSortKey SortKey() const noexcept { return m_sortKey; }
    void SetSortKey(FileExplorerSortKey key) noexcept { m_sortKey = key; }

    [[nodiscard]] bool SortAscending() const noexcept { return m_sortAsc; }
    void SetSortAscending(bool asc) noexcept { m_sortAsc = asc; }

    [[nodiscard]] FileExplorerGroupMode GroupMode() const noexcept { return m_groupMode; }
    void SetGroupMode(FileExplorerGroupMode mode) noexcept { m_groupMode = mode; }

    [[nodiscard]] Id NewFileButtonId() const noexcept { return m_newFileBtnId; }
    [[nodiscard]] Id NewFolderButtonId() const noexcept { return m_newFolderBtnId; }
    [[nodiscard]] Id RefreshButtonId() const noexcept { return m_refreshBtnId; }
    [[nodiscard]] Rect TreeBounds() const noexcept { return m_lastTreeBounds; }

private:
    void PopulateDirectory(CachedDirNode& dirNode) const;
    void ExpandAncestorsForReveal(keel::Array<keel::Arc<CachedDirNode>>& nodes, keel::StringRef targetNorm) const;
    void ReloadRootPreservingExpansion(keel::StringRef extraExpandPath = {});
    void SyncToRootDir(keel::StringRef rootDir, keel::StringRef rootBoundary = {});
    [[nodiscard]] FileClipboardData& ActiveClipboard() noexcept {
        return (m_sharedClipboard != nullptr) ? *m_sharedClipboard : m_ownedClipboard;
    }
    void SyncClipboardFromContext(Context& ui);
    void SetClipboardItem(Context& ui, FileClipboardOp op, keel::StringRef path);
    void ClearClipboard(Context& ui);
    void UpdateClipboardOnRelocate(Context& ui, keel::StringRef oldPath, keel::StringRef newPath, bool isDir);
    void ClearClipboardIfMatchesOrInside(Context& ui, keel::StringRef targetPath);

    keel::String m_rootPath{};
    keel::String m_filter{};
    bool m_filterBarOpen = false;
    bool m_pendingFilterFocus = false;
    bool m_needsReload = true;
    bool m_internalWatcherEnabled = true;
    bool m_pendingClearContextClipboard = false;
    keel::CoalescedFileWatcher m_watcher{};

    bool m_showDateModified = false;
    bool m_showType = false;
    bool m_showSize = false;
    bool m_showHiddenFiles = false;
    FileExplorerSortKey m_sortKey = FileExplorerSortKey::Name;
    bool m_sortAsc = true;
    FileExplorerGroupMode m_groupMode = FileExplorerGroupMode::None;

    keel::Array<keel::Arc<CachedDirNode>> m_rootChildren{};

    bool m_newFileOpen = false;
    keel::String m_newFileName{};
    bool m_newFolderOpen = false;
    keel::String m_newFolderName{};
    keel::String m_createTargetDir{};

    bool m_renameOpen = false;
    keel::String m_renameOldPath{};
    keel::String m_renameOldName{};
    keel::String m_renameNewName{};

    bool m_deleteConfirmOpen = false;
    keel::String m_deleteTargetPath{};
    keel::String m_deleteTargetName{};
    bool m_deleteIsDir = false;

    bool m_focusModalInput = false;
    keel::String m_errorMsg{};

    FileClipboardData m_ownedClipboard{};
    FileClipboardData m_lastObservedExtClipboard{};
    bool m_extClipboardPrimed = false;
    FileClipboardData* m_sharedClipboard = nullptr;
    ClipboardChangedCallback m_onClipboardChanged{};
    PathRelocatedCallback m_onPathRelocated{};
    PathDeletedCallback m_onPathDeleted{};

    Id m_newFileBtnId{};
    Id m_newFolderBtnId{};
    Id m_refreshBtnId{};
    Id m_lastTreeId{};
    Rect m_lastTreeBounds{};
    keel::i32 m_selectedRowIdx = -1;
    keel::String m_selectedNodePath{};
    keel::String m_selectedNodeName{};
    bool m_selectedNodeIsDir = false;
    keel::String m_preserveSelectedPath{};
    bool m_preserveWasRename = false;
    keel::String m_pendingRevealPath{};
    keel::String m_pendingRevealRoot{};
    bool m_rebindTreeSelectionId = false;
};

} // namespace guikit
