#include "ClipboardTsv.h"

namespace eterproto::app {

std::string TsvClipLine(std::span<const std::string> cells)
{
    std::string line;
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        if (i)
            line += '\t';
        const auto& cell = cells[i];
        if (cell.find_first_of("\t\r\n\"") == std::string::npos)
        {
            line += cell;
            continue;
        }
        line += '"';
        for (const auto c : cell)
        {
            if (c == '"')
                line += '"';
            line += c;
        }
        line += '"';
    }
    return line;
}

std::vector<std::vector<std::string>> ParseTsvClip(std::string_view text)
{
    std::vector<std::vector<std::string>> lines;
    std::vector<std::string> cells;
    std::string cell;
    auto quoted = false;      // inside a quoted cell
    auto lineOpen = false;    // something of the current line was read
    const auto endCell = [&] {
        cells.push_back(std::move(cell));
        cell.clear();
    };
    const auto endLine = [&] {
        endCell();
        lines.push_back(std::move(cells));
        cells.clear();
        lineOpen = false;
    };
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto c = text[i];
        if (quoted)
        {
            if (c != '"')
                cell += c;
            else if (i + 1 < text.size() && text[i + 1] == '"')
                cell += text[++i];
            else
                quoted = false;
            continue;
        }
        if (c == '"' && cell.empty())
        {
            quoted = true;
            lineOpen = true;
        }
        else if (c == '\t')
        {
            endCell();
            lineOpen = true;
        }
        else if (c == '\n' || c == '\r')
        {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
                ++i;
            endLine();
        }
        else
        {
            cell += c;
            lineOpen = true;
        }
    }
    if (lineOpen || !cell.empty() || !cells.empty())
        endLine();
    return lines;
}

}
