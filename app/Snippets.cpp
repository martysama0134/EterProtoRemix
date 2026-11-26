#include "Snippets.h"

#include "Commands.h"

#include <eterproto/SqlText.h>
#include <eterproto/Text.h>
#include <eterproto/TextRow.h>
#include <eterproto/Tsv.h>

#include <vector>

namespace eterproto::app {

std::string RowsSnippet(const EditTable& table, std::span<const std::size_t> rows, SnippetFormat format, const SqlConfig& config)
{
    const auto& proto = table.Schema();
    std::string out;
    switch (format)
    {
    case SnippetFormat::Text:
        for (const auto row : rows)
        {
            out += table.FormatRow(row);
            out += kNewline;
        }
        break;
    case SnippetFormat::Names:
        if (proto.key == kNoColumn || proto.locale == kNoColumn)
            break;
        for (const auto row : rows)
        {
            AppendInteger(out, table.At(row)[proto.key].number);
            out += '\t';
            AppendTextCell(out, table.At(row)[proto.locale].text, true);
            out += kNewline;
        }
        break;
    case SnippetFormat::Sql:
    {
        if (rows.empty())
            break;
        std::vector<Row> picked;
        for (const auto row : rows)
            picked.push_back(table.At(row));
        out = UpsertScript(proto, picked, SqlOptionsFor(proto, config));
        break;
    }
    }
    return out;
}

}
