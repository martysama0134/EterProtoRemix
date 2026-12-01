#include <doctest/doctest.h>

#include "Highlight.h"

#include <string>
#include <string_view>
#include <vector>

using eterproto::app::HighlightKind;
using eterproto::app::HighlightSpan;
using eterproto::app::HighlightStatement;

namespace {

// Column names match without case, like the parser.
bool IsColumn(std::string_view name)
{
    std::string upper(name);
    for (auto& c : upper)
        c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    return upper == "LEVEL" || upper == "ITEM_TYPE" || upper == "AI_FLAG" || upper == "GOLD" || upper == "LOCALE_NAME";
}

// "text:kind" per span, for readable failures.
std::vector<std::string> Spans(std::string_view text)
{
    std::vector<std::string> out;
    for (const auto& span : HighlightStatement(text, IsColumn))
    {
        static constexpr const char* kNames[] = { "keyword", "column", "value", "number", "string", "operator", "error" };
        out.push_back(std::string(text.substr(span.begin, span.end - span.begin)) + ":" + kNames[static_cast<int>(span.kind)]);
    }
    return out;
}

}

TEST_CASE("HighlightStatement colours a Where condition")
{
    CHECK(Spans("LEVEL >= 20 AND AI_FLAG HAS AGGR")
        == std::vector<std::string>{ "LEVEL:column", ">=:operator", "20:number", "AND:keyword", "AI_FLAG:column", "HAS:keyword", "AGGR:value" });
    CHECK(Spans("item_type = ITEM_WEAPON or gold between 1 and 2.5")
        == std::vector<std::string>{ "item_type:column", "=:operator", "ITEM_WEAPON:value", "or:keyword", "gold:column", "between:keyword", "1:number",
            "and:keyword", "2.5:number" });
    CHECK(Spans("locale_name LIKE 'Sw%' AND NOT GOLD IN (1, 2)")
        == std::vector<std::string>{ "locale_name:column", "LIKE:keyword", "'Sw%':string", "AND:keyword", "NOT:keyword", "GOLD:column", "IN:keyword",
            "(:operator", "1:number", ",:operator", "2:number", "):operator" });
}

TEST_CASE("HighlightStatement colours an UPDATE and quoted names")
{
    CHECK(Spans("UPDATE item SET \"GOLD\" = GOLD * 2 WHERE LEVEL < 30")
        == std::vector<std::string>{ "UPDATE:keyword", "item:value", "SET:keyword", "\"GOLD\":column", "=:operator", "GOLD:column", "*:operator",
            "2:number", "WHERE:keyword", "LEVEL:column", "<:operator", "30:number" });
    // The functions SET takes read as keywords.
    CHECK(Spans("SET GOLD = round(GOLD * 1.3)")
        == std::vector<std::string>{ "SET:keyword", "GOLD:column", "=:operator", "round:keyword", "(:operator", "GOLD:column", "*:operator", "1.3:number",
            "):operator" });
}

TEST_CASE("HighlightStatement marks what the parser would refuse and never throws")
{
    CHECK(Spans("GOLD = 'open") == std::vector<std::string>{ "GOLD:column", "=:operator", "'open:error" });
    CHECK(Spans("GOLD # 1") == std::vector<std::string>{ "GOLD:column", "#:error", "1:number" });
    CHECK(Spans("").empty());
    CHECK(Spans("   ").empty());
    // Doubled quotes stay inside the string; UTF-8 inside a string is one span.
    CHECK(Spans("locale_name = 'it''s \xEB\xB6\x88'") == std::vector<std::string>{ "locale_name:column", "=:operator", "'it''s \xEB\xB6\x88':string" });
}
