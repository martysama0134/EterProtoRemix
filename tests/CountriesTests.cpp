#include <doctest/doctest.h>

#include "Commands.h"
#include "Countries.h"
#include "Config.h"
#include "MultiCountry.h"
#include "Profiles.h"
#include "Subprocess.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>

#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

using eterproto::app::CountryError;
using eterproto::app::CountryFiles;

namespace {

class TempDir
{
public:
    TempDir()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("eterproto_cc_" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() { std::filesystem::remove_all(path_); }
    const std::filesystem::path& Path() const { return path_; }

private:
    std::filesystem::path path_;
};

const eterproto::Schema& Standard()
{
    static const auto schema = eterproto::app::LoadProfileSchema("r156", {});
    return schema;
}

std::vector<const eterproto::Proto*> StandardProtos()
{
    std::vector<const eterproto::Proto*> protos;
    for (const auto& proto : Standard().Protos())
        protos.push_back(&proto);
    return protos;
}

// The shared txt of a small r156 workspace; Korean names are "K<vnum>". No names files.
void SeedStandard(const std::filesystem::path& dir, const std::vector<std::uint32_t>& itemVnums, const std::vector<std::uint32_t>& mobVnums)
{
    for (const auto& [name, vnums] : { std::pair{ "item", &itemVnums }, std::pair{ "mob", &mobVnums } })
    {
        const auto& proto = Standard().GetProto(name);
        std::vector<eterproto::Row> rows;
        for (const auto vnum : *vnums)
        {
            auto row = proto.MakeRow();
            row[proto.key].number = vnum;
            row[proto.localeFallback].text = "K" + std::to_string(vnum);
            rows.push_back(std::move(row));
        }
        eterproto::app::Report report;
        eterproto::app::SaveText(proto, rows, eterproto::app::Paths{ dir, &proto }, report);
        std::filesystem::remove(dir / proto.namesFile);
    }
}

void PutNames(const std::filesystem::path& file, std::string_view lines)
{
    std::filesystem::create_directories(file.parent_path());
    REQUIRE(eterproto::WriteFile(file, "VNUM\tLOCALE_NAME\r\n" + std::string(lines)));
}

eterproto::app::Options PackOptions()
{
    eterproto::app::Options options;
    options.command = eterproto::app::Command::Pack;
    options.from = eterproto::app::Format::Text;
    options.to = eterproto::app::Format::Bin;
    return options;
}

}

TEST_CASE("Country codes are lower-cased plain folder names")
{
    CHECK(eterproto::app::NormalizeCountry("DE") == "de");
    CHECK(eterproto::app::NormalizeCountry("kr") == "kr");
    for (const auto* const bad : { "", "..", "../x", "a/b", "a\\b", "c:" })
    {
        const std::string shown = bad;
        CAPTURE(shown);
        CHECK_THROWS_AS(eterproto::app::NormalizeCountry(bad), CountryError);
    }
}

TEST_CASE("Country lists split on commas, with no duplicates and not empty")
{
    CHECK(eterproto::app::ParseCountryList("de,IT") == std::vector<std::string>{ "de", "it" });
    CHECK_THROWS_WITH_AS(eterproto::app::ParseCountryList("de,de"), doctest::Contains("de"), CountryError);
    CHECK_THROWS_AS(eterproto::app::ParseCountryList(""), CountryError);
    CHECK_THROWS_AS(eterproto::app::ParseCountryList("de,"), CountryError);
}

TEST_CASE("Detection picks known country folders that hold a names file or a binary")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, { 101 });
    PutNames(dir.Path() / "de" / "item_names.txt", "100\tSchwert\r\n");
    PutNames(dir.Path() / "IT" / "mob_names.txt", "101\tLupo\r\n");
    PutNames(dir.Path() / "_out" / "item_names.txt", "");
    PutNames(dir.Path() / "xx" / "item_names.txt", "");
    std::filesystem::create_directories(dir.Path() / "fr");
    std::filesystem::create_directories(dir.Path() / "ru");
    REQUIRE(eterproto::WriteFile(dir.Path() / "ru" / "item_proto", "x"));

    const auto protos = StandardProtos();
    CHECK(eterproto::app::DetectCountries(dir.Path(), protos, CountryFiles::Names) == std::vector<std::string>{ "de", "it" });
    CHECK(eterproto::app::DetectCountries(dir.Path(), protos, CountryFiles::Binary) == std::vector<std::string>{ "ru" });
}

TEST_CASE("Country mode: flags first, then the config")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, { 101 });
    PutNames(dir.Path() / "de" / "item_names.txt", "100\tSchwert\r\n");
    PutNames(dir.Path() / "xx" / "item_names.txt", "100\tKr\r\n");
    const auto protos = StandardProtos();
    eterproto::app::AppConfig config;
    config.countries = eterproto::app::CountriesSetting{ true, {} };
    config.countriesSource = dir.Path() / "home" / "eterproto.json";

    auto options = PackOptions();
    CHECK(eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names).countries == std::vector<std::string>{ "de" });

    options.noCountries = true;
    CHECK(eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names).countries.empty());

    options = PackOptions();
    options.country = "de";
    const auto single = eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names);
    CHECK(single.single == "de");
    CHECK(single.countries.empty());

    options = PackOptions();
    options.countries = std::vector<std::string>{ "xx" };
    CHECK(eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names).countries == std::vector<std::string>{ "xx" });

    options.countries = std::vector<std::string>{ "zz" };
    CHECK_THROWS_WITH_AS(eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names), doctest::Contains("no folder"), CountryError);

    // A configured list names the file that set it.
    options = PackOptions();
    config.countries = eterproto::app::CountriesSetting{ true, { "zz" } };
    CHECK_THROWS_WITH_AS(eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names),
        doctest::Contains(eterproto::PathToUtf8(config.countriesSource).c_str()), CountryError);

    // Config applies to pack, unpack and check only.
    options.command = eterproto::app::Command::Convert;
    CHECK(eterproto::app::ResolveCountryMode(options, config, dir.Path(), protos, CountryFiles::Names).countries.empty());
}

TEST_CASE("Configured true with no country folders is a plain run with a note; the flag is an error")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, { 101 });
    const auto protos = StandardProtos();
    eterproto::app::AppConfig config;
    config.countries = eterproto::app::CountriesSetting{ true, {} };
    config.countriesSource = dir.Path() / "home" / "eterproto.json";

    const auto mode = eterproto::app::ResolveCountryMode(PackOptions(), config, dir.Path(), protos, CountryFiles::Names);
    CHECK(mode.countries.empty());
    CHECK(mode.note.find("turns country mode on but there are no country folders") != std::string::npos);
    CHECK(mode.note.find(eterproto::PathToUtf8(config.countriesSource)) != std::string::npos);

    auto options = PackOptions();
    options.countries = std::vector<std::string>{};
    CHECK_THROWS_WITH_AS(eterproto::app::ResolveCountryMode(options, {}, dir.Path(), protos, CountryFiles::Names),
        doctest::Contains("no country folders"), CountryError);
}

TEST_CASE("Names fall back from the country to the root names to the Korean name")
{
    const TempDir dir;
    SeedStandard(dir.Path(), {}, { 100, 101, 102, 3974 });
    PutNames(dir.Path() / "it" / "mob_names.txt", "100\tLupo\r\n3974\t\r\n");
    PutNames(dir.Path() / "mob_names.txt", "101\tWolf\r\n");
    const auto& mob = Standard().GetProto("mob");

    eterproto::Context ctx;
    eterproto::app::Report report;
    auto rows = eterproto::app::LoadText(mob, eterproto::app::Paths{ dir.Path(), &mob }, ctx, report);
    REQUIRE(rows.size() == 4);
    const auto layers = eterproto::app::LoadNameLayers(mob, dir.Path(), "it");
    REQUIRE(layers.country);
    REQUIRE(layers.root);
    const auto count = eterproto::app::ApplyNameLayers(mob, rows, layers);
    CHECK(rows[0][mob.locale].text == "Lupo");
    CHECK(rows[1][mob.locale].text == "Wolf");
    CHECK(rows[2][mob.locale].text == "K102");
    CHECK(rows[3][mob.locale].text.empty()); // explicit empty, though its Korean name is "K3974"
    CHECK(count.root == 1);
    CHECK(count.korean == 1);
    CHECK(count.vnums == std::vector<std::uint32_t>{ 101, 102 });

    const auto none = eterproto::app::LoadNameLayers(mob, dir.Path(), "de");
    CHECK_FALSE(none.country);
}

TEST_CASE("A names file that exists but cannot be read is an error")
{
    const TempDir dir;
    SeedStandard(dir.Path(), {}, { 100 });
    std::filesystem::create_directories(dir.Path() / "it" / "mob_names.txt");
    const auto& mob = Standard().GetProto("mob");
    CHECK_THROWS_WITH(eterproto::app::LoadNameLayers(mob, dir.Path(), "it"), doctest::Contains("cannot read"));
}

TEST_CASE("The GUI detects countries unless the config says otherwise")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, {});
    PutNames(dir.Path() / "de" / "item_names.txt", "100\tSchwert\r\n");
    PutNames(dir.Path() / "it" / "item_names.txt", "100\tSpada\r\n");
    const auto protos = StandardProtos();
    eterproto::app::AppConfig config;
    CHECK(eterproto::app::GuiCountries(config, dir.Path(), protos) == std::vector<std::string>{ "de", "it" });
    config.countries = eterproto::app::CountriesSetting{ false, {} };
    CHECK(eterproto::app::GuiCountries(config, dir.Path(), protos).empty());
    config.countries = eterproto::app::CountriesSetting{ true, {} };
    CHECK(eterproto::app::GuiCountries(config, dir.Path(), protos) == std::vector<std::string>{ "de", "it" });
    config.countries = eterproto::app::CountriesSetting{ true, { "it", "zz" } };
    std::vector<std::string> missing;
    CHECK(eterproto::app::GuiCountries(config, dir.Path(), protos, &missing) == std::vector<std::string>{ "it" });
    CHECK(missing == std::vector<std::string>{ "zz" });
}

TEST_CASE("A country's code page comes from its code, else the workspace one")
{
    CHECK(eterproto::app::CountryCodepage("ru", 1252) == 1251u);
    CHECK(eterproto::app::CountryCodepage("xx", 1250) == 1250u);
}

namespace {

// The cli with a private %USERPROFILE% (dir/home) and the r156 profile named, so no default-profile note.
eterproto::app::ProcessResult Cli(const std::filesystem::path& dir, std::vector<std::string> args, bool schema = true)
{
    std::filesystem::create_directories(dir / "home");
    args.insert(args.begin(), ETERPROTO_EXE);
    if (schema)
        args.insert(args.end(), { "--schema", "r156" });
    return eterproto::app::RunProcess(args, {}, { { "USERPROFILE", eterproto::PathToUtf8(dir / "home") } });
}

std::string Utf8(const std::filesystem::path& path)
{
    return eterproto::PathToUtf8(path);
}

// vnum -> locale name of a packed binary.
std::map<std::int64_t, std::string> PackedNames(const std::filesystem::path& dir, const char* protoName)
{
    const auto& proto = Standard().GetProto(protoName);
    eterproto::Context ctx;
    std::map<std::int64_t, std::string> names;
    for (const auto& row : eterproto::app::LoadBin(proto, eterproto::app::Paths{ dir, &proto }, ctx))
        names[row[proto.key].number] = row[proto.locale].text;
    return names;
}

// Items 100-102 and mobs 101, 3974; root names for item 101; de has everything, it only item 100.
void SeedCountries(const std::filesystem::path& dir)
{
    SeedStandard(dir, { 100, 101, 102 }, { 101, 3974 });
    PutNames(dir / "item_names.txt", "101\tRoot101\r\n");
    PutNames(dir / "de" / "item_names.txt", "100\tSchwert\r\n101\tD101\r\n102\tD102\r\n");
    PutNames(dir / "de" / "mob_names.txt", "101\tWolf\r\n3974\t\r\n");
    PutNames(dir / "it" / "item_names.txt", "100\tSpada\r\n");
}

}

TEST_CASE("pack all --countries packs every country with its names")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    const auto result = Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);

    const auto deItems = PackedNames(dir.Path() / "de", "item");
    CHECK(deItems == std::map<std::int64_t, std::string>{ { 100, "Schwert" }, { 101, "D101" }, { 102, "D102" } });
    const auto deMobs = PackedNames(dir.Path() / "de", "mob");
    CHECK(deMobs.at(101) == "Wolf");
    CHECK(deMobs.at(3974).empty()); // explicit empty beats "K3974"
    const auto itItems = PackedNames(dir.Path() / "it", "item");
    CHECK(itItems == std::map<std::int64_t, std::string>{ { 100, "Spada" }, { 101, "Root101" }, { 102, "K102" } });
    CHECK(PackedNames(dir.Path() / "it", "mob").at(3974) == "K3974");

    CHECK(result.out.find("warning: it: 2 items have no name in it/item_names.txt (1 from item_names.txt, 1 Korean)") != std::string::npos);
    CHECK(result.out.find("warning: it: 2 mobs have no name in it/mob_names.txt (0 from mob_names.txt, 2 Korean)") != std::string::npos);
    CHECK(result.out.find("warning: de:") == std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "item_proto")); // nothing single-folder
}

TEST_CASE("pack --countries de writes only de; --out gets a folder per country")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    const auto out = dir.Path() / "client" / "locale";
    const auto result = Cli(dir.Path(), { "pack", "all", "--countries", "de", "--in", Utf8(dir.Path()), "--out", Utf8(out) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(std::filesystem::exists(out / "de" / "item_proto"));
    CHECK(std::filesystem::exists(out / "de" / "mob_proto"));
    CHECK_FALSE(std::filesystem::exists(out / "it"));
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "de" / "item_proto"));
}

TEST_CASE("An unreadable names file packs nothing for any country")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    std::filesystem::create_directories(dir.Path() / "it" / "mob_names.txt");
    const auto result = Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()) });
    CHECK(result.exitCode == 3);
    CHECK(result.err.find("cannot read") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "de" / "item_proto"));
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "it" / "item_proto"));
}

TEST_CASE("A data error in one proto packs nothing")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    const auto& mob = Standard().GetProto("mob");
    auto text = *eterproto::ReadFile(dir.Path() / mob.txtFile);
    text.replace(text.find("\r\n") + 2, 3, "abc"); // the first row's vnum
    REQUIRE(eterproto::WriteFile(dir.Path() / mob.txtFile, text));
    const auto result = Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    CHECK(result.exitCode == 2);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "de" / "item_proto"));
    CHECK(result.out.find("nothing written") != std::string::npos);
}

TEST_CASE("Packing over an existing country binary keeps a backup")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    REQUIRE(eterproto::WriteFile(dir.Path() / "de" / "item_proto", "old client file"));
    const auto result = Cli(dir.Path(), { "pack", "item", "--countries", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    std::size_t backups = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir.Path() / "de"))
        if (entry.path().filename().string().starts_with("item_proto.bak-"))
        {
            ++backups;
            CHECK(eterproto::ReadFile(entry.path()) == "old client file");
        }
    CHECK(backups == 1);
    CHECK(result.out.find("backup item_proto.bak-") != std::string::npos);
}

TEST_CASE("Configured countries with no country folders packs the plain folder with a note")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, { 101 });
    std::filesystem::create_directories(dir.Path() / "home");
    REQUIRE(eterproto::WriteFile(dir.Path() / "home" / "eterproto.json", R"({"countries": true})"));
    const auto result = Cli(dir.Path(), { "pack", "all", "--in", Utf8(dir.Path()), "--out", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    CHECK(result.exitCode == 0);
    CHECK(result.err.find("turns country mode on but there are no country folders") != std::string::npos);
    CHECK(std::filesystem::exists(dir.Path() / "item_proto"));
}

TEST_CASE("countries_out sends pack --countries into a client's <pack>/locale/<country>; --out still wins")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    REQUIRE(eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"countries": true, "countries_out": "client/mypack/locale"})"));
    const auto result = Cli(dir.Path(), { "pack", "all", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    for (const auto* const country : { "de", "it" })
    {
        CAPTURE(country);
        CHECK(std::filesystem::exists(dir.Path() / "client" / "mypack" / "locale" / country / "item_proto"));
        CHECK_FALSE(std::filesystem::exists(dir.Path() / country / "item_proto"));
    }

    const auto other = dir.Path() / "other";
    REQUIRE(Cli(dir.Path(), { "pack", "all", "--in", Utf8(dir.Path()), "--out", Utf8(other) }).exitCode == 0);
    CHECK(std::filesystem::exists(other / "de" / "item_proto"));
}

TEST_CASE("unpack --countries on a client's pack folder reads the countries in its locale subfolder")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    const auto pack = dir.Path() / "client" / "mypack";
    REQUIRE(Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()), "--out", Utf8(pack / "locale") }).exitCode == 0);

    const auto work = dir.Path() / "work";
    const auto unpack = Cli(dir.Path(), { "unpack", "all", "--countries", "--in", Utf8(pack), "--out", Utf8(work) });
    INFO(unpack.out << unpack.err);
    REQUIRE(unpack.exitCode == 0);
    CHECK(unpack.err.find("locale") != std::string::npos);   // says where it found the countries
    CHECK(eterproto::ReadFile(work / "item_proto.txt") == eterproto::ReadFile(dir.Path() / "item_proto.txt"));
    CHECK(eterproto::ReadFile(work / "de" / "item_names.txt") == eterproto::ReadFile(dir.Path() / "de" / "item_names.txt"));

    // A folder that has country folders itself is read as it is, even next to a locale folder.
    std::filesystem::create_directories(pack / "de");
    REQUIRE(std::filesystem::copy_file(pack / "locale" / "de" / "item_proto", pack / "de" / "item_proto"));
    const std::vector<const eterproto::Proto*> item{ &Standard().GetProto("item") };
    CHECK(eterproto::app::ClientLocaleRoot(pack, item) == pack);
    CHECK(eterproto::app::ClientLocaleRoot(dir.Path() / "client", item) == dir.Path() / "client");
}

TEST_CASE("A configured list packs those countries; --no-countries packs the plain folder")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    REQUIRE(eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"countries": ["de"]})"));
    REQUIRE(Cli(dir.Path(), { "pack", "all", "--in", Utf8(dir.Path()) }).exitCode == 0);
    CHECK(std::filesystem::exists(dir.Path() / "de" / "item_proto"));
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "it" / "item_proto"));

    REQUIRE(Cli(dir.Path(), { "pack", "all", "--no-countries", "--in", Utf8(dir.Path()), "--out", Utf8(dir.Path()) }).exitCode == 0);
    CHECK(std::filesystem::exists(dir.Path() / "item_proto"));
}

namespace {

eterproto::Row ItemRow(std::int64_t vnum, std::int64_t gold = 5, std::int64_t rangeEnd = 0)
{
    const auto& item = Standard().GetProto("item");
    auto row = item.MakeRow();
    row[item.key].number = vnum;
    row[item.key].extra = rangeEnd;
    row[item.Find("gold")].number = gold;
    row[item.localeFallback].text = "K" + std::to_string(vnum);
    return row;
}

std::vector<std::int64_t> Vnums(const std::vector<eterproto::Row>& rows)
{
    std::vector<std::int64_t> vnums;
    for (const auto& row : rows)
        vnums.push_back(row[Standard().GetProto("item").key].number);
    return vnums;
}

const eterproto::app::UnionDifferences::PerCountry& Of(const eterproto::app::UnionResult& result, const std::string& country)
{
    for (const auto& entry : result.differences.countries)
        if (entry.country == country)
            return entry;
    FAIL("no entry for " << country);
    throw 0;
}

}

TEST_CASE("The base country has the most rows; ties go to en, then alphabetical")
{
    using eterproto::app::CountryRows;
    CHECK(eterproto::app::PickBase({ CountryRows{ "de", { ItemRow(1), ItemRow(2) } }, CountryRows{ "en", { ItemRow(1) } } }) == "de");
    CHECK(eterproto::app::PickBase({ CountryRows{ "de", { ItemRow(1) } }, CountryRows{ "en", { ItemRow(1) } } }) == "en");
    CHECK(eterproto::app::PickBase({ CountryRows{ "it", { ItemRow(1) } }, CountryRows{ "de", { ItemRow(1) } } }) == "de");
}

TEST_CASE("The union adds rows the base lacks and reports what differs")
{
    using eterproto::app::CountryRows;
    const auto& item = Standard().GetProto("item");
    const std::vector<CountryRows> countries{
        { "de", { ItemRow(100), ItemRow(101), ItemRow(102) } },
        { "fr", { ItemRow(100, 7), ItemRow(101), ItemRow(102) } },
        { "it", { ItemRow(100), ItemRow(102), ItemRow(105, 9) } },
    };
    const auto result = eterproto::app::UnionRows(item, countries, "de");
    CHECK(result.base == "de");
    CHECK(Vnums(result.shared) == std::vector<std::int64_t>{ 100, 101, 102, 105 });
    CHECK(result.shared[3][item.Find("gold")].number == 9); // from it, the only country with 105
    CHECK(Of(result, "it").extra == std::vector<std::int64_t>{ 105 });
    CHECK(Of(result, "it").missing == std::vector<std::int64_t>{ 101 });
    CHECK(Of(result, "de").missing == std::vector<std::int64_t>{ 105 });
    const auto gold = item.columns[item.Find("gold")].Name();
    REQUIRE(Of(result, "fr").changed.count(gold) == 1);
    CHECK(Of(result, "fr").changed.at(gold) == std::vector<std::string>{ "100: 7 vs 5" });
    CHECK(Of(result, "de").changed.empty());
}

TEST_CASE("Range end differences are value differences")
{
    using eterproto::app::CountryRows;
    const auto& item = Standard().GetProto("item");
    const auto result = eterproto::app::UnionRows(item, { CountryRows{ "de", { ItemRow(100, 5, 9) } }, CountryRows{ "it", { ItemRow(100, 5, 19) } } }, "de");
    CHECK(result.shared.size() == 1);
    CHECK(Of(result, "it").extra.empty());
    CHECK(Of(result, "it").changed.count(item.columns[item.key].Name()) == 1);
}

TEST_CASE("Overlapping ranges and duplicate vnums are reported")
{
    using eterproto::app::CountryRows;
    const auto& item = Standard().GetProto("item");
    const auto result = eterproto::app::UnionRows(item,
        { CountryRows{ "de", { ItemRow(100, 5, 99), ItemRow(300), ItemRow(300) } }, CountryRows{ "it", { ItemRow(150, 5, 99), ItemRow(400), ItemRow(400) } } }, "de");
    CHECK(Vnums(result.shared) == std::vector<std::int64_t>{ 100, 150, 300, 300, 400 }); // the base keeps its duplicates
    REQUIRE(result.differences.overlaps.size() == 1);
    CHECK(result.differences.overlaps[0] == "150~249 overlaps 100~199");
    CHECK(Of(result, "it").duplicates == std::vector<std::int64_t>{ 400 });
}

TEST_CASE("pack --country de packs one country; --json lists countries")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    const auto result = Cli(dir.Path(), { "pack", "item", "--country", "it", "--in", Utf8(dir.Path()), "--json" });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(PackedNames(dir.Path() / "it", "item").at(100) == "Spada");
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "de" / "item_proto"));

    const auto json = eterproto::Json::Parse(result.out);
    const auto& run = json.Find("protos")->Items().at(0);
    const auto& countries = run.Find("countries")->Items();
    REQUIRE(countries.size() == 1);
    CHECK(countries[0].Find("country")->String() == "it");
    CHECK(countries[0].Find("written")->Items().size() == 1);
    CHECK(countries[0].Find("fallback")->Find("root")->Integer() == 1);
    CHECK(countries[0].Find("fallback")->Find("korean")->Integer() == 1);
}

namespace {

eterproto::Row MobRow(std::int64_t vnum, std::string name)
{
    const auto& mob = Standard().GetProto("mob");
    auto row = mob.MakeRow();
    row[mob.key].number = vnum;
    row[mob.localeFallback].text = "K" + std::to_string(vnum);
    row[mob.locale].text = std::move(name);
    return row;
}

eterproto::Row NamedItem(std::int64_t vnum, std::string name, std::int64_t gold = 5)
{
    auto row = ItemRow(vnum, gold);
    row[Standard().GetProto("item").locale].text = std::move(name);
    return row;
}

// A client locale folder: <dir>/<country>/item_proto and mob_proto (either may be left out).
void WriteClient(const std::filesystem::path& dir, std::vector<eterproto::Row> items, std::vector<eterproto::Row> mobs)
{
    eterproto::Context ctx;
    eterproto::app::Report report;
    if (!items.empty())
        eterproto::app::SaveBin(Standard().GetProto("item"), items, eterproto::app::Paths{ dir, &Standard().GetProto("item") }, ctx, report);
    if (!mobs.empty())
        eterproto::app::SaveBin(Standard().GetProto("mob"), mobs, eterproto::app::Paths{ dir, &Standard().GetProto("mob") }, ctx, report);
}

void WriteThreeCountries(const std::filesystem::path& client)
{
    WriteClient(client / "de", { NamedItem(100, "Schwert"), NamedItem(101, "") }, { MobRow(101, "Wolf"), MobRow(3974, "") });
    WriteClient(client / "en", { NamedItem(100, "Sword"), NamedItem(101, "Shield") }, { MobRow(101, "Wolf EN"), MobRow(3974, "") });
    WriteClient(client / "fr", { NamedItem(100, "Epee", 7), NamedItem(101, "Bouclier") }, { MobRow(101, "Loup") });
}

}

TEST_CASE("unpack --countries then pack --countries gives back the same binaries")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    PutNames(dir.Path() / "en" / "item_names.txt", "100\tSword\r\n101\tShield\r\n102\tLance\r\n");
    PutNames(dir.Path() / "en" / "mob_names.txt", "101\tWolf EN\r\n3974\t\r\n");
    PutNames(dir.Path() / "it" / "item_names.txt", "100\tSpada\r\n101\tScudo\r\n102\tLancia\r\n");
    PutNames(dir.Path() / "it" / "mob_names.txt", "101\tLupo\r\n3974\t\r\n");
    const auto client = dir.Path() / "client";
    REQUIRE(Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()), "--out", Utf8(client) }).exitCode == 0);

    const auto work = dir.Path() / "work";
    const auto unpack = Cli(dir.Path(), { "unpack", "all", "--countries", "--in", Utf8(client), "--out", Utf8(work) });
    INFO(unpack.out << unpack.err);
    REQUIRE(unpack.exitCode == 0);
    for (const auto* const file : { "item_proto.txt", "mob_proto.txt" })
        CHECK(eterproto::ReadFile(work / file) == eterproto::ReadFile(dir.Path() / file));
    for (const auto* const country : { "de", "en", "it" })
        for (const auto* const file : { "item_names.txt", "mob_names.txt" })
        {
            CAPTURE(country);
            CAPTURE(file);
            CHECK(eterproto::ReadFile(work / country / file) == eterproto::ReadFile(dir.Path() / country / file));
        }
    CHECK(eterproto::ReadFile(work / "item_names.txt") == eterproto::ReadFile(dir.Path() / "en" / "item_names.txt"));

    const auto again = dir.Path() / "again";
    REQUIRE(Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(work), "--out", Utf8(again) }).exitCode == 0);
    for (const auto* const country : { "de", "en", "it" })
        for (const auto* const file : { "item_proto", "mob_proto" })
        {
            CAPTURE(country);
            CAPTURE(file);
            CHECK(eterproto::ReadFile(again / country / file) == eterproto::ReadFile(client / country / file));
        }
}

TEST_CASE("unpack --countries reports how the countries differ and writes the union")
{
    const TempDir dir;
    const auto client = dir.Path() / "client";
    WriteThreeCountries(client);
    const auto work = dir.Path() / "work";
    const auto result = Cli(dir.Path(), { "unpack", "all", "--countries", "--in", Utf8(client), "--out", Utf8(work) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    const auto& item = Standard().GetProto("item");
    const auto gold = item.columns[item.Find("gold")].Name();
    CHECK(result.out.find("warning: fr: lacks 1 vnum (first: 3974)") != std::string::npos);
    CHECK(result.out.find("warning: fr: " + gold + " differs in 1 row (100: 7 vs 5)") != std::string::npos);
    CHECK(result.out.find("base en") != std::string::npos);
    CHECK(eterproto::ReadFile(work / "fr" / "mob_names.txt") == "VNUM\tLOCALE_NAME\r\n101\tLoup\r\n");
    CHECK(eterproto::ReadFile(work / "de" / "item_names.txt") == "VNUM\tLOCALE_NAME\r\n100\tSchwert\r\n101\t\r\n");
    CHECK(eterproto::ReadFile(work / "mob_names.txt") == eterproto::ReadFile(work / "en" / "mob_names.txt"));

    const auto json = Cli(dir.Path(), { "unpack", "all", "--countries", "--in", Utf8(client), "--out", Utf8(work), "--json" });
    const auto document = eterproto::Json::Parse(json.out);
    const auto& items = document.Find("protos")->Items().at(0);
    CHECK(items.Find("base")->String() == "en");
    const eterproto::Json* fr = nullptr;
    for (const auto& country : items.Find("countries")->Items())
        if (country.Find("country")->String() == "fr")
            fr = &country;
    REQUIRE(fr);
    CHECK(fr->Find("changed")->Find(gold)->Items().at(0).String() == "100: 7 vs 5");
    const auto& mobs = document.Find("protos")->Items().at(1);
    for (const auto& country : mobs.Find("countries")->Items())
        if (country.Find("country")->String() == "fr")
            CHECK(country.Find("missing")->Items().at(0).Integer() == 3974);
}

TEST_CASE("A dry-run multi-unpack reports the differences and writes nothing")
{
    const TempDir dir;
    const auto client = dir.Path() / "client";
    WriteThreeCountries(client);
    eterproto::app::UnpackOptions options;
    options.in = client;
    options.out = dir.Path() / "work";
    options.dryRun = true;
    const auto protos = StandardProtos();
    const auto results = eterproto::app::MultiUnpack(protos, { "de", "en", "fr" }, options);
    REQUIRE(results.size() == 2);
    CHECK(results[0].report.base == "en");
    CHECK(results[0].report.written.empty());
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "work"));
}

TEST_CASE("unpack --base and --names-base pick the countries; one not among them is a usage error")
{
    const TempDir dir;
    const auto client = dir.Path() / "client";
    WriteThreeCountries(client);
    const auto work = dir.Path() / "work";
    const auto result = Cli(dir.Path(), { "unpack", "item", "--countries", "--base", "fr", "--names-base", "de", "--in", Utf8(client), "--out", Utf8(work) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(result.out.find("base fr") != std::string::npos);
    CHECK(eterproto::ReadFile(work / "item_names.txt") == eterproto::ReadFile(work / "de" / "item_names.txt"));
    CHECK(Cli(dir.Path(), { "unpack", "item", "--countries", "--base", "it", "--in", Utf8(client), "--out", Utf8(work) }).exitCode == 1);
    CHECK(Cli(dir.Path(), { "unpack", "item", "--countries", "--names-base", "it", "--in", Utf8(client), "--out", Utf8(work) }).exitCode == 1);
}

TEST_CASE("Without en no root names file is written")
{
    const TempDir dir;
    const auto client = dir.Path() / "client";
    WriteClient(client / "de", { NamedItem(100, "Schwert") }, {});
    WriteClient(client / "ru", { NamedItem(100, "Mech") }, {});
    const auto work = dir.Path() / "work";
    const auto result = Cli(dir.Path(), { "unpack", "item", "--countries", "--in", Utf8(client), "--out", Utf8(work) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK_FALSE(std::filesystem::exists(work / "item_names.txt"));
    CHECK(result.out.find("no en country: no root names file written (use --names-base)") != std::string::npos);
}

TEST_CASE("countries_base is the default of --names-base; folders with full names are countries too")
{
    const TempDir dir;
    const auto client = dir.Path() / "client";
    WriteClient(client / "germany", { NamedItem(100, "Schwert") }, {});
    WriteClient(client / "ru", { NamedItem(100, "Mech") }, {});
    std::filesystem::create_directories(dir.Path() / "home");
    REQUIRE(eterproto::WriteFile(dir.Path() / "home" / "eterproto.json", R"({"countries_base": "de"})"));   // the folder is "germany"
    const auto work = dir.Path() / "work";
    const auto result = Cli(dir.Path(), { "unpack", "item", "--countries", "--in", Utf8(client), "--out", Utf8(work) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(eterproto::ReadFile(work / "item_names.txt") == eterproto::ReadFile(work / "germany" / "item_names.txt"));
}

TEST_CASE("unpack --countries backs up files it replaces and notes countries without a binary")
{
    const TempDir dir;
    const auto client = dir.Path() / "client";
    WriteClient(client / "de", { NamedItem(100, "Schwert") }, {});
    WriteClient(client / "en", { NamedItem(100, "Sword") }, { MobRow(101, "Wolf") });
    REQUIRE(eterproto::WriteFile(client / "item_proto.txt", "hand made"));
    const auto result = Cli(dir.Path(), { "unpack", "all", "--countries", "--in", Utf8(client) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(result.out.find("de: no mob_proto") != std::string::npos);
    CHECK(result.out.find("backup item_proto.txt.bak-") != std::string::npos);
    CHECK(eterproto::ReadFile(client / "mob_proto.txt").has_value());
    CHECK_FALSE(std::filesystem::exists(client / "de" / "mob_names.txt"));
}

TEST_CASE("unpack --country writes only the country names and reports differences")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100, 101 }, { 101 });
    const auto shared = eterproto::ReadFile(dir.Path() / "item_proto.txt");
    WriteClient(dir.Path() / "de", { NamedItem(100, "Schwert", 7), NamedItem(101, "Schild", 0) }, { MobRow(101, "Wolf") });
    const auto result = Cli(dir.Path(), { "unpack", "all", "--country", "de", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "item_proto.txt") == shared);
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "item_names.txt") == "VNUM\tLOCALE_NAME\r\n100\tSchwert\r\n101\tSchild\r\n");
    const auto& item = Standard().GetProto("item");
    CHECK(result.out.find("warning: de: " + item.columns[item.Find("gold")].Name() + " differs in 1 row (100: 7 vs 0)") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "item_names.txt"));

    // convert --from bin --to txt --country is the same run.
    std::filesystem::remove(dir.Path() / "de" / "item_names.txt");
    REQUIRE(Cli(dir.Path(), { "convert", "item", "--from", "bin", "--to", "txt", "--country", "de", "--in", Utf8(dir.Path()) }).exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "item_proto.txt") == shared);
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "item_names.txt").has_value());
}

TEST_CASE("unpack --country with no shared txt writes it and the country names")
{
    const TempDir dir;
    WriteClient(dir.Path() / "de", { NamedItem(100, "Schwert") }, {});
    const auto result = Cli(dir.Path(), { "unpack", "item", "--country", "de", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(std::filesystem::exists(dir.Path() / "item_proto.txt"));
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "item_names.txt") == "VNUM\tLOCALE_NAME\r\n100\tSchwert\r\n");
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "item_names.txt"));
}

TEST_CASE("check --countries reports missing, untranslated, orphan, bad and duplicate names")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100, 101, 102, 103 }, {});
    std::filesystem::remove(dir.Path() / "mob_proto.txt");
    PutNames(dir.Path() / "item_names.txt", "100\tSword\r\n101\tCaf\xE9\r\n102\t\xCC\xE5\xF7\r\n103\tLance\r\n");
    // 100 untranslated; 102 the same bytes but other letters in 1251; 103 empty on purpose; 101 missing.
    PutNames(dir.Path() / "ru" / "item_names.txt", "100\tSword\r\n102\t\xCC\xE5\xF7\r\n103\t\r\n999\tOrphan\r\nabc\tx\r\n100\tSword\r\n");
    PutNames(dir.Path() / "de" / "item_names.txt", "100\tSchwert\r\n101\tKaffee\r\n102\tMeh\r\n103\tLanze\r\n");
    const auto result = Cli(dir.Path(), { "check", "item", "--countries", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    CHECK(result.exitCode == 0);
    for (const auto* const line : {
             "warning: ru: 1 item has no name in ru/item_names.txt (1 from item_names.txt, 0 Korean; first: 101)",
             "warning: ru: 1 name is the same as item_names.txt (likely untranslated; first: 100)",
             "warning: ru: 1 name for vnums not in item_proto.txt (first: 999)",
             "warning: ru: row 6 of ru/item_names.txt has no valid vnum",
             "warning: ru: 1 vnum appears more than once in ru/item_names.txt (first: 100)",
             "warning: ru: 1 fallback name comes from a file with another code page and may show wrong letters (first: 101)",
         })
    {
        CAPTURE(line);
        CHECK(result.out.find(line) != std::string::npos);
    }
    CHECK(result.out.find("warning: de:") == std::string::npos);
    CHECK(result.out.find("item: 4 rows checked") != std::string::npos);
}

TEST_CASE("check --country checks one country; the root's own source is not untranslated")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, {});
    std::filesystem::remove(dir.Path() / "mob_proto.txt");
    PutNames(dir.Path() / "item_names.txt", "100\tSword\r\n");
    PutNames(dir.Path() / "en" / "item_names.txt", "100\tSword\r\n");
    PutNames(dir.Path() / "it" / "item_names.txt", "100\tSword\r\n");
    const auto en = Cli(dir.Path(), { "check", "item", "--country", "en", "--in", Utf8(dir.Path()) });
    CHECK(en.exitCode == 0);
    CHECK(en.out.find("untranslated") == std::string::npos);
    const auto all = Cli(dir.Path(), { "check", "item", "--countries", "--in", Utf8(dir.Path()) });
    CHECK(all.out.find("warning: it: 1 name is the same as item_names.txt") != std::string::npos);
    CHECK(all.out.find("warning: en:") == std::string::npos);
}

TEST_CASE("update --country edits that country's names file only")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100, 101 }, {});
    PutNames(dir.Path() / "item_names.txt", "100\tSword\r\n101\tShield\r\n");
    PutNames(dir.Path() / "it" / "item_names.txt", "101\tScudo\r\n");
    const auto txt = eterproto::ReadFile(dir.Path() / "item_proto.txt");
    const auto root = eterproto::ReadFile(dir.Path() / "item_names.txt");
    const auto result = Cli(dir.Path(), { "update", "UPDATE item SET locale_name = 'Spada' WHERE locale_name = 'Sword'", "--country", "it", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(result.out.find("'Sword' -> 'Spada'") != std::string::npos); // the root name shows where it has none
    CHECK(eterproto::ReadFile(dir.Path() / "it" / "item_names.txt") == "VNUM\tLOCALE_NAME\r\n100\tSpada\r\n101\tScudo\r\n");
    CHECK(eterproto::ReadFile(dir.Path() / "item_names.txt") == root);
    CHECK(eterproto::ReadFile(dir.Path() / "item_proto.txt") == txt);
    std::size_t backups = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir.Path() / "it"))
        backups += entry.path().filename().string().starts_with("item_names.txt.bak-") ? 1 : 0;
    CHECK(backups == 1);
}

TEST_CASE("update --country ru writes the names in code page 1251")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, {});
    std::filesystem::create_directories(dir.Path() / "ru");
    const auto result = Cli(dir.Path(), { "update", "UPDATE item SET locale_name = '\xD0\x9C\xD0\xB5\xD1\x87'", "--country", "ru", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    const auto names = eterproto::ReadFile(dir.Path() / "ru" / "item_names.txt");
    REQUIRE(names);
    CHECK(names->find("100\t\xCC\xE5\xF7") != std::string::npos);
}

TEST_CASE("Names too long for the field are reported for every country")
{
    const TempDir dir;
    SeedStandard(dir.Path(), {}, { 101 });
    PutNames(dir.Path() / "de" / "mob_names.txt", "101\tWolf\r\n");
    PutNames(dir.Path() / "it" / "mob_names.txt", "101\t" + std::string(40, 'x') + "\r\n");
    const auto result = Cli(dir.Path(), { "pack", "mob", "--countries", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    const auto at = result.out.find("warning: it: it/mob_names.txt vnum 101");
    REQUIRE(at != std::string::npos);
    CHECK(result.out.find("text cut", at) != std::string::npos);
    CHECK(result.out.find("warning: de:") == std::string::npos);
}

TEST_CASE("A failed replacement reports the files and backups already written")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    REQUIRE(eterproto::WriteFile(dir.Path() / "de" / "mob_proto", "old de"));
    std::filesystem::create_directories(dir.Path() / "it" / "mob_proto" / "blocker");
    // it has no mob names but item names, so it is a country of the run: its mob_proto (a folder here) can't be replaced.
    const auto result = Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()), "--json" });
    INFO(result.out << result.err);
    CHECK(result.exitCode == 3);
    const auto json = eterproto::Json::Parse(result.out);
    CHECK(json.Find("protos")->Items().at(0).Find("written")->Items().size() == 2); // both item binaries
    const auto& run = json.Find("protos")->Items().at(1);
    CHECK(run.Find("exit")->Integer() == 3);
    REQUIRE(run.Find("backups"));
    CHECK(run.Find("backups")->Items().size() == 1);
    CHECK(run.Find("written")->Items().size() == 1);
    CHECK(result.out.find("already replaced") != std::string::npos);
}

TEST_CASE("unpack --country skips a proto the country has no binary for")
{
    const TempDir dir;
    WriteClient(dir.Path() / "de", { NamedItem(100, "Schwert") }, {});
    const auto result = Cli(dir.Path(), { "unpack", "all", "--country", "de", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(result.out.find("de: no mob_proto") != std::string::npos);
    CHECK(eterproto::ReadFile(dir.Path() / "de" / "item_names.txt").has_value());
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "mob_proto.txt"));
}

TEST_CASE("check --countries --json lists every finding per country")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100, 101, 102 }, {});
    std::filesystem::remove(dir.Path() / "mob_proto.txt");
    PutNames(dir.Path() / "item_names.txt", "100\tSword\r\n101\tShield\r\n");
    PutNames(dir.Path() / "ru" / "item_names.txt", "100\tSword\r\n999\tOrphan\r\n100\tSword\r\n");
    const auto result = Cli(dir.Path(), { "check", "item", "--countries", "--in", Utf8(dir.Path()), "--json" });
    INFO(result.out << result.err);
    const auto json = eterproto::Json::Parse(result.out);
    const auto& countries = json.Find("protos")->Items().at(0).Find("countries")->Items();
    REQUIRE(countries.size() == 1);
    const auto& ru = countries[0];
    CHECK(ru.Find("country")->String() == "ru");
    const auto list = [&](const char* key) {
        std::vector<std::int64_t> vnums;
        if (const auto* const items = ru.Find(key))
            for (const auto& item : items->Items())
                vnums.push_back(item.Integer());
        return vnums;
    };
    CHECK(list("missing") == std::vector<std::int64_t>{ 101, 102 });
    CHECK(list("untranslated") == std::vector<std::int64_t>{ 100 });
    CHECK(list("orphans") == std::vector<std::int64_t>{ 999 });
    CHECK(list("duplicates") == std::vector<std::int64_t>{ 100 });
}

TEST_CASE("Add language: header-only names files, listed in countries when the config has a list")
{
    const TempDir dir;
    SeedStandard(dir.Path(), { 100 }, { 101 });
    PutNames(dir.Path() / "de" / "item_names.txt", "100\tSchwert\r\n");
    REQUIRE(eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"schema": "r156", "countries": ["de"]})"));
    const auto protos = StandardProtos();

    const auto added = eterproto::app::AddCountry(dir.Path(), "France", protos);
    CHECK(added.folder == "france");
    CHECK(added.written.size() == protos.size());
    for (const auto* const proto : protos)
    {
        CAPTURE(proto->name);
        CHECK(eterproto::ReadFile(dir.Path() / "france" / eterproto::app::PathFromUtf8(proto->namesFile)) == eterproto::app::RenderNames(*proto, {}));
    }
    CHECK(added.listed);
    const auto config = eterproto::Json::Parse(*eterproto::ReadFile(dir.Path() / "eterproto.json"));
    REQUIRE(config.Find("countries"));
    CHECK(config.Find("countries")->Items().size() == 2);
    CHECK(config.Find("countries")->Items()[1].String() == "france");
    CHECK(config.Find("schema")->String() == "r156");

    // A names file already there is kept; a folder already listed is not listed twice.
    PutNames(dir.Path() / "france" / "item_names.txt", "100\tEpee\r\n");
    const auto before = eterproto::ReadFile(dir.Path() / "france" / "item_names.txt");
    const auto again = eterproto::app::AddCountry(dir.Path(), "france", protos);
    CHECK(eterproto::ReadFile(dir.Path() / "france" / "item_names.txt") == before);
    CHECK(eterproto::Json::Parse(*eterproto::ReadFile(dir.Path() / "eterproto.json")).Find("countries")->Items().size() == 2);
    CHECK_FALSE(again.listed);

    // "countries": true (or no config) detects folders: nothing to list.
    REQUIRE(eterproto::WriteFile(dir.Path() / "eterproto.json", R"({"countries": true})"));
    CHECK_FALSE(eterproto::app::AddCountry(dir.Path(), "it", protos).listed);
    CHECK(eterproto::ReadFile(dir.Path() / "eterproto.json") == R"({"countries": true})");
    CHECK_THROWS_AS(eterproto::app::AddCountry(dir.Path(), "../x", protos), eterproto::app::CountryError);
}

TEST_CASE("country_names: the country folders keep their names under another file name")
{
    const TempDir dir;
    SeedCountries(dir.Path());
    // The same countries, their names files renamed the way some servers keep them (only the translated lines).
    for (const auto* const country : { "de", "it" })
        for (const auto* const proto : { "item", "mob" })
        {
            const auto from = dir.Path() / country / (std::string(proto) + "_names.txt");
            if (std::filesystem::exists(from))
                std::filesystem::rename(from, dir.Path() / country / (std::string(proto) + "_names_orig.txt"));
        }
    // Without the setting nothing is a country folder any more.
    CHECK(Cli(dir.Path(), { "pack", "all", "--countries", "--in", Utf8(dir.Path()) }).exitCode != 0);

    REQUIRE(eterproto::WriteFile(dir.Path() / "eterproto.json",
        R"({"countries": true, "country_names": {"item": "{cc}/item_names_orig.txt", "mob": "mob_names_orig.txt"}})"));
    const auto result = Cli(dir.Path(), { "pack", "all", "--in", Utf8(dir.Path()) });
    INFO(result.out << result.err);
    REQUIRE(result.exitCode == 0);
    CHECK(PackedNames(dir.Path() / "de", "item") == std::map<std::int64_t, std::string>{ { 100, "Schwert" }, { 101, "D101" }, { 102, "D102" } });
    CHECK(PackedNames(dir.Path() / "de", "mob").at(101) == "Wolf");
    CHECK(PackedNames(dir.Path() / "it", "item") == std::map<std::int64_t, std::string>{ { 100, "Spada" }, { 101, "Root101" }, { 102, "K102" } });
    CHECK(result.out.find("no name in it/item_names_orig.txt") != std::string::npos);

    // check --countries reads the same files; update --country writes into them.
    REQUIRE(Cli(dir.Path(), { "check", "all", "--in", Utf8(dir.Path()) }).exitCode == 0);
    REQUIRE(Cli(dir.Path(), { "update", "UPDATE item SET locale_name = 'Scudo' WHERE locale_name = 'Root101'", "--country", "it", "--in", Utf8(dir.Path()), "--no-backup" })
                .exitCode == 0);
    CHECK(eterproto::ReadFile(dir.Path() / "it" / "item_names_orig.txt")->find("101\tScudo") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(dir.Path() / "it" / "item_names.txt"));
}
