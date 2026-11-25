#include "Cli.h"
#include "Codepage.h"
#include "Commands.h"
#include "Config.h"
#include "Countries.h"
#include "Gen.h"
#include "Import.h"
#include "JsonWriter.h"
#include "Migrate.h"
#include "MultiCountry.h"
#include "Profiles.h"
#include "Workspace.h"
#include "WriteSettings.h"
#include "Skill.h"
#include "Statement.h"
#include "Subprocess.h"
#include "TextSource.h"

#include <eterproto/File.h>
#include <eterproto/Schema.h>
#include <eterproto/TextRow.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using eterproto::app::Command;
using eterproto::app::Format;
using eterproto::app::JsonWriter;
using eterproto::app::Options;
using eterproto::app::Paths;
using eterproto::app::Report;
using eterproto::app::SqlConfig;
using eterproto::app::SqlTransport;

class UsageError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// What the run resolved, for lint and --json.
struct RunInfo
{
    const eterproto::app::LoadedProfile* profile = nullptr;
    bool defaulted = false;
    std::vector<std::filesystem::path> sources;
    std::string toProfile; // migrate
};

std::string ChainText(const eterproto::app::LoadedProfile& profile)
{
    std::string text = profile.chain.front().name;
    for (std::size_t i = 1; i < profile.chain.size(); ++i)
        text += (i == 1 ? " (extends " : ", ") + profile.chain[i].name;
    return profile.chain.size() > 1 ? text + ")" : text;
}

std::vector<const eterproto::Proto*> Targets(const eterproto::Schema& schema, const std::string& target)
{
    std::vector<const eterproto::Proto*> protos;
    if (target == "all")
    {
        for (const auto& proto : schema.Protos())
            protos.push_back(&proto);
        return protos;
    }
    if (const auto* const proto = schema.FindProto(target))
        return { proto };
    std::string known;
    for (const auto& proto : schema.Protos())
        known += proto.name + ", ";
    throw UsageError("unknown proto \"" + target + "\" (schema has: " + known + "all)");
}

std::string SourceName(const Paths& paths, Format format)
{
    switch (format)
    {
    case Format::Text:
        return eterproto::PathToUtf8(paths.Text().filename());
    case Format::Sql:
        return paths.proto->sqlTable + " (sql)";
    default:
        return eterproto::PathToUtf8(paths.Bin().filename());
    }
}

// (txt columns, sql columns)
std::pair<std::size_t, std::size_t> ColumnCounts(const eterproto::Proto& proto)
{
    std::size_t txt = 0;
    std::size_t sql = 0;
    for (const auto& column : proto.columns)
    {
        txt += column.InText() ? 1 : 0;
        sql += column.InSql() ? 1 : 0;
    }
    return { txt, sql };
}

const char* ContainerName(const eterproto::Proto& proto)
{
    return proto.binary->container == eterproto::Container::Item ? "MIPX" : "MMPT";
}

std::string LintReport(const eterproto::Schema& schema, const std::string& label)
{
    std::string text = label + ": " + std::to_string(schema.Tokens().size()) + " token tables, " + std::to_string(schema.Layouts().size()) + " structs\n";
    for (const auto& proto : schema.Protos())
    {
        const auto [txt, sql] = ColumnCounts(proto);
        text += proto.name + ": " + std::to_string(proto.columns.size()) + " columns (" + std::to_string(txt) + " txt, " + std::to_string(sql) + " sql), "
            + std::to_string(proto.rules.size()) + " rules";
        if (proto.binary)
        {
            text += std::string(", binary ") + ContainerName(proto) + " " + proto.binary->layout->name + " (" + std::to_string(proto.binary->layout->size) + " bytes)";
            for (const auto* const layout : proto.binary->readAlso)
                text += ", reads " + layout->name + " (" + std::to_string(layout->size) + ")";
        }
        if (proto.server)
            text += ", server " + proto.server->name;
        text += '\n';
    }
    return text;
}

void ReportIssues(const eterproto::Context& ctx, std::size_t from, std::size_t to, const std::string& source, Report& report)
{
    for (auto i = from; i < to; ++i)
    {
        const auto& issue = ctx.Issues()[i];
        report.Line(std::string(issue.warning ? "warning: " : "error: ") + eterproto::Describe(issue, source));
        report.issues.push_back({ issue, source });
    }
}

int Run(const eterproto::Proto& proto, const Options& options, const std::optional<SqlConfig>& sql, const std::filesystem::path& exeDir,
    const eterproto::app::WriteOptions& write, Report& report)
{
    eterproto::Context ctx(options.lenient);
    const Paths in{ options.in, &proto };
    const Paths out{ options.out, &proto };
    const auto sqlConfig = sql.value_or(SqlConfig{});
    const auto transport = [&] {
        if (!sql)
            throw UsageError("SQL needs an \"sql\" section in eterproto.json (see eterproto.json.sample)");
        return SqlTransport(*sql, exeDir);
    };

    auto source = SourceName(in, options.from.value_or(Format::Text));
    std::size_t reported = 0;
    try
    {
        if (options.command == Command::Diff)
        {
            const Paths right{ options.other, &proto };
            const auto load = [&](const Paths& paths) {
                return *options.from == Format::Text ? eterproto::app::LoadText(proto, paths, ctx, report) : eterproto::app::LoadBin(proto, paths, ctx, &report);
            };
            const auto differences = eterproto::app::Diff(proto, load(in), load(right), report);
            report.Line(proto.name + ": " + std::to_string(differences) + " differences");
            return differences == 0 ? 0 : 4;
        }

        std::vector<eterproto::Row> rows;
        switch (*options.from)
        {
        case Format::Text:
            rows = eterproto::app::LoadText(proto, in, ctx, report);
            break;
        case Format::Sql:
            rows = eterproto::app::LoadSql(proto, transport(), sqlConfig, ctx);
            break;
        case Format::Bin:
            rows = eterproto::app::LoadBin(proto, in, ctx, &report);
            break;
        }
        // txt cells were checked against the tokens while parsing; binary and SQL values arrive as plain numbers.
        if (options.command == Command::Check && *options.from != Format::Text)
            eterproto::app::CheckRows(proto, rows, ctx);
        // The same warnings and errors pack gives, so a clean check means a clean pack.
        if (options.command == Command::Check && *options.from == Format::Text)
            eterproto::app::CheckEncode(proto, rows, ctx);
        eterproto::app::WarnDuplicateKeys(proto, rows, ctx);
        if (rows.empty() && options.command == Command::Check)
            ctx.Warn({}, "no rows");
        else if (rows.empty() && !options.allowEmpty)
        {
            ctx.Fail({}, std::string(eterproto::app::kNoRowsRefused), true);
            throw eterproto::ParseError(ctx.StopIssue());
        }
        report.rows = rows.size();
        const auto loadIssues = ctx.Issues().size();
        ReportIssues(ctx, 0, loadIssues, source, report);
        reported = loadIssues;
        source = SourceName(out, options.to.value_or(Format::Text));
        const auto hasErrors = std::any_of(ctx.Issues().begin(), ctx.Issues().end(), [](const eterproto::Issue& issue) { return !issue.warning; });

        if (options.command == Command::Check)
        {
            report.Line(proto.name + ": " + std::to_string(rows.size()) + " rows checked, " + std::to_string(loadIssues) + " issues");
            return hasErrors ? 2 : 0;
        }

        switch (*options.to)
        {
        case Format::Text:
            eterproto::app::SaveText(proto, rows, out, report);
            break;
        case Format::Bin:
            eterproto::app::SaveBin(proto, rows, out, ctx, report, write);
            break;
        case Format::Sql:
        {
            std::optional<SqlTransport> applyWith;
            if (options.apply)
                applyWith.emplace(transport());
            eterproto::app::SaveSql(proto, rows, sqlConfig, out, applyWith ? &*applyWith : nullptr, report);
            break;
        }
        }
        ReportIssues(ctx, loadIssues, ctx.Issues().size(), source, report);
        if (!ctx.Issues().empty())
            report.Line(proto.name + ": " + std::to_string(ctx.Issues().size()) + " issues");
        return 0;
    }
    catch (const eterproto::ParseError& error)
    {
        // The issues recorded before the stop often explain it.
        for (auto i = reported; i < ctx.Issues().size(); ++i)
            if (&ctx.Issues()[i] != &ctx.StopIssue())
                ReportIssues(ctx, i, i + 1, source, report);
        report.Line("error: " + eterproto::Describe(error.Detail(), source));
        report.issues.push_back({ error.Detail(), source });
        return 2;
    }
}

// For "all": a data (2) or IO (3) error must not be hidden by another proto's diff result (4).
int WorseExit(int a, int b)
{
    const auto rank = [](int code) { return code == 4 ? 1 : code == 0 ? 0 : code + 1; };
    return rank(a) >= rank(b) ? a : b;
}

void Print(const Report& report)
{
    for (const auto& line : report.lines)
        std::cout << line << '\n';
}

// One proto of pack, unpack, convert, check or diff.
struct ProtoRun
{
    std::string name;
    int exit = -1; // until Run returns
    Report report;
};

void Print(const std::vector<ProtoRun>& runs)
{
    for (const auto& run : runs)
        Print(run.report);
}

std::string ShowValue(const eterproto::Proto& proto, const eterproto::Row& row, std::size_t column, const eterproto::Value& value,
    const eterproto::app::Unknown& unknown, const eterproto::app::Codepages& codepages, bool quoteText = true)
{
    const auto& c = proto.columns[column];
    if (c.kind == eterproto::Kind::Text || c.kind == eterproto::Kind::LocaleName)
    {
        const auto text = eterproto::app::DecodeToUtf8(value.text, codepages.For(c.kind));
        return quoteText ? "'" + text + "'" : text;
    }
    if (!unknown.empty() && c.kind != eterproto::Kind::Flags)
        return unknown.front();
    std::string out;
    if (unknown.empty() || value.number != 0)
        eterproto::WriteCell(c, row, value, out);
    for (const auto& name : unknown)
    {
        if (!out.empty())
            out += c.style.join;
        out += name;
    }
    return out;
}

constexpr std::size_t kShownChanges = 20;

// What update did, for --json; the text output lists only the first kShownChanges changes.
struct UpdateResult
{
    struct Change
    {
        std::int64_t key = 0;
        std::string column;
        std::string before;
        std::string after;
        bool clamped = false;
    };

    struct Saved
    {
        std::filesystem::path file;
        std::filesystem::path backup;
    };

    std::string proto;
    std::size_t rowsMatched = 0;
    std::size_t clamped = 0;
    std::vector<Change> changes;
    std::vector<Saved> saved;
    std::string error;
};

int RunUpdate(const eterproto::Schema& schema, const Options& options, const eterproto::app::AppConfig& config, Report& report, UpdateResult& result)
{
    std::size_t position = 0;
    const auto name = eterproto::app::StatementProto(options.statement, &position);
    const auto* const proto = schema.FindProto(name);
    if (!proto)
    {
        std::string known;
        for (const auto& each : schema.Protos())
            known += (known.empty() ? "" : ", ") + each.name;
        throw eterproto::app::StatementError(position, "unknown proto \"" + name + "\" (schema has: " + known + ")");
    }
    result.proto = proto->name;
    // --country CC: that country's names over the root names, in its code page.
    const auto& country = options.country;
    if (!country.empty() && !std::filesystem::is_directory(options.in / eterproto::app::PathFromUtf8(country)))
        throw UsageError("no folder " + eterproto::PathToUtf8(options.in / eterproto::app::PathFromUtf8(country)));
    auto source = country.empty() ? eterproto::app::TextSource::Open(*proto, options.in)
                                  : eterproto::app::TextSource::Open(*proto, options.in,
                                        { options.in / eterproto::app::PathFromUtf8(country) / eterproto::app::PathFromUtf8(proto->namesFile),
                                          options.in / eterproto::app::PathFromUtf8(proto->namesFile) });
    const auto file = eterproto::PathToUtf8(std::filesystem::path(proto->txtFile));
    auto errors = false;
    for (const auto& issue : source.Issues())
    {
        errors = errors || !issue.warning;
        report.Line(std::string(issue.warning ? "warning: " : "error: ") + eterproto::Describe(issue, file));
        report.issues.push_back({ issue, file });
    }
    if (errors && !options.lenient)
    {
        result.error = proto->name + ": the txt has errors; fix them or pass --lenient (unknown tokens are kept as they are)";
        report.Line(result.error);
        return 2;
    }

    const eterproto::app::Codepages codepages = country.empty() ? eterproto::app::Codepages{ 949, config.codepage, config.foldRomanian }
                                                                : eterproto::app::Codepages{ 949, eterproto::app::CountryCodepage(country, config.codepage), country == "ro" };
    auto& table = source.Table();
    const eterproto::app::Update update(options.statement, table, codepages);
    const auto preview = update.Plan(table);
    result.rowsMatched = preview.rowsMatched;
    result.clamped = preview.clampedCount;
    report.Line(proto->name + ": " + std::to_string(preview.rowsMatched) + " rows match, " + std::to_string(preview.changes.size()) + " cells change, "
        + std::to_string(preview.clampedCount) + " clamped");
    for (std::size_t i = 0; i < preview.changes.size(); ++i)
    {
        const auto& change = preview.changes[i];
        const auto& row = table.At(change.row);
        const auto& column = proto->columns[change.column].Name();
        result.changes.push_back({ proto->key != eterproto::kNoColumn ? row[proto->key].number : 0, column,
            ShowValue(*proto, row, change.column, change.before, change.unknownBefore, codepages, false),
            ShowValue(*proto, row, change.column, change.after, change.unknownAfter, codepages, false), change.clamped });
        if (i >= kShownChanges)
            continue;
        std::string line = "  ";
        if (proto->key != eterproto::kNoColumn)
            line += proto->columns[proto->key].Name() + " " + table.FormatCell(change.row, proto->key) + "  ";
        line += column + " " + ShowValue(*proto, row, change.column, change.before, change.unknownBefore, codepages) + " -> "
            + ShowValue(*proto, row, change.column, change.after, change.unknownAfter, codepages);
        if (change.clamped)
            line += " (clamped)";
        report.Line(line);
    }
    if (preview.changes.size() > kShownChanges)
        report.Line("  ... " + std::to_string(preview.changes.size() - kShownChanges) + " more");
    if (options.dryRun)
    {
        report.Line("dry run: nothing written");
        return 0;
    }
    if (preview.changes.empty())
        return 0;

    update.Apply(table, preview);
    eterproto::app::SaveOptions save;
    save.backup = !options.noBackup;
    const auto saved = source.Save(save);
    for (std::size_t i = 0; i < saved.written.size(); ++i)
    {
        std::string line = "saved " + eterproto::PathToUtf8(saved.written[i].filename());
        auto& entry = result.saved.emplace_back(UpdateResult::Saved{ saved.written[i], {} });
        if (i < saved.backups.size())
        {
            line += " (backup " + eterproto::PathToUtf8(saved.backups[i].filename()) + ")";
            entry.backup = saved.backups[i];
        }
        report.Line(line);
    }
    return 0;
}

const char* CommandName(Command command)
{
    switch (command)
    {
    case Command::Pack: return "pack";
    case Command::Unpack: return "unpack";
    case Command::Convert: return "convert";
    case Command::Check: return "check";
    case Command::Diff: return "diff";
    case Command::Update: return "update";
    case Command::Lint: return "lint";
    case Command::Version: return "version";
    case Command::Migrate: return "migrate";
    default: return "other";
    }
}

void WriteIssues(JsonWriter& json, const std::vector<Report::Issue>& issues)
{
    json.Key("issues").Array();
    for (const auto& [issue, file] : issues)
    {
        json.Object().Key("severity").Value(issue.warning ? "warning" : "error").Key("file").Value(file);
        if (issue.row)
            json.Key("row").Value(issue.row);
        if (!issue.column.empty())
            json.Key("column").Value(issue.column);
        if (!issue.token.empty())
            json.Key("token").Value(issue.token);
        json.Key("message").Value(issue.message).End();
    }
    json.End();
}

void WriteMessages(JsonWriter& json, const std::vector<std::string>& lines)
{
    json.Key("messages").Array();
    for (const auto& line : lines)
        json.Value(line);
    json.End();
}

void WriteRun(JsonWriter& json, Command command, const ProtoRun& run)
{
    const auto& report = run.report;
    json.Object().Key("proto").Value(run.name).Key("exit").Value(run.exit);
    if (command != Command::Diff)
        json.Key("rows").Value(report.rows);
    if (!report.layout.empty())
        json.Key("layout").Value(report.layout);
    WriteIssues(json, report.issues);
    if (command == Command::Diff)
    {
        json.Key("differences").Array();
        for (const auto& difference : report.differences)
        {
            json.Object().Key("key").Value(difference.key).Key("kind").Value(difference.kind);
            if (difference.kind == "changed")
                json.Key("column").Value(difference.column).Key("a").Value(difference.a).Key("b").Value(difference.b);
            if (difference.count)
                json.Key("count").Value(difference.count);
            json.End();
        }
        json.End();
    }
    else if (command != Command::Check)
    {
        json.Key("written").Array();
        for (const auto& written : report.written)
        {
            json.Object().Key("file").Value(eterproto::PathToUtf8(written.file)).Key("rows").Value(written.rows);
            if (!written.layout.empty())
                json.Key("layout").Value(written.layout);
            if (written.compress)
                json.Key("compress").Value(*written.compress == eterproto::Compression::Snappy ? "snappy" : "lzo");
            json.End();
        }
        json.End();
    }
    if (!report.countries.empty())
    {
        json.Key("countries").Array();
        for (const auto& country : report.countries)
        {
            json.Object().Key("country").Value(country.country).Key("written").Array();
            for (const auto& written : country.written)
                json.Value(eterproto::PathToUtf8(written.file));
            json.End();
            if (country.packed)
                json.Key("fallback").Object().Key("root").Value(country.fromRoot).Key("korean").Value(country.fromKorean).End();
            const auto vnums = [&](const char* key, const std::vector<std::int64_t>& list) {
                if (list.empty())
                    return;
                json.Key(key).Array();
                for (const auto vnum : list)
                    json.Value(vnum);
                json.End();
            };
            vnums("missing", country.missing);
            vnums("extra", country.extra);
            vnums("duplicates", country.duplicates);
            vnums("untranslated", country.untranslated);
            vnums("orphans", country.orphans);
            if (!country.changed.empty())
            {
                json.Key("changed").Object();
                for (const auto& [column, values] : country.changed)
                {
                    json.Key(column).Array();
                    for (const auto& value : values)
                        json.Value(value);
                    json.End();
                }
                json.End();
            }
            json.End();
        }
        json.End();
    }
    if (!report.base.empty())
        json.Key("base").Value(report.base);
    if (!report.overlaps.empty())
    {
        json.Key("overlaps").Array();
        for (const auto& overlap : report.overlaps)
            json.Value(overlap);
        json.End();
    }
    if (!report.backups.empty())
    {
        json.Key("backups").Array();
        for (const auto& backup : report.backups)
            json.Value(eterproto::PathToUtf8(backup));
        json.End();
    }
    WriteMessages(json, report.lines);
    json.End();
}

void WriteUpdate(JsonWriter& json, const Options& options, const UpdateResult& update, const Report& report)
{
    if (!update.proto.empty())
        json.Key("proto").Value(update.proto);
    json.Key("dry_run").Value(options.dryRun).Key("rows_matched").Value(update.rowsMatched).Key("clamped").Value(update.clamped);
    json.Key("changes").Array();
    for (const auto& change : update.changes)
        json.Object().Key("key").Value(change.key).Key("column").Value(change.column).Key("before").Value(change.before)
            .Key("after").Value(change.after).Key("clamped").Value(change.clamped).End();
    json.End().Key("saved").Array();
    for (const auto& saved : update.saved)
    {
        json.Object().Key("file").Value(eterproto::PathToUtf8(saved.file));
        if (!saved.backup.empty())
            json.Key("backup").Value(eterproto::PathToUtf8(saved.backup));
        json.End();
    }
    json.End();
    WriteIssues(json, report.issues);
    WriteMessages(json, report.lines);
}

// The --json result of a command: one object on stdout, also for errors.
void WriteProfile(JsonWriter& json, const RunInfo& info)
{
    if (info.profile)
    {
        const auto& id = info.profile->id;
        json.Key("profile").Object().Key("name").Value(id.name).Key("source").Value(id.builtin ? std::string("built-in") : eterproto::PathToUtf8(id.file));
        json.Key("chain").Array();
        for (const auto& link : info.profile->chain)
            json.Value(link.name);
        json.End().Key("default").Value(info.defaulted).End();
    }
    json.Key("config_sources").Array();
    for (const auto& source : info.sources)
        json.Value(eterproto::PathToUtf8(source));
    json.End();
}

int PrintJson(const Options& options, int code, const Report& report, const UpdateResult& update, std::vector<ProtoRun>& runs,
    const RunInfo& info, const std::string* error, std::optional<std::size_t> position = std::nullopt)
{
    if (!error && !update.error.empty())
        error = &update.error;
    JsonWriter json;
    json.Object().Key("command").Value(CommandName(options.command)).Key("exit").Value(code);
    if (error)
    {
        json.Key("error").Object().Key("message").Value(*error);
        if (position)
            json.Key("position").Value(*position);
        json.End();
    }
    WriteProfile(json, info);
    switch (options.command)
    {
    case Command::Update:
        WriteUpdate(json, options, update, report);
        break;
    case Command::Pack:
    case Command::Unpack:
    case Command::Convert:
    case Command::Check:
    case Command::Diff:
    case Command::Migrate:
        if (options.command == Command::Migrate && !info.toProfile.empty())
            json.Key("to_profile").Value(info.toProfile);
        if (!runs.empty() && runs.back().exit < 0)
            runs.back().exit = code;
        json.Key("protos").Array();
        for (const auto& run : runs)
            WriteRun(json, options.command, run);
        json.End();
        break;
    default:
        break;
    }
    json.End();
    std::cout << json.Text() << '\n';
    return code;
}

// "de, it", "every country folder" or "off".
std::string CountriesText(const eterproto::app::CountriesSetting& countries)
{
    if (!countries.on)
        return "off";
    if (countries.list.empty())
        return "every country folder";
    std::string text;
    for (const auto& country : countries.list)
        text += (text.empty() ? "" : ", ") + country;
    return text;
}

void PrintLintJson(const eterproto::Schema& schema, const RunInfo& info, const eterproto::app::AppConfig& config)
{
    JsonWriter json;
    json.Object().Key("command").Value("lint").Key("exit").Value(0);
    WriteProfile(json, info);
    if (config.countries)
    {
        json.Key("countries").Object().Key("value");
        if (config.countries->list.empty())
            json.Value(config.countries->on);
        else
        {
            json.Array();
            for (const auto& country : config.countries->list)
                json.Value(country);
            json.End();
        }
        json.Key("source").Value(eterproto::PathToUtf8(config.countriesSource)).End();
    }
    json.Key("token_tables").Value(schema.Tokens().size()).Key("structs").Value(schema.Layouts().size()).Key("protos").Array();
    for (const auto& proto : schema.Protos())
    {
        const auto [txt, sql] = ColumnCounts(proto);
        json.Object().Key("proto").Value(proto.name).Key("columns").Value(proto.columns.size()).Key("txt_columns").Value(txt)
            .Key("sql_columns").Value(sql).Key("rules").Value(proto.rules.size());
        if (proto.binary)
        {
            json.Key("binary").Object().Key("container").Value(ContainerName(proto)).Key("struct").Value(proto.binary->layout->name)
                .Key("size").Value(proto.binary->layout->size).Key("reads").Array();
            for (const auto* const layout : proto.binary->readAlso)
                json.Object().Key("struct").Value(layout->name).Key("size").Value(layout->size).End();
            json.End().End();
        }
        if (proto.server)
            json.Key("server").Value(proto.server->name);
        json.End();
    }
    json.End().End();
    std::cout << json.Text() << '\n';
}

std::string AgentHelp()
{
    const auto guide = eterproto::app::ExecutableDir() / "eterproto.skill.md";
    std::error_code ec;
    const std::string skill = "eterproto-cli install-skill adds it as a skill for Claude Code, Codex, Cursor, Gemini CLI, Copilot and others";
    if (std::filesystem::exists(guide, ec))
        return "\nAI agents: read " + eterproto::PathToUtf8(guide) + " (" + skill + ")\n";
    return "\nAI agents: " + skill + "\n";
}

// txt of the active profile rewritten for --to-profile. Every proto converts before anything is written; a stop in one
// (a token the target lacks, without --lenient) writes nothing. Files that get replaced keep a .bak copy.
int RunMigrate(const eterproto::Schema& schema, const Options& options, const eterproto::app::ProfileSearch& search, std::vector<ProtoRun>& runs,
    RunInfo& info)
{
    eterproto::app::LoadedProfile target;
    const auto targetSchema = eterproto::app::LoadProfileSchema(options.toProfile, search, &target);
    info.toProfile = target.id.name;
    struct Pending
    {
        ProtoRun* run;
        const eterproto::Proto* to;
        std::vector<eterproto::Row> rows;
    };
    std::vector<Pending> pending;
    const auto protos = Targets(schema, options.target);
    runs.reserve(protos.size());
    auto code = 0;
    auto stopped = false;
    for (const auto* const proto : protos)
    {
        const auto* const to = targetSchema.FindProto(proto->name);
        if (!to)
            throw UsageError("profile " + target.id.name + " has no proto \"" + proto->name + "\"");
        auto& run = runs.emplace_back();
        run.name = proto->name;
        const auto source = eterproto::PathToUtf8(std::filesystem::path(proto->txtFile));
        eterproto::Context ctx(options.lenient);
        std::vector<eterproto::Row> rows;
        try
        {
            rows = eterproto::app::LoadText(*proto, Paths{ options.in, proto }, ctx, run.report);
        }
        catch (const eterproto::ParseError&)
        {
            ReportIssues(ctx, 0, ctx.Issues().size(), source, run.report);
            run.exit = 2;
            code = WorseExit(code, 2);
            stopped = true;
            continue;
        }
        run.report.rows = rows.size();
        std::vector<std::string> notes;
        auto converted = eterproto::app::MigrateRows(*proto, *to, rows, ctx, target.id.name, &notes);
        ReportIssues(ctx, 0, ctx.Issues().size(), source, run.report);
        for (const auto& note : notes)
            run.report.Line(proto->name + ": " + note);
        run.exit = ctx.Stopped() ? 2 : 0;
        code = WorseExit(code, run.exit);
        stopped = stopped || ctx.Stopped();
        pending.push_back({ &run, to, std::move(converted) });
    }
    if (stopped || options.dryRun)
    {
        for (auto& run : runs)
            run.report.Line(run.name + (stopped ? ": nothing written (fix the errors or pass --lenient)" : ": dry run: nothing written"));
        return code;
    }
    for (auto& [run, to, rows] : pending)
    {
        // Without --out the files are rewritten where they are (each keeps a .bak copy).
        const Paths out{ options.outGiven ? options.out : options.in, to };
        for (const auto& file : { out.Text(), out.Names() })
        {
            std::error_code ec;
            if (!std::filesystem::exists(file, ec))
                continue;
            const auto backup = eterproto::app::BackupPath(file);
            std::filesystem::copy_file(file, backup, ec);
            if (ec)
                throw std::runtime_error("cannot back up " + eterproto::PathToUtf8(file) + ": " + ec.message());
            run->report.Line("backup " + eterproto::PathToUtf8(backup.filename()));
        }
        eterproto::app::SaveText(*to, rows, out, run->report);
    }
    if (!runs.empty())
        runs.back().report.Line("set \"schema\": \"" + target.id.name + "\" in eterproto.json to use the new files");
    return code;
}

bool SameProfile(const eterproto::app::ProfileId& a, const eterproto::app::ProfileId& b)
{
    if (a.builtin || b.builtin)
        return a.builtin == b.builtin && _stricmp(a.name.c_str(), b.name.c_str()) == 0;
    std::error_code ec;
    return std::filesystem::equivalent(a.file, b.file, ec);
}

int RunProfiles(const Options& options, const eterproto::app::ProfileSearch& search, const std::string& ref, const RunInfo& info)
{
    std::optional<eterproto::app::ProfileId> active;
    try
    {
        active = eterproto::app::ResolveProfile(ref, search);
    }
    catch (const std::exception&)
    {
    }
    const auto list = eterproto::app::ListProfiles(search);
    const auto isActive = [&](const eterproto::app::ProfileListing& listing) { return active && !listing.shadowed && SameProfile(*active, listing.id); };
    if (options.json)
    {
        JsonWriter json;
        json.Object().Key("command").Value("profiles").Key("exit").Value(0);
        WriteProfile(json, info);
        json.Key("profiles").Array();
        for (const auto& listing : list)
            json.Object().Key("name").Value(listing.id.name).Key("label").Value(listing.label).Key("source").Value(listing.id.builtin ? std::string("built-in") : eterproto::PathToUtf8(listing.id.file))
                .Key("description").Value(listing.description).Key("structs").Value(listing.structs).Key("active").Value(isActive(listing)).Key("shadowed").Value(listing.shadowed).End();
        json.End().End();
        std::cout << json.Text() << '\n';
        return 0;
    }
    for (const auto& listing : list)
    {
        std::cout << (isActive(listing) ? "* " : "  ") << eterproto::app::ProfileDisplayName(listing) << "  "
                  << (listing.structs.empty() ? std::string() : "[" + listing.structs + "]  ")
                  << (listing.id.builtin ? std::string("built-in") : eterproto::PathToUtf8(listing.id.file))
                  << (listing.shadowed ? "  (shadowed)" : "") << '\n';
        if (!listing.description.empty())
            std::cout << "      " << listing.description << '\n';
    }
    return 0;
}

int RunSkill(const Options& options)
{
    std::filesystem::path home;
    if (options.localSkill)
        home = std::filesystem::current_path();
    else
    {
        home = eterproto::app::UserProfileDir();
        if (home.empty())
            throw std::runtime_error("USERPROFILE is not set");
    }

    if (options.command == Command::UninstallSkill)
    {
        const auto removed = eterproto::app::UninstallSkill(home);
        for (const auto& path : removed)
            std::cout << "removed " << eterproto::PathToUtf8(path) << '\n';
        if (removed.empty())
            std::cout << "no installed skill found\n";
        return 0;
    }

    // A project-local skill may be committed, so it doesn't name this machine's exe.
    const auto exe = eterproto::app::ExecutablePath();
    const auto content = eterproto::app::RenderSkill(eterproto::app::SkillSource(), options.localSkill ? nullptr : &exe);
    for (const auto& path : eterproto::app::InstallSkill(home, content))
        std::cout << "installed " << eterproto::PathToUtf8(path) << '\n';
    std::cout << "Claude Code: /eterproto (run /reload-skills if it is missing). Codex: $eterproto. "
                 "Other agents load it from its description; start a new session if they don't see it.\n";
    return 0;
}

std::string Utf8(const wchar_t* text)
{
    const auto length = static_cast<int>(wcslen(text));
    if (length == 0)
        return {};
    const auto size = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), size, nullptr, nullptr);
    return out;
}

}

// wmain: arguments arrive as UTF-16 and are used as UTF-8, so statements and paths keep characters outside the ANSI code page.
int wmain(int argc, wchar_t** argv)
{
    std::vector<std::string> utf8;
    for (int i = 1; i < argc; ++i)
        utf8.push_back(Utf8(argv[i]));
    const std::vector<std::string_view> args(utf8.begin(), utf8.end());
    const auto parsed = eterproto::app::ParseArgs(args);
    if (!parsed.error.empty())
    {
        if (std::find(args.begin(), args.end(), "--json") != args.end())
        {
            JsonWriter json;
            json.Object().Key("exit").Value(1).Key("error").Object().Key("message").Value(parsed.error).End().End();
            std::cout << json.Text() << '\n';
            return 1;
        }
        std::cerr << "error: " << parsed.error << "\n\n" << eterproto::app::Usage();
        return 1;
    }
    const auto& options = parsed.options;
    if (options.command == Command::Help)
    {
        std::cout << eterproto::app::Usage() << AgentHelp();
        return 0;
    }
    if (options.command == Command::Version)
    {
        if (options.json)
        {
            JsonWriter json;
            json.Object().Key("command").Value("version").Key("version").Value(ETERPROTO_VERSION).End();
            std::cout << json.Text() << '\n';
        }
        else
            std::cout << eterproto::app::VersionLine();
        return 0;
    }

    Report report;
    UpdateResult update;
    std::vector<ProtoRun> runs;
    RunInfo info;
    eterproto::app::LoadedProfile profile;
    const auto fail = [&](int code, const std::string& message) {
        if (options.json)
            return PrintJson(options, code, report, update, runs, info, &message);
        Print(report);
        Print(runs);
        std::cerr << "error: " << message << '\n';
        return code;
    };
    try
    {
        if (options.command == Command::InstallSkill || options.command == Command::UninstallSkill)
            return RunSkill(options);

        const auto exeDir = eterproto::app::ExecutableDir();
        std::error_code ec;
        if (options.configGiven && !std::filesystem::is_regular_file(options.config, ec))
            throw UsageError("config file not found: " + eterproto::PathToUtf8(options.config));
        // --schema (relative to here), else "schema" from the config files, else the built-in default.
        const auto workspace = eterproto::app::ResolveWorkspace(std::filesystem::current_path(), options.in,
            options.configGiven ? std::optional<std::filesystem::path>(options.config) : std::nullopt,
            options.schema ? std::optional<std::string>(eterproto::PathToUtf8(*options.schema)) : std::nullopt);
        const auto& config = workspace.config;
        const auto& search = workspace.search;
        const auto& ref = workspace.ref;
        info.sources = config.sources;
        info.defaulted = workspace.defaulted;

        if (options.command == Command::Import)
        {
            const auto text = eterproto::ReadFile(options.other);
            if (!text)
                throw std::runtime_error("cannot read " + eterproto::PathToUtf8(options.other));
            std::cout << eterproto::app::ImportDumpProto(*text);
            return 0;
        }

        if (options.command == Command::Profiles)
            return RunProfiles(options, search, ref, info);

        const auto schema = eterproto::app::LoadProfileSchema(ref, search, &profile);
        info.profile = &profile;
        if (info.defaulted && !options.json)
            std::cerr << "using built-in profile " << eterproto::app::kDefaultProfile << " (no eterproto.json sets \"schema\")\n";
        const auto label = profile.id.builtin ? profile.id.name : eterproto::PathToUtf8(profile.id.file.filename());

        if (options.command == Command::Lint)
        {
            if (options.json)
                PrintLintJson(schema, info, config);
            else
            {
                std::cout << LintReport(schema, label) << "profile: " << ChainText(profile) << '\n' << "config: ";
                for (std::size_t i = 0; i < config.sources.size(); ++i)
                    std::cout << (i ? ", " : "") << eterproto::PathToUtf8(config.sources[i]);
                std::cout << (config.sources.empty() ? "none\n" : "\n");
                if (config.countries)
                    std::cout << "countries: " << CountriesText(*config.countries) << " (" << eterproto::PathToUtf8(config.countriesSource) << ")\n";
            }
            return 0;
        }
        if (options.command == Command::Gen)
        {
            eterproto::app::GenOptions gen;
            gen.proto = options.target;
            gen.structName = options.structName;
            gen.bind = options.bind;
            gen.ns = options.ns;
            gen.include = options.include;
            gen.schemaFile = label;
            Targets(schema, options.target);
            if (!eterproto::app::WriteOutput(options.out, eterproto::app::GenerateHeader(schema, gen)))
                throw std::runtime_error("cannot write " + eterproto::PathToUtf8(options.out));
            std::cout << "wrote " << eterproto::PathToUtf8(options.out) << '\n';
            return 0;
        }
        if (options.command == Command::Update)
        {
            try
            {
                const auto code = RunUpdate(schema, options, config, report, update);
                if (options.json)
                    return PrintJson(options, code, report, update, runs, info, nullptr);
                Print(report);
                return code;
            }
            catch (const eterproto::app::StatementError& error)
            {
                if (options.json)
                {
                    const std::string message = error.what();
                    return PrintJson(options, 2, report, update, runs, info, &message, error.Position());
                }
                Print(report);
                std::cerr << "error: " << options.statement << '\n' << std::string(7 + error.Position() - 1, ' ') << "^ " << error.what() << '\n';
                return 2;
            }
        }
        if (options.command == Command::Migrate)
        {
            const auto code = RunMigrate(schema, options, search, runs, info);
            if (options.json)
                return PrintJson(options, code, report, update, runs, info, nullptr);
            Print(runs);
            return code;
        }
        if (options.command == Command::Sql)
        {
            for (const auto* const proto : Targets(schema, options.target))
                std::cout << eterproto::app::SqlScript(*proto, config.sql.value_or(SqlConfig{}), options.alter);
            return 0;
        }

        const auto targets = Targets(schema, options.target);
        std::vector<std::string> writeWarnings;
        const auto writes = options.to == Format::Bin
            ? eterproto::app::WriteOptionsFor(schema, options.writeStructs, options.compress, config, profile.id.name, search, &writeWarnings)
            : std::map<std::string, eterproto::app::WriteOptions>{};
        for (const auto& warning : writeWarnings)
            std::cerr << "warning: " << warning << '\n';
        auto code = 0;

        // Country mode: the folders come from the flags or "countries" in eterproto.json.
        const auto readsBinaries = options.from == Format::Bin;
        const auto mode = eterproto::app::ResolveCountryMode(options, config, options.in, targets,
            readsBinaries ? eterproto::app::CountryFiles::Binary : eterproto::app::CountryFiles::Names);
        if (!mode.note.empty() && !options.json)
            std::cerr << "note: " << mode.note << '\n';
        const auto keepRuns = [&](std::vector<eterproto::app::ProtoResult> results) {
            for (auto& result : results)
            {
                auto& run = runs.emplace_back();
                run.name = result.proto;
                run.exit = result.exit;
                run.report = std::move(result.report);
                code = WorseExit(code, run.exit);
            }
        };
        if (!mode.countries.empty() || !mode.single.empty())
        {
            const auto countries = mode.countries.empty() ? std::vector<std::string>{ mode.single } : mode.countries;
            const eterproto::app::CountryRunOptions run{ options.in, options.outGiven ? options.out : options.in, options.lenient, writes, options.allowEmpty };
            if (options.to == Format::Bin)
                keepRuns(eterproto::app::MultiPack(targets, countries, run));
            else if (readsBinaries && !mode.countries.empty())
                keepRuns(eterproto::app::MultiUnpack(targets, countries, { run, options.base, options.namesBase }));
            else if (readsBinaries)
                keepRuns(eterproto::app::UnpackOneCountry(targets, mode.single, run));
            else if (options.command == Command::Check)
                keepRuns(eterproto::app::CheckCountries(targets, countries, run, config.codepage));
            if (options.json)
                return PrintJson(options, code, report, update, runs, info, nullptr);
            Print(runs);
            return code;
        }
        for (const auto* const proto : targets)
        {
            auto& run = runs.emplace_back();
            run.name = proto->name;
            const auto write = writes.find(proto->name);
            if (!mode.note.empty() && runs.size() == 1 && options.json)
                run.report.Line("note: " + mode.note);
            run.exit = Run(*proto, options, config.sql, exeDir, write != writes.end() ? write->second : eterproto::app::WriteOptions{}, run.report);
            code = WorseExit(code, run.exit);
        }
        if (options.json)
            return PrintJson(options, code, report, update, runs, info, nullptr);
        Print(runs);
        return code;
    }
    catch (const UsageError& error)
    {
        return fail(1, error.what());
    }
    catch (const eterproto::app::ProfileError& error)
    {
        return fail(1, error.what());
    }
    catch (const eterproto::app::ConfigError& error)
    {
        return fail(1, error.what());
    }
    catch (const eterproto::app::CountryError& error)
    {
        return fail(1, error.what());
    }
    catch (const eterproto::app::WriteSettingsError& error)
    {
        return fail(1, error.what());
    }
    catch (const eterproto::SchemaReadError& error)
    {
        return fail(3, error.what());
    }
    catch (const eterproto::SchemaError& error)
    {
        return fail(2, error.what());
    }
    catch (const std::exception& error)
    {
        return fail(3, error.what());
    }
}
