#include <doctest/doctest.h>
#include <eterproto/NamesFile.h>
#include <eterproto/Tsv.h>

#include <filesystem>
#include <string>

using namespace std::string_view_literals;

TEST_CASE("Rows split on tabs and skip blank and comment lines")
{
    const auto table = eterproto::TsvTable::Parse("A\tB\tC\r\n\r\n# comment\r\n1\t2\t3\n");
    REQUIRE(table.RowCount() == 2);
    CHECK(table.Row(0).size() == 3);
    CHECK(table.Row(1)[2] == "3"sv);
}

TEST_CASE("Line trimming removes trailing empty cells like the legacy reader")
{
    const auto table = eterproto::TsvTable::Parse("1\tname\t\t\n");
    REQUIRE(table.RowCount() == 1);
    CHECK(table.Row(0).size() == 2);
}

TEST_CASE("Inner empty cells are kept")
{
    const auto table = eterproto::TsvTable::Parse("101\tdog\tPAWN\t\t\t0\n");
    REQUIRE(table.RowCount() == 1);
    REQUIRE(table.Row(0).size() == 6);
    CHECK(table.Row(0)[3].empty());
    CHECK(table.Row(0)[5] == "0"sv);
}

TEST_CASE("Quotes group text, double quotes escape, open quotes span lines")
{
    const auto table = eterproto::TsvTable::Parse("1\t\"a\tb\"\t\"say \"\"hi\"\"\"\n2\t\"line one\nline two\"\t3\n");
    REQUIRE(table.RowCount() == 2);
    CHECK(table.Row(0)[1] == "a\tb"sv);
    CHECK(table.Row(0)[2] == "say \"hi\""sv);
    CHECK(table.Row(1)[1] == "line one\r\nline two"sv);
    CHECK(table.Row(1)[2] == "3"sv);
}

TEST_CASE("High bytes pass through untouched")
{
    const auto table = eterproto::TsvTable::Parse("1\t\xB0\xA1\xB3\xAA\n");
    CHECK(table.Row(0)[1] == "\xB0\xA1\xB3\xAA"sv);
}

TEST_CASE("Moving a table keeps its cells valid")
{
    auto table = eterproto::TsvTable::Parse("a\tb\n");
    const auto moved = std::move(table);
    CHECK(moved.Row(0)[1] == "b"sv);
}

TEST_CASE("Names file maps vnum to locale name, last one wins")
{
    const auto table = eterproto::TsvTable::Parse("VNUM\tLOCALE_NAME\n101\tDog\n102\n101\tHound\n");
    const auto names = eterproto::ReadNames(table);
    CHECK(names.size() == 2);
    CHECK(names.at(101) == "Hound");
    CHECK(names.at(102).empty()); // a vnum with no name is an empty name, not a missing one
}

TEST_CASE("Files round trip in binary mode")
{
    const auto path = std::filesystem::temp_directory_path() / "eterproto_tsv_test.txt";
    REQUIRE(eterproto::WriteFile(path, "a\tb\r\n"));
    const auto loaded = eterproto::TsvTable::Load(path);
    REQUIRE(loaded);
    CHECK(loaded->Row(0)[1] == "b"sv);
    std::filesystem::remove(path);
    CHECK_FALSE(eterproto::TsvTable::Load(path));
}
