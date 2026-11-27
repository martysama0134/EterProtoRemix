#pragma once

#include <eterproto/Model.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eterproto::app {

// The GUI's filter bar; FilterCondition turns it into a WHERE body.
struct FilterBar
{
    std::string search;   // a vnum, "a-b", or a name substring
    std::optional<std::int64_t> vnumFrom;
    std::optional<std::int64_t> vnumTo;
    std::optional<std::int64_t> levelFrom;
    std::optional<std::int64_t> levelTo;
    std::vector<std::pair<std::size_t, std::int64_t>> enums;   // column -> value
    std::string where;   // the user's Where line, appended in parentheses
};

// "" when nothing is set.
std::string FilterCondition(const Proto& proto, const FilterBar& bar);

enum class FormOp
{
    Multiply,
    Add,
    Set,
    Percent,
};

enum class FormRound
{
    Nearest,
    Down,
    Up,
};

struct Form
{
    std::size_t column = 0;
    FormOp op = FormOp::Multiply;
    std::string value;   // as typed; "," is accepted as the decimal point
    FormRound round = FormRound::Nearest;
    bool skipZero = true;
};

std::string FormStatement(const Proto& proto, const Form& form, const std::string& filterCondition);
// The column the form starts on: a mob's EXP, an item's GOLD, else the first number column of the txt.
std::size_t DefaultFormColumn(const Proto& proto);

// True when OR appears outside parentheses and quotes, so joining with AND needs parentheses.
bool HasTopLevelOr(std::string_view text);

// How a statement names a column: its label when that is a plain identifier, else "label" (or the field id).
std::string ColumnRef(const Proto& proto, std::size_t column);

}
