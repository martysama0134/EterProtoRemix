#pragma once

#include <eterproto/File.h>

#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

class ConfigError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

struct SqlConfig
{
    std::string via = "local";
    std::string host;
    std::string cli;
    std::string database;
    std::string tablePostfix;
    std::string localeColumn = "locale_name";
    std::string charset = "latin1";
    bool setsByName = false;
    bool vnumRangeColumn = false;
    std::string defaultsFile;
    std::vector<std::string> sshOptions;
};

// What "write" sets for one proto of one profile; empty / nullopt keep the schema's choice.
struct WriteOverride
{
    std::string structName;
    std::optional<std::string> compress;
};

// "countries": true (every detected country folder), a list, or false.
struct CountriesSetting
{
    bool on = false;
    std::vector<std::string> list;   // empty with on: detect
};

struct AppConfig
{
    std::filesystem::path schema;      // schemaRef joined to schemaBase (meaningful when it is a path)
    std::string schemaRef;             // "schema" as written: a profile name or a path
    std::filesystem::path schemaBase;  // folder of the file that set "schema"
    std::optional<SqlConfig> sql;
    unsigned codepage = 1252;
    std::string country;               // when "codepage" was a locale country code
    bool foldRomanian = false;         // "ro": write ș ț as the 1250 cedilla letters
    std::map<std::string, std::map<std::string, WriteOverride>> write; // profile -> proto -> override
    std::optional<CountriesSetting> countries;                          // nullopt: absent or null
    std::filesystem::path countriesSource;                              // the file that set "countries"
    // "countries_out": where pack --countries puts <country>/item_proto when --out is not given (a client's
    // <pack>/locale, say); relative to the file that set it.
    std::optional<std::filesystem::path> countriesOut;
    // "countries_base": the default language (its names are the root names); en when absent.
    std::string countriesBase;
    // "country_names": proto -> the names file inside a country folder ("item_names_orig.txt"); absent: the profile's.
    std::map<std::string, std::string> countryNames;
    const std::string& CountriesBase() const { static const std::string en = "en"; return countriesBase.empty() ? en : countriesBase; }
    std::vector<std::filesystem::path> sources;                         // files read, highest priority first
};

std::filesystem::path PathFromUtf8(const std::string& text);
using eterproto::PathToUtf8;
AppConfig ParseConfig(std::string_view json, const std::filesystem::path& baseDir);
AppConfig LoadConfig(const std::filesystem::path& path);

unsigned CodepageForCountry(std::string_view country);
// The code page of a known locale country (case-insensitive), nullopt for any other name.
std::optional<unsigned> FindCountryCodepage(std::string_view country);
bool IsKnownCountry(std::string_view country);

// The eterproto.json files a run reads, lowest priority first: the user profile, the exe folder, the working folder,
// the --in folder (if different) and an explicit --config.
std::vector<std::filesystem::path> ConfigLayers(const std::filesystem::path& userProfile, const std::filesystem::path& exeDir,
    const std::filesystem::path& cwd, const std::filesystem::path& in, const std::optional<std::filesystem::path>& explicitConfig);

// Merges the layers that exist as JSON (objects key by key, null clears an inherited value), then validates once.
// Relative paths resolve against the file that set them; sql.defaults_file only when the client is local.
AppConfig LoadLayeredConfig(const std::vector<std::filesystem::path>& layers);

}
