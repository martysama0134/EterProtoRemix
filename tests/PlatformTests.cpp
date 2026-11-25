#include <doctest/doctest.h>

#include "Config.h"
#include "Subprocess.h"
#include "Transport.h"

using eterproto::app::ParseConfig;
using eterproto::app::QuotePosixArg;
using eterproto::app::QuoteWindowsArg;
using eterproto::app::RunProcess;
using eterproto::app::SqlTransport;

TEST_CASE("Windows quoting follows the CommandLineToArgv rules")
{
    CHECK(QuoteWindowsArg("plain") == "plain");
    CHECK(QuoteWindowsArg("two words") == "\"two words\"");
    CHECK(QuoteWindowsArg("say \"hi\"") == "\"say \\\"hi\\\"\"");
    CHECK(QuoteWindowsArg("C:\\dir with space\\") == "\"C:\\dir with space\\\\\"");
    CHECK(QuoteWindowsArg("") == "\"\"");
}

TEST_CASE("POSIX quoting survives single quotes")
{
    CHECK(QuotePosixArg("player") == "'player'");
    CHECK(QuotePosixArg("it's") == "'it'\\''s'");
}

TEST_CASE("A process gets stdin and returns stdout, stderr and the exit code")
{
    const auto sorted = RunProcess({ "sort.exe" }, "b\r\na\r\n");
    CHECK(sorted.exitCode == 0);
    CHECK(sorted.out == "a\r\nb\r\n");

    const auto failing = RunProcess({ "cmd.exe", "/c", "echo oops 1>&2 & exit 3" }, {});
    CHECK(failing.exitCode == 3);
    CHECK(failing.err.find("oops") != std::string::npos);
}

TEST_CASE("Large stdin does not deadlock against stdout")
{
    std::string input;
    for (int i = 0; i < 200000; ++i)
        input += "line\r\n";
    const auto result = RunProcess({ "findstr.exe", "^" }, input);
    CHECK(result.exitCode == 0);
    CHECK(result.out.size() == input.size());
}

TEST_CASE("Config reads schema and sql and rejects passwords and typos")
{
    const auto config = ParseConfig(R"({ "sql": { "via": "ssh", "host": "user@vps", "database": "player", "table_postfix": "_en" } })", ".");
    REQUIRE(config.sql);
    CHECK(config.sql->via == "ssh");
    CHECK(config.sql->cli == "mariadb");
    CHECK(config.sql->tablePostfix == "_en");
    CHECK(config.sql->charset == "latin1");
    CHECK(config.schema.empty());

    const auto withSchema = ParseConfig(R"({ "schema": "schemas/r156.json" })", "C:/tools");
    CHECK(withSchema.schema == std::filesystem::path("C:/tools") / "schemas/r156.json");
    CHECK_FALSE(withSchema.sql);

    CHECK_THROWS_WITH(ParseConfig(R"({ "sql": { "via": "ssh", "host": "h", "database": "d", "password": "x" } })", "."), doctest::Contains("~/.my.cnf"));
    CHECK_THROWS_WITH(ParseConfig(R"({ "sql": { "via": "local", "database": "d", "pasword": "x" } })", "."), doctest::Contains("unknown key \"sql.pasword\""));
    CHECK_THROWS(ParseConfig(R"({ "sql": { "via": "ssh", "database": "d" } })", "."));
    CHECK_THROWS(ParseConfig(R"({ "sql": { "via": "ftp", "database": "d" } })", "."));
    CHECK_THROWS_WITH(ParseConfig("not json", "."), doctest::Contains("eterproto.json: line 1"));
}

TEST_CASE("Config codepage defaults to 1252 and accepts known code pages")
{
    CHECK(ParseConfig(R"({})", ".").codepage == 1252);
    CHECK(ParseConfig(R"({"codepage": 1250})", ".").codepage == 1250);
    CHECK(ParseConfig(R"({"codepage": 65001})", ".").codepage == 65001);
    CHECK_THROWS_AS(ParseConfig(R"({"codepage": 7})", "."), eterproto::app::ConfigError);
    CHECK_THROWS_AS(ParseConfig(R"({"codepage": "x"})", "."), eterproto::app::ConfigError);
}

TEST_CASE("ssh transport runs the CLI remotely with quoted arguments")
{
    const auto config = ParseConfig(R"({ "sql": { "via": "ssh", "host": "user@vps", "cli": "docker exec -i m2db mariadb", "database": "player" } })", ".");
    const SqlTransport transport(*config.sql, ".");
    const auto command = transport.Command();
    REQUIRE(command.size() == 5);
    CHECK(command[0] == "ssh");
    CHECK(command[1] == "-o");
    CHECK(command[2] == "BatchMode=yes");
    CHECK(command[3] == "user@vps");
    CHECK(command[4] == "docker exec -i m2db mariadb '--batch' '--skip-column-names' '--default-character-set=latin1' 'player'");
}

TEST_CASE("local transport fails clearly when no client is installed")
{
    const auto config = ParseConfig(R"({ "sql": { "via": "local", "cli": "Z:/missing/mariadb.exe", "database": "player" } })", ".");
    const SqlTransport transport(*config.sql, ".");
    CHECK_THROWS_WITH(transport.Command(), doctest::Contains("no mariadb/mysql client found"));
}

TEST_CASE("defaults_file points the client at an option file, first, in both modes")
{
    const auto local = ParseConfig(R"({ "sql": { "via": "local", "cli": "C:/Windows/System32/cmd.exe", "database": "player", "defaults_file": "C:/tools/db.cnf" } })", ".");
    const auto localCommand = SqlTransport(*local.sql, ".").Command();
    REQUIRE(localCommand.size() == 6);
    CHECK(localCommand[1] == "--defaults-extra-file=C:/tools/db.cnf");
    CHECK(localCommand[2] == "--batch");

    const auto ssh = ParseConfig(R"({ "sql": { "via": "ssh", "host": "user@vps", "database": "player", "defaults_file": "/home/m2/db.cnf" } })", ".");
    const auto sshCommand = SqlTransport(*ssh.sql, ".").Command();
    CHECK(sshCommand.back() == "mariadb '--defaults-extra-file=/home/m2/db.cnf' '--batch' '--skip-column-names' '--default-character-set=latin1' 'player'");
}

TEST_CASE("host is an ssh setting; local mode refuses it instead of silently connecting to localhost")
{
    CHECK_THROWS_WITH(ParseConfig(R"({ "sql": { "via": "local", "host": "10.0.0.5", "database": "player" } })", "."), doctest::Contains("defaults_file"));
}

TEST_CASE("A client in a folder outside the ANSI code page starts, and its path stays UTF-8")
{
    const auto dir = std::filesystem::temp_directory_path() / eterproto::app::PathFromUtf8("eterproto_\xC5\x9E\xC3\xBCkr\xC3\xBC");
    std::filesystem::create_directories(dir);
    const auto exe = dir / "client.exe";
    std::filesystem::copy_file(ETERPROTO_EXE, exe, std::filesystem::copy_options::overwrite_existing);
    const auto exeText = eterproto::app::PathToUtf8(exe.generic_u8string());

    const auto config = ParseConfig(R"({ "sql": { "via": "local", "cli": ")" + exeText + R"(", "database": "player" } })", ".");
    const auto command = SqlTransport(*config.sql, ".").Command();
    CHECK(command[0] == exeText);
    CHECK(RunProcess({ command[0] }, {}).exitCode == 0);
    std::filesystem::remove_all(dir);
}

TEST_CASE("BatchMode=yes comes before ssh_options, so a user option cannot turn password prompts back on")
{
    const auto config = ParseConfig(R"({ "sql": { "via": "ssh", "host": "user@vps", "database": "player", "ssh_options": ["-o", "BatchMode=no", "-p", "2222"] } })", ".");
    const auto command = SqlTransport(*config.sql, ".").Command();
    REQUIRE(command.size() >= 4);
    CHECK(command[1] == "-o");
    CHECK(command[2] == "BatchMode=yes");
    CHECK(command[3] == "-o");
    CHECK(command[4] == "BatchMode=no");
}

TEST_CASE("table_postfix and locale_column must be plain SQL identifiers")
{
    CHECK_THROWS_WITH(ParseConfig(R"({ "sql": { "via": "ssh", "host": "h", "database": "d", "table_postfix": "_en; DROP TABLE x" } })", "."), doctest::Contains("table_postfix"));
    CHECK_THROWS_WITH(ParseConfig(R"({ "sql": { "via": "ssh", "host": "h", "database": "d", "locale_column": "name`x" } })", "."), doctest::Contains("locale_column"));
    CHECK_NOTHROW(ParseConfig(R"({ "sql": { "via": "ssh", "host": "h", "database": "d", "table_postfix": "" } })", "."));
}
