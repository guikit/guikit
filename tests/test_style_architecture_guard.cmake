# Automated Design-System Architecture Guard
# Ensures zero ad-hoc theme/chrome branching inside widget/panel/view/layout implementations
# and shared control helpers (`field_frame.cpp`, `scrollbar.cpp`).
# All visual chrome physics must be delegated through IStylePainter (`theme.Painter()`).

if(NOT DEFINED GUIKIT_ROOT OR NOT EXISTS "${GUIKIT_ROOT}")
    message(FATAL_ERROR "GUIKIT_ROOT must point to the guikit source directory")
endif()

set(WIDGET_DIRS
    "${GUIKIT_ROOT}/src/guikit/layout"
    "${GUIKIT_ROOT}/src/guikit/actions"
    "${GUIKIT_ROOT}/src/guikit/fields"
    "${GUIKIT_ROOT}/src/guikit/controls"
    "${GUIKIT_ROOT}/src/guikit/surfaces"
    "${GUIKIT_ROOT}/src/guikit/overlays"
    "${GUIKIT_ROOT}/src/guikit/display"
    "${GUIKIT_ROOT}/src/guikit/views"
)

set(EXTRA_GUARDED_FILES
    "${GUIKIT_ROOT}/src/guikit/style/field_frame.cpp"
    "${GUIKIT_ROOT}/src/guikit/engine/scrollbar.cpp"
)

set(FORBIDDEN_PATTERNS
    "theme\\.chrome\\."
    "(\\.|->)chromeStyle([^A-Za-z0-9_]|$)"
    "(^|[^A-Za-z0-9_])ThemePreset::"
    "(^|[^A-Za-z0-9_])ChromeStyle::"
    "(^|[^A-Za-z0-9_])FrameTreatment::"
    "(^|[^A-Za-z0-9_])FieldTreatment::"
    "(^|[^A-Za-z0-9_])FieldButtonStyle::"
    "(^|[^A-Za-z0-9_])FocusStyle::"
    "(^|[^A-Za-z0-9_])SelectionHighlightStyle::"
    "(^|[^A-Za-z0-9_])DividerStyle::"
    "(^|[^A-Za-z0-9_])CheckControlStyle::"
    "(^|[^A-Za-z0-9_])ProgressFillStyle::"
    "(^|[^A-Za-z0-9_])TabBarChrome::"
    "(^|[^A-Za-z0-9_])BadgeShape::"
    "(^|[^A-Za-z0-9_])SliderThumbShape::"
    "(^|[^A-Za-z0-9_])SliderTrackStyle::"
    "(^|[^A-Za-z0-9_])DisabledTextStyle::"
    "(^|[^A-Za-z0-9_])ScrollbarChromeStyle::"
    "14695981039346656037"
    "1099511628211"
    "detail::Hash(Bytes|StringView|Int64|Val|Args)"
    "\\.shortcut[ \t]*=[ \t]*\""
    "ConsumeShortcut\\([^)]*,"
    "guikit/core/(types|sinks|input_types|keymap|drag_drop|text_document|text_buffer|rich_text|text_util|node|solver|damage_tracker|hit_test_tree|focus_manager|overlay_manager|state_store|debug_inspector|control|scrollbar|main_window|shell_controls|element|image_cache|pixel_grid|zone)\\.hpp"
    "guikit/style/(tokens|chrome_tokens)\\.hpp"
    "using[ \t]+(Align|Action|WidgetResponse|ButtonResponse|UiStyle|TextLines|BoxScope)[ \t]*="
    "(^|[^A-Za-z0-9_])(GUIKIT_LIFETIME_POINTER|StringTagListSink|TagItemListSink|TreeFilterSink|FromIndexLike)([^A-Za-z0-9_]|$)"
    "\\.has_target\\("
    "Optional<[^>]*Sink>"
)

set(ALL_GUARDED_FILES "")

foreach(dir IN LISTS WIDGET_DIRS)
    if(NOT EXISTS "${dir}")
        message(FATAL_ERROR "Expected element class directory missing: ${dir}")
    endif()
    file(GLOB_RECURSE files "${dir}/*.cpp" "${dir}/*.hpp")
    list(APPEND ALL_GUARDED_FILES ${files})
endforeach()

foreach(extra_file IN LISTS EXTRA_GUARDED_FILES)
    if(NOT EXISTS "${extra_file}")
        message(FATAL_ERROR "Expected guarded file missing: ${extra_file}")
    endif()
    list(APPEND ALL_GUARDED_FILES "${extra_file}")
endforeach()

set(VIOLATIONS "")
set(SCANNED_COUNT 0)

foreach(file IN LISTS ALL_GUARDED_FILES)
    math(EXPR SCANNED_COUNT "${SCANNED_COUNT} + 1")
    file(STRINGS "${file}" lines ENCODING UTF-8)
    set(line_num 0)
    foreach(line IN LISTS lines)
        math(EXPR line_num "${line_num} + 1")
        # Ignore pure single-line comments
        if(line MATCHES "^[ \t]*//")
            continue()
        endif()
        foreach(pat IN LISTS FORBIDDEN_PATTERNS)
            if(line MATCHES "${pat}")
                file(RELATIVE_PATH rel "${GUIKIT_ROOT}" "${file}")
                string(APPEND VIOLATIONS "  ${rel}:${line_num}: matched '${pat}' -> ${line}\n")
            endif()
        endforeach()
    endforeach()
endforeach()

if(SCANNED_COUNT LESS 35)
    message(FATAL_ERROR "Expected at least 35 guarded source files, only scanned ${SCANNED_COUNT}")
endif()

if(NOT "${VIOLATIONS}" STREQUAL "")
    message(FATAL_ERROR
        "Design-System Architecture Guard FAILED!\n"
        "Direct chrome/preset checks are forbidden inside element implementations; route visual physics through theme.Painter() (IStylePainter):\n"
        "${VIOLATIONS}"
    )
endif()

message(STATUS "GuiKit Style Architecture Guard passed (${SCANNED_COUNT} files scanned, 0 violations).")
