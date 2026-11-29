#include <doctest/doctest.h>

#include "ClipboardTsv.h"

#include <string>
#include <vector>

using eterproto::app::ParseTsvClip;
using eterproto::app::TsvClipLine;

using Lines = std::vector<std::vector<std::string>>;

TEST_CASE("Clipboard TSV: plain cells, line endings, a final line break")
{
    CHECK(ParseTsvClip("10\tSword+0\tITEM_WEAPON\r\n11\tSword+1\tITEM_WEAPON\r\n") ==
          Lines{ { "10", "Sword+0", "ITEM_WEAPON" }, { "11", "Sword+1", "ITEM_WEAPON" } });
    CHECK(ParseTsvClip("a\tb\nc\td") == Lines{ { "a", "b" }, { "c", "d" } });
    CHECK(ParseTsvClip("one") == Lines{ { "one" } });
    CHECK(ParseTsvClip("a\t\tc\n") == Lines{ { "a", "", "c" } });
    CHECK(ParseTsvClip("").empty());
    CHECK(ParseTsvClip("\n") == Lines{ { "" } });
}

TEST_CASE("Clipboard TSV: quoted cells hold tabs, line breaks and quotes, and round-trip")
{
    const std::vector<std::string> cells{ "plain", "has\ttab", "two\r\nlines", "say \"hi\"", "", "ANTI_DROP | ANTI_SELL" };
    const auto line = TsvClipLine(cells);
    CHECK(line == "plain\t\"has\ttab\"\t\"two\r\nlines\"\t\"say \"\"hi\"\"\"\t\tANTI_DROP | ANTI_SELL");
    CHECK(ParseTsvClip(line + "\r\n") == Lines{ cells });
    // A quote inside an unquoted cell is just a character.
    CHECK(ParseTsvClip("5\"x\tb") == Lines{ { "5\"x", "b" } });
}
