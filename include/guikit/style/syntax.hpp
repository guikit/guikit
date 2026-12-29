#pragma once

#include "guikit/graphics/color.hpp"
#include "guikit/style/palette.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/optional.h"
#include "keel/ref.h"
#include "keel/sink.h"
#include "keel/utf8.h"

namespace guikit {

struct UiTheme;

/// Theme-independent lexical token category produced by `SyntaxConfig::TokenizeLine`.
enum class SyntaxTokenKind : keel::u8 {
    Whitespace = 0, ///< Spaces and tabs (`' '`, `'\t'`)
    PlainText,      ///< Unstructured text (plain mode or text between XML/HTML markup tags)
    Identifier,     ///< User identifier / variable / symbol
    Keyword,        ///< Language control-flow or declaration keyword
    Type,           ///< Built-in/library type, Rust lifetime, JSON/YAML/CSS key, or markup attribute name
    Function,       ///< Built-in function/constant, system task (`$display`), or callee before `'('`
    String,         ///< String, character, raw/backtick literal, or CDATA payload
    Number,         ///< Numeric literal, CSS hex color, or XML/HTML entity reference
    Comment,        ///< Single-line, block, or word-delimited (`REM`) comment
    Preprocessor,   ///< Preprocessor directive (`#include`), section header (`%%`), or XML meta/CDATA tag
    Punctuation     ///< Operator, bracket, delimiter, or postfix transpose apostrophe
};

/// Theme-independent lexical token span within a single source line.
struct SyntaxToken {
    keel::u32 startCol{0};                            ///< Zero-based byte offset within the line
    keel::u32 length{0};                              ///< Byte length of this token
    SyntaxTokenKind kind{SyntaxTokenKind::PlainText}; ///< Semantic lexical category

    [[nodiscard]] constexpr keel::u32 EndCol() const noexcept { return startCol + length; }
};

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
    keel::ArrayRef<keel::StringRef> nestedFoldOpenKeywords{};   ///< Subset of `foldOpenKeywords` that only open a block inside an enclosing block (e.g. MATLAB methods, properties, events)
    keel::ArrayRef<keel::StringRef> foldCloseKeywords{};        ///< Block closing keywords (e.g. end in MATLAB)
    keel::StringRef lineContinuation{};                         ///< Trailing line-continuation marker (e.g. "..." in MATLAB, "\\" in Python/C++/Shell, "`" in PowerShell, "^" in Batch)
    bool lineContinuationToEol{false};                          ///< True when `lineContinuation` treats the rest of the line as a continuation comment (MATLAB `... comment`)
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

    // ── Lexical Character & Quote Predicates (Theme-Independent) ────────────

    /// Returns true if `c` can start an identifier under this language configuration (ASCII letter, `'_'`, or non-ASCII UTF-8 lead/continuation byte).
    [[nodiscard]] constexpr bool IsIdentifierStart(char c) const noexcept {
        return keel::is_ascii_alpha(c) || c == '_' || keel::as<keel::u8>(c) >= 0x80u;
    }

    /// Returns true if `c` can continue an identifier under this language configuration (respects `allowHyphenInIdentifiers`).
    [[nodiscard]] constexpr bool IsIdentifierChar(char c) const noexcept {
        return keel::is_ascii_alnum(c) || c == '_' || keel::as<keel::u8>(c) >= 0x80u ||
               (allowHyphenInIdentifiers && c == '-');
    }

    /// Returns true if an apostrophe `'` immediately after `prevChar` represents a postfix operator / attribute (`A'`, `(A+B)'`, `clk'event`) rather than opening a string literal.
    [[nodiscard]] constexpr bool IsPostfixApostropheAfter(char prevChar) const noexcept {
        return transposeApostrophe &&
               (IsIdentifierChar(prevChar) || prevChar == ')' || prevChar == ']' || prevChar == '}' || prevChar == '.');
    }

    /// Returns true if typing `quote` (`'"'` or `'\''`) immediately after `prevChar` (`'\0'` at BOL) should auto-insert a matching closing quote.
    [[nodiscard]] constexpr bool ShouldAutoCloseQuote(char quote, char prevChar) const noexcept {
        if (quote == '"') {
            return (!enabled || highlightStrings) && prevChar != '\\' && prevChar != '"';
        }
        if (quote == '\'') {
            if (enabled && (!highlightStrings || !singleQuoteStrings)) {
                return false;
            }
            if (prevChar == '\\' || prevChar == '\'') {
                return false;
            }
            if (IsIdentifierChar(prevChar) || IsPostfixApostropheAfter(prevChar)) {
                return false;
            }
            return true;
        }
        return false;
    }

    // ── Theme-Independent Line Tokenization & Span Queries ──────────────────

    /// Tokenizes a single line into theme-independent `SyntaxToken`s according to this language configuration.
    /// Optional `inOutBlockComment` tracks multi-line block comment state across consecutive lines.
    void TokenizeLine(
        keel::StringRef lineText,
        keel::Array<SyntaxToken>& outTokens,
        keel::ValueSink<bool> inOutBlockComment = {}
    ) const;

    /// Returns the byte offset of the end of executable/meaningful code on `lineText` (excluding trailing comments and trailing whitespace).
    [[nodiscard]] keel::usize FindCodeEndOffset(
        keel::StringRef lineText,
        bool inBlockCommentEnteringLine = false
    ) const noexcept;

    /// Returns true if `code` is syntactically incomplete and a REPL should continue input on a new line
    /// (unclosed block comment, unclosed `()`/`[]`/`{}`, unclosed `foldOpenKeywords`/`foldCloseKeywords`
    /// block at top bracket depth, or trailing `lineContinuation` on the final line).
    [[nodiscard]] bool IsIncompleteMultiline(keel::StringRef code) const noexcept;

    /// Returns the `[start, end)` byte range of the lexical token covering `byteCol` on `lineText`
    /// (delegates to `keel::utf8_word_bounds_at` when `!enabled`).
    [[nodiscard]] keel::Utf8ByteRange TokenBoundsAt(
        keel::StringRef lineText,
        keel::usize byteCol,
        bool inBlockCommentEnteringLine = false
    ) const noexcept;

    /// Tokenizes and highlights a single line according to this configuration, filling `outSpans`.
    /// Optional `inOutBlockComment` tracks multi-line block comment state across consecutive lines.
    void HighlightLine(
        keel::StringRef lineText,
        keel::usize lineIndex,
        keel::Array<TextSpan>& outSpans,
        const UiTheme& theme,
        keel::Optional<const SyntaxPalette&> paletteOverride = keel::kNullOpt,
        keel::ValueSink<bool> inOutBlockComment = {}
    ) const;
};

/// Tokenizes and highlights a single line according to `config`, filling `outSpans`.
inline void HighlightSyntaxLine(
    keel::StringRef lineText,
    keel::usize lineIndex,
    const SyntaxConfig& config,
    keel::Array<TextSpan>& outSpans,
    const UiTheme& theme,
    keel::Optional<const SyntaxPalette&> paletteOverride = keel::kNullOpt,
    keel::ValueSink<bool> inOutBlockComment = {}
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
