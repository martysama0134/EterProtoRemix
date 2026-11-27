#pragma once

#include "Codepage.h"
#include "EditTable.h"

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

class StatementError : public std::runtime_error
{
public:
    // position: 1-based character column in the statement.
    StatementError(std::size_t position, std::string message);
    std::size_t Position() const noexcept { return position_; }

private:
    std::size_t position_;
};

// The proto name after UPDATE ("mob_proto" -> "mob").
// position, when given, receives the name's character column.
std::string StatementProto(std::string_view text, std::size_t* position = nullptr);

// One cell an UPDATE changes.
struct Change
{
    std::size_t row = 0;
    std::size_t column = 0;
    Value before;
    Value after;
    Unknown unknownBefore;
    Unknown unknownAfter;
    bool clamped = false;
};

struct Preview
{
    std::vector<Change> changes;   // only cells whose value or unknown tokens change
    std::size_t rowsMatched = 0;
    std::size_t clampedCount = 0;
};

namespace detail {
struct Condition;
struct UpdatePlan;
}

// True when conditions on this proto may use LEVEL although it has no such column: an item's level is the value of
// its first limit pair whose type is LEVEL. It can't be assigned.
bool HasItemLevel(const Proto& proto);
// That LEVEL for one row (0 when no limit is LEVEL).
std::int64_t ItemLevel(const EditTable& table, std::size_t row);

// A WHERE body bound to one table's columns and tokens. An empty condition matches every row.
class Filter
{
public:
    Filter(std::string_view condition, const EditTable& table, const Codepages& codepages);
    bool Match(const EditTable& table, std::size_t row) const;

private:
    std::shared_ptr<const detail::Condition> condition_;
    Codepages codepages_;
};

// UPDATE <proto> SET <col> = <expr> [, ...] [WHERE <cond>]
class Update
{
public:
    Update(std::string_view statement, const EditTable& table, const Codepages& codepages);
    std::size_t AssignmentCount() const noexcept;
    // scope[row] != 0 limits the rows; deleted rows never match. Writes nothing.
    Preview Plan(const EditTable& table, const std::vector<char>* scope = nullptr) const;
    // Applies a preview as one undo step.
    void Apply(EditTable& table, const Preview& preview) const;

private:
    std::shared_ptr<const detail::UpdatePlan> plan_;
    Codepages codepages_;
};

struct StatementExample
{
    std::string statement;
    std::string note;   // what it does, one line
};

// Ready-made statements for the table's proto, only those its profile's columns and tokens can run.
std::vector<StatementExample> StatementExamples(const EditTable& table, const Codepages& codepages);

}
