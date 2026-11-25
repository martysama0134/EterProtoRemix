#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace eterproto {

struct Value
{
    std::int64_t number = 0;
    std::int64_t extra = 0;
    float real = 0;
    std::string text;

    bool operator==(const Value&) const = default;
};

using Row = std::vector<Value>;

enum class Source : std::uint8_t
{
    Text = 1,
    Sql = 2,
    Bin = 4,
    Server = 8,
};

inline constexpr std::uint8_t kAllSources = 15;

struct LoadInfo
{
    Source source = Source::Text;
    bool sqlHasRange = false;
};

}
