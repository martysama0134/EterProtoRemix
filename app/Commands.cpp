#include "Commands.h"

#include <eterproto/Binary.h>
#include <eterproto/File.h>
#include <eterproto/NamesFile.h>
#include <eterproto/ProtoFile.h>
#include <eterproto/SqlBatch.h>
#include <eterproto/TextRow.h>
#include <eterproto/Tsv.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>

namespace eterproto::app {
namespace {

// The engine never throws (the db server builds without exceptions); the tool turns a stop into one.
void ThrowIfStopped(const Context& ctx)
{
    if (ctx.Stopped())
        throw ParseError(ctx.StopIssue());
}

// Lenient loads drop a row whose key could not be read instead of keeping it as vnum 0, as the db server does.
bool SkipBadKey(Context& ctx, std::size_t issuesBefore, std::string_view keyColumn)
{
    for (auto i = issuesBefore; i < ctx.Issues().size(); ++i)
    {
        if (ctx.Issues()[i].column != keyColumn)
            continue;
        ctx.column = keyColumn;
        ctx.Warn({}, "row skipped: invalid vnum");
        ctx.column = {};
        return true;
    }
    return false;
}

bool BoundByColumn(const Proto& proto, std::string_view path)
{
    return std::any_of(proto.columns.begin(), proto.columns.end(), [&](const Column& column) {
        return column.field == path || (column.kind == Kind::VnumRange && column.range == path);
    });
}

// One warning per field of the read layout that no column holds but some record has non-zero bytes in.
void WarnUnread(const Proto& proto, const Layout& layout, std::span<const std::byte> data, Context& ctx)
{
    const auto count = layout.size ? data.size() / layout.size : 0;
    for (const auto& leaf : layout.leaves)
    {
        if (BoundByColumn(proto, leaf.path))
            continue;
        std::size_t rows = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto bytes = data.subspan(i * layout.size + leaf.offset, leaf.size);
            rows += std::any_of(bytes.begin(), bytes.end(), [](std::byte b) { return b != std::byte{ 0 }; }) ? 1 : 0;
        }
        if (rows)
            ctx.Warn({}, std::to_string(rows) + " rows have non-zero " + leaf.path + ", which no column holds; it is lost");
    }
}

// One warning per column another readable layout holds but the written one does not, when some row has a value.
void WarnLostColumns(const Proto& proto, const Layout& layout, const std::vector<Row>& rows, Context& ctx)
{
    const auto readable = proto.binary->Readable();
    const auto elsewhere = [&](const std::string& field) {
        return !field.empty() && !layout.Find(field)
            && std::any_of(readable.begin(), readable.end(), [&](const Layout* other) { return other->Find(field) != nullptr; });
    };
    for (std::size_t c = 0; c < proto.columns.size(); ++c)
    {
        const auto& column = proto.columns[c];
        const auto main = elsewhere(column.field);
        const auto range = column.kind == Kind::VnumRange && elsewhere(column.range);
        if (!main && !range)
            continue;
        const auto rowCount = std::count_if(rows.begin(), rows.end(), [&](const Row& row) {
            const auto& value = row[c];
            return (main && (value.number != 0 || value.real != 0 || !value.text.empty())) || (range && value.extra != 0);
        });
        if (rowCount)
            ctx.Warn({}, column.Name() + " is not in " + layout.name + "; " + std::to_string(rowCount) + " rows lose their value");
    }
}

}

std::filesystem::path Paths::Bin() const
{
    if (!proto->binary)
        throw std::runtime_error("proto \"" + proto->name + "\" has no \"binary\" section in the schema");
    return dir / proto->binary->file;
}

std::filesystem::path Paths::Text() const
{
    return dir / proto->txtFile;
}

std::filesystem::path Paths::Names() const
{
    return dir / proto->namesFile;
}

std::filesystem::path Paths::Sql() const
{
    return dir / (proto->sqlTable + ".sql");
}

SqlOptions SqlOptionsFor(const Proto& proto, const SqlConfig& config)
{
    SqlOptions options;
    options.table = proto.sqlTable + config.tablePostfix;
    options.localeColumn = config.localeColumn;
    options.setsByName = config.setsByName;
    options.rangeColumn = config.vnumRangeColumn;
    return options;
}

std::vector<Row> LoadText(const Proto& proto, const Paths& paths, Context& ctx, Report& report, bool noteMissingNames)
{
    const auto table = TsvTable::Load(paths.Text());
    if (!table)
        throw std::runtime_error("cannot read " + eterproto::PathToUtf8(paths.Text()));

    NameMap names;
    if (proto.locale != kNoColumn)
    {
        if (const auto namesTable = TsvTable::Load(paths.Names()))
            names = ReadNames(*namesTable);
        else if (noteMissingNames)
            report.Line(eterproto::PathToUtf8(paths.Names()) + " not found: locale names fall back to the name column");
    }
    const auto lookup = [&names](std::uint32_t vnum) -> std::optional<std::string_view> {
        const auto found = names.find(vnum);
        if (found == names.end())
            return std::nullopt;
        return std::string_view(found->second);
    };

    std::vector<Row> rows;
    rows.reserve(table->RowCount() > 0 ? table->RowCount() - 1 : 0);
    ctx.row = 1;
    if (table->RowCount() > 0)
        CheckTextHeader(proto, table->Row(0), ctx);
    else
        ctx.Fail({}, "no header: the file is empty");
    ThrowIfStopped(ctx);
    for (std::size_t i = 1; i < table->RowCount(); ++i)
    {
        ctx.row = i + 1;
        const auto issuesBefore = ctx.Issues().size();
        auto row = proto.MakeRow();
        ReadTextRow(proto, row, table->Row(i), ctx);
        ThrowIfStopped(ctx);
        if (SkipBadKey(ctx, issuesBefore, proto.columns[proto.key].label))
            continue;
        ApplyLocale(proto, row, lookup);
        RunRules(proto, row, LoadInfo{ Source::Text }, ctx);
        rows.push_back(std::move(row));
    }
    ctx.row = 0;
    return rows;
}

std::vector<Row> LoadSql(const Proto& proto, const SqlTransport& transport, const SqlConfig& config, Context& ctx)
{
    const auto options = SqlOptionsFor(proto, config);
    const auto batch = SqlBatch::Parse(transport.Run(SelectQuery(proto, options)));
    const LoadInfo info{ Source::Sql, options.rangeColumn && !proto.columns[proto.key].sqlRange.empty() };
    std::vector<Row> rows;
    rows.reserve(batch.RowCount());
    for (std::size_t i = 0; i < batch.RowCount(); ++i)
    {
        ctx.row = i + 1;
        const auto issuesBefore = ctx.Issues().size();
        Row row;
        ReadSqlRow(proto, row, batch.Row(i), ctx, options);
        ThrowIfStopped(ctx);
        if (SkipBadKey(ctx, issuesBefore, SqlName(proto.columns[proto.key], options)))
            continue;
        RunRules(proto, row, info, ctx);
        rows.push_back(std::move(row));
    }
    ctx.row = 0;
    return rows;
}

std::vector<Row> LoadBin(const Proto& proto, const Paths& paths, Context& ctx, Report* report)
{
    return LoadBinFile(proto, paths.Bin(), ctx, report);
}

std::vector<Row> LoadBinFile(const Proto& proto, const std::filesystem::path& path, Context& ctx, Report* report)
{
    if (!proto.binary)
        throw std::runtime_error("proto \"" + proto.name + "\" has no \"binary\" section in the schema");
    const auto file = ReadFile(path);
    if (!file)
        throw std::runtime_error("cannot read " + eterproto::PathToUtf8(path));
    const auto& binary = *proto.binary;
    const auto bytes = std::as_bytes(std::span(*file));
    const auto payload = binary.container == Container::Item ? ReadItemProto(bytes, binary.key) : ReadMobProto(bytes, binary.key);
    if (payload.count == 0)
    {
        if (report)
            report->compression = payload.compression;
        return {};
    }

    const Layout* layout = nullptr;
    std::string known;
    for (const auto* const candidate : binary.Readable())
    {
        if (candidate->size == payload.stride)
            layout = candidate;
        if (!known.empty())
            known += ", ";
        known += std::to_string(candidate->size);
    }
    if (!layout)
        throw std::runtime_error(eterproto::PathToUtf8(path) + ": unknown struct size " + std::to_string(payload.stride) + " (known: " + known + ")");

    const auto binding = Bind(proto, *layout);
    const std::span<const std::byte> data(payload.data);
    std::vector<Row> rows(payload.count);
    for (std::uint32_t i = 0; i < payload.count; ++i)
    {
        ctx.row = i + 1;
        DecodeRecord(proto, binding, data.subspan(std::size_t{ i } * layout->size, layout->size), rows[i]);
        RunRules(proto, rows[i], LoadInfo{ Source::Bin }, ctx);
    }
    ctx.row = 0;
    if (binary.checkUnread)
        WarnUnread(proto, *layout, data, ctx);
    if (report)
    {
        report->layout = layout->name;
        report->compression = payload.compression;
    }
    return rows;
}

bool WriteOutput(const std::filesystem::path& path, std::string_view content)
{
    std::error_code ec;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), ec);
    return WriteFile(path, content);
}

std::string RenderText(const Proto& proto, const std::vector<Row>& rows)
{
    std::string text = TextHeader(proto);
    text += kNewline;
    for (const auto index : KeyOrder(proto, rows))
    {
        WriteTextRow(proto, rows[index], text);
        text += kNewline;
    }
    return text;
}

std::string RenderNames(const Proto& proto, const std::vector<Row>& rows)
{
    std::string names = "VNUM\tLOCALE_NAME";
    names += kNewline;
    for (const auto index : KeyOrder(proto, rows))
    {
        const auto& row = rows[index];
        AppendInteger(names, row[proto.key].number);
        names += '\t';
        AppendTextCell(names, row[proto.locale].text, true);
        names += kNewline;
    }
    return names;
}

void SaveText(const Proto& proto, const std::vector<Row>& rows, const Paths& paths, Report& report)
{
    if (!WriteOutput(paths.Text(), RenderText(proto, rows)))
        throw std::runtime_error("cannot write " + eterproto::PathToUtf8(paths.Text()));
    report.Line(std::to_string(rows.size()) + " rows -> " + eterproto::PathToUtf8(paths.Text()));
    report.written.push_back({ paths.Text(), rows.size() });

    if (proto.locale == kNoColumn)
        return;
    if (!WriteOutput(paths.Names(), RenderNames(proto, rows)))
        throw std::runtime_error("cannot write " + eterproto::PathToUtf8(paths.Names()));
    report.written.push_back({ paths.Names(), rows.size() });
}

void SaveBin(const Proto& proto, std::vector<Row>& rows, const Paths& paths, Context& ctx, Report& report, const WriteOptions& options)
{
    const auto path = paths.Bin();
    Report::Written written{ path, rows.size() };
    const auto file = EncodeBin(proto, rows, ctx, options, written);
    if (!WriteOutput(path, file))
        throw std::runtime_error("cannot write " + eterproto::PathToUtf8(path));
    report.Line(std::to_string(rows.size()) + " rows -> " + eterproto::PathToUtf8(path));
    report.written.push_back(std::move(written));
}

std::string EncodeBin(const Proto& proto, std::vector<Row>& rows, Context& ctx, const WriteOptions& options, Report::Written& written)
{
    if (!proto.binary)
        throw std::runtime_error("proto \"" + proto.name + "\" has no \"binary\" section in the schema");
    const auto& binary = *proto.binary;
    if (options.layout && binary.FindReadable(options.layout->name) != options.layout)
    {
        std::string names;
        for (const auto* const readable : binary.Readable())
            names += (names.empty() ? "" : ", ") + readable->Display();
        throw std::runtime_error(proto.name + " cannot write " + options.layout->name + " (readable: " + names + ")");
    }
    const auto& layout = options.layout ? *options.layout : *binary.layout;
    WarnLostColumns(proto, layout, rows, ctx);
    if (binary.sort)
        std::stable_sort(rows.begin(), rows.end(), [key = proto.key](const Row& a, const Row& b) { return a[key].number < b[key].number; });

    const auto binding = Bind(proto, layout);
    ProtoPayload payload{ static_cast<std::uint32_t>(rows.size()), static_cast<std::uint32_t>(layout.size), {}, options.compress.value_or(binary.compress) };
    payload.data.resize(rows.size() * layout.size);
    const std::span<std::byte> data(payload.data);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        ctx.row = i + 1;
        EncodeRecord(proto, binding, rows[i], data.subspan(i * layout.size, layout.size), ctx);
        ThrowIfStopped(ctx);
    }
    ctx.row = 0;

    const auto file = binary.container == Container::Item ? WriteItemProto(payload, binary.key) : WriteMobProto(payload, binary.key);
    written.rows = rows.size();
    written.layout = layout.name;
    written.compress = payload.compression;
    return { reinterpret_cast<const char*>(file.data()), file.size() };
}

void SaveSql(const Proto& proto, const std::vector<Row>& rows, const SqlConfig& config, const Paths& paths, const SqlTransport* applyWith, Report& report)
{
    const auto script = UpsertScript(proto, rows, SqlOptionsFor(proto, config));
    if (!WriteOutput(paths.Sql(), script))
        throw std::runtime_error("cannot write " + eterproto::PathToUtf8(paths.Sql()));
    report.Line(std::to_string(rows.size()) + " rows -> " + eterproto::PathToUtf8(paths.Sql()));
    report.written.push_back({ paths.Sql(), rows.size() });
    if (applyWith)
    {
        applyWith->Run(script);
        report.Line("applied " + eterproto::PathToUtf8(paths.Sql()));
    }
}

std::string SqlScript(const Proto& proto, const SqlConfig& config, bool alter)
{
    const auto options = SqlOptionsFor(proto, config);
    const auto* const layout = proto.server ? proto.server : proto.binary ? proto.binary->layout : nullptr;
    return alter ? AlterSetsScript(proto, layout, options) : CreateTableScript(proto, layout, options);
}

void CheckRows(const Proto& proto, const std::vector<Row>& rows, Context& ctx)
{
    for (std::size_t r = 0; r < rows.size() && !ctx.Stopped(); ++r)
    {
        ctx.row = r + 1;
        const auto& row = rows[r];
        for (std::size_t i = 0; i < proto.columns.size() && !ctx.Stopped(); ++i)
        {
            const auto& column = proto.columns[i];
            const auto value = row[i].number;
            ctx.column = column.Name();
            if (column.kind == Kind::Enum && !IsNoneValue(*column.tokens, column.style, value))
            {
                const auto index = value - column.style.base;
                if (index < 0 || index >= static_cast<std::int64_t>(column.tokens->Size()))
                    ctx.Warn(std::to_string(value), "no token for value");
            }
            else if (column.kind == Kind::Flags)
            {
                const auto count = column.tokens->Size();
                const auto known = count >= 64 ? ~std::uint64_t{ 0 } : (std::uint64_t{ 1 } << count) - 1;
                if (static_cast<std::uint64_t>(value) & ~known)
                    ctx.Warn(std::to_string(value), "no token for flag bits");
            }
            else if (column.kind == Kind::SubType && !IsNoneValue(TokenStyle{}, value))
            {
                const auto* const group = column.subtypes->Group(row[column.parent].number);
                if (group && (value < 0 || value >= static_cast<std::int64_t>(group->Size())))
                    ctx.Warn(std::to_string(value), "no token for value");
            }
        }
    }
    ctx.row = 0;
    ctx.column = {};
}

void CheckEncode(const Proto& proto, const std::vector<Row>& rows, Context& ctx)
{
    if (!proto.binary || !proto.binary->layout)
        return;
    const auto& layout = *proto.binary->layout;
    const auto binding = Bind(proto, layout);
    std::vector<std::byte> record(layout.size);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        ctx.row = i + 2; // the txt row: the header is row 1
        EncodeRecord(proto, binding, rows[i], record, ctx);
        ThrowIfStopped(ctx);
    }
    ctx.row = 0;
}

void WarnDuplicateKeys(const Proto& proto, const std::vector<Row>& rows, Context& ctx)
{
    if (proto.key == kNoColumn)
        return;
    std::map<std::int64_t, std::size_t> count;
    for (const auto& row : rows)
        ++count[row[proto.key].number];
    ctx.column = proto.columns[proto.key].Name();
    for (const auto& [key, n] : count)
        if (n > 1)
            ctx.Warn(std::to_string(key), "vnum appears " + std::to_string(n) + " times");
    ctx.column = {};
}

std::size_t Diff(const Proto& proto, const std::vector<Row>& left, const std::vector<Row>& right, Report& report)
{
    const auto& keyName = proto.columns[proto.key].field;
    std::size_t differences = 0;
    const auto index = [&](const std::vector<Row>& rows, const char* side) {
        std::map<std::int64_t, const Row*> byKey;
        std::map<std::int64_t, std::size_t> count;
        for (const auto& row : rows)
        {
            byKey.try_emplace(row[proto.key].number, &row);
            ++count[row[proto.key].number];
        }
        for (const auto& [key, n] : count)
        {
            if (n < 2)
                continue;
            report.Line(keyName + " " + std::to_string(key) + " appears " + std::to_string(n) + " times in " + side);
            report.differences.push_back({ key, std::string(*side == 'A' ? "duplicate_in_a" : "duplicate_in_b"), {}, {}, {}, n });
            ++differences;
        }
        return byKey;
    };
    const auto a = index(left, "A");
    const auto b = index(right, "B");

    std::set<std::int64_t> keys;
    for (const auto& entry : a)
        keys.insert(entry.first);
    for (const auto& entry : b)
        keys.insert(entry.first);

    for (const auto key : keys)
    {
        const auto inA = a.find(key);
        const auto inB = b.find(key);
        if (inA == a.end() || inB == b.end())
        {
            report.Line(keyName + " " + std::to_string(key) + (inB == b.end() ? " only in A" : " only in B"));
            report.differences.push_back({ key, inB == b.end() ? "only_in_a" : "only_in_b" });
            ++differences;
            continue;
        }
        for (std::size_t i = 0; i < proto.columns.size(); ++i)
        {
            std::string l;
            std::string r;
            WriteCell(proto.columns[i], *inA->second, (*inA->second)[i], l);
            WriteCell(proto.columns[i], *inB->second, (*inB->second)[i], r);
            if (l == r)
                continue;
            report.Line(keyName + " " + std::to_string(key) + " " + proto.columns[i].Name() + ": " + l + " -> " + r);
            report.differences.push_back({ key, "changed", proto.columns[i].Name(), l, r });
            ++differences;
        }
    }
    return differences;
}

}
