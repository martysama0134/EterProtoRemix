#include <doctest/doctest.h>
#include <eterproto/Schema.h>
#include <eterproto/Server.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace {

constexpr std::string_view kSchema = R"({
  "eterproto": 1,
  "tokens": { "item_type": ["ITEM_NONE", "ITEM_WEAPON"] },
  "protos": {
    "item": {
      "style": { "none": "NONE", "join": " | " },
      "columns": [
        { "txt": "VNUM", "kind": "vnum_range", "field": "vnum", "range": "vnum_range" },
        { "txt": "NAME", "kind": "text" },
        { "txt": null, "kind": "locale_name" },
        { "txt": "TYPE", "kind": "enum", "tokens": "item_type", "required": true },
        { "txt": "SIZE" }
      ],
      "rules": [ { "rule": "clamp", "column": "size", "min": 1, "max": 3, "when": ["server"] } ]
    }
  }
})";

struct TestItem
{
    std::uint32_t vnum;
    std::uint32_t range;
    char name[25];
    char locale[25];
    std::uint8_t type;
    std::uint8_t size;
};

void StoreTestItem(TestItem& t, const eterproto::Row& row, eterproto::Context& ctx)
{
    eterproto::Store(t.vnum, row[0].number, ctx, "VNUM");
    eterproto::Store(t.range, row[0].extra, ctx, "VNUM");
    eterproto::StoreText(t.name, row[1].text);
    eterproto::StoreText(t.locale, row[2].text);
    eterproto::Store(t.type, row[3].number, ctx, "TYPE");
    eterproto::Store(t.size, row[4].number, ctx, "SIZE");
}

std::optional<std::string_view> Names(std::uint32_t vnum)
{
    if (vnum == 100)
        return std::string_view("Schwert");
    return std::nullopt;
}

}

TEST_CASE("Store wraps like a C cast and reports overflow")
{
    std::uint8_t byte = 0;
    eterproto::Context ctx(true);
    eterproto::Store(byte, -1, ctx, "X");
    CHECK(byte == 255);
    CHECK(ctx.Issues().empty());
    eterproto::Store(byte, 300, ctx, "X");
    CHECK(byte == 44);
    REQUIRE(ctx.Issues().size() == 1);
    CHECK(ctx.Issues()[0].column == "X");

    eterproto::Context strict;
    eterproto::Store(byte, 256, strict, "X");
    CHECK(strict.Stopped());

    std::int16_t addon = 0;
    eterproto::Store(addon, -1, ctx, "ADDON");
    CHECK(addon == -1);
}

TEST_CASE("StoreText cuts and zero-fills")
{
    char text[5];
    std::memset(text, 'x', sizeof(text));
    eterproto::StoreText(text, "ab");
    CHECK(std::memcmp(text, "ab\0\0\0", 5) == 0);
    eterproto::StoreText(text, "abcdefgh");
    CHECK(std::memcmp(text, "abcd\0", 5) == 0);
}

TEST_CASE("ReadServerRow parses, applies names and server rules, then stores")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& proto = schema.GetProto("item");
    TestItem item{};
    eterproto::Context ctx(true);
    const std::vector<std::string_view> cells{ "100~109", "Sword", "ITEM_WEAPON", "7" };
    CHECK(eterproto::ReadServerRow(proto, cells, &Names, item, ctx, &StoreTestItem) == eterproto::ServerRead::Stored);
    CHECK(item.vnum == 100);
    CHECK(item.range == 9);
    CHECK(std::string_view(item.name) == "Sword");
    CHECK(std::string_view(item.locale) == "Schwert");
    CHECK(item.type == 1);
    CHECK(item.size == 3);
}

TEST_CASE("ReadServerRow skips rows with a bad key and reports fatal cells")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& proto = schema.GetProto("item");
    TestItem item{};
    eterproto::Context skipCtx(true);
    const std::vector<std::string_view> badKey{ "109~100", "Sword", "ITEM_WEAPON", "1" };
    CHECK(eterproto::ReadServerRow(proto, badKey, &Names, item, skipCtx, &StoreTestItem) == eterproto::ServerRead::Skipped);
    CHECK(item.vnum == 0);

    eterproto::Context fatalCtx(true);
    const std::vector<std::string_view> badType{ "5", "Sword", "ITEM_WEPON", "1" };
    CHECK(eterproto::ReadServerRow(proto, badType, &Names, item, fatalCtx, &StoreTestItem) == eterproto::ServerRead::Fatal);
    CHECK(fatalCtx.StopIssue().token == "ITEM_WEPON");
    CHECK(item.vnum == 0);
}

TEST_CASE("IssueLog names the row's vnum and logs each distinct problem once")
{
    eterproto::IssueLog log;
    std::vector<std::string> lines;
    const auto sink = [&](const std::string& line) { lines.push_back(line); };

    eterproto::Context first(true);
    first.column = "AI_FLAG";
    first.Fail("FALL", "unknown flag");
    first.column = "SIZE";
    first.Fail("HUGE", "unknown token");
    log.Report(first, "mob_proto.txt", "101", sink);

    eterproto::Context second(true);
    second.column = "AI_FLAG";
    second.Fail("FALL", "unknown flag");
    second.column = "GOLD";
    second.Warn("102", "sell price 30 above gold 10, gold raised");
    log.Report(second, "mob_proto.txt", "102", sink);

    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "mob_proto.txt AI_FLAG: unknown flag \"FALL\" (vnum 101)");
    CHECK(lines[1] == "mob_proto.txt SIZE: unknown token \"HUGE\" (vnum 101)");
    CHECK(lines[2] == "mob_proto.txt GOLD: sell price 30 above gold 10, gold raised \"102\" (vnum 102)");
    CHECK(eterproto::DescribeAt(first.Issues()[1], "mob_proto.txt", "101") == lines[1]);
}
