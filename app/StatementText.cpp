#include "StatementText.h"

#include <eterproto/Text.h>
#include <eterproto/Tokens.h>

#include <algorithm>

namespace eterproto::app {

// Declared in Statement.h, which is not included here: it brings EditTable's Range, which clashes with Range below.
bool HasItemLevel(const Proto& proto);

namespace {

bool PlainIdentifier(std::string_view text)
{
    if (text.empty() || (text[0] >= '0' && text[0] <= '9'))
        return false;
    return std::all_of(text.begin(), text.end(), [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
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
    out += '\'';
    return out;
}

std::size_t FindLabel(const Proto& proto, std::string_view label)
{
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
        if (proto.columns[i].label == label)
            return i;
    return kNoColumn;
}

std::string Range(const std::string& column, const std::optional<std::int64_t>& from, const std::optional<std::int64_t>& to)
{
    if (from && to)
        return column + " BETWEEN " + std::to_string(*from) + " AND " + std::to_string(*to);
    if (from)
        return column + " >= " + std::to_string(*from);
    if (to)
        return column + " <= " + std::to_string(*to);
    return {};
}

// True when OR appears outside parentheses and quotes, so joining with AND needs parentheses.
bool HasTopLevelOr(std::string_view text)
{
    int depth = 0;
    char quote = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto c = text[i];
        if (quote)
        {
            if (c == quote)
                quote = 0;
            continue;
        }
        if (c == '\'' || c == '"')
            quote = c;
        else if (c == '(')
            ++depth;
        else if (c == ')')
            --depth;
        else if (depth == 0 && (c == 'O' || c == 'o') && i + 1 < text.size() && (text[i + 1] == 'R' || text[i + 1] == 'r'))
        {
            const auto before = i == 0 || !PlainIdentifier(text.substr(i - 1, 1));
            const auto after = i + 2 >= text.size() || !PlainIdentifier(text.substr(i + 2, 1));
            if (before && after)
                return true;
        }
    }
    return false;
}

}

std::string ColumnRef(const Proto& proto, std::size_t column)
{
    const auto& c = proto.columns.at(column);
    if (c.label.empty())
        return PlainIdentifier(c.field) ? c.field : "\"" + c.field + "\"";
    return PlainIdentifier(c.label) ? c.label : "\"" + c.label + "\"";
}

std::string FilterCondition(const Proto& proto, const FilterBar& bar)
{
    std::vector<std::string> parts;
    const auto search = Trim(bar.search);
    if (!search.empty() && proto.key != kNoColumn)
    {
        const auto key = ColumnRef(proto, proto.key);
        const auto dash = search.find('-');
        if (const auto number = ParseInteger(search))
            parts.push_back(key + " = " + std::to_string(*number));
        else if (dash != std::string_view::npos && ParseInteger(search.substr(0, dash)) && ParseInteger(search.substr(dash + 1)))
            parts.push_back(key + " BETWEEN " + std::to_string(*ParseInteger(search.substr(0, dash))) + " AND " + std::to_string(*ParseInteger(search.substr(dash + 1))));
        else
        {
            std::vector<std::string> names;
            const auto pattern = Quote("%" + std::string(search) + "%");
            if (proto.localeFallback != kNoColumn)
                names.push_back(ColumnRef(proto, proto.localeFallback) + " LIKE " + pattern);
            if (proto.locale != kNoColumn)
                names.push_back(ColumnRef(proto, proto.locale) + " LIKE " + pattern);
            if (names.size() == 1)
                parts.push_back(names[0]);
            else if (names.size() == 2)
                parts.push_back("(" + names[0] + " OR " + names[1] + ")");
        }
    }
    if (proto.key != kNoColumn)
        if (auto range = Range(ColumnRef(proto, proto.key), bar.vnumFrom, bar.vnumTo); !range.empty())
            parts.push_back(std::move(range));
    if (const auto level = FindLabel(proto, "LEVEL"); level != kNoColumn || HasItemLevel(proto))
        if (auto range = Range(level != kNoColumn ? ColumnRef(proto, level) : std::string("LEVEL"), bar.levelFrom, bar.levelTo); !range.empty())
            parts.push_back(std::move(range));
    for (const auto& [column, value] : bar.enums)
    {
        const auto& c = proto.columns.at(column);
        std::string token;
        if (c.kind == Kind::Enum && c.tokens && !IsNoneValue(*c.tokens, c.style, value))
            FormatEnum(token, *c.tokens, value, c.style);
        if (token.empty())
            token = std::to_string(value);
        parts.push_back(ColumnRef(proto, column) + " = " + token);
    }
    if (const auto where = Trim(bar.where); !where.empty())
        parts.push_back("(" + std::string(where) + ")");

    std::string out;
    for (const auto& part : parts)
    {
        if (!out.empty())
            out += " AND ";
        out += part;
    }
    return out;
}

std::string FormStatement(const Proto& proto, const Form& form, const std::string& filterCondition)
{
    const auto& column = proto.columns.at(form.column);
    const auto ref = ColumnRef(proto, form.column);
    const auto text = column.kind == Kind::Text || column.kind == Kind::LocaleName;
    std::string value(Trim(form.value));
    if (!text)
        std::replace(value.begin(), value.end(), ',', '.');

    std::string expr;
    if (text)
        expr = Quote(value);
    else
    {
        switch (form.op)
        {
        case FormOp::Multiply: expr = ref + " * " + value; break;
        case FormOp::Add: expr = ref + " + " + value; break;
        case FormOp::Set: expr = value; break;
        case FormOp::Percent: expr = ref + " * (1 + " + value + " / 100)"; break;
        }
        if (form.round == FormRound::Down)
            expr = "FLOOR(" + expr + ")";
        else if (form.round == FormRound::Up)
            expr = "CEIL(" + expr + ")";
    }

    auto statement = "UPDATE " + proto.name + " SET " + ref + " = " + expr;
    const auto skipZero = form.skipZero && !text && column.kind != Kind::Flags;
    std::string where = filterCondition;
    if (skipZero)
    {
        if (!where.empty() && HasTopLevelOr(where))
            where = "(" + where + ")";
        where += (where.empty() ? "" : " AND ") + ref + " != 0";
    }
    if (!where.empty())
        statement += " WHERE " + where;
    return statement;
}

std::size_t DefaultFormColumn(const Proto& proto)
{
    // What a mass update usually changes; matched by field, which every profile names the same.
    for (const auto* const field : { "exp", "gold" })
        for (std::size_t i = 0; i < proto.columns.size(); ++i)
            if (proto.columns[i].field == field && proto.columns[i].InText())
                return i;
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
        if (i != proto.key && (proto.columns[i].kind == Kind::Number || proto.columns[i].kind == Kind::Real) && proto.columns[i].InText())
            return i;
    return 0;
}

}
