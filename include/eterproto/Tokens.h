#pragma once

#include "Text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace eterproto {

struct StringHash
{
    using is_transparent = void;

    std::size_t operator()(std::string_view text) const noexcept { return std::hash<std::string_view>{}(text); }
};

class TokenTable
{
public:
    TokenTable() = default;

    explicit TokenTable(std::vector<std::string> names, bool flags = false)
        : names_(std::move(names))
        , flags_(flags)
    {
        index_.reserve(names_.size());
        for (std::size_t i = 0; i < names_.size(); ++i)
            index_.try_emplace(names_[i], i);
    }

    std::size_t Size() const noexcept { return names_.size(); }
    bool IsFlags() const noexcept { return flags_; }
    const std::vector<std::string>& Names() const noexcept { return names_; }
    const std::string& Name(std::size_t index) const { return names_[index]; }

    std::optional<std::size_t> Find(std::string_view token) const
    {
        const auto it = index_.find(token);
        if (it == index_.end())
            return std::nullopt;
        return it->second;
    }

private:
    std::vector<std::string> names_;
    bool flags_ = false;
    std::unordered_map<std::string, std::size_t, StringHash, std::equal_to<>> index_;
};

class SubTypeTable
{
public:
    SubTypeTable() = default;

    SubTypeTable(const TokenTable* parent, std::map<std::int64_t, TokenTable> groups)
        : parent_(parent)
        , groups_(std::move(groups))
    {
    }

    const TokenTable* Parent() const noexcept { return parent_; }
    const std::map<std::int64_t, TokenTable>& Groups() const noexcept { return groups_; }

    const TokenTable* Group(std::int64_t parentValue) const
    {
        const auto it = groups_.find(parentValue);
        return it == groups_.end() ? nullptr : &it->second;
    }

private:
    const TokenTable* parent_ = nullptr;
    std::map<std::int64_t, TokenTable> groups_;
};

struct TokenStyle
{
    std::string none;
    std::string join = ",";
    int base = 0;
};

inline std::int64_t NoneValue(const TokenStyle& style)
{
    return style.base - 1;
}

// A byte field stores the -1 sentinel as 255, so both spellings mean "none".
inline bool IsNoneValue(const TokenStyle& style, std::int64_t value)
{
    const auto none = NoneValue(style);
    return value == none || (none == -1 && value == 255);
}

// For an enum column: a table with more than 255 names (16-bit apply types) has a real token at 255.
inline bool IsNoneValue(const TokenTable& names, const TokenStyle& style, std::int64_t value)
{
    if (value == 255 && names.Size() > 255)
        return value == NoneValue(style);
    return IsNoneValue(style, value);
}

inline char Delimiter(std::string_view join)
{
    const auto trimmed = Trim(join);
    return trimmed.empty() ? ',' : trimmed.front();
}

inline std::optional<std::int64_t> ParseEnum(const TokenTable& names, std::string_view text, const TokenStyle& style)
{
    const auto token = Trim(text);
    if (token == style.none)
        return NoneValue(style);
    if (const auto number = ParseInteger(token))
        return number;
    if (const auto index = names.Find(token))
        return static_cast<std::int64_t>(*index) + style.base;
    return std::nullopt;
}

inline void FormatEnum(std::string& out, const TokenTable& names, std::int64_t value, const TokenStyle& style)
{
    if (IsNoneValue(names, style, value))
    {
        out += style.none;
        return;
    }
    const auto index = value - style.base;
    if (index >= 0 && index < static_cast<std::int64_t>(names.Size()))
        out += names.Name(static_cast<std::size_t>(index));
    else
        AppendInteger(out, value);
}

struct FlagParse
{
    std::uint64_t bits = 0;
    std::vector<std::string_view> unknown;
};

inline FlagParse ParseFlags(const TokenTable& names, std::string_view text, char delimiter)
{
    FlagParse result;
    const auto trimmed = Trim(text);
    if (trimmed.empty())
        return result;
    // A negative number keeps its 32-bit meaning (legacy "-1" = all 32 bits); above INT64_MAX it is read as unsigned.
    if (const auto number = ParseInteger(trimmed))
    {
        result.bits = *number < 0 ? static_cast<std::uint32_t>(*number) : static_cast<std::uint64_t>(*number);
        return result;
    }
    if (const auto number = ParseUnsigned(trimmed))
    {
        result.bits = *number;
        return result;
    }

    std::size_t start = 0;
    while (start <= trimmed.size())
    {
        const auto end = std::min(trimmed.find(delimiter, start), trimmed.size());
        const auto token = Trim(trimmed.substr(start, end - start));
        if (!token.empty() && token != "NONE")
        {
            if (const auto index = names.Find(token); index && *index < 64)
                result.bits |= std::uint64_t{ 1 } << *index;
            else
                result.unknown.push_back(token);
        }
        start = end + 1;
    }
    return result;
}

inline void FormatFlags(std::string& out, const TokenTable& names, std::uint64_t bits, const TokenStyle& style)
{
    if (bits == 0)
    {
        out += style.none;
        return;
    }
    const auto count = names.Size();
    const auto known = count >= 64 ? ~std::uint64_t{ 0 } : (std::uint64_t{ 1 } << count) - 1;
    if (bits & ~known)
    {
        AppendUnsigned(out, bits);
        return;
    }
    auto first = true;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (!(bits & (std::uint64_t{ 1 } << i)))
            continue;
        if (!first)
            out += style.join;
        out += names.Name(i);
        first = false;
    }
}

inline std::optional<std::int64_t> ParseSubType(const SubTypeTable& table, std::int64_t parent, std::string_view text)
{
    const auto token = Trim(text);
    if (const auto number = ParseInteger(token))
        return number;
    const auto* const group = table.Group(parent);
    if (!group)
        return std::nullopt;
    if (const auto index = group->Find(token))
        return static_cast<std::int64_t>(*index);
    return std::nullopt;
}

inline void FormatSubType(std::string& out, const SubTypeTable& table, std::int64_t parent, std::int64_t value, bool isNone)
{
    if (isNone)
    {
        out += '0';
        return;
    }
    const auto* const group = table.Group(parent);
    if (group && value >= 0 && value < static_cast<std::int64_t>(group->Size()))
        out += group->Name(static_cast<std::size_t>(value));
    else
        AppendInteger(out, value);
}

}
