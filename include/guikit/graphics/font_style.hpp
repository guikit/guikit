#pragma once

#include "keel/core.h"

namespace guikit {

/// Typographic style variants for UI text, rich text, and Markdown rendering.
enum class FontStyle : keel::u8 {
    Regular = 0,
    Bold,
    Italic,
    BoldItalic,
    Monospace
};

} // namespace guikit
