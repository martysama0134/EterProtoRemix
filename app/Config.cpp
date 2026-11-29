#include "Config.h"
#include "Countries.h"
#include "Locales.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace eterproto::app {
namespace {

[[noreturn]] void Fail(const std::string& message)
{
    throw ConfigError("eterproto.json: " + message);
}


void CheckKeys(const Json& object, std::string_view prefix, std::initializer_list<std::string_view> known)
{
    for (const auto& member : object.Members())
    {
        const auto& key = member.first;
        const auto ignored = !key.empty() && (key.front() == '$' || key.front() == '_');
        if (!ignored && std::find(known.begin(), known.end(), key) == known.end())
            Fail("unknown key \"" + std::string(prefix) + key + "\"");
    }
}

void ReadString(const Json& object, const char* name, std::string& target)
{
    const auto* const value = object.Find(name);
    if (!value)
        return;
    if (!value->IsString())
        Fail(std::string("\"") + name + "\" must be a string");
    target = value->String();
}

void ReadBool(const Json& object, const char* name, bool& target)
{
    const auto* const value = object.Find(name);
    if (!value)
        return;
    if (!value->IsBool())
        Fail(std::string("\"") + name + "\" must be true or false");
    target = value->Bool();
}

SqlConfig ParseSql(const Json& sql)
{
    if (!sql.IsObject())
        Fail("\"sql\" must be an object");
    if (sql.Find("password"))
        Fail("put the DB password in ~/.my.cnf on the DB host, not in eterproto.json");
    CheckKeys(sql, "sql.", { "via", "host", "cli", "database", "table_postfix", "locale_column", "charset", "sets_by_name", "vnum_range_column", "ssh_options", "defaults_file" });

    SqlConfig config;
    ReadString(sql, "via", config.via);
    ReadString(sql, "host", config.host);
    ReadString(sql, "cli", config.cli);
    ReadString(sql, "database", config.database);
    ReadString(sql, "table_postfix", config.tablePostfix);
    ReadString(sql, "locale_column", config.localeColumn);
    ReadString(sql, "charset", config.charset);
    ReadString(sql, "defaults_file", config.defaultsFile);
    ReadBool(sql, "sets_by_name", config.setsByName);
    ReadBool(sql, "vnum_range_column", config.vnumRangeColumn);
    if (const auto* const options = sql.Find("ssh_options"))
    {
        if (!options->IsArray())
            Fail("\"ssh_options\" must be a list of strings");
        for (const auto& option : options->Items())
        {
            if (!option.IsString())
                Fail("\"ssh_options\" must be a list of strings");
            config.sshOptions.push_back(option.String());
        }
    }

    if (config.via != "local" && config.via != "ssh")
        Fail("\"via\" must be \"local\" or \"ssh\"");
    if (config.via == "local" && !config.host.empty())
        Fail("\"host\" is the ssh target (user@server); for a local client put host, port, user and password in an option file and set \"defaults_file\"");
    if (config.via == "ssh" && config.host.empty())
        Fail("\"via\": \"ssh\" needs \"host\" (user@server)");
    if (config.database.empty())
        Fail("missing \"database\"");
    const auto plainIdentifier = [](const std::string& text) {
        return text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string::npos;
    };
    if (!plainIdentifier(config.tablePostfix))
        Fail("\"table_postfix\" may only contain letters, digits and _");
    if (!plainIdentifier(config.localeColumn))
        Fail("\"locale_column\" may only contain letters, digits and _");
    if (config.via == "ssh" && config.cli.empty())
        config.cli = "mariadb";
    return config;
}

}

std::filesystem::path PathFromUtf8(const std::string& text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::optional<unsigned> FindCountryCodepage(std::string_view country)
{
    // Metin2 locale folders (short code or full name) and the code page their LOCALE_NAME text uses.
    if (const auto* const locale = FindLocale(country))
        return locale->codepage;
    return std::nullopt;
}

bool IsKnownCountry(std::string_view country)
{
    return FindCountryCodepage(country).has_value();
}

unsigned CodepageForCountry(std::string_view country)
{
    if (const auto* const locale = FindLocale(country))
        return locale->codepage;
    std::string known;
    for (const auto& locale : Locales())
        if (locale.main)
            known += (known.empty() ? "" : ", ") + std::string(locale.code);
    Fail("\"codepage\" must be a code page number or a locale country (" + known + ", ...), not \"" + std::string(country) + "\"");
}

namespace {

constexpr std::initializer_list<std::string_view> kTopKeys = { "schema", "sql", "codepage", "write", "countries", "countries_out", "countries_base",
    "country_names" };

CountriesSetting ParseCountries(const Json& countries)
{
    CountriesSetting setting;
    if (countries.IsBool())
    {
        setting.on = countries.Bool();
        return setting;
    }
    if (!countries.IsArray() || countries.Items().empty())
        Fail("\"countries\" must be true, false or a list of country folders ([\"de\", \"it\"])");
    setting.on = true;
    for (const auto& item : countries.Items())
    {
        if (!item.IsString())
            Fail("\"countries\" must list country folder names");
        try
        {
            auto country = NormalizeCountry(item.String());
            if (std::find(setting.list.begin(), setting.list.end(), country) != setting.list.end())
                Fail("\"countries\" lists " + country + " twice");
            setting.list.push_back(std::move(country));
        }
        catch (const CountryError& error)
        {
            Fail("\"countries\": " + std::string(error.what()));
        }
    }
    return setting;
}

std::map<std::string, std::map<std::string, WriteOverride>> ParseWrite(const Json& write)
{
    std::map<std::string, std::map<std::string, WriteOverride>> out;
    if (!write.IsObject())
        Fail("\"write\" must be an object: { \"<profile>\": { \"<proto>\": { \"struct\": ..., \"compress\": ... } } }");
    for (const auto& [profile, protos] : write.Members())
    {
        if (!protos.IsObject())
            Fail("\"write." + profile + "\" must be an object of protos");
        for (const auto& [proto, entry] : protos.Members())
        {
            const auto where = "write." + profile + "." + proto;
            if (!entry.IsObject())
                Fail("\"" + where + "\" must be an object");
            CheckKeys(entry, where + ".", { "struct", "compress" });
            WriteOverride override;
            ReadString(entry, "struct", override.structName);
            if (const auto* const compress = entry.Find("compress"))
            {
                if (!compress->IsString() || (compress->String() != "lzo" && compress->String() != "snappy"))
                    Fail("\"" + where + ".compress\" must be \"lzo\" or \"snappy\"");
                override.compress = compress->String();
            }
            out[profile][proto] = std::move(override);
        }
    }
    return out;
}

AppConfig FromDocument(const Json& document, const std::filesystem::path& schemaBase, const std::filesystem::path& defaultsBase,
    const std::filesystem::path& countriesOutBase)
{
    if (!document.IsObject())
        Fail("expected an object");
    CheckKeys(document, "", kTopKeys);

    AppConfig config;
    if (const auto* const schema = document.Find("schema"))
    {
        if (!schema->IsString())
            Fail("\"schema\" must be a profile name or a path");
        config.schemaRef = schema->String();
        config.schemaBase = schemaBase;
        config.schema = schemaBase / PathFromUtf8(schema->String());
    }
    if (const auto* const sql = document.Find("sql"))
    {
        config.sql = ParseSql(*sql);
        // A local client reads the option file here; over ssh it is a path on the server.
        auto& file = config.sql->defaultsFile;
        if (config.sql->via == "local" && !file.empty() && PathFromUtf8(file).is_relative() && !defaultsBase.empty())
            file = PathToUtf8(defaultsBase / PathFromUtf8(file));
    }
    if (const auto* const codepage = document.Find("codepage"))
    {
        constexpr std::int64_t kCodepages[] = { 949, 1250, 1251, 1252, 1253, 1254, 1256, 65001 };
        if (codepage->IsString())
        {
            config.codepage = CodepageForCountry(codepage->String());
            config.country = codepage->String();
            for (auto& c : config.country)
                if (c >= 'A' && c <= 'Z')
                    c = static_cast<char>(c - 'A' + 'a');
            const auto* const locale = FindLocale(config.country);
            config.foldRomanian = locale && locale->code == "ro";   // romania too
        }
        else if (!codepage->IsInteger() || std::find(std::begin(kCodepages), std::end(kCodepages), codepage->Integer()) == std::end(kCodepages))
            Fail("\"codepage\" must be one of 949, 1250, 1251, 1252, 1253, 1254, 1256, 65001 or a locale country (de, ro, ...)");
        else
            config.codepage = static_cast<unsigned>(codepage->Integer());
    }
    if (const auto* const write = document.Find("write"))
        config.write = ParseWrite(*write);
    if (const auto* const countries = document.Find("countries"); countries && !countries->IsNull())
        config.countries = ParseCountries(*countries);
    if (const auto* const base = document.Find("countries_base"); base && !base->IsNull())
    {
        auto name = base->IsString() ? base->String() : std::string();
        for (auto& c : name)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos)
            Fail("\"countries_base\" must be a country folder name (\"de\", \"germany\"): the default language");
        config.countriesBase = std::move(name);
    }
    if (const auto* const names = document.Find("country_names"); names && !names->IsNull())
    {
        const auto bad = [] {
            Fail("\"country_names\" must name, per proto, the names file in each country folder: "
                 "{\"item\": \"item_names_orig.txt\", \"mob\": \"mob_names_orig.txt\"}");
        };
        if (!names->IsObject())
            bad();
        for (const auto& [proto, value] : names->Members())
        {
            if (!proto.empty() && (proto.front() == '_' || proto.front() == '$'))
                continue;
            if (!value.IsString())
                bad();
            auto file = value.String();
            // "{cc}/item_names_orig.txt" says the same: the file is in the country folder.
            for (const auto* const prefix : { "{cc}/", "{cc}\\" })
                if (file.starts_with(prefix))
                    file.erase(0, std::char_traits<char>::length(prefix));
            if (file.empty() || file == "." || file == ".." || file.find_first_of("/\\:") != std::string::npos)
                bad();
            config.countryNames[proto] = std::move(file);
        }
    }
    if (const auto* const out = document.Find("countries_out"); out && !out->IsNull())
    {
        if (!out->IsString() || out->String().empty())
            Fail("\"countries_out\" must be a folder (the one that gets a folder per country, a client's <pack>/locale say)");
        config.countriesOut = (countriesOutBase / PathFromUtf8(out->String())).lexically_normal();   // one kind of slash in messages
    }
    return config;
}

std::string LowerKey(const std::filesystem::path& path)
{
    auto text = PathToUtf8(path.lexically_normal());
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}

}

AppConfig ParseConfig(std::string_view json, const std::filesystem::path& baseDir)
{
    Json document;
    try
    {
        document = Json::Parse(json);
    }
    catch (const JsonError& error)
    {
        Fail(error.what());
    }
    return FromDocument(document, baseDir, baseDir, baseDir);
}

std::vector<std::filesystem::path> ConfigLayers(const std::filesystem::path& userProfile, const std::filesystem::path& exeDir,
    const std::filesystem::path& cwd, const std::filesystem::path& in, const std::optional<std::filesystem::path>& explicitConfig)
{
    std::vector<std::filesystem::path> layers;
    std::vector<std::string> seen;
    const auto add = [&](const std::filesystem::path& file) {
        const auto key = LowerKey(file);
        if (std::find(seen.begin(), seen.end(), key) != seen.end())
            return;
        seen.push_back(key);
        layers.push_back(file);
    };
    // Absolute, so the default --in "." and the working folder are one layer.
    const auto absolute = [](const std::filesystem::path& path) {
        std::error_code ec;
        auto full = std::filesystem::absolute(path, ec);
        return ec ? path : full.lexically_normal();
    };
    for (const auto* const dir : { &userProfile, &exeDir, &cwd, &in })
        if (!dir->empty())
            add(absolute(*dir / "eterproto.json"));
    if (explicitConfig)
        add(absolute(*explicitConfig));
    return layers;
}

AppConfig LoadLayeredConfig(const std::vector<std::filesystem::path>& layers)
{
    auto merged = Json::Parse("{}");
    std::filesystem::path schemaBase;
    std::filesystem::path defaultsBase;
    std::filesystem::path countriesSource;
    std::filesystem::path countriesOutBase;
    std::vector<std::filesystem::path> sources;
    for (const auto& file : layers)
    {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec))
            continue;
        const auto name = PathToUtf8(file);
        const auto text = ReadFile(file);
        if (!text)
            throw ConfigError("cannot read " + name);
        Json document;
        try
        {
            document = Json::Parse(*text);
        }
        catch (const JsonError& error)
        {
            throw ConfigError(name + ": " + error.what());
        }
        if (!document.IsObject())
            throw ConfigError(name + ": expected an object");
        for (const auto& [key, value] : document.Members())
            if (!key.empty() && key.front() != '$' && key.front() != '_' && std::find(kTopKeys.begin(), kTopKeys.end(), key) == kTopKeys.end())
                throw ConfigError(name + ": unknown key \"" + key + "\"");

        if (const auto* const schema = document.Find("schema"))
            schemaBase = schema->IsNull() ? std::filesystem::path{} : file.parent_path();
        if (const auto* const sql = document.Find("sql"))
        {
            if (sql->IsNull())
                defaultsBase.clear();
            else if (const auto* const defaults = sql->Find("defaults_file"))
                defaultsBase = defaults->IsNull() ? std::filesystem::path{} : file.parent_path();
        }
        if (const auto* const countries = document.Find("countries"))
            countriesSource = countries->IsNull() ? std::filesystem::path{} : file;
        if (const auto* const out = document.Find("countries_out"))
            countriesOutBase = out->IsNull() ? std::filesystem::path{} : file.parent_path();
        merged = Json::Merge(merged, document);
        sources.insert(sources.begin(), file);
    }
    auto config = FromDocument(merged, schemaBase, defaultsBase, countriesOutBase);
    config.sources = std::move(sources);
    if (config.countries)
        config.countriesSource = std::move(countriesSource);
    return config;
}

AppConfig LoadConfig(const std::filesystem::path& path)
{
    const auto content = ReadFile(path);
    if (!content)
        throw std::runtime_error("cannot read " + eterproto::PathToUtf8(path));
    return ParseConfig(*content, path.parent_path());
}

}
