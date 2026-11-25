#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto::app {

enum class Format
{
    Text,
    Sql,
    Bin,
};

enum class Command
{
    Help,
    Pack,
    Unpack,
    Convert,
    Check,
    Diff,
    Sql,
    Gen,
    Lint,
    Import,
    Update,
    Version,
    InstallSkill,
    UninstallSkill,
    Profiles,
    Migrate,
};

struct Options
{
    Command command = Command::Help;
    std::string target;
    std::optional<Format> from;
    std::optional<Format> to;
    std::filesystem::path in = ".";
    std::filesystem::path out = ".";
    bool outGiven = false;
    std::filesystem::path other;
    std::optional<std::filesystem::path> schema;
    std::filesystem::path config = "eterproto.json";
    bool configGiven = false;
    bool lenient = false;
    bool allowEmpty = false;                                        // --allow-empty: write a file with no rows
    bool apply = false;
    bool alter = false;
    std::string structName;
    std::string bind;
    std::string ns;
    std::string include = "eterproto/Server.h";
    std::string statement;
    bool dryRun = false;
    bool noBackup = false;
    bool localSkill = false;
    bool json = false;
    std::vector<std::pair<std::string, std::string>> writeStructs; // --write-struct PROTO=STRUCT
    std::optional<std::string> compress;                            // --compress lzo|snappy
    std::string toProfile;                                          // migrate --to-profile
    std::optional<std::vector<std::string>> countries;              // --countries: empty = every country folder
    bool noCountries = false;                                       // --no-countries
    std::string country;                                            // --country CC
    std::string base;                                               // unpack --countries --base CC
    std::string namesBase;                                          // unpack --countries --names-base CC
};

struct ParseResult
{
    Options options;
    std::string error;
};

ParseResult ParseArgs(std::span<const std::string_view> args);
// pack (from txt), unpack (to txt), check (txt), convert txt <-> bin and update: the commands country mode exists for.
bool CountryModeAllowed(const Options& options);
std::string_view Usage();
// "eterproto-cli <version>\n"
std::string VersionLine();

}
