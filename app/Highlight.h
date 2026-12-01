#pragma once

#include <cstddef>
#include <functional>
#include <string_view>
#include <vector>

namespace eterproto::app {

// The parts of an UPDATE statement or a Where condition, for colouring it as it is typed.
enum class HighlightKind
{
    Keyword,    // AND OR NOT IN BETWEEN LIKE HAS SET UPDATE WHERE, and the functions MIN MAX ROUND FLOOR CEIL
    Column,     // a name isColumn knows, bare or in double quotes
    Value,      // any other name: a token (ITEM_WEAPON, AGGR), the proto
    Number,
    String,     // 'text', quotes included
    Operator,   // = != <> < <= > >= + - * / ( ) , | ;
    Error,      // what the parser would refuse: an unknown character, an unclosed string or quote
};

struct HighlightSpan
{
    std::size_t begin;  // byte offsets into the text
    std::size_t end;
    HighlightKind kind;
};

// Splits like the statement parser (same characters, same quoting); spaces get no span. Never throws.
std::vector<HighlightSpan> HighlightStatement(std::string_view text, const std::function<bool(std::string_view)>& isColumn);

}
