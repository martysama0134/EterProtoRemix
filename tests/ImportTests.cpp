#include <doctest/doctest.h>

#include "Import.h"

#include <eterproto/Schema.h>

namespace {

constexpr std::string_view kDumpProto = R"({
  "item": {
    "types": ["ITEM_NONE", "ITEM_WEAPON"],
    "subTypes": { "1": ["WEAPON_SWORD", "WEAPON_DAGGER"] },
    "antiFlags": ["ANTI_FEMALE", "ANTI_MALE"],
    "limitTypes": ["LIMIT_NONE", "LEVEL"]
  },
  "mob": {
    "ranks": ["PAWN", "S_PAWN"],
    "aiFlags": ["AGGR", "NOMOVE"]
  }
})";

}

TEST_CASE("DumpProto.json converts into schema token tables")
{
    const auto tokens = eterproto::Json::Parse(eterproto::app::ImportDumpProto(kDumpProto));
    REQUIRE(tokens.IsObject());
    CHECK(tokens.Find("item_type")->Items()[1].String() == "ITEM_WEAPON");
    CHECK(tokens.Find("item_subtype")->Find("parent")->String() == "item_type");
    CHECK(tokens.Find("item_subtype")->Find("1")->Items()[1].String() == "WEAPON_DAGGER");
    CHECK(tokens.Find("anti_flag")->Find("flags")->Items()[0].String() == "ANTI_FEMALE");
    CHECK(tokens.Find("limit_type")->IsArray());
    CHECK(tokens.Find("mob_rank")->Items().size() == 2);
    CHECK(tokens.Find("ai_flag")->Find("flags")->Items()[1].String() == "NOMOVE");
}

TEST_CASE("The imported tokens load inside a schema")
{
    const auto schema = eterproto::Schema::Parse(R"({ "eterproto": 1, "tokens": )" + eterproto::app::ImportDumpProto(kDumpProto)
        + R"(, "protos": { "item": { "columns": [ { "txt": "VNUM" }, { "txt": "TYPE", "kind": "enum", "tokens": "item_type" }, { "txt": "SUB_TYPE", "kind": "subtype", "tokens": "item_subtype", "field": "subtype" } ] } } })");
    CHECK(schema.FindSubTypes("item_subtype")->Group(1)->Size() == 2);
}

TEST_CASE("Unknown DumpProto.json keys are reported")
{
    CHECK_THROWS_WITH(eterproto::app::ImportDumpProto(R"({ "item": { "typez": [] } })"), doctest::Contains("item.typez"));
    CHECK_THROWS_WITH(eterproto::app::ImportDumpProto(R"({ "pets": {} })"), doctest::Contains("pets"));
}
