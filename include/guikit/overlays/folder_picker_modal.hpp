#pragma once

#include "guikit/context.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/string.h"

namespace guikit {

/// Customization options for `FolderPickerModal`.
struct FolderPickerModalOptions {
    keel::StringRef title{"Choose Folder"};
    keel::StringRef selectLabel{"Select Folder"};
};

/// In-app modal directory chooser over `keel::fs_*` (Web/WASM virtual FS and headless/desktop fallback).
class FolderPickerModal {
public:
    using SelectCallback = keel::Function<void(keel::StringRef selectedPath)>;

    void Open(keel::StringRef initialDir, FolderPickerModalOptions opts = {});
    void Close() noexcept { m_open = false; }
    [[nodiscard]] bool IsOpen() const noexcept { return m_open; }

    void Render(Context& ui, SelectCallback onSelected);

private:
    bool Navigate(keel::StringRef dirPath);

    bool m_open = false;
    keel::String m_title{keel::String::from("Choose Folder")};
    keel::String m_selectLabel{keel::String::from("Select Folder")};
    keel::String m_dir{};
    keel::String m_pathInput{};
    keel::String m_selectedPath{};
    keel::Array<keel::String> m_subdirs{};
    bool m_newDirMode = false;
    keel::String m_newDirName{};
    keel::String m_error{};
};

} // namespace guikit
