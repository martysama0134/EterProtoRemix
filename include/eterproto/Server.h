#pragma once

#include "RuleRun.h"
#include "TextRow.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

// Everything reachable from this header stays exception-free: the db server builds with -fno-exceptions -fno-rtti.
namespace eterproto {

enum class ServerRead
{
    Stored,
    Skipped,
    Fatal,
};

template <class F>
void Store(F& field, std::int64_t value, Context& ctx, std::string_view column)
{
    static_assert(std::is_integral_v<F> || std::is_enum_v<F>, "Store needs an integer field");
    constexpr auto bits = sizeof(F) * 8;
    if constexpr (bits < 64)
    {
        if (value < -(std::int64_t{ 1 } << (bits - 1)) || value > (std::int64_t{ 1 } << bits) - 1)
        {
            ctx.column = column;
            ctx.Fail(std::to_string(value), "value does not fit the field");
            ctx.column = {};
        }
    }
    field = static_cast<F>(value);
}

template <class F>
void StoreReal(F& field, float value)
{
    static_assert(std::is_floating_point_v<F>, "StoreReal needs a float field");
    field = static_cast<F>(value);
}

template <std::size_t N>
void StoreText(char (&field)[N], std::string_view text)
{
    const auto length = std::min(text.size(), N - 1);
    std::memcpy(field, text.data(), length);
    std::memset(field + length, 0, N - length);
}

inline std::string DescribeAt(const Issue& issue, std::string_view source, std::string_view vnum)
{
    return Describe(issue, source) + " (vnum " + std::string(vnum) + ")";
}

// The server reads row by row, so the vnum locates an issue; each distinct problem is logged once, as the legacy reader did.
class IssueLog
{
public:
    template <class Sink>
    void Report(const Context& ctx, std::string_view source, std::string_view vnum, Sink sink)
    {
        for (const auto& issue : ctx.Issues())
            if (seen_.insert(issue.column + '\x1f' + issue.message + '\x1f' + issue.token).second)
                sink(DescribeAt(issue, source, vnum));
    }

private:
    std::set<std::string> seen_;
};

template <class T, class Lookup, class StoreFn>
ServerRead ReadServerRow(const Proto& proto, std::span<const std::string_view> cells, Lookup lookup, T& out, Context& ctx, StoreFn store)
{
    auto row = proto.MakeRow();
    const auto before = ctx.Issues().size();
    ReadTextRow(proto, row, cells, ctx);
    if (ctx.Stopped())
        return ServerRead::Fatal;
    if (proto.key != kNoColumn)
        for (auto i = before; i < ctx.Issues().size(); ++i)
            if (ctx.Issues()[i].column == proto.columns[proto.key].label)
                return ServerRead::Skipped;
    ApplyLocale(proto, row, lookup);
    RunRules(proto, row, LoadInfo{ Source::Server }, ctx);
    store(out, row, ctx);
    return ServerRead::Stored;
}

}
