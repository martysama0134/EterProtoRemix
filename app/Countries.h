#pragma once

#include "Cli.h"
#include "Config.h"

#include <eterproto/Model.h>
#include <eterproto/NamesFile.h>
#include <eterproto/Schema.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// A bad --countries / --country value or "countries" entry, or a country folder that is not there.
class CountryError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// Lower-cased; a country is a direct subfolder, so "", "..", and anything with / \ : is refused.
std::string NormalizeCountry(std::string_view code);
// "de,it": each normalized; an empty list, an empty entry or a duplicate is refused.
std::vector<std::string> ParseCountryList(std::string_view text);

enum class CountryFiles
{
    Names,   // a country folder holds a proto's names file (pack, check)
    Binary,  // or its binary (unpack)
};

// Direct subfolders of dir named by a known country code that hold, for at least one proto, the files asked for.
// Lower-cased and sorted.
std::vector<std::string> DetectCountries(const std::filesystem::path& dir, std::span<const Proto* const> protos, CountryFiles files);

// Where a client keeps its country folders: dir itself when it has any (with a binary), else dir/locale when that
// has them (clients often put them in <pack>/locale/<country>), else dir.
std::filesystem::path ClientLocaleRoot(const std::filesystem::path& dir, std::span<const Proto* const> protos);

// GUI Add language: dir/<folder>/<names file> of each proto with just the header (every name falls back to the root
// names until it is translated; a names file already there is kept), and the folder appended to "countries" in
// dir/eterproto.json when that is a list (true or no file: the folder is detected). Throws CountryError for a bad
// folder name, ConfigError when the config can't be read or written.
struct AddedCountry
{
    std::string folder;                          // normalized
    std::vector<std::filesystem::path> written;  // names files created
    bool listed = false;                         // appended to the "countries" list
};
AddedCountry AddCountry(const std::filesystem::path& dir, std::string_view folder, std::span<const Proto* const> protos);

// "country_names" of eterproto.json onto the profile's protos: the names file each country folder holds.
void ApplyCountryNames(Schema& schema, const AppConfig& config);

struct CountryMode
{
    std::vector<std::string> countries;   // empty: a plain single-folder run (or single)
    std::string single;                   // --country CC
    std::string note;                     // why a configured country mode fell back to a plain run
};

// Flags first (--no-countries, --country, --countries), then "countries" in the config (pack, unpack and check only).
// A listed country without a folder is an error; so is --countries on a folder with no country folders, while a
// configured true there makes a plain run with a note.
CountryMode ResolveCountryMode(const Options& options, const AppConfig& config, const std::filesystem::path& dir,
    std::span<const Proto* const> protos, CountryFiles files);

// Where a locale name came from.
enum class NameFrom
{
    Country,
    Root,
    Korean,
};

// The countries the GUI shows for a folder: detected unless "countries" says false (none) or lists them (those that
// have a folder).
// missing (optional) gets the listed countries that have no folder.
std::vector<std::string> GuiCountries(const AppConfig& config, const std::filesystem::path& dir, std::span<const Proto* const> protos,
    std::vector<std::string>* missing = nullptr);

// A country's names and the root names; nullopt when the file is not there.
struct NameLayers
{
    std::optional<NameMap> country;
    std::optional<NameMap> root;
};

// Throws std::runtime_error("cannot read <file>") for a names file that exists but can't be read.
NameLayers LoadNameLayers(const Proto& proto, const std::filesystem::path& dir, const std::string& country);

// Names that did not come from the country's own file.
struct FallbackCount
{
    std::size_t root = 0;
    std::size_t korean = 0;
    std::vector<std::uint32_t> vnums;   // in row order
};

// Sets every row's locale name: the country's line, else the root line, else the Korean name column. A line with an
// empty name counts as a name.
FallbackCount ApplyNameLayers(const Proto& proto, std::vector<Row>& rows, const NameLayers& layers);

// The code page a country's names use: its code's, else the workspace one.
unsigned CountryCodepage(std::string_view country, unsigned workspace);

}
