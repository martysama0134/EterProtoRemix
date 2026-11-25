#include <doctest/doctest.h>

#include "EditFixtures.h"
#include "EditTable.h"
#include "Profiles.h"

#include <cfloat>

using eterproto::Row;
using eterproto::Value;
using eterproto::app::EditTable;
using eterproto::app::LeafRange;
using eterproto::app::RangeIssue;
using namespace editfixtures;

namespace {

const eterproto::Proto& Mob()
{
    return Reference().GetProto("mob");
}

Row MobRow(std::int64_t vnum, std::int64_t exp)
{
    auto row = Mob().MakeRow();
    row[Col(Mob(), "VNUM")].number = vnum;
    row[Col(Mob(), "EXP")].number = exp;
    row[Col(Mob(), "NAME")].text = "wolf";
    return row;
}

EditTable MobTable()
{
    EditTable table(Mob());
    table.Load({ MobRow(101, 15), MobRow(102, 582), MobRow(103, 819) }, {});
    return table;
}

Value Number(std::int64_t number)
{
    Value value;
    value.number = number;
    return value;
}

}

TEST_CASE("Unknown flags survive known flag changes")
{
    const auto ai = Col(Mob(), "AI_FLAG");
    auto row = MobRow(101, 15);
    row[ai].number = Flag(Mob(), ai, "AGGR");
    EditTable table(Mob());
    table.Load({ row }, { { { 0, ai }, { "FALL" } } });
    CHECK(table.FormatCell(0, ai) == "AGGR,FALL");
    table.Set(0, ai, Number(Flag(Mob(), ai, "AGGR") | Flag(Mob(), ai, "COWARD")));
    CHECK(table.FormatCell(0, ai) == "AGGR,COWARD,FALL");
    table.Set(0, ai, Number(0));
    CHECK(table.FormatCell(0, ai) == "FALL");
    REQUIRE(table.UnknownAt(0, ai));
    CHECK(*table.UnknownAt(0, ai) == eterproto::app::Unknown{ "FALL" });
    table.SetUnknown(0, ai, {});
    CHECK(table.FormatCell(0, ai).empty());
    CHECK(table.UnknownAt(0, ai) == nullptr);
}

TEST_CASE("An enum with an unknown token keeps its text until assigned")
{
    const auto rank = Col(Mob(), "RANK");
    EditTable table(Mob());
    table.Load({ MobRow(101, 15) }, { { { 0, rank }, { "ELITE" } } });
    CHECK(table.FormatCell(0, rank) == "ELITE");
    table.Set(0, rank, Number(Token(Mob(), rank, "BOSS")));
    CHECK(table.FormatCell(0, rank) == "BOSS");
    CHECK(table.UnknownAt(0, rank) == nullptr);
    CHECK(table.Undo());
    CHECK(table.FormatCell(0, rank) == "ELITE");
}

TEST_CASE("Dirty follows the saved snapshot, undo cleans it")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    CHECK(table.DirtyCount() == 0);
    table.Set(0, exp, Number(20));
    CHECK(table.Dirty(0, exp));
    CHECK_FALSE(table.Dirty(1, exp));
    CHECK(table.DirtyCount() == 1);
    CHECK(table.UndoDepth() == 1);
    CHECK(table.Undo());
    CHECK_FALSE(table.Dirty(0, exp));
    CHECK(table.DirtyCount() == 0);
    CHECK_FALSE(table.Undo());
    CHECK(table.Redo());
    CHECK(table.Dirty(0, exp));
    CHECK(table.At(0)[exp].number == 20);
    CHECK_FALSE(table.Redo());

    table.Set(0, exp, Number(20));
    CHECK(table.UndoDepth() == 1);   // setting the same value is not an edit
}

TEST_CASE("Version changes with every edit, undo and save")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    auto version = table.Version();
    table.Set(0, exp, Number(20));
    CHECK(table.Version() != version);
    version = table.Version();
    table.Set(0, exp, Number(20));
    CHECK(table.Version() == version);
    table.Undo();
    CHECK(table.Version() != version);
    version = table.Version();
    table.Delete(1);
    CHECK(table.Version() != version);
    version = table.Version();
    table.MarkSaved();
    CHECK(table.Version() != version);
    CHECK(table.LiveCount() == 2);
}

TEST_CASE("A new edit clears the redo stack")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    table.Set(0, exp, Number(20));
    table.Undo();
    table.Set(1, exp, Number(30));
    CHECK_FALSE(table.Redo());
}

TEST_CASE("Begin/Commit makes one undo step")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    table.Begin();
    table.Set(0, exp, Number(1));
    table.Set(1, exp, Number(2));
    table.Set(2, exp, Number(3));
    table.Commit();
    CHECK(table.UndoDepth() == 1);
    CHECK(table.DirtyCount() == 3);
    CHECK(table.Undo());
    CHECK(table.At(0)[exp].number == 15);
    CHECK(table.At(1)[exp].number == 582);
    CHECK(table.At(2)[exp].number == 819);

    table.Begin();
    table.Commit();
    CHECK(table.UndoDepth() == 0);   // an empty group adds no step
}

TEST_CASE("Add, Duplicate, Delete keep indexes stable and undo")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    const auto copy = table.Duplicate(0);
    CHECK(copy == 3);
    CHECK(table.Size() == 4);
    CHECK(table.At(copy) == table.At(0));
    CHECK(table.Added(copy));
    CHECK_FALSE(table.Added(0));
    CHECK(table.DirtyCount() == 1);

    table.Delete(0);
    CHECK(table.Deleted(0));
    CHECK(table.Size() == 4);
    CHECK(table.DirtyCount() == 2);
    CHECK(table.LiveRows().size() == 3);

    CHECK(table.Undo());
    CHECK_FALSE(table.Deleted(0));
    CHECK(table.Undo());
    CHECK(table.Size() == 3);
    CHECK(table.Redo());
    CHECK(table.Size() == 4);
    CHECK(table.Added(3));

    const auto added = table.Add(MobRow(200, 5));
    CHECK(added == 4);
    CHECK(table.At(added)[exp].number == 5);
    table.Delete(added);
    CHECK(table.DirtyCount() == 1);   // an added row that is deleted again is nothing to save
}

TEST_CASE("MarkSaved clears dirty and added")
{
    auto table = MobTable();
    const auto exp = Col(Mob(), "EXP");
    table.Set(0, exp, Number(20));
    table.Duplicate(1);
    table.Delete(2);
    table.MarkSaved();
    CHECK(table.DirtyCount() == 0);
    CHECK_FALSE(table.Added(3));
    CHECK_FALSE(table.Dirty(0, exp));
    CHECK(table.Deleted(2));

    CHECK(table.Undo());   // undeleting a row the save removed makes it new again
    CHECK(table.Added(2));
    CHECK(table.DirtyCount() == 1);
    CHECK(table.Undo());   // un-adding a row the save wrote deletes it
    CHECK(table.Size() == 4);
    CHECK(table.Deleted(3));
    CHECK(table.DirtyCount() == 2);
    CHECK(table.Redo());
    CHECK_FALSE(table.Deleted(3));
    CHECK(table.DirtyCount() == 1);
}

TEST_CASE("FormatRow joins txt cells and quotes text")
{
    auto table = MobTable();
    const auto name = Col(Mob(), "NAME");
    Value text;
    text.text = "a\tb";
    table.Set(0, name, text);
    const auto row = table.FormatRow(0);
    CHECK(row.starts_with("101\t\"a\tb\"\t"));
    CHECK(row.find('\n') == std::string::npos);
}

TEST_CASE("Leaf ranges come from the struct the profile writes")
{
    const auto& mob = Mob();
    CHECK(LeafRange(mob, Col(mob, "LEVEL"))->max == 255);
    CHECK(LeafRange(mob, Col(mob, "LEVEL"))->min == 0);
    CHECK(LeafRange(mob, Col(mob, "DEF"))->max == 65535);
    CHECK(LeafRange(mob, Col(mob, "EXP"))->max == 4294967295.0);
    CHECK(LeafRange(mob, Col(mob, "ATTACK_SPEED"))->min == -32768);
    CHECK(LeafRange(mob, Col(mob, "ATTACK_SPEED"))->max == 32767);
    CHECK(LeafRange(mob, Col(mob, "DAM_MULTIPLY"))->max == FLT_MAX);
    CHECK_FALSE(LeafRange(mob, Col(mob, "NAME")));

    const auto& fixtureMob = Fixture().GetProto("mob");
    CHECK(LeafRange(fixtureMob, 0)->max == 4294967295.0);   // no server struct: the client one still limits it

    CHECK(RangeIssue(mob, Col(mob, "LEVEL"), Number(300)) == std::string("value does not fit the u8 field"));
    CHECK_FALSE(RangeIssue(mob, Col(mob, "LEVEL"), Number(255)));
    CHECK(RangeIssue(mob, Col(mob, "ATTACK_SPEED"), Number(-40000)) == std::string("value does not fit the i16 field"));
}

TEST_CASE("Every built-in profile limits values to the struct it writes")
{
    for (const std::string profile : { "r156", "r199", "r207" })
    {
        CAPTURE(profile);
        const auto schema = eterproto::app::LoadProfileSchema(profile, {});
        const auto& item = schema.GetProto("item");
        const auto& mob = schema.GetProto("mob");
        CHECK(RangeIssue(item, Col(item, "SIZE"), Number(300)) == std::string("value does not fit the u8 field"));
        CHECK_FALSE(RangeIssue(item, Col(item, "SIZE"), Number(3)));
        CHECK(RangeIssue(mob, Col(mob, "LEVEL"), Number(256)) == std::string("value does not fit the u8 field"));
        CHECK_FALSE(LeafRange(item, Col(item, "ATTU_ADDON")));   // not in any client struct: txt and SQL only
    }
}
