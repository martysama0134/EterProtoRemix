#include "EditTable.h"

#include <eterproto/TextRow.h>

#include <algorithm>
#include <cfloat>
#include <stdexcept>

namespace eterproto::app {
namespace {

const char* ScalarName(Scalar scalar)
{
    switch (scalar)
    {
    case Scalar::U8: return "u8";
    case Scalar::U16: return "u16";
    case Scalar::U32: return "u32";
    case Scalar::U64: return "u64";
    case Scalar::I8: return "i8";
    case Scalar::I16: return "i16";
    case Scalar::I32: return "i32";
    case Scalar::I64: return "i64";
    case Scalar::F32: return "f32";
    case Scalar::F64: return "f64";
    case Scalar::Char: return "char";
    }
    return "?";
}

// The struct pack writes limits a value; a field only the db server struct has (server kit profile) falls back to it.
const Leaf* LeafOf(const Proto& proto, std::size_t column)
{
    if (column >= proto.columns.size())
        return nullptr;
    const auto& field = proto.columns[column].field;
    if (proto.binary)
        if (const auto* const leaf = proto.binary->layout->Find(field))
            return leaf;
    return proto.server ? proto.server->Find(field) : nullptr;
}

}

std::optional<Range> LeafRange(const Proto& proto, std::size_t column)
{
    const auto* const leaf = LeafOf(proto, column);
    if (!leaf)
        return std::nullopt;
    // Values are stored as int64, so 64-bit leaves are limited to its range.
    constexpr double kI64 = 9223372036854775807.0;
    switch (leaf->scalar)
    {
    case Scalar::U8: return Range{ 0, 255 };
    case Scalar::U16: return Range{ 0, 65535 };
    case Scalar::U32: return Range{ 0, 4294967295.0 };
    case Scalar::U64: return Range{ 0, kI64 };
    case Scalar::I8: return Range{ -128, 127 };
    case Scalar::I16: return Range{ -32768, 32767 };
    case Scalar::I32: return Range{ -2147483648.0, 2147483647.0 };
    case Scalar::I64: return Range{ -kI64, kI64 };
    case Scalar::F32: return Range{ -FLT_MAX, FLT_MAX };
    case Scalar::F64:
    case Scalar::Char: return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::string> RangeIssue(const Proto& proto, std::size_t column, const Value& value)
{
    const auto kind = proto.columns.at(column).kind;
    if (kind != Kind::Number && kind != Kind::VnumRange)
        return std::nullopt;
    const auto range = LeafRange(proto, column);
    if (!range)
        return std::nullopt;
    const auto number = static_cast<double>(value.number);
    if (number >= range->min && number <= range->max)
        return std::nullopt;
    return std::string("value does not fit the ") + ScalarName(LeafOf(proto, column)->scalar) + " field";
}

EditTable::EditTable(const Proto& proto, std::size_t extraColumns)
    : proto_(&proto)
    , extraColumns_(extraColumns)
{
}

Kind EditTable::KindOf(std::size_t column) const
{
    return column < proto_->columns.size() ? proto_->columns[column].kind : Kind::LocaleName;
}

void EditTable::Load(std::vector<Row> rows, UnknownMap unknown)
{
    rows_ = std::move(rows);
    for (auto& row : rows_)
        row.resize(ColumnCount());
    unknown_.clear();
    for (auto& [key, names] : unknown)
        if (!names.empty())
            unknown_.emplace(key, std::move(names));
    deleted_.assign(rows_.size(), 0);
    undo_.clear();
    redo_.clear();
    group_.reset();
    groupDepth_ = 0;
    MarkSaved();
}

const Unknown* EditTable::UnknownAt(std::size_t row, std::size_t column) const
{
    const auto it = unknown_.find({ row, column });
    return it == unknown_.end() ? nullptr : &it->second;
}

bool EditTable::Saved(std::size_t row) const
{
    return row < savedRows_.size() && !savedDeleted_[row];
}

bool EditTable::Added(std::size_t row) const
{
    return !Deleted(row) && !Saved(row);
}

bool EditTable::Dirty(std::size_t row, std::size_t column) const
{
    if (Deleted(row))
        return false;
    if (!Saved(row))
        return true;
    if (rows_[row][column] != savedRows_[row][column])
        return true;
    const auto now = unknown_.find({ row, column });
    const auto then = savedUnknown_.find({ row, column });
    const auto nowEmpty = now == unknown_.end();
    const auto thenEmpty = then == savedUnknown_.end();
    if (nowEmpty || thenEmpty)
        return nowEmpty != thenEmpty;
    return now->second != then->second;
}

std::size_t EditTable::DirtyCount() const
{
    std::size_t count = 0;
    for (std::size_t row = 0; row < rows_.size(); ++row)
    {
        const auto saved = Saved(row);
        if (Deleted(row))
            count += saved ? 1 : 0;
        else if (!saved)
            ++count;
        else
            for (std::size_t column = 0; column < ColumnCount(); ++column)
                count += Dirty(row, column) ? 1 : 0;
    }
    return count;
}

EditTable::Cell EditTable::CellAt(std::size_t row, std::size_t column) const
{
    Cell cell{ rows_.at(row).at(column), std::nullopt };
    if (const auto* const unknown = UnknownAt(row, column))
        cell.unknown = *unknown;
    return cell;
}

void EditTable::Put(std::size_t row, std::size_t column, const Cell& cell)
{
    rows_[row][column] = cell.value;
    if (cell.unknown && !cell.unknown->empty())
        unknown_[{ row, column }] = *cell.unknown;
    else
        unknown_.erase({ row, column });
}

void EditTable::Record(Entry entry)
{
    ++version_;
    redo_.clear();
    if (group_)
        group_->push_back(std::move(entry));
    else
        undo_.push_back(Step{ std::move(entry) });
}

void EditTable::Set(std::size_t row, std::size_t column, Value value)
{
    Entry entry;
    entry.row = row;
    entry.column = column;
    entry.before = CellAt(row, column);
    entry.after.value = std::move(value);
    const auto kind = KindOf(column);
    if (kind != Kind::Enum && kind != Kind::SubType)
        entry.after.unknown = entry.before.unknown;
    if (entry.after.value == entry.before.value && entry.after.unknown == entry.before.unknown)
        return;
    Put(row, column, entry.after);
    Record(std::move(entry));
}

void EditTable::SetUnknown(std::size_t row, std::size_t column, Unknown unknown)
{
    Entry entry;
    entry.row = row;
    entry.column = column;
    entry.before = CellAt(row, column);
    entry.after.value = entry.before.value;
    if (!unknown.empty())
        entry.after.unknown = std::move(unknown);
    if (entry.after.unknown == entry.before.unknown)
        return;
    Put(row, column, entry.after);
    Record(std::move(entry));
}

std::size_t EditTable::Append(Row row, const UnknownMap& unknown)
{
    row.resize(ColumnCount());
    rows_.push_back(std::move(row));
    deleted_.push_back(0);
    const auto index = rows_.size() - 1;
    for (const auto& [key, names] : unknown)
        unknown_[{ index, key.second }] = names;
    return index;
}

std::size_t EditTable::Add(Row row)
{
    Entry entry;
    entry.kind = EntryKind::Add;
    entry.added = row;
    entry.row = Append(std::move(row), {});
    const auto index = entry.row;
    Record(std::move(entry));
    return index;
}

std::size_t EditTable::Duplicate(std::size_t row)
{
    Entry entry;
    entry.kind = EntryKind::Add;
    entry.added = rows_.at(row);
    for (auto it = unknown_.lower_bound({ row, 0 }); it != unknown_.end() && it->first.first == row; ++it)
        entry.addedUnknown.emplace(it->first, it->second);
    entry.row = Append(entry.added, entry.addedUnknown);
    const auto index = entry.row;
    Record(std::move(entry));
    return index;
}

void EditTable::Delete(std::size_t row)
{
    if (Deleted(row))
        return;
    deleted_[row] = 1;
    Entry entry;
    entry.kind = EntryKind::Delete;
    entry.row = row;
    Record(std::move(entry));
}

void EditTable::Begin()
{
    if (groupDepth_++ == 0)
        group_.emplace();
}

void EditTable::Commit()
{
    if (groupDepth_ == 0)
        throw std::logic_error("Commit without Begin");
    if (--groupDepth_ > 0)
        return;
    if (!group_->empty())
        undo_.push_back(std::move(*group_));
    group_.reset();
}

void EditTable::Apply(const Entry& entry, bool forward)
{
    switch (entry.kind)
    {
    case EntryKind::Set:
        Put(entry.row, entry.column, forward ? entry.after : entry.before);
        return;
    case EntryKind::Delete:
        deleted_[entry.row] = forward ? 1 : 0;
        return;
    case EntryKind::Add:
        // A row the last save wrote into the file can't vanish: it becomes a deleted row instead.
        if (forward)
        {
            if (entry.row == rows_.size())
                Append(entry.added, entry.addedUnknown);
            else
                deleted_[entry.row] = 0;
        }
        else if (entry.row + 1 == rows_.size() && entry.row >= savedRows_.size())
        {
            for (std::size_t column = 0; column < ColumnCount(); ++column)
                unknown_.erase({ entry.row, column });
            rows_.pop_back();
            deleted_.pop_back();
        }
        else
            deleted_[entry.row] = 1;
        return;
    }
}

bool EditTable::Undo()
{
    if (group_ || undo_.empty())
        return false;
    auto step = std::move(undo_.back());
    undo_.pop_back();
    for (auto it = step.rbegin(); it != step.rend(); ++it)
        Apply(*it, false);
    ++version_;
    redo_.push_back(std::move(step));
    return true;
}

bool EditTable::Redo()
{
    if (group_ || redo_.empty())
        return false;
    auto step = std::move(redo_.back());
    redo_.pop_back();
    for (const auto& entry : step)
        Apply(entry, true);
    ++version_;
    undo_.push_back(std::move(step));
    return true;
}

void EditTable::MarkSaved()
{
    ++version_;
    savedRows_ = rows_;
    savedUnknown_ = unknown_;
    savedDeleted_ = deleted_;
}

std::string EditTable::FormatCell(std::size_t row, std::size_t column) const
{
    if (column >= proto_->columns.size())
        return rows_.at(row).at(column).text; // a country's locale name
    const auto& c = proto_->columns.at(column);
    const auto& values = rows_.at(row);
    std::string out;
    const auto* const unknown = UnknownAt(row, column);
    if (unknown && c.kind == Kind::Flags)
    {
        if (values[column].number != 0)
        {
            WriteCell(c, values, values[column], out);
            out += c.style.join;
        }
        for (std::size_t i = 0; i < unknown->size(); ++i)
        {
            if (i)
                out += c.style.join;
            out += (*unknown)[i];
        }
        return out;
    }
    if (unknown && (c.kind == Kind::Enum || c.kind == Kind::SubType))
        return unknown->front();
    WriteCell(c, values, values[column], out);
    return out;
}

std::string EditTable::FormatRow(std::size_t row) const
{
    std::string out;
    auto first = true;
    for (std::size_t column = 0; column < proto_->columns.size(); ++column)
    {
        const auto& c = proto_->columns[column];
        if (!c.InText())
            continue;
        if (!first)
            out += '\t';
        first = false;
        if (c.kind == Kind::Text || c.kind == Kind::LocaleName)
            AppendTextCell(out, rows_.at(row)[column].text);
        else
            out += FormatCell(row, column);
    }
    return out;
}

std::size_t EditTable::LiveCount() const
{
    return static_cast<std::size_t>(std::count(deleted_.begin(), deleted_.end(), 0));
}

std::vector<Row> EditTable::LiveRows() const
{
    std::vector<Row> live;
    for (std::size_t row = 0; row < rows_.size(); ++row)
        if (!Deleted(row))
            live.push_back(rows_[row]);
    return live;
}

}
