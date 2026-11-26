#include "RunProto.h"

#include <eterproto/File.h>

#include <algorithm>

namespace eterproto::app {

std::string SourceName(const Paths& paths, Format format)
{
    switch (format)
    {
    case Format::Text:
        return PathToUtf8(paths.Text().filename());
    case Format::Sql:
        return paths.proto->sqlTable + " (sql)";
    default:
        return PathToUtf8(paths.Bin().filename());
    }
}

void ReportIssues(const Context& ctx, std::size_t from, std::size_t to, const std::string& source, Report& report)
{
    for (auto i = from; i < to; ++i)
    {
        const auto& issue = ctx.Issues()[i];
        report.Line(std::string(issue.warning ? "warning: " : "error: ") + Describe(issue, source));
        report.issues.push_back({ issue, source });
    }
}

int RunProto(const Proto& proto, const Options& options, const std::optional<SqlConfig>& sql, const std::filesystem::path& exeDir,
    const WriteOptions& write, Report& report)
{
    Context ctx(options.lenient);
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
                return *options.from == Format::Text ? LoadText(proto, paths, ctx, report) : LoadBin(proto, paths, ctx, &report);
            };
            const auto differences = Diff(proto, load(in), load(right), report);
            report.Line(proto.name + ": " + std::to_string(differences) + " differences");
            return differences == 0 ? 0 : 4;
        }

        std::vector<Row> rows;
        switch (*options.from)
        {
        case Format::Text:
            rows = LoadText(proto, in, ctx, report);
            break;
        case Format::Sql:
            rows = LoadSql(proto, transport(), sqlConfig, ctx);
            break;
        case Format::Bin:
            rows = LoadBin(proto, in, ctx, &report);
            break;
        }
        // txt cells were checked against the tokens while parsing; binary and SQL values arrive as plain numbers.
        if (options.command == Command::Check && *options.from != Format::Text)
            CheckRows(proto, rows, ctx);
        // The same warnings and errors pack gives, so a clean check means a clean pack.
        if (options.command == Command::Check && *options.from == Format::Text)
            CheckEncode(proto, rows, ctx);
        WarnDuplicateKeys(proto, rows, ctx);
        if (rows.empty() && options.command == Command::Check)
            ctx.Warn({}, "no rows");
        else if (rows.empty() && !options.allowEmpty)
        {
            ctx.Fail({}, std::string(kNoRowsRefused), true);
            throw ParseError(ctx.StopIssue());
        }
        report.rows = rows.size();
        const auto loadIssues = ctx.Issues().size();
        ReportIssues(ctx, 0, loadIssues, source, report);
        reported = loadIssues;
        source = SourceName(out, options.to.value_or(Format::Text));
        const auto hasErrors = std::any_of(ctx.Issues().begin(), ctx.Issues().end(), [](const Issue& issue) { return !issue.warning; });

        if (options.command == Command::Check)
        {
            report.Line(proto.name + ": " + std::to_string(rows.size()) + " rows checked, " + std::to_string(loadIssues) + " issues");
            return hasErrors ? 2 : 0;
        }

        switch (*options.to)
        {
        case Format::Text:
            SaveText(proto, rows, out, report);
            break;
        case Format::Bin:
            SaveBin(proto, rows, out, ctx, report, write);
            break;
        case Format::Sql:
        {
            std::optional<SqlTransport> applyWith;
            if (options.apply)
                applyWith.emplace(transport());
            SaveSql(proto, rows, sqlConfig, out, applyWith ? &*applyWith : nullptr, report);
            break;
        }
        }
        ReportIssues(ctx, loadIssues, ctx.Issues().size(), source, report);
        if (!ctx.Issues().empty())
            report.Line(proto.name + ": " + std::to_string(ctx.Issues().size()) + " issues");
        return 0;
    }
    catch (const ParseError& error)
    {
        // The issues recorded before the stop often explain it.
        for (auto i = reported; i < ctx.Issues().size(); ++i)
            if (&ctx.Issues()[i] != &ctx.StopIssue())
                ReportIssues(ctx, i, i + 1, source, report);
        report.Line("error: " + Describe(error.Detail(), source));
        report.issues.push_back({ error.Detail(), source });
        return 2;
    }
}

}
