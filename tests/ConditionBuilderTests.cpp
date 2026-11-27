#include <doctest/doctest.h>

#include "ConditionBuilder.h"
#include "EditFixtures.h"
#include "EditTable.h"
#include "Statement.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace editfixtures;
using eterproto::app::BuildOp;
using eterproto::app::BuildPart;

namespace {

eterproto::app::EditTable Mobs()
{
    const auto& mob = Reference().GetProto("mob");
    eterproto::app::EditTable table(mob);
    std::vector<eterproto::Row> rows;
    const struct
    {
        int vnum;
        const char* name;
        int level;
        bool aggressive;
    } kMobs[] = { { 101, "Wolf", 1, true }, { 102, "Alpha Wolf", 5, false }, { 103, "Bear", 20, true }, { 104, "", 50, false } };
    for (const auto& m : kMobs)
    {
        auto row = mob.MakeRow();
        row[Col(mob, "VNUM")].number = m.vnum;
        row[Col(mob, "NAME")].text = m.name;
        row[Col(mob, "LEVEL")].number = m.level;
        if (m.aggressive)
            row[Col(mob, "AI_FLAG")].number = Flag(mob, Col(mob, "AI_FLAG"), "AGGR");
        rows.push_back(row);
    }
    table.Load(rows, {});
    return table;
}

// The vnums the condition matches, through the real WHERE engine.
std::vector<std::int64_t> Matches(const eterproto::app::EditTable& table, const std::string& condition)
{
    const eterproto::app::Filter filter(condition, table, {});
    std::vector<std::int64_t> vnums;
    const auto key = table.Schema().key;
    for (std::size_t row = 0; row < table.Size(); ++row)
        if (filter.Match(table, row))
            vnums.push_back(table.At(row)[key].number);
    return vnums;
}

BuildPart Part(const eterproto::Proto& proto, const char* column, BuildOp op, std::string value = {}, std::string value2 = {})
{
    BuildPart part;
    part.column = Col(proto, column);
    part.op = op;
    part.value = std::move(value);
    part.value2 = std::move(value2);
    return part;
}

}

TEST_CASE("The builder offers the operators a column's kind can run")
{
    const auto& mob = Reference().GetProto("mob");
    const auto has = [&](const char* column, BuildOp op) {
        const auto ops = eterproto::app::BuildOps(mob.columns[Col(mob, column)]);
        return std::find(ops.begin(), ops.end(), op) != ops.end();
    };
    CHECK(has("LEVEL", BuildOp::Between));
    CHECK(has("LEVEL", BuildOp::InList));
    CHECK_FALSE(has("LEVEL", BuildOp::Contains));
    CHECK(has("NAME", BuildOp::Contains));
    CHECK(has("NAME", BuildOp::IsEmpty));
    CHECK_FALSE(has("NAME", BuildOp::Less));
    CHECK(has("RANK", BuildOp::InList));
    CHECK_FALSE(has("RANK", BuildOp::Between));
    CHECK(has("AI_FLAG", BuildOp::Has));
    CHECK(has("AI_FLAG", BuildOp::HasNot));
    CHECK_FALSE(has("AI_FLAG", BuildOp::InList));
}

TEST_CASE("Built conditions are the WHERE text the filter runs")
{
    const auto table = Mobs();
    const auto& mob = table.Schema();
    const auto text = [&](BuildPart part) { return eterproto::app::BuildCondition(mob, part).value_or("(incomplete)"); };

    CHECK(text(Part(mob, "LEVEL", BuildOp::GreaterEqual, "5")) == "LEVEL >= 5");
    CHECK(text(Part(mob, "LEVEL", BuildOp::Between, "2", "30")) == "LEVEL BETWEEN 2 AND 30");
    CHECK(text(Part(mob, "LEVEL", BuildOp::NotBetween, "2", "30")) == "LEVEL NOT BETWEEN 2 AND 30");
    CHECK(text(Part(mob, "VNUM", BuildOp::InList, "101, 103")) == "VNUM IN (101, 103)");
    CHECK(text(Part(mob, "NAME", BuildOp::Contains, "Wolf")) == "NAME LIKE '%Wolf%'");
    CHECK(text(Part(mob, "NAME", BuildOp::BeginsWith, "Al")) == "NAME LIKE 'Al%'");
    CHECK(text(Part(mob, "NAME", BuildOp::NotEndsWith, "f")) == "NAME NOT LIKE '%f'");
    CHECK(text(Part(mob, "NAME", BuildOp::Equal, "O'Neil")) == "NAME = 'O''Neil'");
    CHECK(text(Part(mob, "NAME", BuildOp::IsEmpty)) == "NAME = ''");
    CHECK(text(Part(mob, "AI_FLAG", BuildOp::Has, "AGGR")) == "AI_FLAG HAS AGGR");
    CHECK(text(Part(mob, "AI_FLAG", BuildOp::HasNot, "AGGR")) == "NOT AI_FLAG HAS AGGR");
    CHECK(text(Part(mob, "RANK", BuildOp::NotInList, "PAWN, KING")) == "RANK NOT IN (PAWN, KING)");

    // Missing or malformed values leave the part out instead of breaking the WHERE.
    CHECK_FALSE(eterproto::app::BuildCondition(mob, Part(mob, "LEVEL", BuildOp::Equal, "")));
    CHECK_FALSE(eterproto::app::BuildCondition(mob, Part(mob, "LEVEL", BuildOp::Equal, "abc")));
    CHECK_FALSE(eterproto::app::BuildCondition(mob, Part(mob, "LEVEL", BuildOp::Between, "1")));
    CHECK_FALSE(eterproto::app::BuildCondition(mob, Part(mob, "AI_FLAG", BuildOp::Has, "NO SUCH")));
    CHECK_FALSE(eterproto::app::BuildCondition(mob, Part(mob, "LEVEL", BuildOp::Less, "7.5")));   // an integer column
    CHECK(text(Part(mob, "DAM_MULTIPLY", BuildOp::Less, " 1,5 ")) == "DAM_MULTIPLY < 1.5");

    CHECK(Matches(table, text(Part(mob, "NAME", BuildOp::Contains, "Wolf"))) == std::vector<std::int64_t>{ 101, 102 });
    CHECK(Matches(table, text(Part(mob, "NAME", BuildOp::IsEmpty))) == std::vector<std::int64_t>{ 104 });
    CHECK(Matches(table, text(Part(mob, "AI_FLAG", BuildOp::HasNot, "AGGR"))) == std::vector<std::int64_t>{ 102, 104 });
    CHECK(Matches(table, text(Part(mob, "LEVEL", BuildOp::NotBetween, "2", "30"))) == std::vector<std::int64_t>{ 101, 104 });
    CHECK(text(Part(mob, "AI_FLAG", BuildOp::Equal, "AGGR,NOMOVE")) == "AI_FLAG = AGGR | NOMOVE");
    CHECK(Matches(table, text(Part(mob, "AI_FLAG", BuildOp::Equal, "NONE"))) == std::vector<std::int64_t>{ 102, 104 });
}

TEST_CASE("Parts join with AND or OR; unticked or incomplete ones are left out")
{
    const auto table = Mobs();
    const auto& mob = table.Schema();
    std::vector<BuildPart> parts{ Part(mob, "LEVEL", BuildOp::Less, "30"), Part(mob, "AI_FLAG", BuildOp::Has, "AGGR"),
        Part(mob, "VNUM", BuildOp::Equal, "104"), Part(mob, "NAME", BuildOp::Equal, "") };
    parts[2].orBefore = true;
    CHECK(eterproto::app::BuildWhere(mob, parts) == "LEVEL < 30 AND AI_FLAG HAS AGGR OR VNUM = 104 AND NAME = ''");
    parts[3].op = BuildOp::Contains;   // an empty "contains" says nothing: left out
    CHECK(eterproto::app::BuildWhere(mob, parts) == "LEVEL < 30 AND AI_FLAG HAS AGGR OR VNUM = 104");
    CHECK(Matches(table, eterproto::app::BuildWhere(mob, parts)) == std::vector<std::int64_t>{ 101, 103, 104 });
    parts[1].on = false;
    CHECK(eterproto::app::BuildWhere(mob, parts) == "LEVEL < 30 OR VNUM = 104");
    CHECK(eterproto::app::BuildWhere(mob, {}).empty());
}

TEST_CASE("A condition adds to a WHERE line or a statement with AND, in parentheses when OR needs them")
{
    using eterproto::app::AddCondition;
    CHECK(AddCondition("", "LEVEL > 5") == "LEVEL > 5");
    CHECK(AddCondition("  ", "LEVEL > 5") == "LEVEL > 5");
    CHECK(AddCondition("RANK = KING", "LEVEL > 5") == "RANK = KING AND LEVEL > 5");
    CHECK(AddCondition("RANK = KING OR RANK = BOSS", "LEVEL > 5 OR VNUM = 1") == "(RANK = KING OR RANK = BOSS) AND (LEVEL > 5 OR VNUM = 1)");
    CHECK(AddCondition("NAME = 'a or b'", "LEVEL > 5") == "NAME = 'a or b' AND LEVEL > 5");

    using eterproto::app::AddWhere;
    CHECK(AddWhere("UPDATE mob SET EXP = EXP * 2", "LEVEL > 5") == "UPDATE mob SET EXP = EXP * 2 WHERE LEVEL > 5");
    CHECK(AddWhere("UPDATE mob SET EXP = EXP * 2 WHERE RANK = KING OR RANK = BOSS", "LEVEL > 5")
        == "UPDATE mob SET EXP = EXP * 2 WHERE (RANK = KING OR RANK = BOSS) AND LEVEL > 5");
    CHECK(AddWhere("UPDATE mob SET NAME = 'x where y'", "LEVEL > 5") == "UPDATE mob SET NAME = 'x where y' WHERE LEVEL > 5");
    CHECK(AddWhere("update mob set EXP = 1 where LEVEL < 3", "VNUM = 1") == "update mob set EXP = 1 where LEVEL < 3 AND VNUM = 1");
}

TEST_CASE("Items get a LEVEL column in the builder: the value of their LEVEL limit")
{
    using eterproto::app::kLevelColumn;
    const auto& item = Reference().GetProto("item");
    const auto* level = eterproto::app::BuildColumn(item, kLevelColumn);
    REQUIRE(level);
    CHECK(level->Name() == "LEVEL");
    CHECK(level->kind == eterproto::Kind::Number);
    CHECK(eterproto::app::BuildColumnName(item, kLevelColumn) == "LEVEL");
    CHECK(eterproto::app::BuildColumnName(item, Col(item, "GOLD")) == "GOLD");
    // Mobs have a real LEVEL column, so no extra one.
    const auto& mob = Reference().GetProto("mob");
    CHECK_FALSE(eterproto::app::BuildColumn(mob, kLevelColumn));
    CHECK(eterproto::app::BuildColumn(mob, Col(mob, "LEVEL")) == &mob.columns[Col(mob, "LEVEL")]);

    const auto type0 = Col(item, "LIMIT_TYPE0");
    const auto value0 = Col(item, "LIMIT_VALUE0");
    std::vector<eterproto::Row> rows;
    for (const auto& [vnum, value] : { std::pair{ 10, 30 }, std::pair{ 20, 75 }, std::pair{ 30, 0 } })
    {
        auto row = item.MakeRow();
        row[item.key].number = vnum;
        if (value)
        {
            row[type0].number = Token(item, type0, "LEVEL");
            row[value0].number = value;
        }
        rows.push_back(row);
    }
    eterproto::app::EditTable table(item);
    table.Load(rows, {});
    CHECK(eterproto::app::ItemLevel(table, 1) == 75);
    CHECK(eterproto::app::ItemLevel(table, 2) == 0);

    BuildPart part;
    part.column = kLevelColumn;
    part.op = BuildOp::Between;
    part.value = "20";
    part.value2 = "80";
    const auto text = eterproto::app::BuildCondition(item, part);
    REQUIRE(text);
    CHECK(*text == "LEVEL BETWEEN 20 AND 80");
    CHECK(Matches(table, *text) == std::vector<std::int64_t>{ 10, 20 });
    part.value = "high";
    CHECK_FALSE(eterproto::app::BuildCondition(item, part));
    part.column = kLevelColumn;
    CHECK_FALSE(eterproto::app::BuildCondition(mob, part));
}

TEST_CASE("A cell's right-click offers conditions on its shown value")
{
    const auto& mob = Reference().GetProto("mob");
    using eterproto::app::CellConditions;
    CHECK(CellConditions(mob, Col(mob, "LEVEL"), "20") == std::vector<std::string>{ "LEVEL = 20", "LEVEL != 20", "LEVEL >= 20", "LEVEL <= 20" });
    CHECK(CellConditions(mob, Col(mob, "NAME"), "Wolf") == std::vector<std::string>{ "NAME = 'Wolf'", "NAME != 'Wolf'", "NAME LIKE '%Wolf%'" });
    CHECK(CellConditions(mob, Col(mob, "RANK"), "KING") == std::vector<std::string>{ "RANK = KING", "RANK != KING" });
    CHECK(CellConditions(mob, Col(mob, "AI_FLAG"), "AGGR,NOMOVE") == std::vector<std::string>{ "AI_FLAG HAS AGGR", "AI_FLAG HAS NOMOVE", "NOT AI_FLAG HAS AGGR", "NOT AI_FLAG HAS NOMOVE" });
    CHECK(CellConditions(mob, Col(mob, "AI_FLAG"), "") == std::vector<std::string>{ "AI_FLAG = NONE", "AI_FLAG != NONE" });
    const auto& item = Reference().GetProto("item");
    CHECK(CellConditions(item, item.key, "100~4") == std::vector<std::string>{ "\"ITEM_VNUM~RANGE\" = 100", "\"ITEM_VNUM~RANGE\" != 100", "\"ITEM_VNUM~RANGE\" >= 100", "\"ITEM_VNUM~RANGE\" <= 100" });
}
