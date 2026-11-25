#include "FixtureServer.h"
#include "FixtureItem.gen.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// Built with exceptions and RTTI off, like the db server.
bool NoExceptCheck(FixtureServerItem& item, std::span<const std::string_view> cells)
{
    eterproto::Context ctx(true);
    const auto lookup = [](std::uint32_t) -> std::optional<std::string_view> { return std::nullopt; };
    return eterproto::ReadServerRow(eterproto_gen::item::GetProto(), cells, lookup, item, ctx, &eterproto_gen::item::Store) == eterproto::ServerRead::Stored;
}
