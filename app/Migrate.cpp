#include "Migrate.h"

#include <eterproto/Tokens.h>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace eterproto::app {
namespace {

// ai_flags and ai_flags_ext are one family: the second word of a 64-bit flag set.
std::string_view Family(std::string_view field)
{
    return field.ends_with("_ext") ? field.substr(0, field.size() - 4) : field;
}

bool InTxt(const Column& column)
{
    return column.InText() || column.kind == Kind::LocaleName;
}

bool HasValue(const Column& column, const Value& value)
{
    switch (column.kind)
    {
    case Kind::Text:
    case Kind::LocaleName:
        return !value.text.empty();
    case Kind::Real:
        return value.real != 0;
    case Kind::VnumRange:
        return value.number != 0 || value.extra != 0;
    default:
        return value.number != 0;
    }
}

// The token name an enum value has in its table, or nullopt for a value the table has no name for.
std::optional<std::string> EnumName(const Column& column, std::int64_t value)
{
    const auto index = value - column.style.base;
    if (index < 0 || index >= static_cast<std::int64_t>(column.tokens->Size()))
        return std::nullopt;
    return column.tokens->Name(static_cast<std::size_t>(index));
}

// The empty value of an enum column: none, or the first token where the txt needs one (a required column).
std::int64_t EmptyValue(const Column& column)
{
    return column.required ? column.style.base : NoneValue(column.style);
}

// What --lenient does with a value the target has no token for: keeps the number, unless the target already uses that
// number for another name (keeping it would change the meaning), then drops it.
std::string LenientNote(const Context& ctx, const std::string& number, const std::optional<std::string>& there)
{
    if (!ctx.Lenient())
        return {};
    return there ? "; dropped (" + number + " is " + *there + " there)" : "; kept as " + number;
}

std::string ValueText(std::optional<std::string> name, std::int64_t value)
{
    return name ? *name : std::to_string(value);
}

}

std::vector<Row> MigrateRows(const Proto& from, const Proto& to, const std::vector<Row>& rows, Context& ctx, std::string_view target,
    std::vector<std::string>* notes)
{
    // Source column per target column, by field; flags by family.
    std::vector<std::size_t> source(to.columns.size(), kNoColumn);
    for (std::size_t t = 0; t < to.columns.size(); ++t)
        source[t] = from.Find(to.columns[t].field);

    const auto targetHolds = [&](const Column& column) {
        if (column.kind == Kind::Flags)
            return std::any_of(to.columns.begin(), to.columns.end(), [&](const Column& other) {
                return other.kind == Kind::Flags && Family(other.field) == Family(column.field);
            });
        return to.Find(column.field) != kNoColumn;
    };

    if (notes)
        for (std::size_t t = 0; t < to.columns.size(); ++t)
        {
            const auto& column = to.columns[t];
            const auto flagsFed = column.kind == Kind::Flags && std::any_of(from.columns.begin(), from.columns.end(), [&](const Column& other) {
                return other.kind == Kind::Flags && Family(other.field) == Family(column.field);
            });
            if (InTxt(column) && source[t] == kNoColumn && !flagsFed)
                notes->push_back(column.Name() + " is new in " + std::string(target) + "; left empty");
        }

    for (const auto& column : from.columns)
    {
        if (!InTxt(column) || targetHolds(column))
            continue;
        const auto index = &column - from.columns.data();
        const auto count = std::count_if(rows.begin(), rows.end(), [&](const Row& row) { return HasValue(column, row[index]); });
        if (count)
            ctx.Warn({}, column.Name() + " has no column in " + std::string(target) + "; " + std::to_string(count) + " rows lose their value");
    }

    std::vector<Row> out;
    out.reserve(rows.size());
    for (std::size_t r = 0; r < rows.size() && !ctx.Stopped(); ++r)
    {
        const auto& row = rows[r];
        auto next = to.MakeRow();
        ctx.row = r + 1;

        // Plain copies and enums first: subtypes need their parent's new value.
        for (std::size_t t = 0; t < to.columns.size(); ++t)
        {
            const auto& column = to.columns[t];
            const auto s = source[t];
            if (s == kNoColumn || column.kind == Kind::Flags || column.kind == Kind::SubType)
                continue;
            const auto& from_column = from.columns[s];
            const auto& value = row[s];
            ctx.column = column.Name();
            if (column.kind == Kind::Enum && from_column.kind == Kind::Enum)
            {
                if (IsNoneValue(*from_column.tokens, from_column.style, value.number))
                {
                    next[t].number = EmptyValue(column);
                    continue;
                }
                // A value with no name in the source was already a plain number in its txt: it stays one.
                const auto name = EnumName(from_column, value.number);
                const auto found = name ? column.tokens->Find(*name) : std::nullopt;
                if (!name)
                    next[t].number = value.number;
                else if (found)
                    next[t].number = static_cast<std::int64_t>(*found) + column.style.base;
                else
                {
                    // Lenient: keep the number only where the target has no other name for it.
                    const auto there = EnumName(column, value.number);
                    ctx.Fail(*name, "has no token in " + std::string(target) + LenientNote(ctx, std::to_string(value.number), there));
                    next[t].number = there ? EmptyValue(column) : value.number;
                }
                continue;
            }
            next[t].number = value.number;
            next[t].real = value.real;
            next[t].text = value.text;
            if (column.kind == Kind::VnumRange && from_column.kind == Kind::VnumRange)
                next[t].extra = value.extra;
        }

        for (std::size_t t = 0; t < to.columns.size(); ++t)
        {
            const auto& column = to.columns[t];
            const auto s = source[t];
            if (column.kind != Kind::SubType || s == kNoColumn || ctx.Stopped())
                continue;
            const auto& from_column = from.columns[s];
            const auto value = row[s].number;
            ctx.column = column.Name();
            next[t].number = value;
            if (from_column.kind != Kind::SubType || IsNoneValue(TokenStyle{}, value))
                continue;
            const auto* const fromGroup = from_column.parent == kNoColumn ? nullptr : from_column.subtypes->Group(row[from_column.parent].number);
            if (!fromGroup)
                continue; // a type without subtypes: the number stays (0)
            const auto inRange = value >= 0 && value < static_cast<std::int64_t>(fromGroup->Size());
            if (!inRange)
                continue; // no name in the source: the number stays
            const auto name = std::optional<std::string>(fromGroup->Name(static_cast<std::size_t>(value)));
            const auto* const toGroup = column.parent == kNoColumn ? nullptr : column.subtypes->Group(next[column.parent].number);
            if (!toGroup && value == 0)
                continue; // the target type has no subtypes: 0 is all it holds
            const auto found = name && toGroup ? toGroup->Find(*name) : std::nullopt;
            if (found)
                next[t].number = static_cast<std::int64_t>(*found);
            else
            {
                const auto there = toGroup && value < static_cast<std::int64_t>(toGroup->Size())
                    ? std::optional<std::string>(toGroup->Name(static_cast<std::size_t>(value))) : std::nullopt;
                ctx.Fail(*name, "has no subtype in " + std::string(target) + LenientNote(ctx, std::to_string(value), there));
                if (there)
                    next[t].number = 0;
            }
        }

        // Flags: every set bit of a source family goes to the target column of that family that has its name.
        for (std::size_t s = 0; s < from.columns.size() && !ctx.Stopped(); ++s)
        {
            const auto& from_column = from.columns[s];
            if (from_column.kind != Kind::Flags)
                continue;
            const auto bits = static_cast<std::uint64_t>(row[s].number);
            for (std::size_t bit = 0; bit < 64 && !ctx.Stopped(); ++bit)
            {
                if (!(bits >> bit & 1))
                    continue;
                const auto name = bit < from_column.tokens->Size() ? std::optional<std::string>(from_column.tokens->Name(bit)) : std::nullopt;
                auto placed = false;
                std::size_t sameField = kNoColumn;
                for (std::size_t t = 0; t < to.columns.size() && !placed; ++t)
                {
                    const auto& column = to.columns[t];
                    if (column.kind != Kind::Flags || Family(column.field) != Family(from_column.field))
                        continue;
                    if (column.field == from_column.field)
                        sameField = t;
                    if (const auto found = name ? column.tokens->Find(*name) : std::nullopt; found && *found < 64)
                    {
                        next[t].number = static_cast<std::int64_t>(static_cast<std::uint64_t>(next[t].number) | std::uint64_t{ 1 } << *found);
                        placed = true;
                    }
                }
                // A bit with no name in the source stays the same bit, as it was a plain number in the txt.
                if (!name && sameField != kNoColumn)
                {
                    next[sameField].number = static_cast<std::int64_t>(static_cast<std::uint64_t>(next[sameField].number) | std::uint64_t{ 1 } << bit);
                    continue;
                }
                if (placed || sameField == kNoColumn && !std::any_of(to.columns.begin(), to.columns.end(), [&](const Column& column) {
                        return column.kind == Kind::Flags && Family(column.field) == Family(from_column.field);
                    }))
                    continue; // placed, or the family is gone (already warned as a lost column)
                ctx.column = sameField != kNoColumn ? to.columns[sameField].Name() : from_column.Name();
                const auto* const table = sameField != kNoColumn ? to.columns[sameField].tokens : nullptr;
                const auto there = table && bit < table->Size() ? std::optional<std::string>(table->Name(bit)) : std::nullopt;
                ctx.Fail(ValueText(name, static_cast<std::int64_t>(bit)), "has no flag in " + std::string(target)
                    + (sameField != kNoColumn ? LenientNote(ctx, "bit " + std::to_string(bit), there) : std::string()));
                if (sameField != kNoColumn && !there)
                    next[sameField].number = static_cast<std::int64_t>(static_cast<std::uint64_t>(next[sameField].number) | std::uint64_t{ 1 } << bit);
            }
        }
        out.push_back(std::move(next));
    }
    ctx.row = 0;
    ctx.column = {};
    return out;
}

}
