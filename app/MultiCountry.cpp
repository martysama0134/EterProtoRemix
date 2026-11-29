#include "MultiCountry.h"
#include "Countries.h"
#include "FileBatch.h"
#include "Config.h"
#include "Codepage.h"

#include <eterproto/File.h>
#include <eterproto/TextRow.h>
#include <eterproto/Tsv.h>

#include <algorithm>
#include <set>
#include <stdexcept>

namespace eterproto::app {
namespace {

void AddIssues(const Context& ctx, std::size_t from, const std::string& source, Report& report)
{
    for (auto i = from; i < ctx.Issues().size(); ++i)
    {
        const auto& issue = ctx.Issues()[i];
        report.Line(std::string(issue.warning ? "warning: " : "error: ") + Describe(issue, source));
        report.issues.push_back({ issue, source });
    }
}

// "it/item_names.txt", with forward slashes whatever the platform.
std::string CountryFile(const std::string& country, const std::string& file)
{
    return country + "/" + file;
}

constexpr std::size_t kNoCountry = static_cast<std::size_t>(-1);

// One file waiting in the batch: which proto run and which country it belongs to (kNoCountry: a shared file).
struct Pending
{
    std::size_t run;
    std::size_t country;
    Report::Written written;
};

// The files of the batch that were written, and every backup made, into the reports.
void Record(std::vector<ProtoResult>& results, const std::vector<Pending>& pending, const BatchResult& done)
{
    for (const auto& file : pending)
    {
        auto& report = results[file.run].report;
        if (std::find(done.written.begin(), done.written.end(), file.written.file) != done.written.end())
        {
            report.Line(std::to_string(file.written.rows) + " rows -> " + PathToUtf8(file.written.file));
            report.written.push_back(file.written);
            if (file.country != kNoCountry)
                report.countries[file.country].written.push_back(file.written);
        }
        const auto prefix = PathToUtf8(file.written.file) + ".bak-";
        for (const auto& backup : done.backups)
            if (PathToUtf8(backup).starts_with(prefix))
            {
                report.Line("backup " + PathToUtf8(backup.filename()));
                report.backups.push_back(backup);
            }
    }
}

// Writes the batch (with backups). When a replacement fails, what was already written and backed up is still
// reported, and every proto exits 3.
void CommitAll(FileBatch& batch, std::vector<ProtoResult>& results, const std::vector<Pending>& pending)
{
    try
    {
        Record(results, pending, batch.Commit(true));
    }
    catch (const BatchError& error)
    {
        Record(results, pending, error.done);
        for (auto& result : results)
            result.exit = 3;
        if (!results.empty())
            results.front().report.Line(std::string("error: ") + error.what());
    }
}

void RefuseNoRows(const std::string& source, ProtoResult& result)
{
    const Issue issue{ 0, {}, {}, std::string(kNoRowsRefused) };
    result.report.Line("error: " + Describe(issue, source));
    result.report.issues.push_back({ issue, source });
    result.exit = 2;
}

// Encoding warnings of one country: those about its locale names name the country, its names file and the vnum; the
// others are the same for every country and are reported for the first one only.
void AddEncodeIssues(const Proto& proto, const Context& ctx, std::size_t from, const std::vector<Row>& rows, const std::string& country,
    bool first, const std::string& source, Report& report)
{
    const auto locale = proto.locale != kNoColumn ? proto.columns[proto.locale].Name() : std::string();
    for (auto i = from; i < ctx.Issues().size(); ++i)
    {
        auto issue = ctx.Issues()[i];
        if (locale.empty() || issue.column != locale)
        {
            if (first)
            {
                report.Line(std::string(issue.warning ? "warning: " : "error: ") + Describe(issue, source));
                report.issues.push_back({ issue, source });
            }
            continue;
        }
        const auto file = CountryFile(country, proto.CountryNames());
        auto where = file;
        if (issue.row >= 1 && issue.row <= rows.size())
            where += " vnum " + std::to_string(rows[issue.row - 1][proto.key].number);
        issue.row = 0;
        report.Line(std::string(issue.warning ? "warning: " : "error: ") + country + ": " + Describe(issue, where));
        report.issues.push_back({ issue, file });
    }
}

}

std::vector<ProtoResult> MultiPack(std::span<const Proto* const> protos, const std::vector<std::string>& countries, const CountryRunOptions& options)
{
    std::vector<ProtoResult> results;
    results.reserve(protos.size());
    FileBatch batch;
    std::vector<Pending> pending;
    auto stopped = false;
    for (const auto* const proto : protos)
    {
        auto& result = results.emplace_back();
        result.proto = proto->name;
        auto& report = result.report;
        const auto source = PathToUtf8(std::filesystem::path(PathFromUtf8(proto->txtFile)));
        Context ctx(options.lenient);
        std::vector<Row> shared;
        try
        {
            shared = LoadText(*proto, Paths{ options.in, proto }, ctx, report, false);
            WarnDuplicateKeys(*proto, shared, ctx);
        }
        catch (const ParseError& error)
        {
            AddIssues(ctx, 0, source, report);
            if (std::none_of(ctx.Issues().begin(), ctx.Issues().end(), [&](const Issue& issue) { return &issue == &ctx.StopIssue(); }))
            {
                report.Line("error: " + Describe(error.Detail(), source));
                report.issues.push_back({ error.Detail(), source });
            }
            result.exit = 2;
            stopped = true;
            continue;
        }
        report.rows = shared.size();
        AddIssues(ctx, 0, source, report);
        if (shared.empty() && !options.allowEmpty)
        {
            RefuseNoRows(source, result);
            stopped = true;
            continue;
        }

        const auto binary = Paths{ {}, proto }.Bin();
        const auto write = options.writes.find(proto->name);
        for (std::size_t c = 0; c < countries.size(); ++c)
        {
            const auto& country = countries[c];
            auto rows = shared;
            const auto layers = LoadNameLayers(*proto, options.in, country);
            const auto fallback = ApplyNameLayers(*proto, rows, layers);
            auto& entry = report.countries.emplace_back();
            entry.country = country;
            entry.packed = true;
            entry.fromRoot = fallback.root;
            entry.fromKorean = fallback.korean;
            if (!fallback.vnums.empty() && proto->locale != kNoColumn)
                report.Line("warning: " + country + ": " + std::to_string(fallback.vnums.size()) + " " + proto->name
                    + (fallback.vnums.size() == 1 ? " has" : "s have") + " no name in "
                    + CountryFile(country, proto->CountryNames()) + " (" + std::to_string(fallback.root) + " from " + proto->namesFile + ", "
                    + std::to_string(fallback.korean) + " Korean)");

            Context encode(options.lenient);
            auto& encodeCtx = c == 0 ? ctx : encode;
            const auto before = encodeCtx.Issues().size();
            const auto target = options.out / PathFromUtf8(country) / binary;
            Report::Written written{ target, rows.size() };
            try
            {
                batch.Add(target, EncodeBin(*proto, rows, encodeCtx, write != options.writes.end() ? write->second : WriteOptions{}, written));
            }
            catch (const ParseError& error)
            {
                report.Line(country + ": error: " + Describe(error.Detail(), source));
                report.issues.push_back({ error.Detail(), source });
                result.exit = 2;
                stopped = true;
                break;
            }
            AddEncodeIssues(*proto, encodeCtx, before, rows, country, c == 0, source, report);
            pending.push_back({ results.size() - 1, c, std::move(written) });
        }
    }
    if (stopped)
    {
        for (auto& result : results)
            result.report.Line(result.proto + ": nothing written (fix the errors or pass --lenient)");
        return results;
    }
    CommitAll(batch, results, pending);
    return results;
}

namespace {

constexpr std::size_t kShownVnums = 10;
constexpr std::size_t kShownValues = 5;

std::string Count(std::size_t n, const char* noun)
{
    return std::to_string(n) + " " + noun + (n == 1 ? "" : "s");
}

std::string First(const std::vector<std::int64_t>& vnums)
{
    std::string text;
    for (std::size_t i = 0; i < vnums.size() && i < kShownVnums; ++i)
        text += (i ? ", " : "") + std::to_string(vnums[i]);
    return text + (vnums.size() > kShownVnums ? ", ..." : "");
}

// The differences of one country as warning lines and as data on its report entry. reference: "the base" or the txt.
void ReportDifferences(const UnionDifferences::PerCountry& differences, const std::string& reference, Report& report, Report::Country& entry)
{
    const auto& country = differences.country;
    if (!differences.missing.empty())
        report.Line("warning: " + country + ": lacks " + Count(differences.missing.size(), "vnum") + " (first: " + First(differences.missing) + ")");
    if (!differences.extra.empty())
        report.Line("warning: " + country + ": " + Count(differences.extra.size(), "vnum") + " " + reference + " lacks (first: " + First(differences.extra) + ")");
    for (const auto& [column, values] : differences.changed)
    {
        std::string shown;
        for (std::size_t i = 0; i < values.size() && i < kShownValues; ++i)
            shown += (i ? ", " : "") + values[i];
        report.Line("warning: " + country + ": " + column + " differs in " + Count(values.size(), "row") + " (" + shown + (values.size() > kShownValues ? ", ..." : "") + ")");
    }
    if (!differences.duplicates.empty())
        report.Line("warning: " + country + ": " + Count(differences.duplicates.size(), "vnum") + " appear more than once (first: " + First(differences.duplicates) + ")");
    entry.missing = differences.missing;
    entry.extra = differences.extra;
    entry.duplicates = differences.duplicates;
    entry.changed = differences.changed;
}

std::vector<Row> LoadCountryBin(const Proto& proto, const std::filesystem::path& dir, const std::string& country, bool lenient, Report& report)
{
    Context ctx(lenient);
    auto rows = LoadBin(proto, Paths{ dir / PathFromUtf8(country), &proto }, ctx);
    AddIssues(ctx, 0, CountryFile(country, Paths{ {}, &proto }.Bin().generic_string()), report);
    return rows;
}

void StopAll(std::vector<ProtoResult>& results)
{
    for (auto& result : results)
        result.report.Line(result.proto + ": nothing written (fix the errors or pass --lenient)");
}

}

std::vector<ProtoResult> MultiUnpack(std::span<const Proto* const> protos, const std::vector<std::string>& countries, const UnpackOptions& options)
{
    std::vector<ProtoResult> results;
    results.reserve(protos.size());
    FileBatch batch;
    std::vector<Pending> pending;
    auto stopped = false;
    const auto add = [&](std::size_t run, std::size_t country, const std::filesystem::path& file, std::string content, std::size_t rows) {
        batch.Add(file, std::move(content));
        pending.push_back({ run, country, Report::Written{ file, rows } });
    };
    for (const auto* const proto : protos)
    {
        const auto run = results.size();
        auto& result = results.emplace_back();
        result.proto = proto->name;
        auto& report = result.report;
        const auto binary = Paths{ {}, proto }.Bin();

        std::vector<CountryRows> loaded;
        for (const auto& country : countries)
        {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(options.in / PathFromUtf8(country) / binary, ec))
            {
                report.Line(country + ": no " + PathToUtf8(binary));
                continue;
            }
            loaded.push_back({ country, LoadCountryBin(*proto, options.in, country, options.lenient, report) });
        }
        if (loaded.empty())
        {
            report.Line(proto->name + ": no country has " + PathToUtf8(binary));
            continue;
        }
        const auto among = [&](const std::string& country) {
            return std::any_of(loaded.begin(), loaded.end(), [&](const CountryRows& entry) { return entry.country == country; });
        };
        if (!options.base.empty() && !among(options.base))
            throw CountryError("--base " + options.base + " is not among the countries with " + PathToUtf8(binary));
        if (!options.namesBase.empty() && !among(options.namesBase))
            throw CountryError("--names-base " + options.namesBase + " is not among the countries with " + PathToUtf8(binary));

        const auto base = options.base.empty() ? PickBase(loaded) : options.base;
        const auto merged = UnionRows(*proto, loaded, base);
        if (merged.shared.empty() && !options.allowEmpty)
        {
            RefuseNoRows(PathToUtf8(binary), result);
            stopped = true;
            continue;
        }
        report.base = base;
        report.rows = merged.shared.size();
        const auto baseRows = std::find_if(loaded.begin(), loaded.end(), [&](const CountryRows& entry) { return entry.country == base; })->rows.size();
        report.Line(proto->name + ": base " + base + " (" + std::to_string(baseRows) + " rows), " + std::to_string(merged.shared.size()) + " shared rows from "
            + std::to_string(loaded.size()) + (loaded.size() == 1 ? " country" : " countries"));
        for (std::size_t c = 0; c < loaded.size(); ++c)
        {
            auto& entry = report.countries.emplace_back();
            entry.country = loaded[c].country;
            ReportDifferences(merged.differences.countries[c], "the base", report, entry);
        }
        for (const auto& overlap : merged.differences.overlaps)
            report.Line("warning: " + overlap);
        report.overlaps = merged.differences.overlaps;

        add(run, kNoCountry, options.out / PathFromUtf8(proto->txtFile), RenderText(*proto, merged.shared), merged.shared.size());
        if (proto->locale == kNoColumn)
            continue;
        const auto names = PathFromUtf8(proto->namesFile);
        for (std::size_t c = 0; c < loaded.size(); ++c)
            add(run, c, options.out / PathFromUtf8(loaded[c].country) / PathFromUtf8(proto->CountryNames()), RenderNames(*proto, loaded[c].rows),
                loaded[c].rows.size());
        const auto rootFrom = !options.namesBase.empty() ? options.namesBase : among("en") ? std::string("en") : std::string();
        if (rootFrom.empty())
        {
            report.Line("no en country: no root names file written (use --names-base)");
            continue;
        }
        const auto& rootRows = std::find_if(loaded.begin(), loaded.end(), [&](const CountryRows& entry) { return entry.country == rootFrom; })->rows;
        add(run, kNoCountry, options.out / names, RenderNames(*proto, rootRows), rootRows.size());
    }
    if (stopped)
    {
        StopAll(results);
        return results;
    }
    if (!options.dryRun)
        CommitAll(batch, results, pending);
    return results;
}

std::vector<ProtoResult> UnpackOneCountry(std::span<const Proto* const> protos, const std::string& country, const CountryRunOptions& options)
{
    std::vector<ProtoResult> results;
    results.reserve(protos.size());
    FileBatch batch;
    std::vector<Pending> pending;
    auto stopped = false;
    for (const auto* const proto : protos)
    {
        const auto run = results.size();
        auto& result = results.emplace_back();
        result.proto = proto->name;
        auto& report = result.report;
        // A country counts per proto: one without this binary skips it.
        const auto binary = Paths{ {}, proto }.Bin();
        std::error_code missing;
        if (!std::filesystem::is_regular_file(options.in / PathFromUtf8(country) / binary, missing))
        {
            report.Line(country + ": no " + PathToUtf8(binary));
            continue;
        }
        auto rows = LoadCountryBin(*proto, options.in, country, options.lenient, report);
        if (rows.empty() && !options.allowEmpty)
        {
            RefuseNoRows(PathToUtf8(binary), result);
            stopped = true;
            continue;
        }
        report.rows = rows.size();
        auto& entry = report.countries.emplace_back();
        entry.country = country;

        const Paths out{ options.out, proto };
        std::error_code ec;
        if (std::filesystem::exists(out.Text(), ec))
        {
            // The shared txt stays as it is; only how this country differs from it is reported.
            const auto source = PathToUtf8(PathFromUtf8(proto->txtFile));
            Context ctx(options.lenient);
            std::vector<Row> shared;
            try
            {
                shared = LoadText(*proto, out, ctx, report, false);
            }
            catch (const ParseError&)
            {
                AddIssues(ctx, 0, source, report);
                result.exit = 2;
                stopped = true;
                continue;
            }
            AddIssues(ctx, 0, source, report);
            const auto merged = UnionRows(*proto, { CountryRows{ {}, std::move(shared) }, CountryRows{ country, rows } }, {});
            ReportDifferences(merged.differences.countries[1], source, report, entry);
        }
        else
        {
            batch.Add(out.Text(), RenderText(*proto, rows));
            pending.push_back({ run, kNoCountry, Report::Written{ out.Text(), rows.size() } });
        }
        if (proto->locale == kNoColumn)
            continue;
        const auto names = options.out / PathFromUtf8(country) / PathFromUtf8(proto->CountryNames());
        batch.Add(names, RenderNames(*proto, rows));
        pending.push_back({ run, 0, Report::Written{ names, rows.size() } });
    }
    if (stopped)
    {
        StopAll(results);
        return results;
    }
    CommitAll(batch, results, pending);
    return results;
}

namespace {

// A names file as check reads it: nullopt when absent.
std::optional<NamesRead> ReadNamesFile(const std::filesystem::path& file)
{
    std::error_code ec;
    if (!std::filesystem::exists(file, ec))
        return std::nullopt;
    const auto table = TsvTable::Load(file);
    if (!table)
        throw std::runtime_error("cannot read " + PathToUtf8(file));
    return ReadNamesDetailed(*table);
}

bool HighBytes(std::string_view text)
{
    return std::any_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
}

}

std::vector<ProtoResult> CheckCountries(std::span<const Proto* const> protos, const std::vector<std::string>& countries, const CountryRunOptions& options,
    unsigned workspaceCodepage)
{
    std::vector<ProtoResult> results;
    for (const auto* const proto : protos)
    {
        auto& result = results.emplace_back();
        result.proto = proto->name;
        auto& report = result.report;
        const auto source = PathToUtf8(PathFromUtf8(proto->txtFile));
        Context ctx(options.lenient);
        std::vector<Row> rows;
        try
        {
            rows = LoadText(*proto, Paths{ options.in, proto }, ctx, report, false);
            CheckEncode(*proto, rows, ctx);
            WarnDuplicateKeys(*proto, rows, ctx);
            if (rows.empty())
                ctx.Warn({}, "no rows");
        }
        catch (const ParseError&)
        {
            AddIssues(ctx, 0, source, report);
            result.exit = 2;
            continue;
        }
        AddIssues(ctx, 0, source, report);
        report.rows = rows.size();
        report.Line(proto->name + ": " + std::to_string(rows.size()) + " rows checked, " + std::to_string(ctx.Issues().size()) + " issues");
        result.exit = std::any_of(ctx.Issues().begin(), ctx.Issues().end(), [](const Issue& issue) { return !issue.warning; }) ? 2 : 0;
        if (proto->locale == kNoColumn)
            continue;

        const auto& names = proto->namesFile;
        const auto root = ReadNamesFile(options.in / PathFromUtf8(names));
        std::map<std::string, std::optional<NamesRead>> files;
        for (const auto& country : countries)
            files[country] = ReadNamesFile(options.in / PathFromUtf8(country) / PathFromUtf8(proto->CountryNames()));
        // The root names are usually a copy of one country (en): that one is not "untranslated".
        std::string rootSource;
        if (root)
            for (const auto& [country, file] : files)
                if (file && file->names == root->names && (rootSource.empty() || country == "en"))
                    rootSource = country;

        std::set<std::int64_t> shared;
        for (const auto& row : rows)
            shared.insert(row[proto->key].number);
        for (const auto& country : countries)
        {
            const auto& file = files[country];
            const auto where = CountryFile(country, proto->CountryNames());
            const auto codepage = CountryCodepage(country, workspaceCodepage);
            const auto warn = [&](const std::string& message) {
                report.Line("warning: " + country + ": " + message);
                report.issues.push_back({ Issue{ 0, {}, {}, message, true }, where });
            };
            const auto has = [](const std::optional<NamesRead>& names, std::int64_t vnum) -> const std::string* {
                if (!names)
                    return nullptr;
                const auto found = names->names.find(static_cast<std::uint32_t>(vnum));
                return found == names->names.end() ? nullptr : &found->second;
            };

            std::vector<std::int64_t> missing, untranslated, orphans, otherCodepage;
            std::size_t fromRoot = 0;
            std::set<std::int64_t> seen;
            for (const auto& row : rows)
            {
                const auto vnum = row[proto->key].number;
                if (!seen.insert(vnum).second)
                    continue;
                const auto* const own = has(file, vnum);
                const auto* const fallback = has(root, vnum);
                if (!own)
                {
                    missing.push_back(vnum);
                    fromRoot += fallback ? 1 : 0;
                    const auto fallbackCodepage = fallback ? workspaceCodepage : 949u;
                    const auto& text = fallback ? *fallback : row[proto->localeFallback].text;
                    if (fallbackCodepage != codepage && HighBytes(text))
                        otherCodepage.push_back(vnum);
                    continue;
                }
                if (country != rootSource && fallback && !own->empty() && !fallback->empty()
                    && DecodeToUtf8(*own, codepage) == DecodeToUtf8(*fallback, workspaceCodepage))
                    untranslated.push_back(vnum);
            }
            if (file)
            {
                std::vector<std::int64_t> sorted;
                for (const auto& [vnum, name] : file->names)
                    if (!shared.count(vnum))
                        sorted.push_back(vnum);
                std::sort(sorted.begin(), sorted.end());
                orphans = std::move(sorted);
            }

            const auto plural = [](std::size_t n, const char* one, const char* many) { return n == 1 ? std::string(one) : std::string(many); };
            if (!missing.empty())
                warn(Count(missing.size(), proto->name.c_str()) + plural(missing.size(), " has", " have") + " no name in " + where + " (" + std::to_string(fromRoot)
                    + " from " + names + ", " + std::to_string(missing.size() - fromRoot) + " Korean; first: " + First(missing) + ")");
            if (!untranslated.empty())
                warn(Count(untranslated.size(), "name") + plural(untranslated.size(), " is", " are") + " the same as " + names + " (likely untranslated; first: "
                    + First(untranslated) + ")");
            if (!orphans.empty())
                warn(Count(orphans.size(), "name") + " for vnums not in " + source + " (first: " + First(orphans) + ")");
            if (file && !file->badRows.empty())
            {
                std::string list;
                for (const auto row : file->badRows)
                    list += (list.empty() ? "" : ", ") + std::to_string(row);
                warn(plural(file->badRows.size(), "row ", "rows ") + list + " of " + where + plural(file->badRows.size(), " has", " have") + " no valid vnum");
            }
            if (file && !file->duplicates.empty())
            {
                std::vector<std::int64_t> duplicates(file->duplicates.begin(), file->duplicates.end());
                warn(Count(duplicates.size(), "vnum") + plural(duplicates.size(), " appears", " appear") + " more than once in " + where + " (first: " + First(duplicates) + ")");
            }
            if (!otherCodepage.empty())
                warn(Count(otherCodepage.size(), "fallback name") + plural(otherCodepage.size(), " comes", " come")
                    + " from a file with another code page and may show wrong letters (first: " + First(otherCodepage) + ")");

            // The full lists, for --json.
            auto& entry = report.countries.emplace_back();
            entry.country = country;
            entry.missing = std::move(missing);
            entry.untranslated = std::move(untranslated);
            entry.orphans = std::move(orphans);
            if (file)
                entry.duplicates.assign(file->duplicates.begin(), file->duplicates.end());
        }
    }
    return results;
}

std::string PickBase(const std::vector<CountryRows>& countries)
{
    const CountryRows* best = nullptr;
    for (const auto& entry : countries)
    {
        if (!best || entry.rows.size() > best->rows.size())
        {
            best = &entry;
            continue;
        }
        if (entry.rows.size() < best->rows.size() || best->country == "en")
            continue;
        if (entry.country == "en" || entry.country < best->country)
            best = &entry;
    }
    return best ? best->country : std::string();
}

UnionResult UnionRows(const Proto& proto, const std::vector<CountryRows>& countries, const std::string& base)
{
    UnionResult result;
    result.base = base;
    const auto key = proto.key;
    const auto vnumOf = [key](const Row& row) { return row[key].number; };
    const auto* const baseRows = [&]() -> const CountryRows* {
        for (const auto& entry : countries)
            if (entry.country == base)
                return &entry;
        return nullptr;
    }();
    if (!baseRows)
        throw std::runtime_error("base country " + base + " is not among the countries");

    // The shared rows: the base's, then what it lacks, from the countries in alphabetical order.
    result.shared = baseRows->rows;
    std::set<std::int64_t> baseVnums;
    for (const auto& row : baseRows->rows)
        baseVnums.insert(vnumOf(row));
    auto sharedVnums = baseVnums;
    std::vector<const CountryRows*> alphabetical;
    for (const auto& entry : countries)
        alphabetical.push_back(&entry);
    std::sort(alphabetical.begin(), alphabetical.end(), [](const CountryRows* a, const CountryRows* b) { return a->country < b->country; });
    for (const auto* const entry : alphabetical)
        for (const auto& row : entry->rows)
            if (sharedVnums.insert(vnumOf(row)).second)
                result.shared.push_back(row);
    if (proto.binary && proto.binary->sort)
        std::stable_sort(result.shared.begin(), result.shared.end(), [&](const Row& a, const Row& b) { return vnumOf(a) < vnumOf(b); });

    std::map<std::int64_t, const Row*> sharedRow;
    for (const auto& row : result.shared)
        sharedRow.try_emplace(vnumOf(row), &row);
    const auto cell = [&](std::size_t column, const Row& row) {
        std::string text;
        WriteCell(proto.columns[column], row, row[column], text);
        return text;
    };

    for (const auto& entry : countries)
    {
        auto& out = result.differences.countries.emplace_back();
        out.country = entry.country;
        std::map<std::int64_t, std::size_t> seen;
        for (const auto& row : entry.rows)
            if (++seen[vnumOf(row)] == 2)
                out.duplicates.push_back(vnumOf(row));
        for (const auto& [vnum, row] : sharedRow)
            if (!seen.count(vnum))
                out.missing.push_back(vnum);
        std::set<std::int64_t> compared;
        for (const auto& row : entry.rows)
        {
            const auto vnum = vnumOf(row);
            if (!baseVnums.count(vnum) && std::find(out.extra.begin(), out.extra.end(), vnum) == out.extra.end())
                out.extra.push_back(vnum);
            if (!compared.insert(vnum).second)
                continue;
            const auto& shared = *sharedRow.at(vnum);
            for (std::size_t c = 0; c < proto.columns.size(); ++c)
            {
                if (c == proto.locale || !proto.columns[c].InText())
                    continue;
                const auto mine = cell(c, row);
                const auto theirs = cell(c, shared);
                if (mine != theirs)
                    out.changed[proto.columns[c].Name()].push_back(std::to_string(vnum) + ": " + mine + " vs " + theirs);
            }
        }
    }

    // Item vnum ranges that overlap another row's range.
    if (proto.columns[key].kind == Kind::VnumRange)
    {
        std::vector<const Row*> byStart;
        for (const auto& row : result.shared)
            byStart.push_back(&row);
        std::stable_sort(byStart.begin(), byStart.end(), [&](const Row* a, const Row* b) { return vnumOf(*a) < vnumOf(*b); });
        const Row* widest = nullptr;
        for (const auto* const row : byStart)
        {
            const auto end = vnumOf(*row) + (*row)[key].extra;
            if (widest && vnumOf(*row) <= vnumOf(*widest) + (*widest)[key].extra && vnumOf(*row) != vnumOf(*widest))
                result.differences.overlaps.push_back(cell(key, *row) + " overlaps " + cell(key, *widest));
            if (!widest || end > vnumOf(*widest) + (*widest)[key].extra)
                widest = row;
        }
    }
    return result;
}

}
