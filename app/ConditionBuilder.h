#pragma once

#include <eterproto/Model.h>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// The GUI's condition builder (the grid's Where line, Mass update's WHERE): rows of column, operator and value that
// become WHERE text, so nobody has to type it.
enum class BuildOp
{
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Contains,
    NotContains,
    BeginsWith,
    NotBeginsWith,
    EndsWith,
    NotEndsWith,
    IsEmpty,
    IsNotEmpty,
    Between,
    NotBetween,
    InList,
    NotInList,
    Has,
    HasNot,
};

struct BuildPart
{
    bool on = true;
    bool orBefore = false;   // joined to the part before with OR instead of AND
    std::size_t column = kNoColumn;
    BuildOp op = BuildOp::Equal;
    std::string value;       // InList / NotInList: values separated by commas
    std::string value2;      // the upper bound of Between / NotBetween
};

// Items have no LEVEL column, but conditions take LEVEL (HasItemLevel): the builder and the grid's sort list it as
// this column.
inline constexpr std::size_t kLevelColumn = kNoColumn - 1;
// The column a part names: the proto's own, or a number column named LEVEL for kLevelColumn on items; null otherwise.
const Column* BuildColumn(const Proto& proto, std::size_t column);
std::string BuildColumnName(const Proto& proto, std::size_t column);

// The operators that column's kind can run, in menu order.
std::vector<BuildOp> BuildOps(const Column& column);
const char* BuildOpLabel(BuildOp op);
// How many values the operator takes: 0 (is empty), 1, 2 (between) or -1 (a list).
int BuildOpValues(BuildOp op);

// "LEVEL >= 5", "NAME LIKE '%Wolf%'", "NOT AI_FLAG HAS AGGR"...; nullopt when a value is missing or doesn't fit the
// column (a word in a number column, a flag the column doesn't have), so a half-filled row never breaks the WHERE.
std::optional<std::string> BuildCondition(const Proto& proto, const BuildPart& part);
// The ticked, complete parts joined with AND / OR ("" when none).
std::string BuildWhere(const Proto& proto, std::span<const BuildPart> parts);

// where AND condition, each in parentheses when it has an OR of its own.
std::string AddCondition(std::string_view where, std::string_view condition);
// The statement with condition added to its WHERE (AND), or a WHERE added when it has none.
std::string AddWhere(std::string_view statement, std::string_view condition);

// A cell's right-click filters, from its value as the grid shows it: =, != (and >=, <= for numbers, LIKE for text,
// HAS / NOT HAS per flag).
std::vector<std::string> CellConditions(const Proto& proto, std::size_t column, std::string_view shown);

}
