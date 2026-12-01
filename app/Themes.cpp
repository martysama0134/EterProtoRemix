#include "Themes.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace eterproto::app {
namespace {

constexpr std::array kPalettes{
    // Violet black, hot rose, electric cyan.
    Palette{ "neon", "Neon Noir", ThemeFont::SpaceGrotesk, false, 0x100c16, 0x0b0810, 0x16111e, 0x1c1527, 0x221a2f, 0x110d18,
        0x30264a, 0x130f1a, 0x3a1433, 0xf3eefa, 0xd4c9e2, 0xa195b3, 0xff3d7f, 0x1a0410, 0xff6f9f, 0x3de0ff, 0xffc24d, 0x3df5c4,
        0xff7b7b, 0xff6f9f, 0x3de0ff, 0xb98cff, 0x3a0f33, 0x0b2233 },
    // Ink teal, jade accent, gold numbers.
    Palette{ "jade", "Jade Night", ThemeFont::Manrope, false, 0x0b1315, 0x081012, 0x101b1e, 0x132226, 0x16262a, 0x0d1719, 0x21363b,
        0x0e181b, 0x14352f, 0xe4efed, 0xbfd0cd, 0x8aa19e, 0x3ddba4, 0x04221a, 0x5fe8b7, 0xe9bd62, 0xf0a04b, 0x5fe8b7, 0xff7b7b,
        0xe9bd62, 0x7cb8ff, 0xc69cff, 0x0f1e21, 0x0f1e21 },
    // Warm charcoal, ember orange.
    Palette{ "ember", "Ember Forge", ThemeFont::PlusJakartaSans, false, 0x12100e, 0x0d0b0a, 0x191614, 0x201c19, 0x231f1b, 0x141210,
        0x332c26, 0x161311, 0x3a2214, 0xf3ebe3, 0xd6c9bd, 0xa8998b, 0xff7a3d, 0x1d0b02, 0xff9a68, 0xf2c14e, 0xf2c14e, 0x8fd694,
        0xff7b7b, 0xff9a68, 0x79c2d0, 0xd9a7ff, 0x1c1512, 0x1c1512 },
    // Ivory paper with a seal's vermilion.
    Palette{ "vermilion", "Porcelain Vermilion", ThemeFont::IbmPlexSans, true, 0xf4f1ea, 0xebe6dd, 0xffffff, 0xf8f5ef, 0xefe9e0, 0xffffff,
        0xe2dacd, 0xfaf8f3, 0xfbe8e1, 0x1e1b18, 0x413a33, 0x655c53, 0xc23b22, 0xffffff, 0xa8321c, 0x8a5a00, 0xb4530f, 0x1f7a4d,
        0xc41f1f, 0x8a5a00, 0x0b6e7a, 0x7a3db8, 0xf3e4d8, 0xece6dc },
    // Light twin of Neon Noir: warm white, rose accent, teal.
    Palette{ "porcelain", "Porcelain Rose", ThemeFont::IbmPlexSans, true, 0xf5f2f0, 0xece7e6, 0xffffff, 0xf9f6f5, 0xf0ebea, 0xffffff,
        0xe4dcdb, 0xfbf9f8, 0xfbe4ec, 0x1f1a22, 0x40394a, 0x645c6b, 0xc2255c, 0xffffff, 0xad1f52, 0x9a6700, 0xb4530f, 0x1f7a4d,
        0xc41f1f, 0xad1f52, 0x0b6e7a, 0x7a3db8, 0xf7e6ec, 0xe6eef1 },
    // ImGui's own dark with the system font: the look before 2.5.
    Palette{ "classic", "Classic Blue", ThemeFont::Segoe, false, 0x0f0f0f, 0x242424, 0x1f1f1f, 0x303030, 0x294a7a, 0x294a7a, 0x6e6e80,
        0x141414, 0x294a7a, 0xffffff, 0xd8dce2, 0xa3abb6, 0x4296fa, 0x0a0a0a, 0x6cb4ff, 0xe0b050, 0xffd166, 0x8cd98c, 0xff6e6e,
        0xe0b050, 0x6fb6ff, 0xc49bff, 0x161616, 0x161616 },
};

double Channel(unsigned value)
{
    const auto c = value / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double Luminance(unsigned rgb)
{
    return 0.2126 * Channel((rgb >> 16) & 255) + 0.7152 * Channel((rgb >> 8) & 255) + 0.0722 * Channel(rgb & 255);
}

}

std::span<const Palette> Palettes()
{
    return kPalettes;
}

const Palette& FindPalette(std::string_view id)
{
    if (id == "light")
        id = "vermilion";
    else if (id == "neonnoir")
        id = "neon";
    else if (id == "dark")
        id = "neon";   // the old default: most kept it without choosing, so they get the new default
    for (const auto& palette : kPalettes)
        if (id == palette.id)
            return palette;
    return kPalettes[0];
}

std::string NormalizeThemeId(std::string_view id)
{
    if (id == kAutoTheme || id == "dark")
        return std::string(kAutoTheme);
    const auto& palette = FindPalette(id);
    // FindPalette's fallback for an unknown id: such a setting gets the default, auto.
    if (palette.id != id && id != "light" && id != "neonnoir")
        return std::string(kAutoTheme);
    return palette.id;
}

const Palette& ResolveTheme(std::string_view id, bool systemLight)
{
    if (id == kAutoTheme)
        return FindPalette(systemLight ? "porcelain" : "neon");
    return FindPalette(id);
}

double ContrastRatio(unsigned a, unsigned b)
{
    const auto la = Luminance(a);
    const auto lb = Luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

unsigned Blend(unsigned over, unsigned under, float alpha)
{
    unsigned out = 0;
    for (int shift = 16; shift >= 0; shift -= 8)
    {
        const auto o = static_cast<float>((over >> shift) & 255);
        const auto u = static_cast<float>((under >> shift) & 255);
        out |= static_cast<unsigned>(std::lround(o * alpha + u * (1.0f - alpha))) << shift;
    }
    return out;
}

ChipKind TypeChip(std::string_view token)
{
    struct Group
    {
        std::string_view token;
        ChipKind kind;
    };
    static constexpr Group kGroups[] = {
        { "ITEM_WEAPON", ChipKind::Weapon }, { "ITEM_ROD", ChipKind::Weapon }, { "ITEM_PICK", ChipKind::Weapon },
        { "ITEM_ARMOR", ChipKind::Armor }, { "ITEM_COSTUME", ChipKind::Armor }, { "ITEM_BELT", ChipKind::Armor },
        { "ITEM_RING", ChipKind::Armor }, { "ITEM_UNIQUE", ChipKind::Armor }, { "ITEM_DS", ChipKind::Armor },
        { "ITEM_SPECIAL_DS", ChipKind::Armor },
        { "ITEM_USE", ChipKind::Use }, { "ITEM_AUTOUSE", ChipKind::Use }, { "ITEM_SKILLBOOK", ChipKind::Use },
        { "ITEM_SKILLFORGET", ChipKind::Use }, { "ITEM_GIFTBOX", ChipKind::Use }, { "ITEM_POLYMORPH", ChipKind::Use },
        { "ITEM_BLEND", ChipKind::Use }, { "ITEM_TREASURE_BOX", ChipKind::Use }, { "ITEM_TREASURE_KEY", ChipKind::Use },
        { "ITEM_GACHA", ChipKind::Use }, { "ITEM_QUEST", ChipKind::Use },
        { "ITEM_MATERIAL", ChipKind::Material }, { "ITEM_RESOURCE", ChipKind::Material }, { "ITEM_METIN", ChipKind::Material },
        { "ITEM_SPECIAL", ChipKind::Material }, { "ITEM_FISH", ChipKind::Material }, { "ITEM_SOUL", ChipKind::Material },
        { "MONSTER", ChipKind::Monster },
        { "NPC", ChipKind::Npc }, { "WARP", ChipKind::Npc }, { "GOTO", ChipKind::Npc }, { "DOOR", ChipKind::Npc },
        { "BUILDING", ChipKind::Npc }, { "HORSE", ChipKind::Npc },
        { "STONE", ChipKind::Stone },
    };
    for (const auto& group : kGroups)
        if (group.token == token)
            return group.kind;
    return ChipKind::None;
}

}
