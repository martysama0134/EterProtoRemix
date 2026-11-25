#pragma once

#include "CellTable.h"

#include <string_view>

namespace eterproto {

class SqlBatch : public CellTable
{
public:
    static SqlBatch Parse(std::string_view text)
    {
        SqlBatch batch;
        std::size_t lineStart = 0;
        while (lineStart < text.size())
        {
            auto lineEnd = text.find('\n', lineStart);
            if (lineEnd == std::string_view::npos)
                lineEnd = text.size();
            auto line = text.substr(lineStart, lineEnd - lineStart);
            lineStart = lineEnd + 1;
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (line.empty())
                continue;

            batch.BeginRow();
            std::size_t cellStart = 0;
            for (std::size_t i = 0; i <= line.size(); ++i)
            {
                if (i < line.size() && line[i] != '\t')
                    continue;
                batch.AppendCell(line.substr(cellStart, i - cellStart));
                cellStart = i + 1;
            }
        }
        batch.Finalize();
        return batch;
    }

private:
    void AppendCell(std::string_view raw)
    {
        if (raw != "NULL")
        {
            for (std::size_t i = 0; i < raw.size(); ++i)
            {
                if (raw[i] != '\\' || i + 1 == raw.size())
                {
                    Append(raw[i]);
                    continue;
                }
                const auto escaped = raw[++i];
                Append(escaped == 't' ? '\t' : escaped == 'n' ? '\n' : escaped == 'r' ? '\r' : escaped == '0' ? '\0' : escaped);
            }
        }
        EndCell();
    }
};

}
