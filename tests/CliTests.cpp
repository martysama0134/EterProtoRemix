#include <doctest/doctest.h>

#include "Cli.h"

#include <vector>

using eterproto::app::Command;
using eterproto::app::Format;
using eterproto::app::ParseArgs;

namespace {

eterproto::app::ParseResult Parse(std::vector<std::string_view> args)
{
    return ParseArgs(args);
}

}

TEST_CASE("pack defaults to txt -> bin, unpack to bin -> txt")
{
    const auto pack = Parse({ "pack", "all" });
    REQUIRE(pack.error.empty());
    CHECK(pack.options.command == Command::Pack);
    CHECK(pack.options.target == "all");
    CHECK(pack.options.from == Format::Text);
    CHECK(pack.options.to == Format::Bin);

    const auto unpack = Parse({ "unpack", "mob", "--to", "sql", "--apply", "--schema", "s.json" });
    REQUIRE(unpack.error.empty());
    CHECK(unpack.options.target == "mob");
    CHECK(unpack.options.from == Format::Bin);
    CHECK(unpack.options.to == Format::Sql);
    CHECK(unpack.options.apply);
    CHECK(*unpack.options.schema == "s.json");
}

TEST_CASE("Bad combinations are usage errors")
{
    CHECK_FALSE(Parse({ "convert", "item", "--from", "txt" }).error.empty());
    CHECK_FALSE(Parse({ "pack", "item", "--to", "txt" }).error.empty());
    CHECK_FALSE(Parse({ "unpack", "item", "--apply" }).error.empty());
    CHECK_FALSE(Parse({ "pack" }).error.empty());
    CHECK_FALSE(Parse({ "pack", "item", "--bogus" }).error.empty());
    CHECK_FALSE(Parse({ "frobnicate" }).error.empty());
}

TEST_CASE("diff takes two folders, sql takes a mode")
{
    const auto diff = Parse({ "diff", "item", "old", "new", "--as", "txt" });
    REQUIRE(diff.error.empty());
    CHECK(diff.options.in == "old");
    CHECK(diff.options.other == "new");
    CHECK(diff.options.from == Format::Text);

    const auto sql = Parse({ "sql", "alter", "mob" });
    REQUIRE(sql.error.empty());
    CHECK(sql.options.command == Command::Sql);
    CHECK(sql.options.alter);
    CHECK(sql.options.target == "mob");
    CHECK_FALSE(Parse({ "sql", "drop", "mob" }).error.empty());
}

TEST_CASE("gen needs struct, bind and out; import needs a file")
{
    const auto gen = Parse({ "gen", "item", "--struct", "ItemServer", "--bind", "TItemTable", "--out", "Item.gen.h", "--include", "../../common/eterproto/Server.h" });
    REQUIRE(gen.error.empty());
    CHECK(gen.options.structName == "ItemServer");
    CHECK(gen.options.bind == "TItemTable");
    CHECK(gen.options.out == "Item.gen.h");
    CHECK(gen.options.include == "../../common/eterproto/Server.h");
    CHECK_FALSE(Parse({ "gen", "item", "--struct", "ItemServer" }).error.empty());
    CHECK_FALSE(Parse({ "gen", "all", "--struct", "S", "--bind", "T", "--out", "x.h" }).error.empty());

    const auto import = Parse({ "import", "dumpproto", "DumpProto.json" });
    REQUIRE(import.error.empty());
    CHECK(import.options.other == "DumpProto.json");
    CHECK_FALSE(Parse({ "import", "DumpProto.json" }).error.empty());
}

TEST_CASE("help, lint and no arguments")
{
    CHECK(Parse({}).options.command == Command::Help);
    CHECK(Parse({ "--help" }).options.command == Command::Help);
    CHECK(Parse({ "lint" }).options.command == Command::Lint);
}

TEST_CASE("--version and version print the version")
{
    CHECK(Parse({ "--version" }).options.command == Command::Version);
    CHECK(Parse({ "version" }).options.command == Command::Version);
    // First line stays "eterproto-cli X.Y.Z" for scripts; the author and the project page follow.
    CHECK(eterproto::app::VersionLine() == std::string("eterproto-cli ") + ETERPROTO_VERSION + "\nby " + ETERPROTO_AUTHOR + " - " + ETERPROTO_URL + "\n");
}

TEST_CASE("--write-struct takes proto=struct and repeats; --compress takes lzo or snappy")
{
    const auto parsed = Parse({ "pack", "all", "--write-struct", "mob=r284", "--write-struct", "item=r199", "--compress", "lzo" });
    REQUIRE(parsed.error.empty());
    REQUIRE(parsed.options.writeStructs.size() == 2);
    CHECK(parsed.options.writeStructs[0] == std::pair<std::string, std::string>{ "mob", "r284" });
    CHECK(parsed.options.writeStructs[1] == std::pair<std::string, std::string>{ "item", "r199" });
    CHECK(parsed.options.compress == "lzo");
    CHECK(Parse({ "convert", "mob", "--from", "txt", "--to", "bin", "--compress", "snappy" }).options.compress == "snappy");
    CHECK(Parse({ "pack", "all", "--write-struct", "r284" }).error == "--write-struct needs PROTO=STRUCT");
    CHECK(Parse({ "pack", "all", "--compress", "zip" }).error == "--compress needs lzo or snappy");
    CHECK_FALSE(Parse({ "check", "all", "--compress", "lzo" }).error.empty());
}

TEST_CASE("--allow-empty works with the commands that write proto files from rows")
{
    CHECK(Parse({ "pack", "all", "--allow-empty" }).options.allowEmpty);
    CHECK(Parse({ "unpack", "all", "--allow-empty" }).options.allowEmpty);
    CHECK(Parse({ "convert", "mob", "--from", "txt", "--to", "bin", "--allow-empty" }).options.allowEmpty);
    CHECK_FALSE(Parse({ "pack", "all" }).options.allowEmpty);
    CHECK(Parse({ "check", "all", "--allow-empty" }).error == "--allow-empty only works with pack, unpack and convert");
}

TEST_CASE("migrate takes a target and --to-profile, and allows --dry-run and --json")
{
    const auto parsed = Parse({ "migrate", "all", "--to-profile", "r207", "--dry-run", "--json", "--out", "new" });
    REQUIRE(parsed.error.empty());
    CHECK(parsed.options.command == Command::Migrate);
    CHECK(parsed.options.target == "all");
    CHECK(parsed.options.toProfile == "r207");
    CHECK(parsed.options.dryRun);
    CHECK(parsed.options.json);
    CHECK(parsed.options.out == "new");
    CHECK(Parse({ "migrate", "mob" }).error == "migrate needs --to-profile NAME");
    CHECK_FALSE(Parse({ "migrate", "--to-profile", "r207" }).error.empty());
    CHECK_FALSE(Parse({ "pack", "all", "--to-profile", "r207" }).error.empty());
}

TEST_CASE("profiles parses, with --json")
{
    CHECK(Parse({ "profiles" }).options.command == Command::Profiles);
    CHECK(Parse({ "profiles", "--json" }).options.json);
    CHECK(Parse({ "profiles", "--in", "ws" }).options.in == "ws");
}

TEST_CASE("--json works with the commands that report results")
{
    for (const auto& args : std::vector<std::vector<std::string_view>>{
             { "check", "all", "--json" }, { "pack", "item", "--json" }, { "unpack", "all", "--json" },
             { "convert", "mob", "--from", "bin", "--to", "sql", "--json" }, { "diff", "all", "a", "b", "--json" },
             { "update", "UPDATE mob SET EXP = 1", "--json" }, { "lint", "--json" }, { "version", "--json" }, { "--version", "--json" },
             { "profiles", "--json" } })
    {
        const auto parsed = Parse(args);
        CHECK(parsed.error.empty());
        CHECK(parsed.options.json);
    }
    CHECK_FALSE(Parse({ "check", "all" }).options.json);
    CHECK(Parse({ "sql", "create", "all", "--json" }).error == "--json works with check, pack, unpack, convert, diff, update, migrate, lint, profiles and version");
    CHECK_FALSE(Parse({ "import", "dumpproto", "x.json", "--json" }).error.empty());
    CHECK_FALSE(Parse({ "version", "--lenient" }).error.empty());
}

TEST_CASE("install-skill and uninstall-skill take global (default) or local")
{
    const auto global = Parse({ "install-skill" });
    REQUIRE(global.error.empty());
    CHECK(global.options.command == Command::InstallSkill);
    CHECK_FALSE(global.options.localSkill);
    CHECK(Parse({ "--install-skill", "global" }).options.command == Command::InstallSkill);

    const auto local = Parse({ "uninstall-skill", "local" });
    REQUIRE(local.error.empty());
    CHECK(local.options.command == Command::UninstallSkill);
    CHECK(local.options.localSkill);

    CHECK(Parse({ "install-skill", "home" }).error == "install-skill takes global or local");
    CHECK_FALSE(Parse({ "install-skill", "local", "--lenient" }).error.empty());
}

TEST_CASE("update takes one statement")
{
    const auto update = Parse({ "update", "UPDATE mob SET EXP = 1", "--in", "conf" });
    REQUIRE(update.error.empty());
    CHECK(update.options.command == Command::Update);
    CHECK(update.options.statement == "UPDATE mob SET EXP = 1");
    CHECK(update.options.in == "conf");
    CHECK_FALSE(update.options.dryRun);
    CHECK_FALSE(update.options.noBackup);
    CHECK(Parse({ "update" }).error == "update needs a statement");
    CHECK(Parse({ "update", "--dry-run" }).error == "update needs a statement");
}

TEST_CASE("update --dry-run and --no-backup parse")
{
    const auto update = Parse({ "update", "UPDATE mob SET EXP = 1", "--dry-run", "--no-backup", "--lenient" });
    REQUIRE(update.error.empty());
    CHECK(update.options.dryRun);
    CHECK(update.options.noBackup);
    CHECK(update.options.lenient);
    CHECK_FALSE(Parse({ "pack", "all", "--dry-run" }).error.empty());
}

TEST_CASE("Paths are read as UTF-8")
{
    const auto parsed = Parse({ "check", "all", "--in", "\xED\x94\x84\xEB\xA1\x9C\xED\x86\xA0" });
    REQUIRE(parsed.error.empty());
    CHECK(parsed.options.in == std::filesystem::path(L"\uD504\uB85C\uD1A0"));
}

TEST_CASE("--countries takes an optional list")
{
    const auto bare = Parse({ "pack", "all", "--countries" });
    REQUIRE(bare.error.empty());
    REQUIRE(bare.options.countries);
    CHECK(bare.options.countries->empty());

    const auto all = Parse({ "pack", "all", "--countries", "all" });
    REQUIRE(all.error.empty());
    CHECK(all.options.countries->empty());

    const auto list = Parse({ "unpack", "all", "--countries", "de,IT" });
    REQUIRE(list.error.empty());
    CHECK(*list.options.countries == std::vector<std::string>{ "de", "it" });

    const auto json = Parse({ "check", "all", "--countries", "--json" });
    REQUIRE(json.error.empty());
    CHECK(json.options.countries->empty());
    CHECK(json.options.json);

    CHECK_FALSE(Parse({ "pack", "all", "--countries", "de,de" }).error.empty());
    CHECK_FALSE(Parse({ "pack", "all" }).options.countries);
}

TEST_CASE("--country, --no-countries, --base and --names-base")
{
    const auto one = Parse({ "pack", "item", "--country", "DE" });
    REQUIRE(one.error.empty());
    CHECK(one.options.country == "de");

    const auto off = Parse({ "pack", "all", "--no-countries" });
    REQUIRE(off.error.empty());
    CHECK(off.options.noCountries);

    const auto bases = Parse({ "unpack", "all", "--countries", "--base", "it", "--names-base", "EN" });
    REQUIRE(bases.error.empty());
    CHECK(bases.options.base == "it");
    CHECK(bases.options.namesBase == "en");

    CHECK(Parse({ "pack", "all", "--countries", "de", "--country", "it" }).error == "--countries and --country don't go together");
    CHECK(Parse({ "pack", "all", "--no-countries", "--countries" }).error == "--no-countries turns country mode off; drop the other country flags");
    CHECK(Parse({ "pack", "all", "--no-countries", "--country", "de" }).error == "--no-countries turns country mode off; drop the other country flags");
    CHECK(Parse({ "unpack", "all", "--base", "de" }).error == "--base and --names-base only work with unpack --countries");
    CHECK(Parse({ "pack", "all", "--countries", "--names-base", "en" }).error == "--base and --names-base only work with unpack --countries");
    CHECK_FALSE(Parse({ "pack", "all", "--country", "../x" }).error.empty());
}

TEST_CASE("Country mode works with txt and binaries only")
{
    const std::string message = "country mode works with txt and binaries only";
    CHECK(Parse({ "pack", "all", "--from", "sql", "--countries" }).error == message);
    CHECK(Parse({ "unpack", "all", "--to", "sql", "--country", "de" }).error == message);
    CHECK(Parse({ "check", "all", "--from", "bin", "--countries" }).error == message);
    CHECK(Parse({ "convert", "all", "--from", "sql", "--to", "txt", "--country", "de" }).error == message);
    CHECK(Parse({ "diff", "all", "a", "b", "--countries" }).error == message);
    CHECK(Parse({ "migrate", "all", "--to-profile", "r207", "--country", "de" }).error == message);
    CHECK(Parse({ "sql", "create", "all", "--countries" }).error == message);
    CHECK(Parse({ "convert", "all", "--from", "bin", "--to", "txt", "--country", "de" }).error.empty());
    CHECK(Parse({ "convert", "all", "--from", "txt", "--to", "bin", "--country", "de" }).error.empty());
    CHECK(Parse({ "convert", "all", "--from", "txt", "--to", "bin", "--countries" }).error == "convert works on one country: use --country CC");
    CHECK(Parse({ "update", "UPDATE item SET GOLD = 1", "--country", "de" }).error.empty());
    CHECK(Parse({ "update", "UPDATE item SET GOLD = 1", "--countries" }).error == "update works on one country: use --country CC");
}

TEST_CASE("Usage lists the country flags")
{
    const auto usage = std::string(eterproto::app::Usage());
    for (const auto* const flag : { "--countries [LIST]", "--country CC", "--no-countries", "--base CC", "--names-base CC" })
    {
        CAPTURE(flag);
        CHECK(usage.find(flag) != std::string::npos);
    }
}
