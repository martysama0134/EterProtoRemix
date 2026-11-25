#include <doctest/doctest.h>

#include "Migrate.h"

#include <eterproto/Schema.h>

#include <string>
#include <vector>

using eterproto::app::MigrateRows;

namespace {

// Two profiles of the same proto with different column names, token order and columns.
constexpr std::string_view kOld = R"({
  "eterproto": 1,
  "tokens": {
    "type": ["NONE", "WEAPON", "ELK", "GHOST", "ARMOR"],
    "sub": { "parent": "type", "WEAPON": ["SWORD", "DAGGER"], "ARMOR": ["BODY", "SHIELD"] },
    "ai": { "flags": ["AGGR", "NOMOVE", "DARK"] }
  },
  "protos": { "item": { "style": { "none": "NONE", "join": "|" }, "columns": [
    { "txt": "VNUM", "kind": "vnum_range", "field": "vnum", "range": "vnum_range", "unbound": true },
    { "txt": "NAME", "kind": "text", "field": "name", "unbound": true },
    { "txt": null, "kind": "locale_name", "unbound": true },
    { "txt": "TYPE", "kind": "enum", "tokens": "type", "field": "type", "unbound": true },
    { "txt": "SUB", "kind": "subtype", "tokens": "sub", "field": "subtype", "unbound": true },
    { "txt": "AI", "kind": "flags", "tokens": "ai", "field": "ai_flags", "unbound": true },
    { "txt": "MUL", "kind": "real", "field": "mul", "unbound": true },
    { "txt": "GOLD", "field": "gold", "unbound": true },
    { "txt": "OLD", "field": "old", "unbound": true }
  ] } }
})";

constexpr std::string_view kNew = R"({
  "eterproto": 1,
  "tokens": {
    "type": ["NONE", "ARMOR", "WEAPON"],
    "sub": { "parent": "type", "WEAPON": ["DAGGER", "SWORD"] },
    "ai": { "flags": ["NOMOVE", "AGGR"] },
    "ai_ext": { "flags": ["DARK"] }
  },
  "protos": { "item": { "style": { "none": "NONE", "join": "," }, "columns": [
    { "txt": "Vnum", "kind": "vnum_range", "field": "vnum", "range": "vnum_range", "unbound": true },
    { "txt": "Name", "kind": "text", "field": "name", "unbound": true },
    { "txt": null, "kind": "locale_name", "unbound": true },
    { "txt": "Type", "kind": "enum", "tokens": "type", "field": "type", "unbound": true },
    { "txt": "SubType", "kind": "subtype", "tokens": "sub", "field": "subtype", "unbound": true },
    { "txt": "AiFlags0", "kind": "flags", "tokens": "ai", "field": "ai_flags", "unbound": true },
    { "txt": "AiFlags1", "kind": "flags", "tokens": "ai_ext", "field": "ai_flags_ext", "unbound": true },
    { "txt": "Mul", "kind": "real", "field": "mul", "unbound": true },
    { "txt": "Gold", "field": "gold", "unbound": true },
    { "txt": "New", "field": "new", "unbound": true }
  ] } }
})";

const eterproto::Schema& Old()
{
    static const auto schema = eterproto::Schema::Parse(kOld);
    return schema;
}

const eterproto::Schema& New()
{
    static const auto schema = eterproto::Schema::Parse(kNew);
    return schema;
}

eterproto::Row OldRow(std::int64_t type, std::int64_t subtype, std::uint64_t ai, std::int64_t old = 3)
{
    const auto& item = Old().GetProto("item");
    auto row = item.MakeRow();
    row[0].number = 100;
    row[0].extra = 9;
    row[1].text = "\xB0\xA1";
    row[2].text = "Sword";
    row[3].number = type;
    row[4].number = subtype;
    row[5].number = static_cast<std::int64_t>(ai);
    row[6].real = 1.5f;
    row[7].number = 7;
    row[8].number = old;
    return row;
}

std::vector<std::string> Messages(const eterproto::Context& ctx)
{
    std::vector<std::string> out;
    for (const auto& issue : ctx.Issues())
        out.push_back(eterproto::Describe(issue, ""));
    return out;
}

}

TEST_CASE("Migrate moves columns by field and enums and subtypes by token name")
{
    eterproto::Context ctx;
    std::vector<std::string> notes;
    const auto rows = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(1, 1, 0) }, ctx, "new", &notes);
    REQUIRE(rows.size() == 1);
    const auto& row = rows[0];
    CHECK(row[0].number == 100);
    CHECK(row[0].extra == 9);
    CHECK(row[1].text == "\xB0\xA1");
    CHECK(row[2].text == "Sword");
    CHECK(row[3].number == 2); // WEAPON
    CHECK(row[4].number == 0); // DAGGER is first under WEAPON in the new table
    CHECK(row[7].real == 1.5f);
    CHECK(row[8].number == 7);
    CHECK(row[9].number == 0);
    CHECK(Messages(ctx) == std::vector<std::string>{ ": OLD has no column in new; 1 rows lose their value" });
    CHECK(notes == std::vector<std::string>{ "New is new in new; left empty" });
}

TEST_CASE("Migrate maps flag names across one or two columns of the same family")
{
    eterproto::Context ctx;
    // AGGR (old bit 0) and DARK (old bit 2).
    const auto rows = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(0, 0, 0b101) }, ctx, "new");
    CHECK(rows[0][5].number == 0b10); // AGGR is bit 1 of AiFlags0
    CHECK(rows[0][6].number == 0b1);  // DARK is bit 0 of AiFlags1

    eterproto::Context back;
    const auto again = MigrateRows(New().GetProto("item"), Old().GetProto("item"), rows, back, "old");
    CHECK(again[0][5].number == 0b101);
}

TEST_CASE("Values without a name in the source stay numbers, with no error")
{
    eterproto::Context ctx;
    // Type 9 and flag bit 20 have no name in the old tables; subtype 7 has none under WEAPON.
    const auto rows = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(9, 0, 1ull << 20, 0), OldRow(1, 7, 0, 0) }, ctx, "new");
    CHECK(ctx.Issues().empty());
    CHECK(rows[0][3].number == 9);
    CHECK(rows[0][5].number == static_cast<std::int64_t>(1ull << 20));
    CHECK(rows[1][4].number == 7);
}

TEST_CASE("Subtype 0 of a type that has no subtypes in the target is no issue")
{
    // ARMOR has subtypes in the old profile only: 0 is the only subtype the new one can hold, so it is not reported.
    eterproto::Context ctx;
    const auto rows = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(4, 0, 0, 0) }, ctx, "new");
    CHECK(rows[0][3].number == 1); // ARMOR
    CHECK(rows[0][4].number == 0);
    CHECK(ctx.Issues().empty());

    // SHIELD (1) has no place there: still a failure.
    eterproto::Context strict;
    MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(4, 1, 0, 0) }, strict, "new");
    REQUIRE(strict.Stopped());
    CHECK(eterproto::Describe(strict.StopIssue(), "item") == "item:1 SubType: has no subtype in new \"SHIELD\"");
}

TEST_CASE("Migrate keeps none values and refuses tokens the target lacks unless lenient")
{
    eterproto::Context ctx;
    const auto none = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(-1, 0, 0, 0) }, ctx, "new");
    CHECK(none[0][3].number == -1);
    CHECK(ctx.Issues().empty());

    eterproto::Context strict;
    MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(2, 0, 0, 0) }, strict, "new");
    REQUIRE(strict.Stopped());
    CHECK(eterproto::Describe(strict.StopIssue(), "item") == "item:1 Type: has no token in new \"ELK\"");

    // Lenient: ELK is 2, which is WEAPON in the new table, so keeping 2 would change its meaning: it is dropped.
    eterproto::Context lenient(true);
    const auto dropped = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(2, 0, 0, 0) }, lenient, "new");
    CHECK(dropped[0][3].number == -1);
    CHECK_FALSE(lenient.Stopped());
    REQUIRE(lenient.Issues().size() == 1);
    CHECK(lenient.Issues()[0].message == "has no token in new; dropped (2 is WEAPON there)");

    // GHOST is 3, which the new table has no name for: the number is kept.
    eterproto::Context keep(true);
    const auto kept = MigrateRows(Old().GetProto("item"), New().GetProto("item"), { OldRow(3, 0, 0, 0) }, keep, "new");
    CHECK(kept[0][3].number == 3);
    REQUIRE(keep.Issues().size() == 1);
    CHECK(keep.Issues()[0].message == "has no token in new; kept as 3");
}

TEST_CASE("A required target column gets its first token instead of none")
{
    // The txt of a required enum column can't say NONE (r156 LIMIT_TYPE0 needs LIMIT_NONE).
    auto text = std::string(kNew);
    const std::string type = R"("tokens": "type", "field": "type",)";
    text.replace(text.find(type), type.size(), type + R"( "required": true,)");
    const auto required = eterproto::Schema::Parse(text);

    eterproto::Context lenient(true);
    const auto rows = MigrateRows(Old().GetProto("item"), required.GetProto("item"), { OldRow(2, 0, 0, 0), OldRow(-1, 0, 0, 0) }, lenient, "new");
    CHECK(rows[0][3].number == 0); // ELK dropped: NONE, the first token
    CHECK(rows[1][3].number == 0); // none stays none, as the first token
}
