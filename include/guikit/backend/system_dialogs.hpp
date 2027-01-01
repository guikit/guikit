#pragma once

#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit {

class Context;

/// Semantic hit-test region of a top-level window for native Client-Side Decorations (CSD).
/// Returned by `WindowHostCallbacks::onHitTest` / `Context::ResolveWindowHitRegion`.
enum class WindowHitRegion : keel::u8 {
    Client = 0,         ///< Normal interactive client area
    Caption,            ///< Free title-bar area: OS window drag, double-click maximize, system menu on right-click
    ResizeLeft,
    ResizeRight,
    ResizeTop,
    ResizeBottom,
    ResizeTopLeft,
    ResizeTopRight,
    ResizeBottomLeft,
    ResizeBottomRight,
    MinimizeButton,
    MaximizeButton,
    CloseButton
};

/// Single filename filter entry for OS file open/save dialogs.
struct FileDialogFilter {
    keel::StringRef name{};     ///< Human-readable filter label (e.g. "C++ Sources")
    keel::StringRef pattern{};  ///< Semicolon-separated wildcard patterns (e.g. "*.cpp;*.hpp;*.h")
};

/// Kind of native OS file/folder picker dialog.
enum class FileDialogKind : keel::u8 {
    OpenFile = 0,
    OpenFiles,
    SaveFile,
    SelectFolder
};

/// Configuration options for native OS file and folder picker dialogs.
struct FileDialogOptions {
    FileDialogKind kind{FileDialogKind::OpenFile};
    keel::StringRef title{};        ///< Optional dialog title (UTF-8)
    keel::StringRef defaultPath{};  ///< Optional initial directory or file path (UTF-8)
    keel::StringRef defaultName{};  ///< Optional default filename for `SaveFile` (UTF-8)
    keel::ArrayRef<FileDialogFilter> filters{};
    bool suggestHostDownload{false}; ///< Pre-checks "Download copy to computer" in virtual SaveFile modal when host transfer is supported
    keel::StringRef rootBoundary{};  ///< Optional sandbox root directory for virtual FilePickerModal (empty = unrestricted)
    bool showHiddenFiles{false};     ///< Whether dotfiles (`.config`, `.numkit`, etc.) are listed in virtual FilePickerModal
};

/// Result returned from a native OS file or folder dialog.
struct FileDialogResult {
    bool accepted{false};             ///< True when the user confirmed a selection
    bool supported{true};             ///< False on headless or unsupported platforms
    keel::Array<keel::String> paths;  ///< Selected UTF-8 paths (1+ for OpenFiles, 1 for OpenFile/SaveFile/SelectFolder)
    bool downloadToHost{false};       ///< True when the user requested downloading the saved VFS file to the host computer
};

/// Standard button combinations for native OS message boxes.
enum class MessageBoxButtons : keel::u8 {
    Ok = 0,
    OkCancel,
    YesNo,
    YesNoCancel
};

/// Semantic icon style for native OS message boxes.
enum class MessageBoxIcon : keel::u8 {
    Info = 0,
    Warning,
    Error,
    Question
};

/// User choice returned from a native OS message box.
enum class MessageBoxChoice : keel::u8 {
    Cancel = 0,
    Ok,
    Yes,
    No
};

/// Configuration options for a native OS message box.
struct MessageBoxOptions {
    keel::StringRef title{};
    keel::StringRef message{};
    MessageBoxButtons buttons{MessageBoxButtons::Ok};
    MessageBoxIcon icon{MessageBoxIcon::Info};
};

// ==============================================================================
// Free-Function Facade (routed through Context's WindowHostService)
// ==============================================================================

/// Displays a blocking native OS file/folder dialog matching `opts.kind`.
[[nodiscard]] FileDialogResult ShowFileDialog(Context& ui, const FileDialogOptions& opts = {});

/// Displays a blocking native OS single-file open dialog.
[[nodiscard]] FileDialogResult ShowOpenFileDialog(Context& ui, FileDialogOptions opts = {});

/// Displays a blocking native OS multi-file open dialog.
[[nodiscard]] FileDialogResult ShowOpenFilesDialog(Context& ui, FileDialogOptions opts = {});

/// Displays a blocking native OS save-file dialog.
[[nodiscard]] FileDialogResult ShowSaveFileDialog(Context& ui, FileDialogOptions opts = {});

/// Displays a blocking native OS folder selection dialog.
[[nodiscard]] FileDialogResult ShowSelectFolderDialog(Context& ui, FileDialogOptions opts = {});

/// Displays a non-blocking native OS file/folder dialog and invokes `onDone` on the main UI thread.
/// Recommended for SDL3 and WebAssembly where native dialogs are asynchronous.
void ShowFileDialogAsync(
    Context& ui,
    FileDialogOptions opts,
    keel::Function<void(FileDialogResult)> onDone
);

/// Displays a native OS message box anchored to the active window.
[[nodiscard]] MessageBoxChoice ShowMessageBox(Context& ui, const MessageBoxOptions& opts);

/// Returns the platform's native desktop file manager display name
/// ("File Explorer" on Windows, "Finder" on macOS, "File Manager" on Linux/other).
[[nodiscard]] keel::StringRef FileManagerDisplayName() noexcept;

/// Returns true when the active window host provides native OS file/folder picker dialogs.
[[nodiscard]] bool SupportsFileDialogs(const Context& ui) noexcept;

/// Returns true when the active window host supports multiple independent OS windows.
[[nodiscard]] bool SupportsMultiWindow(const Context& ui) noexcept;

/// Returns true when the active window host allows programmatic closing of the main window.
[[nodiscard]] bool SupportsWindowClose(const Context& ui) noexcept;

/// Returns true when the active window host supports revealing files/folders in the native desktop file manager.
[[nodiscard]] bool SupportsFileManagerReveal(const Context& ui) noexcept;

/// Opens the native desktop file manager (Explorer / Finder / desktop file manager) and highlights `path`
/// when `selectItem` is true, or opens folder `path` directly when `selectItem` is false.
bool RevealInFileManager(Context& ui, keel::StringRef path, bool selectItem = true);

/// Normalizes `path` and converts path separators to the platform native separator (`\` on Windows, `/` elsewhere).
[[nodiscard]] keel::String FormatNativePath(keel::StringRef path);

/// Computes a platform-native relative path from `baseDir` to `targetPath` (using `..` as needed).
/// Falls back to `FormatNativePath(targetPath)` when `baseDir` is empty or on a different Windows drive root.
[[nodiscard]] keel::String ComputeRelativeNativePath(keel::StringRef baseDir, keel::StringRef targetPath);

/// Normalizes `rawPath`, expanding a leading `~` (`"~"` or `"~/..."` / `"~\..."`) to `homeOverride` (or `keel::fs_home_dir()`).
[[nodiscard]] keel::String NormalizePathOrExpandTilde(keel::StringRef rawPath, keel::StringRef homeOverride = {});

/// Returns true when `candidatePath` is equal to or nested inside `rootBoundary` (or when `rootBoundary` is empty).
[[nodiscard]] bool IsPathWithinBoundary(keel::StringRef candidatePath, keel::StringRef rootBoundary);

/// Normalizes `candidatePath` (expanding `~`) and clamps it to `rootBoundary` when `rootBoundary` is non-empty.
[[nodiscard]] keel::String ClampPathToBoundary(keel::StringRef candidatePath, keel::StringRef rootBoundary);

/// Returns true when the active host bridges a sandboxed virtual filesystem (e.g. WebAssembly) with host OS import/download.
[[nodiscard]] bool SupportsVirtualFileTransfer(const Context& ui) noexcept;

/// Opens the host OS file chooser (e.g. browser `<input type="file">`), writes selected files into `destDir` in VFS, and invokes `onDone`.
void ImportVirtualFilesAsync(
    Context& ui,
    keel::StringRef destDir,
    keel::ArrayRef<FileDialogFilter> filters,
    bool allowMultiple,
    keel::Function<void(FileDialogResult)> onDone
);

/// Triggers a host download (e.g. browser file download) for `vfsPath` using `suggestedName` (or `path_basename(vfsPath)` when empty).
bool DownloadVirtualFileToHost(const Context& ui, keel::StringRef vfsPath, keel::StringRef suggestedName = {});

/// Schedules an asynchronous flush of the virtual filesystem to persistent storage (e.g. IndexedDB / IDBFS); no-op on native OS disks.
void SyncVirtualFilesystem(const Context& ui) noexcept;

} // namespace guikit
