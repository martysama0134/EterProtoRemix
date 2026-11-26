#include "CellEdit.h"

#include "App.h"

#include <eterproto/TextRow.h>

namespace eterproto::gui {

std::optional<std::string> WriteCellText(App& app, ProtoTab& tab, std::size_t row, std::size_t column, const std::string& text)
{
    const auto& c = app.ColumnOf(tab, column);
    auto& table = tab.Table();
    auto value = table.At(row)[column];
    if (c.kind == Kind::Text || c.kind == Kind::LocaleName)
    {
        const auto bytes = app.EncodeCell(tab, column, text);
        if (!bytes)
            return "can't be written in code page " + std::to_string(app.CodepageOf(tab, column)) + "; not saved";
        value.text = *bytes;
        if (column >= tab.proto->columns.size())
            value.extra = 1;   // the country has its own name now, even when it is the fallback's text or empty
    }
    else
    {
        Context ctx;
        ReadCell(c, table.At(row), value, text, ctx);
        if (!ctx.Issues().empty())
        {
            const auto& issue = ctx.Issues().front();
            return issue.message + (issue.token.empty() ? std::string() : " \"" + issue.token + "\"") + "; not saved";
        }
    }
    table.Set(row, column, std::move(value));
    return std::nullopt;
}

ListKind ChoicesOf(const ProtoTab& tab, std::size_t row, std::size_t column, std::vector<Choice>& choices)
{
    choices.clear();
    if (column >= tab.proto->columns.size())
        return ListKind::None;
    const auto& c = tab.proto->columns[column];
    switch (c.kind)
    {
    case Kind::Enum:
        if (!c.style.none.empty())
            choices.push_back({ c.style.none, NoneValue(c.style) });
        for (std::size_t i = 0; i < c.tokens->Size(); ++i)
            choices.push_back({ c.tokens->Name(i), static_cast<std::int64_t>(i) + c.style.base });
        return ListKind::One;
    case Kind::SubType:
    {
        const auto* const group = c.parent == kNoColumn ? nullptr : c.subtypes->Group(tab.Table().At(row)[c.parent].number);
        if (!group)
            return ListKind::None;
        for (std::size_t i = 0; i < group->Size(); ++i)
            choices.push_back({ group->Name(i), static_cast<std::int64_t>(i) });
        return ListKind::One;
    }
    case Kind::Flags:
        for (std::size_t i = 0; i < c.tokens->Size() && i < 64; ++i)
            choices.push_back({ c.tokens->Name(i), static_cast<std::int64_t>(std::uint64_t{ 1 } << i) });
        return ListKind::Bits;
    default:
        return ListKind::None;
    }
}

}
