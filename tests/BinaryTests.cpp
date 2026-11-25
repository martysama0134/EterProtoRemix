#include <doctest/doctest.h>
#include <eterproto/Binary.h>
#include <eterproto/Schema.h>

#include <cstring>
#include <vector>

namespace {

constexpr std::string_view kSchema = R"({
  "eterproto": 1,
  "tokens": { "item_type": ["ITEM_NONE", "ITEM_WEAPON"] },
  "structs": {
    "TypeValue": { "fields": [["type", "u8"], ["value", "i32"]] },
    "Item": { "size": 48, "fields": [["vnum", "u32"], ["vnum_range", "u32"], ["name", "char[25]"], ["type", "u8"], ["limits", "TypeValue[2]"], ["mul", "f32"]] },
    "ItemOld": { "fields": [["vnum", "u32"], ["name", "char[25]"]] }
  },
  "protos": {
    "item": {
      "binary": { "container": "MIPX", "struct": "Item", "key": [1, 2, 3, 4], "read_also": ["ItemOld"] },
      "columns": [
        { "txt": "VNUM", "kind": "vnum_range", "field": "vnum", "range": "vnum_range" },
        { "txt": "NAME", "kind": "text" },
        { "txt": "TYPE", "kind": "enum", "tokens": "item_type" },
        { "txt": "LIMIT_TYPE0", "field": "limits[0].type", "sql": "limittype0" },
        { "txt": "LIMIT_VALUE1", "field": "limits[1].value", "sql": "limitvalue1" },
        { "txt": "MUL", "kind": "real" },
        { "txt": "GOLD", "unbound": true }
      ]
    }
  }
})";

std::int32_t I32At(const std::vector<std::byte>& bytes, std::size_t offset)
{
    std::int32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

}

TEST_CASE("A flag value above 32 bits does not fit a u32 leaf")
{
    const auto schema = eterproto::Schema::Parse(R"({
      "eterproto": 1,
      "tokens": { "ai": { "flags": ["A0", "A1"] } },
      "structs": { "Narrow": { "fields": [["vnum", "u32"], ["ai", "u32"]] }, "Wide": { "fields": [["vnum", "u32"], ["ai", "u64"]] } },
      "protos": { "mob": { "binary": { "container": "MMPT", "struct": "Narrow", "key": [1, 2, 3, 4], "read_also": ["Wide"] },
        "columns": [ { "txt": "VNUM" }, { "txt": "AI", "kind": "flags", "tokens": "ai" } ] } }
    })");
    const auto& mob = schema.GetProto("mob");
    auto row = mob.MakeRow();
    row[0].number = 1;

    for (const auto value : { std::uint64_t{ 0xFFFFFFFF }, std::uint64_t{ 1 } << 32 })
    {
        row[1].number = static_cast<std::int64_t>(value);
        std::vector<std::byte> narrow(8);
        eterproto::Context ctx(true);
        eterproto::EncodeRecord(mob, eterproto::Bind(mob, *mob.binary->layout), row, narrow, ctx);
        CHECK(ctx.Issues().size() == (value > 0xFFFFFFFF ? 1u : 0u));
    }

    row[1].number = static_cast<std::int64_t>((std::uint64_t{ 1 } << 63) | 2);
    std::vector<std::byte> wide(12);
    eterproto::Context ctx;
    eterproto::EncodeRecord(mob, eterproto::Bind(mob, *mob.binary->readAlso[0]), row, wide, ctx);
    CHECK(ctx.Issues().empty());
    std::uint64_t stored = 0;
    std::memcpy(&stored, wide.data() + 4, 8);
    CHECK(stored == ((std::uint64_t{ 1 } << 63) | 2));
}

TEST_CASE("Records encode at the layout offsets and decode back")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    const auto binding = eterproto::Bind(item, *item.binary->layout);

    auto row = item.MakeRow();
    row[0].number = 100;
    row[0].extra = 9;
    row[1].text = "\xB0\xA1\xB3\xAA";
    row[2].number = 1;
    row[3].number = 7;
    row[4].number = -5;
    row[5].real = 1.4f;
    row[6].number = 12345;

    std::vector<std::byte> record(48);
    eterproto::Context ctx;
    eterproto::EncodeRecord(item, binding, row, record, ctx);
    CHECK(I32At(record, 0) == 100);
    CHECK(I32At(record, 4) == 9);
    CHECK(static_cast<unsigned char>(record[8]) == 0xB0);
    CHECK(static_cast<unsigned char>(record[33]) == 1);
    CHECK(static_cast<unsigned char>(record[34]) == 7);
    CHECK(I32At(record, 40) == -5);

    eterproto::Row back;
    eterproto::DecodeRecord(item, binding, record, back);
    CHECK(back[0].number == 100);
    CHECK(back[0].extra == 9);
    CHECK(back[1].text == "\xB0\xA1\xB3\xAA");
    CHECK(back[4].number == -5);
    CHECK(back[5].real == doctest::Approx(1.4f));
    CHECK(back[6].number == 0);
}

TEST_CASE("Width checks: -1 stores as 0xFF, overflow is an error")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    const auto binding = eterproto::Bind(item, *item.binary->layout);
    std::vector<std::byte> record(48);

    auto row = item.MakeRow();
    row[2].number = -1;
    eterproto::Context ctx;
    eterproto::EncodeRecord(item, binding, row, record, ctx);
    CHECK(static_cast<unsigned char>(record[33]) == 0xFF);
    eterproto::Row back;
    eterproto::DecodeRecord(item, binding, record, back);
    CHECK(back[2].number == 255);

    row[2].number = 300;
    eterproto::Context strict;
    eterproto::EncodeRecord(item, binding, row, record, strict);
    REQUIRE(strict.Stopped());
    CHECK(strict.StopIssue().message == "value does not fit the 8-bit field");
    CHECK(strict.StopIssue().column == "TYPE");

    eterproto::Context lenient(true);
    eterproto::EncodeRecord(item, binding, row, record, lenient);
    CHECK(static_cast<unsigned char>(record[33]) == 44);
    CHECK(lenient.Issues().size() == 1);

    CHECK(eterproto::FitsWidth(255, 1));
    CHECK(eterproto::FitsWidth(-128, 1));
    CHECK_FALSE(eterproto::FitsWidth(256, 1));
    CHECK(eterproto::FitsWidth(4294967295LL, 4));
    CHECK_FALSE(eterproto::FitsWidth(4294967296LL, 4));
}

TEST_CASE("Long text is cut with a warning")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    const auto binding = eterproto::Bind(item, *item.binary->layout);
    std::vector<std::byte> record(48);
    auto row = item.MakeRow();
    row[1].text = std::string(30, 'A');
    eterproto::Context ctx;
    eterproto::EncodeRecord(item, binding, row, record, ctx);
    REQUIRE(ctx.Issues().size() == 1);
    CHECK(ctx.Issues()[0].warning);
    eterproto::Row back;
    eterproto::DecodeRecord(item, binding, record, back);
    CHECK(back[1].text == std::string(24, 'A'));
}

TEST_CASE("An older layout without a range leaf decodes with range 0")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    const auto binding = eterproto::Bind(item, *item.binary->readAlso[0]);
    std::vector<std::byte> record(29);
    const std::uint32_t vnum = 300;
    std::memcpy(record.data(), &vnum, 4);
    std::memcpy(record.data() + 4, "Old", 3);
    eterproto::Row back;
    eterproto::DecodeRecord(item, binding, record, back);
    CHECK(back[0].number == 300);
    CHECK(back[0].extra == 0);
    CHECK(back[1].text == "Old");
    CHECK(back[2].number == 0);
}
