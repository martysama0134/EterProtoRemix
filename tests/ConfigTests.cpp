#include <doctest/doctest.h>

#include "Config.h"

#include <eterproto/File.h>

#include <filesystem>
#include <random>
#include <vector>

using eterproto::app::ConfigError;
using eterproto::app::ConfigLayers;
using eterproto::app::LoadLayeredConfig;

namespace {

class Dirs
{
public:
    Dirs()
    {
        std::random_device random;
        root_ = std::filesystem::temp_directory_path() / ("eterproto_config_" + std::to_string(random()));
        for (const auto* const name : { "user", "exe", "cwd", "in", "other" })
            std::filesystem::create_directories(root_ / name);
    }
    ~Dirs() { std::filesystem::remove_all(root_); }
    std::filesystem::path operator/(const char* name) const { return root_ / name; }

    void Put(const char* dir, std::string_view json) const { REQUIRE(eterproto::WriteFile(root_ / dir / "eterproto.json", json)); }

    std::vector<std::filesystem::path> Layers(std::optional<std::filesystem::path> explicitConfig = std::nullopt) const
    {
        return ConfigLayers(root_ / "user", root_ / "exe", root_ / "cwd", root_ / "in", explicitConfig);
    }

private:
    std::filesystem::path root_;
};

}

TEST_CASE("Config layers run from the user profile to --config")
{
    const Dirs dirs;
    const auto layers = dirs.Layers(dirs / "other" / "x.json");
    REQUIRE(layers.size() == 5);
    CHECK(layers[0] == dirs / "user" / "eterproto.json");
    CHECK(layers[1] == dirs / "exe" / "eterproto.json");
    CHECK(layers[2] == dirs / "cwd" / "eterproto.json");
    CHECK(layers[3] == dirs / "in" / "eterproto.json");
    CHECK(layers[4] == dirs / "other" / "x.json");
    // --in in the working folder is one layer, not two.
    CHECK(ConfigLayers(dirs / "user", dirs / "exe", dirs / "cwd", dirs / "cwd", std::nullopt).size() == 3);
}

TEST_CASE("Layers override field by field and list the files they read")
{
    const Dirs dirs;
    dirs.Put("user", R"({"codepage": 1250})");
    dirs.Put("in", R"({"schema": "r207"})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    CHECK(config.codepage == 1250);
    CHECK(config.schemaRef == "r207");
    CHECK(config.schemaBase == dirs / "in");
    REQUIRE(config.sources.size() == 2);
    CHECK(config.sources[0] == dirs / "in" / "eterproto.json"); // highest first
    CHECK(config.sources[1] == dirs / "user" / "eterproto.json");
}

TEST_CASE("cwd and --in are both layers when they differ")
{
    const Dirs dirs;
    dirs.Put("cwd", R"({"schema": "r156", "codepage": 1251})");
    dirs.Put("in", R"({"codepage": 1254})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    CHECK(config.schemaRef == "r156");
    CHECK(config.schemaBase == dirs / "cwd");
    CHECK(config.codepage == 1254);
}

TEST_CASE("sql merges key by key and validates once")
{
    const Dirs dirs;
    dirs.Put("exe", R"({"sql": {"database": "player", "table_postfix": "_en"}})");
    dirs.Put("in", R"({"sql": {"via": "ssh", "host": "m2@vps"}})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    REQUIRE(config.sql);
    CHECK(config.sql->database == "player");
    CHECK(config.sql->tablePostfix == "_en");
    CHECK(config.sql->via == "ssh");
    CHECK(config.sql->host == "m2@vps");
}

TEST_CASE("false overrides true, and null clears an inherited value")
{
    const Dirs dirs;
    dirs.Put("user", R"({"sql": {"via": "ssh", "host": "h", "database": "d", "sets_by_name": true}, "codepage": 1250})");
    dirs.Put("in", R"({"sql": {"sets_by_name": false}, "codepage": null})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    CHECK_FALSE(config.sql->setsByName);
    CHECK(config.codepage == 1252);

    dirs.Put("in", R"({"sql": null})");
    CHECK_FALSE(LoadLayeredConfig(dirs.Layers()).sql);
}

TEST_CASE("A malformed layer is an error naming its file")
{
    const Dirs dirs;
    dirs.Put("user", "{ not json");
    const auto file = eterproto::PathToUtf8(dirs / "user" / "eterproto.json");
    CHECK_THROWS_WITH_AS(LoadLayeredConfig(dirs.Layers()), doctest::Contains(file.c_str()), ConfigError);
    dirs.Put("user", R"({"shema": "x"})");
    CHECK_THROWS_WITH_AS(LoadLayeredConfig(dirs.Layers()), doctest::Contains("unknown key \"shema\""), ConfigError);
}

TEST_CASE("A UTF-8 BOM in a layer is fine")
{
    const Dirs dirs;
    dirs.Put("user", "\xEF\xBB\xBF{\"codepage\": 1253}");
    CHECK(LoadLayeredConfig(dirs.Layers()).codepage == 1253);
}

TEST_CASE("A path schema resolves against the file that set it")
{
    const Dirs dirs;
    dirs.Put("exe", R"({"schema": "schemas/custom.json"})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    CHECK(config.schemaRef == "schemas/custom.json");
    CHECK(config.schemaBase == dirs / "exe");
    CHECK(config.schema == dirs / "exe" / "schemas" / "custom.json");
}

TEST_CASE("defaults_file is made absolute only for a local client")
{
    const Dirs dirs;
    dirs.Put("exe", R"({"sql": {"database": "d", "defaults_file": "db.cnf"}})");
    dirs.Put("in", R"({"sql": {"via": "local"}})");
    CHECK(LoadLayeredConfig(dirs.Layers()).sql->defaultsFile == eterproto::PathToUtf8(dirs / "exe" / "db.cnf"));

    dirs.Put("in", R"({"sql": {"via": "ssh", "host": "h"}})");
    CHECK(LoadLayeredConfig(dirs.Layers()).sql->defaultsFile == "db.cnf");

    dirs.Put("in", R"({"sql": {"via": "local", "defaults_file": "C:/abs/db.cnf"}})");
    CHECK(LoadLayeredConfig(dirs.Layers()).sql->defaultsFile == "C:/abs/db.cnf");
}

TEST_CASE("Write overrides are kept per profile")
{
    const Dirs dirs;
    dirs.Put("user", R"({"write": {"r207": {"mob": {"struct": "r284"}}}})");
    dirs.Put("in", R"({"write": {"r207": {"item": {"compress": "lzo"}}, "r156": {"item": {"struct": "r158"}}}})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    CHECK(config.write.at("r207").at("mob").structName == "r284");
    CHECK(config.write.at("r207").at("item").compress == "lzo");
    CHECK(config.write.at("r207").at("item").structName.empty());
    CHECK(config.write.at("r156").at("item").structName == "r158");

    dirs.Put("in", R"({"write": {"r207": {"item": {"compress": "zip"}}}})");
    CHECK_THROWS_WITH_AS(LoadLayeredConfig(dirs.Layers()), doctest::Contains("\"lzo\" or \"snappy\""), ConfigError);
}

TEST_CASE("codepage accepts the locale country codes")
{
    const std::pair<const char*, unsigned> countries[] = { { "ae", 1256 }, { "br", 1252 }, { "cz", 1250 }, { "de", 1252 }, { "dk", 1252 },
        { "en", 1252 }, { "es", 1252 }, { "fr", 1252 }, { "gr", 1253 }, { "hu", 1250 }, { "it", 1252 }, { "nl", 1252 },
        { "pl", 1250 }, { "pt", 1252 }, { "ro", 1250 }, { "ru", 1251 }, { "tr", 1254 } };
    for (const auto& [country, codepage] : countries)
    {
        CAPTURE(country);
        const auto config = eterproto::app::ParseConfig(std::string(R"({"codepage": ")") + country + "\"}", ".");
        CHECK(config.codepage == codepage);
        CHECK(config.country == country);
        CHECK(config.foldRomanian == (std::string_view(country) == "ro"));
    }
    CHECK(eterproto::app::ParseConfig(R"({"codepage": "DE"})", ".").codepage == 1252);
    CHECK_THROWS_WITH_AS(eterproto::app::ParseConfig(R"({"codepage": "xx"})", "."), doctest::Contains("ae, br, cn, cz, de"), ConfigError);
}

TEST_CASE("The default --in . is the same layer as the working folder")
{
    const Dirs dirs;
    const auto layers = ConfigLayers(dirs / "user", dirs / "exe", std::filesystem::current_path(), ".", std::nullopt);
    CHECK(layers.size() == 3);
}

TEST_CASE("A null with nothing to clear is ignored")
{
    const Dirs dirs;
    dirs.Put("in", R"({"write": {"r207": {"item": null}}, "codepage": null})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    CHECK(config.codepage == 1252);
    CHECK((config.write.count("r207") == 0 || config.write.at("r207").empty()));
}

TEST_CASE("countries: true, a list or false")
{
    using eterproto::app::ParseConfig;
    const auto on = ParseConfig(R"({"countries": true})", ".");
    REQUIRE(on.countries);
    CHECK(on.countries->on);
    CHECK(on.countries->list.empty());
    const auto list = ParseConfig(R"({"countries": ["de", "IT"]})", ".");
    REQUIRE(list.countries);
    CHECK(list.countries->on);
    CHECK(list.countries->list == std::vector<std::string>{ "de", "it" });
    const auto off = ParseConfig(R"({"countries": false})", ".");
    REQUIRE(off.countries);
    CHECK_FALSE(off.countries->on);
    CHECK_FALSE(ParseConfig("{}", ".").countries);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries": []})", "."), doctest::Contains("\"countries\""), ConfigError);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries": 3})", "."), doctest::Contains("\"countries\""), ConfigError);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries": ["de", "de"]})", "."), doctest::Contains("\"countries\""), ConfigError);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries": ["../x"]})", "."), doctest::Contains("\"countries\""), ConfigError);
}

TEST_CASE("countries_out is relative to the file that set it; null clears it")
{
    const Dirs dirs;
    dirs.Put("user", R"({"countries_out": "client/mypack/locale"})");
    dirs.Put("in", R"({"codepage": "de"})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    REQUIRE(config.countriesOut);
    CHECK(*config.countriesOut == dirs / "user" / "client" / "mypack" / "locale");

    dirs.Put("in", R"({"countries_out": null})");
    CHECK_FALSE(LoadLayeredConfig(dirs.Layers()).countriesOut);

    using eterproto::app::ParseConfig;
    CHECK(*ParseConfig(R"({"countries_out": "out"})", "base").countriesOut == std::filesystem::path("base") / "out");
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries_out": 3})", "."), doctest::Contains("\"countries_out\""), ConfigError);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries_out": ""})", "."), doctest::Contains("\"countries_out\""), ConfigError);
}

TEST_CASE("countries keeps the file that set it; null clears it")
{
    const Dirs dirs;
    dirs.Put("user", R"({"countries": true})");
    dirs.Put("in", R"({"codepage": "de"})");
    const auto config = LoadLayeredConfig(dirs.Layers());
    REQUIRE(config.countries);
    CHECK(config.countries->on);
    CHECK(config.countriesSource == dirs / "user" / "eterproto.json");

    dirs.Put("in", R"({"countries": null})");
    CHECK_FALSE(LoadLayeredConfig(dirs.Layers()).countries);
}

TEST_CASE("Country code pages: br is known, unknown codes are nullopt")
{
    CHECK(eterproto::app::FindCountryCodepage("br") == 1252u);
    CHECK(eterproto::app::FindCountryCodepage("RU") == 1251u);
    CHECK(eterproto::app::FindCountryCodepage("kr") == 949u);         // the locale table has it now
    CHECK(eterproto::app::FindCountryCodepage("hongkong") == 950u);   // full names too
    CHECK_FALSE(eterproto::app::FindCountryCodepage("xyz"));
    CHECK(eterproto::app::IsKnownCountry("tr"));
    CHECK(eterproto::app::IsKnownCountry("germany"));
    CHECK_FALSE(eterproto::app::IsKnownCountry("_out"));
}

TEST_CASE("codepage accepts a full locale name; romania folds like ro")
{
    using eterproto::app::ParseConfig;
    CHECK(ParseConfig(R"({"codepage": "russia"})", ".").codepage == 1251u);
    CHECK(ParseConfig(R"({"codepage": "romania"})", ".").foldRomanian);
}

TEST_CASE("countries_base names the default language; en when absent")
{
    using eterproto::app::ParseConfig;
    CHECK(ParseConfig("{}", ".").CountriesBase() == "en");
    CHECK(ParseConfig(R"({"countries_base": "DE"})", ".").CountriesBase() == "de");
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries_base": 3})", "."), doctest::Contains("\"countries_base\""), ConfigError);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries_base": "../x"})", "."), doctest::Contains("\"countries_base\""), ConfigError);
    CHECK_THROWS_WITH_AS(ParseConfig(R"({"countries_base": "a\\b"})", "."), doctest::Contains("\"countries_base\""), ConfigError);
}

TEST_CASE("country_names names the names file of each country folder, per proto")
{
    using eterproto::app::ParseConfig;
    CHECK(ParseConfig("{}", ".").countryNames.empty());
    const auto config = ParseConfig(R"({"country_names": {"item": "{cc}/item_names_orig.txt", "mob": "mob_names_orig.txt", "_note": 1}})", ".");
    CHECK(config.countryNames == std::map<std::string, std::string>{ { "item", "item_names_orig.txt" }, { "mob", "mob_names_orig.txt" } });
    for (const auto* const bad : { R"({"country_names": "x.txt"})", R"({"country_names": {"item": 3}})", R"({"country_names": {"item": "sub/x.txt"}})",
             R"({"country_names": {"item": ""}})", R"({"country_names": {"item": ".."}})" })
    {
        CAPTURE(bad);
        CHECK_THROWS_WITH_AS(ParseConfig(bad, "."), doctest::Contains("\"country_names\""), ConfigError);
    }
}
