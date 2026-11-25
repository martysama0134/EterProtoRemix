#pragma once

#include "CellTable.h"
#include "File.h"
#include "Text.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string_view>

namespace eterproto {

inline constexpr std::string_view kNewline = "\r\n";

class TsvTable : public CellTable
{
public:
    static TsvTable Parse(std::string_view text, char separator = '\t', char quote = '"')
    {
        TsvTable table;
        auto quoted = false;
        std::size_t lineStart = 0;
        while (lineStart < text.size())
        {
            auto lineEnd = text.find('\n', lineStart);
            if (lineEnd == std::string_view::npos)
                lineEnd = text.size();
            const auto line = TrimChars(text.substr(lineStart, lineEnd - lineStart), " \t\r\n");
            lineStart = lineEnd + 1;

            if (line.empty() || (!quoted && line.front() == '#'))
                continue;
            if (!quoted)
                table.BeginRow();

            for (std::size_t i = 0; i < line.size(); ++i)
            {
                const auto c = line[i];
                if (quoted)
                {
                    if (c != quote)
                        table.Append(c);
                    else if (i + 1 < line.size() && line[i + 1] == quote)
                    {
                        table.Append(quote);
                        ++i;
                    }
                    else
                        quoted = false;
                }
                else if (c == separator)
                    table.EndCell();
                else if (c == quote)
                    quoted = true;
                else
                    table.Append(c);
            }

            if (quoted)
                table.Append("\r\n");
            else
                table.EndCell();
        }
        if (quoted)
            table.EndCell();
        table.Finalize();
        return table;
    }

    static std::optional<TsvTable> Load(const std::filesystem::path& path, char separator = '\t')
    {
        const auto content = ReadFile(path);
        if (!content)
            return std::nullopt;
        return Parse(*content, separator);
    }
};

}
