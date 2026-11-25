#include <doctest/doctest.h>

#include "Profiles.h"
#include "Statement.h"
#include "StatementFixtures.h"
#include "StatementText.h"

using eterproto::app::FilterBar;
using eterproto::app::FilterCondition;
using eterproto::app::Form;
using eterproto::app::FormOp;
using eterproto::app::FormRound;
using eterproto::app::FormStatement;
using eterproto::app::Update;
using namespace statementfixtures;

TEST_CASE("Filter bar builds a condition")
{
    const auto& mob = Mob();
    const auto& item = ItemProto();
    CHECK(FilterCondition(mob, {}) == "");
    CHECK(FilterCondition(mob, { .search = " 591 " }) == "VNUM = 591");
    CHECK(FilterCondition(item, { .search = "100-200" }) == "\"ITEM_VNUM~RANGE\" BETWEEN 100 AND 200");
    CHECK(FilterCondition(mob, { .search = "o'neil" }) == "(NAME LIKE '%o''neil%' OR locale_name LIKE '%o''neil%')");
    CHECK(FilterCondition(item, { .search = "Schwert" }) == "(\"ITEM_NAME(K)\" LIKE '%Schwert%' OR locale_name LIKE '%Schwert%')");

    FilterBar bar;
    bar.levelFrom = 20;
    bar.enums = { { Col(mob, "RANK"), Token(mob, Col(mob, "RANK"), "BOSS") } };
    bar.where = "AI_FLAG HAS AGGR";
    CHECK(FilterCondition(mob, bar) == "LEVEL >= 20 AND RANK = BOSS AND (AI_FLAG HAS AGGR)");

    FilterBar ranges;
    ranges.vnumFrom = 100;
    ranges.vnumTo = 200;
    ranges.levelTo = 50;
    CHECK(FilterCondition(mob, ranges) == "VNUM BETWEEN 100 AND 200 AND LEVEL <= 50");
    CHECK(FilterCondition(item, { .levelFrom = 5 }) == "LEVEL >= 5");   // an item's LEVEL comes from its limits

    const auto table = MobTable();
    CHECK_NOTHROW(eterproto::app::Filter(FilterCondition(mob, bar), table, kCodepages));
    CHECK_NOTHROW(eterproto::app::Filter(FilterCondition(mob, { .search = "o'neil" }), table, kCodepages));
}

TEST_CASE("Form builds a statement that parses")
{
    const auto& mob = Mob();
    const auto exp = Col(mob, "EXP");
    const auto table = MobTable();

    std::vector<std::string> statements;
    statements.push_back(FormStatement(mob, { exp, FormOp::Multiply, "1,3" }, "LEVEL >= 50"));
    CHECK(statements.back() == "UPDATE mob SET EXP = EXP * 1.3 WHERE LEVEL >= 50 AND EXP != 0");

    statements.push_back(FormStatement(mob, { exp, FormOp::Percent, "10", FormRound::Down, false }, ""));
    CHECK(statements.back() == "UPDATE mob SET EXP = FLOOR(EXP * (1 + 10 / 100))");

    statements.push_back(FormStatement(mob, { exp, FormOp::Add, "-5", FormRound::Up, true }, ""));
    CHECK(statements.back() == "UPDATE mob SET EXP = CEIL(EXP + -5) WHERE EXP != 0");

    statements.push_back(FormStatement(mob, { exp, FormOp::Set, "100", FormRound::Nearest, false }, "RANK = BOSS OR RANK = KING"));
    CHECK(statements.back() == "UPDATE mob SET EXP = 100 WHERE RANK = BOSS OR RANK = KING");

    statements.push_back(FormStatement(mob, { exp, FormOp::Set, "100" }, "RANK = BOSS OR RANK = KING"));
    CHECK(statements.back() == "UPDATE mob SET EXP = 100 WHERE (RANK = BOSS OR RANK = KING) AND EXP != 0");

    statements.push_back(FormStatement(mob, { Col(mob, "NAME"), FormOp::Set, "it's" }, ""));
    CHECK(statements.back() == "UPDATE mob SET NAME = 'it''s'");

    statements.push_back(FormStatement(mob, { Col(mob, "RANK"), FormOp::Set, "BOSS", FormRound::Nearest, false }, ""));
    CHECK(statements.back() == "UPDATE mob SET RANK = BOSS");

    for (const auto& statement : statements)
    {
        CAPTURE(statement);
        CHECK_NOTHROW(Update(statement, table, kCodepages));
    }
}

TEST_CASE("The form starts on EXP for mobs and on GOLD for items")
{
    CHECK(eterproto::app::DefaultFormColumn(Mob()) == Col(Mob(), "EXP"));
    CHECK(eterproto::app::DefaultFormColumn(ItemProto()) == Col(ItemProto(), "GOLD"));
}

TEST_CASE("Statement examples: item values, item level and mob ones, only those the profile's columns can run")
{
    const auto statements = [](const eterproto::app::EditTable& table) {
        std::string all;
        for (const auto& example : eterproto::app::StatementExamples(table, kCodepages))
        {
            CHECK_FALSE(example.note.empty());
            all += example.statement + "\n";
        }
        return all;
    };
    const auto item = statements(eterproto::app::EditTable(ItemProto()));
    for (const auto* const value : { "VALUE0", "VALUE1", "VALUE2", "VALUE3", "VALUE4", "VALUE5" })
        CHECK(item.find(value) != std::string::npos);
    CHECK(item.find("SET LIMIT_VALUE0 = LIMIT_VALUE0 - 5 WHERE LIMIT_TYPE0 = LEVEL") != std::string::npos);
    CHECK(item.find("WHERE LEVEL >= ") != std::string::npos);
    {
        // LEVEL after LIMIT_TYPE0 = is the token, not the item's level: a level 40 sword becomes level 35.
        const auto& proto = ItemProto();
        auto row = proto.MakeRow();
        row[proto.key].number = 10;
        row[Col(proto, "LIMIT_TYPE0")].number = Token(proto, Col(proto, "LIMIT_TYPE0"), "LEVEL");
        row[Col(proto, "LIMIT_VALUE0")].number = 40;
        eterproto::app::EditTable table(proto);
        table.Load({ row }, {});
        for (const auto& example : eterproto::app::StatementExamples(table, kCodepages))
            if (example.statement.find("LIMIT_TYPE0 = LEVEL") != std::string::npos)
            {
                Update update(example.statement, table, kCodepages);
                const auto preview = update.Plan(table, nullptr);
                REQUIRE(preview.changes.size() == 1);
                CHECK(preview.changes[0].after.number == 35);
            }
    }
    CHECK(item.find("UPDATE mob") == std::string::npos);
    const auto mob = statements(MobTable());
    CHECK(mob.find("UPDATE mob SET EXP = EXP * 1.3 WHERE LEVEL >= 50") != std::string::npos);
    CHECK(mob.find("UPDATE item") == std::string::npos);

    // Profiles that name their columns otherwise get fewer examples, never one that fails.
    for (const auto* const profile : { "r207", "r199", "r207", "r199" })
    {
        CAPTURE(profile);
        const auto schema = eterproto::app::LoadProfileSchema(profile, {});
        for (const auto& proto : schema.Protos())
            for (const auto& example : eterproto::app::StatementExamples(eterproto::app::EditTable(proto), kCodepages))
            {
                CAPTURE(example.statement);
                CHECK_NOTHROW(Update(example.statement, eterproto::app::EditTable(proto), kCodepages));
            }
    }
}
