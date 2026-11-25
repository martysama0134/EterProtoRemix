#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace eterproto {

class JsonError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class Json
{
public:
    enum class Type
    {
        Null,
        Bool,
        Integer,
        Real,
        String,
        Array,
        Object,
    };

    using Member = std::pair<std::string, Json>;

    static Json Parse(std::string_view text);

    // patch over base: objects merge key by key (base order kept, new keys appended), a null member deletes the key,
    // anything else in patch replaces the base value.
    static Json Merge(const Json& base, const Json& patch)
    {
        if (base.type_ != Type::Object || patch.type_ != Type::Object)
            return patch;
        auto merged = base;
        for (const auto& [key, value] : patch.members_)
        {
            auto it = std::find_if(merged.members_.begin(), merged.members_.end(), [&](const Member& member) { return member.first == key; });
            if (value.IsNull())
            {
                if (it != merged.members_.end())
                    merged.members_.erase(it);
            }
            else if (it != merged.members_.end())
                it->second = Merge(it->second, value);
            else
                merged.members_.emplace_back(key, WithoutNulls(value));
        }
        return merged;
    }

    // A null in a patch clears what it merges over; with nothing under it, it is dropped.
    static Json WithoutNulls(const Json& value)
    {
        if (value.type_ != Type::Object)
            return value;
        Json out = value;
        out.members_.clear();
        for (const auto& [key, member] : value.members_)
            if (!member.IsNull())
                out.members_.emplace_back(key, WithoutNulls(member));
        return out;
    }

    Type GetType() const noexcept { return type_; }
    bool IsNull() const noexcept { return type_ == Type::Null; }
    bool IsBool() const noexcept { return type_ == Type::Bool; }
    bool IsInteger() const noexcept { return type_ == Type::Integer; }
    bool IsNumber() const noexcept { return type_ == Type::Integer || type_ == Type::Real; }
    bool IsString() const noexcept { return type_ == Type::String; }
    bool IsArray() const noexcept { return type_ == Type::Array; }
    bool IsObject() const noexcept { return type_ == Type::Object; }

    bool Bool() const
    {
        Expect(Type::Bool, "true or false");
        return bool_;
    }

    std::int64_t Integer() const
    {
        Expect(Type::Integer, "an integer");
        return integer_;
    }

    double Number() const
    {
        if (type_ == Type::Integer)
            return static_cast<double>(integer_);
        Expect(Type::Real, "a number");
        return real_;
    }

    const std::string& String() const
    {
        Expect(Type::String, "a string");
        return string_;
    }

    const std::vector<Json>& Items() const
    {
        Expect(Type::Array, "a list");
        return items_;
    }

    const std::vector<Member>& Members() const
    {
        Expect(Type::Object, "an object");
        return members_;
    }

    const Json* Find(std::string_view key) const
    {
        if (type_ != Type::Object)
            return nullptr;
        for (const auto& [name, value] : members_)
            if (name == key)
                return &value;
        return nullptr;
    }

private:
    class Parser;

    void Expect(Type type, const char* what) const
    {
        if (type_ != type)
            throw JsonError(std::string("expected ") + what);
    }

    Type type_ = Type::Null;
    bool bool_ = false;
    std::int64_t integer_ = 0;
    double real_ = 0;
    std::string string_;
    std::vector<Json> items_;
    std::vector<Member> members_;
};

class Json::Parser
{
public:
    explicit Parser(std::string_view text)
        : text_(text)
    {
    }

    Json Document()
    {
        auto value = Value(0);
        SkipSpace();
        if (pos_ != text_.size())
            Fail("unexpected text after the document");
        return value;
    }

private:
    static constexpr int kMaxDepth = 64;

    [[noreturn]] void Fail(const std::string& message) const
    {
        std::size_t line = 1;
        std::size_t column = 1;
        for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i)
        {
            if (text_[i] == '\n')
            {
                ++line;
                column = 1;
            }
            else
                ++column;
        }
        throw JsonError("line " + std::to_string(line) + " col " + std::to_string(column) + ": " + message);
    }

    void SkipSpace()
    {
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\r' || text_[pos_] == '\n'))
            ++pos_;
    }

    char Peek()
    {
        SkipSpace();
        if (pos_ >= text_.size())
            Fail("unexpected end of input");
        return text_[pos_];
    }

    void ExpectChar(char c)
    {
        if (Peek() != c)
            Fail(std::string("expected '") + c + "'");
        ++pos_;
    }

    bool Consume(std::string_view word)
    {
        if (text_.substr(pos_, word.size()) != word)
            return false;
        pos_ += word.size();
        return true;
    }

    Json Value(int depth)
    {
        if (depth > kMaxDepth)
            Fail("nesting is too deep");
        const auto c = Peek();
        Json json;
        if (c == '{')
            ParseObject(json, depth);
        else if (c == '[')
            ParseArray(json, depth);
        else if (c == '"')
        {
            json.type_ = Type::String;
            json.string_ = ParseString();
        }
        else if (Consume("true"))
        {
            json.type_ = Type::Bool;
            json.bool_ = true;
        }
        else if (Consume("false"))
            json.type_ = Type::Bool;
        else if (Consume("null"))
            json.type_ = Type::Null;
        else if (c == '-' || (c >= '0' && c <= '9'))
            ParseNumber(json);
        else
            Fail(std::string("unexpected character '") + c + "'");
        return json;
    }

    void ParseObject(Json& json, int depth)
    {
        json.type_ = Type::Object;
        ++pos_;
        if (Peek() == '}')
        {
            ++pos_;
            return;
        }
        for (;;)
        {
            if (Peek() != '"')
                Fail("expected a key in quotes");
            const auto keyPos = pos_;
            auto key = ParseString();
            for (const auto& member : json.members_)
            {
                if (member.first == key)
                {
                    pos_ = keyPos;
                    Fail("duplicate key \"" + key + "\"");
                }
            }
            ExpectChar(':');
            auto value = Value(depth + 1);
            json.members_.emplace_back(std::move(key), std::move(value));
            if (Peek() == ',')
            {
                ++pos_;
                continue;
            }
            ExpectChar('}');
            return;
        }
    }

    void ParseArray(Json& json, int depth)
    {
        json.type_ = Type::Array;
        ++pos_;
        if (Peek() == ']')
        {
            ++pos_;
            return;
        }
        for (;;)
        {
            json.items_.push_back(Value(depth + 1));
            if (Peek() == ',')
            {
                ++pos_;
                continue;
            }
            ExpectChar(']');
            return;
        }
    }

    std::uint32_t ParseHex4()
    {
        if (pos_ + 4 > text_.size())
            Fail("short \\u escape");
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i)
        {
            const auto c = text_[pos_++];
            value <<= 4;
            if (c >= '0' && c <= '9')
                value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                value |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value |= static_cast<std::uint32_t>(c - 'A' + 10);
            else
                Fail("bad \\u escape");
        }
        return value;
    }

    std::uint32_t ParseCodePoint()
    {
        const auto high = ParseHex4();
        if (high < 0xD800 || high > 0xDFFF)
            return high;
        if (high > 0xDBFF || !Consume("\\u"))
            Fail("unpaired surrogate");
        const auto low = ParseHex4();
        if (low < 0xDC00 || low > 0xDFFF)
            Fail("unpaired surrogate");
        return 0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00);
    }

    static void AppendUtf8(std::string& out, std::uint32_t cp)
    {
        if (cp < 0x80)
            out += static_cast<char>(cp);
        else if (cp < 0x800)
        {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else
        {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    std::string ParseString()
    {
        ++pos_;
        std::string out;
        for (;;)
        {
            if (pos_ >= text_.size())
                Fail("unterminated string");
            const auto c = text_[pos_++];
            if (c == '"')
                return out;
            if (static_cast<unsigned char>(c) < 0x20)
            {
                --pos_;
                Fail("control character in string");
            }
            if (c != '\\')
            {
                out += c;
                continue;
            }
            if (pos_ >= text_.size())
                Fail("unterminated string");
            switch (text_[pos_++])
            {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': AppendUtf8(out, ParseCodePoint()); break;
            default:
                --pos_;
                Fail("unknown escape");
            }
        }
    }

    void ParseNumber(Json& json)
    {
        const auto start = pos_;
        auto isReal = false;
        if (text_[pos_] == '-')
            ++pos_;
        while (pos_ < text_.size())
        {
            const auto c = text_[pos_];
            if (c >= '0' && c <= '9')
                ++pos_;
            else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')
            {
                isReal = true;
                ++pos_;
            }
            else
                break;
        }
        const std::string token(text_.substr(start, pos_ - start));
        if (!isReal)
        {
            std::int64_t value = 0;
            const auto* const end = token.data() + token.size();
            const auto [ptr, ec] = std::from_chars(token.data(), end, value);
            if (ec == std::errc{} && ptr == end)
            {
                json.type_ = Type::Integer;
                json.integer_ = value;
                return;
            }
        }
        char* end = nullptr;
        const auto value = std::strtod(token.c_str(), &end);
        if (token.empty() || token == "-" || end != token.c_str() + token.size())
        {
            pos_ = start;
            Fail("bad number");
        }
        json.type_ = Type::Real;
        json.real_ = value;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

inline Json Json::Parse(std::string_view text)
{
    // Windows editors often save JSON with a UTF-8 byte order mark.
    if (text.starts_with("\xEF\xBB\xBF"))
        text.remove_prefix(3);
    return Parser(text).Document();
}

}
