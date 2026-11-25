#pragma once

#include "Codepage.h"
#include "EditFixtures.h"
#include "EditTable.h"

#include <string>

namespace statementfixtures {

using namespace editfixtures;

inline const eterproto::Proto& Mob()
{
    return Reference().GetProto("mob");
}

inline const eterproto::Proto& ItemProto()
{
    return Reference().GetProto("item");
}

struct MobSpec
{
    std::int64_t vnum = 0;
    std::string name;
    std::string locale;
    const char* rank = "PAWN";
    std::int64_t level = 1;
    std::int64_t exp = 0;
    std::int64_t goldMin = 0;
    std::int64_t goldMax = 0;
    bool aggr = false;
};

inline eterproto::Row MobRow(const MobSpec& spec)
{
    const auto& mob = Mob();
    auto row = mob.MakeRow();
    row[Col(mob, "VNUM")].number = spec.vnum;
    row[Col(mob, "NAME")].text = spec.name;
    row[Col(mob, "locale_name")].text = spec.locale;
    row[Col(mob, "RANK")].number = Token(mob, Col(mob, "RANK"), spec.rank);
    row[Col(mob, "LEVEL")].number = spec.level;
    row[Col(mob, "EXP")].number = spec.exp;
    row[Col(mob, "GOLD_MIN")].number = spec.goldMin;
    row[Col(mob, "GOLD_MAX")].number = spec.goldMax;
    if (spec.aggr)
        row[Col(mob, "AI_FLAG")].number = Flag(mob, Col(mob, "AI_FLAG"), "AGGR");
    return row;
}

// r0 Wolf PAWN 20, r1 Wolf King BOSS 75 (AI_FLAG AGGR + unknown HOVER), r2 Spider KNIGHT 30 (cp1252 locale), r3 Bear S_KNIGHT 25.
inline eterproto::app::EditTable MobTable()
{
    eterproto::app::EditTable table(Mob());
    table.Load(
        {
            MobRow({ 101, "Wolf", "Grey Wolf", "PAWN", 20, 15, 10, 20, true }),
            MobRow({ 1306, "Wolf King", "Wolf King", "BOSS", 75, 24080, 100, 200, true }),
            MobRow({ 2091, "Spider", "Schw\xE4rze Spinne", "KNIGHT", 30, 1000, 5, 9, false }),
            MobRow({ 591, "Bear", "Bear", "S_KNIGHT", 25, 0, 0, 0, false }),
        },
        { { { 1, Col(Mob(), "AI_FLAG") }, { "HOVER" } } });
    return table;
}

inline const eterproto::app::Codepages kCodepages{ 949, 1252 };

}
