#include <doctest/doctest.h>
#include <eterproto/Schema.h>

#include <string>

namespace {

constexpr std::string_view kSchema = R"({
  "$schema": "x",
  "eterproto": 1,
  "_comment": "ignored",
  "tokens": {
    "item_type": ["ITEM_NONE", "ITEM_WEAPON", "ITEM_DS"],
    "item_subtype": { "parent": "item_type", "ITEM_WEAPON": ["WEAPON_SWORD", "WEAPON_DAGGER"], "2": ["DS_SLOT1"] },
    "anti_flag": { "flags": ["ANTI_FEMALE", "ANTI_MALE"] },
    "limit_type": ["LIMIT_NONE", "LEVEL", "REAL_TIME_FIRST_USE"]
  },
  "structs": {
    "TypeValue": { "fields": [["type", "u8", "bType"], ["value", "i32", "lValue"]] },
    "Item": { "size": 50, "fields": [["vnum", "u32", "dwVnum"], ["vnum_range", "u32", "dwVnumRange"], ["name", "char[25]", "szName"], ["type", "u8", "bType"], ["subtype", "u8", "bSubType"], ["size", "u8", "bSize"], ["anti_flags", "u32", "dwAntiFlags"], ["limits", "TypeValue[2]", "aLimits"]] },
    "ItemOld": { "fields": [["vnum", "u32"], ["name", "char[25]"]] }
  },
  "protos": {
    "item": {
      "binary": { "container": "MIPX", "struct": "Item", "key": [1, 2, 3, 4], "sort": true, "read_also": ["ItemOld"] },
      "server": "Item",
      "style": { "none": "NONE", "join": " | " },
      "columns": [
        { "txt": "VNUM", "kind": "vnum_range", "field": "vnum", "range": "vnum_range", "sql_range": "vnum_range" },
        { "txt": "NAME", "kind": "text" },
        { "txt": null, "kind": "locale_name", "unbound": true },
        { "txt": "TYPE", "kind": "enum", "tokens": "item_type", "required": true },
        { "txt": "SUB_TYPE", "kind": "subtype", "tokens": "item_subtype", "field": "subtype", "required": true },
        { "txt": "SIZE" },
        { "txt": "ANTI_FLAG", "kind": "flags", "tokens": "anti_flag", "field": "anti_flags", "sql": "antiflag" },
        { "txt": "LIMIT_TYPE0", "kind": "enum", "tokens": "limit_type", "field": "limits[0].type", "sql": "limittype0" },
        { "txt": "LIMIT_VALUE0", "field": "limits[0].value", "sql": "limitvalue0" },
        { "txt": "LIMIT_TYPE1", "kind": "enum", "tokens": "limit_type", "field": "limits[1].type", "sql": "limittype1" },
        { "txt": "LIMIT_VALUE1", "field": "limits[1].value", "sql": "limitvalue1" },
        { "txt": "GOLD", "unbound": true },
        { "txt": "SHOP_BUY_PRICE", "field": "shop_buy_price", "unbound": true },
        { "txt": "ADDON", "field": "addon_type", "unbound": true },
        { "txt": null, "field": "limit_index", "sql": null, "unbound": true }
      ],
      "rules": [
        { "rule": "clamp", "column": "size", "min": 1, "max": 3, "when": ["server"] },
        { "rule": "index_of", "target": "limit_index", "columns": ["limits[0].type", "limits[1].type"], "token": "REAL_TIME_FIRST_USE", "default": -1 },
        { "rule": "clear_if_equal", "a": "limits[0].type", "b": "limits[1].type", "except": "LIMIT_NONE", "clear": ["limits[1].type", "limits[1].value"], "when": ["sql"] },
        { "rule": "vnum_list", "column": "addon_type", "vnums": [180, 190], "span": 9, "value": -1, "otherwise": 0, "when": ["bin"] },
        { "rule": "default_vnum_range", "column": "type", "equals": "ITEM_DS", "range": 99 },
        { "rule": "sell_price_check", "gold": "gold", "price": "shop_buy_price", "divide": 5, "when": ["server"] }
      ]
    }
  }
})";

std::string Replace(std::string_view text, std::string_view from, std::string_view to)
{
    std::string result(text);
    const auto at = result.find(from);
    REQUIRE(at != std::string::npos);
    result.replace(at, from.size(), to);
    return result;
}

std::string ErrorOf(const std::string& text)
{
    try
    {
        eterproto::Schema::Parse(text);
    }
    catch (const eterproto::SchemaError& error)
    {
        return error.what();
    }
    return "no error";
}

}

TEST_CASE("The fixture schema loads with layouts, columns and defaults")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    REQUIRE(item.columns.size() == 15);
    CHECK(item.txtFile == "item_proto.txt");
    CHECK(item.namesFile == "item_names.txt");
    CHECK(item.sqlTable == "item_proto");
    CHECK(item.key == 0);
    CHECK(item.locale == 2);
    CHECK(item.localeFallback == 1);
    CHECK(item.columns[4].parent == 3);
    CHECK(item.columns[5].field == "size");
    CHECK(item.columns[5].sql == "size");
    CHECK(item.columns[6].sql == "antiflag");
    CHECK(item.columns[6].style.join == " | ");
    CHECK(item.columns[2].sql == "locale_name");
    CHECK_FALSE(item.columns[14].InSql());
    CHECK_FALSE(item.columns[14].InText());

    const auto* layout = schema.FindLayout("Item");
    REQUIRE(layout);
    CHECK(layout->size == 50);
    const auto* leaf = layout->Find("limits[1].value");
    REQUIRE(leaf);
    CHECK(leaf->offset == 46);
    CHECK(leaf->scalar == eterproto::Scalar::I32);
    CHECK(leaf->cpp == "aLimits[1].lValue");
    CHECK(schema.FindLayout("ItemOld")->Find("name")->cpp.empty());

    REQUIRE(item.binary);
    CHECK(item.binary->container == eterproto::Container::Item);
    CHECK(item.binary->readAlso.size() == 1);
    CHECK(item.binary->key[3] == 4u);
    CHECK(item.binary->sort);
    CHECK(item.server == layout);
    CHECK(item.rules.size() == 6);
    CHECK(schema.FindProto("mob") == nullptr);
    CHECK_THROWS_AS(schema.GetProto("mob"), eterproto::SchemaError);
}

TEST_CASE("Subtype groups accept parent names and numbers")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto* subtypes = schema.FindSubTypes("item_subtype");
    REQUIRE(subtypes);
    CHECK(subtypes->Group(1)->Find("WEAPON_DAGGER") == 1u);
    CHECK(subtypes->Group(2)->Find("DS_SLOT1") == 0u);
    CHECK(subtypes->Group(0) == nullptr);
}

TEST_CASE("Rules run per source")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    eterproto::Context ctx(true);

    auto row = item.MakeRow();
    row[5].number = 9;
    eterproto::RunRules(item, row, { eterproto::Source::Text }, ctx);
    CHECK(row[5].number == 9);
    CHECK(row[14].number == -1);
    eterproto::RunRules(item, row, { eterproto::Source::Server }, ctx);
    CHECK(row[5].number == 3);

    row[9].number = 2;
    eterproto::RunRules(item, row, { eterproto::Source::Text }, ctx);
    CHECK(row[14].number == 1);

    auto limits = item.MakeRow();
    limits[7].number = 1;
    limits[9].number = 1;
    limits[10].number = 50;
    eterproto::RunRules(item, limits, { eterproto::Source::Sql, true }, ctx);
    CHECK(limits[9].number == 0);
    CHECK(limits[10].number == 0);

    auto addon = item.MakeRow();
    addon[0].number = 185;
    eterproto::RunRules(item, addon, { eterproto::Source::Bin }, ctx);
    CHECK(addon[13].number == -1);
    addon[0].number = 200;
    eterproto::RunRules(item, addon, { eterproto::Source::Bin }, ctx);
    CHECK(addon[13].number == 0);

    auto ds = item.MakeRow();
    ds[3].number = 2;
    eterproto::RunRules(item, ds, { eterproto::Source::Sql, true }, ctx);
    CHECK(ds[0].extra == 0);
    eterproto::RunRules(item, ds, { eterproto::Source::Sql, false }, ctx);
    CHECK(ds[0].extra == 99);

    auto price = item.MakeRow();
    price[11].number = 10;
    price[12].number = 100;
    eterproto::Context priceCtx(true);
    eterproto::RunRules(item, price, { eterproto::Source::Server }, priceCtx);
    CHECK(price[11].number == 20);
    REQUIRE(priceCtx.Issues().size() == 1);
    CHECK(priceCtx.Issues()[0].warning);
}

TEST_CASE("Schema errors name the JSON path")
{
    CHECK(ErrorOf(Replace(kSchema, R"("tokens": "anti_flag")", R"("tokens": "anti_flg")"))
        == "schema: protos.item.columns[6].tokens: unknown token table \"anti_flg\"");
    CHECK(ErrorOf(Replace(kSchema, R"("size": 50)", R"("size": 52)"))
        == "schema: structs.Item.size: size is 52 but the fields add up to 50");
    CHECK(ErrorOf(Replace(kSchema, R"("sort": true)", R"("sorted": true)"))
        == "schema: protos.item.binary.sorted: unknown key");
    CHECK(ErrorOf(Replace(kSchema, R"("rule": "clamp")", R"("rule": "clampp")")).starts_with(
        "schema: protos.item.rules[0].rule: unknown rule \"clampp\""));
    CHECK(ErrorOf(Replace(kSchema, R"("target": "limit_index")", R"("target": "limit_idx")"))
        == "schema: protos.item.rules[1].target: unknown column \"limit_idx\"");
    CHECK(ErrorOf(Replace(kSchema, R"("divide": 5)", R"("divide": 5, "factor": 2)"))
        == "schema: protos.item.rules[5].factor: unknown argument");
    CHECK(ErrorOf(Replace(kSchema, R"(["size", "u8", "bSize"])", R"(["size", "u7", "bSize"])"))
        == "schema: structs.Item.fields[5]: unknown type \"u7\"");
    CHECK(ErrorOf(Replace(kSchema, R"({ "txt": "SIZE" })", R"({ "txt": "SIZE", "kind": "real" })"))
        == "schema: protos.item.binary.struct: column \"size\" (real) cannot use Item.size");
    CHECK(ErrorOf(Replace(kSchema, R"("field": "limits[0].value", "sql": "limitvalue0")", R"("field": "limits[0].value")"))
        == "schema: protos.item.columns[8]: field \"limits[0].value\" is not a valid SQL column name; set \"sql\" (or null)");
    CHECK(ErrorOf(Replace(kSchema, R"("ItemOld": {)", R"("Loop": { "fields": [["self", "Loop"]] }, "ItemOld": {)"))
        == "schema: structs.Loop.fields[0]: struct \"Loop\" contains itself");
    CHECK(ErrorOf(Replace(kSchema, R"("eterproto": 1)", R"("eterproto": 2)"))
        == "schema: eterproto: expected 1 (the schema format version)");
    CHECK(ErrorOf("{").starts_with("schema: line 1"));
}

TEST_CASE("A struct label is read and must be text")
{
    const auto labelled = Replace(kSchema, R"("Item": { "size": 50,)", R"("Item": { "size": 50, "label": "2007",)");
    const auto schema = eterproto::Schema::Parse(labelled);
    CHECK(schema.FindLayout("Item")->label == "2007");
    CHECK(schema.FindLayout("Item")->Display() == "Item (2007)");
    CHECK(schema.FindLayout("ItemOld")->label.empty());
    CHECK(schema.FindLayout("ItemOld")->Display() == "ItemOld");
    CHECK(ErrorOf(Replace(kSchema, R"("Item": { "size": 50,)", R"("Item": { "size": 50, "label": 5,)"))
        == "schema: structs.Item.label: expected a string");
    CHECK_NOTHROW(eterproto::Schema::Parse(Replace(kSchema, R"("eterproto": 1,)", R"("eterproto": 1, "label": "x",)")));
}

TEST_CASE("Explicit SQL column names must be plain identifiers")
{
    CHECK(ErrorOf(Replace(kSchema, R"("sql": "antiflag")", R"("sql": "anti flag")"))
        == "schema: protos.item.columns[6].sql: \"anti flag\" is not a valid SQL column name");
    CHECK(ErrorOf(Replace(kSchema, R"("sql_range": "vnum_range")", R"("sql_range": "vnum`range")"))
        == "schema: protos.item.columns[0].sql_range: \"vnum`range\" is not a valid SQL column name");
}

TEST_CASE("A column field that no struct of the proto has is an error, not a silently dropped value")
{
    CHECK(ErrorOf(Replace(kSchema, R"("field": "limits[0].value", "sql": "limitvalue0")", R"("field": "limits[0].valeu", "sql": "limitvalue0")"))
        == "schema: protos.item.columns[8].field: no struct of this proto has \"limits[0].valeu\" (set \"unbound\": true for a column that is only in txt/SQL)");
    CHECK(ErrorOf(Replace(kSchema, R"("range": "vnum_range")", R"("range": "vnum_rnage")"))
        == "schema: protos.item.columns[0].range: no struct of this proto has \"vnum_rnage\" (set \"unbound\": true for a column that is only in txt/SQL)");
    CHECK(ErrorOf(Replace(kSchema, R"({ "txt": "VNUM", "kind": "vnum_range")", R"({ "txt": "VNUM", "unbound": 1, "kind": "vnum_range")"))
        == "schema: protos.item.columns[0].unbound: expected true or false");
}

TEST_CASE("FromParts joins chunks before parsing")
{
    const auto third = kSchema.size() / 3;
    const std::string_view parts[] = { kSchema.substr(0, third), kSchema.substr(third, third), kSchema.substr(third * 2) };
    const auto schema = eterproto::Schema::FromParts(parts);
    CHECK(schema.Protos().size() == 1);
}

TEST_CASE("A moved schema keeps its internal references")
{
    auto schema = eterproto::Schema::Parse(kSchema);
    const auto moved = std::move(schema);
    const auto& item = moved.GetProto("item");
    CHECK(item.columns[3].tokens->Find("ITEM_DS") == 2u);
    CHECK(item.binary->layout->size == 50);
}

TEST_CASE("A column may name its edit group")
{
    const auto schema = eterproto::Schema::Parse(Replace(kSchema, R"({ "txt": "SIZE" })", R"({ "txt": "SIZE", "group": "Identity" })"));
    const auto& item = schema.GetProto("item");
    CHECK(item.columns[5].group == "Identity");
    CHECK(item.columns[0].group.empty());
    CHECK(ErrorOf(Replace(kSchema, R"({ "txt": "SIZE" })", R"({ "txt": "SIZE", "group": 5 })")).find("group") != std::string::npos);
}

TEST_CASE("binary.compress accepts lzo and snappy, check_unread is a bool")
{
    const auto schema = [](std::string_view binaryExtra) {
        return std::string(R"({"eterproto": 1, "structs": {"S": {"fields": [["vnum", "u32"]]}}, "protos": {"p": {
          "binary": {"container": "MIPX", "struct": "S", "key": [1, 2, 3, 4])") + std::string(binaryExtra) + R"(},
          "columns": [{"txt": "VNUM"}]}}})";
    };
    CHECK(eterproto::Schema::Parse(schema("")).GetProto("p").binary->compress == eterproto::Compression::Lzo);
    CHECK(eterproto::Schema::Parse(schema(R"(, "compress": "snappy")")).GetProto("p").binary->compress == eterproto::Compression::Snappy);
    CHECK_FALSE(eterproto::Schema::Parse(schema("")).GetProto("p").binary->checkUnread);
    CHECK(eterproto::Schema::Parse(schema(R"(, "check_unread": true)")).GetProto("p").binary->checkUnread);
    CHECK_THROWS_WITH(eterproto::Schema::Parse(schema(R"(, "compress": "zip")")), doctest::Contains("expected \"lzo\" or \"snappy\""));
    CHECK_THROWS(eterproto::Schema::Parse(schema(R"(, "check_unread": 1)")));
}
