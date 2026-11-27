#include "ConditionBuilder.h"

#include "Statement.h"
#include "StatementText.h"

#include <eterproto/Text.h>
#include <eterproto/Tokens.h>

#include <algorithm>
#include <cctype>
#include <charconv>

namespace eterproto::app {
namespace {

bool IsText(Kind kind)
{
    return kind == Kind::Text || kind == Kind::LocaleName;
}

bool Identifier(std::string_view text)
{
    if (text.empty() || std::isdigit(static_cast<unsigned char>(text[0])))
        return false;
    return std::all_of(text.begin(), text.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

std::string Quote(std::string_view text)
{
    std::string out = "'";
    for (const auto c : text)
    {
        if (c == '\'')
            out += '\'';
        out += c;
    }
    return out + "'";
}

std::vector<std::string_view> Split(std::string_view text, char separator)
{
    std::vector<std::string_view> items;
    for (std::size_t start = 0; start <= text.size();)
    {
        const auto end = std::min(text.find(separator, start), text.size());
        if (const auto item = Trim(text.substr(start, end - start)); !item.empty())
            items.push_back(item);
        start = end + 1;
    }
    return items;
}

// One value as the WHERE grammar takes it for that column, or nullopt when it can't be one.
std::optional<std::string> Literal(const Column& column, std::string_view typed)
{
    if (IsText(column.kind))
        return Quote(typed);
    const auto value = Trim(typed);
    if (value.empty())
        return std::nullopt;
    switch (column.kind)
    {
    case Kind::Number:
    case Kind::VnumRange:
        if (ParseInteger(value))
            return std::string(value);
        return std::nullopt;
    case Kind::Real:
    {
        std::string number(value);
        std::replace(number.begin(), number.end(), ',', '.');
        double parsed = 0;
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), parsed);
        if (error != std::errc() || end != number.data() + number.size())
            return std::nullopt;
        return number;
    }
    case Kind::Flags:
        if (value == "NONE" || (column.tokens && column.tokens->Find(value)))
            return std::string(value);
        return std::nullopt;
    default:   // enum, subtype: a token (unknown ones too, as the grid keeps them) or a number
        if (Identifier(value) || ParseInteger(value))
            return std::string(value);
        return std::nullopt;
    }
}

std::optional<std::string> List(const Column& column, std::string_view typed)
{
    std::string out;
    for (const auto item : Split(typed, ','))
    {
        const auto literal = Literal(column, item);
        if (!literal)
            return std::nullopt;
        out += (out.empty() ? "" : ", ") + *literal;
    }
    if (out.empty())
        return std::nullopt;
    return "(" + out + ")";
}

std::optional<std::string> Pattern(std::string_view value, BuildOp op)
{
    if (value.empty())
        return std::nullopt;
    const auto contains = op == BuildOp::Contains || op == BuildOp::NotContains;
    const auto begins = op == BuildOp::BeginsWith || op == BuildOp::NotBeginsWith;
    const auto ends = op == BuildOp::EndsWith || op == BuildOp::NotEndsWith;
    return Quote(std::string(contains || ends ? "%" : "") + std::string(value) + (contains || begins ? "%" : ""));
}

}

const Column* BuildColumn(const Proto& proto, std::size_t column)
{
    if (column < proto.columns.size())
        return &proto.columns[column];
    if (column != kLevelColumn || !HasItemLevel(proto))
        return nullptr;
    static const Column level = [] {
        Column c;
        c.label = "LEVEL";
        c.field = "level";
        return c;
    }();
    return &level;
}

std::string BuildColumnName(const Proto& proto, std::size_t column)
{
    const auto* c = BuildColumn(proto, column);
    return c ? c->Name() : std::string();
}

std::vector<BuildOp> BuildOps(const Column& column)
{
    using enum BuildOp;
    switch (column.kind)
    {
    case Kind::Number:
    case Kind::VnumRange:
        return { Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual, Between, NotBetween, InList, NotInList };
    case Kind::Real:
        return { Equal, NotEqual, Less, LessEqual, Greater, GreaterEqual, Between, NotBetween };
    case Kind::Text:
    case Kind::LocaleName:
        return { Equal, NotEqual, Contains, NotContains, BeginsWith, NotBeginsWith, EndsWith, NotEndsWith, IsEmpty, IsNotEmpty, InList, NotInList };
    case Kind::Flags:
        return { Has, HasNot, Equal, NotEqual };
    default:
        return { Equal, NotEqual, InList, NotInList };
    }
}

const char* BuildOpLabel(BuildOp op)
{
    switch (op)
    {
    case BuildOp::Equal: return "=";
    case BuildOp::NotEqual: return "!=";
    case BuildOp::Less: return "<";
    case BuildOp::LessEqual: return "<=";
    case BuildOp::Greater: return ">";
    case BuildOp::GreaterEqual: return ">=";
    case BuildOp::Contains: return "contains";
    case BuildOp::NotContains: return "does not contain";
    case BuildOp::BeginsWith: return "begins with";
    case BuildOp::NotBeginsWith: return "does not begin with";
    case BuildOp::EndsWith: return "ends with";
    case BuildOp::NotEndsWith: return "does not end with";
    case BuildOp::IsEmpty: return "is empty";
    case BuildOp::IsNotEmpty: return "is not empty";
    case BuildOp::Between: return "is between";
    case BuildOp::NotBetween: return "is not between";
    case BuildOp::InList: return "is in list";
    case BuildOp::NotInList: return "is not in list";
    case BuildOp::Has: return "has";
    case BuildOp::HasNot: return "does not have";
    }
    return "?";
}

int BuildOpValues(BuildOp op)
{
    switch (op)
    {
    case BuildOp::IsEmpty:
    case BuildOp::IsNotEmpty: return 0;
    case BuildOp::Between:
    case BuildOp::NotBetween: return 2;
    case BuildOp::InList:
    case BuildOp::NotInList: return -1;
    default: return 1;
    }
}

std::optional<std::string> BuildCondition(const Proto& proto, const BuildPart& part)
{
    const auto* found = BuildColumn(proto, part.column);
    if (!found)
        return std::nullopt;
    const auto& column = *found;
    const auto ops = BuildOps(column);
    if (std::find(ops.begin(), ops.end(), part.op) == ops.end())
        return std::nullopt;
    const auto ref = part.column == kLevelColumn ? std::string("LEVEL") : ColumnRef(proto, part.column);
    const auto one = [&]() { return Literal(column, part.value); };

    switch (part.op)
    {
    case BuildOp::Equal:
    case BuildOp::NotEqual:
    {
        std::optional<std::string> value;
        if (column.kind == Kind::Flags)
        {
            // An exact set: "AGGR | NOMOVE".
            std::string set;
            auto typed = part.value;
            std::replace(typed.begin(), typed.end(), ',', '|');
            for (const auto token : Split(typed, '|'))
            {
                const auto literal = Literal(column, token);
                if (!literal)
                    return std::nullopt;
                set += (set.empty() ? "" : " | ") + *literal;
            }
            if (!set.empty())
                value = set;
        }
        else
            value = one();
        if (!value)
            return std::nullopt;
        return ref + (part.op == BuildOp::Equal ? " = " : " != ") + *value;
    }
    case BuildOp::Less:
    case BuildOp::LessEqual:
    case BuildOp::Greater:
    case BuildOp::GreaterEqual:
        if (const auto value = one())
            return ref + " " + BuildOpLabel(part.op) + " " + *value;
        return std::nullopt;
    case BuildOp::Contains:
    case BuildOp::BeginsWith:
    case BuildOp::EndsWith:
        if (const auto pattern = Pattern(part.value, part.op))
            return ref + " LIKE " + *pattern;
        return std::nullopt;
    case BuildOp::NotContains:
    case BuildOp::NotBeginsWith:
    case BuildOp::NotEndsWith:
        if (const auto pattern = Pattern(part.value, part.op))
            return ref + " NOT LIKE " + *pattern;
        return std::nullopt;
    case BuildOp::IsEmpty: return ref + " = ''";
    case BuildOp::IsNotEmpty: return ref + " != ''";
    case BuildOp::Between:
    case BuildOp::NotBetween:
    {
        const auto low = one();
        const auto high = Literal(column, part.value2);
        if (!low || !high)
            return std::nullopt;
        return ref + (part.op == BuildOp::Between ? " BETWEEN " : " NOT BETWEEN ") + *low + " AND " + *high;
    }
    case BuildOp::InList:
    case BuildOp::NotInList:
        if (const auto list = List(column, part.value))
            return ref + (part.op == BuildOp::InList ? " IN " : " NOT IN ") + *list;
        return std::nullopt;
    case BuildOp::Has:
    case BuildOp::HasNot:
    {
        const auto value = Trim(part.value);
        if (!column.tokens || !column.tokens->Find(value))
            return std::nullopt;
        return (part.op == BuildOp::HasNot ? "NOT " : "") + ref + " HAS " + std::string(value);
    }
    }
    return std::nullopt;
}

std::string BuildWhere(const Proto& proto, std::span<const BuildPart> parts)
{
    std::string out;
    for (const auto& part : parts)
    {
        if (!part.on)
            continue;
        const auto condition = BuildCondition(proto, part);
        if (!condition)
            continue;
        if (!out.empty())
            out += part.orBefore ? " OR " : " AND ";
        out += *condition;
    }
    return out;
}

std::string AddCondition(std::string_view where, std::string_view condition)
{
    const auto before = Trim(where);
    const auto added = Trim(condition);
    if (before.empty())
        return std::string(added);
    if (added.empty())
        return std::string(before);
    const auto wrap = [](std::string_view text) { return HasTopLevelOr(text) ? "(" + std::string(text) + ")" : std::string(text); };
    return wrap(before) + " AND " + wrap(added);
}

std::string AddWhere(std::string_view statement, std::string_view condition)
{
    // The WHERE keyword outside quotes, as a whole word.
    char quote = 0;
    for (std::size_t i = 0; i + 5 <= statement.size(); ++i)
    {
        const auto c = statement[i];
        if (quote)
        {
            if (c == quote)
                quote = 0;
            continue;
        }
        if (c == '\'' || c == '"')
        {
            quote = c;
            continue;
        }
        const auto word = statement.substr(i, 5);
        const auto isWhere = std::equal(word.begin(), word.end(), "WHERE", [](char a, char b) { return std::toupper(static_cast<unsigned char>(a)) == b; });
        const auto edge = [](char ch) { return !(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'); };
        if (isWhere && (i == 0 || edge(statement[i - 1])) && (i + 5 == statement.size() || edge(statement[i + 5])))
            return std::string(statement.substr(0, i + 5)) + " " + AddCondition(statement.substr(i + 5), condition);
    }
    const auto head = Trim(statement);
    if (Trim(condition).empty())
        return std::string(head);
    return std::string(head) + " WHERE " + std::string(Trim(condition));
}

std::vector<std::string> CellConditions(const Proto& proto, std::size_t column, std::string_view shown)
{
    if (column >= proto.columns.size())
        return {};
    const auto& c = proto.columns[column];
    const auto ref = ColumnRef(proto, column);
    if (IsText(c.kind))
        return { ref + " = " + Quote(shown), ref + " != " + Quote(shown), ref + " LIKE " + Quote("%" + std::string(shown) + "%") };
    auto value = Trim(shown);
    if (c.kind == Kind::Flags)
    {
        if (value.empty() || value == c.style.none || value == "NONE")
            return { ref + " = NONE", ref + " != NONE" };
        const auto tokens = Split(value, Delimiter(c.style.join));
        std::vector<std::string> has;
        std::vector<std::string> hasNot;
        for (const auto token : tokens)
            if (c.tokens && c.tokens->Find(token))
            {
                has.push_back(ref + " HAS " + std::string(token));
                hasNot.push_back("NOT " + ref + " HAS " + std::string(token));
            }
        has.insert(has.end(), hasNot.begin(), hasNot.end());
        return has;
    }
    if (c.kind == Kind::VnumRange)
        value = Trim(value.substr(0, value.find('~')));
    const auto literal = Literal(c, value);
    if (!literal)
        return {};
    std::vector<std::string> out{ ref + " = " + *literal, ref + " != " + *literal };
    if (c.kind == Kind::Number || c.kind == Kind::Real || c.kind == Kind::VnumRange)
    {
        out.push_back(ref + " >= " + *literal);
        out.push_back(ref + " <= " + *literal);
    }
    return out;
}

}
