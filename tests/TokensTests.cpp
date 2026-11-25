#include <doctest/doctest.h>
#include <eterproto/Context.h>
#include <eterproto/Tokens.h>

using namespace std::string_view_literals;

namespace {

const eterproto::TokenTable kTypes({ "ITEM_NONE", "ITEM_WEAPON", "ITEM_ARMOR" });
const eterproto::SubTypeTable kSubTypes(&kTypes, { { 1, eterproto::TokenTable({ "WEAPON_SWORD", "WEAPON_DAGGER" }) } });
const eterproto::TokenTable kAnti({ "ANTI_FEMALE", "ANTI_MALE", "ANTI_MUSA" }, true);
const eterproto::TokenTable kWide({ "F0", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "F13", "F14", "F15",
    "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24", "F25", "F26", "F27", "F28", "F29", "F30", "F31" }, true);
const eterproto::TokenTable kSizes({ "SMALL", "MEDIUM", "BIG" });
const eterproto::TokenStyle kItem{ "NONE", " | ", 0 };
const eterproto::TokenStyle kMob{ "", ",", 0 };
const eterproto::TokenStyle kSize{ "", ",", 1 };

}

TEST_CASE("TokenTable finds names and keeps order")
{
    CHECK(kTypes.Size() == 3);
    CHECK(kTypes.Find("ITEM_ARMOR") == 2u);
    CHECK_FALSE(kTypes.Find("ITEM_ARMO"));
    CHECK(kTypes.Name(1) == "ITEM_WEAPON");
    CHECK(kAnti.IsFlags());
    CHECK_FALSE(kTypes.IsFlags());
}

TEST_CASE("ParseEnum reads tokens, numbers and the none sentinel")
{
    CHECK(eterproto::ParseEnum(kTypes, "ITEM_WEAPON", kItem) == 1);
    CHECK(eterproto::ParseEnum(kTypes, " ITEM_ARMOR ", kItem) == 2);
    CHECK(eterproto::ParseEnum(kTypes, "7", kItem) == 7);
    CHECK(eterproto::ParseEnum(kTypes, "NONE", kItem) == -1);
    CHECK(eterproto::ParseEnum(kTypes, "", kMob) == -1);
    CHECK_FALSE(eterproto::ParseEnum(kTypes, "", kItem));
    CHECK_FALSE(eterproto::ParseEnum(kTypes, "ITEM_WEPON", kItem));
}

TEST_CASE("Base-1 enums map empty to zero and tokens from one")
{
    CHECK(eterproto::ParseEnum(kSizes, "", kSize) == 0);
    CHECK(eterproto::ParseEnum(kSizes, "SMALL", kSize) == 1);
    CHECK(eterproto::ParseEnum(kSizes, "BIG", kSize) == 3);

    std::string out;
    eterproto::FormatEnum(out, kSizes, 2, kSize);
    CHECK(out == "MEDIUM");
    out.clear();
    eterproto::FormatEnum(out, kSizes, 0, kSize);
    CHECK(out.empty());
}

TEST_CASE("FormatEnum mirrors legacy none and numeric fallback")
{
    std::string out;
    eterproto::FormatEnum(out, kTypes, 1, kItem);
    CHECK(out == "ITEM_WEAPON");
    out.clear();
    eterproto::FormatEnum(out, kTypes, 255, kItem);
    CHECK(out == "NONE");
    out.clear();
    eterproto::FormatEnum(out, kTypes, -1, kItem);
    CHECK(out == "NONE");
    out.clear();
    eterproto::FormatEnum(out, kTypes, 255, kMob);
    CHECK(out.empty());
    out.clear();
    eterproto::FormatEnum(out, kTypes, 9, kItem);
    CHECK(out == "9");
}

TEST_CASE("ParseFlags handles spacing, numbers, NONE and typos")
{
    CHECK(eterproto::ParseFlags(kAnti, "ANTI_FEMALE | ANTI_MUSA", '|').bits == 0b101);
    CHECK(eterproto::ParseFlags(kAnti, " ANTI_MALE|ANTI_MUSA ", '|').bits == 0b110);
    CHECK(eterproto::ParseFlags(kAnti, "NONE", '|').bits == 0);
    CHECK(eterproto::ParseFlags(kAnti, "ANTI_MALE | NONE", '|').bits == 0b10);
    CHECK(eterproto::ParseFlags(kAnti, "", '|').bits == 0);
    CHECK(eterproto::ParseFlags(kAnti, "6", '|').bits == 6);
    CHECK(eterproto::ParseFlags(kAnti, "-1", '|').bits == 0xFFFFFFFFu);
    CHECK(eterproto::ParseFlags(kAnti, "ANTI_FEMALE,ANTI_MALE", ',').bits == 0b11);

    const auto typo = eterproto::ParseFlags(kAnti, "ANTI_MALE|ANTI_SEL", '|');
    CHECK(typo.bits == 0b10);
    REQUIRE(typo.unknown.size() == 1);
    CHECK(typo.unknown[0] == "ANTI_SEL"sv);
}

TEST_CASE("Flags at bit 24 and above stay exact")
{
    const auto parsed = eterproto::ParseFlags(kWide, "F0|F23|F24|F31", '|');
    CHECK(parsed.bits == ((1ull << 0) | (1ull << 23) | (1ull << 24) | (1ull << 31)));
}

TEST_CASE("FormatFlags joins with the style and falls back to a number")
{
    std::string out;
    eterproto::FormatFlags(out, kAnti, 0b101, kItem);
    CHECK(out == "ANTI_FEMALE | ANTI_MUSA");
    out.clear();
    eterproto::FormatFlags(out, kAnti, 0, kItem);
    CHECK(out == "NONE");
    out.clear();
    eterproto::FormatFlags(out, kAnti, 0, kMob);
    CHECK(out.empty());
    out.clear();
    eterproto::FormatFlags(out, kAnti, 0b11, kMob);
    CHECK(out == "ANTI_FEMALE,ANTI_MALE");
    out.clear();
    eterproto::FormatFlags(out, kAnti, 0b1001, kItem);
    CHECK(out == "9");
}

namespace {

eterproto::TokenTable NumberedFlags(std::size_t count)
{
    std::vector<std::string> names;
    for (std::size_t i = 0; i < count; ++i)
        names.push_back("B" + std::to_string(i));
    return eterproto::TokenTable(std::move(names), true);
}

}

TEST_CASE("Flag bits 31, 32 and 63 round trip as text")
{
    const auto table = NumberedFlags(64);
    for (const auto bits : { 1ull << 31, 1ull << 32, 1ull << 63, (1ull << 31) | (1ull << 32) | (1ull << 63) })
    {
        CAPTURE(bits);
        std::string out;
        eterproto::FormatFlags(out, table, bits, kMob);
        CHECK(out.find_first_of("0123456789") == 1); // names only, "B31,..."
        CHECK(eterproto::ParseFlags(table, out, ',').bits == bits);
    }
}

TEST_CASE("Unknown high flag bits print and parse as unsigned")
{
    const auto table = NumberedFlags(33);
    std::string out;
    eterproto::FormatFlags(out, table, (1ull << 63) | 1, kMob);
    CHECK(out == "9223372036854775809");
    CHECK(eterproto::ParseFlags(table, out, ',').bits == ((1ull << 63) | 1));

    out.clear();
    eterproto::FormatFlags(out, table, ~0ull, kMob);
    CHECK(out == "18446744073709551615");
    CHECK(eterproto::ParseFlags(table, out, ',').bits == ~0ull);
}

TEST_CASE("Negative numeric flags keep the 32-bit meaning")
{
    CHECK(eterproto::ParseFlags(NumberedFlags(64), "-1", ',').bits == 0xFFFFFFFFull);
}

TEST_CASE("Subtypes resolve through the parent value")
{
    CHECK(eterproto::ParseSubType(kSubTypes, 1, "WEAPON_DAGGER") == 1);
    CHECK(eterproto::ParseSubType(kSubTypes, 0, "0") == 0);
    CHECK(eterproto::ParseSubType(kSubTypes, 2, "3") == 3);
    CHECK_FALSE(eterproto::ParseSubType(kSubTypes, 2, "WEAPON_DAGGER"));
    CHECK_FALSE(eterproto::ParseSubType(kSubTypes, 1, "WEAPON_AXE"));

    std::string out;
    eterproto::FormatSubType(out, kSubTypes, 1, 1, false);
    CHECK(out == "WEAPON_DAGGER");
    out.clear();
    eterproto::FormatSubType(out, kSubTypes, 2, 3, false);
    CHECK(out == "3");
    out.clear();
    eterproto::FormatSubType(out, kSubTypes, 1, 255, true);
    CHECK(out == "0");
    out.clear();
    eterproto::FormatSubType(out, kSubTypes, 1, 9, false);
    CHECK(out == "9");
}

TEST_CASE("Context stops in strict mode and records in lenient mode")
{
    eterproto::Context strict;
    strict.row = 4;
    strict.column = "ANTI";
    strict.Fail("X", "unknown flag");
    REQUIRE(strict.Stopped());
    CHECK(eterproto::Describe(strict.StopIssue(), "f.txt") == "f.txt:4 ANTI: unknown flag \"X\"");
    strict.Fail("Y", "later");
    CHECK(strict.StopIssue().token == "X");

    eterproto::Context lenient(true);
    lenient.Fail("X", "unknown flag");
    lenient.Warn("Y", "header differs");
    CHECK_FALSE(lenient.Stopped());
    REQUIRE(lenient.Issues().size() == 2);
    CHECK_FALSE(lenient.Issues()[0].warning);
    CHECK(lenient.Issues()[1].warning);
    lenient.Fail("Z", "fatal", true);
    REQUIRE(lenient.Stopped());
    CHECK(lenient.StopIssue().token == "Z");

    const eterproto::ParseError error(strict.StopIssue());
    CHECK(std::string(error.what()) == "row 4 ANTI: unknown flag \"X\"");
}
