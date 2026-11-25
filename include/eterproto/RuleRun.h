#pragma once

#include "Model.h"

#include <algorithm>
#include <cstdint>
#include <string>

// Rule bodies only. Generated server headers point at these, so nothing here may throw.
namespace eterproto::rules {

inline void Clamp(const Proto&, const RuleCall& rule, Row& row, const LoadInfo&, Context&)
{
    auto& value = row[rule.columns[0]].number;
    value = std::clamp(value, rule.numbers[0], rule.numbers[1]);
}

inline void Set(const Proto&, const RuleCall& rule, Row& row, const LoadInfo&, Context&)
{
    row[rule.columns[0]].number = rule.numbers[0];
}

inline void IndexOf(const Proto&, const RuleCall& rule, Row& row, const LoadInfo&, Context&)
{
    auto& target = row[rule.columns[0]].number;
    target = rule.numbers[1];
    for (std::size_t i = 1; i < rule.columns.size(); ++i)
        if (row[rule.columns[i]].number == rule.numbers[0])
            target = static_cast<std::int64_t>(i - 1);
}

inline void ClearIfEqual(const Proto&, const RuleCall& rule, Row& row, const LoadInfo&, Context&)
{
    const auto a = row[rule.columns[0]].number;
    if (a != row[rule.columns[1]].number || a == rule.numbers[0])
        return;
    for (std::size_t i = 2; i < rule.columns.size(); ++i)
        row[rule.columns[i]] = Value{};
}

inline void VnumList(const Proto& proto, const RuleCall& rule, Row& row, const LoadInfo&, Context&)
{
    const auto vnum = row[proto.key].number;
    const auto span = rule.numbers[0];
    auto& target = row[rule.columns[0]].number;
    target = rule.numbers[2];
    for (std::size_t i = 3; i < rule.numbers.size(); ++i)
    {
        if (vnum >= rule.numbers[i] && vnum <= rule.numbers[i] + span)
        {
            target = rule.numbers[1];
            return;
        }
    }
}

inline void DefaultVnumRange(const Proto& proto, const RuleCall& rule, Row& row, const LoadInfo& info, Context&)
{
    if (info.source != Source::Sql || info.sqlHasRange)
        return;
    if (row[rule.columns[0]].number == rule.numbers[0])
        row[proto.key].extra = rule.numbers[1];
}

inline void SellPriceCheck(const Proto& proto, const RuleCall& rule, Row& row, const LoadInfo&, Context& ctx)
{
    auto& gold = row[rule.columns[0]].number;
    const auto price = row[rule.columns[1]].number / rule.numbers[0];
    if (price <= gold)
        return;
    ctx.column = proto.columns[rule.columns[0]].Name();
    ctx.Warn(std::to_string(row[proto.key].number), "sell price " + std::to_string(price) + " above gold " + std::to_string(gold) + ", gold raised");
    ctx.column = {};
    gold = price;
}

}
