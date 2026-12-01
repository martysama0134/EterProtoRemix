#pragma once

#include <span>
#include <string>
#include <string_view>

namespace eterproto::app {

// The GUI's themes as plain data, so their contrast is tested without a window.
enum class ThemeFont
{
    Manrope,
    PlusJakartaSans,
    IbmPlexSans,
    SpaceGrotesk,
    Segoe,  // the system font (Classic)
};

// Colours are 0xRRGGBB.
struct Palette
{
    const char* id;     // kept in the settings
    const char* label;
    ThemeFont font;
    bool light;
    unsigned bg;        // window
    unsigned chrome;    // menu bar
    unsigned panel;     // grid, cards, popups
    unsigned head;      // grid header row
    unsigned raised;    // buttons, badges, segmented controls
    unsigned field;     // text fields
    unsigned line;      // borders and separators
    unsigned rowAlt;    // every other grid row
    unsigned sel;       // selected row
    unsigned text;
    unsigned text2;     // secondary text that is still content (chips, notes)
    unsigned muted;     // labels and hints
    unsigned accent;
    unsigned onAccent;  // text on an accent fill
    unsigned accentText;
    unsigned gold;      // numbers that stand out (the version, counts)
    unsigned warn;      // unsaved
    unsigned ok;
    unsigned issue;     // errors and values a field can't hold
    unsigned c1, c2, c3;   // type pills: weapon / armor / material (and monster / npc / stone)
    unsigned bandFrom, bandTo;   // the start screen's top band, left to right
};

std::span<const Palette> Palettes();
// The palette with that id. Ids of removed themes map to their successor (light to vermilion, neonnoir; dark, the old default, to
// the first, the new default); other ids to the first.
const Palette& FindPalette(std::string_view id);

// "auto": the theme follows Windows' light / dark setting for apps.
inline constexpr std::string_view kAutoTheme = "auto";
// The id to keep in the settings: auto as is; dark (the old default), empty and unknown ids become auto; removed themes
// their successor.
std::string NormalizeThemeId(std::string_view id);
// The palette a settings id stands for: auto is Neon Noir on a dark system, Porcelain Rose on a light one.
const Palette& ResolveTheme(std::string_view id, bool systemLight);

// WCAG contrast ratio (1 to 21) of two colours.
double ContrastRatio(unsigned a, unsigned b);
// `over` drawn with `alpha` on `under`.
unsigned Blend(unsigned over, unsigned under, float alpha);

// The colour group of a type token (ITEM_TYPE of items, TYPE of mobs) for the grid's pills.
enum class ChipKind
{
    None,
    Weapon,
    Armor,
    Use,
    Material,
    Monster,
    Npc,
    Stone,
};
ChipKind TypeChip(std::string_view token);

}
