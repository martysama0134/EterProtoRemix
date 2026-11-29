#include "TextSource.h"
#include "Commands.h"

#include <eterproto/File.h>
#include <eterproto/NamesFile.h>
#include <eterproto/TextRow.h>
#include <eterproto/Tsv.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <ctime>
#include <span>
#include <system_error>

namespace eterproto::app {
namespace {

bool NeedsQuotes(std::string_view text)
{
    return text.find_first_of("\t\"\r\n") != std::string_view::npos;
}

std::span<const std::string_view> FirstRow(const TsvTable& table)
{
    return table.RowCount() ? table.Row(0) : std::span<const std::string_view>{};
}

// The kit cell index of each txt column.
std::vector<std::size_t> TextIndexes(const Proto& proto)
{
    std::vector<std::size_t> indexes(proto.columns.size(), kNoColumn);
    std::size_t index = 0;
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
        if (proto.columns[i].InText())
            indexes[i] = index++;
    return indexes;
}

}

Unknown UnknownTokens(const Column& column, const Row& row, std::string_view text)
{
    switch (column.kind)
    {
    case Kind::Flags:
    {
        Unknown names;
        for (const auto token : ParseFlags(*column.tokens, text, Delimiter(column.style.join)).unknown)
            names.emplace_back(token);
        return names;
    }
    case Kind::Enum:
        if (!ParseEnum(*column.tokens, text, column.style))
            return { std::string(Trim(text)) };
        return {};
    case Kind::SubType:
        if (column.parent == kNoColumn || !ParseSubType(*column.subtypes, row[column.parent].number, text))
            return { std::string(Trim(text)) };
        return {};
    default:
        return {};
    }
}

namespace {

std::filesystem::path NewBackupPath(const std::filesystem::path& path)
{
    const auto now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
    auto base = path;
    base += ".bak-";
    base += stamp;
    auto candidate = base;
    for (int n = 2; std::filesystem::exists(candidate); ++n)
    {
        candidate = base;
        candidate += "-" + std::to_string(n);
    }
    return candidate;
}

void AppendIssues(std::vector<Issue>& target, const Context& ctx)
{
    target.insert(target.end(), ctx.Issues().begin(), ctx.Issues().end());
}

}

std::filesystem::path BackupPath(const std::filesystem::path& path)
{
    return NewBackupPath(path);
}

TextSource::TextSource(const Proto& proto, std::filesystem::path dir)
    : proto_(&proto)
    , dir_(std::move(dir))
    , table_(proto)
{
}

std::filesystem::path TextSource::ProtoPath() const
{
    return textPath_.empty() ? dir_ / proto_->txtFile : textPath_;
}

std::filesystem::path TextSource::NamesPath() const
{
    return namesPath_.empty() ? dir_ / proto_->namesFile : namesPath_;
}

TextSource::Stamp TextSource::StampOf(const std::filesystem::path& path)
{
    Stamp stamp;
    std::error_code error;
    stamp.size = std::filesystem::file_size(path, error);
    if (error)
        return {};
    stamp.time = std::filesystem::last_write_time(path, error);
    stamp.exists = !error;
    return stamp;
}

namespace {

// vnum -> record and vnum -> name of a names file. A line with only a vnum is an empty name on purpose (the reader
// trims its trailing tab).
void IndexNamesDoc(const TextDoc& doc, std::map<std::uint32_t, std::size_t>& recordOf, std::map<std::uint32_t, std::string>& text)
{
    for (std::size_t r = 1; r < doc.RecordCount(); ++r)
    {
        const auto table = TsvTable::Parse(doc.RecordText(r));
        const auto row = FirstRow(table);
        if (row.empty())
            continue;
        if (const auto vnum = ParseInteger(row[0]); vnum && *vnum >= 0 && *vnum <= 0xFFFFFFFFll)
        {
            recordOf[static_cast<std::uint32_t>(*vnum)] = r;
            text[static_cast<std::uint32_t>(*vnum)] = row.size() >= 2 ? std::string(row[1]) : std::string();
        }
    }
}

}

void TextSource::IndexNames()
{
    namesRecordOf_.clear();
    namesText_.clear();
    if (names_)
        IndexNamesDoc(*names_, namesRecordOf_, namesText_);
}

TextSource TextSource::Open(const Proto& proto, const std::filesystem::path& dir)
{
    return Open(proto, dir, NamesLayout{});
}

TextSource TextSource::Open(const Proto& proto, const std::filesystem::path& dir, const NamesLayout& layout)
{
    return Open(proto, dir, layout, {});
}

TextSource TextSource::OpenCountries(const Proto& proto, const std::filesystem::path& dir, std::vector<std::string> countries)
{
    return Open(proto, dir, NamesLayout{}, std::move(countries));
}

TextSource TextSource::Open(const Proto& proto, const std::filesystem::path& dir, const NamesLayout& layout, std::vector<std::string> countries,
    std::optional<std::string> protoBytes, std::optional<std::string> namesBytes)
{
    TextSource source(proto, dir);
    if (!countries.empty() && proto.locale != kNoColumn && proto.key != kNoColumn)
    {
        source.table_ = EditTable(proto, countries.size());
        for (const auto& code : countries)
        {
            auto& names = source.countries_.emplace_back();
            names.code = code;
            names.path = dir / PathFromUtf8(code) / PathFromUtf8(proto.CountryNames());
            std::error_code ec;
            if (std::filesystem::exists(names.path, ec))
            {
                auto bytes = ReadFile(names.path);
                if (!bytes)
                    throw std::runtime_error("cannot read " + PathToUtf8(names.path));
                names.doc.emplace(std::move(*bytes));
                IndexNamesDoc(*names.doc, names.recordOf, names.text);
            }
            names.stamp = StampOf(names.path);
        }
        source.countryCodes_ = std::move(countries);
    }
    source.namesPath_ = layout.names;
    source.textPath_ = layout.text;
    if (!layout.root.empty() && proto.locale != kNoColumn)
        if (const auto table = TsvTable::Load(layout.root))
        {
            source.rootNames_.emplace();
            for (const auto& [vnum, name] : ReadNames(*table))
                source.rootNames_->emplace(vnum, name);
        }
    auto bytes = protoBytes ? std::move(protoBytes) : ReadFile(source.ProtoPath());
    if (!bytes)
        throw std::runtime_error("cannot read " + PathToUtf8(source.ProtoPath()));
    source.doc_ = TextDoc(std::move(*bytes));
    source.protoStamp_ = StampOf(source.ProtoPath());
    if (proto.locale != kNoColumn)
    {
        if (auto names = namesBytes ? std::move(namesBytes) : ReadFile(source.NamesPath()))
        {
            source.names_.emplace(std::move(*names));
            source.IndexNames();
        }
        source.namesStamp_ = StampOf(source.NamesPath());
    }

    const auto& doc = source.doc_;
    source.loadRowOfRecord_.assign(doc.RecordCount(), kNoColumn);
    source.loadLineOfRecord_.resize(doc.RecordCount());
    for (std::size_t r = 0; r < doc.RecordCount(); ++r)
        source.loadLineOfRecord_[r] = doc.RecordAt(r).firstLine + 1;
    if (doc.RecordCount() > 0)
    {
        Context ctx(true);
        ctx.row = 1;
        const auto header = TsvTable::Parse(doc.RecordText(0));
        CheckTextHeader(proto, FirstRow(header), ctx);
        AppendIssues(source.issues_, ctx);
    }

    const auto lookup = [&source](std::uint32_t vnum) -> std::optional<std::string_view> {
        if (const auto found = source.namesText_.find(vnum); found != source.namesText_.end())
            return std::string_view(found->second);
        if (source.rootNames_)
            if (const auto found = source.rootNames_->find(vnum); found != source.rootNames_->end())
                return std::string_view(found->second);
        return std::nullopt;
    };
    const std::string_view keyLabel = proto.key == kNoColumn ? std::string_view{} : std::string_view(proto.columns[proto.key].label);

    std::vector<Row> rows;
    UnknownMap unknown;
    rows.reserve(doc.RecordCount());
    for (std::size_t r = 1; r < doc.RecordCount(); ++r)
    {
        // A fresh lenient context per row; a required-column failure stops nothing, every cell is read.
        Context ctx(true);
        ctx.row = r + 1;
        const auto table = TsvTable::Parse(doc.RecordText(r));
        const auto cells = FirstRow(table);
        auto row = proto.MakeRow();
        std::vector<std::pair<std::size_t, Unknown>> cellUnknown;
        std::size_t index = 0;
        for (std::size_t i = 0; i < proto.columns.size(); ++i)
        {
            const auto& column = proto.columns[i];
            if (!column.InText())
                continue;
            const auto text = index < cells.size() ? cells[index] : std::string_view{};
            ++index;
            ctx.column = column.label;
            ReadCell(column, row, row[i], text, ctx);
            if (auto names = UnknownTokens(column, row, text); !names.empty())
                cellUnknown.emplace_back(i, std::move(names));
        }
        if (!keyLabel.empty())
        {
            ctx.column = keyLabel;
            CheckKey(proto, row, ctx);
        }
        ctx.column = {};

        auto badKey = false;
        for (const auto& issue : ctx.Issues())
            badKey = badKey || (!keyLabel.empty() && issue.column == keyLabel);
        if (badKey)
        {
            ctx.column = keyLabel;
            ctx.Warn({}, "row skipped: invalid vnum");
            AppendIssues(source.issues_, ctx);
            continue;
        }
        ApplyLocale(proto, row, lookup);
        RunRules(proto, row, LoadInfo{ Source::Text }, ctx);
        AppendIssues(source.issues_, ctx);

        const auto rowIndex = rows.size();
        source.loadRowOfRecord_[r] = rowIndex;
        source.recordOf_.push_back(r);
        for (auto& [column, names] : cellUnknown)
            unknown.emplace(std::make_pair(rowIndex, column), std::move(names));
        rows.push_back(std::move(row));
    }
    // Country mode: one locale name column per country, explicit (extra 1) where the country's file has the vnum.
    for (auto& row : rows)
    {
        if (source.countries_.empty())
            break;
        row.resize(source.table_.ColumnCount());
        const auto vnum = static_cast<std::uint32_t>(row[proto.key].number);
        for (std::size_t i = 0; i < source.countries_.size(); ++i)
            if (const auto found = source.countries_[i].text.find(vnum); found != source.countries_[i].text.end())
            {
                row[source.CountryColumn(i)].text = found->second;
                row[source.CountryColumn(i)].extra = 1;
            }
    }
    source.table_.Load(std::move(rows), std::move(unknown));
    return source;
}

TextSource TextSource::FromBinary(const Proto& proto, const std::filesystem::path& dir, const std::vector<Row>& rows)
{
    // The rows as the txt files would hold them, read back like files from disk.
    auto source = Open(proto, dir, NamesLayout{}, {}, app::RenderText(proto, rows),
        proto.locale != kNoColumn && proto.key != kNoColumn ? std::optional<std::string>(app::RenderNames(proto, rows)) : std::nullopt);
    source.pendingWrite_ = true;
    return source;
}

std::size_t TextSource::ReplaceNames(const std::filesystem::path& file, std::optional<std::size_t> country)
{
    if (proto_->locale == kNoColumn || proto_->key == kNoColumn)
        throw std::runtime_error(proto_->name + " has no locale names");
    const auto bytes = ReadFile(file);
    if (!bytes)
        throw std::runtime_error("cannot read " + PathToUtf8(file));
    const auto names = ReadNames(TsvTable::Parse(*bytes));
    std::error_code ec;
    if (country && std::filesystem::equivalent(file, countries_.at(*country).path, ec))
    {
        // The country's own file changed on disk: it is what Save now patches.
        auto& target = countries_.at(*country);
        target.doc.emplace(*bytes);
        target.recordOf.clear();
        target.text.clear();
        IndexNamesDoc(*target.doc, target.recordOf, target.text);
        target.stamp = StampOf(file);
    }
    const auto column = country ? CountryColumn(*country) : proto_->locale;
    std::size_t count = 0;
    table_.Begin();
    for (std::size_t row = 0; row < table_.Size(); ++row)
    {
        if (table_.Deleted(row))
            continue;
        const auto found = names.find(static_cast<std::uint32_t>(table_.At(row)[proto_->key].number));
        if (found == names.end())
            continue;
        auto value = table_.At(row)[column];
        value.text = found->second;
        if (country)
            value.extra = 1;
        table_.Set(row, column, std::move(value));
        ++count;
    }
    table_.Commit();
    if (country)
        countriesPending_ = countriesPending_ || RenderCountry(*country) != (countries_[*country].doc ? countries_[*country].doc->Bytes() : std::string());
    return count;
}

std::pair<std::string, NameFrom> TextSource::Fallback(std::size_t row, std::size_t) const
{
    const auto& values = table_.At(row);
    const auto vnum = static_cast<std::uint32_t>(values[proto_->key].number);
    const auto root = namesText_.count(vnum) != 0 || table_.Dirty(row, proto_->locale);
    // Without a root name the locale column holds a copy of NAME from loading; NAME itself may have been edited since.
    if (!root && proto_->localeFallback != kNoColumn)
        return { values[proto_->localeFallback].text, NameFrom::Korean };
    return { values[proto_->locale].text, root ? NameFrom::Root : NameFrom::Korean };
}

void TextSource::ClearName(std::size_t row, std::size_t column)
{
    table_.Set(row, column, Value{});
}

std::string TextSource::RenderCountry(std::size_t index, bool normalized) const
{
    const auto& names = countries_.at(index);
    const auto column = CountryColumn(index);
    const auto key = proto_->key;

    // vnum -> new name, or nullopt to drop the vnum's line (the name falls back again).
    std::map<std::uint32_t, std::optional<std::string>> changes;
    for (std::size_t row = 0; row < table_.Size(); ++row)
    {
        if (table_.Deleted(row))
            continue;
        const auto vnum = static_cast<std::uint32_t>(table_.At(row)[key].number);
        const auto& cell = table_.At(row)[column];
        const auto existing = names.text.find(vnum);
        // An unedited cell the file doesn't hold as shown: the file was re-read since (a dropped names file).
        const auto stale = cell.extra ? existing == names.text.end() || existing->second != cell.text : existing != names.text.end() && table_.Saved(row);
        if (!(stale || table_.Added(row) || table_.Dirty(row, column) || table_.Dirty(row, key)))
            continue;
        if (cell.extra)
        {
            if (existing == names.text.end() || existing->second != cell.text)
                changes[vnum] = cell.text;
            else
                changes.erase(vnum);
        }
        else if (existing != names.text.end() && table_.Saved(row) && (stale || table_.Dirty(row, column)))
            changes[vnum] = std::nullopt;
        else
            changes.erase(vnum);
    }

    const auto line = [](std::uint32_t vnum, const std::string& name) {
        auto text = std::to_string(vnum);
        text += '\t';
        AppendTextCell(text, name, true);
        return text;
    };
    const auto header = "VNUM\tLOCALE_NAME" + std::string(names.doc ? names.doc->Newline() : doc_.Newline());

    if (normalized)
    {
        auto merged = names.text;
        for (const auto& [vnum, name] : changes)
        {
            if (name)
                merged[vnum] = *name;
            else
                merged.erase(vnum);
        }
        if (!names.doc && merged.empty())
            return {};
        std::string out = header;
        for (const auto& [vnum, name] : merged)
        {
            out += line(vnum, name);
            out += names.doc ? names.doc->Newline() : doc_.Newline();
        }
        return out;
    }

    std::vector<RecordPatch> patches;
    std::vector<std::string> appended;
    for (const auto& [vnum, name] : changes)
    {
        const auto found = names.recordOf.find(vnum);
        if (found == names.recordOf.end())
        {
            if (name)
                appended.push_back(line(vnum, *name));
            continue;
        }
        RecordPatch patch;
        patch.record = found->second;
        if (name)
            patch.whole = line(vnum, *name);
        else
            patch.remove = true;
        patches.push_back(std::move(patch));
    }
    if (names.doc)
        return Render(*names.doc, patches, appended);
    if (appended.empty())
        return {};
    return Render(TextDoc(header), {}, appended);
}

std::size_t TextSource::IssueRow(const Issue& issue) const
{
    if (issue.row == 0 || issue.row - 1 >= loadRowOfRecord_.size())
        return kNoColumn;
    return loadRowOfRecord_[issue.row - 1];
}

std::size_t TextSource::IssueLine(const Issue& issue) const
{
    if (issue.row == 0 || issue.row - 1 >= loadLineOfRecord_.size())
        return 0;
    return loadLineOfRecord_[issue.row - 1];
}

bool TextSource::CellChanged(std::size_t row, std::size_t column) const
{
    if (table_.Dirty(row, column))
        return true;
    // A subtype is an index into its parent's group: a new parent changes what the same number spells.
    const auto& c = proto_->columns[column];
    return c.kind == Kind::SubType && c.parent != kNoColumn && table_.Dirty(row, c.parent) && !table_.UnknownAt(row, column);
}

std::string TextSource::RewriteRecord(std::size_t row, std::size_t record) const
{
    // Untouched cells keep their text as written, cells past the schema stay; only the quoting is redone.
    const auto parsed = TsvTable::Parse(doc_.RecordText(record));
    const auto cells = FirstRow(parsed);
    std::string out;
    std::size_t index = 0;
    for (std::size_t column = 0; column < proto_->columns.size(); ++column)
    {
        const auto& c = proto_->columns[column];
        if (!c.InText())
            continue;
        if (index)
            out += '\t';
        if (!CellChanged(row, column))
            AppendTextCell(out, index < cells.size() ? cells[index] : std::string_view{});
        else if (c.kind == Kind::Text || c.kind == Kind::LocaleName)
            AppendTextCell(out, table_.At(row)[column].text);
        else
            out += table_.FormatCell(row, column);
        ++index;
    }
    for (; index < cells.size(); ++index)
    {
        out += '\t';
        AppendTextCell(out, cells[index]);
    }
    return out;
}

std::string TextSource::RenderProto(bool normalized) const
{
    const auto& proto = *proto_;
    if (normalized)
    {
        auto out = TextHeader(proto);
        out += kNewline;
        for (std::size_t row = 0; row < table_.Size(); ++row)
        {
            if (table_.Deleted(row))
                continue;
            out += table_.FormatRow(row);
            out += kNewline;
        }
        return out;
    }

    const auto indexes = TextIndexes(proto);
    std::vector<RecordPatch> patches;
    std::vector<std::string> appended;
    for (std::size_t row = 0; row < table_.Size(); ++row)
    {
        if (!table_.Saved(row))
        {
            if (!table_.Deleted(row))
                appended.push_back(table_.FormatRow(row));
            continue;
        }
        RecordPatch patch;
        patch.record = recordOf_.at(row);
        if (table_.Deleted(row))
        {
            patch.remove = true;
            patches.push_back(std::move(patch));
            continue;
        }
        const auto& record = doc_.RecordAt(patch.record);
        auto whole = record.quoted || record.lineCount != 1;
        for (std::size_t column = 0; column < proto.columns.size() && !whole; ++column)
        {
            if (indexes[column] == kNoColumn || !CellChanged(row, column))
                continue;
            const auto& c = proto.columns[column];
            if (c.kind == Kind::Text || c.kind == Kind::LocaleName)
            {
                const auto& text = table_.At(row)[column].text;
                if (NeedsQuotes(text))
                    whole = true;
                else
                    patch.cells.emplace_back(indexes[column], text);
            }
            else
                patch.cells.emplace_back(indexes[column], table_.FormatCell(row, column));
        }
        if (whole)
        {
            // A quoted record is only rewritten when something in it changed.
            auto dirty = false;
            for (std::size_t column = 0; column < proto.columns.size() && !dirty; ++column)
                dirty = indexes[column] != kNoColumn && CellChanged(row, column);
            if (!dirty)
                continue;
            patch.cells.clear();
            patch.whole = RewriteRecord(row, patch.record);
        }
        if (patch.whole || !patch.cells.empty())
            patches.push_back(std::move(patch));
    }
    return Render(doc_, patches, appended);
}

std::string TextSource::RenderNames(bool normalized) const
{
    const auto& proto = *proto_;
    if (proto.locale == kNoColumn || proto.key == kNoColumn)
        return names_ ? names_->Bytes() : std::string();

    // vnum -> name, for touched rows whose name differs from the names file; later rows win.
    std::map<std::uint32_t, std::string> changes;
    for (std::size_t row = 0; row < table_.Size(); ++row)
    {
        // A renumbered row needs its name under the new vnum too.
        if (table_.Deleted(row) || !(table_.Added(row) || table_.Dirty(row, proto.locale) || table_.Dirty(row, proto.key)))
            continue;
        const auto vnum = static_cast<std::uint32_t>(table_.At(row)[proto.key].number);
        const auto& name = table_.At(row)[proto.locale].text;
        const auto existing = namesText_.find(vnum);
        // Without a line the name was a fallback: a cleared name of a saved row needs an explicit empty line.
        const auto cleared = table_.Saved(row) && table_.Dirty(row, proto.locale);
        if (existing != namesText_.end() ? existing->second != name : !name.empty() || cleared)
            changes[vnum] = name;
        else
            changes.erase(vnum);
    }

    const auto line = [](std::uint32_t vnum, const std::string& name) {
        auto text = std::to_string(vnum);
        text += '\t';
        AppendTextCell(text, name, true);
        return text;
    };

    if (normalized)
    {
        auto merged = namesText_;
        for (const auto& [vnum, name] : changes)
            merged[vnum] = name;
        if (!names_ && merged.empty())
            return {};
        std::string out = "VNUM\tLOCALE_NAME";
        out += kNewline;
        for (const auto& [vnum, name] : merged)
        {
            out += line(vnum, name);
            out += kNewline;
        }
        return out;
    }

    std::vector<RecordPatch> patches;
    std::vector<std::string> appended;
    for (const auto& [vnum, name] : changes)
    {
        const auto found = namesRecordOf_.find(vnum);
        if (found == namesRecordOf_.end())
        {
            appended.push_back(line(vnum, name));
            continue;
        }
        RecordPatch patch;
        patch.record = found->second;
        const auto& record = names_->RecordAt(patch.record);
        // A vnum-only line has no name cell to patch; a name ending in a space needs the quotes the whole line gives it.
        if (record.quoted || record.lineCount != 1 || NeedsQuotes(name) || name.ends_with(' ') || namesText_.at(vnum).empty())
            patch.whole = line(vnum, name);
        else
            patch.cells.emplace_back(1, name);
        patches.push_back(std::move(patch));
    }
    if (names_)
        return Render(*names_, patches, appended);
    if (appended.empty())
        return {};
    return Render(TextDoc("VNUM\tLOCALE_NAME" + std::string(doc_.Newline())), {}, appended);
}

SaveResult TextSource::Save(const SaveOptions& options)
{
    // Files are written in ascending vnum order: added and renumbered rows land in their place, and a file that was
    // out of order is put in order (each line keeps its bytes).
    const auto sortByKey = [](std::string& text, std::size_t keyCell) {
        std::vector<std::size_t> newIndexOf;
        if (text.empty() || keyCell == kNoColumn)
            return newIndexOf;
        if (auto sorted = SortRecordsByKey(TextDoc(text), keyCell))
        {
            text = std::move(sorted->text);
            newIndexOf = std::move(sorted->newIndexOf);
        }
        return newIndexOf;
    };
    auto protoText = RenderProto(options.normalized);
    const auto protoMoved = sortByKey(protoText, proto_->key == kNoColumn ? kNoColumn : TextIndexes(*proto_)[proto_->key]);
    auto namesText = RenderNames(options.normalized);
    if (proto_->locale != kNoColumn && proto_->key != kNoColumn)
        sortByKey(namesText, 0);
    const auto writeProto = pendingWrite_ || protoText != doc_.Bytes();
    const auto writeNames = !namesText.empty() && (pendingWrite_ || !names_ || namesText != names_->Bytes());
    std::vector<std::string> countryTexts;
    std::vector<char> writeCountry;
    for (std::size_t i = 0; i < countries_.size(); ++i)
    {
        countryTexts.push_back(RenderCountry(i, options.normalized));
        sortByKey(countryTexts.back(), 0);
        const auto& doc = countries_[i].doc;
        writeCountry.push_back(!countryTexts.back().empty() && (!doc || countryTexts.back() != doc->Bytes()));
    }

    const auto changed = [](const std::filesystem::path& path, const Stamp& then) {
        const auto now = StampOf(path);
        return now.exists != then.exists || now.size != then.size || now.time != then.time;
    };
    if (!options.force)
    {
        if (writeProto && changed(ProtoPath(), protoStamp_))
            throw ChangedOnDiskError(PathToUtf8(ProtoPath()) + " changed on disk since it was opened");
        if (writeNames && changed(NamesPath(), namesStamp_))
            throw ChangedOnDiskError(PathToUtf8(NamesPath()) + " changed on disk since it was opened");
        for (std::size_t i = 0; i < countries_.size(); ++i)
            if (writeCountry[i] && changed(countries_[i].path, countries_[i].stamp))
                throw ChangedOnDiskError(PathToUtf8(countries_[i].path) + " changed on disk since it was opened");
    }

    // Both temp files are written before either file is replaced, so a full disk or a locked folder changes nothing.
    std::vector<std::pair<std::filesystem::path, const std::string*>> targets;
    if (writeProto)
        targets.emplace_back(ProtoPath(), &protoText);
    if (writeNames)
        targets.emplace_back(NamesPath(), &namesText);
    for (std::size_t i = 0; i < countries_.size(); ++i)
        if (writeCountry[i])
            targets.emplace_back(countries_[i].path, &countryTexts[i]);
    const auto tempOf = [](std::filesystem::path path) { return path += ".tmp"; };
    const auto removeTemps = [&](std::size_t from) {
        for (auto i = from; i < targets.size(); ++i)
        {
            std::error_code ignored;
            if (!std::filesystem::is_directory(tempOf(targets[i].first), ignored))
                std::filesystem::remove(tempOf(targets[i].first), ignored);
        }
    };
    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        if (!WriteFile(tempOf(targets[i].first), *targets[i].second))
        {
            removeTemps(0);
            throw std::runtime_error("cannot write " + PathToUtf8(tempOf(targets[i].first)) + "; nothing was saved");
        }
    }

    // A backup is only kept once its file is replaced: a file that stays as it was needs none.
    std::vector<std::filesystem::path> backupOf(targets.size());
    const auto removeBackups = [&](std::size_t from) {
        for (auto i = from; i < targets.size(); ++i)
        {
            std::error_code ignored;
            if (!backupOf[i].empty())
                std::filesystem::remove(backupOf[i], ignored);
        }
    };
    SaveResult result;
    try
    {
        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            const auto& path = targets[i].first;
            if (options.backup && std::filesystem::exists(path))
            {
                const auto backup = NewBackupPath(path);
                std::filesystem::copy_file(path, backup);
                backupOf[i] = backup;
            }
        }
    }
    catch (const std::exception& error)
    {
        removeTemps(0);
        removeBackups(0);
        throw std::runtime_error(std::string("cannot write a backup (") + error.what() + "); nothing was saved");
    }
    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        const auto& path = targets[i].first;
        if (!MoveFileExW(tempOf(path).c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            removeTemps(i);
            removeBackups(i);
            std::string message = "cannot replace " + PathToUtf8(path);
            std::string done;
            for (const auto& file : result.written)
                done += (done.empty() ? "" : ", ") + PathToUtf8(file.filename());
            message += result.written.empty() ? std::string("; nothing was saved")
                                              : "; " + done + (result.written.size() == 1 ? " was" : " were") + " already saved";
            throw std::runtime_error(message);
        }
        result.written.push_back(path);
        if (!backupOf[i].empty())
            result.backups.push_back(backupOf[i]);
    }

    // Rows now sit at new record indexes: removed records close up, appended rows follow.
    std::vector<std::size_t> recordOf(table_.Size(), kNoColumn);
    std::size_t next = 1;
    if (options.normalized)
    {
        for (std::size_t row = 0; row < table_.Size(); ++row)
            if (!table_.Deleted(row))
                recordOf[row] = next++;
    }
    else
    {
        std::vector<std::size_t> rowOfRecord(doc_.RecordCount(), kNoColumn);
        for (std::size_t row = 0; row < table_.Size(); ++row)
            if (table_.Saved(row))
                rowOfRecord[recordOf_[row]] = row;
        next = 0;
        for (std::size_t record = 0; record < doc_.RecordCount(); ++record)
        {
            const auto row = rowOfRecord[record];
            if (row != kNoColumn && table_.Deleted(row))
                continue;
            if (row != kNoColumn)
                recordOf[row] = next;
            ++next;
        }
        for (std::size_t row = 0; row < table_.Size(); ++row)
            if (table_.Added(row))
                recordOf[row] = next++;
    }
    if (!protoMoved.empty())
        for (auto& record : recordOf)
            if (record != kNoColumn)
                record = protoMoved.at(record);
    recordOf_ = std::move(recordOf);

    if (writeProto)
    {
        doc_ = TextDoc(protoText);
        protoStamp_ = StampOf(ProtoPath());
    }
    if (writeNames)
    {
        names_.emplace(namesText);
        IndexNames();
        namesStamp_ = StampOf(NamesPath());
    }
    for (std::size_t i = 0; i < countries_.size(); ++i)
    {
        if (!writeCountry[i])
            continue;
        auto& names = countries_[i];
        names.doc.emplace(countryTexts[i]);
        names.recordOf.clear();
        names.text.clear();
        IndexNamesDoc(*names.doc, names.recordOf, names.text);
        names.stamp = StampOf(names.path);
    }
    pendingWrite_ = false;
    countriesPending_ = false;
    table_.MarkSaved();
    return result;
}

}
