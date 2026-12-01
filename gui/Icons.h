#pragma once

namespace eterproto::gui {

// Lucide icons, merged into the text fonts (gui/IconCodes.h; tools/fonts.py picks them).
enum class Icon
{
    Filter,
    Sort,
    Plus,
    Cross,
    Check,
    Folder,
    FolderOpen,
    File,
    FilePlus,
    Globe,
    Box,
    Package,
    Save,
    Search,
    ChevronDown,
    Info,
    Trash,
    Clock,
    Minus,
    Reload,
    Undo,
    Redo,
    FilterX,
};

// The icon as UTF-8, to draw with any text font (or IconFont() for a large one).
const char* IconGlyph(Icon icon);

// A button with an icon before its label; with an empty label, a square button holding just the icon.
// active: drawn pressed (a panel it opens is open). True when clicked.
bool IconButton(const char* id, const char* label, Icon icon, bool active = false);

}
