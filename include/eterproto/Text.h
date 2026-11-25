#pragma once

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace eterproto {

constexpr std::string_view TrimChars(std::string_view text, std::string_view chars)
{
    const auto first = text.find_first_not_of(chars);
    if (first == std::string_view::npos)
        return {};
    const auto last = text.find_last_not_of(chars);
    return text.substr(first, last - first + 1);
}

constexpr std::string_view Trim(std::string_view text)
{
    return TrimChars(text, " \t\v\r\n");
}

inline std::optional<std::int64_t> ParseInteger(std::string_view text)
{
    text = Trim(text);
    if (!text.empty() && text.front() == '+')
        text.remove_prefix(1);
    if (text.empty())
        return std::nullopt;

    std::int64_t value = 0;
    const auto* const end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end)
        return std::nullopt;
    return value;
}

inline std::optional<std::uint64_t> ParseUnsigned(std::string_view text)
{
    text = Trim(text);
    if (!text.empty() && text.front() == '+')
        text.remove_prefix(1);
    if (text.empty())
        return std::nullopt;

    std::uint64_t value = 0;
    const auto* const end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc{} || ptr != end)
        return std::nullopt;
    return value;
}

inline std::int64_t ParseLeadingInteger(std::string_view text)
{
    const std::string copy(Trim(text));
    return std::strtoll(copy.c_str(), nullptr, 10);
}

// strtod instead of from_chars: FreeBSD libc++ has no floating-point from_chars.
inline std::optional<double> ParseReal(std::string_view text)
{
    const std::string copy(Trim(text));
    if (copy.empty())
        return std::nullopt;
    char* end = nullptr;
    const auto value = std::strtod(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size())
        return std::nullopt;
    return value;
}

inline double ParseLeadingReal(std::string_view text)
{
    const std::string copy(Trim(text));
    return std::strtod(copy.c_str(), nullptr);
}

inline void AppendInteger(std::string& out, std::int64_t value)
{
    char buffer[24];
    const auto [ptr, ec] = std::to_chars(std::begin(buffer), std::end(buffer), value);
    out.append(buffer, ptr);
}

inline void AppendUnsigned(std::string& out, std::uint64_t value)
{
    char buffer[24];
    const auto [ptr, ec] = std::to_chars(std::begin(buffer), std::end(buffer), value);
    out.append(buffer, ptr);
}

inline void AppendReal(std::string& out, float value)
{
    char buffer[32];
    const auto [ptr, ec] = std::to_chars(std::begin(buffer), std::end(buffer), value);
    const std::string_view text(buffer, static_cast<std::size_t>(ptr - buffer));
    out += text;
    if (text.find_first_of(".eEn") == std::string_view::npos)
        out += ".0";
}

inline void AppendSqlHex(std::string& out, std::string_view bytes)
{
    constexpr char kDigits[] = "0123456789ABCDEF";
    out += "X'";
    for (const unsigned char c : bytes)
    {
        out += kDigits[c >> 4];
        out += kDigits[c & 15];
    }
    out += '\'';
}

}
