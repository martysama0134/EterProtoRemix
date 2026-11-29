#include <doctest/doctest.h>

#include "DuplicateRows.h"
#include "EditFixtures.h"
#include "EditTable.h"

#include <vector>

using eterproto::Row;
using eterproto::app::DuplicateRows;
using eterproto::app::EditTable;
using eterproto::app::FirstTaken;
using eterproto::app::GroupKeys;
using eterproto::app::KeySpan;
using eterproto::app::NearestFreeShift;
using eterproto::app::NextFreeKey;
using eterproto::app::ShiftKeys;
using eterproto::app::TakenKeys;
using namespace editfixtures;

namespace {

const eterproto::Proto& Item()
{
    return Reference().GetProto("item");
}

Row ItemRow(std::int64_t vnum, std::int64_t refined = 0, std::int64_t range = 0)
{
    auto row = Item().MakeRow();
    row[Item().key].number = vnum;
    row[Item().key].extra = range;
    row[Item().Find("refined_vnum")].number = refined;
    return row;
}

}

TEST_CASE("The nearest free shift moves the whole group onto free keys, up first on a tie")
{
    const std::vector<KeySpan> taken{ { 10, 19 }, { 20, 29 }, { 40, 49 } };
    // 10-19 by tens: 30-39 is free.
    CHECK(NearestFreeShift(taken, std::vector<KeySpan>{ { 10, 19 } }, 10) == 20);
    // One row by ones: 30 is 9 up, 9 is 12 down.
    CHECK(NearestFreeShift(taken, std::vector<KeySpan>{ { 21, 21 } }, 1) == 9);
    // As near up as down: up.
    CHECK(NearestFreeShift(std::vector<KeySpan>{ { 5, 5 } }, std::vector<KeySpan>{ { 5, 5 } }, 1) == 1);
    // The group keeps its spacing: +1 would put 12 on 13.
    CHECK(NearestFreeShift(std::vector<KeySpan>{ { 10, 10 }, { 12, 13 } }, std::vector<KeySpan>{ { 10, 10 }, { 12, 12 } }, 1) == -1);
    // Keys stay in 1..maxKey.
    CHECK(NearestFreeShift(std::vector<KeySpan>{ { 1, 3 } }, std::vector<KeySpan>{ { 1, 3 } }, 1, 5) == std::nullopt);
    CHECK(NearestFreeShift(std::vector<KeySpan>{ { 1, 3 } }, std::vector<KeySpan>{ { 1, 1 } }, 1, 5) == 3);

    CHECK(FirstTaken(taken, std::vector<KeySpan>{ { 10, 19 } }, 20) == std::nullopt);
    CHECK(FirstTaken(taken, std::vector<KeySpan>{ { 10, 19 } }, 15) == 25);
    CHECK(FirstTaken(taken, std::vector<KeySpan>{ { 10, 19 } }, 0) == 10);

    // The next free key after a row: past every span it runs into.
    CHECK(NextFreeKey(taken, 19) == 30);
    CHECK(NextFreeKey(taken, 30) == 31);
    CHECK(NextFreeKey(taken, 39) == 50);
    CHECK(NextFreeKey(taken, 0) == 1);
    CHECK(NextFreeKey(std::vector<KeySpan>{ { 1, 5 } }, 3, 5) == std::nullopt);
}

TEST_CASE("Shifting rows moves their keys and the refined vnums that point among them")
{
    EditTable table(Item());
    table.Load({ ItemRow(10, 11), ItemRow(11, 0), ItemRow(20, 11) }, {});
    const std::vector<std::size_t> rows{ 0, 1 };
    ShiftKeys(table, rows, 5);
    const auto key = Item().key;
    const auto refined = Item().Find("refined_vnum");
    CHECK(table.At(0)[key].number == 15);
    CHECK(table.At(0)[refined].number == 16);
    CHECK(table.At(1)[key].number == 16);
    CHECK(table.At(2)[refined].number == 11);   // not shifted: another row's link
    CHECK(TakenKeys(table, rows) == std::vector<KeySpan>{ { 20, 20 } });
    REQUIRE(table.Undo());
    CHECK(table.At(0)[key].number == 10);
}

TEST_CASE("Duplicating rows: new keys, ranges kept, refined vnums inside the group follow, one undo step")
{
    EditTable table(Item());
    table.Load({ ItemRow(10, 11), ItemRow(11, 12), ItemRow(12, 0), ItemRow(20, 21), ItemRow(30, 0, 4), ItemRow(50, 99) }, {});
    const std::vector<std::size_t> rows{ 0, 1, 2, 4 };
    const auto group = GroupKeys(table, rows);
    CHECK(group == std::vector<KeySpan>{ { 10, 10 }, { 11, 11 }, { 12, 12 }, { 30, 34 } });
    const auto taken = TakenKeys(table);
    CHECK(taken.size() == 6);

    const auto added = DuplicateRows(table, rows, 100);
    REQUIRE(added.size() == 4);
    const auto key = Item().key;
    const auto refined = Item().Find("refined_vnum");
    CHECK(table.At(added[0])[key].number == 110);
    CHECK(table.At(added[0])[refined].number == 111);   // 11 is in the group
    CHECK(table.At(added[1])[refined].number == 112);
    CHECK(table.At(added[2])[refined].number == 0);
    CHECK(table.At(added[3])[key].number == 130);
    CHECK(table.At(added[3])[key].extra == 4);
    CHECK(table.LiveCount() == 10);

    // A refined vnum outside the group stays.
    const auto other = DuplicateRows(table, std::vector<std::size_t>{ 5 }, 1);
    CHECK(table.At(other[0])[refined].number == 99);

    REQUIRE(table.Undo());
    REQUIRE(table.Undo());
    CHECK(table.LiveCount() == 6);
}
