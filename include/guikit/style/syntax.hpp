#pragma once

#include "guikit/graphics/color.hpp"
#include "guikit/style/palette.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"

namespace guikit {

struct UiTheme;

/// Represents a styled span of bytes/characters within a single line for syntax or terminal highlighting.
struct TextSpan {
    keel::u32 startCol{0}; ///< Zero-based byte offset within the line
    keel::u32 length{0};   ///< Byte length of this token/span
    Color color{};         ///< Foreground ink color for this span
};

/// Signature for custom line highlighter function: invoked only for currently visible lines.
using SyntaxHighlighter = void (*)(
    keel::StringRef lineText,
    keel::usize lineIndex,
    keel::Array<TextSpan>& outSpans,
    const UiTheme& theme
);

/// Configurable syntax highlighting rules and token dictionary.
/// Supports custom keywords, types, builtins, comments, strings, numbers, preprocessor directives,
/// section headers, MATLAB transpose disambiguation, JSON keys, code folding, and color palette overrides.
struct SyntaxConfig {
    bool enabled{false};                                        ///< Whether rule-based syntax highlighting is active
    keel::StringRef languageName{"Plain Text"};                 ///< Language display name in status bar
    keel::ArrayRef<keel::StringRef> keywords{};                 ///< Control flow / language keywords
    keel::ArrayRef<keel::StringRef> types{};                    ///< Built-in and library type identifiers
    keel::ArrayRef<keel::StringRef> builtins{};                 ///< Built-in standard library functions / constants
    keel::ArrayRef<keel::StringRef> foldOpenKeywords{};         ///< Block opening keywords (e.g. function, if, for in MATLAB)
    keel::ArrayRef<keel::StringRef> foldCloseKeywords{};        ///< Block closing keywords (e.g. end in MATLAB)
    keel::StringRef lineComment{"//"};                          ///< Single-line comment prefix (empty to disable)
    keel::StringRef lineCommentKeyword{};                       ///< Optional word-delimited line comment keyword (e.g. "rem" in Batch)
    keel::StringRef sectionPrefix{};                            ///< Section header prefix (e.g. "%%" in MATLAB)
    keel::StringRef blockCommentStart{"/*"};                    ///< Block comment opening delimiter (e.g. "/*" or "%{")
    keel::StringRef blockCommentEnd{"*/"};                      ///< Block comment closing delimiter (e.g. "*/" or "%}")
    char preprocessorPrefix{'#'};                               ///< Preprocessor line prefix ('\0' to disable)
    bool highlightStrings{true};                                ///< Highlight "..." and '...' literals
    bool highlightNumbers{true};                                ///< Highlight numeric literals (42, 3.14f, 0xFF, 1e-6i)
    bool highlightFunctions{true};                              ///< Highlight identifiers followed by '('
    bool highlightPunctuation{true};                            ///< Highlight operators and punctuation
    bool transposeApostrophe{false};                            ///< Disambiguate MATLAB transpose A' / VHDL clk'event from 'string' literal
    bool highlightJsonKeys{false};                              ///< Distinguish JSON object keys ("key":) from string values
    bool caseInsensitiveKeywords{false};                        ///< Case-insensitive keyword/type/builtin/fold matching (SQL, VHDL, CMake)
    bool backtickStrings{false};                                ///< Highlight `...` template / raw string literals (JS/TS, Go, Shell)
    bool singleQuoteStrings{true};                              ///< Highlight '...' literals (false for JSON, Verilog, Swift, CMake)
    bool rustLifetimes{false};                                  ///< Disambiguate Rust lifetimes ('a, 'static) from char literals ('x')
    bool allowHyphenInIdentifiers{false};                       ///< Allow '-' inside identifiers (CSS properties, XML attrs, YAML keys)
    bool highlightUnquotedKeys{false};                          ///< Highlight unquoted identifier before ': ' as key/property (YAML, CSS)
    bool highlightMarkupTags{false};                            ///< Highlight XML/HTML/SVG tags, attributes, CDATA, and entities (&amp;)
    keel::Optional<SyntaxPalette> palette{keel::kNullOpt};      ///< Optional custom color palette override

    /// Built-in C / C++20 syntax preset.
    [[nodiscard]] static SyntaxConfig Cpp() noexcept;

    /// Built-in MATLAB / Octave DSP & scientific computing syntax preset.
    [[nodiscard]] static SyntaxConfig Matlab() noexcept;

    /// Built-in JSON / JSONC configuration syntax preset.
    [[nodiscard]] static SyntaxConfig Json() noexcept;

    /// Built-in Python 3 syntax preset.
    [[nodiscard]] static SyntaxConfig Python() noexcept;

    /// Built-in Rust syntax preset (with lifetime disambiguation).
    [[nodiscard]] static SyntaxConfig Rust() noexcept;

    /// Built-in TypeScript / TSX syntax preset.
    [[nodiscard]] static SyntaxConfig TypeScript() noexcept;

    /// Built-in JavaScript / JSX syntax preset.
    [[nodiscard]] static SyntaxConfig JavaScript() noexcept;

    /// Built-in GLSL / WGSL shader syntax preset.
    [[nodiscard]] static SyntaxConfig Glsl() noexcept;

    /// Built-in Go syntax preset.
    [[nodiscard]] static SyntaxConfig Go() noexcept;

    /// Built-in C# syntax preset.
    [[nodiscard]] static SyntaxConfig CSharp() noexcept;

    /// Built-in Java syntax preset.
    [[nodiscard]] static SyntaxConfig Java() noexcept;

    /// Built-in Kotlin syntax preset.
    [[nodiscard]] static SyntaxConfig Kotlin() noexcept;

    /// Built-in Swift syntax preset.
    [[nodiscard]] static SyntaxConfig Swift() noexcept;

    /// Built-in Verilog / SystemVerilog HDL syntax preset.
    [[nodiscard]] static SyntaxConfig Verilog() noexcept;

    /// Built-in VHDL HDL syntax preset (case-insensitive, attribute apostrophe aware).
    [[nodiscard]] static SyntaxConfig Vhdl() noexcept;

    /// Built-in Lua syntax preset.
    [[nodiscard]] static SyntaxConfig Lua() noexcept;

    /// Built-in CMake script syntax preset (case-insensitive).
    [[nodiscard]] static SyntaxConfig Cmake() noexcept;

    /// Built-in Bash / POSIX Shell syntax preset.
    [[nodiscard]] static SyntaxConfig Shell() noexcept;

    /// Built-in PowerShell (.ps1 / .psm1 / .psd1) syntax preset (case-insensitive, <# ... #> block comments).
    [[nodiscard]] static SyntaxConfig PowerShell() noexcept;

    /// Built-in Windows Batch / CMD (.bat / .cmd) syntax preset (case-insensitive, :: and REM comments).
    [[nodiscard]] static SyntaxConfig Batch() noexcept;

    /// Built-in SQL syntax preset (case-insensitive).
    [[nodiscard]] static SyntaxConfig Sql() noexcept;

    /// Built-in YAML / TOML / INI configuration syntax preset.
    [[nodiscard]] static SyntaxConfig Yaml() noexcept;

    /// Built-in CSS / SCSS stylesheet syntax preset.
    [[nodiscard]] static SyntaxConfig Css() noexcept;

    /// Built-in XML / HTML / SVG / BPMN markup syntax preset.
    [[nodiscard]] static SyntaxConfig Xml() noexcept;

    /// Resolves a Markdown / language identifier tag (e.g. "cpp", "rs", "sv", "vhdl", "kt", "swift", "css", "xml") to a SyntaxConfig preset.
    [[nodiscard]] static SyntaxConfig ForLanguage(keel::StringRef langTag) noexcept;

    /// Resolves a filename or path (e.g. "alu.sv", "CMakeLists.txt", "styles.css", "process.bpmn") to a SyntaxConfig preset (Plain() if unknown).
    [[nodiscard]] static SyntaxConfig ForFilename(keel::StringRef filenameOrPath) noexcept;

    /// Plain text (no syntax highlighting).
    [[nodiscard]] static constexpr SyntaxConfig Plain() noexcept { return SyntaxConfig{.enabled = false}; }

    /// Tokenizes and highlights a single line according to this configuration, filling `outSpans`.
    /// Optional `inOutBlockComment` tracks multi-line block comment state across consecutive lines.
    void HighlightLine(
        keel::StringRef lineText,
        keel::usize lineIndex,
        keel::Array<TextSpan>& outSpans,
        const UiTheme& theme,
        const SyntaxPalette* paletteOverride = nullptr,
        bool* inOutBlockComment = nullptr
    ) const;
};

/// Tokenizes and highlights a single line according to `config`, filling `outSpans`.
inline void HighlightSyntaxLine(
    keel::StringRef lineText,
    keel::usize lineIndex,
    const SyntaxConfig& config,
    keel::Array<TextSpan>& outSpans,
    const UiTheme& theme,
    const SyntaxPalette* paletteOverride = nullptr,
    bool* inOutBlockComment = nullptr
) {
    config.HighlightLine(lineText, lineIndex, outSpans, theme, paletteOverride, inOutBlockComment);
}

/// Built-in C++20 `SyntaxHighlighter` callback (`&guikit::CppSyntaxHighlighter`).
void CppSyntaxHighlighter(
    keel::StringRef lineText,
    keel::usize lineIndex,
    keel::Array<TextSpan>& outSpans,
    const UiTheme& theme
);

} // namespace guikit
