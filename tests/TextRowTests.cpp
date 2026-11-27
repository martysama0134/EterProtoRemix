#include <doctest/doctest.h>
#include <eterproto/TextRow.h>
#include <eterproto/Tsv.h>

#include <optional>
#include <vector>

using eterproto::Column;
using eterproto::Kind;

namespace {

const eterproto::TokenTable kTypes({ "ITEM_NONE", "ITEM_WEAPON" });
const eterproto::TokenTable kAnti({ "ANTI_FEMALE", "ANTI_MALE" }, true);
const eterproto::TokenTable kLimits({ "LIMIT_NONE", "LEVEL" });
const eterproto::SubTypeTable kSubTypes(&kTypes, { { 1, eterproto::TokenTable({ "WEAPON_SWORD", "WEAPON_DAGGER" }) } });
const eterproto::TokenStyle kItem{ "NONE", " | ", 0 };

Column Make(std::string label, Kind kind, std::string field)
{
    Column column;
    column.label = std::move(label);
    column.kind = kind;
    column.field = std::move(field);
    column.sql = column.field;
    column.style = kItem;
    return column;
}

eterproto::Proto MakeProto()
{
    auto vnum = Make("VNUM", Kind::VnumRange, "vnum");
    vnum.range = "vnum_range";
    auto locale = Make("", Kind::LocaleName, "locale_name");
    auto type = Make("TYPE", Kind::Enum, "type");
    type.tokens = &kTypes;
    type.required = true;
    auto subtype = Make("SUB_TYPE", Kind::SubType, "subtype");
    subtype.subtypes = &kSubTypes;
    subtype.parent = 3;
    subtype.required = true;
    auto anti = Make("ANTI", Kind::Flags, "anti_flags");
    anti.tokens = &kAnti;
    auto limit = Make("LIMIT_TYPE0", Kind::Enum, "limits[0].type");
    limit.tokens = &kLimits;
    limit.required = true;

    eterproto::Proto proto;
    proto.name = "item";
    proto.columns = { vnum, Make("NAME", Kind::Text, "name"), locale, type, subtype, anti, limit,
        Make("LIMIT_VALUE0", Kind::Number, "limits[0].value"), Make("MUL", Kind::Real, "mul"), Make("", Kind::Number, "weight") };
    proto.key = 0;
    proto.locale = 2;
    proto.localeFallback = 1;
    return proto;
}

std::vector<std::string_view> Cells(std::initializer_list<std::string_view> cells)
{
    return cells;
}

}

TEST_CASE("A txt row reads into column values")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    eterproto::Context ctx;
    eterproto::ReadTextRow(proto, row, Cells({ "100~109", "Sword", "ITEM_WEAPON", "WEAPON_DAGGER", "ANTI_MALE", "LEVEL", "30", "1.4" }), ctx);

    CHECK(row[0].number == 100);
    CHECK(row[0].extra == 9);
    CHECK(row[1].text == "Sword");
    CHECK(row[3].number == 1);
    CHECK(row[4].number == 1);
    CHECK(row[5].number == 2);
    CHECK(row[6].number == 1);
    CHECK(row[7].number == 30);
    CHECK(row[8].real == doctest::Approx(1.4f));
    CHECK(row[9].number == 0);
}

TEST_CASE("Write produces the legacy text form and header")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    row[0].number = 100;
    row[0].extra = 9;
    row[1].text = "Sword";
    row[3].number = 1;
    row[4].number = 1;
    row[5].number = 3;
    row[6].number = 1;
    row[7].number = 30;
    row[8].real = 1.0f;

    std::string line;
    eterproto::WriteTextRow(proto, row, line);
    CHECK(line == "100~109\tSword\tITEM_WEAPON\tWEAPON_DAGGER\tANTI_FEMALE | ANTI_MALE\tLEVEL\t30\t1.0");
    CHECK(eterproto::TextHeader(proto) == "VNUM\tNAME\tTYPE\tSUB_TYPE\tANTI\tLIMIT_TYPE0\tLIMIT_VALUE0\tMUL");
}

TEST_CASE("255 in a byte enum prints the none token")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    row[0].number = 1;
    row[3].number = 255;
    row[4].number = 255;
    std::string line;
    eterproto::WriteTextRow(proto, row, line);
    CHECK(line == "1\t\tNONE\t0\tNONE\tLIMIT_NONE\t0\t0.0");
}

TEST_CASE("Missing trailing cells read as empty without an error")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    eterproto::Context ctx;
    eterproto::ReadTextRow(proto, row, Cells({ "5", "Short", "ITEM_NONE", "0", "NONE", "LIMIT_NONE" }), ctx);
    CHECK(row[0].number == 5);
    CHECK(row[7].number == 0);
    CHECK(row[8].real == 0.0f);
    CHECK(ctx.Issues().empty());
}

TEST_CASE("Strict mode stops at the first issue with row, column and token")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    eterproto::Context ctx;
    ctx.row = 812;
    eterproto::ReadTextRow(proto, row, Cells({ "1", "x", "ITEM_NONE", "0", "ANTI_SEL", "BAD_LIMIT", "0", "1.0" }), ctx);
    REQUIRE(ctx.Stopped());
    CHECK(ctx.Issues().size() == 1);
    CHECK(eterproto::Describe(ctx.StopIssue(), "item_proto.txt") == "item_proto.txt:812 ANTI: unknown flag \"ANTI_SEL\"");
}

TEST_CASE("Lenient mode records the issue and keeps known flags")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    eterproto::Context ctx(true);
    eterproto::ReadTextRow(proto, row, Cells({ "1", "x", "ITEM_NONE", "0", "ANTI_MALE|ANTI_SEL", "LIMIT_NONE", "0", "1.0" }), ctx);
    CHECK(row[5].number == 2);
    REQUIRE(ctx.Issues().size() == 1);
    CHECK(ctx.Issues()[0].token == "ANTI_SEL");
}

TEST_CASE("Required enums are fatal even in lenient mode, NONE included")
{
    const auto proto = MakeProto();
    const auto stops = [&](std::initializer_list<std::string_view> cells) {
        auto row = proto.MakeRow();
        eterproto::Context ctx(true);
        eterproto::ReadTextRow(proto, row, Cells(cells), ctx);
        return ctx.Stopped();
    };
    CHECK(stops({ "1", "x", "ITEM_WEPON", "0", "NONE", "LIMIT_NONE" }));
    CHECK(stops({ "1", "x", "NONE", "0", "NONE", "LIMIT_NONE" }));
    CHECK(stops({ "1", "x", "ITEM_WEAPON", "WEAPON_AXE", "NONE", "LIMIT_NONE" }));
    CHECK_FALSE(stops({ "1", "x", "ITEM_WEAPON", "WEAPON_SWORD", "NONE", "LIMIT_NONE" }));
}

TEST_CASE("Vnum ranges: invalid ones zero the row key and report")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    eterproto::Context ctx(true);
    eterproto::ReadTextRow(proto, row, Cells({ "109~100", "x", "ITEM_NONE", "0", "NONE", "LIMIT_NONE" }), ctx);
    CHECK(row[0].number == 0);
    CHECK(ctx.Issues().size() == 1);

    eterproto::Context plain;
    eterproto::ReadTextRow(proto, row, Cells({ "0", "x", "ITEM_NONE", "0", "NONE", "LIMIT_NONE" }), plain);
    CHECK(row[0].number == 0);
    CHECK(plain.Issues().empty());
}

TEST_CASE("A header with other names only warns; another column count stops a strict read")
{
    const auto proto = MakeProto();

    // Read by position, so names alone don't matter: one warning, for the first that differs. A trailing tab is no column.
    const auto renamed = Cells({ "Vnum", "NAME", "TYPE", "SUBTYPE", "ANTI", "LIMIT_TYPE0", "LIMIT_VALUE0", "MUL", "" });
    eterproto::Context named;
    eterproto::CheckTextHeader(proto, renamed, named);
    CHECK_FALSE(named.Stopped());
    REQUIRE(named.Issues().size() == 1);
    CHECK(named.Issues()[0].warning);
    CHECK(eterproto::Describe(named.Issues()[0], "") == "VNUM: read by position; the file's header calls it \"Vnum\"");

    // Another count is another layout: every later column would be misread.
    const auto shifted = Cells({ "VNUM", "NAME", "TYPE", "SUB_TYPE", "SIZE", "ANTI", "LIMIT_TYPE0", "LIMIT_VALUE0", "MUL" });
    eterproto::Context strict;
    eterproto::CheckTextHeader(proto, shifted, strict);
    REQUIRE(strict.Stopped());
    CHECK(eterproto::Describe(strict.StopIssue(), "") == ": the file has 9 columns, the profile 8: a txt of another profile?");

    eterproto::Context lenient(true);
    eterproto::CheckTextHeader(proto, shifted, lenient);
    REQUIRE(lenient.Issues().size() == 1);
    CHECK(lenient.Issues()[0].warning);
    CHECK_FALSE(lenient.Stopped());
}

TEST_CASE("ApplyLocale uses the names lookup, else the NAME column")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    row[0].number = 100;
    row[1].text = "Sword";
    const auto lookup = [](std::uint32_t vnum) -> std::optional<std::string_view> {
        if (vnum == 100)
            return std::string_view("Schwert");
        return std::nullopt;
    };
    eterproto::ApplyLocale(proto, row, lookup);
    CHECK(row[2].text == "Schwert");
    row[0].number = 101;
    eterproto::ApplyLocale(proto, row, lookup);
    CHECK(row[2].text == "Sword");
}

TEST_CASE("Text cells with tabs, quotes or line breaks are quoted so the txt reads back the same")
{
    const auto proto = MakeProto();
    auto row = proto.MakeRow();
    row[0].number = 1;
    row[1].text = "a\tb \"c\"\r\nd";
    row[3].number = 1;
    row[4].number = 0;
    std::string line = eterproto::TextHeader(proto) + "\r\n";
    eterproto::WriteTextRow(proto, row, line);
    CHECK(line.find("\t\"a\tb \"\"c\"\"\r\nd\"\t") != std::string::npos);

    const auto table = eterproto::TsvTable::Parse(line);
    REQUIRE(table.RowCount() == 2);
    auto back = proto.MakeRow();
    eterproto::Context ctx;
    eterproto::ReadTextRow(proto, back, table.Row(1), ctx);
    CHECK(back[1].text == row[1].text);
    CHECK(ctx.Issues().empty());

    std::string plain;
    eterproto::AppendTextCell(plain, "Sword");
    CHECK(plain == "Sword");

    // The reader trims a line's ends: a last cell ending in a space is quoted to keep it; inside a line it needn't be.
    std::string spaced;
    eterproto::AppendTextCell(spaced, "Cave 9 ");
    CHECK(spaced == "Cave 9 ");
    std::string last;
    eterproto::AppendTextCell(last, "Cave 9 ", true);
    CHECK(last == "\"Cave 9 \"");
    CHECK(std::string(eterproto::TsvTable::Parse("1\t" + last).Row(0)[1]) == "Cave 9 ");
}
