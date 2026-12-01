#include "Highlight.h"

#include <string>

namespace eterproto::app {
namespace {

bool IsAlpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool IsKeyword(std::string_view word)
{
    static constexpr std::string_view kKeywords[] = { "AND", "OR", "NOT", "IN", "BETWEEN", "LIKE", "HAS", "SET", "UPDATE", "WHERE", "MIN", "MAX", "ROUND",
        "FLOOR", "CEIL" };
    for (const auto keyword : kKeywords)
    {
        if (keyword.size() != word.size())
            continue;
        auto same = true;
        for (std::size_t i = 0; i < word.size() && same; ++i)
        {
            const auto c = word[i] >= 'a' && word[i] <= 'z' ? static_cast<char>(word[i] - 'a' + 'A') : word[i];
            same = c == keyword[i];
        }
        if (same)
            return true;
    }
    return false;
}

}

std::vector<HighlightSpan> HighlightStatement(std::string_view text, const std::function<bool(std::string_view)>& isColumn)
{
    std::vector<HighlightSpan> out;
    std::size_t i = 0;
    while (i < text.size())
    {
        const auto c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            ++i;
            continue;
        }
        const auto start = i;
        if (IsAlpha(c))
        {
            while (i < text.size() && (IsAlpha(text[i]) || IsDigit(text[i])))
                ++i;
            const auto word = text.substr(start, i - start);
            out.push_back({ start, i, IsKeyword(word) ? HighlightKind::Keyword : isColumn(word) ? HighlightKind::Column : HighlightKind::Value });
        }
        else if (c == '"' || c == '\'')
        {
            // A doubled quote stays inside, like the parser reads it.
            ++i;
            auto closed = false;
            std::string inner;
            while (i < text.size())
            {
                if (text[i] == c)
                {
                    if (i + 1 < text.size() && text[i + 1] == c)
                    {
                        inner += c;
                        i += 2;
                        continue;
                    }
                    ++i;
                    closed = true;
                    break;
                }
                inner += text[i++];
            }
            const auto kind = !closed ? HighlightKind::Error : c == '\'' ? HighlightKind::String : isColumn(inner) ? HighlightKind::Column : HighlightKind::Value;
            out.push_back({ start, i, kind });
        }
        else if (IsDigit(c) || (c == '.' && i + 1 < text.size() && IsDigit(text[i + 1])))
        {
            while (i < text.size() && IsDigit(text[i]))
                ++i;
            if (i < text.size() && text[i] == '.')
            {
                ++i;
                while (i < text.size() && IsDigit(text[i]))
                    ++i;
            }
            out.push_back({ start, i, HighlightKind::Number });
        }
        else
        {
            const auto two = text.substr(i, 2);
            if (two == "!=" || two == "<>" || two == "<=" || two == ">=")
                i += 2;
            else
                ++i;
            const auto known = i - start == 2 || std::string_view("=<>+-*/(),|;").find(c) != std::string_view::npos;
            // An unknown byte: take the whole UTF-8 character.
            if (!known)
                while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80)
                    ++i;
            out.push_back({ start, i, known ? HighlightKind::Operator : HighlightKind::Error });
        }
    }
    return out;
}

}
