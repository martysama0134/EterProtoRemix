#include <doctest/doctest.h>

#include "Locales.h"

#include <set>
#include <string>

using eterproto::app::FindLocale;
using eterproto::app::Locales;

TEST_CASE("A locale is found by its short code or any full name, in any case")
{
    REQUIRE(FindLocale("hk"));
    CHECK(FindLocale("hongkong") == FindLocale("hk"));
    CHECK(FindLocale("HongKong") == FindLocale("hk"));
    CHECK(FindLocale("hk")->codepage == 950u);
    CHECK(FindLocale("germany")->code == "de");
    CHECK(FindLocale("we_korea")->code == "kr");
    CHECK(FindLocale("newcibn")->code == "cn");
    CHECK(FindLocale("ugo")->code == "cn");
    CHECK(FindLocale("common")->code == "en");
    CHECK(FindLocale("uk")->code == "en");
    CHECK(FindLocale("singapore")->code == "sg");
    CHECK(FindLocale("netherland")->code == "nl");
    CHECK(FindLocale("xyz") == nullptr);
    CHECK(FindLocale("") == nullptr);
}

TEST_CASE("The locale table: code pages, the main languages, no name twice")
{
    CHECK(FindLocale("ae")->codepage == 1256u);
    CHECK(FindLocale("cz")->codepage == 1250u);
    CHECK(FindLocale("gr")->codepage == 1253u);
    CHECK(FindLocale("ru")->codepage == 1251u);
    CHECK(FindLocale("tr")->codepage == 1254u);
    CHECK(FindLocale("cn")->codepage == 936u);
    CHECK(FindLocale("jp")->codepage == 932u);
    CHECK(FindLocale("kr")->codepage == 949u);

    std::set<std::string> main;
    std::set<std::string> names;
    for (const auto& locale : Locales())
    {
        CHECK_FALSE(locale.language.empty());
        if (locale.main)
            main.insert(std::string(locale.code));
        CHECK(names.insert(std::string(locale.code)).second);
        for (const auto& name : locale.Names())
        {
            CAPTURE(name);
            CHECK(names.insert(std::string(name)).second);
        }
    }
    CHECK(main == std::set<std::string>{ "ae", "br", "cn", "cz", "de", "en", "es", "fr", "gr", "hu", "it", "pl", "pt", "ro", "tr" });
}
