#include "guikit/overlays/file_picker_modal.hpp"

#include "guikit/actions/button.hpp"
#include "guikit/controls/checkbox.hpp"
#include "guikit/display/empty_state.hpp"
#include "guikit/display/text.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/fields/select.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/overlays/modal.hpp"
#include "guikit/surfaces/card.hpp"
#include "guikit/surfaces/header_bar.hpp"
#include "keel/algo.h"
#include "keel/format.h"
#include "keel/fs.h"

namespace guikit {

namespace {

[[nodiscard]] keel::StringRef TrimPickerWhitespace(keel::StringRef s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s = s.substr(1u);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s = s.substr(0u, s.size() - 1u);
    }
    return s;
}

[[nodiscard]] bool WildcardMatchIgnoreCase(keel::StringRef pat, keel::StringRef str) noexcept {
    keel::usize pi = 0u;
    keel::usize si = 0u;
    keel::usize starIdx = keel::kInvalidIndex;
    keel::usize matchIdx = 0u;

    while (si < str.size()) {
        if (pi < pat.size() && (pat[pi] == '?' || keel::to_ascii_lower(pat[pi]) == keel::to_ascii_lower(str[si]))) {
            ++pi;
            ++si;
        } else if (pi < pat.size() && pat[pi] == '*') {
            starIdx = pi++;
            matchIdx = si;
        } else if (starIdx != keel::kInvalidIndex) {
            pi = starIdx + 1u;
            si = ++matchIdx;
        } else {
            return false;
        }
    }
    while (pi < pat.size() && pat[pi] == '*') {
        ++pi;
    }
    return pi == pat.size();
}

[[nodiscard]] bool MatchesFilterPatternList(keel::StringRef patternList, keel::StringRef fileName) noexcept {
    const keel::StringRef trimmed = TrimPickerWhitespace(patternList);
    if (trimmed.empty() || trimmed == "*" || trimmed == "*.*") {
        return true;
    }
    keel::usize pos = 0u;
    while (pos < trimmed.size()) {
        keel::usize end = pos;
        while (end < trimmed.size() && trimmed[end] != ';' && trimmed[end] != ',') {
            ++end;
        }
        const keel::StringRef tok = TrimPickerWhitespace(trimmed.substr(pos, end - pos));
        if (!tok.empty()) {
            if (tok == "*" || tok == "*.*" || WildcardMatchIgnoreCase(tok, fileName)) {
                return true;
            }
        }
        pos = end + 1u;
    }
    return false;
}

[[nodiscard]] keel::StringRef ExtractPrimaryExtension(keel::StringRef patternList) noexcept {
    const keel::StringRef trimmed = TrimPickerWhitespace(patternList);
    keel::usize pos = 0u;
    while (pos < trimmed.size()) {
        keel::usize end = pos;
        while (end < trimmed.size() && trimmed[end] != ';' && trimmed[end] != ',') {
            ++end;
        }
        const keel::StringRef tok = TrimPickerWhitespace(trimmed.substr(pos, end - pos));
        if (tok.starts_with("*.")) {
            const keel::StringRef ext = tok.substr(1u); // includes leading '.'
            if (ext.size() >= 2u && ext.find('*') == keel::kInvalidIndex && ext.find('?') == keel::kInvalidIndex) {
                return ext;
            }
        }
        pos = end + 1u;
    }
    return {};
}

[[nodiscard]] keel::StringRef FormatPickerSize(keel::u64 bytes, Context& ui) {
    if (bytes < 1024ULL) {
        return ui.Format("{} B", bytes);
    }
    if (bytes < 1024ULL * 1024ULL) {
        return ui.Format("{:.1f} KB", keel::as<keel::f64>(bytes) / 1024.0);
    }
    return ui.Format("{:.1f} MB", keel::as<keel::f64>(bytes) / (1024.0 * 1024.0));
}

[[nodiscard]] keel::String ResolveInitialDirectory(keel::StringRef defaultPath, keel::StringRef rootBoundary) {
    if (!defaultPath.empty()) {
        keel::String norm = NormalizePathOrExpandTilde(defaultPath, rootBoundary);
        if (keel::fs_is_dir(norm.as_ref()) && IsPathWithinBoundary(norm.as_ref(), rootBoundary)) {
            return norm;
        }
        const keel::StringRef parent = keel::path_dirname(norm.as_ref());
        if (!parent.empty() && keel::fs_is_dir(parent) && IsPathWithinBoundary(parent, rootBoundary)) {
            return keel::path_normalize(parent);
        }
    }
    if (!rootBoundary.empty()) {
        keel::String proj = keel::path_normalize(keel::path_join(rootBoundary, "projects").as_ref());
        if (keel::fs_is_dir(proj.as_ref())) {
            return proj;
        }
        if (keel::fs_is_dir(rootBoundary)) {
            return keel::path_normalize(rootBoundary);
        }
    }
    if (keel::fs_is_dir("/examples") && IsPathWithinBoundary("/examples", rootBoundary)) {
        return keel::String::from("/examples");
    }
    if (auto homeRes = keel::fs_home_dir(); homeRes.is_ok() && !homeRes.value().empty()) {
        keel::String homeNorm = keel::path_normalize(homeRes.value().as_ref());
        keel::String proj = keel::path_normalize(keel::path_join(homeNorm.as_ref(), "projects").as_ref());
        if (keel::fs_is_dir(proj.as_ref()) && IsPathWithinBoundary(proj.as_ref(), rootBoundary)) {
            return proj;
        }
        if (keel::fs_is_dir(homeNorm.as_ref()) && IsPathWithinBoundary(homeNorm.as_ref(), rootBoundary)) {
            return homeNorm;
        }
    }
    if (auto cwdRes = keel::fs_current_dir(); cwdRes.is_ok() && !cwdRes.value().empty()) {
        keel::String cwdNorm = keel::path_normalize(cwdRes.value().as_ref());
        if (keel::fs_is_dir(cwdNorm.as_ref()) && IsPathWithinBoundary(cwdNorm.as_ref(), rootBoundary)) {
            return cwdNorm;
        }
    }
    return !rootBoundary.empty() ? keel::path_normalize(rootBoundary) : keel::String::from("/");
}

} // namespace

void FilePickerModal::Open(const FileDialogOptions& opts) {
    m_open = true;
    m_kind = opts.kind;
    m_rootBoundary = opts.rootBoundary.empty() ? keel::String{} : NormalizePathOrExpandTilde(opts.rootBoundary);
    m_showHiddenFiles = opts.showHiddenFiles;
    if (!opts.title.empty()) {
        m_title = keel::String::from(opts.title);
    } else {
        switch (opts.kind) {
            case FileDialogKind::SaveFile:     m_title = keel::String::from("Save File"); break;
            case FileDialogKind::SelectFolder: m_title = keel::String::from("Choose Folder"); break;
            case FileDialogKind::OpenFiles:    m_title = keel::String::from("Open Files"); break;
            case FileDialogKind::OpenFile:
            default:                           m_title = keel::String::from("Open File"); break;
        }
    }

    m_filters.clear();
    m_filters.reserve(opts.filters.size());
    for (keel::usize i = 0u; i < opts.filters.size(); ++i) {
        m_filters.push_back(OwnedFilter{
            .name = keel::String::from(opts.filters[i].name),
            .pattern = keel::String::from(opts.filters[i].pattern)
        });
    }
    m_filterIndex = 0;

    m_dir.clear();
    m_pathInput.clear();
    m_entries.clear();
    m_fileNameInput = keel::String::from(opts.defaultName);
    m_selectedEntry.clear();
    m_selectedIsDir = false;
    m_newDirMode = false;
    m_newDirName.clear();
    m_confirmOverwrite = false;
    m_pendingOverwritePath.clear();
    m_downloadToHost = opts.suggestHostDownload;
    m_error.clear();

    const keel::StringRef fallbackRoot = !m_rootBoundary.empty() ? m_rootBoundary.as_ref() : keel::StringRef("/");
    const keel::String startDir = ResolveInitialDirectory(opts.defaultPath, m_rootBoundary.as_ref());
    if (!Navigate(startDir.as_ref()) && startDir.as_ref() != fallbackRoot) {
        keel::discard(Navigate(fallbackRoot));
    }
}

void FilePickerModal::Close() noexcept {
    m_open = false;
    m_confirmOverwrite = false;
    m_pendingOverwritePath.clear();
}

bool FilePickerModal::MatchesActiveFilter(keel::StringRef fileName) const noexcept {
    if (m_filters.empty()) {
        return true;
    }
    const keel::usize idx = keel::as<keel::usize>(
        keel::clamp<keel::i32>(m_filterIndex, 0, keel::as<keel::i32>(m_filters.size()) - 1)
    );
    return MatchesFilterPatternList(m_filters[idx].pattern.as_ref(), fileName);
}

keel::StringRef FilePickerModal::ActiveFilterPrimaryExtension() const noexcept {
    if (m_filters.empty()) {
        return {};
    }
    const keel::usize idx = keel::as<keel::usize>(
        keel::clamp<keel::i32>(m_filterIndex, 0, keel::as<keel::i32>(m_filters.size()) - 1)
    );
    return ExtractPrimaryExtension(m_filters[idx].pattern.as_ref());
}

void FilePickerModal::ReloadEntries() {
    m_entries.clear();
    if (m_dir.empty() || !keel::fs_is_dir(m_dir.as_ref())) {
        return;
    }
    keel::discard(keel::fs_read_dir(m_dir.as_ref(), [&](const keel::DirEntry& ent) -> bool {
        if (ent.name == "." || ent.name == "..") {
            return true;
        }
        if (!m_showHiddenFiles && !ent.name.empty() && ent.name[0u] == '.') {
            return true;
        }
        if (m_kind == FileDialogKind::SelectFolder && !ent.is_dir) {
            return true;
        }
        if (!ent.is_dir && !MatchesActiveFilter(ent.name)) {
            return true;
        }
        keel::u64 sz = 0u;
        if (!ent.is_dir) {
            if (auto st = keel::fs_stat(ent.full_path); st.is_ok()) {
                sz = st.value().size;
            }
        }
        m_entries.push_back(DirListEntry{
            .name = keel::String::from(ent.name),
            .sizeBytes = sz,
            .isDir = ent.is_dir
        });
        return true;
    }));
    keel::sort(m_entries.begin(), m_entries.end(), [](const DirListEntry& a, const DirListEntry& b) {
        if (a.isDir != b.isDir) {
            return a.isDir;
        }
        const keel::i32 ci = keel::ascii_compare_ignore_case(a.name.as_ref(), b.name.as_ref());
        return (ci != 0) ? (ci < 0) : (a.name < b.name);
    });
}

bool FilePickerModal::Navigate(keel::StringRef dirPath) {
    const keel::StringRef trimmed = TrimPickerWhitespace(dirPath);
    if (trimmed.empty()) {
        m_error = keel::String::from("Directory path is empty");
        return false;
    }
    keel::String norm;
    if (trimmed[0u] == '~' || keel::path_is_absolute(trimmed) || m_dir.empty()) {
        norm = NormalizePathOrExpandTilde(trimmed, m_rootBoundary.as_ref());
    } else {
        norm = keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), trimmed).as_ref());
    }
    if (!m_rootBoundary.empty() && !IsPathWithinBoundary(norm.as_ref(), m_rootBoundary.as_ref())) {
        m_error = keel::format("Path must stay within '{}'", m_rootBoundary);
        if (!m_dir.empty()) {
            m_pathInput = m_dir.clone();
        }
        return false;
    }
    if (!keel::fs_is_dir(norm.as_ref())) {
        m_error = keel::String::from("Directory does not exist");
        return false;
    }
    m_dir = norm.clone();
    m_pathInput = norm.clone();
    m_selectedEntry.clear();
    m_selectedIsDir = false;
    m_confirmOverwrite = false;
    m_pendingOverwritePath.clear();
    m_error.clear();
    ReloadEntries();
    return true;
}

keel::String FilePickerModal::ResolveSaveTargetPath() const {
    const keel::StringRef trimmed = TrimPickerWhitespace(m_fileNameInput.as_ref());
    if (trimmed.empty() || m_dir.empty()) {
        return {};
    }
    keel::String name = keel::String::from(trimmed);
    if (keel::path_extension(name.as_ref()).empty()) {
        const keel::StringRef ext = ActiveFilterPrimaryExtension();
        if (!ext.empty()) {
            name.append(ext);
        }
    }
    keel::String resolved;
    if (name[0u] == '~' || keel::path_is_absolute(name.as_ref())) {
        resolved = NormalizePathOrExpandTilde(name.as_ref(), m_rootBoundary.as_ref());
    } else {
        resolved = keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), name.as_ref()).as_ref());
    }
    if (!m_rootBoundary.empty() && !IsPathWithinBoundary(resolved.as_ref(), m_rootBoundary.as_ref())) {
        return {};
    }
    return resolved;
}

void FilePickerModal::Render(Context& ui, ResultCallback onDone) {
    if (!m_open) {
        return;
    }

    keel::String pendingNav{};
    bool emitResult = false;
    FileDialogResult result{};
    result.supported = true;

    const bool isSave = (m_kind == FileDialogKind::SaveFile);
    const bool isFolder = (m_kind == FileDialogKind::SelectFolder);
    const bool allowHostTransfer = isSave && SupportsVirtualFileTransfer(ui);

    if (auto modal = Modal(ui, m_open)) {
        if (auto card = Card(ui, {
            .gap = 0.0f,
            .padding = Padding::All(0.0f),
            .width = 520.0f,
            .surface = SurfaceRole::Window,
            .clipChildren = true
        })) {
            if (auto hb = HeaderBar(ui, {
                .title = m_title.as_ref(),
                .icon = isSave ? Icon::Save() : Icon::Folder(),
                .showWindowTitle = false,
                .showWindowControls = false,
                .bindToWindow = false,
                .allowDrag = false,
                .allowDoubleClickMaximize = false,
                .size = UiSize::Sm
            })) {
                hb.Spacer();
                if (hb.CaptionButton({.kind = WindowControlKind::Close, .tooltip = "Close"})) {
                    m_open = false;
                }
            }

            if (auto body = Column(ui, {.gap = 10.0f, .padding = Padding::All(14.0f), .width = SizeMode::Stretch})) {
                // ── Navigation bar ──────────────────────────────────────────
                if (auto bar = Row(ui, {
                    .gap = 4.0f,
                    .align = Alignment::Center,
                    .width = SizeMode::Stretch
                })) {
                    const keel::StringRef parent = keel::path_dirname(m_dir.as_ref());
                    const bool hasParent = !parent.empty() &&
                                           parent != m_dir.as_ref() &&
                                           IsPathWithinBoundary(parent, m_rootBoundary.as_ref());
                    if (Button(ui, {
                        .icon = Icon::ArrowUp(),
                        .square = true,
                        .tooltip = "Parent folder",
                        .disabled = !hasParent,
                        .size = UiSize::Sm,
                        .style = ButtonStyle::Ghost
                    })) {
                        pendingNav = keel::String::from(parent);
                    }

                    const Response pathRes = InputField(ui, m_pathInput, {
                        .placeholder = "Directory path...",
                        .size = UiSize::Sm,
                        .width = SizeMode::Stretch
                    });
                    if (pathRes.submitted && !m_pathInput.empty()) {
                        pendingNav = m_pathInput.clone();
                    }

                    if (Button(ui, {
                        .icon = Icon::Plus(),
                        .square = true,
                        .tooltip = "New folder",
                        .disabled = m_dir.empty(),
                        .size = UiSize::Sm,
                        .style = m_newDirMode ? ButtonStyle::Soft : ButtonStyle::Ghost,
                        .variant = m_newDirMode ? UiVariant::Primary : UiVariant::Default
                    })) {
                        m_newDirMode = !m_newDirMode;
                        if (m_newDirMode) {
                            m_newDirName = keel::path_suggest_default_name(m_dir.as_ref(), "new_folder", {}, false);
                            m_error.clear();
                        }
                    }
                }

                // ── Inline New Folder row ───────────────────────────────────
                if (m_newDirMode) {
                    const keel::StringRef trimmed = TrimPickerWhitespace(m_newDirName.as_ref());
                    const keel::StringRef valErr = trimmed.empty()
                        ? keel::StringRef{}
                        : keel::path_validate_filename(trimmed);
                    const keel::String target = (!trimmed.empty() && valErr.empty() && !m_dir.empty())
                        ? keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), trimmed).as_ref())
                        : keel::String{};
                    const bool collision = !target.empty() && keel::fs_exists(target.as_ref());
                    const bool canCreate = !trimmed.empty() && valErr.empty() && !collision && !m_dir.empty();

                    if (auto mkRow = Row(ui, {
                        .gap = 4.0f,
                        .align = Alignment::Center,
                        .width = SizeMode::Stretch
                    })) {
                        const Response mkRes = InputField(ui, m_newDirName, {
                            .placeholder = "New folder name...",
                            .selectAllOnFocus = true,
                            .size = UiSize::Sm,
                            .width = SizeMode::Stretch
                        });
                        bool doCreate = mkRes.submitted && canCreate;
                        if (Button(ui, "Create", {
                            .disabled = !canCreate,
                            .size = UiSize::Sm,
                            .variant = UiVariant::Primary
                        })) {
                            doCreate = true;
                        }
                        if (doCreate && canCreate && !target.empty()) {
                            const keel::Error err = keel::fs_create_dir(target.as_ref());
                            if (!err.is_ok()) {
                                m_error = keel::String::from("Failed to create folder");
                            } else {
                                SyncVirtualFilesystem(ui);
                                m_newDirMode = false;
                                m_newDirName.clear();
                                pendingNav = target.clone();
                            }
                        }
                    }
                    if (!trimmed.empty() && !valErr.empty()) {
                        Text(ui, valErr, {.role = TextRole::BodySmall, .variant = UiVariant::Danger});
                    } else if (collision) {
                        Text(ui, ui.Format("'{}' already exists.", trimmed), {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    }
                }

                // ── Directory & file list ───────────────────────────────────
                if (auto list = ScrollArea(ui, {
                    .gap = 2.0f,
                    .padding = Padding::All(4.0f),
                    .width = SizeMode::Stretch,
                    .height = 240.0f,
                    .background = StateColor{ui.GetTheme().palette.inputBackground},
                    .border = Border{.width = 1.0f, .radius = 4.0f, .color = StateColor{ui.GetTheme().palette.border}}
                })) {
                    if (m_entries.empty()) {
                        EmptyState(ui, {
                            .title = isFolder ? "No subfolders" : "Folder is empty",
                            .icon = Icon::Folder()
                        });
                    } else {
                        for (keel::usize i = 0u; i < m_entries.size(); ++i) {
                            const DirListEntry& ent = m_entries[i];
                            const bool isSelected = (m_selectedEntry == ent.name && m_selectedIsDir == ent.isDir);
                            ui.PushId(keel::as<keel::i32>(i));
                            const Response rowRes = Button(ui, {
                                .text = ent.name.as_ref(),
                                .badge = ent.isDir ? keel::StringRef{} : FormatPickerSize(ent.sizeBytes, ui),
                                .icon = ent.isDir ? Icon::Folder() : Icon::Edit(),
                                .align = Alignment::Start,
                                .size = UiSize::Sm,
                                .width = SizeMode::Stretch,
                                .style = isSelected ? ButtonStyle::Soft : ButtonStyle::Ghost,
                                .variant = isSelected ? UiVariant::Primary : UiVariant::Default
                            });
                            if (rowRes.doubleClicked) {
                                if (ent.isDir) {
                                    pendingNav = keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), ent.name.as_ref()).as_ref());
                                } else if (!isFolder && !isSave) {
                                    result.accepted = true;
                                    result.paths.push_back(
                                        keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), ent.name.as_ref()).as_ref())
                                    );
                                    emitResult = true;
                                }
                            } else if (rowRes.clicked) {
                                m_selectedEntry = ent.name.clone();
                                m_selectedIsDir = ent.isDir;
                                m_confirmOverwrite = false;
                                m_pendingOverwritePath.clear();
                                if (ent.isDir && !isFolder) {
                                    pendingNav = keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), ent.name.as_ref()).as_ref());
                                } else if (!ent.isDir && isSave) {
                                    m_fileNameInput = ent.name.clone();
                                }
                            }
                            ui.PopId();
                        }
                    }
                }

                // ── Save filename input & filter selector ───────────────────
                if (isSave) {
                    const Response nameRes = InputField(ui, m_fileNameInput, {
                        .placeholder = "File name...",
                        .selectAllOnFocus = true,
                        .size = UiSize::Sm,
                        .width = SizeMode::Stretch
                    });
                    if (nameRes.submitted) {
                        const keel::String target = ResolveSaveTargetPath();
                        if (target.empty()) {
                            m_error = keel::String::from("Enter a valid file name");
                        } else if (keel::fs_exists(target.as_ref()) && !keel::fs_is_dir(target.as_ref())) {
                            m_confirmOverwrite = true;
                            m_pendingOverwritePath = target.clone();
                        } else {
                            result.accepted = true;
                            result.downloadToHost = m_downloadToHost;
                            result.paths.push_back(target.clone());
                            emitResult = true;
                        }
                    }
                }

                if (allowHostTransfer) {
                    Checkbox(ui, "Download copy to computer", m_downloadToHost);
                }

                // ── Overwrite confirmation ──────────────────────────────────
                if (m_confirmOverwrite && !m_pendingOverwritePath.empty()) {
                    if (auto warn = Card(ui, {
                        .direction = FlexDirection::Row,
                        .gap = 8.0f,
                        .padding = Padding::Symmetric(8.0f, 6.0f),
                        .align = Alignment::Center,
                        .width = SizeMode::Stretch,
                        .background = StateColor{ui.GetTheme().palette.surface},
                        .border = Border{.width = 1.0f, .radius = 4.0f, .color = StateColor{ui.GetTheme().GetSemanticAccent(UiVariant::Warning)}}
                    })) {
                        Text(ui, ui.Format("'{}' already exists. Replace it?", keel::path_basename(m_pendingOverwritePath.as_ref())), {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Warning
                        });
                        Spacer(ui);
                        if (Button(ui, "Replace", {.size = UiSize::Sm, .variant = UiVariant::Danger})) {
                            result.accepted = true;
                            result.downloadToHost = m_downloadToHost;
                            result.paths.push_back(m_pendingOverwritePath.clone());
                            emitResult = true;
                        }
                        if (Button(ui, "Keep", {.size = UiSize::Sm, .style = ButtonStyle::Ghost})) {
                            m_confirmOverwrite = false;
                            m_pendingOverwritePath.clear();
                        }
                    }
                }

                if (!m_error.empty()) {
                    Text(ui, m_error.as_ref(), {.role = TextRole::BodySmall, .variant = UiVariant::Danger});
                }

                // ── Footer actions ──────────────────────────────────────────
                if (auto footer = Row(ui, {
                    .gap = 8.0f,
                    .align = Alignment::Center,
                    .width = SizeMode::Stretch
                })) {
                    if (!m_filters.empty() && !isFolder) {
                        keel::Array<keel::StringRef> filterLabels;
                        filterLabels.reserve(m_filters.size());
                        for (keel::usize i = 0u; i < m_filters.size(); ++i) {
                            filterLabels.push_back(
                                m_filters[i].name.empty() ? m_filters[i].pattern.as_ref() : m_filters[i].name.as_ref()
                            );
                        }
                        const keel::i32 prevFilter = m_filterIndex;
                        Select(ui, m_filterIndex, filterLabels.as_ref(), {.size = UiSize::Sm, .width = 210.0f});
                        if (m_filterIndex != prevFilter) {
                            ReloadEntries();
                        }
                    }

                    Spacer(ui);
                    if (Button(ui, "Cancel", {.size = UiSize::Sm, .style = ButtonStyle::Ghost})) {
                        m_open = false;
                    }

                    bool canConfirm = false;
                    keel::StringRef confirmLabel = "Open";
                    if (isSave) {
                        confirmLabel = "Save";
                        canConfirm = !TrimPickerWhitespace(m_fileNameInput.as_ref()).empty() && !m_dir.empty();
                    } else if (isFolder) {
                        confirmLabel = "Select Folder";
                        canConfirm = !m_dir.empty();
                    } else {
                        confirmLabel = "Open";
                        canConfirm = !m_selectedEntry.empty() && !m_selectedIsDir;
                    }

                    if (Button(ui, confirmLabel, {
                        .disabled = !canConfirm,
                        .size = UiSize::Sm,
                        .variant = UiVariant::Primary
                    })) {
                        if (isSave) {
                            const keel::String target = ResolveSaveTargetPath();
                            if (target.empty()) {
                                m_error = keel::String::from("Enter a valid file name");
                            } else if (keel::fs_exists(target.as_ref()) && !keel::fs_is_dir(target.as_ref())) {
                                m_confirmOverwrite = true;
                                m_pendingOverwritePath = target.clone();
                            } else {
                                result.accepted = true;
                                result.downloadToHost = m_downloadToHost;
                                result.paths.push_back(target.clone());
                                emitResult = true;
                            }
                        } else if (isFolder) {
                            keel::String chosen = (m_selectedIsDir && !m_selectedEntry.empty())
                                ? keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), m_selectedEntry.as_ref()).as_ref())
                                : m_dir.clone();
                            result.accepted = true;
                            result.paths.push_back(keel::move(chosen));
                            emitResult = true;
                        } else {
                            result.accepted = true;
                            result.paths.push_back(
                                keel::path_normalize(keel::path_join_buf(m_dir.as_ref(), m_selectedEntry.as_ref()).as_ref())
                            );
                            emitResult = true;
                        }
                    }
                }
            }
        }
    }

    if (!pendingNav.empty()) {
        keel::discard(Navigate(pendingNav.as_ref()));
        return;
    }

    if (emitResult) {
        Close();
        if (onDone) {
            onDone(keel::move(result));
        }
    } else if (!m_open) {
        Close();
        if (onDone) {
            onDone(FileDialogResult{.accepted = false, .supported = true, .paths = {}});
        }
    }
}

} // namespace guikit
