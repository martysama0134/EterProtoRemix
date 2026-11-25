#include "JsonWriter.h"

#include <charconv>
#include <cstddef>
#include <iterator>

namespace eterproto::app {
namespace {

// Length of the valid UTF-8 sequence at text[i], or 0.
std::size_t Utf8Length(std::string_view text, std::size_t i)
{
    const auto byte = [&](std::size_t at) { return static_cast<unsigned char>(text[at]); };
    const auto c = byte(i);
    std::size_t length = 0;
    unsigned char low = 0x80;
    unsigned char high = 0xBF;
    if (c >= 0xC2 && c <= 0xDF)
        length = 2;
    else if (c >= 0xE0 && c <= 0xEF)
    {
        length = 3;
        low = c == 0xE0 ? 0xA0 : 0x80;
        high = c == 0xED ? 0x9F : 0xBF;
    }
    else if (c >= 0xF0 && c <= 0xF4)
    {
        length = 4;
        low = c == 0xF0 ? 0x90 : 0x80;
        high = c == 0xF4 ? 0x8F : 0xBF;
    }
    if (length == 0 || i + length > text.size())
        return 0;
    if (byte(i + 1) < low || byte(i + 1) > high)
        return 0;
    for (std::size_t k = 2; k < length; ++k)
        if (byte(i + k) < 0x80 || byte(i + k) > 0xBF)
            return 0;
    return length;
}

void AppendEscape(std::string& out, unsigned char c)
{
    static constexpr char kHex[] = "0123456789abcdef";
    out += "\\u00";
    out += kHex[c >> 4];
    out += kHex[c & 0xF];
}

}

std::string JsonQuote(std::string_view text)
{
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size();)
    {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c >= 0x80)
        {
            if (const auto length = Utf8Length(text, i))
            {
                out += text.substr(i, length);
                i += length;
            }
            else
            {
                AppendEscape(out, c);
                ++i;
            }
            continue;
        }
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20)
                AppendEscape(out, c);
            else
                out += static_cast<char>(c);
        }
        ++i;
    }
    return out + '"';
}

void JsonWriter::NewLine()
{
    out_ += '\n';
    out_.append(levels_.size() * 2, ' ');
}

void JsonWriter::BeforeValue()
{
    if (afterKey_)
    {
        afterKey_ = false;
        return;
    }
    if (levels_.empty())
        return;
    auto& level = levels_.back();
    if (!level.empty)
        out_ += ',';
    level.empty = false;
    NewLine();
}

JsonWriter& JsonWriter::Raw(std::string_view text)
{
    BeforeValue();
    out_ += text;
    return *this;
}

JsonWriter& JsonWriter::Object()
{
    Raw("{");
    levels_.push_back({ true });
    return *this;
}

JsonWriter& JsonWriter::Array()
{
    Raw("[");
    levels_.push_back({ false });
    return *this;
}

JsonWriter& JsonWriter::End()
{
    const auto level = levels_.back();
    levels_.pop_back();
    if (!level.empty)
        NewLine();
    out_ += level.object ? '}' : ']';
    return *this;
}

JsonWriter& JsonWriter::Key(std::string_view key)
{
    BeforeValue();
    out_ += JsonQuote(key);
    out_ += ": ";
    afterKey_ = true;
    return *this;
}

JsonWriter& JsonWriter::Value(std::string_view text)
{
    return Raw(JsonQuote(text));
}

JsonWriter& JsonWriter::Real(double number)
{
    char buffer[32];
    const auto [ptr, ec] = std::to_chars(std::begin(buffer), std::end(buffer), number);
    std::string text(buffer, ptr);
    if (text.find_first_of(".eE") == std::string::npos)
        text += ".0";
    return Raw(text);
}

void WriteJsonValue(JsonWriter& json, const Json& value)
{
    switch (value.GetType())
    {
    case Json::Type::Null:
        json.Null();
        break;
    case Json::Type::Bool:
        json.Value(value.Bool());
        break;
    case Json::Type::Integer:
        json.Value(value.Integer());
        break;
    case Json::Type::Real:
        json.Real(value.Number());
        break;
    case Json::Type::String:
        json.Value(value.String());
        break;
    case Json::Type::Array:
        json.Array();
        for (const auto& item : value.Items())
            WriteJsonValue(json, item);
        json.End();
        break;
    case Json::Type::Object:
        json.Object();
        for (const auto& [key, member] : value.Members())
        {
            json.Key(key);
            WriteJsonValue(json, member);
        }
        json.End();
        break;
    }
}

}
