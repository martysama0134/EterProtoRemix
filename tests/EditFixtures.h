#pragma once

#include <eterproto/Schema.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>

namespace editfixtures {

inline const eterproto::Schema& Reference()
{
    static const auto schema = eterproto::Schema::LoadFile(ETERPROTO_REFERENCE_SCHEMA);
    return schema;
}

inline const eterproto::Schema& Fixture()
{
    static const auto schema = eterproto::Schema::LoadFile(ETERPROTO_FIXTURE);
    return schema;
}

inline std::size_t Col(const eterproto::Proto& proto, std::string_view name)
{
    for (std::size_t i = 0; i < proto.columns.size(); ++i)
        if (proto.columns[i].Name() == name)
            return i;
    FAIL("no column ", name);
    return eterproto::kNoColumn;
}

// Enum value of a token, as the kit stores it.
inline std::int64_t Token(const eterproto::Proto& proto, std::size_t column, std::string_view token)
{
    const auto& c = proto.columns[column];
    const auto index = c.tokens->Find(token);
    REQUIRE(index);
    return static_cast<std::int64_t>(*index) + c.style.base;
}

inline std::int64_t Flag(const eterproto::Proto& proto, std::size_t column, std::string_view token)
{
    const auto index = proto.columns[column].tokens->Find(token);
    REQUIRE(index);
    return std::int64_t{ 1 } << *index;
}

}
