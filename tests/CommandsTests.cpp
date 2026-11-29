#include <doctest/doctest.h>

#include "Commands.h"
#include "Profiles.h"
#include "Subprocess.h"

#include "FixtureServer.h"
#include "FixtureItem.gen.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>
#include <eterproto/ProtoFile.h>
#include <eterproto/TextRow.h>

#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <random>

using eterproto::app::Paths;
using eterproto::app::Report;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

const eterproto::Schema& Fixture()
{
    static const auto schema = eterproto::Schema::LoadFile(ETERPROTO_FIXTURE);
    return schema;
}

constexpr std::string_view kItemHeader =
    "ITEM_VNUM~RANGE\tITEM_NAME(K)\tITEM_TYPE\tSUB_TYPE\tSIZE\tANTI_FLAG\tGOLD\tLIMIT_TYPE0\tLIMIT_VALUE0\tVALUE0\tVALUE1\tATTU_ADDON\r\n";
constexpr std::string_view kItem300 = "300\t\xB0\xA1\xB3\xAA\tITEM_WEAPON\tWEAPON_DAGGER\t2\tANTI_FEMALE | ANTI_MUSA\t500\tLEVEL\t30\t1\t2\t-1\r\n";
constexpr std::string_view kItem100 = "100~109\tSword\tITEM_WEAPON\tWEAPON_SWORD\t1\tNONE\t10\tLIMIT_NONE\t0\t0\t0\t0\r\n";
constexpr std::string_view kItemNames = "VNUM\tLOCALE_NAME\r\n100\tSchwert\r\n";
constexpr std::string_view kMobText =
    "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n"
    "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\r\n"
    "101\tDog\tPAWN\t\t\t1.0\r\n";

void Seed(const std::filesystem::path& dir)
{
    eterproto::WriteFile(dir / "item_proto.txt", std::string(kItemHeader) + std::string(kItem300) + std::string(kItem100));
    eterproto::WriteFile(dir / "item_names.txt", kItemNames);
    eterproto::WriteFile(dir / "mob_proto.txt", kMobText);
}

}

TEST_CASE("Explicit empty name beats the Korean fallback")
{
    const TempDir dir;
    Seed(dir.Path());
    eterproto::WriteFile(dir.Path() / "item_names.txt", "VNUM\tLOCALE_NAME\r\n100\t\r\n");
    const auto& item = Fixture().GetProto("item");
    Report report;
    eterproto::Context ctx;
    const auto rows = eterproto::app::LoadText(item, Paths{ dir.Path(), &item }, ctx, report);
    REQUIRE(rows.size() == 2);
    CHECK(rows[1][2].text.empty());               // 100: explicit empty
    CHECK(rows[0][2].text == "\xB0\xA1\xB3\xAA"); // 300: no line, Korean fallback
}

TEST_CASE("txt -> bin -> txt round trips byte for byte, sorted by vnum")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto& item = Fixture().GetProto("item");
    const Paths paths{ dir.Path(), &item };
    Report report;
    eterproto::Context ctx;

    auto rows = eterproto::app::LoadText(item, paths, ctx, report);
    REQUIRE(rows.size() == 2);
    CHECK(rows[1][2].text == "Schwert");
    CHECK(rows[0][2].text == "\xB0\xA1\xB3\xAA");
    eterproto::app::SaveBin(item, rows, paths, ctx, report);

    const auto loaded = eterproto::app::LoadBin(item, paths, ctx);
    REQUIRE(loaded.size() == 2);
    CHECK(loaded[0][0].number == 100);
    CHECK(loaded[0][0].extra == 9);
    CHECK(loaded[1][12].number == -1);

    const TempDir out;
    const Paths outPaths{ out.Path(), &item };
    eterproto::app::SaveText(item, loaded, outPaths, report);
    CHECK(*eterproto::ReadFile(outPaths.Text()) == std::string(kItemHeader) + std::string(kItem100) + std::string(kItem300));
    CHECK(*eterproto::ReadFile(outPaths.Names()) == "VNUM\tLOCALE_NAME\r\n100\tSchwert\r\n300\t\xB0\xA1\xB3\xAA\r\n");
}

TEST_CASE("Mob rows keep txt order and the mob text conventions")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto& mob = Fixture().GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    Report report;
    eterproto::Context ctx;

    auto rows = eterproto::app::LoadText(mob, paths, ctx, report);
    eterproto::app::SaveBin(mob, rows, paths, ctx, report);
    const auto loaded = eterproto::app::LoadBin(mob, paths, ctx);
    REQUIRE(loaded.size() == 2);
    CHECK(loaded[0][0].number == 102);
    CHECK(loaded[1][4].number == 0);

    // The txt is written in vnum order.
    eterproto::app::SaveText(mob, loaded, paths, report);
    CHECK(*eterproto::ReadFile(paths.Text()) ==
          "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n"
          "101\tDog\tPAWN\t\t\t1.0\r\n"
          "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t1.4\r\n");
}

TEST_CASE("Strict load names the file row and token")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n101\tDog\tPAWN\tSMALL\tAGRESSIVE\t1.0\r\n");
    const auto& mob = Fixture().GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    Report report;
    eterproto::Context ctx;
    try
    {
        eterproto::app::LoadText(mob, paths, ctx, report);
        FAIL("expected ParseError");
    }
    catch (const eterproto::ParseError& error)
    {
        CHECK(eterproto::Describe(error.Detail(), "mob_proto.txt") == "mob_proto.txt:2 AI_FLAG: unknown flag \"AGRESSIVE\"");
    }
}

TEST_CASE("Binary layouts: read_also by record size, unknown sizes listed")
{
    const TempDir dir;
    const auto& item = Fixture().GetProto("item");
    const Paths paths{ dir.Path(), &item };
    eterproto::Context ctx;

    eterproto::ProtoPayload old{ 1, 78, std::vector<std::byte>(78) };
    const std::uint32_t vnum = 555;
    std::memcpy(old.data.data(), &vnum, 4);
    std::memcpy(old.data.data() + 4, "Old", 3);
    eterproto::WriteBytes(paths.Bin(), eterproto::WriteItemProto(old, item.binary->key));
    const auto rows = eterproto::app::LoadBin(item, paths, ctx);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0][0].number == 555);
    CHECK(rows[0][0].extra == 0);
    CHECK(rows[0][1].text == "Old");

    eterproto::ProtoPayload unknown{ 2, 10, std::vector<std::byte>(20) };
    eterproto::WriteBytes(paths.Bin(), eterproto::WriteItemProto(unknown, item.binary->key));
    CHECK_THROWS_WITH(eterproto::app::LoadBin(item, paths, ctx), doctest::Contains("unknown struct size 10 (known: 82, 78)"));
}

TEST_CASE("SQL script and table definition come from the same columns")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto& mob = Fixture().GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    Report report;
    eterproto::Context ctx;
    const auto rows = eterproto::app::LoadText(mob, paths, ctx, report);

    eterproto::app::SqlConfig config;
    config.tablePostfix = "_en";
    eterproto::app::SaveSql(mob, rows, config, paths, nullptr, report);
    const auto script = eterproto::ReadFile(dir.Path() / "mob_proto.sql");
    REQUIRE(script);
    CHECK(script->find("INSERT INTO `mob_proto_en` (`vnum`, `name`, `locale_name`, `rank`, `size`, `ai_flag`, `dam_multiply`)") != std::string::npos);
    CHECK(script->find("(102, X'576F6C66', X'576F6C66', 1, 2, 5, 1.4)") != std::string::npos);
    CHECK(eterproto::app::SqlScript(mob, config, false).find("CREATE TABLE IF NOT EXISTS `mob_proto_en`") != std::string::npos);
}

TEST_CASE("Diff reports changed columns by key")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto& mob = Fixture().GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    Report report;
    eterproto::Context ctx;
    const auto left = eterproto::app::LoadText(mob, paths, ctx, report);
    auto right = left;
    right[0][6].real = 2.0f;

    Report diff;
    CHECK(eterproto::app::Diff(mob, left, right, diff) == 1);
    REQUIRE(diff.lines.size() == 1);
    CHECK(diff.lines[0] == "vnum 102 DAM_MULTIPLY: 1.4 -> 2.0");
}

TEST_CASE("The generated header fills the real server struct")
{
    const auto& proto = eterproto_gen::item::GetProto();
    FixtureServerItem item{};
    eterproto::Context ctx(true);
    const std::vector<std::string_view> cells{ "300", "Blade", "ITEM_WEAPON", "WEAPON_DAGGER", "9", "ANTI_MALE", "7", "LEVEL", "30", "1", "2", "-1" };
    const auto lookup = [](std::uint32_t) -> std::optional<std::string_view> { return std::nullopt; };
    REQUIRE(eterproto::ReadServerRow(proto, cells, lookup, item, ctx, &eterproto_gen::item::Store) == eterproto::ServerRead::Stored);
    CHECK(item.dwVnum == 300);
    CHECK(item.dwVnumRange == 0);
    CHECK(std::string_view(item.szName) == "Blade");
    CHECK(std::string_view(item.szLocaleName) == "Blade");
    CHECK(item.bType == 1);
    CHECK(item.bSubType == 1);
    CHECK(item.bSize == 3);
    CHECK(item.dwAntiFlags == 2);
    CHECK(item.dwGold == 7);
    CHECK(item.aLimits[0].bType == 1);
    CHECK(item.aLimits[0].lValue == 30);
    CHECK(item.alValues[0] == 1);
    CHECK(item.alValues[1] == 2);
    CHECK(item.sAddonType == -1);
    CHECK(item.cLimitIndex == 0);
    CHECK(ctx.Issues().empty());
}

TEST_CASE("The tool runs end to end and reports usage errors")
{
    const TempDir dir;
    Seed(dir.Path());
    const std::string exe = ETERPROTO_EXE;
    const std::string schema = ETERPROTO_FIXTURE;
    const auto ok = eterproto::app::RunProcess({ exe, "pack", "all", "--schema", schema, "--in", dir.Path().string(), "--out", dir.Path().string() }, {});
    CHECK(ok.exitCode == 0);
    CHECK(std::filesystem::exists(dir.Path() / "item_proto"));
    CHECK(std::filesystem::exists(dir.Path() / "mob_proto"));

    const auto bad = eterproto::app::RunProcess({ exe, "pack", "weapon", "--schema", schema }, {});
    CHECK(bad.exitCode == 1);
    CHECK(bad.err.find("unknown proto \"weapon\"") != std::string::npos);

    const auto lint = eterproto::app::RunProcess({ exe, "lint", "--schema", schema }, {});
    CHECK(lint.exitCode == 0);
    CHECK(lint.out.find("item: 14 columns") != std::string::npos);

    const auto noSchema = eterproto::app::RunProcess({ exe, "pack", "all", "--config", (dir.Path() / "missing.json").string() }, {});
    CHECK(noSchema.exitCode == 1);

    CHECK(std::filesystem::path(exe).filename() == "eterproto-cli.exe");
    const auto version = eterproto::app::RunProcess({ exe, "--version" }, {});
    CHECK(version.exitCode == 0);
    CHECK(version.out == std::string("eterproto-cli ") + ETERPROTO_VERSION + "\r\nby " + ETERPROTO_AUTHOR + " - " + ETERPROTO_URL + "\r\n");
    const auto json = eterproto::app::RunProcess({ exe, "version", "--json" }, {});
    CHECK(json.out.find(std::string("\"author\": \"") + ETERPROTO_AUTHOR + "\"") != std::string::npos);
}

TEST_CASE("A missing --out folder is created")
{
    const TempDir dir;
    Seed(dir.Path());
    const std::string exe = ETERPROTO_EXE;
    const std::string schema = ETERPROTO_FIXTURE;
    const auto run = [&](std::vector<std::string> args) {
        args.insert(args.begin(), exe);
        return eterproto::app::RunProcess(args, {}).exitCode;
    };
    const auto in = dir.Path().string();
    REQUIRE(run({ "pack", "all", "--schema", schema, "--in", in, "--out", in }) == 0);

    const auto txt = dir.Path() / "new" / "txt";
    CHECK(run({ "unpack", "all", "--schema", schema, "--in", in, "--out", txt.string() }) == 0);
    CHECK(std::filesystem::exists(txt / "item_proto.txt"));
    CHECK(std::filesystem::exists(txt / "mob_proto.txt"));

    const auto bin = dir.Path() / "new" / "bin";
    CHECK(run({ "pack", "mob", "--schema", schema, "--in", in, "--out", bin.string() }) == 0);
    CHECK(std::filesystem::exists(bin / "mob_proto"));

    const auto sql = dir.Path() / "new" / "sql";
    CHECK(run({ "convert", "mob", "--from", "txt", "--to", "sql", "--schema", schema, "--in", in, "--out", sql.string() }) == 0);
    CHECK(std::filesystem::exists(sql / "mob_proto.sql"));

    const auto header = dir.Path() / "new" / "gen" / "Item.gen.h";
    CHECK(run({ "gen", "item", "--schema", schema, "--struct", "ItemServer", "--bind", "TItemTable", "--out", header.string() }) == 0);
    CHECK(std::filesystem::exists(header));
}

TEST_CASE("Help and a bare run point AI agents at the skill file next to the exe")
{
    auto guide = std::filesystem::path(ETERPROTO_EXE).parent_path() / "eterproto.skill.md";
    guide.make_preferred();
    REQUIRE(std::filesystem::exists(guide));
    const auto line = "AI agents: read " + eterproto::PathToUtf8(guide);
    for (const auto& args : { std::vector<std::string>{ ETERPROTO_EXE }, std::vector<std::string>{ ETERPROTO_EXE, "--help" } })
    {
        const auto help = eterproto::app::RunProcess(args, {});
        CHECK(help.exitCode == 0);
        CHECK(help.out.find(line) != std::string::npos);
        CHECK(help.out.find("install-skill") != std::string::npos);
    }
}

TEST_CASE("Reports name output folders outside the ANSI code page in UTF-8")
{
    const TempDir base;
    const auto dir = base.Path() / eterproto::app::PathFromUtf8("\xC5\x9E\xC3\xBCkr\xC3\xBC");
    std::filesystem::create_directories(dir);
    Seed(base.Path());
    const auto& mob = Fixture().GetProto("mob");
    Report report;
    eterproto::Context ctx;
    const auto rows = eterproto::app::LoadText(mob, Paths{ base.Path(), &mob }, ctx, report);
    eterproto::app::SaveText(mob, rows, Paths{ dir, &mob }, report);
    REQUIRE_FALSE(report.lines.empty());
    CHECK(report.lines.back().find("\xC5\x9E\xC3\xBCkr\xC3\xBC") != std::string::npos);
}

TEST_CASE("Exit codes: usage and config problems are 1, data errors outrank diff differences, IO is 3")
{
    const TempDir dir;
    Seed(dir.Path());
    const std::string exe = ETERPROTO_EXE;
    const std::string schema = ETERPROTO_FIXTURE;
    const auto run = [&](std::vector<std::string> args) {
        args.insert(args.begin(), exe);
        return eterproto::app::RunProcess(args, {}).exitCode;
    };
    const auto file = [&](const char* name) { return (dir.Path() / name).string(); };

    CHECK(run({ "gen", "weapon", "--schema", schema, "--struct", "ItemServer", "--bind", "T", "--out", file("x.h") }) == 1);
    CHECK(run({ "lint", "--schema", file("missing.json") }) == 3);

    eterproto::WriteFile(dir.Path() / "bad.json", R"({ "sql": { "via": "ftp", "database": "d" } })");
    CHECK(run({ "lint", "--schema", schema, "--config", file("bad.json") }) == 1);

    eterproto::WriteFile(dir.Path() / "empty.json", "{}");
    REQUIRE(run({ "pack", "all", "--schema", schema, "--in", dir.Path().string(), "--out", dir.Path().string() }) == 0);
    CHECK(run({ "unpack", "item", "--to", "sql", "--apply", "--schema", schema, "--config", file("empty.json"), "--in", dir.Path().string(), "--out", dir.Path().string() }) == 1);

    const TempDir other;
    Seed(other.Path());
    eterproto::WriteFile(other.Path() / "item_proto.txt", std::string(kItemHeader) + std::string(kItem100));
    eterproto::WriteFile(other.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n101\tDog\tPAWN\tSMALL\tAGRESSIVE\t1.0\r\n");
    CHECK(run({ "diff", "all", dir.Path().string(), other.Path().string(), "--as", "txt", "--schema", schema }) == 2);
}

TEST_CASE("A strict run that stops still prints the warnings that came before the error")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "mob_proto.txt",
        "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n"
        "101\tAVeryLongMobNameThatIsCutHere\tPAWN\tSMALL\t\t1.0\r\n"
        "102\tWolf\t300\tSMALL\t\t1.0\r\n");
    const auto result = eterproto::app::RunProcess({ ETERPROTO_EXE, "pack", "mob", "--schema", ETERPROTO_FIXTURE, "--in", dir.Path().string(), "--out", dir.Path().string() }, {});
    CHECK(result.exitCode == 2);
    CHECK(result.out.find("warning: mob_proto:1 NAME: text cut to 24 bytes") != std::string::npos);
    CHECK(result.out.find("error: mob_proto:2 RANK: value does not fit the 8-bit field \"300\"") != std::string::npos);
}

TEST_CASE("Lenient loads skip rows whose vnum cannot be read, like the server does")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "item_proto.txt", std::string(kItemHeader) + "109~100\tBad\tITEM_WEAPON\tWEAPON_SWORD\t1\tNONE\t10\tLIMIT_NONE\t0\t0\t0\t0\r\n" + std::string(kItem100));
    const auto& item = Fixture().GetProto("item");
    Report report;
    eterproto::Context ctx(true);
    const auto rows = eterproto::app::LoadText(item, Paths{ dir.Path(), &item }, ctx, report);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0][0].number == 100);
    REQUIRE_FALSE(ctx.Issues().empty());
    CHECK(ctx.Issues().back().message == "row skipped: invalid vnum");
}

TEST_CASE("CheckRows reports binary or SQL values that no token names")
{
    const auto& item = Fixture().GetProto("item");
    auto row = item.MakeRow();
    row[0].number = 300;
    row[3].number = 1;
    row[4].number = 1;
    eterproto::Context clean;
    eterproto::app::CheckRows(item, { row }, clean);
    CHECK(clean.Issues().empty());

    row[3].number = 255;
    row[4].number = 255;
    eterproto::app::CheckRows(item, { row }, clean);
    CHECK(clean.Issues().empty());

    // A number without a token is legal (txt accepts numbers), so check warns instead of failing.
    row[3].number = 200;
    eterproto::Context strict;
    eterproto::app::CheckRows(item, { row }, strict);
    CHECK_FALSE(strict.Stopped());
    REQUIRE(strict.Issues().size() == 1);
    CHECK(strict.Issues()[0].warning);
    CHECK(strict.Issues()[0].column == "ITEM_TYPE");
    CHECK(strict.Issues()[0].message == "no token for value");
    CHECK(strict.Issues()[0].token == "200");

    row[3].number = 1;
    row[4].number = 7;
    row[6].number = 1 << 5;
    eterproto::Context lenient(true);
    eterproto::app::CheckRows(item, { row }, lenient);
    REQUIRE(lenient.Issues().size() == 2);
    CHECK(lenient.Issues()[0].column == "SUB_TYPE");
    CHECK(lenient.Issues()[1].column == "ANTI_FLAG");
    CHECK(lenient.Issues()[1].message == "no token for flag bits");
    CHECK(lenient.Issues()[0].row == 1);
}

TEST_CASE("Diff reports duplicate keys instead of silently keeping the last row")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto& mob = Fixture().GetProto("mob");
    Report report;
    eterproto::Context ctx;
    const auto left = eterproto::app::LoadText(mob, Paths{ dir.Path(), &mob }, ctx, report);
    auto right = left;
    right.push_back(right[0]);
    Report diff;
    CHECK(eterproto::app::Diff(mob, left, right, diff) == 1);
    REQUIRE(diff.lines.size() == 1);
    CHECK(diff.lines[0] == "vnum 102 appears 2 times in B");
}

namespace {

eterproto::app::ProcessResult RunUpdate(const std::filesystem::path& dir, std::vector<std::string> extra)
{
    std::vector<std::string> args = { ETERPROTO_EXE, "update" };
    args.insert(args.end(), extra.begin(), extra.end());
    args.insert(args.end(), { "--schema", ETERPROTO_FIXTURE, "--in", eterproto::PathToUtf8(dir) });
    return eterproto::app::RunProcess(args, {});
}

std::size_t Backups(const std::filesystem::path& dir)
{
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir))
        count += eterproto::PathToUtf8(entry.path().filename()).starts_with("mob_proto.txt.bak-") ? 1 : 0;
    return count;
}

}

TEST_CASE("update changes the txt and keeps a backup")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto result = RunUpdate(dir.Path(), { "UPDATE mob SET DAM_MULTIPLY = DAM_MULTIPLY * 2 WHERE VNUM = 102" });
    CHECK(result.exitCode == 0);
    CHECK(result.out.find("mob: 1 rows match, 1 cells change, 0 clamped") != std::string::npos);
    CHECK(result.out.find("  VNUM 102  DAM_MULTIPLY 1.4 -> 2.8") != std::string::npos);
    CHECK(result.out.find("saved mob_proto.txt (backup mob_proto.txt.bak-") != std::string::npos);
    // Saved in vnum order.
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") ==
          "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n"
          "101\tDog\tPAWN\t\t\t1.0\r\n"
          "102\tWolf\tS_PAWN\tMEDIUM\tAGGR,COWARD\t2.8\r\n");
    CHECK(Backups(dir.Path()) == 1);

    const auto noBackup = RunUpdate(dir.Path(), { "UPDATE mob SET DAM_MULTIPLY = 3 WHERE VNUM = 101", "--no-backup" });
    CHECK(noBackup.exitCode == 0);
    CHECK(Backups(dir.Path()) == 1);
}

TEST_CASE("update dry run writes nothing")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto result = RunUpdate(dir.Path(), { "UPDATE mob SET DAM_MULTIPLY = 9", "--dry-run" });
    CHECK(result.exitCode == 0);
    CHECK(result.out.find("mob: 2 rows match, 2 cells change") != std::string::npos);
    CHECK(result.out.find("dry run: nothing written") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == std::string(kMobText));
    CHECK(Backups(dir.Path()) == 0);
}

TEST_CASE("update statement error exits 2 with a caret")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto result = RunUpdate(dir.Path(), { "UPDATE mob SET EXPP = 1" });
    CHECK(result.exitCode == 2);
    CHECK(result.err.find("error: UPDATE mob SET EXPP = 1\r\n                      ^ unknown column \"EXPP\"") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == std::string(kMobText));
}

TEST_CASE("update refuses data errors unless lenient")
{
    const TempDir dir;
    Seed(dir.Path());
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n101\tDog\tPAWN\t\tHOVER\t1.0\r\n");
    const auto strict = RunUpdate(dir.Path(), { "UPDATE mob SET DAM_MULTIPLY = 2" });
    CHECK(strict.exitCode == 2);
    CHECK(strict.out.find("unknown flag \"HOVER\"") != std::string::npos);
    const auto lenient = RunUpdate(dir.Path(), { "UPDATE mob SET DAM_MULTIPLY = 2", "--lenient" });
    CHECK(lenient.exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n101\tDog\tPAWN\t\tHOVER\t2.0\r\n");
}

TEST_CASE("Non-ASCII --in paths work")
{
    const TempDir root;
    const auto dir = root.Path() / std::filesystem::path(L"\uD504\uB85C\uD1A0");
    std::filesystem::create_directories(dir);
    Seed(dir);
    const auto result = RunUpdate(dir, { "UPDATE mob SET DAM_MULTIPLY = 5 WHERE VNUM = 101" });
    CHECK(result.exitCode == 0);
    CHECK(eterproto::ReadFile(dir / "mob_proto.txt")->find("101\tDog\tPAWN\t\t\t5.0\r\n") != std::string::npos);
}

namespace {

eterproto::app::ProcessResult RunJson(std::vector<std::string> args)
{
    args.insert(args.begin(), ETERPROTO_EXE);
    args.insert(args.end(), { "--schema", ETERPROTO_FIXTURE, "--json" });
    return eterproto::app::RunProcess(args, {});
}

eterproto::Json ParseOut(const eterproto::app::ProcessResult& result)
{
    INFO(result.out);
    CHECK(result.err.empty());
    return eterproto::Json::Parse(result.out);
}

const eterproto::Json& Field(const eterproto::Json& json, std::string_view key)
{
    const auto* const value = json.Find(key);
    INFO(key);
    REQUIRE(value);
    return *value;
}

}

TEST_CASE("--json: pack lists each proto with its rows and written files")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto folder = eterproto::PathToUtf8(dir.Path());
    const auto result = RunJson({ "pack", "all", "--in", folder, "--out", folder });
    CHECK(result.exitCode == 0);
    const auto json = ParseOut(result);
    CHECK(Field(json, "command").String() == "pack");
    CHECK(Field(json, "exit").Integer() == 0);
    const auto& protos = Field(json, "protos").Items();
    REQUIRE(protos.size() == 2);
    CHECK(Field(protos[0], "proto").String() == "item");
    CHECK(Field(protos[0], "exit").Integer() == 0);
    CHECK(Field(protos[0], "rows").Integer() == 2);
    CHECK(Field(protos[0], "issues").Items().empty());
    const auto& written = Field(protos[0], "written").Items();
    REQUIRE(written.size() == 1);
    CHECK(Field(written[0], "file").String() == eterproto::PathToUtf8(dir.Path() / "item_proto"));
    CHECK(Field(written[0], "rows").Integer() == 2);
    CHECK_FALSE(Field(protos[0], "messages").Items().empty());
    CHECK(Field(protos[1], "proto").String() == "mob");
}

TEST_CASE("--json: check lists issues with their row, column and token")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "mob_proto.txt",
        "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n"
        "101\tDog\tPAWN\t\t\t1.0\r\n"
        "102\tWolf\tS_FOO\tMEDIUM\t\t1.4\r\n");
    const auto result = RunJson({ "check", "mob", "--in", eterproto::PathToUtf8(dir.Path()) });
    CHECK(result.exitCode == 2);
    const auto json = ParseOut(result);
    CHECK(Field(json, "exit").Integer() == 2);
    const auto& proto = Field(json, "protos").Items().at(0);
    CHECK(Field(proto, "exit").Integer() == 2);
    const auto& issues = Field(proto, "issues").Items();
    REQUIRE(issues.size() == 1);
    CHECK(Field(issues[0], "severity").String() == "error");
    CHECK(Field(issues[0], "row").Integer() == 3); // the txt line, header included
    CHECK(Field(issues[0], "column").String() == "RANK");
    CHECK(Field(issues[0], "token").String() == "S_FOO");
    CHECK(Field(issues[0], "message").String() == "unknown token");
    CHECK_FALSE(Field(issues[0], "file").String().empty());
}

TEST_CASE("--json: diff lists every difference")
{
    const TempDir a;
    const TempDir b;
    Seed(a.Path());
    Seed(b.Path());
    eterproto::WriteFile(b.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n102\tWolf\tS_PAWN\tSMALL\tAGGR,COWARD\t1.4\r\n");
    const auto result = RunJson({ "diff", "mob", eterproto::PathToUtf8(a.Path()), eterproto::PathToUtf8(b.Path()), "--as", "txt" });
    CHECK(result.exitCode == 4);
    const auto json = ParseOut(result);
    const auto& differences = Field(Field(json, "protos").Items().at(0), "differences").Items();
    REQUIRE(differences.size() == 2);
    CHECK(Field(differences[0], "key").Integer() == 101);
    CHECK(Field(differences[0], "kind").String() == "only_in_a");
    CHECK(Field(differences[1], "key").Integer() == 102);
    CHECK(Field(differences[1], "kind").String() == "changed");
    CHECK(Field(differences[1], "column").String() == "SIZE");
    CHECK(Field(differences[1], "a").String() == "MEDIUM");
    CHECK(Field(differences[1], "b").String() == "SMALL");
}

TEST_CASE("--json: update lists every change, and statement errors keep their position")
{
    const TempDir dir;
    Seed(dir.Path());
    const auto folder = eterproto::PathToUtf8(dir.Path());
    const auto result = RunJson({ "update", "UPDATE mob SET DAM_MULTIPLY = DAM_MULTIPLY * 2", "--dry-run", "--in", folder });
    CHECK(result.exitCode == 0);
    const auto json = ParseOut(result);
    CHECK(Field(json, "command").String() == "update");
    CHECK(Field(json, "proto").String() == "mob");
    CHECK(Field(json, "dry_run").Bool());
    CHECK(Field(json, "rows_matched").Integer() == 2);
    CHECK(Field(json, "clamped").Integer() == 0);
    const auto& changes = Field(json, "changes").Items();
    REQUIRE(changes.size() == 2);
    CHECK(Field(changes[0], "key").Integer() == 102);
    CHECK(Field(changes[0], "column").String() == "DAM_MULTIPLY");
    CHECK(Field(changes[0], "before").String() == "1.4");
    CHECK(Field(changes[0], "after").String() == "2.8");
    CHECK_FALSE(Field(changes[0], "clamped").Bool());
    CHECK(Field(json, "saved").Items().empty());
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == std::string(kMobText));

    const auto bad = RunJson({ "update", "UPDATE mob SET EXPP = 1", "--in", folder });
    CHECK(bad.exitCode == 2);
    const auto error = Field(ParseOut(bad), "error");
    CHECK(Field(error, "message").String().starts_with("unknown column \"EXPP\""));
    CHECK(Field(error, "position").Integer() == 16);
}

TEST_CASE("--json: usage errors, lint and version are JSON too")
{
    const auto unknown = RunJson({ "pack", "weapon" });
    CHECK(unknown.exitCode == 1);
    const auto unknownJson = ParseOut(unknown);
    CHECK(Field(unknownJson, "exit").Integer() == 1);
    CHECK(Field(Field(unknownJson, "error"), "message").String().starts_with("unknown proto \"weapon\""));

    const auto parse = eterproto::app::RunProcess({ ETERPROTO_EXE, "pack", "--json" }, {});
    CHECK(parse.exitCode == 1);
    CHECK(Field(Field(ParseOut(parse), "error"), "message").String() == "missing target: a proto name or all");

    const auto lint = RunJson({ "lint" });
    CHECK(lint.exitCode == 0);
    const auto lintJson = ParseOut(lint);
    const auto& item = Field(lintJson, "protos").Items().at(0);
    CHECK(Field(item, "proto").String() == "item");
    CHECK(Field(item, "columns").Integer() == 14);

    const auto version = eterproto::app::RunProcess({ ETERPROTO_EXE, "--version", "--json" }, {});
    CHECK(Field(ParseOut(version), "version").String() == ETERPROTO_VERSION);
}

TEST_CASE("update names an unknown proto as a statement error")
{
    const TempDir dir;
    Seed(dir.Path());
    for (const auto* statement : { "UPDATE all SET EXP = 1", "UPDATE foo SET EXP = 1" })
    {
        CAPTURE(statement);
        const auto result = RunUpdate(dir.Path(), { statement, "--dry-run" });
        CHECK(result.exitCode == 2);
        CHECK(result.err.find("^ unknown proto") != std::string::npos);
        CHECK(result.err.find("all)") == std::string::npos);
    }
}

namespace {

constexpr std::string_view kWriteSchema = R"({
  "eterproto": 1,
  "structs": {
    "MobBig": { "fields": [["vnum", "u32"], ["name", "char[25]"], ["resist_fire", "i8"], ["resist_claw", "i8"], ["unk", "u32"]] },
    "MobSmall": { "fields": [["vnum", "u32"], ["name", "char[25]"], ["resist_fire", "i8"]] },
    "Other": { "fields": [["vnum", "u32"]] }
  },
  "protos": { "mob": {
    "binary": { "container": "MMPT", "struct": "MobBig", "read_also": ["MobSmall"], "key": [1, 2, 3, 4], "compress": "snappy", "check_unread": true },
    "columns": [ { "txt": "VNUM" }, { "txt": "NAME", "kind": "text" }, { "txt": "RESIST_FIRE" }, { "txt": "RESIST_CLAW" } ] } }
})";

std::vector<eterproto::Row> MobRows(const eterproto::Proto& mob, std::initializer_list<std::pair<int, int>> vnumClaw)
{
    std::vector<eterproto::Row> rows;
    for (const auto& [vnum, claw] : vnumClaw)
    {
        auto row = mob.MakeRow();
        row[0].number = vnum;
        row[1].text = "Wolf";
        row[2].number = 7;
        row[3].number = claw;
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<std::byte> Bytes(const std::filesystem::path& path)
{
    const auto text = eterproto::ReadFile(path);
    REQUIRE(text);
    const auto bytes = std::as_bytes(std::span(*text));
    return { bytes.begin(), bytes.end() };
}

std::vector<std::string> Warnings(const eterproto::Context& ctx)
{
    std::vector<std::string> out;
    for (const auto& issue : ctx.Issues())
        if (issue.warning)
            out.push_back(eterproto::Describe(issue, "mob_proto"));
    return out;
}

}

TEST_CASE("SaveBin writes the requested readable layout and compression")
{
    const TempDir dir;
    const auto schema = eterproto::Schema::Parse(kWriteSchema);
    const auto& mob = schema.GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    auto rows = MobRows(mob, { { 1, 0 }, { 2, 0 } });
    eterproto::Context ctx;
    Report report;
    eterproto::app::SaveBin(mob, rows, paths, ctx, report);
    auto payload = eterproto::ReadMobProto(Bytes(paths.Bin()), mob.binary->key);
    CHECK(payload.stride == 35);
    CHECK(payload.compression == eterproto::Compression::Snappy);
    CHECK(report.written.back().layout == "MobBig");

    eterproto::app::WriteOptions options;
    options.layout = schema.FindLayout("MobSmall");
    options.compress = eterproto::Compression::Lzo;
    eterproto::app::SaveBin(mob, rows, paths, ctx, report, options);
    payload = eterproto::ReadMobProto(Bytes(paths.Bin()), mob.binary->key);
    CHECK(payload.stride == 30);
    CHECK(payload.compression == eterproto::Compression::Lzo);
    CHECK(report.written.back().layout == "MobSmall");
    CHECK(report.written.back().compress == eterproto::Compression::Lzo);
}

TEST_CASE("SaveBin rejects a layout the proto cannot read")
{
    const TempDir dir;
    const auto schema = eterproto::Schema::Parse(kWriteSchema);
    const auto& mob = schema.GetProto("mob");
    auto rows = MobRows(mob, { { 1, 0 } });
    eterproto::Context ctx;
    Report report;
    eterproto::app::WriteOptions options;
    options.layout = schema.FindLayout("Other");
    CHECK_THROWS_WITH(eterproto::app::SaveBin(mob, rows, Paths{ dir.Path(), &mob }, ctx, report, options),
        doctest::Contains("mob cannot write Other (readable: MobBig, MobSmall)"));

    std::string labelled(kWriteSchema);
    labelled.replace(labelled.find(R"("MobBig": {)") + 11, 0, R"( "label": "2020",)");
    const auto withLabels = eterproto::Schema::Parse(labelled);
    const auto& labelledMob = withLabels.GetProto("mob");
    options.layout = withLabels.FindLayout("Other");
    CHECK_THROWS_WITH(eterproto::app::SaveBin(labelledMob, rows, Paths{ dir.Path(), &labelledMob }, ctx, report, options),
        doctest::Contains("mob cannot write Other (readable: MobBig (2020), MobSmall)"));
}

TEST_CASE("Records keep their order when the binary is not sorted")
{
    const TempDir dir;
    const auto schema = eterproto::Schema::Parse(kWriteSchema);
    const auto& mob = schema.GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    auto rows = MobRows(mob, { { 5, 0 }, { 3, 0 }, { 4, 0 } });
    eterproto::Context ctx;
    Report report;
    eterproto::app::SaveBin(mob, rows, paths, ctx, report);
    const auto back = eterproto::app::LoadBin(mob, paths, ctx);
    REQUIRE(back.size() == 3);
    CHECK(back[0][0].number == 5);
    CHECK(back[1][0].number == 3);
    CHECK(back[2][0].number == 4);
}

TEST_CASE("check_unread warns once per non-zero leaf no column holds")
{
    const TempDir dir;
    const auto schema = eterproto::Schema::Parse(kWriteSchema);
    const auto& mob = schema.GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    const auto write = [&](std::initializer_list<std::uint32_t> unks) {
        eterproto::ProtoPayload payload{ static_cast<std::uint32_t>(unks.size()), 35, std::vector<std::byte>(unks.size() * 35) };
        std::size_t i = 0;
        for (const auto unk : unks)
        {
            const std::uint32_t vnum = static_cast<std::uint32_t>(i + 1);
            std::memcpy(payload.data.data() + i * 35, &vnum, 4);
            std::memcpy(payload.data.data() + i * 35 + 31, &unk, 4);
            ++i;
        }
        REQUIRE(eterproto::WriteBytes(paths.Bin(), eterproto::WriteMobProto(payload, mob.binary->key)));
    };

    write({ 0, 9, 9 });
    eterproto::Context ctx;
    eterproto::app::LoadBin(mob, paths, ctx);
    CHECK(Warnings(ctx) == std::vector<std::string>{ "mob_proto: 2 rows have non-zero unk, which no column holds; it is lost" });

    write({ 0, 0 });
    eterproto::Context clean;
    eterproto::app::LoadBin(mob, paths, clean);
    CHECK(Warnings(clean).empty());

    std::string off(kWriteSchema);
    off.replace(off.find("\"check_unread\": true"), 20, "\"check_unread\": false");
    const auto quiet = eterproto::Schema::Parse(off);
    write({ 9 });
    eterproto::Context silent;
    eterproto::app::LoadBin(quiet.GetProto("mob"), Paths{ dir.Path(), &quiet.GetProto("mob") }, silent);
    CHECK(Warnings(silent).empty());
}

TEST_CASE("Writing a layout without a column's field warns with the row count")
{
    const TempDir dir;
    const auto schema = eterproto::Schema::Parse(kWriteSchema);
    const auto& mob = schema.GetProto("mob");
    eterproto::app::WriteOptions options;
    options.layout = schema.FindLayout("MobSmall");
    Report report;

    auto rows = MobRows(mob, { { 1, 4 }, { 2, 0 }, { 3, -2 } });
    eterproto::Context ctx;
    eterproto::app::SaveBin(mob, rows, Paths{ dir.Path(), &mob }, ctx, report, options);
    CHECK(Warnings(ctx) == std::vector<std::string>{ "mob_proto: RESIST_CLAW is not in MobSmall; 2 rows lose their value" });

    rows = MobRows(mob, { { 1, 0 } });
    eterproto::Context clean;
    eterproto::app::SaveBin(mob, rows, Paths{ dir.Path(), &mob }, clean, report, options);
    CHECK(Warnings(clean).empty());
}

TEST_CASE("LoadBin reports the layout and compression it read")
{
    const TempDir dir;
    const auto schema = eterproto::Schema::Parse(kWriteSchema);
    const auto& mob = schema.GetProto("mob");
    const Paths paths{ dir.Path(), &mob };
    auto rows = MobRows(mob, { { 1, 0 } });
    eterproto::Context ctx;
    Report report;
    eterproto::app::WriteOptions options;
    options.layout = schema.FindLayout("MobSmall");
    eterproto::app::SaveBin(mob, rows, paths, ctx, report, options);
    Report read;
    eterproto::app::LoadBin(mob, paths, ctx, &read);
    CHECK(read.layout == "MobSmall");
    CHECK(read.compression == eterproto::Compression::Snappy);
}

namespace {

// Runs the exe with USERPROFILE pointing at <dir>\home, so a real user profile eterproto.json never leaks in.
eterproto::app::ProcessResult RunIsolated(const std::filesystem::path& dir, std::vector<std::string> args)
{
    std::filesystem::create_directories(dir / "home");
    args.insert(args.begin(), ETERPROTO_EXE);
    return eterproto::app::RunProcess(args, {}, { { "USERPROFILE", eterproto::PathToUtf8(dir / "home") } });
}

void WriteR207Mob(const std::filesystem::path& dir)
{
    const auto schema = eterproto::app::LoadProfileSchema("r207", {});
    const auto& mob = schema.GetProto("mob");
    std::vector<eterproto::Row> rows;
    for (const auto vnum : { 102, 101 })
    {
        auto row = mob.MakeRow();
        row[mob.Find("vnum")].number = vnum;
        row[mob.Find("name")].text = "Wolf";
        row[mob.Find("dam_multiply")].real = 1.0f;
        rows.push_back(std::move(row));
    }
    eterproto::Context ctx;
    Report report;
    eterproto::app::SaveBin(mob, rows, Paths{ dir, &mob }, ctx, report);
}

std::string Utf8(const std::filesystem::path& path)
{
    return eterproto::PathToUtf8(path);
}

}

TEST_CASE("No config uses the built-in default profile and says so")
{
    const TempDir dir;
    const auto text = RunIsolated(dir.Path(), { "lint", "--in", Utf8(dir.Path()) });
    CHECK(text.exitCode == 0);
    CHECK(text.err.find("using built-in profile r156 (no eterproto.json sets \"schema\")") != std::string::npos);
    const auto json = ParseOut(RunIsolated(dir.Path(), { "lint", "--in", Utf8(dir.Path()), "--json" }));
    const auto& profile = Field(json, "profile");
    CHECK(Field(profile, "name").String() == "r156");
    CHECK(Field(profile, "source").String() == "built-in");
    CHECK(Field(profile, "default").Bool());
    CHECK(Field(json, "config_sources").Items().empty());
}

TEST_CASE("--schema r207 unpacks and packs Snappy 292, --write-struct and --compress change what is written")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    WriteR207Mob(dir.Path());
    const auto unpack = ParseOut(RunIsolated(dir.Path(), { "unpack", "mob", "--schema", "r207", "--in", folder, "--out", folder, "--json" }));
    CHECK(Field(unpack, "exit").Integer() == 0);
    CHECK(Field(Field(unpack, "protos").Items().at(0), "layout").String() == "r292");
    CHECK(Field(Field(unpack, "profile"), "name").String() == "r207");

    const auto written = [&](std::vector<std::string> extra) {
        std::vector<std::string> args{ "pack", "mob", "--schema", "r207", "--in", folder, "--out", folder, "--json" };
        args.insert(args.end(), extra.begin(), extra.end());
        const auto result = RunIsolated(dir.Path(), args);
        CHECK(result.exitCode == 0);
        const auto json = ParseOut(result);
        const auto& file = Field(Field(json, "protos").Items().at(0), "written").Items().at(0);
        return std::make_pair(Field(file, "layout").String(), Field(file, "compress").String());
    };
    CHECK(written({}) == std::make_pair(std::string("r292"), std::string("snappy")));
    CHECK(written({ "--write-struct", "mob=r284" }) == std::make_pair(std::string("r284"), std::string("snappy")));
    CHECK(written({ "--compress", "lzo" }) == std::make_pair(std::string("r292"), std::string("lzo")));
    // The binary holds 102 before 101; the txt is written in vnum order all the same.
    const auto rows = ParseOut(RunIsolated(dir.Path(), { "unpack", "mob", "--schema", "r207", "--in", folder, "--out", folder, "--json" }));
    CHECK(Field(Field(rows, "protos").Items().at(0), "layout").String() == "r292");
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt")->find("\n101\t") < eterproto::ReadFile(dir.Path() / "mob_proto.txt")->find("\n102\t"));
}

TEST_CASE("Bad --write-struct values are usage errors and nothing is written")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    WriteR207Mob(dir.Path());
    const auto out = dir.Path() / "out";
    std::filesystem::create_directories(out);
    RunIsolated(dir.Path(), { "unpack", "mob", "--schema", "r207", "--in", folder, "--out", folder });
    for (const auto& extra : { std::vector<std::string>{ "--write-struct", "pet=r284" },
             std::vector<std::string>{ "--write-struct", "mob=r284", "--write-struct", "mob=r288" },
             std::vector<std::string>{ "--write-struct", "mob=r199" } })
    {
        std::vector<std::string> args{ "pack", "mob", "--schema", "r207", "--in", folder, "--out", Utf8(out) };
        args.insert(args.end(), extra.begin(), extra.end());
        const auto result = RunIsolated(dir.Path(), args);
        CAPTURE(result.err);
        CHECK(result.exitCode == 1);
        CHECK_FALSE(std::filesystem::exists(out / "mob_proto"));
    }
    const auto listed = RunIsolated(dir.Path(), { "pack", "mob", "--schema", "r207", "--in", folder, "--out", Utf8(out), "--write-struct", "mob=Nope" });
    CHECK(listed.err.find("r288") != std::string::npos);
}

TEST_CASE("The workspace eterproto.json in --in picks the profile and its write override")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    WriteR207Mob(dir.Path());
    eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"schema": "r207", "write": {"r207": {"mob": {"struct": "r288"}}}})");
    RunIsolated(dir.Path(), { "unpack", "mob", "--in", folder, "--out", folder });
    const auto json = ParseOut(RunIsolated(dir.Path(), { "pack", "mob", "--in", folder, "--out", folder, "--json" }));
    CHECK(Field(Field(json, "profile"), "name").String() == "r207");
    CHECK(Field(Field(Field(json, "protos").Items().at(0), "written").Items().at(0), "layout").String() == "r288");
    REQUIRE(Field(json, "config_sources").Items().size() == 1);
    // The CLI wins over the workspace.
    const auto cli = ParseOut(RunIsolated(dir.Path(), { "pack", "mob", "--in", folder, "--out", folder, "--json", "--write-struct", "mob=r292" }));
    CHECK(Field(Field(Field(cli, "protos").Items().at(0), "written").Items().at(0), "layout").String() == "r292");
}

TEST_CASE("The user profile eterproto.json is the lowest layer")
{
    const TempDir dir;
    const auto ws = dir.Path() / "ws";
    std::filesystem::create_directories(ws);
    std::filesystem::create_directories(dir.Path() / "home");
    eterproto::WriteFile(dir.Path() / "home" / "eterproto.json", R"({"schema": "r199", "codepage": "ro"})");
    eterproto::WriteFile(ws / "eterproto.json", R"({"codepage": "de"})");
    const auto json = ParseOut(RunIsolated(dir.Path(), { "lint", "--in", Utf8(ws), "--json" }));
    CHECK(Field(Field(json, "profile"), "name").String() == "r199");
    const auto& sources = Field(json, "config_sources").Items();
    REQUIRE(sources.size() == 2);
    CHECK(sources[0].String() == Utf8(ws / "eterproto.json"));
    CHECK(sources[1].String() == Utf8(dir.Path() / "home" / "eterproto.json"));

    eterproto::WriteFile(ws / "eterproto.json", R"({"schema": "r207"})");
    CHECK(Field(Field(ParseOut(RunIsolated(dir.Path(), { "lint", "--in", Utf8(ws), "--json" })), "profile"), "name").String() == "r207");
}

TEST_CASE("profiles lists the built-ins and marks the active one")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"schema": "r207"})");
    const auto json = ParseOut(RunIsolated(dir.Path(), { "profiles", "--in", Utf8(dir.Path()), "--json" }));
    CHECK(Field(json, "command").String() == "profiles");
    std::map<std::string, bool> active;
    std::map<std::string, std::string> structs;
    for (const auto& profile : Field(json, "profiles").Items())
    {
        active[Field(profile, "name").String()] = Field(profile, "active").Bool();
        structs[Field(profile, "name").String()] = Field(profile, "structs").String();
    }
    CHECK(active.at("r207"));
    CHECK_FALSE(active.at("r156"));
    CHECK(active.count("r199") == 1);
    CHECK(structs.at("r207") == "item r207, mob r292");
    CHECK(structs.at("r156") == "item r156, mob r255");

    const auto text = RunIsolated(dir.Path(), { "profiles", "--in", Utf8(dir.Path()) });
    CHECK(text.exitCode == 0);
    CHECK(text.out.find("* r207 (2026)  [item r207, mob r292]") != std::string::npos);
}

TEST_CASE("lint prints the profile chain and the config files")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"schema": "r199"})");
    const auto result = RunIsolated(dir.Path(), { "lint", "--in", Utf8(dir.Path()) });
    CHECK(result.exitCode == 0);
    CHECK(result.out.find("profile: r199 (extends r207)") != std::string::npos);
    CHECK(result.out.find("config: " + Utf8(dir.Path() / "eterproto.json")) != std::string::npos);
}

TEST_CASE("An unknown profile name is a usage error")
{
    const TempDir dir;
    const auto result = RunIsolated(dir.Path(), { "lint", "--schema", "nope", "--in", Utf8(dir.Path()) });
    CHECK(result.exitCode == 1);
    CHECK(result.err.find("unknown profile \"nope\"") != std::string::npos);
}

TEST_CASE("write keys match the profile name case-insensitively; unknown ones are reported")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    WriteR207Mob(dir.Path());
    eterproto::WriteFile(dir.Path() / "eterproto.json",
        R"({"schema": "R207", "write": {"r207": {"mob": {"struct": "r284"}}, "r270": {"mob": {"struct": "Nope"}}}})");
    RunIsolated(dir.Path(), { "unpack", "mob", "--in", folder, "--out", folder });
    const auto result = RunIsolated(dir.Path(), { "pack", "mob", "--in", folder, "--out", folder, "--json" });
    CHECK(result.exitCode == 0);
    CHECK(result.err.find("\"write\" names \"r270\", which is not a profile") != std::string::npos);
    const auto json = eterproto::Json::Parse(result.out);
    CHECK(Field(Field(Field(json, "protos").Items().at(0), "written").Items().at(0), "layout").String() == "r284");
}

TEST_CASE("A txt with no rows writes nothing unless --allow-empty")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    const auto schema = eterproto::app::LoadProfileSchema("r207", {});
    WriteR207Mob(dir.Path());
    const auto good = eterproto::ReadFile(dir.Path() / "mob_proto");
    REQUIRE(good);
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", eterproto::TextHeader(schema.GetProto("mob")) + "\r\n");

    std::vector<std::string> pack = { "pack", "mob", "--schema", "r207", "--in", folder, "--out", folder };
    const auto refused = RunIsolated(dir.Path(), pack);
    CAPTURE(refused.out);
    CHECK(refused.exitCode == 2);
    CHECK(refused.out.find("--allow-empty") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto") == good);

    pack.push_back("--allow-empty");
    CHECK(RunIsolated(dir.Path(), pack).exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto") != good);
}

TEST_CASE("A binary with no rows unpacks only with --allow-empty")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    const auto schema = eterproto::app::LoadProfileSchema("r207", {});
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", eterproto::TextHeader(schema.GetProto("mob")) + "\r\n");
    REQUIRE(RunIsolated(dir.Path(), { "pack", "mob", "--schema", "r207", "--in", folder, "--out", folder, "--allow-empty" }).exitCode == 0);
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "keep me");

    std::vector<std::string> unpack = { "unpack", "mob", "--schema", "r207", "--in", folder, "--out", folder };
    CHECK(RunIsolated(dir.Path(), unpack).exitCode == 2);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == "keep me");

    unpack.push_back("--allow-empty");
    const auto allowed = RunIsolated(dir.Path(), unpack);
    CAPTURE(allowed.err);
    CHECK(allowed.exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") != "keep me");
}

TEST_CASE("A txt without even a header is an error")
{
    for (const std::string_view text : { std::string_view{}, std::string_view("\r\n"), std::string_view("\t\t\t\r\n\t\t\t\r\n") })
    {
        CAPTURE(text);
        const TempDir dir;
        const auto folder = Utf8(dir.Path());
        eterproto::WriteFile(dir.Path() / "mob_proto.txt", text);
        const auto check = RunIsolated(dir.Path(), { "check", "mob", "--schema", ETERPROTO_FIXTURE, "--in", folder });
        CAPTURE(check.out);
        CHECK(check.exitCode == 2);
        CHECK(check.out.find("no header") != std::string::npos);
        CHECK(RunIsolated(dir.Path(), { "pack", "mob", "--schema", ETERPROTO_FIXTURE, "--in", folder, "--out", folder, "--allow-empty" }).exitCode == 2);
        CHECK_FALSE(std::filesystem::exists(dir.Path() / "mob_proto"));
    }
}

TEST_CASE("check warns about a txt with a header and no rows")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n");
    const auto check = RunIsolated(dir.Path(), { "check", "mob", "--schema", ETERPROTO_FIXTURE, "--in", folder });
    CAPTURE(check.out);
    CHECK(check.exitCode == 0);
    CHECK(check.out.find("warning: mob_proto.txt: no rows") != std::string::npos);
}

TEST_CASE("Country mode refuses no rows too")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    std::filesystem::create_directories(dir.Path() / "de");
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n");
    std::vector<std::string> pack = { "pack", "mob", "--schema", ETERPROTO_FIXTURE, "--in", folder, "--out", folder, "--countries", "de" };
    const auto refused = RunIsolated(dir.Path(), pack);
    CAPTURE(refused.out);
    CHECK(refused.exitCode == 2);
    CHECK(refused.out.find("--allow-empty") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "de" / "mob_proto"));

    pack.push_back("--allow-empty");
    CHECK(RunIsolated(dir.Path(), pack).exitCode == 0);
    CHECK(std::filesystem::exists(dir.Path() / "de" / "mob_proto"));

    const std::vector<std::string> unpack = { "unpack", "mob", "--schema", ETERPROTO_FIXTURE, "--in", folder, "--out", folder, "--countries", "de" };
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "keep me");
    CHECK(RunIsolated(dir.Path(), unpack).exitCode == 2);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == "keep me");

    std::filesystem::remove(dir.Path() / "mob_proto.txt");
    const std::vector<std::string> single = { "unpack", "mob", "--schema", ETERPROTO_FIXTURE, "--in", folder, "--out", folder, "--country", "de" };
    CHECK(RunIsolated(dir.Path(), single).exitCode == 2);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "mob_proto.txt"));
}

TEST_CASE("A vnum that does not fit a dword is an invalid vnum")
{
    const auto& mob = Fixture().GetProto("mob");
    const auto load = [&](const std::string& vnum, eterproto::Context& ctx) {
        const TempDir dir;
        eterproto::WriteFile(dir.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n" + vnum + "\tWolf\tPAWN\t\t\t1.0\r\n");
        Report report;
        return eterproto::app::LoadText(mob, Paths{ dir.Path(), &mob }, ctx, report);
    };
    for (const std::string bad : { "-5", "4294967296" })
    {
        CAPTURE(bad);
        eterproto::Context strict;
        CHECK_THROWS_WITH(load(bad, strict), doctest::Contains("invalid vnum"));
        eterproto::Context lenient(true);
        CHECK(load(bad, lenient).empty());
    }
    eterproto::Context fine;
    REQUIRE(load("4294967295", fine).size() == 1);
    CHECK(fine.Issues().empty());
}

TEST_CASE("A negative vnum range is an invalid vnum")
{
    const TempDir dir;
    eterproto::WriteFile(dir.Path() / "item_proto.txt", std::string(kItemHeader) + "-5~-1\tSword\tITEM_WEAPON\tWEAPON_SWORD\t1\tNONE\t10\tLIMIT_NONE\t0\t0\t0\t0\r\n");
    const auto& item = Fixture().GetProto("item");
    Report report;
    eterproto::Context ctx;
    CHECK_THROWS_WITH(eterproto::app::LoadText(item, Paths{ dir.Path(), &item }, ctx, report), doctest::Contains("invalid vnum"));
}

TEST_CASE("Duplicate vnums are a warning on check, pack and unpack")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", std::string(kMobText) + "102\tWolf\tS_PAWN\tMEDIUM\t\t1.4\r\n");
    const std::string schema = ETERPROTO_FIXTURE;
    const auto check = RunIsolated(dir.Path(), { "check", "mob", "--schema", schema, "--in", folder });
    CAPTURE(check.out);
    CHECK(check.exitCode == 0);
    CHECK(check.out.find("warning: mob_proto.txt VNUM: vnum appears 2 times \"102\"") != std::string::npos);
    const auto pack = RunIsolated(dir.Path(), { "pack", "mob", "--schema", schema, "--in", folder, "--out", folder });
    CAPTURE(pack.out);
    CHECK(pack.exitCode == 0);
    CHECK(pack.out.find("vnum appears 2 times \"102\"") != std::string::npos);
    const auto unpack = RunIsolated(dir.Path(), { "unpack", "mob", "--schema", schema, "--in", folder, "--out", folder });
    CAPTURE(unpack.out);
    CHECK(unpack.exitCode == 0);
    CHECK(unpack.out.find("vnum appears 2 times \"102\"") != std::string::npos);

    std::filesystem::create_directories(dir.Path() / "de");
    const auto countries = RunIsolated(dir.Path(), { "check", "mob", "--schema", schema, "--in", folder, "--countries", "de" });
    CAPTURE(countries.out);
    CHECK(countries.out.find("vnum appears 2 times \"102\"") != std::string::npos);
}

TEST_CASE("check reports what pack would cut or refuse")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    const std::string schema = ETERPROTO_FIXTURE;
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", "VNUM\tNAME\tRANK\tSIZE\tAI_FLAG\tDAM_MULTIPLY\r\n101\tA name much longer than the field\tPAWN\t\t\t1.0\r\n");
    const auto cut = RunIsolated(dir.Path(), { "check", "mob", "--schema", schema, "--in", folder });
    CAPTURE(cut.out);
    CHECK(cut.exitCode == 0);
    CHECK(cut.out.find("mob_proto.txt:2 NAME: text cut to 24 bytes") != std::string::npos);

    eterproto::WriteFile(dir.Path() / "item_proto.txt", std::string(kItemHeader) + "100\tSword\tITEM_WEAPON\tWEAPON_SWORD\t999\tNONE\t10\tLIMIT_NONE\t0\t0\t0\t0\r\n");
    const auto wide = RunIsolated(dir.Path(), { "check", "item", "--schema", schema, "--in", folder });
    CAPTURE(wide.out);
    CHECK(wide.exitCode == 2);
    CHECK(wide.out.find("value does not fit") != std::string::npos);
}

TEST_CASE("migrate rewrites txt files for another profile, keeps backups, and --dry-run writes nothing")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    WriteR207Mob(dir.Path());
    RunIsolated(dir.Path(), { "unpack", "mob", "--schema", "r207", "--in", folder, "--out", folder });
    const auto before = *eterproto::ReadFile(dir.Path() / "mob_proto.txt");
    CHECK(before.find("\tRESIST_FIST\t") != std::string::npos);

    const auto dry = RunIsolated(dir.Path(), { "migrate", "mob", "--schema", "r207", "--to-profile", "r156", "--in", folder, "--dry-run" });
    CHECK(dry.exitCode == 0);
    CHECK(dry.out.find("dry run: nothing written") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == before);

    const auto result = RunIsolated(dir.Path(), { "migrate", "mob", "--schema", "r207", "--to-profile", "r156", "--in", folder, "--json" });
    CHECK(result.exitCode == 0);
    const auto json = ParseOut(result);
    CHECK(Field(json, "to_profile").String() == "r156");
    const auto after = *eterproto::ReadFile(dir.Path() / "mob_proto.txt");
    CHECK(after.starts_with("VNUM\tNAME\tRANK"));
    CHECK(after.find("RESIST_FIST") == std::string::npos);
    std::size_t backups = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir.Path()))
        backups += Utf8(entry.path().filename()).starts_with("mob_proto.txt.bak-") ? 1 : 0;
    CHECK(backups == 1);
    // The new files read with the new profile, and pack writes the same records as before.
    const auto check = RunIsolated(dir.Path(), { "check", "mob", "--schema", "r156", "--in", folder });
    CAPTURE(check.out);
    CHECK(check.exitCode == 0);
}

TEST_CASE("migrate refuses a token the target profile lacks and writes nothing")
{
    const TempDir dir;
    const auto folder = Utf8(dir.Path());
    std::filesystem::create_directories(dir.Path() / "schemas");
    eterproto::WriteFile(dir.Path() / "schemas" / "odd.json",
        R"({"eterproto": 1, "extends": "r207", "tokens": {"mob_rank": ["PAWN", "S_PAWN", "KNIGHT", "S_KNIGHT", "BOSS", "KING", "ODD"]}})");
    WriteR207Mob(dir.Path());
    RunIsolated(dir.Path(), { "unpack", "mob", "--schema", "r207", "--in", folder, "--out", folder });
    auto text = *eterproto::ReadFile(dir.Path() / "mob_proto.txt");
    const auto pawn = text.find("\tPAWN\t");
    REQUIRE(pawn != std::string::npos);
    text.replace(pawn, 6, "\tODD\t");
    eterproto::WriteFile(dir.Path() / "mob_proto.txt", text);

    const auto schema = Utf8(dir.Path() / "schemas" / "odd.json");
    const auto strict = RunIsolated(dir.Path(), { "migrate", "mob", "--schema", schema, "--to-profile", "r156", "--in", folder });
    CAPTURE(strict.out);
    CHECK(strict.exitCode == 2);
    CHECK(strict.out.find("RANK: has no token in r156 \"ODD\"") != std::string::npos);
    CHECK(strict.out.find("nothing written") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt") == text);

    const auto lenient = RunIsolated(dir.Path(), { "migrate", "mob", "--schema", schema, "--to-profile", "r156", "--in", folder, "--lenient" });
    CHECK(lenient.exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "mob_proto.txt")->find("\t6\t") != std::string::npos); // ODD kept as its number
}
TEST_CASE("lint shows countries and the file that set it")
{
    const TempDir dir;
    const auto config = dir.Path() / "eterproto.json";
    eterproto::WriteFile(config, R"({"countries": ["de"]})");
    const auto text = RunIsolated(dir.Path(), { "lint", "--in", Utf8(dir.Path()) });
    CHECK(text.exitCode == 0);
    CHECK(text.out.find("countries: de (" + Utf8(config) + ")") != std::string::npos);
    const auto json = ParseOut(RunIsolated(dir.Path(), { "lint", "--in", Utf8(dir.Path()), "--json" }));
    const auto& countries = Field(json, "countries");
    REQUIRE(Field(countries, "value").Items().size() == 1);
    CHECK(Field(countries, "value").Items()[0].String() == "de");
    CHECK(Field(countries, "source").String() == Utf8(config));

    const TempDir plain;
    const auto none = RunIsolated(plain.Path(), { "lint", "--in", Utf8(plain.Path()) });
    CHECK(none.out.find("countries:") == std::string::npos);
    CHECK_FALSE(ParseOut(RunIsolated(plain.Path(), { "lint", "--in", Utf8(plain.Path()), "--json" })).Find("countries"));
}
