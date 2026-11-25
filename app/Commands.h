#pragma once

#include "Config.h"
#include "Transport.h"

#include <eterproto/Context.h>
#include <eterproto/Schema.h>
#include <eterproto/SqlText.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

struct Paths
{
    std::filesystem::path dir;
    const Proto* proto = nullptr;

    std::filesystem::path Bin() const;
    std::filesystem::path Text() const;
    std::filesystem::path Names() const;
    std::filesystem::path Sql() const;
};

// The text lines of a run plus the same results as data, for --json.
struct Report
{
    struct Issue
    {
        eterproto::Issue issue;
        std::string file;
    };

    struct Written
    {
        std::filesystem::path file;
        std::size_t rows = 0;
        std::string layout;                     // binaries only
        std::optional<Compression> compress;    // binaries only
    };

    struct Difference
    {
        std::int64_t key = 0;
        // "only_in_a", "only_in_b", "changed" (column, a, b) or "duplicate_in_a" / "duplicate_in_b" (count).
        std::string kind;
        std::string column;
        std::string a;
        std::string b;
        std::size_t count = 0;
    };

    // One country of a country-mode run.
    struct Country
    {
        std::string country;
        std::vector<Written> written;
        bool packed = false;          // pack: the fallback counts below apply
        std::size_t fromRoot = 0;     // names taken from the root names file
        std::size_t fromKorean = 0;   // names taken from the Korean name column
        // unpack: how this country differs from the shared rows
        std::vector<std::int64_t> missing;
        std::vector<std::int64_t> extra;
        std::vector<std::int64_t> duplicates;
        std::map<std::string, std::vector<std::string>> changed;
        // check: names the same as the root names, and names for vnums the txt doesn't have
        std::vector<std::int64_t> untranslated;
        std::vector<std::int64_t> orphans;
    };

    std::vector<std::string> lines;
    std::vector<Issue> issues;
    std::vector<Written> written;
    std::vector<Difference> differences;
    std::vector<Country> countries;
    std::vector<std::filesystem::path> backups;
    std::string base;                           // unpack --countries: the base country
    std::vector<std::string> overlaps;          // unpack --countries: vnum ranges that overlap
    std::size_t rows = 0;
    std::string layout;                         // the layout a binary was read with
    std::optional<Compression> compression;     // and its compression

    void Line(std::string text) { lines.push_back(std::move(text)); }
};

// What pack writes instead of the schema defaults; layout must be one of the proto's readable layouts.
struct WriteOptions
{
    const Layout* layout = nullptr;
    std::optional<Compression> compress;
};

// Zero rows is far more often an accident than a wish, and the file they would replace may be a good one.
inline constexpr std::string_view kNoRowsRefused = "no rows; nothing written (--allow-empty writes an empty file)";

SqlOptions SqlOptionsFor(const Proto& proto, const SqlConfig& config);
// noteMissingNames: say so when the names file is missing (country mode has its own report).
std::vector<Row> LoadText(const Proto& proto, const Paths& paths, Context& ctx, Report& report, bool noteMissingNames = true);
std::vector<Row> LoadSql(const Proto& proto, const SqlTransport& transport, const SqlConfig& config, Context& ctx);
std::vector<Row> LoadBin(const Proto& proto, const Paths& paths, Context& ctx, Report* report = nullptr);
// The same for a binary under any file name.
std::vector<Row> LoadBinFile(const Proto& proto, const std::filesystem::path& file, Context& ctx, Report* report = nullptr);
// Writes an output file, creating its folder first (--out may name a folder that does not exist yet).
bool WriteOutput(const std::filesystem::path& path, std::string_view content);
void SaveText(const Proto& proto, const std::vector<Row>& rows, const Paths& paths, Report& report);
// What SaveText writes: the txt, and the names file (needs a locale column).
std::string RenderText(const Proto& proto, const std::vector<Row>& rows);
std::string RenderNames(const Proto& proto, const std::vector<Row>& rows);
void SaveBin(const Proto& proto, std::vector<Row>& rows, const Paths& paths, Context& ctx, Report& report, const WriteOptions& options = {});
// The bytes SaveBin writes; written gets the layout and compression. Sorts rows when the schema says so.
std::string EncodeBin(const Proto& proto, std::vector<Row>& rows, Context& ctx, const WriteOptions& options, Report::Written& written);
void SaveSql(const Proto& proto, const std::vector<Row>& rows, const SqlConfig& config, const Paths& paths, const SqlTransport* applyWith, Report& report);
std::string SqlScript(const Proto& proto, const SqlConfig& config, bool alter);
void CheckRows(const Proto& proto, const std::vector<Row>& rows, Context& ctx);
// What encoding the txt rows would report (text cut, values too wide), without writing anything.
void CheckEncode(const Proto& proto, const std::vector<Row>& rows, Context& ctx);
// One warning per vnum that more than one row has.
void WarnDuplicateKeys(const Proto& proto, const std::vector<Row>& rows, Context& ctx);
std::size_t Diff(const Proto& proto, const std::vector<Row>& left, const std::vector<Row>& right, Report& report);

}
