#include "Countries.h"

#include "Commands.h"
#include "WorkspaceConfig.h"

#include <eterproto/File.h>
#include <eterproto/Tsv.h>

#include <algorithm>

namespace eterproto::app {

std::string NormalizeCountry(std::string_view code)
{
    std::string lower(code);
    for (auto& c : lower)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    if (lower.empty() || lower == "." || lower == ".." || lower.find_first_of("/\\:") != std::string::npos)
        throw CountryError("\"" + std::string(code) + "\" is not a country folder name");
    return lower;
}

std::vector<std::string> ParseCountryList(std::string_view text)
{
    std::vector<std::string> countries;
    std::size_t start = 0;
    while (true)
    {
        const auto comma = text.find(',', start);
        const auto part = text.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
        if (part.empty())
            throw CountryError("empty country in \"" + std::string(text) + "\"");
        auto country = NormalizeCountry(part);
        if (std::find(countries.begin(), countries.end(), country) != countries.end())
            throw CountryError("country " + country + " is listed twice");
        countries.push_back(std::move(country));
        if (comma == std::string_view::npos)
            return countries;
        start = comma + 1;
    }
}

namespace {

bool HoldsFiles(const std::filesystem::path& folder, std::span<const Proto* const> protos, CountryFiles files)
{
    std::error_code ec;
    return std::any_of(protos.begin(), protos.end(), [&](const Proto* proto) {
        if (files == CountryFiles::Names)
            return std::filesystem::is_regular_file(folder / PathFromUtf8(proto->CountryNames()), ec);
        return proto->binary && std::filesystem::is_regular_file(folder / PathFromUtf8(proto->binary->file), ec);
    });
}

std::optional<NameMap> LoadNames(const std::filesystem::path& file)
{
    std::error_code ec;
    if (!std::filesystem::exists(file, ec))
        return std::nullopt;
    const auto table = TsvTable::Load(file);
    if (!table)
        throw std::runtime_error("cannot read " + PathToUtf8(file));
    return ReadNames(*table);
}

}

std::vector<std::string> DetectCountries(const std::filesystem::path& dir, std::span<const Proto* const> protos, CountryFiles files)
{
    std::vector<std::string> countries;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_directory(ec))
            continue;
        auto name = PathToUtf8(it->path().filename());
        for (auto& c : name)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        if (IsKnownCountry(name) && HoldsFiles(it->path(), protos, files))
            countries.push_back(std::move(name));
    }
    std::sort(countries.begin(), countries.end());
    return countries;
}

std::filesystem::path ClientLocaleRoot(const std::filesystem::path& dir, std::span<const Proto* const> protos)
{
    if (!DetectCountries(dir, protos, CountryFiles::Binary).empty())
        return dir;
    const auto locale = dir / "locale";
    return DetectCountries(locale, protos, CountryFiles::Binary).empty() ? dir : locale;
}

AddedCountry AddCountry(const std::filesystem::path& dir, std::string_view folder, std::span<const Proto* const> protos)
{
    AddedCountry added;
    added.folder = NormalizeCountry(folder);
    const auto country = dir / PathFromUtf8(added.folder);
    std::error_code ec;
    std::filesystem::create_directories(country, ec);
    if (ec)
        throw CountryError("cannot create " + PathToUtf8(country) + ": " + ec.message());
    for (const auto* const proto : protos)
    {
        const auto file = country / PathFromUtf8(proto->CountryNames());
        if (std::filesystem::exists(file, ec))
            continue;
        if (!WriteFile(file, RenderNames(*proto, {})))
            throw CountryError("cannot write " + PathToUtf8(file));
        added.written.push_back(file);
    }
    added.listed = AddWorkspaceCountry(dir / L"eterproto.json", added.folder);
    return added;
}

void ApplyCountryNames(Schema& schema, const AppConfig& config)
{
    for (const auto& [proto, file] : config.countryNames)
        schema.SetCountryNames(proto, file);
}

CountryMode ResolveCountryMode(const Options& options, const AppConfig& config, const std::filesystem::path& dir,
    std::span<const Proto* const> protos, CountryFiles files)
{
    CountryMode mode;
    if (options.noCountries || !CountryModeAllowed(options))
        return mode;
    std::error_code ec;
    const auto folder = [&](const std::string& country, const std::string& where) {
        if (!std::filesystem::is_directory(dir / PathFromUtf8(country), ec))
            throw CountryError("no folder " + PathToUtf8(dir / PathFromUtf8(country)) + where);
    };
    if (!options.country.empty())
    {
        folder(options.country, {});
        mode.single = options.country;
        return mode;
    }

    const auto configApplies = options.command == Command::Pack || options.command == Command::Unpack || options.command == Command::Check;
    const auto fromConfig = !options.countries && configApplies && config.countries && config.countries->on;
    if (!options.countries && !fromConfig)
        return mode;
    const auto& list = options.countries ? *options.countries : config.countries->list;
    const auto source = PathToUtf8(config.countriesSource);
    if (list.empty())
    {
        mode.countries = DetectCountries(dir, protos, files);
        if (!mode.countries.empty())
            return mode;
        const auto what = std::string("no country folders in ") + PathToUtf8(dir) + " (folders named de, it, ... that hold "
            + (files == CountryFiles::Names ? "names files" : "proto binaries") + ")";
        if (!fromConfig)
            throw CountryError(what);
        mode.note = source + " turns country mode on but there are no country folders in " + PathToUtf8(dir) + "; running as a plain folder";
        return mode;
    }
    for (const auto& country : list)
        folder(country, fromConfig ? " (\"countries\" in " + source + ")" : std::string());
    mode.countries = list;
    return mode;
}

std::vector<std::string> GuiCountries(const AppConfig& config, const std::filesystem::path& dir, std::span<const Proto* const> protos,
    std::vector<std::string>* missing)
{
    if (!config.countries || config.countries->list.empty())
        return config.countries && !config.countries->on ? std::vector<std::string>{} : DetectCountries(dir, protos, CountryFiles::Names);
    std::vector<std::string> countries;
    std::error_code ec;
    for (const auto& country : config.countries->list)
    {
        if (std::filesystem::is_directory(dir / PathFromUtf8(country), ec))
            countries.push_back(country);
        else if (missing)
            missing->push_back(country);
    }
    return countries;
}

NameLayers LoadNameLayers(const Proto& proto, const std::filesystem::path& dir, const std::string& country)
{
    return { LoadNames(dir / PathFromUtf8(country) / PathFromUtf8(proto.CountryNames())), LoadNames(dir / PathFromUtf8(proto.namesFile)) };
}

FallbackCount ApplyNameLayers(const Proto& proto, std::vector<Row>& rows, const NameLayers& layers)
{
    FallbackCount count;
    if (proto.locale == kNoColumn || proto.key == kNoColumn)
        return count;
    const auto find = [](const std::optional<NameMap>& names, std::uint32_t vnum) -> const std::string* {
        if (!names)
            return nullptr;
        const auto found = names->find(vnum);
        return found == names->end() ? nullptr : &found->second;
    };
    for (auto& row : rows)
    {
        const auto vnum = static_cast<std::uint32_t>(row[proto.key].number);
        auto& name = row[proto.locale].text;
        if (const auto* const own = find(layers.country, vnum))
        {
            name = *own;
            continue;
        }
        count.vnums.push_back(vnum);
        if (const auto* const root = find(layers.root, vnum))
        {
            name = *root;
            ++count.root;
        }
        else
        {
            name = proto.localeFallback != kNoColumn ? row[proto.localeFallback].text : std::string();
            ++count.korean;
        }
    }
    return count;
}

unsigned CountryCodepage(std::string_view country, unsigned workspace)
{
    return FindCountryCodepage(country).value_or(workspace);
}

}
