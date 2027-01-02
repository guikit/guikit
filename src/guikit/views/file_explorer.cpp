#include "guikit/views/file_explorer.hpp"

#include "guikit/actions/button.hpp"
#include "guikit/actions/menu_button.hpp"
#include "guikit/backend/system_dialogs.hpp"
#include "guikit/display/empty_state.hpp"
#include "guikit/display/heading.hpp"
#include "guikit/display/tag.hpp"
#include "guikit/display/text.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/layout/spacer.hpp"
#include "guikit/overlays/modal.hpp"
#include "guikit/surfaces/card.hpp"
#include "guikit/surfaces/header_bar.hpp"
#include "guikit/surfaces/status_bar.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/views/tree_view.hpp"
#include "keel/algo.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/utf8.h"

namespace guikit {

namespace {

using CachedNode = FileExplorer::CachedDirNode;

constexpr keel::u32 kMaxExplorerTreeDepth = 32u;

struct ExplorerPasteItem {
    keel::String sourcePath{};
    keel::String destPath{};
    bool isDir = false;
    bool wasMove = false;
};

struct ExplorerPasteResult {
    bool ok = false;
    bool allNoop = false;
    keel::Array<ExplorerPasteItem> items{};
    keel::String errorMsg{};
};

[[nodiscard]] keel::i32 CompareDeterministicCaseInsensitive(keel::StringRef a, keel::StringRef b) noexcept {
    const keel::i32 ci = keel::ascii_compare_ignore_case(a, b);
    if (ci != 0) {
        return ci;
    }
    if (a != b) {
        return (a < b) ? -1 : 1;
    }
    return 0;
}

[[nodiscard]] bool DefaultIsEditableExtension(keel::StringRef ext) noexcept {
    return ext.empty() ||
           keel::ascii_equals_ignore_case(ext, ".txt") ||
           keel::ascii_equals_ignore_case(ext, ".md") ||
           keel::ascii_equals_ignore_case(ext, ".json") ||
           keel::ascii_equals_ignore_case(ext, ".csv") ||
           keel::ascii_equals_ignore_case(ext, ".xml") ||
           keel::ascii_equals_ignore_case(ext, ".ini") ||
           keel::ascii_equals_ignore_case(ext, ".yaml") ||
           keel::ascii_equals_ignore_case(ext, ".yml");
}

[[nodiscard]] bool IsHiddenEntry(keel::StringRef name) noexcept {
    return !name.empty() && name[0u] == '.';
}

[[nodiscard]] keel::StringRef FormatFileSize(keel::u64 bytes, bool isDir, keel::Arena& arena) {
    if (isDir) {
        return {};
    }
    if (bytes < 1024ULL) {
        return keel::format_arena(arena, "{} B", bytes);
    }
    if (bytes < 1024ULL * 1024ULL) {
        return keel::format_arena(arena, "{:.1f} KB", keel::as<keel::f64>(bytes) / 1024.0);
    }
    if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        return keel::format_arena(arena, "{:.1f} MB", keel::as<keel::f64>(bytes) / (1024.0 * 1024.0));
    }
    return keel::format_arena(arena, "{:.2f} GB", keel::as<keel::f64>(bytes) / (1024.0 * 1024.0 * 1024.0));
}

[[nodiscard]] keel::StringRef FormatMtimeUtc(keel::i64 mtimeNs, keel::Arena& arena) {
    if (mtimeNs <= 0) {
        return "-";
    }
    const keel::i64 totalSec = mtimeNs / 1000000000LL;
    keel::i64 days = totalSec / 86400LL;
    keel::i64 remSec = totalSec % 86400LL;
    if (remSec < 0) {
        remSec += 86400LL;
        --days;
    }

    const keel::i64 z = days + 719468LL;
    const keel::i64 era = ((z >= 0) ? z : (z - 146096LL)) / 146097LL;
    const keel::u64 doe = keel::as<keel::u64>(z - era * 146097LL);
    const keel::u64 yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
    keel::i64 y = keel::as<keel::i64>(yoe) + era * 400LL;
    const keel::u64 doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
    const keel::u64 mp = (5ULL * doy + 2ULL) / 153ULL;
    const keel::u32 d = keel::as<keel::u32>(doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL);
    const keel::u32 m = keel::as<keel::u32>((mp < 10ULL) ? (mp + 3ULL) : (mp - 9ULL));
    if (m <= 2u) {
        ++y;
    }
    const keel::u32 hh = keel::as<keel::u32>(remSec / 3600LL);
    const keel::u32 mm = keel::as<keel::u32>((remSec % 3600LL) / 60LL);
    return keel::format_arena(arena, "{:04}-{:02}-{:02} {:02}:{:02}", y, m, d, hh, mm);
}

[[nodiscard]] keel::StringRef DefaultFileTypeLabel(keel::StringRef name, bool isDir, keel::Arena& arena) {
    if (isDir) {
        return "Folder";
    }
    const keel::StringRef ext = keel::path_extension(name);
    if (ext.empty() || ext == ".") {
        return "File";
    }
    if (keel::ascii_equals_ignore_case(ext, ".csv")) return "CSV";
    if (keel::ascii_equals_ignore_case(ext, ".json")) return "JSON";
    if (keel::ascii_equals_ignore_case(ext, ".md")) return "Markdown";
    if (keel::ascii_equals_ignore_case(ext, ".txt")) return "Text";

    const keel::StringRef raw = (ext[0u] == '.') ? ext.substr(1u) : ext;
    char upperBuf[16]{};
    const keel::usize copyN = keel::utf8_clamp_boundary(raw, 15u);
    for (keel::usize i = 0u; i < copyN; ++i) {
        upperBuf[i] = keel::to_ascii_upper(raw[i]);
    }
    upperBuf[copyN] = '\0';
    return keel::format_arena(arena, "{}", keel::StringRef(upperBuf, copyN));
}

[[nodiscard]] keel::StringRef SortKeyLabel(FileExplorerSortKey key) noexcept {
    switch (key) {
        case FileExplorerSortKey::DateModified: return "Date Modified";
        case FileExplorerSortKey::Type:         return "Type";
        case FileExplorerSortKey::Size:         return "Size";
        case FileExplorerSortKey::Name:
        default:                                return "Name";
    }
}

[[nodiscard]] keel::StringRef GroupModeLabel(FileExplorerGroupMode mode) noexcept {
    switch (mode) {
        case FileExplorerGroupMode::Type: return "Type";
        case FileExplorerGroupMode::Size: return "Size";
        case FileExplorerGroupMode::None:
        default:                          return "None";
    }
}

[[nodiscard]] bool CompareNodes(
    const CachedNode& a,
    const CachedNode& b,
    FileExplorerSortKey sortKey,
    bool sortAsc
) noexcept {
    if (a.isDir != b.isDir) {
        return a.isDir;
    }

    keel::i32 cmp = 0;
    switch (sortKey) {
        case FileExplorerSortKey::DateModified:
            if (a.mtimeNs != b.mtimeNs) {
                cmp = (a.mtimeNs < b.mtimeNs) ? -1 : 1;
            }
            break;
        case FileExplorerSortKey::Type:
            if (!a.isDir) {
                cmp = keel::ascii_compare_ignore_case(
                    keel::path_extension(a.name.as_ref()),
                    keel::path_extension(b.name.as_ref())
                );
            }
            break;
        case FileExplorerSortKey::Size:
            if (!a.isDir && a.sizeBytes != b.sizeBytes) {
                cmp = (a.sizeBytes < b.sizeBytes) ? -1 : 1;
            }
            break;
        case FileExplorerSortKey::Name:
        default:
            break;
    }

    if (cmp == 0) {
        cmp = CompareDeterministicCaseInsensitive(a.name.as_ref(), b.name.as_ref());
    }
    return sortAsc ? (cmp < 0) : (cmp > 0);
}

[[nodiscard]] keel::usize DefaultClassifyTypeBucket(const CachedNode& n) noexcept {
    if (n.isDir) return 0u;
    const keel::StringRef ext = keel::path_extension(n.name.as_ref());
    if (keel::ascii_equals_ignore_case(ext, ".cpp") ||
        keel::ascii_equals_ignore_case(ext, ".hpp") ||
        keel::ascii_equals_ignore_case(ext, ".h") ||
        keel::ascii_equals_ignore_case(ext, ".c") ||
        keel::ascii_equals_ignore_case(ext, ".py") ||
        keel::ascii_equals_ignore_case(ext, ".js") ||
        keel::ascii_equals_ignore_case(ext, ".ts")) {
        return 1u;
    }
    if (keel::ascii_equals_ignore_case(ext, ".csv") ||
        keel::ascii_equals_ignore_case(ext, ".json") ||
        keel::ascii_equals_ignore_case(ext, ".xml") ||
        keel::ascii_equals_ignore_case(ext, ".yaml") ||
        keel::ascii_equals_ignore_case(ext, ".yml")) {
        return 2u;
    }
    if (keel::ascii_equals_ignore_case(ext, ".txt") ||
        keel::ascii_equals_ignore_case(ext, ".md")) {
        return 3u;
    }
    return 4u;
}

[[nodiscard]] keel::usize ClassifyGroupBucket(
    const CachedNode& n,
    FileExplorerGroupMode mode,
    const FileExplorerOptions& opts,
    keel::Arena& arena
) {
    if (mode == FileExplorerGroupMode::Type) {
        if (n.isDir) return 0u;
        if (opts.resolveItemVisual) {
            return opts.resolveItemVisual(n.fullPath.as_ref(), n.name.as_ref(), false, false, arena).typeGroupBucket;
        }
        return DefaultClassifyTypeBucket(n);
    }
    if (mode == FileExplorerGroupMode::Size) {
        if (n.isDir) return 0u;
        if (n.sizeBytes == 0ULL) return 1u;
        if (n.sizeBytes < 100ULL * 1024ULL) return 2u;
        if (n.sizeBytes < 10ULL * 1024ULL * 1024ULL) return 3u;
        return 4u;
    }
    return 0u;
}

[[nodiscard]] keel::StringRef GroupBucketTitle(
    FileExplorerGroupMode mode,
    keel::usize bucket,
    const FileExplorerOptions& opts
) {
    if (mode == FileExplorerGroupMode::Type) {
        if (opts.resolveTypeGroupTitle) {
            const keel::StringRef custom = opts.resolveTypeGroupTitle(bucket);
            if (!custom.empty()) {
                return custom;
            }
        }
        switch (bucket) {
            case 0u: return "Folders";
            case 1u: return "Code & Scripts";
            case 2u: return "Data";
            case 3u: return "Documents & Text";
            default: return "Other Files";
        }
    }
    switch (bucket) {
        case 0u: return "Folders";
        case 1u: return "Empty (0 B)";
        case 2u: return "Small (< 100 KB)";
        case 3u: return "Medium (100 KB - 10 MB)";
        default: return "Large (> 10 MB)";
    }
}

void CollectEntries(keel::StringRef dirPath, keel::Array<keel::Arc<CachedNode>>& out) {
    out.clear();
    if (dirPath.empty() || !keel::fs_is_dir(dirPath)) {
        return;
    }

    keel::discard(keel::fs_read_dir(dirPath, [&](const keel::DirEntry& ent) -> bool {
        if (ent.name == "." || ent.name == "..") return true;
        auto node = keel::make_arc<CachedNode>();
        node->name = keel::String::from(ent.name);
        node->fullPath = keel::path_normalize(ent.full_path);
        node->isDir = ent.is_dir;
        node->expanded = false;
        node->loaded = !ent.is_dir;
        if (auto st = keel::fs_stat(node->fullPath.as_ref()); st.is_ok()) {
            node->sizeBytes = st.value().size;
            node->mtimeNs = st.value().mtime_ns;
        }
        out.push_back(keel::move(node));
        return true;
    }));

    keel::sort(out.begin(), out.end(), [](const keel::Arc<CachedNode>& a, const keel::Arc<CachedNode>& b) {
        return CompareNodes(*a, *b, FileExplorerSortKey::Name, true);
    });
}

void GatherExpandedDirs(
    const keel::Array<keel::Arc<CachedNode>>& nodes,
    keel::Array<keel::String>& outPaths
) {
    for (keel::usize i = 0u; i < nodes.size(); ++i) {
        const CachedNode& n = *nodes[i];
        if (n.isDir && n.expanded) {
            outPaths.push_back(n.fullPath.clone());
            GatherExpandedDirs(n.children, outPaths);
        }
    }
}

[[nodiscard]] bool ContainsPath(const keel::Array<keel::String>& paths, keel::StringRef target) noexcept {
    for (keel::usize i = 0u; i < paths.size(); ++i) {
        if (paths[i].as_ref() == target) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool IsStrictSubpathIgnoreCase(keel::StringRef dirNorm, keel::StringRef targetNorm) noexcept {
    while (dirNorm.size() > 1u && dirNorm.back() == '/') {
        dirNorm = dirNorm.substr(0u, dirNorm.size() - 1u);
    }
    if (dirNorm.empty() || targetNorm.size() <= dirNorm.size()) {
        return false;
    }
    if (!keel::ascii_equals_ignore_case(targetNorm.substr(0u, dirNorm.size()), dirNorm)) {
        return false;
    }
    return (dirNorm.back() == '/') || (targetNorm[dirNorm.size()] == '/');
}

[[nodiscard]] keel::StringRef TrimAsciiWhitespace(keel::StringRef s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s = s.substr(1u);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s = s.substr(0u, s.size() - 1u);
    }
    return s;
}

void RestoreExpandedDirs(
    keel::Array<keel::Arc<CachedNode>>& nodes,
    const keel::Array<keel::String>& expandedPaths,
    keel::u32 depth = 0u
) {
    if (depth >= kMaxExplorerTreeDepth) {
        return;
    }
    for (keel::usize i = 0u; i < nodes.size(); ++i) {
        CachedNode& n = *nodes[i];
        if (n.isDir && ContainsPath(expandedPaths, n.fullPath.as_ref())) {
            n.expanded = true;
            CollectEntries(n.fullPath.as_ref(), n.children);
            n.loaded = true;
            RestoreExpandedDirs(n.children, expandedPaths, depth + 1u);
        }
    }
}

[[nodiscard]] ExplorerPasteResult ExecutePaste(const FileClipboardData& clip, keel::StringRef targetDirRaw) {
    ExplorerPasteResult res;
    if (!clip.HasFiles() || targetDirRaw.empty()) {
        res.errorMsg = keel::String::from("Nothing to paste");
        return res;
    }
    const keel::String targetDir = keel::path_normalize(targetDirRaw);
    if (!keel::fs_is_dir(targetDir.as_ref())) {
        res.errorMsg = keel::String::from("Target folder does not exist");
        return res;
    }

    // Deduplicate normalized non-empty source paths while preserving order.
    keel::Array<keel::String> uniqueSources;
    uniqueSources.reserve(clip.paths.size());
    for (keel::usize i = 0u; i < clip.paths.size(); ++i) {
        const keel::String srcNorm = keel::path_normalize(clip.paths[i].as_ref());
        if (!srcNorm.empty() && !ContainsPath(uniqueSources, srcNorm.as_ref())) {
            uniqueSources.push_back(srcNorm.clone());
        }
    }
    if (uniqueSources.empty()) {
        res.errorMsg = keel::String::from("Nothing to paste");
        return res;
    }

    struct PreparedPasteEntry {
        keel::String srcNorm{};
        keel::StringRef entryName{};
        keel::String directDst{};
        bool isDir = false;
        bool sameDir = false;
    };

    keel::Array<PreparedPasteEntry> prepared;
    prepared.reserve(uniqueSources.size());
    keel::Array<keel::String> reservedCutDests;
    if (clip.op == FileClipboardOp::Cut) {
        reservedCutDests.reserve(uniqueSources.size());
    }

    // Pre-validate every item before mutating the filesystem.
    for (keel::usize i = 0u; i < uniqueSources.size(); ++i) {
        const keel::String& srcNorm = uniqueSources[i];
        if (!keel::fs_exists(srcNorm.as_ref())) {
            res.errorMsg = keel::String::from("Source item no longer exists");
            return res;
        }
        const bool srcIsDir = keel::fs_is_dir(srcNorm.as_ref());
        const keel::StringRef entryName = keel::path_basename(srcNorm.as_ref());
        const keel::String srcParent = keel::path_normalize(keel::path_dirname(srcNorm.as_ref()));
        const bool sameDir = keel::ascii_equals_ignore_case(srcParent.as_ref(), targetDir.as_ref()) ||
                             keel::fs_same_file(srcParent.as_ref(), targetDir.as_ref());

        if (srcIsDir &&
            (keel::ascii_equals_ignore_case(srcNorm.as_ref(), targetDir.as_ref()) ||
             keel::fs_same_file(srcNorm.as_ref(), targetDir.as_ref()) ||
             IsStrictSubpathIgnoreCase(srcNorm.as_ref(), targetDir.as_ref()) ||
             keel::fs_is_strict_subpath(srcNorm.as_ref(), targetDir.as_ref()))) {
            res.errorMsg = keel::String::from(
                (clip.op == FileClipboardOp::Cut)
                    ? "Cannot move folder into itself"
                    : "Cannot copy folder into itself"
            );
            return res;
        }

        keel::String directDst = keel::path_normalize(keel::path_join(targetDir.as_ref(), entryName).as_ref());
        if (clip.op == FileClipboardOp::Cut && !sameDir) {
            if (keel::fs_exists(directDst.as_ref()) || ContainsPath(reservedCutDests, directDst.as_ref())) {
                res.errorMsg = keel::format("'{}' already exists in target folder", entryName);
                return res;
            }
            reservedCutDests.push_back(directDst.clone());
        }

        prepared.push_back(PreparedPasteEntry{
            .srcNorm = srcNorm.clone(),
            .entryName = entryName,
            .directDst = keel::move(directDst),
            .isDir = srcIsDir,
            .sameDir = sameDir
        });
    }

    bool anyMutated = false;
    res.items.reserve(prepared.size());
    for (keel::usize i = 0u; i < prepared.size(); ++i) {
        PreparedPasteEntry& e = prepared[i];
        if (clip.op == FileClipboardOp::Cut) {
            if (e.sameDir) {
                res.items.push_back(ExplorerPasteItem{
                    .sourcePath = e.srcNorm.clone(),
                    .destPath = e.srcNorm.clone(),
                    .isDir = e.isDir,
                    .wasMove = false
                });
                continue;
            }
            const keel::Error err = keel::fs_move(e.srcNorm.as_ref(), e.directDst.as_ref());
            if (!err.is_ok()) {
                res.errorMsg = keel::String::from("Move failed");
                return res;
            }
            anyMutated = true;
            res.items.push_back(ExplorerPasteItem{
                .sourcePath = e.srcNorm.clone(),
                .destPath = e.directDst.clone(),
                .isDir = e.isDir,
                .wasMove = true
            });
            continue;
        }

        // Copy operation
        const keel::String dstPath = (e.sameDir || keel::fs_exists(e.directDst.as_ref()))
            ? keel::path_build_unique_copy(targetDir.as_ref(), e.entryName, e.isDir)
            : keel::move(e.directDst);
        const keel::Error err = e.isDir
            ? keel::fs_copy_tree(e.srcNorm.as_ref(), dstPath.as_ref())
            : keel::fs_copy_file(e.srcNorm.as_ref(), dstPath.as_ref());
        if (!err.is_ok()) {
            res.errorMsg = keel::String::from("Copy failed");
            return res;
        }
        anyMutated = true;
        res.items.push_back(ExplorerPasteItem{
            .sourcePath = e.srcNorm.clone(),
            .destPath = dstPath.clone(),
            .isDir = e.isDir,
            .wasMove = false
        });
    }

    res.ok = !res.items.empty();
    res.allNoop = !anyMutated;
    return res;
}

} // namespace

void FileExplorer::PopulateDirectory(CachedDirNode& dirNode) const {
    CollectEntries(dirNode.fullPath.as_ref(), dirNode.children);
    dirNode.loaded = true;
}

void FileExplorer::ExpandAncestorsForReveal(
    keel::Array<keel::Arc<CachedDirNode>>& nodes,
    keel::StringRef targetNorm
) const {
    auto expandBounded = [&](auto& selfFn, keel::Array<keel::Arc<CachedDirNode>>& curNodes, keel::u32 depth) -> void {
        if (depth >= kMaxExplorerTreeDepth) {
            return;
        }
        for (keel::usize i = 0u; i < curNodes.size(); ++i) {
            CachedDirNode& n = *curNodes[i];
            if (n.isDir && IsStrictSubpathIgnoreCase(n.fullPath.as_ref(), targetNorm)) {
                n.expanded = true;
                if (!n.loaded) {
                    PopulateDirectory(n);
                }
                selfFn(selfFn, n.children, depth + 1u);
            }
        }
    };
    expandBounded(expandBounded, nodes, 0u);
}

void FileExplorer::RevealFile(keel::StringRef fullPath, keel::StringRef awaitRootDir) {
    if (fullPath.empty()) {
        return;
    }
    m_pendingRevealPath = keel::path_normalize(fullPath);
    m_pendingRevealRoot = awaitRootDir.empty() ? keel::String{} : keel::path_normalize(awaitRootDir);
    m_filter.clear();
}

void FileExplorer::SetSharedClipboard(FileClipboardData* sharedClip, ClipboardChangedCallback onChanged) {
    m_sharedClipboard = sharedClip;
    m_onClipboardChanged = keel::move(onChanged);
    m_extClipboardPrimed = false;
    m_lastObservedExtClipboard.Clear();
}

void FileExplorer::SetPathRelocatedCallback(PathRelocatedCallback onRelocated) {
    m_onPathRelocated = keel::move(onRelocated);
}

void FileExplorer::SetPathDeletedCallback(PathDeletedCallback onDeleted) {
    m_onPathDeleted = keel::move(onDeleted);
}

void FileExplorer::SetInternalWatcherEnabled(bool enabled) noexcept {
    if (m_internalWatcherEnabled == enabled) {
        return;
    }
    m_internalWatcherEnabled = enabled;
    if (!enabled) {
        m_watcher.stop();
    } else if (!m_rootPath.empty()) {
        m_watcher.set_watched_dir(m_rootPath.as_ref());
    }
}

void FileExplorer::SetWatcherWakeCallback(keel::CoalescedFileWatcher::WakeFn wake) {
    m_watcher.set_wake_callback(keel::move(wake));
}

void FileExplorer::ClearWatcherDirty() noexcept {
    m_watcher.clear_dirty();
}

void FileExplorer::SyncClipboardFromContext(Context& ui) {
    if (m_pendingClearContextClipboard) {
        m_pendingClearContextClipboard = false;
        ui.ClearClipboardFiles();
        m_lastObservedExtClipboard.Clear();
        m_extClipboardPrimed = true;
    }
    FileClipboardData extClip = ui.GetClipboardFiles();
    if (m_sharedClipboard == nullptr) {
        m_ownedClipboard = keel::move(extClip);
        return;
    }
    if (ui.HasFileClipboardCallbacks()) {
        if (!m_extClipboardPrimed) {
            m_extClipboardPrimed = true;
            m_lastObservedExtClipboard = extClip.Clone();
            if (!m_sharedClipboard->HasFiles() && extClip.HasFiles()) {
                *m_sharedClipboard = keel::move(extClip);
            }
        } else if (!extClip.Equals(m_lastObservedExtClipboard)) {
            m_lastObservedExtClipboard = extClip.Clone();
            *m_sharedClipboard = keel::move(extClip);
            if (m_onClipboardChanged) {
                m_onClipboardChanged(*m_sharedClipboard);
            }
        }
    } else {
        if (!m_extClipboardPrimed) {
            m_extClipboardPrimed = true;
            m_lastObservedExtClipboard = extClip.Clone();
            if (!m_sharedClipboard->HasFiles() && extClip.HasFiles()) {
                *m_sharedClipboard = keel::move(extClip);
            }
        } else if (!extClip.Equals(m_lastObservedExtClipboard)) {
            m_lastObservedExtClipboard = extClip.Clone();
            if (extClip.HasFiles()) {
                *m_sharedClipboard = keel::move(extClip);
                if (m_onClipboardChanged) {
                    m_onClipboardChanged(*m_sharedClipboard);
                }
            }
        }
    }
}

void FileExplorer::SetClipboardItem(Context& ui, FileClipboardOp op, keel::StringRef path) {
    FileClipboardData& clip = ActiveClipboard();
    clip.SetSingle(op, path);
    if (clip.HasFiles()) {
        ui.SetClipboardFiles(clip.op, clip.paths.as_ref());
    } else {
        ui.ClearClipboardFiles();
    }
    m_lastObservedExtClipboard = clip.Clone();
    m_extClipboardPrimed = true;
    if (m_onClipboardChanged) {
        m_onClipboardChanged(clip);
    }
}

void FileExplorer::ClearClipboard(Context& ui) {
    FileClipboardData& clip = ActiveClipboard();
    if (!clip.HasFiles()) {
        return;
    }
    clip.Clear();
    ui.ClearClipboardFiles();
    m_lastObservedExtClipboard.Clear();
    m_extClipboardPrimed = true;
    if (m_onClipboardChanged) {
        m_onClipboardChanged(clip);
    }
}

void FileExplorer::ClearActiveCut() noexcept {
    FileClipboardData& clip = ActiveClipboard();
    if (clip.op == FileClipboardOp::Cut) {
        clip.Clear();
        m_pendingClearContextClipboard = true;
        if (m_onClipboardChanged) {
            m_onClipboardChanged(clip);
        }
    }
}

void FileExplorer::UpdateClipboardOnRelocate(
    Context& ui,
    keel::StringRef oldPath,
    keel::StringRef newPath,
    bool isDir
) {
    FileClipboardData& clip = ActiveClipboard();
    if (!clip.HasFiles()) {
        return;
    }
    const keel::String oldNorm = keel::path_normalize(oldPath);
    const keel::String newNorm = keel::path_normalize(newPath);
    bool changed = false;
    for (keel::usize i = 0u; i < clip.paths.size(); ++i) {
        const keel::String clipNorm = keel::path_normalize(clip.paths[i].as_ref());
        if (keel::ascii_equals_ignore_case(clipNorm.as_ref(), oldNorm.as_ref()) ||
            keel::fs_same_file(clipNorm.as_ref(), oldNorm.as_ref())) {
            clip.paths[i] = newNorm.clone();
            changed = true;
        } else if (isDir && IsStrictSubpathIgnoreCase(oldNorm.as_ref(), clipNorm.as_ref())) {
            keel::StringRef oldRef = oldNorm.as_ref();
            while (oldRef.size() > 1u && oldRef.back() == '/') {
                oldRef = oldRef.substr(0u, oldRef.size() - 1u);
            }
            const keel::StringRef tail = clipNorm.as_ref().substr(oldRef.size() + 1u);
            clip.paths[i] = keel::path_normalize(keel::path_join(newNorm.as_ref(), tail).as_ref());
            changed = true;
        }
    }
    if (changed) {
        ui.SetClipboardFiles(clip.op, clip.paths.as_ref());
        m_lastObservedExtClipboard = clip.Clone();
        m_extClipboardPrimed = true;
        if (m_onClipboardChanged) {
            m_onClipboardChanged(clip);
        }
    }
}

void FileExplorer::ClearClipboardIfMatchesOrInside(Context& ui, keel::StringRef targetPath) {
    FileClipboardData& clip = ActiveClipboard();
    if (!clip.HasFiles()) {
        return;
    }
    const keel::String targetNorm = keel::path_normalize(targetPath);
    for (keel::usize i = 0u; i < clip.paths.size(); ++i) {
        const keel::String clipNorm = keel::path_normalize(clip.paths[i].as_ref());
        if (keel::ascii_equals_ignore_case(clipNorm.as_ref(), targetNorm.as_ref()) ||
            IsStrictSubpathIgnoreCase(targetNorm.as_ref(), clipNorm.as_ref())) {
            ClearClipboard(ui);
            return;
        }
    }
}

void FileExplorer::ReloadRootPreservingExpansion(keel::StringRef extraExpandPath) {
    if (m_pendingRevealPath.empty() && !m_selectedNodePath.empty()) {
        m_preserveSelectedPath = m_selectedNodePath.clone();
    }
    keel::Array<keel::String> expandedPaths;
    GatherExpandedDirs(m_rootChildren, expandedPaths);
    if (!extraExpandPath.empty() && !ContainsPath(expandedPaths, extraExpandPath)) {
        expandedPaths.push_back(keel::path_normalize(extraExpandPath));
    }
    CollectEntries(m_rootPath.as_ref(), m_rootChildren);
    if (!expandedPaths.empty()) {
        RestoreExpandedDirs(m_rootChildren, expandedPaths);
    }
    m_needsReload = false;
}

void FileExplorer::SyncToRootDir(keel::StringRef rootDir, keel::StringRef rootBoundary) {
    const keel::String normBoundary = rootBoundary.empty()
        ? keel::String{}
        : NormalizePathOrExpandTilde(rootBoundary);
    keel::String norm = rootDir.empty()
        ? keel::String{}
        : NormalizePathOrExpandTilde(rootDir, normBoundary.as_ref());
    if (norm.empty()) {
        if (!normBoundary.empty()) {
            norm = normBoundary.clone();
        } else if (auto cur = keel::fs_current_dir(); cur.is_ok()) {
            norm = keel::path_normalize(cur.value().as_ref());
        }
    } else if (!normBoundary.empty() && !IsPathWithinBoundary(norm.as_ref(), normBoundary.as_ref())) {
        norm = normBoundary.clone();
    }
    if (norm != m_rootPath) {
        const bool hadPriorRoot = !m_rootPath.empty();
        m_rootPath = norm.clone();
        if (hadPriorRoot) {
            m_filter.clear();
            m_errorMsg.clear();
        }
        m_selectedRowIdx = -1;
        m_selectedNodePath.clear();
        m_selectedNodeName.clear();
        m_selectedNodeIsDir = false;
        m_preserveSelectedPath.clear();
        m_preserveWasRename = false;
        m_rebindTreeSelectionId = true;
        CollectEntries(m_rootPath.as_ref(), m_rootChildren);
        m_needsReload = false;
        if (!m_pendingRevealRoot.empty() &&
            !keel::ascii_equals_ignore_case(m_rootPath.as_ref(), m_pendingRevealRoot.as_ref()) &&
            !keel::fs_same_file(m_rootPath.as_ref(), m_pendingRevealRoot.as_ref())) {
            m_pendingRevealPath.clear();
            m_pendingRevealRoot.clear();
        }
    } else if (m_needsReload) {
        ReloadRootPreservingExpansion();
    }

    if (m_internalWatcherEnabled) {
        m_watcher.set_watched_dir(m_rootPath.as_ref());
    }
}

void FileExplorer::Render(Context& ui, keel::StringRef rootDir, const FileExplorerOptions& opts) {
    SyncClipboardFromContext(ui);

    const keel::String normBoundary = opts.rootBoundary.empty()
        ? keel::String{}
        : NormalizePathOrExpandTilde(opts.rootBoundary);
    SyncToRootDir(rootDir, normBoundary.as_ref());
    if (m_internalWatcherEnabled && m_watcher.consume_dirty()) {
        ReloadRootPreservingExpansion();
    }

    struct PendingAction {
        enum class Kind : keel::u8 {
            None = 0u,
            ChangeDir,
            OpenRootSurface,
            OpenFile,
            StartNewFile,
            StartNewFolder,
            StartRename,
            StartDelete,
            PasteInto,
            OpenExplorerDir,
            RevealExplorerItem,
            CopyText
        };
        Kind kind = Kind::None;
        keel::String path{};
        keel::String name{};
        bool isDir = false;
    } action;

    const KeyChord copyPathChord = KeyChord::Primary(Key::C, true);
    const KeyChord enterChord(Key::Enter);
    const KeyChord delChord(Key::Delete);
    const KeyChord refreshChord(Key::F5);
    const FileClipboardData& pasteSourceClip = ActiveClipboard();
    const bool canPaste = pasteSourceClip.HasFiles();

    const keel::StringRef fmName = FileManagerDisplayName();
    const keel::StringRef openInFmDirLbl = !opts.openInExplorerDirLabel.empty()
        ? opts.openInExplorerDirLabel
        : ui.Format("Open in {}", fmName);
    const keel::StringRef revealInFmItemLbl = !opts.revealInExplorerItemLabel.empty()
        ? opts.revealInExplorerItemLabel
        : ui.Format("Reveal in {}", fmName);
    const keel::StringRef openRootInFmLbl = !opts.openRootInExplorerLabel.empty()
        ? opts.openRootInExplorerLabel
        : ui.Format("Open Folder in {}", fmName);
    const keel::StringRef openParentInFmLbl = !opts.openParentInExplorerLabel.empty()
        ? opts.openParentInExplorerLabel
        : ui.Format("Open Parent in {}", fmName);

    auto isEditable = [&](keel::StringRef fullPath, keel::StringRef ext) -> bool {
        if (opts.isEditableFile) {
            return opts.isEditableFile(fullPath, ext);
        }
        return DefaultIsEditableExtension(ext);
    };

    auto emitViewSubmenus = [&](MenuScope& menu, keel::StringRef sortLabel) {
        if (auto showSub = menu.SubMenu("Show")) {
            keel::discard(showSub.Checkbox("Date Modified", m_showDateModified, {.keepOpen = true}));
            keel::discard(showSub.Checkbox("Type", m_showType, {.keepOpen = true}));
            keel::discard(showSub.Checkbox("Size", m_showSize, {.keepOpen = true}));
            showSub.Separator();
            keel::discard(showSub.Checkbox("Hidden Files", m_showHiddenFiles, {.keepOpen = true}));
        }
        if (auto sortSub = menu.SubMenu(sortLabel)) {
            keel::discard(sortSub.Radio("Name", m_sortKey, FileExplorerSortKey::Name));
            keel::discard(sortSub.Radio("Date Modified", m_sortKey, FileExplorerSortKey::DateModified));
            keel::discard(sortSub.Radio("Type", m_sortKey, FileExplorerSortKey::Type));
            keel::discard(sortSub.Radio("Size", m_sortKey, FileExplorerSortKey::Size));
            sortSub.Separator();
            keel::discard(sortSub.Radio("Ascending", m_sortAsc, true));
            keel::discard(sortSub.Radio("Descending", m_sortAsc, false));
        }
        if (auto grpSub = menu.SubMenu("Group By")) {
            if (grpSub.Item("Stop Grouping", {.disabled = (m_groupMode == FileExplorerGroupMode::None)})) {
                m_groupMode = FileExplorerGroupMode::None;
            }
            grpSub.Separator();
            keel::discard(grpSub.Radio("Type", m_groupMode, FileExplorerGroupMode::Type));
            keel::discard(grpSub.Radio("Size", m_groupMode, FileExplorerGroupMode::Size));
        }
    };

    const FindBarMode effFindMode = ResolveFindBarMode(opts.findBarMode, ui.GetZone());
    const FindBarPosition effFindPos = ResolveFindBarPosition(opts.findBarPosition, ui.GetZone());
    const bool isBottomFilter = IsFindBarBottom(effFindPos);
    const bool persistentFilter = (effFindMode == FindBarMode::PersistentBar);
    if (persistentFilter) {
        m_filterBarOpen = true;
    }

    const bool explorerFocusedOrHovered =
        (m_lastTreeId.IsValid() && ui.IsFocusWithin(m_lastTreeId)) ||
        (m_lastTreeBounds.w > 1.0f && m_lastTreeBounds.Contains(ui.GetMousePos()));
    if (!IsSubModalOpen() && explorerFocusedOrHovered && ui.ConsumeAction(KeyAction::Find)) {
        m_filterBarOpen = true;
        m_pendingFilterFocus = true;
        ui.RequestRepaint(2);
    }

    auto renderFilterInput = [&](AxisSize filterW) {
        if (m_filterBarOpen) {
            constexpr keel::CallSite kExplorerFilterLoc = keel::CallSite::current();
            const Id filterId = ui.PeekNextChildId(kExplorerFilterLoc);
            if (m_pendingFilterFocus) {
                m_pendingFilterFocus = false;
                ui.RequestFocus(filterId, FocusReason::Keyboard);
                if (ui.IsFocused(filterId) || ui.HasActiveTextEdit(filterId)) {
                    const keel::StringRef cur = ui.EnsureTextEdit(filterId, m_filter.as_ref(), false, false);
                    ui.SetTextEditCursor(filterId, cur.size(), 0u);
                }
            }
            InputFieldOptions filterOpts;
            filterOpts.placeholder = "Filter files...";
            filterOpts.prefix.icon = Icon::Search();
            filterOpts.clearable = true;
            filterOpts.selectAllOnFocus = true;
            filterOpts.blurOnSubmit = false;
            filterOpts.blurOnCancel = false;
            filterOpts.size = UiSize::Sm;
            filterOpts.width = filterW;
            const Response filterRes = InputField(ui, m_filter, filterOpts, kExplorerFilterLoc);
            if (filterRes.focused && !ui.GetOpenPopupId().IsValid() && ui.ConsumeAction(KeyAction::Cancel)) {
                if (!m_filter.empty()) {
                    m_filter.clear();
                    ui.SetTextEditBuffer(filterRes.id, "");
                    ui.SetTextEditCursor(filterRes.id, 0u, 0u);
                } else {
                    if (!persistentFilter) {
                        m_filterBarOpen = false;
                    }
                    if (m_lastTreeId.IsValid()) {
                        ui.RequestFocus(m_lastTreeId, FocusReason::Keyboard);
                    } else {
                        ui.RequestFocus(Id::Null());
                    }
                }
                ui.RequestRepaint(2);
            }
        }
    };

    auto renderActionButtons = [&]() {
        const Response nfBtn = Button(ui, {
            .icon = Icon::Plus(),
            .square = true,
            .tooltip = "New File...",
            .disabled = m_rootPath.empty(),
            .size = UiSize::Sm,
            .style = ButtonStyle::Ghost
        });
        m_newFileBtnId = nfBtn.id;
        if (nfBtn) {
            action.kind = PendingAction::Kind::StartNewFile;
            action.path = m_rootPath.clone();
        }

        const Response ndBtn = Button(ui, {
            .icon = Icon::Folder(),
            .square = true,
            .tooltip = "New Folder...",
            .disabled = m_rootPath.empty(),
            .size = UiSize::Sm,
            .style = ButtonStyle::Ghost
        });
        m_newFolderBtnId = ndBtn.id;
        if (ndBtn) {
            action.kind = PendingAction::Kind::StartNewFolder;
            action.path = m_rootPath.clone();
        }

        const Response refBtn = Button(ui, {
            .icon = Icon::Refresh(),
            .square = true,
            .tooltip = "Refresh folder",
            .size = UiSize::Sm,
            .style = ButtonStyle::Ghost
        });
        m_refreshBtnId = refBtn.id;
        if (refBtn) {
            m_needsReload = true;
        }
    };

    if (auto root = Column(ui, {
        .gap = opts.windowLayout ? 0.0f : 6.0f,
        .padding = opts.windowLayout ? Padding::All(0.0f) : Padding::All(6.0f),
        .width = SizeMode::Stretch,
        .height = SizeMode::Stretch
    })) {
        if (opts.windowLayout) {
            if (auto tb = Toolbar(ui, {
                .style = ToolbarStyle::Header,
                .overflow = ToolbarOverflow::AutoCompact,
                .gap = 8.0f,
                .padding = Padding::Symmetric(10.0f, 0.0f),
                .border = Border{.width = 1.0f, .radius = 0.0f},
                .size = UiSize::Sm
            })) {
                if (!isBottomFilter) {
                    renderFilterInput(AxisSize::Fixed(220.0f));
                }
                renderActionButtons();
                tb.Separator();

                if (auto colMenu = MenuButton(ui, {
                    .text = "Columns",
                    .trailingIcon = Icon::ChevronDown(),
                    .tooltip = "Show or hide file metadata columns",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                })) {
                    keel::discard(colMenu.Checkbox("Date Modified", m_showDateModified, {.keepOpen = true}));
                    keel::discard(colMenu.Checkbox("Type", m_showType, {.keepOpen = true}));
                    keel::discard(colMenu.Checkbox("Size", m_showSize, {.keepOpen = true}));
                    colMenu.Separator();
                    keel::discard(colMenu.Checkbox("Hidden Files", m_showHiddenFiles, {.keepOpen = true}));
                }

                if (auto sortMenu = MenuButton(ui, {
                    .text = ui.Format("Sort: {}", SortKeyLabel(m_sortKey)),
                    .trailingIcon = Icon::ChevronDown(),
                    .tooltip = "Sort files and folders",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                })) {
                    keel::discard(sortMenu.Radio("Name", m_sortKey, FileExplorerSortKey::Name));
                    keel::discard(sortMenu.Radio("Date Modified", m_sortKey, FileExplorerSortKey::DateModified));
                    keel::discard(sortMenu.Radio("Type", m_sortKey, FileExplorerSortKey::Type));
                    keel::discard(sortMenu.Radio("Size", m_sortKey, FileExplorerSortKey::Size));
                    sortMenu.Separator();
                    keel::discard(sortMenu.Radio("Ascending", m_sortAsc, true));
                    keel::discard(sortMenu.Radio("Descending", m_sortAsc, false));
                }

                if (auto grpMenu = MenuButton(ui, {
                    .text = ui.Format("Group: {}", GroupModeLabel(m_groupMode)),
                    .trailingIcon = Icon::ChevronDown(),
                    .tooltip = "Group files by category or size",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                })) {
                    keel::discard(grpMenu.Radio("None", m_groupMode, FileExplorerGroupMode::None));
                    grpMenu.Separator();
                    keel::discard(grpMenu.Radio("Type", m_groupMode, FileExplorerGroupMode::Type));
                    keel::discard(grpMenu.Radio("Size", m_groupMode, FileExplorerGroupMode::Size));
                }

                if (!m_errorMsg.empty()) {
                    Tag(ui, m_errorMsg.as_ref(), {
                        .size = UiSize::Sm,
                        .variant = UiVariant::Danger
                    });
                }
                tb.Spacer();
            }
        } else {
            if (auto topRow = Row(ui, {
                .gap = 3.0f,
                .align = Alignment::Center,
                .width = SizeMode::Stretch
            })) {
                if (!isBottomFilter && m_filterBarOpen) {
                    renderFilterInput(SizeMode::Stretch);
                } else {
                    Spacer(ui);
                }
                renderActionButtons();
            }

            if (!m_errorMsg.empty()) {
                Tag(ui, m_errorMsg.as_ref(), {
                    .size = UiSize::Sm,
                    .variant = UiVariant::Danger
                });
            }
        }

        const bool hasExtraCols = m_showDateModified || m_showType || m_showSize;
        TableColumn cols[4]{};
        FileExplorerSortKey colKeys[4]{};
        keel::usize colCount = 0u;
        cols[colCount] = {
            .title = "Name",
            .width = 0.0f,
            .flex = 1.6f,
            .minWidth = 100.0f,
            .sortable = true,
            .resizable = hasExtraCols
        };
        colKeys[colCount++] = FileExplorerSortKey::Name;

        if (m_showDateModified) {
            cols[colCount] = {
                .title = "Date Modified",
                .width = opts.windowLayout ? 148.0f : 114.0f,
                .minWidth = 84.0f,
                .sortable = true
            };
            colKeys[colCount++] = FileExplorerSortKey::DateModified;
        }
        if (m_showType) {
            cols[colCount] = {
                .title = "Type",
                .width = opts.windowLayout ? 112.0f : 84.0f,
                .minWidth = 56.0f,
                .sortable = true
            };
            colKeys[colCount++] = FileExplorerSortKey::Type;
        }
        if (m_showSize) {
            cols[colCount] = {
                .title = "Size",
                .width = opts.windowLayout ? 92.0f : 68.0f,
                .minWidth = 50.0f,
                .align = Alignment::End,
                .sortable = true
            };
            colKeys[colCount++] = FileExplorerSortKey::Size;
        }

        keel::i32 boundSortCol = -1;
        for (keel::usize ci = 0u; ci < colCount; ++ci) {
            if (colKeys[ci] == m_sortKey) {
                boundSortCol = keel::as<keel::i32>(ci);
                break;
            }
        }
        TableSortDirection boundSortDir = m_sortAsc
            ? TableSortDirection::Ascending
            : TableSortDirection::Descending;

        const keel::StringRef parentDir = keel::path_dirname(m_rootPath.as_ref());
        const bool hasParentDir = !m_rootPath.empty() &&
                                  !parentDir.empty() &&
                                  parentDir != m_rootPath.as_ref() &&
                                  IsPathWithinBoundary(parentDir, normBoundary.as_ref());

        keel::Arena& arena = ui.GetArena();

        auto collectSortedVisible = [&](
            keel::Array<keel::Arc<CachedDirNode>>& src,
            keel::Array<keel::usize>& outIdx
        ) {
            outIdx.clear();
            outIdx.reserve(src.size());
            for (keel::usize i = 0u; i < src.size(); ++i) {
                if (!m_showHiddenFiles && IsHiddenEntry(src[i]->name.as_ref())) {
                    continue;
                }
                outIdx.push_back(i);
            }
            keel::sort(outIdx.begin(), outIdx.end(), [&](keel::usize ia, keel::usize ib) {
                return CompareNodes(*src[ia], *src[ib], m_sortKey, m_sortAsc);
            });
        };

        const keel::StringRef filterQuery = TrimAsciiWhitespace(m_filter.as_ref());
        const bool filterActive = !filterQuery.empty();
        auto nameMatchesFilter = [&](keel::StringRef name) -> bool {
            return !filterActive ||
                   keel::utf8_find_case_insensitive(name, filterQuery) != keel::kInvalidIndex;
        };

        auto nodeOrDescendantMatchesFilter = [&](auto& selfMatchFn, CachedDirNode& node, keel::u32 depth) -> bool {
            if (nameMatchesFilter(node.name.as_ref())) {
                return true;
            }
            if (!node.isDir || !node.expanded || depth >= kMaxExplorerTreeDepth) {
                return false;
            }
            if (!node.loaded) {
                PopulateDirectory(node);
            }
            for (keel::usize ci = 0u; ci < node.children.size(); ++ci) {
                if (!m_showHiddenFiles && IsHiddenEntry(node.children[ci]->name.as_ref())) {
                    continue;
                }
                if (selfMatchFn(selfMatchFn, *node.children[ci], depth + 1u)) {
                    return true;
                }
            }
            return false;
        };

        auto findVisibleRowIndexForPath = [&](keel::StringRef targetNorm, bool applyFilter) -> keel::i32 {
            keel::i32 curIdx = (hasParentDir && !applyFilter) ? 1 : 0;
            keel::i32 foundIdx = -1;

            auto scanNode = [&](auto& selfScan, CachedDirNode& node, bool ancestorMatched, keel::u32 depth) -> void {
                if (depth >= kMaxExplorerTreeDepth) {
                    return;
                }
                const bool selfMatch = !applyFilter || ancestorMatched || nameMatchesFilter(node.name.as_ref());
                if (applyFilter && !selfMatch && !nodeOrDescendantMatchesFilter(nodeOrDescendantMatchesFilter, node, depth)) {
                    return;
                }
                const keel::i32 thisIdx = curIdx++;
                if (foundIdx < 0 && keel::ascii_equals_ignore_case(node.fullPath.as_ref(), targetNorm)) {
                    foundIdx = thisIdx;
                }
                if (node.isDir && node.expanded) {
                    if (!node.loaded) {
                        PopulateDirectory(node);
                    }
                    keel::Array<keel::usize> childOrder;
                    collectSortedVisible(node.children, childOrder);
                    for (keel::usize ci = 0u; ci < childOrder.size(); ++ci) {
                        selfScan(selfScan, *node.children[childOrder[ci]], selfMatch, depth + 1u);
                    }
                }
            };

            keel::Array<keel::usize> scanRootOrder;
            collectSortedVisible(m_rootChildren, scanRootOrder);
            if (m_groupMode == FileExplorerGroupMode::None) {
                for (keel::usize ri = 0u; ri < scanRootOrder.size(); ++ri) {
                    scanNode(scanNode, *m_rootChildren[scanRootOrder[ri]], false, 0u);
                }
            } else {
                constexpr keel::usize kMaxBuckets = 5u;
                for (keel::usize b = 0u; b < kMaxBuckets; ++b) {
                    keel::usize bucketCount = 0u;
                    for (keel::usize ri = 0u; ri < scanRootOrder.size(); ++ri) {
                        CachedDirNode& child = *m_rootChildren[scanRootOrder[ri]];
                        if (ClassifyGroupBucket(child, m_groupMode, opts, arena) == b &&
                            (!applyFilter || nodeOrDescendantMatchesFilter(nodeOrDescendantMatchesFilter, child, 0u))) {
                            ++bucketCount;
                        }
                    }
                    if (bucketCount == 0u) continue;
                    ++curIdx;
                    for (keel::usize ri = 0u; ri < scanRootOrder.size(); ++ri) {
                        CachedDirNode& child = *m_rootChildren[scanRootOrder[ri]];
                        if (ClassifyGroupBucket(child, m_groupMode, opts, arena) == b) {
                            scanNode(scanNode, child, false, 0u);
                        }
                    }
                }
            }
            return foundIdx;
        };

        bool revealedThisFrame = false;
        bool rebindSelectionIdThisFrame = m_rebindTreeSelectionId;
        m_rebindTreeSelectionId = false;
        const bool rootReadyForReveal =
            m_pendingRevealRoot.empty() ||
            (!m_rootPath.empty() &&
             (keel::ascii_equals_ignore_case(m_rootPath.as_ref(), m_pendingRevealRoot.as_ref()) ||
              keel::fs_same_file(m_rootPath.as_ref(), m_pendingRevealRoot.as_ref())));

        if (!m_pendingRevealPath.empty() && rootReadyForReveal) {
            ExpandAncestorsForReveal(m_rootChildren, m_pendingRevealPath.as_ref());
            const keel::i32 foundIdx = findVisibleRowIndexForPath(m_pendingRevealPath.as_ref(), false);
            if (foundIdx >= 0) {
                m_selectedRowIdx = foundIdx;
                revealedThisFrame = true;
                rebindSelectionIdThisFrame = true;
            }
            m_pendingRevealPath.clear();
            m_pendingRevealRoot.clear();
            m_preserveSelectedPath.clear();
            m_preserveWasRename = false;
        } else if (!m_preserveSelectedPath.empty()) {
            if (!keel::fs_exists(m_preserveSelectedPath.as_ref())) {
                m_selectedRowIdx = -1;
                m_selectedNodePath.clear();
                m_selectedNodeName.clear();
                m_selectedNodeIsDir = false;
                rebindSelectionIdThisFrame = true;
            } else if (!filterActive) {
                const keel::i32 foundIdx = findVisibleRowIndexForPath(m_preserveSelectedPath.as_ref(), false);
                m_selectedRowIdx = foundIdx;
                if (foundIdx < 0) {
                    m_selectedNodePath.clear();
                    m_selectedNodeName.clear();
                    m_selectedNodeIsDir = false;
                }
                rebindSelectionIdThisFrame = true;
            } else if (m_preserveWasRename) {
                const keel::i32 foundIdx = findVisibleRowIndexForPath(m_preserveSelectedPath.as_ref(), true);
                m_selectedRowIdx = foundIdx;
                if (foundIdx < 0) {
                    m_selectedNodePath.clear();
                    m_selectedNodeName.clear();
                    m_selectedNodeIsDir = false;
                }
                rebindSelectionIdThisFrame = true;
            }
            m_preserveSelectedPath.clear();
            m_preserveWasRename = false;
        }

        Id rebindNullId = Id::Null();
        TreeViewOptions tvOpts;
        tvOpts.columns = keel::ArrayRef<TableColumn>(cols, colCount);
        tvOpts.stickyHeader = true;
        tvOpts.resizableColumns = hasExtraCols;
        tvOpts.selectedIndex = m_selectedRowIdx;
        if (rebindSelectionIdThisFrame) {
            tvOpts.selectedId = rebindNullId;
        }
        tvOpts.scrollToSelected = revealedThisFrame;
        tvOpts.sortColumn = boundSortCol;
        tvOpts.sortDirection = boundSortDir;
        tvOpts.guides = TreeGuides::Connected;
        tvOpts.searchable = false;
        tvOpts.size = UiSize::Sm;
        tvOpts.width = SizeMode::Stretch;
        tvOpts.height = SizeMode::Stretch;

        bool itemRightClicked = false;
        Response treeRawRes{};
        Id treeId{};

        auto emitTrailingMetaCells = [&](const CachedDirNode* nodePtr, keel::StringRef resolvedTypeLabel) {
            if (!hasExtraCols) {
                return;
            }
            if (m_showDateModified) {
                const keel::StringRef s = (nodePtr != nullptr)
                    ? FormatMtimeUtc(nodePtr->mtimeNs, arena)
                    : keel::StringRef{};
                keel::discard(Text(ui, s, {.variant = UiVariant::Secondary}));
            }
            if (m_showType) {
                keel::StringRef s{};
                if (nodePtr != nullptr) {
                    s = !resolvedTypeLabel.empty()
                        ? resolvedTypeLabel
                        : DefaultFileTypeLabel(nodePtr->name.as_ref(), nodePtr->isDir, arena);
                }
                keel::discard(Text(ui, s, {.variant = UiVariant::Secondary}));
            }
            if (m_showSize) {
                const keel::StringRef s = (nodePtr != nullptr)
                    ? FormatFileSize(nodePtr->sizeBytes, nodePtr->isDir, arena)
                    : keel::StringRef{};
                keel::discard(Text(ui, s, {.variant = UiVariant::Secondary}));
            }
        };

        const bool treeEnterPressed =
            m_lastTreeId.IsValid() &&
            ui.IsFocused(m_lastTreeId) &&
            !ui.WantsTextInput() &&
            !ui.GetOpenPopupId().IsValid() &&
            (ui.IsKeyPressed(Key::Enter) || ui.IsKeyPressed(Key::NumpadEnter));
        const bool treeCtrlEnter = treeEnterPressed && ui.GetKeyModifiers().ctrl;

        if (auto tree = TreeView(ui, tvOpts)) {
            treeId = tree.GetId();
            m_lastTreeId = treeId;
            m_selectedNodePath.clear();
            m_selectedNodeName.clear();
            m_selectedNodeIsDir = false;

            if (tree.SortChanged() &&
                boundSortCol >= 0 && keel::as<keel::usize>(boundSortCol) < colCount) {
                m_sortKey = colKeys[keel::as<keel::usize>(boundSortCol)];
                m_sortAsc = (boundSortDir != TableSortDirection::Descending);
            }

            if (hasParentDir && !filterActive) {
                auto upScope = ui.IdScope("..parent_entry");
                TreeItemScope upRow = tree.Leaf("..", {
                    .icon = Icon::ArrowUp(),
                    .tooltip = "Go to parent folder"
                });
                if (upRow) {
                    emitTrailingMetaCells(nullptr, {});
                }
                if (upRow->doubleClicked || (treeEnterPressed && upRow.selected)) {
                    action.kind = PendingAction::Kind::ChangeDir;
                    action.path = keel::String::from(parentDir);
                }
                if (upRow->rightClicked) {
                    itemRightClicked = true;
                }
                if (auto upMenu = ContextMenuOnRightClick(ui, upRow.GetResponse(), {.size = UiSize::Sm})) {
                    if (upMenu.Item("Open Parent Folder", {.icon = Icon::ArrowUp()})) {
                        action.kind = PendingAction::Kind::ChangeDir;
                        action.path = keel::String::from(parentDir);
                    }
                    if (upMenu.Item(openParentInFmLbl, {
                        .icon = Icon::ExternalLink(),
                        .disabled = !SupportsFileManagerReveal(ui)
                    })) {
                        action.kind = PendingAction::Kind::OpenExplorerDir;
                        action.path = keel::String::from(parentDir);
                    }
                }
            }

            keel::usize emittedItemCount = 0u;
            auto emitCopyTextItems = [&](MenuScope& menu, const CachedDirNode& node) {
                menu.Separator();
                if (menu.Item("Copy Path", {.chord = copyPathChord, .icon = Icon::Copy()})) {
                    action.kind = PendingAction::Kind::CopyText;
                    action.path = FormatNativePath(node.fullPath.as_ref());
                }
                if (menu.Item("Copy Relative Path")) {
                    action.kind = PendingAction::Kind::CopyText;
                    action.path = ComputeRelativeNativePath(m_rootPath.as_ref(), node.fullPath.as_ref());
                }
                if (menu.Item("Copy Name", {.disabled = node.name.empty()})) {
                    action.kind = PendingAction::Kind::CopyText;
                    action.path = node.name.clone();
                }
            };
            auto emitNodeEntry = [&](auto& selfFn, CachedDirNode& node, bool ancestorMatched, keel::u32 depth) -> void {
                if (depth >= kMaxExplorerTreeDepth) {
                    return;
                }
                const bool selfMatch = !filterActive || ancestorMatched || nameMatchesFilter(node.name.as_ref());
                if (filterActive && !selfMatch && !nodeOrDescendantMatchesFilter(nodeOrDescendantMatchesFilter, node, depth)) {
                    return;
                }
                ++emittedItemCount;
                auto scopeId = ui.IdScope(node.fullPath.as_ref());
                const FileExplorerItemVisual visual = opts.resolveItemVisual
                    ? opts.resolveItemVisual(node.fullPath.as_ref(), node.name.as_ref(), node.isDir, m_showType, arena)
                    : FileExplorerItemVisual{};

                if (node.isDir) {
                    const bool isCut = ActiveClipboard().IsCutTarget(node.fullPath.as_ref());
                    const Icon dirIcon = visual.icon.IsValid() ? visual.icon : Icon::Folder();
                    TreeItemScope item = tree.Item(node.expanded, node.name.as_ref(), {
                        .badge = isCut ? keel::StringRef("CUT") : visual.badge,
                        .icon = dirIcon,
                        .color = isCut ? StateColor{ui.GetTheme().palette.textMuted} : StateColor{},
                        .forceBranch = true
                    });
                    if (item.selected) {
                        m_selectedNodePath = node.fullPath.clone();
                        m_selectedNodeName = node.name.clone();
                        m_selectedNodeIsDir = true;
                    }
                    if (hasExtraCols) {
                        item.RowCells([&]() {
                            emitTrailingMetaCells(&node, visual.typeLabel);
                        });
                    }
                    if (item->doubleClicked || (treeCtrlEnter && item.selected)) {
                        action.kind = PendingAction::Kind::ChangeDir;
                        action.path = node.fullPath.clone();
                    }
                    if (item->rightClicked) {
                        itemRightClicked = true;
                        m_selectedRowIdx = tree.VisibleItemCount() - 1;
                        m_selectedNodePath = node.fullPath.clone();
                        m_selectedNodeName = node.name.clone();
                        m_selectedNodeIsDir = true;
                        ui.RequestFocus(treeId, FocusReason::Pointer);
                    }
                    if (auto menu = ContextMenuOnRightClick(ui, item.GetResponse(), {.size = UiSize::Sm})) {
                        if (menu.Item(opts.openFolderLabel, {.icon = Icon::Folder()})) {
                            action.kind = PendingAction::Kind::ChangeDir;
                            action.path = node.fullPath.clone();
                        }
                        if (opts.onExtendItemOpenMenu) {
                            opts.onExtendItemOpenMenu(menu, node.fullPath.as_ref(), node.name.as_ref(), true);
                        }
                        if (menu.Item(openInFmDirLbl, {
                            .icon = Icon::ExternalLink(),
                            .disabled = !SupportsFileManagerReveal(ui)
                        })) {
                            action.kind = PendingAction::Kind::OpenExplorerDir;
                            action.path = node.fullPath.clone();
                        }
                        menu.Separator();
                        if (menu.Item("Cut", {.action = KeyAction::Cut})) {
                            SetClipboardItem(ui, FileClipboardOp::Cut, node.fullPath.as_ref());
                        }
                        if (menu.Item("Copy", {.action = KeyAction::Copy, .icon = Icon::Copy()})) {
                            SetClipboardItem(ui, FileClipboardOp::Copy, node.fullPath.as_ref());
                        }
                        if (menu.Item("Paste", {.action = KeyAction::Paste, .disabled = !canPaste})) {
                            action.kind = PendingAction::Kind::PasteInto;
                            action.path = node.fullPath.clone();
                        }
                        emitCopyTextItems(menu, node);
                        menu.Separator();
                        if (menu.Item("New File...", {.icon = Icon::Plus()})) {
                            action.kind = PendingAction::Kind::StartNewFile;
                            action.path = node.fullPath.clone();
                        }
                        if (menu.Item("New Folder...", {.icon = Icon::Folder()})) {
                            action.kind = PendingAction::Kind::StartNewFolder;
                            action.path = node.fullPath.clone();
                        }
                        if (menu.Item("Rename...", {.action = KeyAction::Rename, .icon = Icon::Edit()})) {
                            action.kind = PendingAction::Kind::StartRename;
                            action.path = node.fullPath.clone();
                            action.name = node.name.clone();
                            action.isDir = true;
                        }
                        menu.Separator();
                        if (menu.Item("Delete", {
                            .chord = delChord,
                            .icon = Icon::Trash(),
                            .variant = UiVariant::Danger
                        })) {
                            action.kind = PendingAction::Kind::StartDelete;
                            action.path = node.fullPath.clone();
                            action.name = node.name.clone();
                            action.isDir = true;
                        }
                    }
                    if (item && node.expanded) {
                        if (!node.loaded) {
                            PopulateDirectory(node);
                        }
                        keel::Array<keel::usize> childOrder;
                        collectSortedVisible(node.children, childOrder);
                        for (keel::usize ci = 0u; ci < childOrder.size(); ++ci) {
                            selfFn(selfFn, *node.children[childOrder[ci]], selfMatch, depth + 1u);
                        }
                    }
                } else {
                    const keel::StringRef ext = keel::path_extension(node.name.as_ref());
                    const bool isCut = ActiveClipboard().IsCutTarget(node.fullPath.as_ref());
                    TreeItemScope leaf = tree.Leaf(node.name.as_ref(), {
                        .badge = isCut ? keel::StringRef("CUT") : visual.badge,
                        .icon = visual.icon,
                        .color = isCut ? StateColor{ui.GetTheme().palette.textMuted} : StateColor{}
                    });
                    if (leaf.selected) {
                        m_selectedNodePath = node.fullPath.clone();
                        m_selectedNodeName = node.name.clone();
                        m_selectedNodeIsDir = false;
                    }
                    if (leaf) {
                        emitTrailingMetaCells(&node, visual.typeLabel);
                    }
                    if (leaf->doubleClicked || (treeEnterPressed && leaf.selected)) {
                        const bool handled = opts.onActivateFile && opts.onActivateFile(node.fullPath.as_ref(), ext);
                        if (!handled && isEditable(node.fullPath.as_ref(), ext)) {
                            action.kind = PendingAction::Kind::OpenFile;
                            action.path = node.fullPath.clone();
                        }
                    }
                    if (leaf->rightClicked) {
                        itemRightClicked = true;
                        m_selectedRowIdx = tree.VisibleItemCount() - 1;
                        m_selectedNodePath = node.fullPath.clone();
                        m_selectedNodeName = node.name.clone();
                        m_selectedNodeIsDir = false;
                        ui.RequestFocus(treeId, FocusReason::Pointer);
                    }
                    if (auto menu = ContextMenuOnRightClick(ui, leaf.GetResponse(), {.size = UiSize::Sm})) {
                        if (isEditable(node.fullPath.as_ref(), ext) &&
                            menu.Item(opts.openFileLabel, {.chord = enterChord, .icon = Icon::Edit()})) {
                            action.kind = PendingAction::Kind::OpenFile;
                            action.path = node.fullPath.clone();
                        }
                        if (opts.onExtendItemOpenMenu) {
                            opts.onExtendItemOpenMenu(menu, node.fullPath.as_ref(), node.name.as_ref(), false);
                        }
                        if (menu.Item(revealInFmItemLbl, {
                            .icon = Icon::ExternalLink(),
                            .disabled = !SupportsFileManagerReveal(ui)
                        })) {
                            action.kind = PendingAction::Kind::RevealExplorerItem;
                            action.path = node.fullPath.clone();
                        }
                        const keel::StringRef fileDir = keel::path_dirname(node.fullPath.as_ref());
                        const keel::StringRef targetDir = fileDir.empty() ? m_rootPath.as_ref() : fileDir;
                        menu.Separator();
                        if (menu.Item("Cut", {.action = KeyAction::Cut})) {
                            SetClipboardItem(ui, FileClipboardOp::Cut, node.fullPath.as_ref());
                        }
                        if (menu.Item("Copy", {.action = KeyAction::Copy, .icon = Icon::Copy()})) {
                            SetClipboardItem(ui, FileClipboardOp::Copy, node.fullPath.as_ref());
                        }
                        if (menu.Item("Paste", {.action = KeyAction::Paste, .disabled = !canPaste})) {
                            action.kind = PendingAction::Kind::PasteInto;
                            action.path = keel::String::from(targetDir);
                        }
                        emitCopyTextItems(menu, node);
                        menu.Separator();
                        if (menu.Item("New File...", {.icon = Icon::Plus()})) {
                            action.kind = PendingAction::Kind::StartNewFile;
                            action.path = keel::String::from(targetDir);
                        }
                        if (menu.Item("New Folder...", {.icon = Icon::Folder()})) {
                            action.kind = PendingAction::Kind::StartNewFolder;
                            action.path = keel::String::from(targetDir);
                        }
                        if (menu.Item("Rename...", {.action = KeyAction::Rename, .icon = Icon::Edit()})) {
                            action.kind = PendingAction::Kind::StartRename;
                            action.path = node.fullPath.clone();
                            action.name = node.name.clone();
                            action.isDir = false;
                        }
                        menu.Separator();
                        if (menu.Item("Delete", {
                            .chord = delChord,
                            .icon = Icon::Trash(),
                            .variant = UiVariant::Danger
                        })) {
                            action.kind = PendingAction::Kind::StartDelete;
                            action.path = node.fullPath.clone();
                            action.name = node.name.clone();
                            action.isDir = false;
                        }
                    }
                }
            };

            keel::Array<keel::usize> rootOrder;
            collectSortedVisible(m_rootChildren, rootOrder);

            if (m_groupMode == FileExplorerGroupMode::None) {
                for (keel::usize ri = 0u; ri < rootOrder.size(); ++ri) {
                    emitNodeEntry(emitNodeEntry, *m_rootChildren[rootOrder[ri]], false, 0u);
                }
            } else {
                constexpr keel::usize kMaxBuckets = 5u;
                for (keel::usize b = 0u; b < kMaxBuckets; ++b) {
                    keel::usize bucketCount = 0u;
                    for (keel::usize ri = 0u; ri < rootOrder.size(); ++ri) {
                        CachedDirNode& child = *m_rootChildren[rootOrder[ri]];
                        if (ClassifyGroupBucket(child, m_groupMode, opts, arena) == b &&
                            (!filterActive || nodeOrDescendantMatchesFilter(nodeOrDescendantMatchesFilter, child, 0u))) {
                            ++bucketCount;
                        }
                    }
                    if (bucketCount == 0u) {
                        continue;
                    }
                    const keel::StringRef grpTitle = GroupBucketTitle(m_groupMode, b, opts);
                    auto grpScope = ui.IdScope(grpTitle);
                    TreeItemScope grpItem = tree.Item(grpTitle, {
                        .detail = keel::format_arena(arena, "{}", bucketCount),
                        .defaultOpen = true,
                        .forceBranch = true
                    });
                    if (hasExtraCols) {
                        grpItem.RowCells([&]() {
                            emitTrailingMetaCells(nullptr, {});
                        });
                    }
                    if (grpItem->rightClicked) {
                        itemRightClicked = true;
                    }
                    if (grpItem) {
                        for (keel::usize ri = 0u; ri < rootOrder.size(); ++ri) {
                            CachedDirNode& child = *m_rootChildren[rootOrder[ri]];
                            if (ClassifyGroupBucket(child, m_groupMode, opts, arena) == b) {
                                emitNodeEntry(emitNodeEntry, child, false, 0u);
                            }
                        }
                    }
                }
            }

            if (emittedItemCount == 0u) {
                const keel::StringRef msg = filterActive ? opts.noMatchText : opts.emptyText;
                if (!msg.empty()) {
                    keel::discard(EmptyState(ui, msg, {.size = UiSize::Sm}));
                }
            }

            if (action.kind == PendingAction::Kind::None &&
                ui.IsFocused(treeId) &&
                !ui.WantsTextInput() &&
                !ui.GetOpenPopupId().IsValid() &&
                !IsSubModalOpen()) {
                const bool hasSelItem = !m_selectedNodePath.empty();
                if (copyPathChord.Matches(Key::C, ui.GetKeyModifiers()) && ui.ConsumeKey(Key::C)) {
                    const keel::StringRef cp = hasSelItem ? m_selectedNodePath.as_ref() : m_rootPath.as_ref();
                    if (!cp.empty()) {
                        action.kind = PendingAction::Kind::CopyText;
                        action.path = FormatNativePath(cp);
                    }
                } else if (hasSelItem && ui.ConsumeAction(KeyAction::Cut)) {
                    SetClipboardItem(ui, FileClipboardOp::Cut, m_selectedNodePath.as_ref());
                    ui.RequestRepaint(2);
                } else if (hasSelItem && ui.ConsumeAction(KeyAction::Copy)) {
                    SetClipboardItem(ui, FileClipboardOp::Copy, m_selectedNodePath.as_ref());
                    ui.RequestRepaint(2);
                } else if (canPaste && !m_rootPath.empty() && ui.ConsumeAction(KeyAction::Paste)) {
                    action.kind = PendingAction::Kind::PasteInto;
                    if (!hasSelItem) {
                        action.path = m_rootPath.clone();
                    } else if (m_selectedNodeIsDir) {
                        bool isCopyOfSelfOrAncestor = false;
                        if (pasteSourceClip.op == FileClipboardOp::Copy) {
                            for (keel::usize ci = 0u; ci < pasteSourceClip.paths.size(); ++ci) {
                                const keel::StringRef clipPath = pasteSourceClip.paths[ci].as_ref();
                                if (clipPath.empty()) {
                                    continue;
                                }
                                if (keel::ascii_equals_ignore_case(clipPath, m_selectedNodePath.as_ref()) ||
                                    keel::fs_same_file(clipPath, m_selectedNodePath.as_ref()) ||
                                    IsStrictSubpathIgnoreCase(clipPath, m_selectedNodePath.as_ref()) ||
                                    keel::fs_is_strict_subpath(clipPath, m_selectedNodePath.as_ref())) {
                                    isCopyOfSelfOrAncestor = true;
                                    break;
                                }
                            }
                        }
                        if (isCopyOfSelfOrAncestor) {
                            const keel::StringRef pdir = keel::path_dirname(m_selectedNodePath.as_ref());
                            action.path = keel::String::from(pdir.empty() ? m_rootPath.as_ref() : pdir);
                        } else {
                            action.path = m_selectedNodePath.clone();
                        }
                    } else {
                        const keel::StringRef fdir = keel::path_dirname(m_selectedNodePath.as_ref());
                        action.path = keel::String::from(fdir.empty() ? m_rootPath.as_ref() : fdir);
                    }
                } else if (hasSelItem && ui.ConsumeAction(KeyAction::Rename)) {
                    action.kind = PendingAction::Kind::StartRename;
                    action.path = m_selectedNodePath.clone();
                    action.name = m_selectedNodeName.clone();
                    action.isDir = m_selectedNodeIsDir;
                } else if (hasSelItem && ui.ConsumeKey(Key::Delete)) {
                    action.kind = PendingAction::Kind::StartDelete;
                    action.path = m_selectedNodePath.clone();
                    action.name = m_selectedNodeName.clone();
                    action.isDir = m_selectedNodeIsDir;
                } else if (ui.ConsumeKey(Key::F5)) {
                    m_needsReload = true;
                    ui.RequestRepaint(2);
                } else if (ActiveClipboard().op == FileClipboardOp::Cut && ui.ConsumeKey(Key::Escape)) {
                    ClearClipboard(ui);
                    ui.RequestRepaint(2);
                } else if (hasParentDir && ui.ConsumeKey(Key::Backspace)) {
                    action.kind = PendingAction::Kind::ChangeDir;
                    action.path = keel::String::from(parentDir);
                }
            }

            treeRawRes = tree.GetResponse();
            m_lastTreeBounds = treeRawRes.rect;
        }

        if (isBottomFilter && m_filterBarOpen) {
            if (auto botRow = Row(ui, {
                .padding = opts.windowLayout ? Padding::Symmetric(8.0f, 4.0f) : Padding::All(0.0f),
                .align = Alignment::Center,
                .width = SizeMode::Stretch
            })) {
                keel::discard(botRow);
                renderFilterInput(SizeMode::Stretch);
            }
        }

        constexpr keel::f32 kTreeHeaderHeightSm = 26.0f;
        const Rect treeRect = treeRawRes.rect;
        const keel::f32 hdrH = (kTreeHeaderHeightSm < treeRect.h) ? kTreeHeaderHeightSm : treeRect.h;
        const Rect hdrRect{treeRect.x, treeRect.y, treeRect.w, hdrH};
        const Rect bodyRect{
            treeRect.x,
            treeRect.y + hdrH,
            treeRect.w,
            (treeRect.h > hdrH) ? (treeRect.h - hdrH) : 0.0f
        };
        const Vec2 mousePos = ui.GetMousePos();

        Response hdrRes{};
        hdrRes.rect = hdrRect;
        hdrRes.rightClicked = treeRawRes.rightClicked &&
                              !itemRightClicked &&
                              hdrRect.w > 1.0f &&
                              hdrRect.h > 1.0f &&
                              hdrRect.Contains(mousePos);

        ui.PushId("fe_hdr_menu");
        if (auto hdrMenu = ContextMenuOnRightClick(ui, hdrRes, {.size = UiSize::Sm})) {
            emitViewSubmenus(hdrMenu, "Sort");
        }
        ui.PopId();

        Response bodyRes{};
        bodyRes.rect = bodyRect;
        bodyRes.rightClicked = treeRawRes.rightClicked &&
                               !itemRightClicked &&
                               !hdrRes.rightClicked &&
                               bodyRect.w > 1.0f &&
                               bodyRect.h > 1.0f &&
                               bodyRect.Contains(mousePos);

        ui.PushId("fe_bg_menu");
        if (auto bgMenu = ContextMenuOnRightClick(ui, bodyRes, {.size = UiSize::Sm})) {
            if (!opts.windowLayout && !opts.openRootSurfaceLabel.empty() && opts.onOpenRootSurface) {
                if (bgMenu.Item(opts.openRootSurfaceLabel, {.icon = Icon::Folder()})) {
                    action.kind = PendingAction::Kind::OpenRootSurface;
                }
                bgMenu.Separator();
            }
            if (opts.onExtendBackgroundTopMenu) {
                opts.onExtendBackgroundTopMenu(bgMenu, m_rootPath.as_ref());
            }
            if (bgMenu.Item(openRootInFmLbl, {
                .icon = Icon::ExternalLink(),
                .disabled = m_rootPath.empty() || !SupportsFileManagerReveal(ui)
            })) {
                action.kind = PendingAction::Kind::OpenExplorerDir;
                action.path = m_rootPath.clone();
            }
            if (bgMenu.Item("Paste", {
                .action = KeyAction::Paste,
                .disabled = m_rootPath.empty() || !canPaste
            })) {
                action.kind = PendingAction::Kind::PasteInto;
                action.path = m_rootPath.clone();
            }
            bgMenu.Separator();
            if (bgMenu.Item("Copy Folder Path", {
                .chord = copyPathChord,
                .icon = Icon::Copy(),
                .disabled = m_rootPath.empty()
            })) {
                action.kind = PendingAction::Kind::CopyText;
                action.path = FormatNativePath(m_rootPath.as_ref());
            }
            bgMenu.Separator();
            if (bgMenu.Item("New File...", {
                .icon = Icon::Plus(),
                .disabled = m_rootPath.empty()
            })) {
                action.kind = PendingAction::Kind::StartNewFile;
                action.path = m_rootPath.clone();
            }
            if (bgMenu.Item("New Folder...", {
                .icon = Icon::Folder(),
                .disabled = m_rootPath.empty()
            })) {
                action.kind = PendingAction::Kind::StartNewFolder;
                action.path = m_rootPath.clone();
            }
            if (bgMenu.Item("Refresh", {.chord = refreshChord, .icon = Icon::Refresh()})) {
                m_needsReload = true;
            }
            bgMenu.Separator();
            emitViewSubmenus(bgMenu, "Sort By");
        }
        ui.PopId();

        bool restoreTreeFocus = false;
        if (m_newFileOpen) {
            if (auto modal = Modal(ui, m_newFileOpen)) {
                if (auto card = Card(ui, {
                    .gap = 0.0f,
                    .padding = Padding::All(0.0f),
                    .width = 340.0f,
                    .surface = SurfaceRole::Window,
                    .clipChildren = true
                })) {
                    if (auto hb = HeaderBar(ui, {
                        .title = "Create New File",
                        .showWindowTitle = false,
                        .showWindowControls = false,
                        .bindToWindow = false,
                        .allowDrag = false,
                        .allowDoubleClickMaximize = false,
                        .size = UiSize::Sm
                    })) {
                        hb.Spacer();
                        if (hb.CaptionButton({.kind = WindowControlKind::Close, .tooltip = "Close (Esc)"})) {
                            m_newFileOpen = false;
                            restoreTreeFocus = true;
                        }
                    }
                    if (auto body = Column(ui, {.gap = 10.0f, .padding = Padding::All(14.0f), .width = SizeMode::Stretch})) {
                    const Response r = InputField(ui, m_newFileName, {
                        .placeholder = opts.newFilePlaceholder,
                        .selectAllOnFocus = true,
                        .size = UiSize::Sm
                    });
                    if (m_focusModalInput) {
                        ui.RequestFocus(r.id, FocusReason::Keyboard);
                        m_focusModalInput = false;
                    }
                    const keel::StringRef baseDir = m_createTargetDir.empty()
                        ? m_rootPath.as_ref()
                        : m_createTargetDir.as_ref();
                    const keel::StringRef trimmed = TrimAsciiWhitespace(m_newFileName.as_ref());
                    const keel::StringRef valErr = trimmed.empty()
                        ? keel::StringRef{}
                        : keel::path_validate_filename(trimmed);
                    const keel::String full = (!trimmed.empty() && valErr.empty() && !baseDir.empty())
                        ? keel::path_normalize(keel::path_join(baseDir, trimmed).as_ref())
                        : keel::String{};
                    const bool collision = !full.empty() && keel::fs_exists(full.as_ref());
                    if (!trimmed.empty() && !valErr.empty()) {
                        Text(ui, valErr, {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    } else if (collision) {
                        Text(ui, ui.Format("'{}' already exists in this folder.", trimmed), {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    }
                    const bool canCreate = !trimmed.empty() && valErr.empty() && !collision && !baseDir.empty();
                    bool create = r.submitted && canCreate;
                    if (auto row = Row(ui, {.gap = 8.0f, .justify = Justify::End})) {
                        if (Button(ui, "Cancel", {.size = UiSize::Sm, .style = ButtonStyle::Ghost})) {
                            m_newFileOpen = false;
                            restoreTreeFocus = true;
                        }
                        if (Button(ui, "Create", {
                            .disabled = !canCreate,
                            .size = UiSize::Sm,
                            .variant = UiVariant::Primary
                        })) {
                            create = true;
                        }
                    }
                    if (create && canCreate && !full.empty()) {
                        const keel::StringRef ext = keel::path_extension(full.as_ref());
                        const keel::StringRef initialText = opts.initialNewFileContent
                            ? opts.initialNewFileContent(full.as_ref(), ext)
                            : keel::StringRef{};
                        const keel::Error err = keel::fs_write_text(full.as_ref(), initialText);
                        if (!err.is_ok()) {
                            m_errorMsg = keel::String::from("Failed to create file");
                        } else {
                            m_errorMsg.clear();
                            m_selectedNodePath = full.clone();
                            m_selectedNodeName = keel::String::from(trimmed);
                            m_selectedNodeIsDir = false;
                            m_preserveSelectedPath = full.clone();
                            m_preserveWasRename = false;
                            ReloadRootPreservingExpansion(baseDir);
                            m_watcher.clear_dirty();
                            m_newFileOpen = false;
                            restoreTreeFocus = true;
                            if (opts.onFilesystemMutated) {
                                opts.onFilesystemMutated();
                            }
                            if (opts.onOpenFile && isEditable(full.as_ref(), ext)) {
                                opts.onOpenFile(full.as_ref());
                            }
                        }
                    }
                    }
                }
            }
        }

        if (m_newFolderOpen) {
            if (auto modal = Modal(ui, m_newFolderOpen)) {
                if (auto card = Card(ui, {
                    .gap = 0.0f,
                    .padding = Padding::All(0.0f),
                    .width = 340.0f,
                    .surface = SurfaceRole::Window,
                    .clipChildren = true
                })) {
                    if (auto hb = HeaderBar(ui, {
                        .title = "Create New Folder",
                        .showWindowTitle = false,
                        .showWindowControls = false,
                        .bindToWindow = false,
                        .allowDrag = false,
                        .allowDoubleClickMaximize = false,
                        .size = UiSize::Sm
                    })) {
                        hb.Spacer();
                        if (hb.CaptionButton({.kind = WindowControlKind::Close, .tooltip = "Close (Esc)"})) {
                            m_newFolderOpen = false;
                            restoreTreeFocus = true;
                        }
                    }
                    if (auto body = Column(ui, {.gap = 10.0f, .padding = Padding::All(14.0f), .width = SizeMode::Stretch})) {
                    const Response r = InputField(ui, m_newFolderName, {
                        .placeholder = "new_folder",
                        .selectAllOnFocus = true,
                        .size = UiSize::Sm
                    });
                    if (m_focusModalInput) {
                        ui.RequestFocus(r.id, FocusReason::Keyboard);
                        m_focusModalInput = false;
                    }
                    const keel::StringRef baseDir = m_createTargetDir.empty()
                        ? m_rootPath.as_ref()
                        : m_createTargetDir.as_ref();
                    const keel::StringRef trimmed = TrimAsciiWhitespace(m_newFolderName.as_ref());
                    const keel::StringRef valErr = trimmed.empty()
                        ? keel::StringRef{}
                        : keel::path_validate_filename(trimmed);
                    const keel::String full = (!trimmed.empty() && valErr.empty() && !baseDir.empty())
                        ? keel::path_normalize(keel::path_join(baseDir, trimmed).as_ref())
                        : keel::String{};
                    const bool collision = !full.empty() && keel::fs_exists(full.as_ref());
                    if (!trimmed.empty() && !valErr.empty()) {
                        Text(ui, valErr, {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    } else if (collision) {
                        Text(ui, ui.Format("'{}' already exists in this folder.", trimmed), {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    }
                    const bool canCreate = !trimmed.empty() && valErr.empty() && !collision && !baseDir.empty();
                    bool create = r.submitted && canCreate;
                    if (auto row = Row(ui, {.gap = 8.0f, .justify = Justify::End})) {
                        if (Button(ui, "Cancel", {.size = UiSize::Sm, .style = ButtonStyle::Ghost})) {
                            m_newFolderOpen = false;
                            restoreTreeFocus = true;
                        }
                        if (Button(ui, "Create", {
                            .disabled = !canCreate,
                            .size = UiSize::Sm,
                            .variant = UiVariant::Primary
                        })) {
                            create = true;
                        }
                    }
                    if (create && canCreate && !full.empty()) {
                        const keel::Error err = keel::fs_create_dir(full.as_ref());
                        if (!err.is_ok()) {
                            m_errorMsg = keel::String::from("Failed to create folder");
                        } else {
                            m_errorMsg.clear();
                            m_selectedNodePath = full.clone();
                            m_selectedNodeName = keel::String::from(trimmed);
                            m_selectedNodeIsDir = true;
                            m_preserveSelectedPath = full.clone();
                            m_preserveWasRename = false;
                            ReloadRootPreservingExpansion(baseDir);
                            m_watcher.clear_dirty();
                            m_newFolderOpen = false;
                            restoreTreeFocus = true;
                            if (opts.onFilesystemMutated) {
                                opts.onFilesystemMutated();
                            }
                        }
                    }
                    }
                }
            }
        }

        if (m_renameOpen) {
            if (auto modal = Modal(ui, m_renameOpen)) {
                if (auto card = Card(ui, {
                    .gap = 0.0f,
                    .padding = Padding::All(0.0f),
                    .width = 340.0f,
                    .surface = SurfaceRole::Window,
                    .clipChildren = true
                })) {
                    if (auto hb = HeaderBar(ui, {
                        .title = ui.Format("Rename '{}'", m_renameOldName),
                        .showWindowTitle = false,
                        .showWindowControls = false,
                        .bindToWindow = false,
                        .allowDrag = false,
                        .allowDoubleClickMaximize = false,
                        .size = UiSize::Sm
                    })) {
                        hb.Spacer();
                        if (hb.CaptionButton({.kind = WindowControlKind::Close, .tooltip = "Close (Esc)"})) {
                            m_renameOpen = false;
                            restoreTreeFocus = true;
                        }
                    }
                    if (auto body = Column(ui, {.gap = 10.0f, .padding = Padding::All(14.0f), .width = SizeMode::Stretch})) {
                    const Response r = InputField(ui, m_renameNewName, {
                        .placeholder = "New name...",
                        .selectAllOnFocus = true,
                        .size = UiSize::Sm
                    });
                    if (m_focusModalInput) {
                        ui.RequestFocus(r.id, FocusReason::Keyboard);
                        m_focusModalInput = false;
                    }
                    const keel::StringRef dir = keel::path_dirname(m_renameOldPath.as_ref());
                    const keel::StringRef trimmed = TrimAsciiWhitespace(m_renameNewName.as_ref());
                    const keel::StringRef valErr = trimmed.empty()
                        ? keel::StringRef{}
                        : keel::path_validate_filename(trimmed);
                    const keel::String dst = (!trimmed.empty() && valErr.empty())
                        ? keel::path_normalize(keel::path_join(dir, trimmed).as_ref())
                        : keel::String{};
                    const bool unchanged = (trimmed == m_renameOldName.as_ref());
                    const bool collision = !unchanged && !dst.empty() &&
                                           keel::fs_exists(dst.as_ref()) &&
                                           !keel::fs_same_file(m_renameOldPath.as_ref(), dst.as_ref());
                    if (!trimmed.empty() && !valErr.empty()) {
                        Text(ui, valErr, {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    } else if (collision) {
                        Text(ui, ui.Format("'{}' already exists in this folder.", trimmed), {
                            .role = TextRole::BodySmall,
                            .variant = UiVariant::Danger
                        });
                    }
                    const bool canCommit = !trimmed.empty() && !unchanged && valErr.empty() && !collision;
                    bool commit = r.submitted && canCommit;
                    if (auto row = Row(ui, {.gap = 8.0f, .justify = Justify::End})) {
                        if (Button(ui, "Cancel", {.size = UiSize::Sm, .style = ButtonStyle::Ghost})) {
                            m_renameOpen = false;
                        restoreTreeFocus = true;
                        }
                        if (Button(ui, "Rename", {
                            .disabled = !canCommit,
                            .size = UiSize::Sm,
                            .variant = UiVariant::Primary
                        })) {
                            commit = true;
                        }
                    }
                    if (commit && canCommit && !dst.empty()) {
                        const bool renameIsDir = keel::fs_is_dir(m_renameOldPath.as_ref());
                        const bool finalCollision =
                            keel::fs_exists(dst.as_ref()) &&
                            !keel::fs_same_file(m_renameOldPath.as_ref(), dst.as_ref());
                        if (finalCollision) {
                            m_errorMsg = keel::String::from(ui.Format("'{}' already exists", trimmed));
                        } else {
                            const keel::Error err = keel::fs_rename(m_renameOldPath.as_ref(), dst.as_ref());
                            if (!err.is_ok()) {
                                m_errorMsg = keel::String::from("Rename failed");
                            } else {
                                if (m_onPathRelocated) {
                                    m_onPathRelocated(m_renameOldPath.as_ref(), dst.as_ref(), renameIsDir);
                                }
                                UpdateClipboardOnRelocate(ui, m_renameOldPath.as_ref(), dst.as_ref(), renameIsDir);
                                m_selectedNodePath = dst.clone();
                                m_selectedNodeName = keel::String::from(trimmed);
                                m_selectedNodeIsDir = renameIsDir;
                                m_preserveSelectedPath = dst.clone();
                                m_preserveWasRename = true;
                                m_errorMsg.clear();
                                ReloadRootPreservingExpansion(dir);
                                m_watcher.clear_dirty();
                                if (opts.onFilesystemMutated) {
                                    opts.onFilesystemMutated();
                                }
                                ui.RequestRepaint(2);
                            }
                        }
                        m_renameOpen = false;
                        restoreTreeFocus = true;
                    }
                    }
                }
            }
        }

        if (m_deleteConfirmOpen) {
            if (auto modal = Modal(ui, m_deleteConfirmOpen)) {
                if (auto card = Card(ui, {
                    .gap = 0.0f,
                    .padding = Padding::All(0.0f),
                    .width = 360.0f,
                    .surface = SurfaceRole::Window,
                    .clipChildren = true
                })) {
                    if (auto hb = HeaderBar(ui, {
                        .title = m_deleteIsDir ? "Delete Folder" : "Delete File",
                        .showWindowTitle = false,
                        .showWindowControls = false,
                        .bindToWindow = false,
                        .allowDrag = false,
                        .allowDoubleClickMaximize = false,
                        .size = UiSize::Sm
                    })) {
                        hb.Spacer();
                        if (hb.CaptionButton({.kind = WindowControlKind::Close, .tooltip = "Close (Esc)"})) {
                            m_deleteConfirmOpen = false;
                            restoreTreeFocus = true;
                        }
                    }
                    if (auto body = Column(ui, {.gap = 10.0f, .padding = Padding::All(14.0f), .width = SizeMode::Stretch})) {
                    Text(
                        ui,
                        m_deleteIsDir
                            ? ui.Format("Delete folder '{}' and all of its contents?", m_deleteTargetName)
                            : ui.Format("Delete '{}'?", m_deleteTargetName),
                        {.role = TextRole::BodySmall, .variant = UiVariant::Secondary}
                    );
                    bool confirmDelete = false;
                    if (auto row = Row(ui, {.gap = 8.0f, .justify = Justify::End})) {
                        if (Button(ui, "Cancel", {.size = UiSize::Sm, .style = ButtonStyle::Ghost})) {
                            m_deleteConfirmOpen = false;
                        restoreTreeFocus = true;
                        }
                        const Response delBtn = Button(ui, "Delete", {
                            .size = UiSize::Sm,
                            .variant = UiVariant::Danger
                        });
                        if (m_focusModalInput) {
                            ui.RequestFocus(delBtn.id, FocusReason::Keyboard);
                            m_focusModalInput = false;
                        }
                        if (delBtn) {
                            confirmDelete = true;
                        }
                    }
                    if (!confirmDelete &&
                        !ui.GetOpenPopupId().IsValid() &&
                        (ui.ConsumeKey(Key::Enter) || ui.ConsumeKey(Key::NumpadEnter))) {
                        confirmDelete = true;
                    }
                    if (confirmDelete && !m_deleteTargetPath.empty()) {
                        const keel::Error err = m_deleteIsDir
                            ? keel::fs_remove_all(m_deleteTargetPath.as_ref())
                            : keel::fs_remove(m_deleteTargetPath.as_ref());
                        if (!err.is_ok()) {
                            m_errorMsg = keel::String::from("Delete failed");
                        } else {
                            if (m_onPathDeleted) {
                                m_onPathDeleted(m_deleteTargetPath.as_ref(), m_deleteIsDir);
                            }
                            ClearClipboardIfMatchesOrInside(ui, m_deleteTargetPath.as_ref());
                            if (!m_selectedNodePath.empty() &&
                                (keel::ascii_equals_ignore_case(m_selectedNodePath.as_ref(), m_deleteTargetPath.as_ref()) ||
                                 IsStrictSubpathIgnoreCase(m_deleteTargetPath.as_ref(), m_selectedNodePath.as_ref()))) {
                                m_selectedNodePath.clear();
                                m_selectedNodeName.clear();
                                m_selectedNodeIsDir = false;
                                m_selectedRowIdx = -1;
                                m_preserveSelectedPath.clear();
                            }
                            m_errorMsg.clear();
                            ReloadRootPreservingExpansion();
                            m_watcher.clear_dirty();
                            if (opts.onFilesystemMutated) {
                                opts.onFilesystemMutated();
                            }
                            ui.RequestRepaint(2);
                        }
                        m_deleteConfirmOpen = false;
                        restoreTreeFocus = true;
                    }
                    }
                }
            }
        }

        if (restoreTreeFocus && m_lastTreeId.IsValid()) {
            ui.RequestFocus(m_lastTreeId, FocusReason::Keyboard);
        }

        if (opts.windowLayout) {
            keel::usize dirCount = 0u;
            keel::usize fileCount = 0u;
            keel::u64 fileBytes = 0u;
            for (keel::usize i = 0u; i < m_rootChildren.size(); ++i) {
                const CachedDirNode& n = *m_rootChildren[i];
                if (!m_showHiddenFiles && IsHiddenEntry(n.name.as_ref())) {
                    continue;
                }
                if (!nameMatchesFilter(n.name.as_ref())) {
                    continue;
                }
                if (n.isDir) {
                    ++dirCount;
                } else {
                    ++fileCount;
                    fileBytes += n.sizeBytes;
                }
            }

            if (auto sb = StatusBar(ui, {.size = UiSize::Sm})) {
                sb.Segment({
                    .text = ui.Format(
                        "{} {}, {} {}",
                        dirCount,
                        dirCount == 1u ? "folder" : "folders",
                        fileCount,
                        fileCount == 1u ? "file" : "files"
                    ),
                    .priority = 10
                });
                sb.Separator();
                sb.Segment({
                    .text = FormatFileSize(fileBytes, false, arena),
                    .priority = 5
                });
                if (filterActive) {
                    sb.Separator();
                    sb.Segment({
                        .text = ui.Format("Filter: \"{}\"", filterQuery),
                        .priority = 0
                    });
                }
                sb.Spacer();
                if (!opts.windowMetricsText.empty()) {
                    sb.Segment({
                        .text = opts.windowMetricsText,
                        .priority = -1
                    });
                }
            }
        }
    }

    switch (action.kind) {
        case PendingAction::Kind::OpenRootSurface:
            if (opts.onOpenRootSurface) {
                opts.onOpenRootSurface();
            }
            break;
        case PendingAction::Kind::ChangeDir: {
            const keel::String normTarget = ClampPathToBoundary(action.path.as_ref(), normBoundary.as_ref());
            if (opts.onDirectoryChanged) {
                opts.onDirectoryChanged(normTarget.as_ref());
            }
            m_needsReload = true;
            break;
        }
        case PendingAction::Kind::OpenFile:
            if (opts.onOpenFile) {
                opts.onOpenFile(action.path.as_ref());
            }
            break;
        case PendingAction::Kind::StartNewFile: {
            m_createTargetDir = keel::move(action.path);
            const keel::StringRef seedDir = m_createTargetDir.empty()
                ? m_rootPath.as_ref()
                : m_createTargetDir.as_ref();
            m_newFileName = keel::path_suggest_default_name(
                seedDir,
                opts.defaultNewFileStem,
                opts.defaultNewFileExt,
                opts.alwaysNumberNewFile
            );
            m_errorMsg.clear();
            m_newFileOpen = true;
            m_focusModalInput = true;
            break;
        }
        case PendingAction::Kind::StartNewFolder: {
            m_createTargetDir = keel::move(action.path);
            const keel::StringRef seedDir = m_createTargetDir.empty()
                ? m_rootPath.as_ref()
                : m_createTargetDir.as_ref();
            m_newFolderName = keel::path_suggest_default_name(seedDir, "new_folder", {}, false);
            m_errorMsg.clear();
            m_newFolderOpen = true;
            m_focusModalInput = true;
            break;
        }
        case PendingAction::Kind::StartRename:
            m_renameOldPath = keel::move(action.path);
            m_renameOldName = keel::move(action.name);
            m_renameNewName = m_renameOldName.clone();
            m_errorMsg.clear();
            m_renameOpen = true;
            m_focusModalInput = true;
            break;
        case PendingAction::Kind::StartDelete:
            m_deleteTargetPath = keel::move(action.path);
            m_deleteTargetName = keel::move(action.name);
            m_deleteIsDir = action.isDir;
            m_errorMsg.clear();
            m_deleteConfirmOpen = true;
            m_focusModalInput = true;
            break;
        case PendingAction::Kind::PasteInto: {
            ExplorerPasteResult res = ExecutePaste(pasteSourceClip, action.path.as_ref());
            for (keel::usize i = 0u; i < res.items.size(); ++i) {
                const ExplorerPasteItem& item = res.items[i];
                if (item.wasMove && m_onPathRelocated) {
                    m_onPathRelocated(item.sourcePath.as_ref(), item.destPath.as_ref(), item.isDir);
                }
            }
            if (!res.ok) {
                m_errorMsg = keel::move(res.errorMsg);
                if (!res.items.empty()) {
                    ReloadRootPreservingExpansion();
                    m_watcher.clear_dirty();
                    if (opts.onFilesystemMutated) {
                        opts.onFilesystemMutated();
                    }
                    ui.RequestRepaint(2);
                }
            } else {
                m_errorMsg.clear();
                if (res.allNoop) {
                    if (pasteSourceClip.op == FileClipboardOp::Cut) {
                        ClearClipboard(ui);
                    }
                } else {
                    if (pasteSourceClip.op == FileClipboardOp::Cut) {
                        ClearClipboard(ui);
                    }
                    const ExplorerPasteItem& lastItem = res.items.back();
                    const keel::StringRef destParent = keel::path_dirname(lastItem.destPath.as_ref());
                    ReloadRootPreservingExpansion(destParent);
                    m_watcher.clear_dirty();
                    m_selectedNodePath = lastItem.destPath.clone();
                    m_selectedNodeName = keel::String::from(keel::path_basename(lastItem.destPath.as_ref()));
                    m_selectedNodeIsDir = lastItem.isDir;
                    m_pendingRevealPath = lastItem.destPath.clone();
                    m_pendingRevealRoot.clear();
                    if (opts.onFilesystemMutated) {
                        opts.onFilesystemMutated();
                    }
                }
                ui.RequestRepaint(2);
            }
            break;
        }
        case PendingAction::Kind::OpenExplorerDir:
            keel::discard(RevealInFileManager(ui, action.path.as_ref(), false));
            break;
        case PendingAction::Kind::RevealExplorerItem:
            keel::discard(RevealInFileManager(ui, action.path.as_ref(), true));
            break;
        case PendingAction::Kind::CopyText:
            ui.SetClipboardText(action.path.as_ref());
            break;
        case PendingAction::Kind::None:
        default:
            break;
    }
}

} // namespace guikit
