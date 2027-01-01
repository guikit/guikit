#include "guikit/fields/path_address_bar.hpp"

#include "guikit/actions/button.hpp"
#include "guikit/backend/system_dialogs.hpp"
#include "guikit/overlays/toast.hpp"
#include "keel/algo.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/utf8.h"

namespace guikit {

namespace {

[[nodiscard]] keel::String FormatNativeDisplayPath(keel::StringRef normalizedPath) {
    keel::String out = keel::String::from(normalizedPath);
    constexpr char kNativeSep = keel::fs_native_sep();
    if constexpr (kNativeSep != '/') {
        for (keel::usize i = 0u; i < out.size(); ++i) {
            if (out[i] == '/') {
                out[i] = kNativeSep;
            }
        }
    }
    return out;
}

[[nodiscard]] bool IsAsciiDrivePrefix(keel::StringRef p) noexcept {
    if (p.size() < 2u || p[1u] != ':') {
        return false;
    }
    const char c = p[0u];
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

void SplitNormalizedPathSegments(
    keel::StringRef normalized,
    keel::Array<keel::String>& outLabels,
    keel::Array<keel::String>& outPaths
) {
    outLabels.clear();
    outPaths.clear();
    if (normalized.empty()) {
        return;
    }

    keel::usize pos = 0u;
    keel::String accum;

    if (normalized.size() >= 2u && normalized[0u] == '/' && normalized[1u] == '/') {
        pos = 2u;
        const keel::usize s1 = normalized.find('/', pos);
        if (s1 == keel::StringRef::npos) {
            outLabels.push_back(keel::String::from(normalized));
            outPaths.push_back(keel::String::from(normalized));
            return;
        }
        const keel::usize s2 = normalized.find('/', s1 + 1u);
        const keel::usize rootEnd = (s2 == keel::StringRef::npos) ? normalized.size() : s2;
        accum = keel::String::from(normalized.substr(0u, rootEnd));
        outLabels.push_back(accum.clone());
        outPaths.push_back(accum.clone());
        pos = (s2 == keel::StringRef::npos) ? normalized.size() : (s2 + 1u);
    } else if (IsAsciiDrivePrefix(normalized)) {
        outLabels.push_back(keel::String::from(normalized.substr(0u, 2u)));
        accum = keel::String::from(normalized.substr(0u, 2u));
        accum.push_back('/');
        outPaths.push_back(accum.clone());
        pos = 2u;
        while (pos < normalized.size() && normalized[pos] == '/') {
            ++pos;
        }
    } else if (normalized[0u] == '/') {
        outLabels.push_back(keel::String::from("/"));
        accum = keel::String::from("/");
        outPaths.push_back(accum.clone());
        pos = 1u;
        while (pos < normalized.size() && normalized[pos] == '/') {
            ++pos;
        }
    }

    while (pos < normalized.size()) {
        const keel::usize slash = normalized.find('/', pos);
        const keel::usize end = (slash == keel::StringRef::npos) ? normalized.size() : slash;
        if (end > pos) {
            const keel::StringRef part = normalized.substr(pos, end - pos);
            if (!accum.empty() && accum.back() != '/') {
                accum.push_back('/');
            }
            accum.append(part);
            outLabels.push_back(keel::String::from(part));
            outPaths.push_back(accum.clone());
        }
        if (slash == keel::StringRef::npos) {
            break;
        }
        pos = slash + 1u;
    }
}

[[nodiscard]] keel::StringRef TrimAsciiWhitespacePathBar(keel::StringRef s) noexcept {
    keel::usize lo = 0u;
    keel::usize hi = s.size();
    while (lo < hi && (s[lo] == ' ' || s[lo] == '\t' || s[lo] == '\r' || s[lo] == '\n')) {
        ++lo;
    }
    while (hi > lo && (s[hi - 1u] == ' ' || s[hi - 1u] == '\t' || s[hi - 1u] == '\r' || s[hi - 1u] == '\n')) {
        --hi;
    }
    return s.substr(lo, hi - lo);
}

[[nodiscard]] bool PathBarAsciiLessIgnoreCase(keel::StringRef a, keel::StringRef b) noexcept {
    return keel::ascii_compare_ignore_case(a, b) < 0;
}

[[nodiscard]] bool PathBarAsciiStartsWithIgnoreCase(keel::StringRef haystack, keel::StringRef needle) noexcept {
    if (needle.size() > haystack.size()) {
        return false;
    }
    return keel::ascii_equals_ignore_case(haystack.substr(0u, needle.size()), needle);
}

[[nodiscard]] bool PathBarAsciiContainsIgnoreCase(keel::StringRef haystack, keel::StringRef needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > haystack.size()) {
        return false;
    }
    const keel::usize limit = haystack.size() - needle.size();
    for (keel::usize i = 0u; i <= limit; ++i) {
        if (keel::ascii_equals_ignore_case(haystack.substr(i, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

} // namespace

keel::String PathAddressBar::FormatDisplayPath(keel::StringRef normalizedPath) {
    return FormatNativeDisplayPath(normalizedPath);
}

void PathAddressBar::SetRootBoundary(keel::StringRef rootBoundary) {
    const keel::String norm = rootBoundary.empty() ? keel::String{} : NormalizePathOrExpandTilde(rootBoundary);
    if (norm == m_rootBoundary) {
        return;
    }
    m_rootBoundary = norm.clone();
    m_completeCacheDir.clear();
    m_completeCacheEntries.clear();
    if (!m_rootBoundary.empty()) {
        const keel::ArrayRef<keel::String> rec = m_history.Recent();
        keel::Array<keel::String> filtered;
        filtered.reserve(rec.size());
        for (keel::usize i = 0u; i < rec.size(); ++i) {
            if (IsPathWithinBoundary(rec[i].as_ref(), m_rootBoundary.as_ref())) {
                filtered.push_back(rec[i].clone());
            }
        }
        if (filtered.size() != rec.size()) {
            m_history.SetRecent(filtered.as_ref());
        }
    }
    if (!m_rootPath.empty()) {
        RebuildSegments();
    }
}

void PathAddressBar::SetRecentDirectories(keel::ArrayRef<keel::String> dirs) {
    if (m_rootBoundary.empty()) {
        m_history.SetRecent(dirs);
        return;
    }
    keel::Array<keel::String> filtered;
    filtered.reserve(dirs.size());
    for (keel::usize i = 0u; i < dirs.size(); ++i) {
        keel::String norm = NormalizePathOrExpandTilde(dirs[i].as_ref(), m_rootBoundary.as_ref());
        if (!norm.empty() && IsPathWithinBoundary(norm.as_ref(), m_rootBoundary.as_ref())) {
            filtered.push_back(keel::move(norm));
        }
    }
    m_history.SetRecent(filtered.as_ref());
}

void PathAddressBar::RecordRecentDirectory(keel::StringRef dir) {
    if (!dir.empty()) {
        keel::String norm = NormalizePathOrExpandTilde(dir, m_rootBoundary.as_ref());
        if (!norm.empty() && IsPathWithinBoundary(norm.as_ref(), m_rootBoundary.as_ref())) {
            m_history.RecordRecent(norm.as_ref());
        }
    }
}

void PathAddressBar::PopulateCompletions(keel::StringRef query, keel::Array<AddressBarEntry>& out) {
    const keel::StringRef trimmed = TrimAsciiWhitespacePathBar(query);
    if (trimmed.empty() && m_rootPath.empty()) {
        return;
    }

    keel::usize lastSep = keel::StringRef::npos;
    for (keel::usize i = trimmed.size(); i > 0u; --i) {
        const char c = trimmed[i - 1u];
        if (c == '/' || c == '\\') {
            lastSep = i - 1u;
            break;
        }
    }

    keel::String parentDir;
    keel::StringRef prefix{};
    if (lastSep != keel::StringRef::npos) {
        const keel::StringRef rawParent = trimmed.substr(0u, lastSep + 1u);
        prefix = trimmed.substr(lastSep + 1u);
        parentDir = (rawParent[0u] == '~' || keel::path_is_absolute(rawParent))
            ? NormalizePathOrExpandTilde(rawParent, m_rootBoundary.as_ref())
            : (m_rootPath.empty()
                ? keel::path_normalize(rawParent)
                : keel::path_normalize(keel::path_join_buf(m_rootPath.as_ref(), rawParent).as_ref()));
    } else if (trimmed == "~") {
        parentDir = NormalizePathOrExpandTilde("~", m_rootBoundary.as_ref());
        prefix = {};
    } else {
        parentDir = m_rootPath.clone();
        prefix = trimmed;
    }

    if (!m_rootBoundary.empty() && !parentDir.empty() &&
        !IsPathWithinBoundary(parentDir.as_ref(), m_rootBoundary.as_ref())) {
        return;
    }

    const bool allowHidden = m_showHiddenFiles || (!prefix.empty() && prefix[0u] == '.');
    if (!parentDir.empty() && m_completeCacheDir != parentDir) {
        m_completeCacheDir = parentDir.clone();
        m_completeCacheEntries.clear();
        if (keel::fs_is_dir(parentDir.as_ref())) {
            keel::discard(keel::fs_read_dir(parentDir.as_ref(), [&](const keel::DirEntry& e) {
                if (!e.is_dir) {
                    return true;
                }
                m_completeCacheEntries.push_back(CachedDirEntry{
                    .name = keel::String::from(e.name),
                    .normalizedPath = keel::path_normalize(e.full_path)
                });
                return m_completeCacheEntries.size() < 512u;
            }));
            keel::sort(
                m_completeCacheEntries.begin(),
                m_completeCacheEntries.end(),
                [](const CachedDirEntry& a, const CachedDirEntry& b) {
                    return PathBarAsciiLessIgnoreCase(a.name.as_ref(), b.name.as_ref());
                }
            );
        }
    }

    constexpr keel::usize kMaxSuggestions = 32u;
    auto pushDir = [&](const CachedDirEntry& entry) {
        if (out.size() >= kMaxSuggestions) {
            return;
        }
        if (!allowHidden && !entry.name.empty() && entry.name[0u] == '.') {
            return;
        }
        keel::String native = FormatNativeDisplayPath(entry.normalizedPath.as_ref());
        keel::String tabVal = native.clone();
        if (!tabVal.empty() && tabVal.back() != '/' && tabVal.back() != '\\') {
            tabVal.push_back(keel::fs_native_sep());
        }
        out.push_back(AddressBarEntry{
            .text = native.clone(),
            .value = keel::move(native),
            .tabValue = keel::move(tabVal),
            .icon = Icon::Folder()
        });
    };

    for (keel::usize i = 0u; i < m_completeCacheEntries.size() && out.size() < kMaxSuggestions; ++i) {
        if (prefix.empty() || PathBarAsciiStartsWithIgnoreCase(m_completeCacheEntries[i].name.as_ref(), prefix)) {
            pushDir(m_completeCacheEntries[i]);
        }
    }
    if (!prefix.empty()) {
        for (keel::usize i = 0u; i < m_completeCacheEntries.size() && out.size() < kMaxSuggestions; ++i) {
            const keel::StringRef name = m_completeCacheEntries[i].name.as_ref();
            if (!PathBarAsciiStartsWithIgnoreCase(name, prefix) && PathBarAsciiContainsIgnoreCase(name, prefix)) {
                pushDir(m_completeCacheEntries[i]);
            }
        }
    }
    if (!trimmed.empty() && out.size() < kMaxSuggestions) {
        const keel::ArrayRef<keel::String> recent = m_history.Recent();
        for (keel::usize i = 0u; i < recent.size() && out.size() < kMaxSuggestions; ++i) {
            keel::String recNative = FormatNativeDisplayPath(recent[i].as_ref());
            if (!PathBarAsciiContainsIgnoreCase(recNative.as_ref(), trimmed)) {
                continue;
            }
            bool dup = false;
            for (keel::usize j = 0u; j < out.size(); ++j) {
                if (keel::ascii_equals_ignore_case(out[j].value.as_ref(), recNative.as_ref())) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                keel::String tabVal = recNative.clone();
                if (!tabVal.empty() && tabVal.back() != '/' && tabVal.back() != '\\') {
                    tabVal.push_back(keel::fs_native_sep());
                }
                out.push_back(AddressBarEntry{
                    .text = recNative.clone(),
                    .value = keel::move(recNative),
                    .tabValue = keel::move(tabVal),
                    .suffix = keel::String::from("Recent"),
                    .icon = Icon::Folder()
                });
            }
        }
    }
}

void PathAddressBar::RebuildSegments() {
    SplitNormalizedPathSegments(m_rootPath.as_ref(), m_segmentLabels, m_segmentPaths);
    m_hasChildDirs = false;
    if (!m_rootPath.empty()) {
        keel::discard(keel::fs_read_dir(m_rootPath.as_ref(), [&](const keel::DirEntry& e) {
            if (e.is_dir && (m_showHiddenFiles || e.name.empty() || e.name[0u] != '.')) {
                m_hasChildDirs = true;
                return false;
            }
            return true;
        }));
    }
}

void PathAddressBar::SyncToDir(keel::StringRef currentDir) {
    keel::String norm = currentDir.empty()
        ? keel::String{}
        : NormalizePathOrExpandTilde(currentDir, m_rootBoundary.as_ref());
    if (norm.empty()) {
        if (!m_rootBoundary.empty()) {
            norm = m_rootBoundary.clone();
        } else if (auto cur = keel::fs_current_dir(); cur.is_ok()) {
            norm = keel::path_normalize(cur.value().as_ref());
        }
    } else if (!m_rootBoundary.empty() && !IsPathWithinBoundary(norm.as_ref(), m_rootBoundary.as_ref())) {
        norm = m_rootBoundary.clone();
    }
    if (norm == m_rootPath && !m_segmentLabels.empty()) {
        return;
    }
    const bool pathChanged = (norm != m_rootPath);
    m_rootPath = norm.clone();
    if (!m_rootPath.empty()) {
        m_history.Visit(m_rootPath.as_ref());
    }
    if (pathChanged || m_segmentLabels.empty()) {
        RebuildSegments();
    }
    if (pathChanged || m_pathInput.empty()) {
        m_pathInput = FormatNativeDisplayPath(m_rootPath.as_ref());
    }
}

void PathAddressBar::SelectDirectory(
    Context& ui,
    keel::StringRef dir,
    DirectorySelectedCallback onDirectorySelected,
    bool validateExists,
    bool updateInputText
) {
    if (dir.empty()) {
        return;
    }
    const keel::String norm = NormalizePathOrExpandTilde(dir, m_rootBoundary.as_ref());
    if (!m_rootBoundary.empty() && !IsPathWithinBoundary(norm.as_ref(), m_rootBoundary.as_ref())) {
        keel::discard(m_history.RemoveRecent(norm.as_ref()));
        m_pathInput = FormatNativeDisplayPath(m_rootPath.as_ref());
        const keel::String msg = keel::format(
            "Folder must stay within '{}'.",
            FormatNativeDisplayPath(m_rootBoundary.as_ref())
        );
        keel::discard(ShowToast(ui, {
            .title = "Cannot Open Folder",
            .message = ui.AllocString(msg.as_ref()),
            .variant = UiVariant::Warning,
            .duration = 3.5f
        }));
        ui.RequestRepaint(2);
        return;
    }
    if (validateExists && !keel::fs_is_dir(norm.as_ref())) {
        keel::discard(m_history.RemoveRecent(norm.as_ref()));
        m_pathInput = FormatNativeDisplayPath(m_rootPath.as_ref());
        const keel::String msg = keel::format("Folder '{}' does not exist.", FormatNativeDisplayPath(norm.as_ref()));
        keel::discard(ShowToast(ui, {
            .title = "Cannot Open Folder",
            .message = ui.AllocString(msg.as_ref()),
            .variant = UiVariant::Danger,
            .duration = 4.0f
        }));
        ui.RequestRepaint(2);
        return;
    }
    if (updateInputText) {
        m_pathInput = FormatNativeDisplayPath(norm.as_ref());
    }
    if (onDirectorySelected) {
        onDirectorySelected(norm.as_ref());
    }
}

void PathAddressBar::PromptAndSelectDirectory(
    Context& ui,
    keel::StringRef currentDir,
    keel::Optional<MainWindow&> window,
    DirectorySelectedCallback onDirectorySelected,
    BrowseVirtualCallback onOpenVirtualPicker,
    keel::StringRef dialogTitle
) {
    SyncToDir(currentDir);

    const auto& host = ui.GetWindowHostService();
    const bool supportsNative = host.supportsFileDialogs
        ? host.supportsFileDialogs()
        : (window.has_value() && !host.showFileDialog);

    auto openVirtual = [&]() {
        if (onOpenVirtualPicker) {
            onOpenVirtualPicker(m_rootPath.as_ref());
        } else {
            m_ownedPicker.Open(m_rootPath.as_ref(), {
                .title = dialogTitle,
                .rootBoundary = m_rootBoundary.as_ref(),
                .showHiddenFiles = m_showHiddenFiles
            });
        }
    };

    if (supportsNative) {
        FileDialogOptions fopts;
        fopts.kind = FileDialogKind::SelectFolder;
        fopts.title = dialogTitle;
        fopts.defaultPath = m_rootPath.as_ref();
        const FileDialogResult res = host.showFileDialog
            ? ShowSelectFolderDialog(ui, fopts)
            : (window.has_value() ? window->ShowFileDialog(fopts) : FileDialogResult{});
        if (res.supported) {
            if (res.accepted && !res.paths.empty()) {
                SelectDirectory(ui, res.paths[0u].as_ref(), keel::move(onDirectorySelected), true, false);
            }
        } else {
            openVirtual();
        }
    } else {
        openVirtual();
    }
}

void PathAddressBar::Render(
    Context& ui,
    keel::StringRef currentDir,
    keel::Optional<MainWindow&> window,
    const PathAddressBarOptions& opts,
    DirectorySelectedCallback onDirectorySelected,
    BrowseVirtualCallback onOpenVirtualPicker
) {
    if (!opts.rootBoundary.empty() || !m_rootBoundary.empty()) {
        SetRootBoundary(opts.rootBoundary);
    }
    if (m_showHiddenFiles != opts.showHiddenFiles) {
        m_showHiddenFiles = opts.showHiddenFiles;
        RebuildSegments();
    }
    SyncToDir(currentDir);

    const auto& host = ui.GetWindowHostService();
    const bool supportsNative = host.supportsFileDialogs
        ? host.supportsFileDialogs()
        : (window.has_value() && !host.showFileDialog);

    const keel::StringRef parentDir = m_rootPath.empty()
        ? keel::StringRef{}
        : keel::path_dirname(m_rootPath.as_ref());
    const bool canGoUp = !parentDir.empty() &&
                         parentDir != m_rootPath.as_ref() &&
                         IsPathWithinBoundary(parentDir, m_rootBoundary.as_ref());

    keel::String pendingDir{};
    bool fromHistoryStep = false;

    if (opts.showNavigationButtons) {
        const Response backRes = Button(ui, {
            .icon = Icon::ArrowLeft(),
            .square = true,
            .tooltip = "Back",
            .disabled = !m_history.CanGoBack(),
            .size = opts.size,
            .style = ButtonStyle::Ghost
        });
        m_backBtnId = backRes.id;
        if (backRes) {
            const keel::StringRef back = m_history.GoBack();
            if (!back.empty()) {
                pendingDir = keel::String::from(back);
                fromHistoryStep = true;
            }
        }

        const Response fwdRes = Button(ui, {
            .icon = Icon::ArrowRight(),
            .square = true,
            .tooltip = "Forward",
            .disabled = !m_history.CanGoForward(),
            .size = opts.size,
            .style = ButtonStyle::Ghost
        });
        m_forwardBtnId = fwdRes.id;
        if (fwdRes) {
            const keel::StringRef fwd = m_history.GoForward();
            if (!fwd.empty()) {
                pendingDir = keel::String::from(fwd);
                fromHistoryStep = true;
            }
        }

        const Response upRes = Button(ui, {
            .icon = Icon::ArrowUp(),
            .square = true,
            .tooltip = "Parent folder",
            .disabled = !canGoUp,
            .size = opts.size,
            .style = ButtonStyle::Ghost
        });
        m_upBtnId = upRes.id;
        if (upRes) {
            pendingDir = keel::String::from(parentDir);
        }
    } else {
        m_backBtnId = Id::Null();
        m_forwardBtnId = Id::Null();
        m_upBtnId = Id::Null();
    }

    keel::Array<AddressBarSegment> segViews;
    segViews.reserve(m_segmentLabels.size());
    for (keel::usize i = 0u; i < m_segmentLabels.size(); ++i) {
        const bool outOfBoundary = !m_rootBoundary.empty() &&
            (i >= m_segmentPaths.size() ||
             !IsPathWithinBoundary(m_segmentPaths[i].as_ref(), m_rootBoundary.as_ref()));
        segViews.push_back(AddressBarSegment{
            .text = m_segmentLabels[i].as_ref(),
            .disabled = outOfBoundary
        });
    }

    const keel::ArrayRef<keel::String> recentNorm = m_history.Recent();
    keel::Array<keel::String> histDisplay;
    keel::Array<AddressBarHistoryItem> histViews;
    histDisplay.reserve(recentNorm.size());
    histViews.reserve(recentNorm.size());
    for (keel::usize i = 0u; i < recentNorm.size(); ++i) {
        histDisplay.push_back(FormatNativeDisplayPath(recentNorm[i].as_ref()));
    }
    for (keel::usize i = 0u; i < histDisplay.size(); ++i) {
        histViews.push_back(AddressBarHistoryItem{
            .text = histDisplay[i].as_ref(),
            .icon = Icon::Folder()
        });
    }

    const AddressBarResult bar = AddressBar(
        ui,
        m_pathInput,
        segViews.as_ref(),
        histViews.as_ref(),
        AddressBarCallbacks{
            .onChildren = [this](keel::usize segIdx, keel::Array<AddressBarEntry>& out) {
                if (segIdx >= m_segmentPaths.size()) {
                    return;
                }
                const keel::StringRef dirPath = m_segmentPaths[segIdx].as_ref();
                const keel::StringRef activeChild = (segIdx + 1u < m_segmentLabels.size())
                    ? m_segmentLabels[segIdx + 1u].as_ref()
                    : keel::StringRef{};

                keel::Array<AddressBarEntry> dirs;
                keel::discard(keel::fs_read_dir(dirPath, [&](const keel::DirEntry& e) {
                    if (!e.is_dir) {
                        return true;
                    }
                    const bool isActiveChild = !activeChild.empty() &&
                        keel::ascii_equals_ignore_case(e.name, activeChild);
                    if (!m_showHiddenFiles && !isActiveChild && !e.name.empty() && e.name[0u] == '.') {
                        return true;
                    }
                    dirs.push_back(AddressBarEntry{
                        .text = keel::String::from(e.name),
                        .value = keel::path_normalize(e.full_path),
                        .icon = Icon::Folder(),
                        .active = isActiveChild
                    });
                    return dirs.size() < 512u;
                }));
                keel::sort(dirs.begin(), dirs.end(), [](const AddressBarEntry& a, const AddressBarEntry& b) {
                    return PathBarAsciiLessIgnoreCase(a.text.as_ref(), b.text.as_ref());
                });
                out.reserve(dirs.size());
                for (keel::usize i = 0u; i < dirs.size(); ++i) {
                    out.push_back(keel::move(dirs[i]));
                }
            },
            .onComplete = [this](keel::StringRef query, keel::Array<AddressBarEntry>& out) {
                PopulateCompletions(query, out);
            }
        },
        {
            .leadingIcon = Icon::Folder(),
            .placeholder = opts.placeholder,
            .editable = true,
            .showTrailingSeparator = m_hasChildDirs,
            .size = opts.size,
            .width = opts.width
        }
    );

    if (!bar.isEditing && !m_completeCacheDir.empty()) {
        m_completeCacheDir.clear();
        m_completeCacheEntries.clear();
    }

    if (bar.clickedSegment.has_value() && *bar.clickedSegment < m_segmentPaths.size()) {
        pendingDir = m_segmentPaths[*bar.clickedSegment].clone();
    } else if (bar.childSegment.has_value() && !bar.selectedChildValue.empty()) {
        pendingDir = keel::path_normalize(bar.selectedChildValue);
    } else if (bar.selectedHistory.has_value() && *bar.selectedHistory < recentNorm.size()) {
        pendingDir = recentNorm[*bar.selectedHistory].clone();
    } else if (bar.submittedText) {
        const keel::StringRef trimmed = TrimAsciiWhitespacePathBar(m_pathInput.as_ref());
        if (!trimmed.empty()) {
            pendingDir = (trimmed[0u] == '~' || keel::path_is_absolute(trimmed))
                ? NormalizePathOrExpandTilde(trimmed, m_rootBoundary.as_ref())
                : (m_rootPath.empty()
                    ? keel::path_normalize(trimmed)
                    : keel::path_normalize(keel::path_join_buf(m_rootPath.as_ref(), trimmed).as_ref()));
            fromHistoryStep = true;
        } else {
            m_pathInput = FormatNativeDisplayPath(m_rootPath.as_ref());
        }
    }

    const bool useOwnedPicker = !onOpenVirtualPicker;
    if (opts.showBrowseButton) {
        const Response browseRes = Button(ui, {
            .icon = Icon::Folder(),
            .square = true,
            .tooltip = supportsNative ? opts.browseTooltip : opts.virtualBrowseTooltip,
            .size = opts.size,
            .style = ButtonStyle::Ghost
        });
        m_browseBtnId = browseRes.id;
        if (browseRes) {
            PromptAndSelectDirectory(
                ui,
                m_rootPath.as_ref(),
                window,
                [&onDirectorySelected](keel::StringRef newDir) {
                    if (onDirectorySelected) {
                        onDirectorySelected(newDir);
                    }
                },
                keel::move(onOpenVirtualPicker),
                opts.dialogTitle
            );
        }
    } else {
        m_browseBtnId = Id::Null();
    }

    if (!pendingDir.empty()) {
        SelectDirectory(
            ui,
            pendingDir.as_ref(),
            [&onDirectorySelected](keel::StringRef newDir) {
                if (onDirectorySelected) {
                    onDirectorySelected(newDir);
                }
            },
            opts.validateExists,
            fromHistoryStep
        );
    }

    if (useOwnedPicker) {
        m_ownedPicker.Render(ui, [this, &ui, &onDirectorySelected, validate = opts.validateExists](keel::StringRef picked) {
            SelectDirectory(
                ui,
                picked,
                [&onDirectorySelected](keel::StringRef newDir) {
                    if (onDirectorySelected) {
                        onDirectorySelected(newDir);
                    }
                },
                validate,
                false
            );
        });
    }
}

} // namespace guikit
