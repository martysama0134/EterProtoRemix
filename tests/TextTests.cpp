#include <doctest/doctest.h>
#include <eterproto/Text.h>

using eterproto::AppendInteger;
using eterproto::AppendReal;
using eterproto::AppendSqlHex;
using eterproto::ParseInteger;
using eterproto::ParseLeadingInteger;
using eterproto::ParseReal;
using eterproto::Trim;

TEST_CASE("Trim strips ascii whitespace on both ends")
{
    CHECK(Trim("  a b \t\r\n") == "a b");
    CHECK(Trim(" \t ").empty());
    CHECK(Trim("").empty());
}

TEST_CASE("ParseInteger accepts a whole signed decimal only")
{
    CHECK(ParseInteger("42") == 42);
    CHECK(ParseInteger(" -7 ") == -7);
    CHECK(ParseInteger("+3") == 3);
    CHECK(ParseInteger("4294967295") == 4294967295LL);
    CHECK_FALSE(ParseInteger(""));
    CHECK_FALSE(ParseInteger("12abc"));
    CHECK_FALSE(ParseInteger("ITEM_NONE"));
    CHECK_FALSE(ParseInteger("1-2"));
}

TEST_CASE("ParseLeadingInteger mirrors atoll for lenient reads")
{
    CHECK(ParseLeadingInteger("12abc") == 12);
    CHECK(ParseLeadingInteger("abc") == 0);
}

TEST_CASE("Real numbers parse strictly and print with at least one decimal")
{
    CHECK(ParseReal("1.4") == doctest::Approx(1.4));
    CHECK_FALSE(ParseReal("1.4x"));
    CHECK_FALSE(ParseReal(""));

    std::string out;
    AppendReal(out, 1.0f);
    CHECK(out == "1.0");
    out.clear();
    AppendReal(out, 1.4f);
    CHECK(out == "1.4");
    out.clear();
    AppendReal(out, 1.25f);
    CHECK(out == "1.25");
}

TEST_CASE("AppendInteger and AppendSqlHex")
{
    std::string out;
    AppendInteger(out, -12);
    CHECK(out == "-12");

    out.clear();
    AppendSqlHex(out, std::string_view("\xB0\xA1" "A", 3));
    CHECK(out == "X'B0A141'");
}
