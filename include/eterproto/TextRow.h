#pragma once

#include "Model.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace eterproto {

inline void ReadInteger(std::int64_t& target, std::string_view text, Context& ctx)
{
    const auto token = Trim(text);
    if (token.empty())
    {
        target = 0;
        return;
    }
    if (const auto number = ParseInteger(token))
    {
        target = *number;
        return;
    }
    ctx.Fail(token, "not a number");
    target = ParseLeadingInteger(token);
}

inline void ReadVnumRange(Value& value, std::string_view token, Context& ctx)
{
    value.number = 0;
    value.extra = 0;
    const auto tilde = token.find('~');
    if (tilde == std::string_view::npos)
    {
        if (const auto number = ParseInteger(token))
        {
            value.number = *number;
            return;
        }
        ctx.Fail(token, "invalid vnum");
        return;
    }
    const auto start = ParseInteger(token.substr(0, tilde));
    const auto end = ParseInteger(token.substr(tilde + 1));
    if (!start || !end || *start == 0 || (*end != 0 && *end < *start))
    {
        ctx.Fail(token, "invalid vnum range");
        return;
    }
    value.number = *start;
    value.extra = *end == 0 ? 0 : *end - *start;
}

// A vnum is a dword: anything else would come back from the binary as another vnum. The caller sets ctx.column.
inline void CheckKey(const Proto& proto, const Row& row, Context& ctx)
{
    const auto vnum = row[proto.key].number;
    if (vnum < 0 || vnum > 0xFFFFFFFFll)
        ctx.Fail(std::to_string(vnum), "invalid vnum");
}

inline void ReadCell(const Column& column, const Row& row, Value& value, std::string_view text, Context& ctx)
{
    switch (column.kind)
    {
    case Kind::Number:
        ReadInteger(value.number, text, ctx);
        return;
    case Kind::Real:
    {
        const auto token = Trim(text);
        if (token.empty())
        {
            value.real = 0;
            return;
        }
        if (const auto real = ParseReal(token))
        {
            value.real = static_cast<float>(*real);
            return;
        }
        ctx.Fail(token, "not a number");
        value.real = static_cast<float>(ParseLeadingReal(token));
        return;
    }
    case Kind::Text:
    case Kind::LocaleName:
        value.text.assign(text);
        return;
    case Kind::Enum:
    {
        const auto parsed = ParseEnum(*column.tokens, text, column.style);
        if (!parsed)
        {
            ctx.Fail(Trim(text), "unknown token", column.required);
            value.number = NoneValue(column.style);
            return;
        }
        if (column.required && *parsed == NoneValue(column.style))
            ctx.Fail(Trim(text), "value required", true);
        value.number = *parsed;
        return;
    }
    case Kind::Flags:
    {
        const auto parsed = ParseFlags(*column.tokens, text, Delimiter(column.style.join));
        for (const auto token : parsed.unknown)
            ctx.Fail(token, "unknown flag");
        value.number = static_cast<std::int64_t>(parsed.bits);
        return;
    }
    case Kind::SubType:
    {
        const auto parsed = ParseSubType(*column.subtypes, row[column.parent].number, text);
        if (!parsed)
        {
            ctx.Fail(Trim(text), "unknown subtype", column.required);
            value.number = -1;
            return;
        }
        value.number = *parsed;
        return;
    }
    case Kind::VnumRange:
        ReadVnumRange(value, Trim(text), ctx);
        return;
    }
}

inline void WriteCell(const Column& column, const Row& row, const Value& value, std::string& out)
{
    switch (column.kind)
    {
    case Kind::Number:
        AppendInteger(out, value.number);
        return;
    case Kind::Real:
        AppendReal(out, value.real);
        return;
    case Kind::Text:
    case Kind::LocaleName:
        out += value.text;
        return;
    case Kind::Enum:
        FormatEnum(out, *column.tokens, value.number, column.style);
        return;
    case Kind::Flags:
        FormatFlags(out, *column.tokens, static_cast<std::uint64_t>(value.number), column.style);
        return;
    case Kind::SubType:
    {
        const auto& parentColumn = row.size() > column.parent ? row[column.parent] : value;
        const auto parentNone = column.parent == kNoColumn || IsNoneValue(TokenStyle{}, parentColumn.number);
        FormatSubType(out, *column.subtypes, parentColumn.number, value.number, parentNone || IsNoneValue(TokenStyle{}, value.number));
        return;
    }
    case Kind::VnumRange:
        AppendInteger(out, value.number);
        if (value.extra > 0)
        {
            out += '~';
            AppendInteger(out, value.number + value.extra);
        }
        return;
    }
}

inline void ReadTextRow(const Proto& proto, Row& row, std::span<const std::string_view> cells, Context& ctx)
{
    row.resize(proto.columns.size());
    std::size_t index = 0;
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        if (!column.InText())
            continue;
        ctx.column = column.label;
        ReadCell(column, row, row[i], index < cells.size() ? cells[index] : std::string_view{}, ctx);
        ++index;
        if (ctx.Stopped())
            break;
    }
    if (proto.key != kNoColumn && !ctx.Stopped())
    {
        ctx.column = proto.columns[proto.key].label;
        CheckKey(proto, row, ctx);
    }
    ctx.column = {};
}

// The txt reader (cCsvFile rules) takes a quoted cell verbatim, with "" for a quote and a line break continuing the cell.
// lineEnd: the cell ends its line, where the reader trims spaces, so a trailing space needs the quotes too.
inline void AppendTextCell(std::string& out, std::string_view text, bool lineEnd = false)
{
    if (text.find_first_of("\t\"\r\n") == std::string_view::npos && !(lineEnd && text.ends_with(' ')))
    {
        out += text;
        return;
    }
    out += '"';
    for (const auto c : text)
    {
        if (c == '"')
            out += '"';
        out += c;
    }
    out += '"';
}

inline void WriteTextRow(const Proto& proto, const Row& row, std::string& out)
{
    auto first = true;
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        if (!column.InText())
            continue;
        if (!first)
            out += '\t';
        if (column.kind == Kind::Text || column.kind == Kind::LocaleName)
            AppendTextCell(out, row[i].text);
        else
            WriteCell(column, row, row[i], out);
        first = false;
    }
}

inline std::string TextHeader(const Proto& proto)
{
    std::string header;
    for (const auto& column : proto.columns)
    {
        if (!column.InText())
            continue;
        if (!header.empty())
            header += '\t';
        header += column.label;
    }
    return header;
}

// Cells are read by position. Another column count is another layout (a txt of another profile), so every later column
// would be misread: strict mode stops. Other names with the right count (another tool's spelling) read fine: a warning.
inline void CheckTextHeader(const Proto& proto, std::span<const std::string_view> cells, Context& ctx)
{
    auto count = cells.size();
    while (count > 0 && Trim(cells[count - 1]).empty())   // a trailing tab
        --count;
    std::size_t expected = 0;
    for (const auto& column : proto.columns)
        expected += column.InText();
    if (count != expected)
    {
        auto message = "the file has " + std::to_string(count) + " columns, the profile " + std::to_string(expected) + ": a txt of another profile?";
        if (ctx.Lenient())
            ctx.Warn({}, std::move(message));
        else
            ctx.Fail({}, std::move(message));
        return;
    }
    std::size_t index = 0;
    for (const auto& column : proto.columns)
    {
        if (!column.InText())
            continue;
        if (const auto actual = Trim(cells[index++]); actual != column.label)
        {
            ctx.column = column.label;
            ctx.Warn(actual, "read by position; the file's header calls it");
            ctx.column = {};
            return;
        }
    }
}

template <class Lookup>
void ApplyLocale(const Proto& proto, Row& row, Lookup lookup)
{
    if (proto.locale == kNoColumn || proto.key == kNoColumn)
        return;
    const auto vnum = static_cast<std::uint32_t>(row[proto.key].number);
    if (const std::optional<std::string_view> name = lookup(vnum))
        row[proto.locale].text.assign(*name);
    else if (proto.localeFallback != kNoColumn)
        row[proto.locale].text = row[proto.localeFallback].text;
}

}
