#include "guikit/overlays/folder_picker_modal.hpp"

#include "guikit/actions/button.hpp"
#include "guikit/backend/system_dialogs.hpp"
#include "guikit/display/empty_state.hpp"
#include "guikit/display/heading.hpp"
#include "guikit/display/tag.hpp"
#include "guikit/display/text.hpp"
#include "guikit/fields/input_field.hpp"
#include "guikit/layout/column.hpp"
#include "guikit/layout/row.hpp"
#include "guikit/layout/scroll_area.hpp"
#include "guikit/overlays/modal.hpp"
#include "guikit/surfaces/card.hpp"
#include "guikit/surfaces/header_bar.hpp"
#include "keel/algo.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/utf8.h"

namespace guikit {

namespace {

[[nodiscard]] keel::StringRef trimFolderNameWhitespace(keel::StringRef s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s = s.substr(1u);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s = s.substr(0u, s.size() - 1u);
    }
    return s;
}

} // namespace

void FolderPickerModal::Open(keel::StringRef initialDir, FolderPickerModalOptions opts) {
    m_open = true;
    m_title = opts.title.empty() ? keel::String::from("Choose Folder") : keel::String::from(opts.title);
    m_selectLabel = opts.selectLabel.empty() ? keel::String::from("Select Folder") : keel::String::from(opts.selectLabel);
    m_rootBoundary = opts.rootBoundary.empty() ? keel::String{} : NormalizePathOrExpandTilde(opts.rootBoundary);
    m_showHiddenFiles = opts.showHiddenFiles;
    m_dir.clear();
    m_pathInput.clear();
    m_selectedPath.clear();
    m_subdirs.clear();
    m_newDirMode = false;
    m_newDirName.clear();
    m_error.clear();

    const keel::StringRef fallbackRoot = !m_rootBoundary.empty() ? m_rootBoundary.as_ref() : keel::StringRef("/");
    const keel::String clampedStart = initialDir.empty()
        ? keel::String::from(fallbackRoot)
        : ClampPathToBoundary(initialDir, m_rootBoundary.as_ref());
    if (!Navigate(clampedStart.as_ref()) && clampedStart.as_ref() != fallbackRoot) {
        keel::discard(Navigate(fallbackRoot));
    }
}

bool FolderPickerModal::Navigate(keel::StringRef dirPath) {
    const keel::StringRef trimmed = trimFolderNameWhitespace(dirPath);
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
        m_error = keel::format("Folder must stay within '{}'", m_rootBoundary);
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
    m_selectedPath.clear();
    m_error.clear();
    m_subdirs.clear();

    keel::discard(keel::fs_read_dir(m_dir.as_ref(), [&](const keel::DirEntry& ent) -> bool {
        if (!ent.is_dir || ent.name == "." || ent.name == "..") {
            return true;
        }
        if (!m_showHiddenFiles && !ent.name.empty() && ent.name[0u] == '.') {
            return true;
        }
        m_subdirs.push_back(keel::String::from(ent.name));
        return true;
    }));
    keel::sort(m_subdirs.begin(), m_subdirs.end(), [](const keel::String& a, const keel::String& b) {
        const keel::i32 ci = keel::ascii_compare_ignore_case(a.as_ref(), b.as_ref());
        return (ci != 0) ? (ci < 0) : (a < b);
    });
    return true;
}

void FolderPickerModal::Render(Context& ui, SelectCallback onSelected) {
    keel::String pendingNav{};
    keel::String pendingSelect{};

    if (auto modal = Modal(ui, m_open)) {
        if (auto card = Card(ui, {
            .gap = 0.0f,
            .padding = Padding::All(0.0f),
            .width = 480.0f,
            .surface = SurfaceRole::Window,
            .clipChildren = true
        })) {
            if (auto hb = HeaderBar(ui, {
                .title = m_title.as_ref(),
                .icon = Icon::Folder(),
                .showWindowTitle = false,
                .showWindowControls = false,
                .bindToWindow = false,
                .allowDrag = false,
                .allowDoubleClickMaximize = false,
                .size = UiSize::Sm
            })) {
                hb.Spacer();
                if (hb.CaptionButton({.kind = WindowControlKind::Close, .tooltip = "Close (Esc)"})) {
                    m_open = false;
                }
            }
            if (auto body = Column(ui, {.gap = 10.0f, .padding = Padding::All(14.0f), .width = SizeMode::Stretch})) {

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

            if (m_newDirMode) {
                const keel::StringRef trimmed = trimFolderNameWhitespace(m_newDirName.as_ref());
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

            if (!m_error.empty()) {
                Tag(ui, m_error.as_ref(), {
                    .size = UiSize::Sm,
                    .variant = UiVariant::Danger
                });
            }

            if (auto list = ScrollArea(ui, {
                .gap = 2.0f,
                .padding = Padding::All(4.0f),
                .width = SizeMode::Stretch,
                .height = 240.0f,
                .border = {.width = 1.0f},
                .size = UiSize::Sm
            })) {
                if (m_subdirs.empty()) {
                    keel::discard(EmptyState(ui, "No subfolders", {.size = UiSize::Sm}));
                } else {
                    for (keel::usize i = 0u; i < m_subdirs.size(); ++i) {
                        const keel::String& name = m_subdirs[i];
                        const keel::String full = keel::path_normalize(
                            keel::path_join_buf(m_dir.as_ref(), name.as_ref()).as_ref()
                        );
                        auto scopeId = ui.IdScope(full.as_ref());
                        const bool selected = (m_selectedPath == full);
                        const Response btn = Button(ui, {
                            .text = name.as_ref(),
                            .icon = Icon::Folder(),
                            .align = Alignment::Start,
                            .active = selected,
                            .size = UiSize::Sm,
                            .width = SizeMode::Stretch,
                            .style = selected ? ButtonStyle::Soft : ButtonStyle::Ghost,
                            .variant = selected ? UiVariant::Primary : UiVariant::Default
                        });
                        if (btn.doubleClicked) {
                            pendingNav = full.clone();
                        } else if (btn.clicked) {
                            m_selectedPath = full.clone();
                        }
                    }
                }
            }

            const keel::StringRef chosenPreview = !m_selectedPath.empty()
                ? m_selectedPath.as_ref()
                : m_dir.as_ref();
            if (!chosenPreview.empty()) {
                Text(ui, chosenPreview, {
                    .role = TextRole::BodySmall,
                    .variant = UiVariant::Muted
                });
            }

            if (auto actions = Row(ui, {
                .gap = 8.0f,
                .justify = Justify::End,
                .width = SizeMode::Stretch
            })) {
                if (Button(ui, "Cancel", {.style = ButtonStyle::Ghost})) {
                    m_open = false;
                }
                if (Button(ui, m_selectLabel.as_ref(), {
                    .disabled = chosenPreview.empty(),
                    .variant = UiVariant::Primary
                })) {
                    pendingSelect = keel::String::from(chosenPreview);
                    modal.Close();
                }
            }
            }
        }
    }

    if (!pendingNav.empty()) {
        keel::discard(Navigate(pendingNav.as_ref()));
    }
    if (!pendingSelect.empty()) {
        m_open = false;
        if (onSelected) {
            onSelected(pendingSelect.as_ref());
        }
    }
}

} // namespace guikit
