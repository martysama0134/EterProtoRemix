#include <doctest/doctest.h>

#include "Codepage.h"

#include <string>

using eterproto::app::Codepages;
using eterproto::app::DecodeToUtf8;
using eterproto::app::EncodeFromUtf8;

TEST_CASE("CP949 bytes decode to Hangul and back")
{
    CHECK(DecodeToUtf8("\xB0\xA1\xB3\xAA", 949) == "가나");
    CHECK(EncodeFromUtf8("가나", 949) == std::string("\xB0\xA1\xB3\xAA"));
}

TEST_CASE("Characters a code page lacks are refused, not replaced")
{
    CHECK_FALSE(EncodeFromUtf8("가", 1252).has_value());
    CHECK(EncodeFromUtf8("Schwert ä", 1252) == std::string("Schwert \xE4"));
    CHECK_FALSE(EncodeFromUtf8("ł", 1252).has_value());
    CHECK(EncodeFromUtf8("ł", 1250) == std::string("\xB3"));
    CHECK_FALSE(EncodeFromUtf8("\xFF", 65001).has_value());
}

TEST_CASE("ASCII is unchanged in every code page")
{
    for (const unsigned codepage : { 949u, 1250u, 1251u, 1252u, 1253u, 1254u, 1256u, 65001u })
    {
        CAPTURE(codepage);
        CHECK(DecodeToUtf8("Wolf_01", codepage) == "Wolf_01");
        CHECK(EncodeFromUtf8("Wolf_01", codepage) == std::string("Wolf_01"));
        CHECK(DecodeToUtf8("", codepage).empty());
        CHECK(EncodeFromUtf8("", codepage) == std::string());
    }
}

TEST_CASE("Codepages picks locale for locale_name only")
{
    const Codepages codepages{ 949, 1250 };
    CHECK(codepages.For(eterproto::Kind::LocaleName) == 1250);
    CHECK(codepages.For(eterproto::Kind::Text) == 949);
}

TEST_CASE("ro folds the comma-below letters into the 1250 cedilla letters")
{
    // ș ț Ș Ț (U+0219 U+021B U+0218 U+021A) -> ş ţ Ş Ţ = 0xBA 0xFE 0xAA 0xDE
    CHECK(EncodeFromUtf8("\xC8\x99\xC8\x9B\xC8\x98\xC8\x9A", 1250, true) == std::string("\xBA\xFE\xAA\xDE"));
    CHECK(EncodeFromUtf8("Pe\xC8\x99te", 1250, true) == std::string("Pe\xBAte"));
    CHECK_FALSE(EncodeFromUtf8("\xC8\x99", 1250).has_value());

    const Codepages ro{ 949, 1250, true };
    CHECK(ro.Encode("\xC8\x9B", eterproto::Kind::LocaleName) == std::string("\xFE"));
    CHECK_FALSE(ro.Encode("\xC8\x9B", eterproto::Kind::Text).has_value()); // NAME stays CP949
}
