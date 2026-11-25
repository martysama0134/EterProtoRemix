#pragma once

#include <eterproto/Json.h>

#include <concepts>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// A JSON string literal. Text is UTF-8; a byte that is not part of valid UTF-8 (CP949 names, say)
// is written as the code point of the same value (\u00XX), so the output is always valid JSON.
std::string JsonQuote(std::string_view text);

// Builds pretty JSON (two-space indent) for --json output, one call per token:
// json.Object().Key("exit").Value(0).End();
class JsonWriter
{
public:
    JsonWriter& Object();
    JsonWriter& Array();
    JsonWriter& End();
    JsonWriter& Key(std::string_view key);
    JsonWriter& Value(std::string_view text);
    JsonWriter& Value(const char* text) { return Value(std::string_view(text)); }
    JsonWriter& Value(bool flag) { return Raw(flag ? "true" : "false"); }

    template <std::integral T>
        requires(!std::same_as<T, bool>)
    JsonWriter& Value(T number)
    {
        return Raw(std::to_string(number));
    }

    // A number that is not an integer, in the shortest form that reads back exactly.
    JsonWriter& Real(double number);
    JsonWriter& Null() { return Raw("null"); }

    const std::string& Text() const noexcept { return out_; }

private:
    struct Level
    {
        bool object = false;
        bool empty = true;
    };

    JsonWriter& Raw(std::string_view text);
    void BeforeValue();
    void NewLine();

    std::string out_;
    std::vector<Level> levels_;
    bool afterKey_ = false;
};

// Writes a parsed document back (pretty, member order kept).
void WriteJsonValue(JsonWriter& json, const Json& value);

}
