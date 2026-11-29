#pragma once

#include "TextRow.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace eterproto {

struct SqlOptions
{
    std::string table;
    std::string localeColumn = "locale_name";
    bool setsByName = false;
    bool rangeColumn = false;
    std::size_t batchRows = 500;
};

inline void AppendIdentifier(std::string& out, std::string_view name)
{
    out += '`';
    for (const auto c : name)
    {
        if (c == '`')
            out += '`';
        out += c;
    }
    out += '`';
}

inline std::string_view SqlName(const Column& column, const SqlOptions& options)
{
    if (column.kind == Kind::LocaleName && !options.localeColumn.empty())
        return options.localeColumn;
    return column.sql;
}

template <class F>
void ForEachSqlColumn(const Proto& proto, const SqlOptions& options, F&& fn)
{
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
    {
        const auto& column = proto.columns[i];
        if (!column.InSql())
            continue;
        fn(i, SqlName(column, options), false);
        if (column.kind == Kind::VnumRange && options.rangeColumn && !column.sqlRange.empty())
            fn(i, std::string_view(column.sqlRange), true);
    }
}

inline std::string SelectQuery(const Proto& proto, const SqlOptions& options)
{
    std::string sql = "SELECT ";
    auto first = true;
    ForEachSqlColumn(proto, options, [&](std::size_t index, std::string_view name, bool isRange) {
        if (!first)
            sql += ", ";
        AppendIdentifier(sql, name);
        if (!isRange && proto.columns[index].sqlSet && !options.setsByName)
            sql += "+0";
        first = false;
    });
    sql += " FROM ";
    AppendIdentifier(sql, options.table);
    sql += " ORDER BY ";
    AppendIdentifier(sql, proto.columns[proto.key].sql);
    sql += ";\n";
    return sql;
}

inline void ReadSqlCell(const Column& column, const Row& row, Value& value, std::string_view text, Context& ctx)
{
    const auto token = Trim(text);
    switch (column.kind)
    {
    case Kind::VnumRange:
        ReadInteger(value.number, token, ctx);
        return;
    case Kind::Flags:
    {
        const auto parsed = ParseFlags(*column.tokens, token, ',');
        for (const auto unknown : parsed.unknown)
            ctx.Fail(unknown, "unknown flag");
        value.number = static_cast<std::int64_t>(parsed.bits);
        return;
    }
    case Kind::Enum:
    case Kind::SubType:
        if (token.empty())
        {
            value.number = 0;
            return;
        }
        break;
    default:
        break;
    }
    ReadCell(column, row, value, text, ctx);
}

inline void ReadSqlRow(const Proto& proto, Row& row, std::span<const std::string_view> cells, Context& ctx, const SqlOptions& options)
{
    row.assign(proto.columns.size(), Value{});
    std::size_t index = 0;
    ForEachSqlColumn(proto, options, [&](std::size_t column, std::string_view name, bool isRange) {
        const auto text = index < cells.size() ? cells[index] : std::string_view{};
        ++index;
        if (ctx.Stopped())
            return;
        ctx.column = name;
        if (isRange)
            ReadInteger(row[column].extra, text, ctx);
        else
            ReadSqlCell(proto.columns[column], row, row[column], text, ctx);
    });
    if (proto.key != kNoColumn && !ctx.Stopped())
    {
        const auto keyName = SqlName(proto.columns[proto.key], options);
        ctx.column = keyName;
        CheckKey(proto, row, ctx);
    }
    ctx.column = {};
}

inline void WriteSqlValue(const Column& column, const Value& value, std::string& out)
{
    switch (column.kind)
    {
    case Kind::Text:
    case Kind::LocaleName:
        AppendSqlHex(out, value.text);
        return;
    case Kind::Real:
        AppendReal(out, value.real);
        return;
    case Kind::Enum:
    case Kind::SubType:
        AppendInteger(out, value.number < 0 ? (value.number & 0xFF) : value.number);
        return;
    default:
        AppendInteger(out, value.number);
        return;
    }
}

// Upsert, not REPLACE: REPLACE deletes the row first, resetting every column the schema does not model.
// The server's strict mode stays on, so a value the column cannot hold fails the transaction instead of being cut.
inline std::string UpsertScript(const Proto& proto, std::span<const Row> rows, const SqlOptions& options)
{
    std::string head = "INSERT INTO ";
    AppendIdentifier(head, options.table);
    head += " (";
    std::string update = "ON DUPLICATE KEY UPDATE ";
    auto first = true;
    auto firstUpdate = true;
    ForEachSqlColumn(proto, options, [&](std::size_t column, std::string_view name, bool isRange) {
        if (!first)
            head += ", ";
        AppendIdentifier(head, name);
        first = false;
        if (column == proto.key && !isRange)
            return;
        if (!firstUpdate)
            update += ", ";
        AppendIdentifier(update, name);
        update += "=VALUES(";
        AppendIdentifier(update, name);
        update += ')';
        firstUpdate = false;
    });
    head += ") VALUES\n";
    update += ";\n";

    std::string sql = "START TRANSACTION;\n";
    const auto order = KeyOrder(proto, rows);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[order[i]];
        if (i % options.batchRows == 0)
            sql += head;
        sql += '(';
        auto firstValue = true;
        ForEachSqlColumn(proto, options, [&](std::size_t column, std::string_view, bool isRange) {
            if (!firstValue)
                sql += ", ";
            if (isRange)
                AppendInteger(sql, row[column].extra);
            else
                WriteSqlValue(proto.columns[column], row[column], sql);
            firstValue = false;
        });
        sql += ')';
        const auto lastInBatch = (i + 1) % options.batchRows == 0 || i + 1 == rows.size();
        sql += lastInBatch ? "\n" + update : ",\n";
    }
    sql += "COMMIT;\n";
    return sql;
}

namespace detail {

inline std::string QuotedNames(const TokenTable& names)
{
    std::string text;
    for (const auto& name : names.Names())
    {
        if (!text.empty())
            text += ',';
        text += '\'';
        for (const auto c : name)
        {
            if (c == '\'')
                text += '\'';
            text += c;
        }
        text += '\'';
    }
    return text;
}

inline std::string IntegerSqlType(const Leaf* leaf)
{
    if (!leaf)
        return "int NOT NULL DEFAULT 0";
    std::string type = leaf->size == 1 ? "tinyint" : leaf->size == 2 ? "smallint" : leaf->size == 4 ? "int" : "bigint";
    const auto isSigned = leaf->scalar == Scalar::I8 || leaf->scalar == Scalar::I16 || leaf->scalar == Scalar::I32 || leaf->scalar == Scalar::I64;
    if (!isSigned)
        type += " unsigned";
    return type + " NOT NULL DEFAULT 0";
}

inline std::string ColumnSqlType(const Column& column, const Leaf* leaf)
{
    switch (column.kind)
    {
    case Kind::Text:
    case Kind::LocaleName:
        return "varbinary(" + std::to_string(leaf ? leaf->size - 1 : 255) + ") NOT NULL DEFAULT ''";
    case Kind::Real:
        return "float NOT NULL DEFAULT 0";
    case Kind::Enum:
        if (column.sqlSet)
            return "enum(" + QuotedNames(*column.tokens) + ") NOT NULL DEFAULT '" + (column.tokens->Size() ? column.tokens->Name(0) : std::string{}) + "'";
        return IntegerSqlType(leaf);
    case Kind::Flags:
        if (column.sqlSet)
            return "set(" + QuotedNames(*column.tokens) + ") NOT NULL DEFAULT ''";
        return IntegerSqlType(leaf);
    default:
        return IntegerSqlType(leaf);
    }
}

}

inline std::string CreateTableScript(const Proto& proto, const Layout* layout, const SqlOptions& options)
{
    std::string sql = "CREATE TABLE IF NOT EXISTS ";
    AppendIdentifier(sql, options.table);
    sql += " (\n";
    ForEachSqlColumn(proto, options, [&](std::size_t index, std::string_view name, bool isRange) {
        const auto& column = proto.columns[index];
        const auto* const leaf = layout ? layout->Find(isRange ? column.range : column.field) : nullptr;
        sql += "  ";
        AppendIdentifier(sql, name);
        sql += ' ';
        sql += isRange ? detail::IntegerSqlType(leaf) : detail::ColumnSqlType(column, leaf);
        sql += ",\n";
    });
    sql += "  PRIMARY KEY (";
    AppendIdentifier(sql, proto.columns[proto.key].sql);
    sql += ")\n) ENGINE=InnoDB;\n";
    return sql;
}

inline std::string AlterSetsScript(const Proto& proto, const Layout* layout, const SqlOptions& options)
{
    std::string body;
    ForEachSqlColumn(proto, options, [&](std::size_t index, std::string_view name, bool isRange) {
        const auto& column = proto.columns[index];
        if (isRange || !column.sqlSet)
            return;
        if (!body.empty())
            body += ",\n";
        body += "  MODIFY COLUMN ";
        AppendIdentifier(body, name);
        body += ' ';
        body += detail::ColumnSqlType(column, layout ? layout->Find(column.field) : nullptr);
    });
    if (body.empty())
        return {};
    std::string sql = "ALTER TABLE ";
    AppendIdentifier(sql, options.table);
    return sql + "\n" + body + ";\n";
}

}
