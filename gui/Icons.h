#pragma once

namespace eterproto::gui {

// Small icons drawn with lines (the font has no icon glyphs).
enum class Icon
{
    Filter,
    Sort,
    Plus,
    Cross,
    Check,
};

// A button with a small drawn icon before its label; with an empty label, a square button holding just the icon.
// active: drawn pressed (a panel it opens is open). True when clicked.
bool IconButton(const char* id, const char* label, Icon icon, bool active = false);

}
