#include <doctest/doctest.h>

#include <eterproto/NamesFile.h>

#include <cstdint>
#include <vector>

TEST_CASE("A names line with only a vnum is an explicit empty name")
{
    const auto table = eterproto::TsvTable::Parse("VNUM\tLOCALE_NAME\r\n3970\t\n3974\t\r\n100\tSchwert\r\n");
    const auto names = eterproto::ReadNames(table);
    REQUIRE(names.count(3970) == 1);
    CHECK(names.at(3970).empty());
    REQUIRE(names.count(3974) == 1);
    CHECK(names.at(3974).empty());
    CHECK(names.at(100) == "Schwert");
}

TEST_CASE("ReadNamesDetailed lists bad vnums and duplicates")
{
    const auto table = eterproto::TsvTable::Parse("VNUM\tLOCALE_NAME\r\nabc\tx\r\n-1\ty\r\n5\ta\r\n5\tb\r\n");
    const auto read = eterproto::ReadNamesDetailed(table);
    CHECK(read.badRows == std::vector<std::size_t>{ 2, 3 });
    CHECK(read.duplicates == std::vector<std::uint32_t>{ 5 });
    CHECK(read.names.at(5) == "b");
}
