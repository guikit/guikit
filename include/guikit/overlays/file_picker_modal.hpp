#pragma once

#include "guikit/backend/system_dialogs.hpp"
#include "guikit/context.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/string.h"

namespace guikit {

/// In-app modal file/folder chooser over `keel::fs_*` (WebAssembly VFS and headless/fallback host).
/// Supports `OpenFile`, `OpenFiles`, `SaveFile` (with extension completion, overwrite confirmation,
/// and optional host download toggle), and `SelectFolder`.
class FilePickerModal {
public:
    using ResultCallback = keel::Function<void(FileDialogResult result)>;

    void Open(const FileDialogOptions& opts);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return m_open; }
    [[nodiscard]] keel::StringRef CurrentDirectory() const noexcept { return m_dir.as_ref(); }
    [[nodiscard]] keel::StringRef RootBoundary() const noexcept { return m_rootBoundary.as_ref(); }

    void Render(Context& ui, ResultCallback onDone);

private:
    struct OwnedFilter {
        keel::String name{};
        keel::String pattern{};
    };

    struct DirListEntry {
        keel::String name{};
        keel::u64 sizeBytes = 0u;
        bool isDir = false;
    };

    bool Navigate(keel::StringRef dirPath);
    void ReloadEntries();
    [[nodiscard]] bool MatchesActiveFilter(keel::StringRef fileName) const noexcept;
    [[nodiscard]] keel::StringRef ActiveFilterPrimaryExtension() const noexcept;
    [[nodiscard]] keel::String ResolveSaveTargetPath() const;

    bool m_open = false;
    FileDialogKind m_kind = FileDialogKind::SaveFile;
    keel::String m_title{keel::String::from("Save File")};
    keel::String m_rootBoundary{};
    bool m_showHiddenFiles = false;
    keel::String m_dir{};
    keel::String m_pathInput{};
    keel::String m_fileNameInput{};
    keel::String m_selectedEntry{};
    bool m_selectedIsDir = false;
    keel::Array<OwnedFilter> m_filters{};
    keel::i32 m_filterIndex = 0;
    keel::Array<DirListEntry> m_entries{};

    bool m_newDirMode = false;
    keel::String m_newDirName{};
    bool m_confirmOverwrite = false;
    keel::String m_pendingOverwritePath{};
    bool m_downloadToHost = false;
    keel::String m_error{};
};

} // namespace guikit
