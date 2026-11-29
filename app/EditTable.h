#pragma once

#include <eterproto/Model.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace eterproto::app {

// Tokens the schema doesn't define. Flags: the unknown names; enum/subtype: the one original token.
using Unknown = std::vector<std::string>;
using UnknownMap = std::map<std::pair<std::size_t, std::size_t>, Unknown>;

struct Range
{
    double min = 0;
    double max = 0;
};

// The range of the column's field in the struct pack writes (else the server struct); nullopt when no numeric leaf.
std::optional<Range> LeafRange(const Proto& proto, std::size_t column);
// "value does not fit the u8 field", or nullopt.
std::optional<std::string> RangeIssue(const Proto& proto, std::size_t column, const Value& value);

// Rows of one proto as the editor sees them: values, unknown tokens, what changed since the last save, undo.
// Rows are addressed by a stable index; deleted rows stay in place.
class EditTable
{
public:
    // extraColumns: text columns after the proto's own (country mode: one locale name per country).
    explicit EditTable(const Proto& proto, std::size_t extraColumns = 0);

    const Proto& Schema() const noexcept { return *proto_; }
    std::size_t ColumnCount() const noexcept { return proto_->columns.size() + extraColumns_; }
    // The extra columns are locale names.
    Kind KindOf(std::size_t column) const;

    // Replaces everything; no undo, nothing dirty.
    void Load(std::vector<Row> rows, UnknownMap unknown);

    std::size_t Size() const noexcept { return rows_.size(); }
    const Row& At(std::size_t row) const { return rows_.at(row); }
    const Unknown* UnknownAt(std::size_t row, std::size_t column) const;
    bool Deleted(std::size_t row) const { return deleted_.at(row) != 0; }
    // Live and not in the file as of the last save.
    bool Added(std::size_t row) const;
    bool Dirty(std::size_t row, std::size_t column) const;
    // Dirty cells of saved live rows + added rows + deleted saved rows.
    std::size_t DirtyCount() const;

    // Enum/subtype: clears the unknown token. Flags: keeps unknown names.
    void Set(std::size_t row, std::size_t column, Value value);
    void SetUnknown(std::size_t row, std::size_t column, Unknown unknown);
    std::size_t Add(Row row);
    std::size_t Duplicate(std::size_t row);
    void Delete(std::size_t row);

    // Edits between Begin and Commit are one undo step; edits outside are a step each.
    void Begin();
    void Commit();
    bool Undo();
    bool Redo();
    std::size_t UndoDepth() const noexcept { return undo_.size(); }
    std::size_t RedoDepth() const noexcept { return redo_.size(); }

    void MarkSaved();
    // True when the row was in the file as of the last save.
    bool Saved(std::size_t row) const;

    std::string FormatCell(std::size_t row, std::size_t column) const;
    // txt columns joined by tabs, text cells quoted when needed.
    std::string FormatRow(std::size_t row) const;
    std::vector<Row> LiveRows() const;
    std::size_t LiveCount() const;
    // Changes with every edit, undo, redo, load and save; lets views cache what they derive.
    std::size_t Version() const noexcept { return version_; }

private:
    struct Cell
    {
        Value value;
        std::optional<Unknown> unknown;
    };

    enum class EntryKind
    {
        Set,
        Add,
        Delete,
    };

    struct Entry
    {
        EntryKind kind = EntryKind::Set;
        std::size_t row = 0;
        std::size_t column = 0;
        Cell before;
        Cell after;
        Row added;
        UnknownMap addedUnknown;
    };

    using Step = std::vector<Entry>;

    Cell CellAt(std::size_t row, std::size_t column) const;
    void Put(std::size_t row, std::size_t column, const Cell& cell);
    void Record(Entry entry);
    void Apply(const Entry& entry, bool forward);
    std::size_t Append(Row row, const UnknownMap& unknown);

    const Proto* proto_;
    std::size_t extraColumns_ = 0;
    std::vector<Row> rows_;
    UnknownMap unknown_;
    std::vector<char> deleted_;
    std::vector<Row> savedRows_;
    UnknownMap savedUnknown_;
    std::vector<char> savedDeleted_;
    std::vector<Step> undo_;
    std::vector<Step> redo_;
    std::optional<Step> group_;
    int groupDepth_ = 0;
    std::size_t version_ = 0;
};

}
