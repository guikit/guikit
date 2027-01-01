cmake_minimum_required(VERSION 3.21)
project(guikit VERSION 1.0.0 LANGUAGES CXX)

# Uniform C++20 standard when built standalone (targets propagate cxx_std_20 via target_compile_features)
if (PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)

    # Single-configuration generators (Ninja, Makefiles): default to Release
    if (NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    endif()
endif()

# Source files in UTF-8: MSVC otherwise assumes ANSI code page
if (MSVC)
    add_compile_options(/utf-8 /Zc:__cplusplus /MP)
endif()

# --- Build Options ---
option(GUIKIT_BUILD_EXAMPLES "Build GuiKit headless example application" ${PROJECT_IS_TOP_LEVEL})
option(GUIKIT_BUILD_TESTS "Build GuiKit unit tests" ${PROJECT_IS_TOP_LEVEL})
option(GUIKIT_INSTALL "Enable CMake install targets for GuiKit" ${PROJECT_IS_TOP_LEVEL})
option(GUIKIT_WITH_HIGHWAY "Enable Google Highway SIMD acceleration in guikit_core and bundled keel modules" ON)

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

if (GUIKIT_BUILD_TESTS)
    enable_testing()
endif()

# Resolve Google Highway target early so guikit_core, keel_compress, keel_imagefile, sw, and signal share it.
if (GUIKIT_WITH_HIGHWAY AND NOT TARGET hwy AND NOT KEEL_FREESTANDING AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    find_package(hwy QUIET CONFIG)
    set(_hwy_imported_usable ON)
    if (MSVC AND TARGET hwy::hwy)
        get_target_property(_hwy_cfgs hwy::hwy IMPORTED_CONFIGURATIONS)
        if ((CMAKE_CONFIGURATION_TYPES OR CMAKE_BUILD_TYPE STREQUAL "Debug") AND NOT "DEBUG" IN_LIST _hwy_cfgs)
            set(_hwy_imported_usable OFF)
        endif()
    endif()
    if (TARGET hwy::hwy AND _hwy_imported_usable AND NOT TARGET hwy)
        add_library(hwy ALIAS hwy::hwy)
    endif()
    if (NOT TARGET hwy)
        include(FetchContent)
        if (NOT DEFINED FETCHCONTENT_SOURCE_DIR_HIGHWAY)
            foreach(_hwy_cand
                "${CMAKE_CURRENT_SOURCE_DIR}/../build/_deps/highway-src"
                "${CMAKE_CURRENT_BINARY_DIR}/../_deps/highway-src"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/fft/build/_deps/highway-src"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/image/build/_deps/highway-src"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../keelcpp/vmath/build/_deps/highway-src"
            )
                if (EXISTS "${_hwy_cand}/hwy/highway.h")
                    get_filename_component(_hwy_abs "${_hwy_cand}" ABSOLUTE)
                    set(FETCHCONTENT_SOURCE_DIR_HIGHWAY "${_hwy_abs}" CACHE PATH "Local Highway checkout")
                    break()
                endif()
            endforeach()
        endif()
        set(HWY_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
        set(HWY_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(HWY_ENABLE_INSTALL ON CACHE BOOL "" FORCE)
        set(HWY_ENABLE_CONTRIB OFF CACHE BOOL "" FORCE)
        if (NOT POLICY CMP0218)
            set(_gk_saved_warn_dep "${CMAKE_WARN_DEPRECATED}")
            set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
        endif()
        FetchContent_Declare(
            highway
            GIT_REPOSITORY https://github.com/google/highway.git
            GIT_TAG        1.2.0
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(highway)
        if (NOT POLICY CMP0218 AND DEFINED _gk_saved_warn_dep AND NOT "${_gk_saved_warn_dep}" STREQUAL "")
            set(CMAKE_WARN_DEPRECATED "${_gk_saved_warn_dep}" CACHE BOOL "" FORCE)
        endif()
    endif()
    if (TARGET hwy)
        get_target_property(_gk_hwy_sys_inc hwy INTERFACE_INCLUDE_DIRECTORIES)
        if (_gk_hwy_sys_inc)
            set_property(TARGET hwy APPEND PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES ${_gk_hwy_sys_inc})
        endif()
        if (MSVC)
            foreach(_hwy_tgt hwy hwy_contrib hwy_test hwy_list_targets)
                if (TARGET ${_hwy_tgt})
                    get_target_property(_hwy_opts ${_hwy_tgt} COMPILE_OPTIONS)
                    if (_hwy_opts)
                        list(REMOVE_ITEM _hwy_opts "/EHs-c-" "-EHs-c-" "/EHs-" "/EHc-" "-EHs-" "-EHc-")
                        set_target_properties(${_hwy_tgt} PROPERTIES COMPILE_OPTIONS "${_hwy_opts}")
                    endif()
                endif()
            endforeach()
        endif()
    endif()
endif()

# Optimize standalone WebAssembly builds for compact binary size (-Oz + Link-Time Optimization)
if (EMSCRIPTEN AND PROJECT_IS_TOP_LEVEL)
    set(CMAKE_C_FLAGS_RELEASE "-Oz -flto -DNDEBUG" CACHE STRING "Emscripten C Release flags" FORCE)
    set(CMAKE_CXX_FLAGS_RELEASE "-Oz -flto -DNDEBUG" CACHE STRING "Emscripten CXX Release flags" FORCE)
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "-Oz -flto" CACHE STRING "Emscripten Release linker flags" FORCE)
endif()

# --- Threads (Cross-Platform) ---
if (NOT EMSCRIPTEN AND NOT KEEL_FREESTANDING AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    find_package(Threads REQUIRED)
endif()

# ==============================================================================
# 0. Dependency: keel (0BSD C++20 Foundation Library)
# ==============================================================================
if (NOT TARGET keel::keel)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/keel/CMakeLists.txt")
        if (GUIKIT_INSTALL)
            add_subdirectory(third_party/keel)
        else()
            add_subdirectory(third_party/keel EXCLUDE_FROM_ALL)
        endif()
    else()
        find_package(keel REQUIRED)
    endif()
endif()

if (NOT TARGET keel::json)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/json/CMakeLists.txt")
        set(KEEL_JSON_BUILD_TESTS OFF)
        if (GUIKIT_INSTALL)
            add_subdirectory(third_party/json)
        else()
            add_subdirectory(third_party/json EXCLUDE_FROM_ALL)
        endif()
    else()
        find_package(keel_json REQUIRED)
    endif()
endif()

if (NOT TARGET keel::compress)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/compress/CMakeLists.txt")
        set(KEEL_COMPRESS_BUILD_TESTS OFF)
        set(KEEL_COMPRESS_BUILD_BENCHMARKS OFF)
        set(KEEL_COMPRESS_WITH_HIGHWAY ${GUIKIT_WITH_HIGHWAY})
        if (GUIKIT_INSTALL)
            add_subdirectory(third_party/compress)
        else()
            add_subdirectory(third_party/compress EXCLUDE_FROM_ALL)
        endif()
    else()
        find_package(keel_compress QUIET)
    endif()
endif()

if (NOT TARGET keel::imagefile)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imagefile/CMakeLists.txt")
        set(KEEL_IMAGEFILE_BUILD_TESTS OFF)
        set(KEEL_IMAGEFILE_WITH_HIGHWAY ${GUIKIT_WITH_HIGHWAY})
        if (GUIKIT_INSTALL)
            add_subdirectory(third_party/imagefile)
        else()
            add_subdirectory(third_party/imagefile EXCLUDE_FROM_ALL)
        endif()
    else()
        find_package(keel_imagefile QUIET)
    endif()
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GuiKitGuidelines.cmake")

# ==============================================================================
# 1. Module: guikit::core
#    Context, LayoutSolver, Element, Theme, ICanvas, IPlatformWindow, MainWindow,
#    NullCanvas, Base Widgets & Panels
#    Zero external OS / Windowing / GPU / C-Library dependencies (Pure C++20 + keel)
# ==============================================================================
set(GUIKIT_CORE_SOURCES
    src/guikit/context.cpp
    src/guikit/app/automation.cpp
    src/guikit/app/main_window.cpp
    src/guikit/app/shell_controls.cpp
    src/guikit/backend/null_canvas.cpp
    src/guikit/backend/system_theme.cpp
    src/guikit/backend/text_compositor.cpp
    src/guikit/backend/vector_backend.cpp
    src/guikit/core/assets.cpp
    src/guikit/core/container_scope.cpp
    src/guikit/core/frame_metrics.cpp
    src/guikit/core/i18n.cpp
    src/guikit/core/i18n_locales.cpp
    src/guikit/core/response.cpp
    src/guikit/engine/control.cpp
    src/guikit/engine/damage_tracker.cpp
    src/guikit/engine/debug_inspector.cpp
    src/guikit/engine/focus_manager.cpp
    src/guikit/engine/hit_test_tree.cpp
    src/guikit/engine/overlay_manager.cpp
    src/guikit/engine/scrollbar.cpp
    src/guikit/engine/solver.cpp
    src/guikit/engine/state_store.cpp
    src/guikit/graphics/colormap.cpp
    src/guikit/graphics/draw_list.cpp
    src/guikit/graphics/icon.cpp
    src/guikit/graphics/image_cache.cpp
    src/guikit/input/drag_drop.cpp
    src/guikit/input/keymap_json.cpp
    src/guikit/input/viewport_input.cpp
    src/guikit/style/field_frame.cpp
    src/guikit/style/style_painter_bevel.cpp
    src/guikit/style/style_painter_surfaces.cpp
    src/guikit/style/style_painter_controls.cpp
    src/guikit/style/style_painter_navigation.cpp
    src/guikit/style/style_painter_terminal.cpp
    src/guikit/style/theme.cpp
    src/guikit/style/theme_json.cpp
    src/guikit/style/zone.cpp
    src/guikit/text/rich_text.cpp
    src/guikit/text/text_buffer.cpp
    src/guikit/text/text_document.cpp
    src/guikit/text/text_util.cpp
    src/guikit/layout/element.cpp
    src/guikit/layout/row.cpp
    src/guikit/layout/column.cpp
    src/guikit/layout/wrap.cpp
    src/guikit/layout/grid.cpp
    src/guikit/display/separator.cpp
    src/guikit/layout/spacer.cpp
    src/guikit/surfaces/accordion.cpp
    src/guikit/surfaces/activity_bar.cpp
    src/guikit/surfaces/bottom_panel.cpp
    src/guikit/surfaces/box.cpp
    src/guikit/surfaces/card.cpp
    src/guikit/surfaces/carousel.cpp
    src/guikit/surfaces/dock_area.cpp
    src/guikit/surfaces/dock_layout.cpp
    src/guikit/overlays/command_palette.cpp
    src/guikit/layout/split_view.cpp
    src/guikit/actions/breadcrumb.cpp
    src/guikit/fields/address_bar.cpp
    src/guikit/fields/path_address_bar.cpp
    src/guikit/fields/date_picker.cpp
    src/guikit/display/level_meter.cpp
    src/guikit/display/empty_state.cpp
    src/guikit/display/canvas_widget.cpp
    src/guikit/actions/pagination.cpp
    src/guikit/display/readout.cpp
    src/guikit/display/tag.cpp
    src/guikit/fields/tag_input.cpp
    src/guikit/overlays/context_menu.cpp
    src/guikit/overlays/file_picker_modal.cpp
    src/guikit/overlays/folder_picker_modal.cpp
    src/guikit/surfaces/find_bar.cpp
    src/guikit/surfaces/menu_bar.cpp
    src/guikit/overlays/modal.cpp
    src/guikit/overlays/popover.cpp
    src/guikit/layout/scroll_area.cpp
    src/guikit/views/scene.cpp
    src/guikit/views/console.cpp
    src/guikit/views/data_grid.cpp
    src/guikit/views/file_explorer.cpp
    src/guikit/surfaces/sidebar.cpp
    src/guikit/surfaces/status_bar.cpp
    src/guikit/surfaces/header_bar.cpp
    src/guikit/views/table.cpp
    src/guikit/surfaces/toolbar.cpp
    src/guikit/views/tree_view.cpp
    src/guikit/actions/button.cpp
    src/guikit/actions/menu_button.cpp
    src/guikit/actions/split_button.cpp
    src/guikit/controls/checkbox.cpp
    src/guikit/fields/color_picker.cpp
    src/guikit/display/heading.cpp
    src/guikit/display/histogram.cpp
    src/guikit/display/image.cpp
    src/guikit/views/image_view.cpp
    src/guikit/fields/input_field.cpp
    src/guikit/controls/hybrid_slider.cpp
    src/guikit/controls/knob.cpp
    src/guikit/views/markdown.cpp
    src/guikit/views/markdown_parser.cpp
    src/guikit/display/progress_bar.cpp
    src/guikit/controls/radio.cpp
    src/guikit/controls/range_slider.cpp
    src/guikit/actions/segmented.cpp
    src/guikit/fields/select.cpp
    src/guikit/fields/select_multi.cpp
    src/guikit/actions/sidebar_menu.cpp
    src/guikit/controls/slider.cpp
    src/guikit/fields/spin_box.cpp
    src/guikit/controls/switch.cpp
    src/guikit/actions/tab_bar.cpp
    src/guikit/display/text.cpp
    src/guikit/fields/text_area.cpp
    src/guikit/fields/text_area_highlight.cpp
    src/guikit/fields/text_area_input.cpp
    src/guikit/fields/text_area_languages.cpp
    src/guikit/fields/text_area_layout.cpp
    src/guikit/fields/text_area_render.cpp
    src/guikit/fields/text_area_search.cpp
    src/guikit/overlays/toast.cpp
    src/guikit/testing/test_driver.cpp
)

file(GLOB_RECURSE GUIKIT_EMBEDDED_ASSET_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/*"
)
set(GUIKIT_GENERATED_ASSETS_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_assets.cpp")

add_custom_command(
    OUTPUT "${GUIKIT_GENERATED_ASSETS_CPP}"
    COMMAND "${CMAKE_COMMAND}"
        "-DASSETS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "-DOUTPUT_FILE=${GUIKIT_GENERATED_ASSETS_CPP}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateEmbeddedAssets.cmake"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateEmbeddedAssets.cmake"
        ${GUIKIT_EMBEDDED_ASSET_FILES}
    COMMENT "Embedding GuiKit assets into C++ binary (Native + WASM)"
    VERBATIM
)

set(_GUIKIT_CORE_USE_HWY OFF)
if (GUIKIT_WITH_HIGHWAY AND TARGET hwy)
    set(_GUIKIT_CORE_USE_HWY ON)
    list(APPEND GUIKIT_CORE_SOURCES src/guikit/graphics/graphics_highway.cpp)
endif()

add_library(guikit_core STATIC
    ${GUIKIT_CORE_SOURCES}
    "${GUIKIT_GENERATED_ASSETS_CPP}"
)
add_library(guikit::core ALIAS guikit_core)
set_target_properties(guikit_core PROPERTIES EXPORT_NAME core)

target_compile_features(guikit_core PUBLIC cxx_std_20)
target_compile_options(guikit_core PUBLIC
    $<$<CXX_COMPILER_ID:MSVC>:/utf-8 /Zc:__cplusplus>
)
target_include_directories(guikit_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(guikit_core PUBLIC keel::keel keel::json)
set(GUIKIT_HAS_KEEL_IMAGEFILE OFF)
if (_GUIKIT_CORE_USE_HWY)
    target_link_libraries(guikit_core PRIVATE hwy)
    target_compile_definitions(guikit_core PRIVATE GUIKIT_WITH_HIGHWAY=1)
    if (MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set_source_files_properties(src/guikit/graphics/graphics_highway.cpp PROPERTIES COMPILE_OPTIONS "/wd4127;/bigobj")
    endif()
endif()
if (TARGET keel::imagefile)
    target_link_libraries(guikit_core PRIVATE keel::imagefile)
    target_compile_definitions(guikit_core PRIVATE GUIKIT_HAS_KEEL_IMAGEFILE=1)
    set(GUIKIT_HAS_KEEL_IMAGEFILE ON)
endif()

set(_GUIKIT_STANDALONE_HEADERS ${GUIKIT_BUILD_TESTS})
if (KEEL_FREESTANDING OR CMAKE_SYSTEM_NAME STREQUAL "Generic")
    set(_GUIKIT_STANDALONE_HEADERS OFF)
endif()

guikit_enforce_guidelines(guikit_core
    HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
    ALLOWED_ANGLE_PREFIXES "hwy/"
    STANDALONE_HEADERS ${_GUIKIT_STANDALONE_HEADERS}
    TEST_NAME guikit_header_purity_scan
)

# ==============================================================================
# 2. Umbrella Target: guikit::guikit (INTERFACE)
# ==============================================================================
add_library(guikit INTERFACE)
add_library(guikit::guikit ALIAS guikit)
target_link_libraries(guikit INTERFACE guikit::core)

# --- Examples ---
if (GUIKIT_BUILD_EXAMPLES AND NOT EMSCRIPTEN AND NOT ANDROID AND NOT KEEL_FREESTANDING AND NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    add_executable(guikit_headless
        examples/headless/main.cpp
    )
    target_link_libraries(guikit_headless PRIVATE guikit::core)
    guikit_enforce_guidelines(guikit_headless)
endif()

# --- CMake Install Rules ---
if (GUIKIT_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    install(TARGETS guikit_core guikit
        EXPORT guikitTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    )
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/guikit"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )
    install(EXPORT guikitTargets
        FILE guikitTargets.cmake
        NAMESPACE guikit::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/guikit"
    )
    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/guikitConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/guikitConfig.cmake"
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/guikit"
    )
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/guikitConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/guikitConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/guikitConfigVersion.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GuiKitGuidelines.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateEmbeddedAssets.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/guikit"
    )
endif()

# --- Unit Tests ---
if (GUIKIT_BUILD_TESTS)
    add_executable(test_core
        tests/test_core.cpp
    )
    target_link_libraries(test_core PRIVATE guikit::core)
    guikit_enforce_guidelines(test_core)
    add_test(NAME core COMMAND test_core)

    add_executable(test_text_document
        tests/test_text_document.cpp
    )
    target_link_libraries(test_text_document PRIVATE guikit::core)
    guikit_enforce_guidelines(test_text_document)
    add_test(NAME text_document COMMAND test_text_document)

    add_executable(test_layout
        tests/test_layout.cpp
    )
    target_link_libraries(test_layout PRIVATE guikit::core)
    guikit_enforce_guidelines(test_layout)
    add_test(NAME layout COMMAND test_layout)

    add_executable(test_context
        tests/test_context.cpp
    )
    target_link_libraries(test_context PRIVATE guikit::core)
    if (MSVC)
        target_link_options(test_context PRIVATE /STACK:4194304)
    endif()
    # test_context intentionally exercises duck-typed std::string / std::vector interop
    keel_enforce_guidelines(test_context BAN_STL OFF)
    add_test(NAME context COMMAND test_context)

    add_executable(test_automation
        tests/test_automation.cpp
    )
    target_link_libraries(test_automation PRIVATE guikit::core)
    keel_enforce_guidelines(test_automation WARNINGS_AS_ERRORS OFF)
    add_test(NAME automation COMMAND test_automation)

    add_executable(test_guikit_header_purity
        tests/test_header_purity.cpp
    )
    target_link_libraries(test_guikit_header_purity PRIVATE guikit::core)
    keel_enforce_guidelines(test_guikit_header_purity WARNINGS_AS_ERRORS ON)
    add_test(NAME guikit_header_purity COMMAND test_guikit_header_purity)

    add_executable(test_doc_snippets
        tests/test_doc_snippets.cpp
    )
    target_link_libraries(test_doc_snippets PRIVATE guikit::guikit)
    guikit_enforce_guidelines(test_doc_snippets)
    add_test(NAME doc_snippets COMMAND test_doc_snippets)

    add_test(
        NAME guikit_guidelines_self_test
        COMMAND ${CMAKE_COMMAND}
            "-DCHECK_SCRIPT=${_KEEL_GUIDELINES_CMAKE_DIR}/KeelCheckGuidelines.cmake"
            "-DSCRATCH_ROOT=${CMAKE_CURRENT_BINARY_DIR}/guidelines_self_test"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_guidelines_enforcement.cmake"
    )

    add_test(
        NAME guikit_style_architecture_guard
        COMMAND ${CMAKE_COMMAND}
            "-DGUIKIT_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_style_architecture_guard.cmake"
    )
endif()
