#include <doctest/doctest.h>

#include "TokenHelp.h"

#include <string>

using eterproto::Column;
using eterproto::app::TokenHelp;

namespace {

Column FlagsColumn(std::string field)
{
    Column column;
    column.field = std::move(field);
    column.kind = eterproto::Kind::Flags;
    return column;
}

}

TEST_CASE("TokenHelp explains flags")
{
    const auto anti = FlagsColumn("anti_flags");
    CHECK(TokenHelp(anti, "ANTI_DROP").find("dropped") != std::string_view::npos);
    CHECK(TokenHelp(FlagsColumn("flags"), "ITEM_STACKABLE").find("stack") != std::string_view::npos);
    CHECK(TokenHelp(anti, "NOT_A_FLAG").empty());
}

TEST_CASE("TokenHelp tells a mob's AI flag from its immunity of the same name")
{
    const auto ai = TokenHelp(FlagsColumn("ai_flags"), "REFLECT");
    const auto immune = TokenHelp(FlagsColumn("immune_flags"), "REFLECT");
    CHECK_FALSE(ai.empty());
    CHECK_FALSE(immune.empty());
    CHECK(ai != immune);
}
