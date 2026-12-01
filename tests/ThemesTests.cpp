#include <doctest/doctest.h>

#include "Themes.h"

#include <string>

using eterproto::app::Blend;
using eterproto::app::ChipKind;
using eterproto::app::ContrastRatio;
using eterproto::app::FindPalette;
using eterproto::app::Palettes;
using eterproto::app::TypeChip;

TEST_CASE("FindPalette maps the ids of removed themes and defaults to Neon Noir")
{
    CHECK(std::string(FindPalette("jade").id) == "jade");
    CHECK(std::string(FindPalette("ember").id) == "ember");
    CHECK(std::string(FindPalette("light").id) == "vermilion");
    CHECK(std::string(Palettes()[3].id) == "vermilion");
    CHECK(std::string(Palettes()[4].id) == "porcelain");
    CHECK(std::string(FindPalette("neonnoir").id) == "neon");
    CHECK(std::string(FindPalette("dark").id) == "neon");
    CHECK(std::string(FindPalette("classic").id) == "classic");
    CHECK(std::string(FindPalette("slate").id) == "neon");
    CHECK(std::string(FindPalette("").id) == "neon");
    CHECK(std::string(FindPalette("vermilion").id) == "vermilion");
    CHECK(std::string(Palettes().front().id) == "neon");
    CHECK(Palettes().size() == 6);
}

TEST_CASE("ContrastRatio follows WCAG")
{
    CHECK(ContrastRatio(0xffffff, 0x000000) == doctest::Approx(21.0));
    CHECK(ContrastRatio(0x777777, 0x777777) == doctest::Approx(1.0));
    CHECK(Blend(0xffffff, 0x000000, 0.5f) == 0x808080);
}

TEST_CASE("Every theme's text is readable")
{
    for (const auto& p : Palettes())
    {
        CAPTURE(p.id);
        CHECK(ContrastRatio(p.text, p.bg) >= 4.5);
        CHECK(ContrastRatio(p.text, p.panel) >= 4.5);
        CHECK(ContrastRatio(p.muted, p.bg) >= 4.5);
        CHECK(ContrastRatio(p.muted, p.panel) >= 4.5);
        CHECK(ContrastRatio(p.onAccent, p.accent) >= 4.5);
        CHECK(ContrastRatio(p.accentText, p.bg) >= 4.5);
        // Chips: the colour as text on a 12% tint of itself over the grid.
        for (const auto chip : { p.c1, p.c2, p.c3, p.accentText })
            CHECK(ContrastRatio(chip, Blend(chip, p.panel, 0.12f)) >= 4.5);
    }
}

TEST_CASE("TypeChip groups item and mob types")
{
    CHECK(TypeChip("ITEM_WEAPON") == ChipKind::Weapon);
    CHECK(TypeChip("ITEM_ROD") == ChipKind::Weapon);
    CHECK(TypeChip("ITEM_ARMOR") == ChipKind::Armor);
    CHECK(TypeChip("ITEM_COSTUME") == ChipKind::Armor);
    CHECK(TypeChip("ITEM_BELT") == ChipKind::Armor);
    CHECK(TypeChip("ITEM_USE") == ChipKind::Use);
    CHECK(TypeChip("ITEM_SKILLBOOK") == ChipKind::Use);
    CHECK(TypeChip("ITEM_GIFTBOX") == ChipKind::Use);
    CHECK(TypeChip("ITEM_MATERIAL") == ChipKind::Material);
    CHECK(TypeChip("ITEM_METIN") == ChipKind::Material);
    CHECK(TypeChip("MONSTER") == ChipKind::Monster);
    CHECK(TypeChip("NPC") == ChipKind::Npc);
    CHECK(TypeChip("WARP") == ChipKind::Npc);
    CHECK(TypeChip("STONE") == ChipKind::Stone);
    CHECK(TypeChip("ITEM_NONE") == ChipKind::None);
    CHECK(TypeChip("PC") == ChipKind::None);
    CHECK(TypeChip("") == ChipKind::None);
}

TEST_CASE("Auto follows the system: Neon Noir when dark, Porcelain Rose when light")
{
    using eterproto::app::NormalizeThemeId;
    using eterproto::app::ResolveTheme;
    CHECK(std::string(ResolveTheme("auto", false).id) == "neon");
    CHECK(std::string(ResolveTheme("auto", true).id) == "porcelain");
    CHECK(std::string(ResolveTheme("ember", true).id) == "ember");
    CHECK(std::string(ResolveTheme("light", false).id) == "vermilion");
    // Kept in the settings: auto stays; the old default, empty and unknown ids become auto; removed themes their successor.
    CHECK(NormalizeThemeId("auto") == "auto");
    CHECK(NormalizeThemeId("dark") == "auto");
    CHECK(NormalizeThemeId("") == "auto");
    CHECK(NormalizeThemeId("slate") == "auto");
    CHECK(NormalizeThemeId("light") == "vermilion");
    CHECK(NormalizeThemeId("neonnoir") == "neon");
    CHECK(NormalizeThemeId("jade") == "jade");
}
