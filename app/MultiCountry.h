#pragma once

#include "Commands.h"

#include <eterproto/Schema.h>

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace eterproto::app {

struct CountryRunOptions
{
    std::filesystem::path in;
    std::filesystem::path out;                    // country mode: --out, else --in
    bool lenient = false;
    std::map<std::string, WriteOptions> writes;   // per proto name
    bool allowEmpty = false;                      // write files with no rows instead of refusing
};

// One proto of a country-mode run.
struct ProtoResult
{
    std::string proto;
    int exit = 0;
    Report report;
};

// The shared txt of every proto is loaded once, each country's names are applied and every binary is encoded in memory;
// only then are they written (<out>/<country>/<binary>, existing ones backed up) in one FileBatch. A data error in any
// proto writes nothing; an unreadable names file throws.
std::vector<ProtoResult> MultiPack(std::span<const Proto* const> protos, const std::vector<std::string>& countries, const CountryRunOptions& options);

struct UnpackOptions : CountryRunOptions
{
    std::string base;        // --base: empty picks the country with the most rows
    std::string namesBase;   // --names-base: empty means en, when there is one
    bool dryRun = false;     // report only, write nothing (the GUI's preview)
};

// Every country's binary -> the shared txt (the union of their rows), a full names file per country and the root names
// (from en or --names-base), all written in one FileBatch with backups. The differences go to the report.
std::vector<ProtoResult> MultiUnpack(std::span<const Proto* const> protos, const std::vector<std::string>& countries, const UnpackOptions& options);
// One country: when <out>/<txt> exists it is left alone and compared; only <out>/<country>/<names> is written.
// Without it, the txt is written from the country's rows too.
std::vector<ProtoResult> UnpackOneCountry(std::span<const Proto* const> protos, const std::string& country, const CountryRunOptions& options);

// check --countries / --country: the usual check of the shared txt, then a translation report per country (missing,
// untranslated, orphan, bad and duplicate names, fallbacks from another code page). Warnings only.
std::vector<ProtoResult> CheckCountries(std::span<const Proto* const> protos, const std::vector<std::string>& countries, const CountryRunOptions& options,
    unsigned workspaceCodepage);

struct CountryRows
{
    std::string country;
    std::vector<Row> rows;
};

struct UnionDifferences
{
    struct PerCountry
    {
        std::string country;
        std::vector<std::int64_t> missing;                         // shared vnums it lacks
        std::vector<std::int64_t> extra;                           // vnums it has that the base lacks
        std::map<std::string, std::vector<std::string>> changed;   // column -> "vnum: its value vs shared value"
        std::vector<std::int64_t> duplicates;                      // vnums it has more than once
    };
    std::vector<PerCountry> countries;   // in the order given
    std::vector<std::string> overlaps;   // "150~249 overlaps 100~199"
};

struct UnionResult
{
    std::string base;
    std::vector<Row> shared;
    UnionDifferences differences;
};

// The country with the most rows; ties go to en, then the first alphabetically.
std::string PickBase(const std::vector<CountryRows>& countries);
// The base's rows (its order and duplicates) plus every vnum it lacks, taken from the first country alphabetically
// that has it; sorted by vnum when the profile sorts binaries. Locale names are not compared; a vnum range's end is.
UnionResult UnionRows(const Proto& proto, const std::vector<CountryRows>& countries, const std::string& base);

}
