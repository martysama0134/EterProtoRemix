#include <doctest/doctest.h>

#include "Statement.h"
#include "StatementFixtures.h"

#include <string>
#include <vector>

using eterproto::app::EditTable;
using eterproto::app::Filter;
using eterproto::app::StatementError;
using eterproto::app::StatementProto;
using eterproto::app::Update;
using namespace statementfixtures;

namespace {

std::vector<std::size_t> Matches(const std::string& condition, const EditTable& table)
{
    const Filter filter(condition, table, kCodepages);
    std::vector<std::size_t> rows;
    for (std::size_t row = 0; row < table.Size(); ++row)
        if (filter.Match(table, row))
            rows.push_back(row);
    return rows;
}

using Rows = std::vector<std::size_t>;

struct Failure
{
    std::size_t position = 0;
    std::string message;
};

Failure UpdateError(const std::string& statement, const EditTable& table)
{
    try
    {
        Update update(statement, table, kCodepages);
    }
    catch (const StatementError& error)
    {
        return { error.Position(), error.what() };
    }
    return { 0, "no error" };
}

Failure FilterError(const std::string& condition, const EditTable& table)
{
    try
    {
        Filter filter(condition, table, kCodepages);
    }
    catch (const StatementError& error)
    {
        return { error.Position(), error.what() };
    }
    return { 0, "no error" };
}

}

TEST_CASE("Parses the spec's example")
{
    const auto table = MobTable();
    const Update update("UPDATE mob SET EXP = EXP * 1.3, GOLD_MAX = GOLD_MAX * 0.8 WHERE LEVEL >= 50 AND RANK IN (BOSS, KING) AND AI_FLAG HAS AGGR", table, kCodepages);
    CHECK(update.AssignmentCount() == 2);
    const Update lower("update mob_proto set exp = exp * 2 where level > 1;", table, kCodepages);
    CHECK(lower.AssignmentCount() == 1);
}

TEST_CASE("StatementProto accepts aliases")
{
    CHECK(StatementProto("update mob_proto set EXP = 1") == "mob");
    CHECK(StatementProto("  UPDATE item SET GOLD = 1") == "item");
    CHECK_THROWS_AS(StatementProto("SELECT * FROM mob"), StatementError);
    try
    {
        StatementProto("SELECT * FROM mob");
    }
    catch (const StatementError& error)
    {
        CHECK(error.Position() == 1);
    }
}

TEST_CASE("Errors carry positions")
{
    const auto table = MobTable();
    auto failure = UpdateError("UPDATE mob SET EXPP = 1", table);
    CHECK(failure.position == 16);
    CHECK(failure.message.find("unknown column \"EXPP\"") != std::string::npos);
    CHECK(failure.message.find("did you mean EXP?") != std::string::npos);

    failure = UpdateError("UPDATE mob SET EXP = EXP *", table);
    CHECK(failure.position == 27);
    CHECK(failure.message.find("expected a value") != std::string::npos);

    failure = UpdateError("UPDATE mob SET RANK = BOS", table);
    CHECK(failure.position == 23);
    CHECK(failure.message.find("did you mean BOSS?") != std::string::npos);

    CHECK(UpdateError("UPDATE mob SET VNUM = 1", table).message.find("can't be updated") != std::string::npos);
    CHECK(UpdateError("UPDATE mob SET EXP = 'x'", table).message.find("EXP needs a number") != std::string::npos);
    CHECK(UpdateError("UPDATE mob SET NAME = 3", table).message.find("NAME needs text") != std::string::npos);
    CHECK(UpdateError("UPDATE item SET GOLD = 1", table).message.find("mob") != std::string::npos);
    CHECK(UpdateError("UPDATE mob SET EXP = 1; UPDATE mob SET EXP = 2", table).position == 23);
    CHECK(UpdateError("UPDATE mob SET EXP = 1 WHERE", table).message.find("expected a column") != std::string::npos);
    CHECK(UpdateError("UPDATE mob SET EXP = 'open", table).message.find("unterminated") != std::string::npos);

    CHECK(UpdateError("UPDATE mob SET NAME = '가'", table).message == "no error");
    failure = UpdateError("UPDATE mob SET NAME = 'ع'", table);
    CHECK(failure.position == 23);
    CHECK(failure.message.find("code page 949") != std::string::npos);
    CHECK(UpdateError("UPDATE mob SET locale_name = 'ł'", table).message.find("code page 1252") != std::string::npos);
}

TEST_CASE("LEVEL on items is the limit value whose type is LEVEL")
{
    const auto& item = ItemProto();
    const auto type0 = item.Find("limits[0].type");
    const auto value0 = item.Find("limits[0].value");
    const auto type1 = item.Find("limits[1].type");
    const auto value1 = item.Find("limits[1].value");
    REQUIRE(type1 != eterproto::kNoColumn);
    const auto level = static_cast<std::int64_t>(*item.columns[type0].tokens->Find("LEVEL")) + item.columns[type0].style.base;
    const auto str = static_cast<std::int64_t>(*item.columns[type0].tokens->Find("STR")) + item.columns[type0].style.base;
    std::vector<eterproto::Row> rows(3, item.MakeRow());
    rows[0][type0].number = level;
    rows[0][value0].number = 30;
    rows[1][type0].number = str;
    rows[1][value0].number = 50;
    rows[1][type1].number = level;
    rows[1][value1].number = 10;
    EditTable table(item);
    table.Load(rows, {});

    CHECK(Matches("LEVEL >= 20", table) == Rows{ 0 });
    CHECK(Matches("LEVEL < 20", table) == Rows{ 1, 2 });
    CHECK(Matches("level = 0", table) == Rows{ 2 });
    CHECK(Matches("LEVEL BETWEEN 5 AND 15", table) == Rows{ 1 });
    CHECK(Matches("LEVEL IN (30, 10)", table) == Rows{ 0, 1 });
    CHECK_NOTHROW(Update("UPDATE item SET GOLD = 1 WHERE LEVEL >= 20", table, kCodepages));
    const auto failure = UpdateError("UPDATE item SET LEVEL = 3", table);
    CHECK(failure.message.find("LIMIT_VALUE") != std::string::npos);
}

TEST_CASE("Quoted labels and field ids resolve")
{
    EditTable item(ItemProto());
    item.Load({ ItemProto().MakeRow() }, {});
    CHECK_NOTHROW(Update("UPDATE item SET GOLD = 1 WHERE \"ITEM_VNUM~RANGE\" = 100", item, kCodepages));
    CHECK_NOTHROW(Update("UPDATE item SET GOLD = 1 WHERE vnum = 100 AND \"item_name(k)\" = 'x'", item, kCodepages));
    const auto table = MobTable();
    CHECK(Matches("\"damage[0]\" >= 0 AND DAMAGE_MIN >= 0", table).size() == 4);
    CHECK(FilterError("\"damage[9]\" > 1", table).message.find("unknown column") != std::string::npos);
}

TEST_CASE("Unknown tokens from data are valid literals")
{
    const auto table = MobTable();
    CHECK(Matches("AI_FLAG HAS HOVER", table) == Rows{ 1 });
    const auto failure = FilterError("AI_FLAG HAS HOVERX", table);
    CHECK(failure.message.find("unknown token \"HOVERX\" for AI_FLAG") != std::string::npos);
    CHECK(failure.message.find("did you mean HOVER?") != std::string::npos);
    CHECK(failure.position == 13);
}

TEST_CASE("Filter matches rows")
{
    const auto table = MobTable();
    CHECK(Matches("", table) == Rows{ 0, 1, 2, 3 });
    CHECK(Matches("LEVEL BETWEEN 20 AND 30", table) == Rows{ 0, 2, 3 });
    CHECK(Matches("LEVEL NOT BETWEEN 20 AND 30", table) == Rows{ 1 });
    CHECK(Matches("RANK = BOSS", table) == Rows{ 1 });
    CHECK(Matches("rank = boss", table) == Rows{ 1 });
    CHECK(Matches("RANK >= KNIGHT", table) == Rows{ 1, 2, 3 });
    CHECK(Matches("RANK IN (BOSS, KING, PAWN)", table) == Rows{ 0, 1 });
    CHECK(Matches("RANK NOT IN (BOSS)", table) == Rows{ 0, 2, 3 });
    CHECK(Matches("NOT AI_FLAG HAS AGGR", table) == Rows{ 2, 3 });
    CHECK(Matches("AI_FLAG = AGGR", table) == Rows{ 0 });
    CHECK(Matches("AI_FLAG = 0", table) == Rows{ 2, 3 });
    CHECK(Matches("NAME LIKE '%wolf%'", table) == Rows{ 0, 1 });
    CHECK(Matches("NAME LIKE 'W_lf'", table) == Rows{ 0 });
    CHECK(Matches("NAME NOT LIKE '%wolf%'", table) == Rows{ 2, 3 });
    CHECK(Matches("locale_name LIKE 'Schw%'", table) == Rows{ 2 });
    CHECK(Matches("locale_name LIKE '%ä%'", table) == Rows{ 2 });
    CHECK(Matches("NAME = 'Bear'", table) == Rows{ 3 });
    CHECK(Matches("NAME != 'Bear'", table) == Rows{ 0, 1, 2 });
    CHECK(Matches("RANK = BOSS OR RANK = PAWN AND LEVEL > 50", table) == Rows{ 1 });
    CHECK(Matches("(RANK = BOSS OR RANK = PAWN) AND LEVEL < 50", table) == Rows{ 0 });
    CHECK(Matches("VNUM = 591", table) == Rows{ 3 });
    CHECK(Matches("EXP > LEVEL * 10", table) == Rows{ 1, 2 });
    CHECK(Matches("EXP <> 0 AND GOLD_MAX = MAX(GOLD_MIN, 9)", table) == Rows{ 2 });
    CHECK(Matches("LEVEL = -(-20)", table) == Rows{ 0 });
    CHECK(Matches("DAM_MULTIPLY = 0", table) == Rows{ 0, 1, 2, 3 });
    CHECK(FilterError("NAME > 'a'", table).message.find("NAME is text") != std::string::npos);
    CHECK(FilterError("LEVEL > NAME", table).message.find("NAME is text") != std::string::npos);
    CHECK(FilterError("LEVEL HAS AGGR", table).message.find("flags") != std::string::npos);
}

namespace {

eterproto::app::Preview PlanOf(const std::string& statement, const EditTable& table, const std::vector<char>* scope = nullptr)
{
    return Update(statement, table, kCodepages).Plan(table, scope);
}

Failure UpdatePlanError(const std::string& statement, const EditTable& table)
{
    try
    {
        Update(statement, table, kCodepages).Plan(table);
    }
    catch (const StatementError& error)
    {
        return { error.Position(), error.what() };
    }
    return { 0, "no error" };
}

std::int64_t After(const eterproto::app::Preview& preview, std::size_t index = 0)
{
    REQUIRE(preview.changes.size() > index);
    return preview.changes[index].after.number;
}

}

TEST_CASE("Multiply rounds half away from zero and clamps to the leaf")
{
    const auto table = MobTable();
    CHECK(After(PlanOf("UPDATE mob SET EXP = EXP * 1.3 WHERE VNUM = 1306", table)) == 31304);
    CHECK(After(PlanOf("UPDATE mob SET EXP = EXP * 0.1 WHERE VNUM = 101", table)) == 2);
    CHECK(After(PlanOf("UPDATE mob SET LEVEL = -2.5 WHERE VNUM = 101", table)) == 0);

    const auto level = PlanOf("UPDATE mob SET LEVEL = LEVEL * 10 WHERE VNUM = 1306", table);
    CHECK(After(level) == 255);
    CHECK(level.changes[0].clamped);
    CHECK(level.clampedCount == 1);
    CHECK(level.changes[0].before.number == 75);

    const auto exp = PlanOf("UPDATE mob SET EXP = 1900000000 * 3 WHERE VNUM = 101", table);
    CHECK(After(exp) == 4294967295);
    CHECK(exp.clampedCount == 1);
    CHECK(After(PlanOf("UPDATE mob SET ATTACK_SPEED = -40000 WHERE VNUM = 101", table)) == -32768);
    CHECK(After(PlanOf("UPDATE mob SET ATTACK_SPEED = 0 - 2.5 WHERE VNUM = 101", table)) == -3);
}

TEST_CASE("No WHERE updates every live row; deleted rows are skipped")
{
    auto table = MobTable();
    table.Delete(3);
    const auto preview = PlanOf("UPDATE mob SET LEVEL = 2", table);
    CHECK(preview.rowsMatched == 3);
    CHECK(preview.changes.size() == 3);
}

TEST_CASE("Assignments read the row before any change")
{
    const auto table = MobTable();
    const auto preview = PlanOf("UPDATE mob SET GOLD_MIN = GOLD_MAX, GOLD_MAX = GOLD_MIN WHERE VNUM = 101", table);
    REQUIRE(preview.changes.size() == 2);
    CHECK(preview.changes[0].column == Col(Mob(), "GOLD_MIN"));
    CHECK(preview.changes[0].after.number == 20);
    CHECK(preview.changes[1].after.number == 10);
}

TEST_CASE("Flags add, remove and replace keep unknown tokens")
{
    const auto table = MobTable();
    const auto ai = Col(Mob(), "AI_FLAG");
    const auto aggr = Flag(Mob(), ai, "AGGR");
    const auto coward = Flag(Mob(), ai, "COWARD");
    const auto nomove = Flag(Mob(), ai, "NOMOVE");

    auto preview = PlanOf("UPDATE mob SET AI_FLAG = AI_FLAG + COWARD WHERE VNUM = 1306", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.number == (aggr | coward));
    CHECK(preview.changes[0].unknownBefore == eterproto::app::Unknown{ "HOVER" });
    CHECK(preview.changes[0].unknownAfter == eterproto::app::Unknown{ "HOVER" });

    preview = PlanOf("UPDATE mob SET AI_FLAG = AI_FLAG - HOVER WHERE VNUM = 1306", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.number == aggr);
    CHECK(preview.changes[0].unknownAfter.empty());

    preview = PlanOf("UPDATE mob SET AI_FLAG = NOMOVE | COWARD WHERE VNUM = 1306", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.number == (nomove | coward));
    CHECK(preview.changes[0].unknownAfter == eterproto::app::Unknown{ "HOVER" });

    preview = PlanOf("UPDATE mob SET AI_FLAG = AI_FLAG - AGGR + HOVER WHERE VNUM = 101", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.number == 0);
    CHECK(preview.changes[0].unknownAfter == eterproto::app::Unknown{ "HOVER" });

    const Update list("UPDATE mob SET AI_FLAG = NOMOVE, COWARD, EXP = 1", table, kCodepages);
    CHECK(list.AssignmentCount() == 2);
}

TEST_CASE("Enum assignment replaces an unknown token")
{
    auto table = MobTable();
    const auto rank = Col(Mob(), "RANK");
    table.SetUnknown(0, rank, { "ELITE" });
    auto preview = PlanOf("UPDATE mob SET RANK = BOSS WHERE VNUM = 101", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].unknownBefore == eterproto::app::Unknown{ "ELITE" });
    CHECK(preview.changes[0].unknownAfter.empty());
    CHECK(preview.changes[0].after.number == Token(Mob(), rank, "BOSS"));

    preview = PlanOf("UPDATE mob SET RANK = ELITE WHERE VNUM = 591", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].unknownAfter == eterproto::app::Unknown{ "ELITE" });
}

TEST_CASE("An enum value with no token is an error naming the row")
{
    const auto table = MobTable();
    const auto rank = Col(Mob(), "RANK");
    const Update tooHigh("UPDATE mob SET RANK = 300", table, kCodepages);
    try
    {
        tooHigh.Plan(table);
        FAIL("no error");
    }
    catch (const StatementError& error)
    {
        CHECK(error.Position() == 16);
        CHECK(std::string(error.what()) == "RANK has no token for 300 at VNUM 101");
    }

    // RANK + 1 stays in the token table for PAWN and is refused past the last token.
    const auto next = PlanOf("UPDATE mob SET RANK = RANK + 1 WHERE VNUM = 101", table);
    REQUIRE(next.changes.size() == 1);
    CHECK(next.changes[0].after.number == Token(Mob(), rank, "PAWN") + 1);
    const auto last = static_cast<std::int64_t>(Mob().columns[rank].tokens->Size()) - 1 + Mob().columns[rank].style.base;
    CHECK(UpdatePlanError("UPDATE mob SET RANK = " + std::to_string(last + 1) + " WHERE VNUM = 101", table).message
        == "RANK has no token for " + std::to_string(last + 1) + " at VNUM 101");
}

TEST_CASE("A subtype value must name a subtype of the row's type")
{
    auto table = eterproto::app::EditTable(ItemProto());
    auto row = ItemProto().MakeRow();
    const auto type = Col(ItemProto(), "ITEM_TYPE");
    const auto sub = Col(ItemProto(), "SUB_TYPE");
    row[Col(ItemProto(), "ITEM_VNUM~RANGE")].number = 10;
    row[type].number = Token(ItemProto(), type, "ITEM_WEAPON");
    row[sub].number = 0;
    table.Load({ row }, {});
    const auto groupSize = static_cast<std::int64_t>(ItemProto().columns[sub].subtypes->Group(row[type].number)->Size());

    CHECK(PlanOf("UPDATE item SET SUB_TYPE = 1", table).changes.size() == 1);
    CHECK(UpdatePlanError("UPDATE item SET SUB_TYPE = " + std::to_string(groupSize), table).message
        == "SUB_TYPE has no token for " + std::to_string(groupSize) + " at ITEM_VNUM~RANGE 10");
}

TEST_CASE("Division by zero names the row")
{
    const auto table = MobTable();
    const Update update("UPDATE mob SET EXP = EXP / (LEVEL - 20)", table, kCodepages);
    try
    {
        update.Plan(table);
        FAIL("no error");
    }
    catch (const StatementError& error)
    {
        CHECK(error.Position() == 26);
        CHECK(std::string(error.what()) == "division by zero at VNUM 101");
    }
}

TEST_CASE("Scope limits rows")
{
    const auto table = MobTable();
    std::vector<char> scope(table.Size(), 0);
    scope[2] = 1;
    const auto preview = PlanOf("UPDATE mob SET EXP = 7", table, &scope);
    CHECK(preview.rowsMatched == 1);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].row == 2);
}

TEST_CASE("Unchanged cells are not listed")
{
    const auto table = MobTable();
    const auto preview = PlanOf("UPDATE mob SET EXP = EXP", table);
    CHECK(preview.changes.empty());
    CHECK(preview.rowsMatched == 4);
}

TEST_CASE("Text and real assignments")
{
    const auto table = MobTable();
    auto preview = PlanOf("UPDATE mob SET locale_name = 'Wölf' WHERE VNUM = 101", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.text == "W\xF6lf");
    preview = PlanOf("UPDATE mob SET NAME = locale_name WHERE VNUM = 2091", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.text == "Schw\xE4rze Spinne");
    preview = PlanOf("UPDATE mob SET DAM_MULTIPLY = 1.5 WHERE VNUM = 101", table);
    REQUIRE(preview.changes.size() == 1);
    CHECK(preview.changes[0].after.real == 1.5f);
}

TEST_CASE("Apply is one undo step")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    const auto ai = Col(Mob(), "AI_FLAG");
    const Update update("UPDATE mob SET EXP = EXP * 2, AI_FLAG = AI_FLAG - HOVER", table, kCodepages);
    update.Apply(table, update.Plan(table));
    CHECK(table.At(1)[exp].number == 48160);
    CHECK(table.At(0)[exp].number == 30);
    CHECK(table.UnknownAt(1, ai) == nullptr);
    CHECK(table.UndoDepth() == 1);
    CHECK(table.Undo());
    CHECK(table.At(1)[exp].number == 24080);
    REQUIRE(table.UnknownAt(1, ai));
    CHECK(*table.UnknownAt(1, ai) == eterproto::app::Unknown{ "HOVER" });
}
