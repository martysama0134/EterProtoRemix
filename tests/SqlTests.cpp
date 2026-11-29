#include <doctest/doctest.h>
#include <eterproto/Schema.h>
#include <eterproto/SqlBatch.h>
#include <eterproto/SqlText.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace std::string_view_literals;

namespace {

constexpr std::string_view kSchema = R"({
  "eterproto": 1,
  "tokens": {
    "mob_rank": ["PAWN", "S_PAWN", "KNIGHT"],
    "mob_size": ["SMALL", "MEDIUM", "BIG"],
    "ai_flag": { "flags": ["AGGR", "NOMOVE"] }
  },
  "structs": {
    "Mob": { "fields": [["vnum", "u32"], ["name", "char[25]"], ["locale_name", "char[25]"], ["rank", "u8"], ["size", "u8"], ["ai_flags", "u32"], ["range", "u32"]] }
  },
  "protos": {
    "mob": {
      "binary": { "container": "MMPT", "struct": "Mob", "key": [1, 2, 3, 4] },
      "columns": [
        { "txt": "VNUM" },
        { "txt": "NAME", "kind": "text" },
        { "txt": null, "kind": "locale_name" },
        { "txt": "RANK", "kind": "enum", "tokens": "mob_rank" },
        { "txt": "SIZE", "kind": "enum", "tokens": "mob_size", "base": 1, "sql_set": true },
        { "txt": "AI_FLAG", "kind": "flags", "tokens": "ai_flag", "field": "ai_flags", "sql": "ai_flag", "sql_set": true },
        { "txt": null, "field": "range" }
      ]
    },
    "item": {
      "columns": [
        { "txt": "VNUM", "kind": "vnum_range", "field": "vnum", "range": "vnum_range", "sql_range": "vnum_range" },
        { "txt": "NAME", "kind": "text" }
      ]
    }
  }
})";

eterproto::SqlOptions Options(std::string table)
{
    eterproto::SqlOptions options;
    options.table = std::move(table);
    return options;
}

}

TEST_CASE("SELECT backticks identifiers and reads SET/ENUM by index")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& mob = schema.GetProto("mob");
    CHECK(eterproto::SelectQuery(mob, Options("mob_proto"))
        == "SELECT `vnum`, `name`, `locale_name`, `rank`, `size`+0, `ai_flag`+0, `range` FROM `mob_proto` ORDER BY `vnum`;\n");

    auto options = Options("mob_proto");
    options.setsByName = true;
    options.localeColumn = "locale_name_en";
    CHECK(eterproto::SelectQuery(mob, options)
        == "SELECT `vnum`, `name`, `locale_name_en`, `rank`, `size`, `ai_flag`, `range` FROM `mob_proto` ORDER BY `vnum`;\n");
}

TEST_CASE("The vnum range column is optional and follows the vnum")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& item = schema.GetProto("item");
    CHECK(eterproto::SelectQuery(item, Options("item_proto")) == "SELECT `vnum`, `name` FROM `item_proto` ORDER BY `vnum`;\n");

    auto options = Options("item_proto");
    options.rangeColumn = true;
    CHECK(eterproto::SelectQuery(item, options) == "SELECT `vnum`, `vnum_range`, `name` FROM `item_proto` ORDER BY `vnum`;\n");

    eterproto::Row row;
    eterproto::Context ctx;
    const std::vector<std::string_view> cells{ "100", "9", "Sword" };
    eterproto::ReadSqlRow(item, row, cells, ctx, options);
    CHECK(row[0].number == 100);
    CHECK(row[0].extra == 9);
    CHECK(row[1].text == "Sword");
}

TEST_CASE("Batch output decodes escapes and NULL")
{
    const auto batch = eterproto::SqlBatch::Parse("101\ta\\tb\tc\\\\d\r\n102\tNULL\t\\n\n");
    REQUIRE(batch.RowCount() == 2);
    CHECK(batch.Row(0)[1] == "a\tb"sv);
    CHECK(batch.Row(0)[2] == "c\\d"sv);
    CHECK(batch.Row(1)[1].empty());
    CHECK(batch.Row(1)[2] == "\n"sv);
}

TEST_CASE("SQL rows read numbers or names for SET/ENUM columns")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& mob = schema.GetProto("mob");
    eterproto::Context ctx;

    eterproto::Row byIndex;
    const std::vector<std::string_view> numeric{ "101", "Dog", "Hund", "2", "3", "3", "" };
    eterproto::ReadSqlRow(mob, byIndex, numeric, ctx, Options("mob_proto"));
    CHECK(byIndex[3].number == 2);
    CHECK(byIndex[4].number == 3);
    CHECK(byIndex[5].number == 3);
    CHECK(byIndex[2].text == "Hund");
    CHECK(byIndex[6].number == 0);

    eterproto::Row byName;
    auto options = Options("mob_proto");
    options.setsByName = true;
    const std::vector<std::string_view> named{ "101", "Dog", "Hund", "2", "BIG", "AGGR,NOMOVE", "0" };
    eterproto::ReadSqlRow(mob, byName, named, ctx, options);
    CHECK(byName[4].number == 3);
    CHECK(byName[5].number == 3);
}

TEST_CASE("A SQL vnum that does not fit a dword is an invalid vnum")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& mob = schema.GetProto("mob");
    eterproto::Context ctx(true);
    eterproto::Row row;
    const std::vector<std::string_view> cells{ "-5", "Dog", "Hund", "2", "3", "3", "" };
    eterproto::ReadSqlRow(mob, row, cells, ctx, Options("mob_proto"));
    REQUIRE(ctx.Issues().size() == 1);
    CHECK(ctx.Issues()[0].message == "invalid vnum");
    CHECK(ctx.Issues()[0].column == "vnum");
}

TEST_CASE("Upsert script batches rows, hex-encodes text, keeps unmodelled columns and strict mode")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& mob = schema.GetProto("mob");
    std::vector<eterproto::Row> rows(3, mob.MakeRow());
    for (std::size_t i = 0; i < 3; ++i)
    {
        rows[i][0].number = 100 + static_cast<std::int64_t>(i);
        rows[i][1].text = "\xB0\xA1";
        rows[i][4].number = 1;
    }
    rows[2][3].number = -1;
    auto options = Options("mob_proto");
    options.batchRows = 2;
    const auto script = eterproto::UpsertScript(mob, rows, options);

    constexpr std::string_view update = "ON DUPLICATE KEY UPDATE `name`=VALUES(`name`), `locale_name`=VALUES(`locale_name`), `rank`=VALUES(`rank`), "
                                        "`size`=VALUES(`size`), `ai_flag`=VALUES(`ai_flag`), `range`=VALUES(`range`);\n";
    CHECK(script.starts_with("START TRANSACTION;\n"));
    CHECK(script.ends_with("COMMIT;\n"));
    CHECK(script.find("sql_mode") == std::string::npos);
    CHECK(script.find("REPLACE") == std::string::npos);
    CHECK(script.find("INSERT INTO `mob_proto` (`vnum`, `name`, `locale_name`, `rank`, `size`, `ai_flag`, `range`) VALUES\n(100, X'B0A1', X'', 0, 1, 0, 0),\n(101, X'B0A1', X'', 0, 1, 0, 0)\n"
                       + std::string(update)) != std::string::npos);
    CHECK(script.find("VALUES\n(102, X'B0A1', X'', 255, 1, 0, 0)\n" + std::string(update)) != std::string::npos);
}

TEST_CASE("Upsert script lists rows in ascending vnum order, equal vnums in their order")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& mob = schema.GetProto("mob");
    std::vector<eterproto::Row> rows(4, mob.MakeRow());
    const std::int64_t vnums[] = { 30000, 101, 2000, 101 };
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        rows[i][0].number = vnums[i];
        rows[i][4].number = static_cast<std::int64_t>(i + 1);   // size tells the two 101 apart
    }
    const auto script = eterproto::UpsertScript(mob, rows, Options("mob_proto"));
    const auto at = [&](std::string_view row) { return script.find(row); };
    REQUIRE(at("(101, X'', X'', 0, 2, 0, 0)") != std::string::npos);
    CHECK(at("(101, X'', X'', 0, 2, 0, 0)") < at("(101, X'', X'', 0, 4, 0, 0)"));
    CHECK(at("(101, X'', X'', 0, 4, 0, 0)") < at("(2000, X'', X'', 0, 3, 0, 0)"));
    CHECK(at("(2000, X'', X'', 0, 3, 0, 0)") < at("(30000, X'', X'', 0, 1, 0, 0)"));
}

TEST_CASE("CREATE and ALTER come from the tokens and the layout")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    const auto& mob = schema.GetProto("mob");
    const auto* layout = mob.binary->layout;
    const auto create = eterproto::CreateTableScript(mob, layout, Options("mob_proto"));
    CHECK(create.starts_with("CREATE TABLE IF NOT EXISTS `mob_proto` (\n"));
    CHECK(create.find("`size` enum('SMALL','MEDIUM','BIG') NOT NULL DEFAULT 'SMALL'") != std::string::npos);
    CHECK(create.find("`ai_flag` set('AGGR','NOMOVE') NOT NULL DEFAULT ''") != std::string::npos);
    CHECK(create.find("`rank` tinyint unsigned NOT NULL DEFAULT 0") != std::string::npos);
    CHECK(create.find("`name` varbinary(24) NOT NULL DEFAULT ''") != std::string::npos);
    CHECK(create.find("`range` int unsigned NOT NULL DEFAULT 0") != std::string::npos);
    CHECK(create.find("PRIMARY KEY (`vnum`)") != std::string::npos);

    CHECK(eterproto::AlterSetsScript(mob, layout, Options("mob_proto"))
        == "ALTER TABLE `mob_proto`\n  MODIFY COLUMN `size` enum('SMALL','MEDIUM','BIG') NOT NULL DEFAULT 'SMALL',\n  MODIFY COLUMN `ai_flag` set('AGGR','NOMOVE') NOT NULL DEFAULT '';\n");
    CHECK(eterproto::AlterSetsScript(schema.GetProto("item"), nullptr, Options("item_proto")).empty());
}

TEST_CASE("Identifiers double embedded backticks")
{
    std::string sql;
    eterproto::AppendIdentifier(sql, "odd`name");
    CHECK(sql == "`odd``name`");
}

namespace {

// What `mariadb --batch` prints for one VALUES tuple of the upsert script: tab-separated, backslash-escaped, hex decoded.
std::string BatchLine(std::string_view tuple)
{
    std::string line;
    std::size_t start = 0;
    while (start <= tuple.size())
    {
        const auto end = std::min(tuple.find(", ", start), tuple.size());
        const auto value = tuple.substr(start, end - start);
        if (!line.empty() || start > 0)
            line += '\t';
        if (value.starts_with("X'"))
        {
            for (std::size_t i = 2; i + 1 < value.size() - 1; i += 2)
            {
                const auto c = static_cast<char>(std::stoi(std::string(value.substr(i, 2)), nullptr, 16));
                if (c == '\t')
                    line += "\\t";
                else if (c == '\n')
                    line += "\\n";
                else if (c == '\\')
                    line += "\\\\";
                else
                    line += c;
            }
        }
        else
            line += value;
        start = end + 2;
    }
    return line;
}

std::string BatchOutput(const std::string& script)
{
    std::string output;
    std::size_t at = 0;
    while ((at = script.find("\n(", at)) != std::string::npos)
    {
        const auto close = script.find(")\n", at);
        const auto comma = script.find("),\n", at);
        const auto end = std::min(close, comma);
        output += BatchLine(std::string_view(script).substr(at + 2, end - at - 2)) + "\n";
        at = end;
    }
    return output;
}

}

TEST_CASE("Rows survive upsert script -> batch output -> ReadSqlRow")
{
    const auto schema = eterproto::Schema::Parse(kSchema);
    for (const auto* name : { "mob", "item" })
    {
        const auto& proto = schema.GetProto(name);
        auto options = Options(proto.sqlTable);
        options.rangeColumn = true;
        std::vector<eterproto::Row> rows(2, proto.MakeRow());
        rows[0][0].number = 101;
        rows[0][1].text = "\xB0\xA1\tTab\\Back\nLine";
        rows[1][0].number = 102;
        rows[1][1].text = "Wolf";
        if (std::string_view(name) == "mob")
        {
            rows[0][2].text = "Hund";
            rows[0][3].number = -1;
            rows[0][4].number = 3;
            rows[0][5].number = 5;
            rows[1][6].number = 7;
        }
        else
            rows[0][0].extra = 9;

        const auto batch = eterproto::SqlBatch::Parse(BatchOutput(eterproto::UpsertScript(proto, rows, options)));
        REQUIRE(batch.RowCount() == rows.size());
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            eterproto::Row back;
            eterproto::Context ctx;
            eterproto::ReadSqlRow(proto, back, batch.Row(i), ctx, options);
            CHECK(ctx.Issues().empty());
            std::string expected;
            std::string actual;
            eterproto::WriteTextRow(proto, rows[i], expected);
            eterproto::WriteTextRow(proto, back, actual);
            CHECK(actual == expected);
            CHECK(back[0].extra == rows[i][0].extra);
        }
    }
}
