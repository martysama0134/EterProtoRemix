#include "DuplicateRows.h"

#include <algorithm>

namespace eterproto::app {

namespace {

// Sorted, overlapping or touching spans merged.
std::vector<KeySpan> Merge(std::span<const KeySpan> spans)
{
    std::vector<KeySpan> sorted(spans.begin(), spans.end());
    std::sort(sorted.begin(), sorted.end(), [](const KeySpan& a, const KeySpan& b) { return a.first < b.first; });
    std::vector<KeySpan> merged;
    for (const auto& span : sorted)
    {
        if (!merged.empty() && span.first <= merged.back().last + 1)
            merged.back().last = std::max(merged.back().last, span.last);
        else
            merged.push_back(span);
    }
    return merged;
}

// The lowest key of span that merged holds.
std::optional<std::int64_t> Overlap(const std::vector<KeySpan>& merged, const KeySpan& span)
{
    const auto it = std::lower_bound(merged.begin(), merged.end(), span.first, [](const KeySpan& held, std::int64_t key) { return held.last < key; });
    if (it == merged.end() || it->first > span.last)
        return std::nullopt;
    return std::max(it->first, span.first);
}

std::optional<std::int64_t> FirstTakenIn(const std::vector<KeySpan>& merged, std::span<const KeySpan> group, std::int64_t shift)
{
    std::optional<std::int64_t> first;
    for (const auto& span : group)
        if (const auto key = Overlap(merged, { span.first + shift, span.last + shift }); key && (!first || *key < *first))
            first = key;
    return first;
}

}

std::vector<KeySpan> TakenKeys(const EditTable& table, std::span<const std::size_t> except)
{
    std::vector<KeySpan> taken;
    const auto key = table.Schema().key;
    if (key == kNoColumn)
        return taken;
    for (std::size_t row = 0; row < table.Size(); ++row)
        if (!table.Deleted(row) && std::find(except.begin(), except.end(), row) == except.end())
            taken.push_back({ table.At(row)[key].number, table.At(row)[key].number + std::max<std::int64_t>(table.At(row)[key].extra, 0) });
    return taken;
}

std::vector<KeySpan> GroupKeys(const EditTable& table, std::span<const std::size_t> rows)
{
    std::vector<KeySpan> group;
    const auto key = table.Schema().key;
    if (key == kNoColumn)
        return group;
    for (const auto row : rows)
        group.push_back({ table.At(row)[key].number, table.At(row)[key].number + std::max<std::int64_t>(table.At(row)[key].extra, 0) });
    return group;
}

std::optional<std::int64_t> NearestFreeShift(std::span<const KeySpan> taken, std::span<const KeySpan> group, std::int64_t step, std::int64_t maxKey)
{
    if (group.empty() || step <= 0)
        return std::nullopt;
    const auto merged = Merge(taken);
    std::int64_t low = group.front().first;
    std::int64_t high = group.front().last;
    for (const auto& span : group)
    {
        low = std::min(low, span.first);
        high = std::max(high, span.last);
    }
    for (std::int64_t distance = step;; distance += step)
    {
        const auto upFits = high + distance <= maxKey;
        const auto downFits = low - distance >= 1;
        if (!upFits && !downFits)
            return std::nullopt;
        if (upFits && !FirstTakenIn(merged, group, distance))
            return distance;
        if (downFits && !FirstTakenIn(merged, group, -distance))
            return -distance;
    }
}

std::optional<std::int64_t> NextFreeKey(std::span<const KeySpan> taken, std::int64_t from, std::int64_t maxKey)
{
    auto key = std::max<std::int64_t>(from + 1, 1);
    for (const auto& span : Merge(taken))
    {
        if (span.last < key)
            continue;
        if (span.first > key)
            break;
        key = span.last + 1;
    }
    if (key > maxKey)
        return std::nullopt;
    return key;
}

std::optional<std::int64_t> FirstTaken(std::span<const KeySpan> taken, std::span<const KeySpan> group, std::int64_t shift)
{
    return FirstTakenIn(Merge(taken), group, shift);
}

void ShiftKeys(EditTable& table, std::span<const std::size_t> rows, std::int64_t shift)
{
    const auto& proto = table.Schema();
    const auto key = proto.key;
    if (key == kNoColumn || shift == 0)
        return;
    const auto refined = proto.Find("refined_vnum");
    const auto group = GroupKeys(table, rows);
    const auto inGroup = [&](std::int64_t vnum) {
        return std::any_of(group.begin(), group.end(), [&](const KeySpan& span) { return vnum >= span.first && vnum <= span.last; });
    };
    table.Begin();
    try
    {
        for (const auto row : rows)
        {
            auto moved = table.At(row)[key];
            moved.number += shift;
            table.Set(row, key, std::move(moved));
            if (refined != kNoColumn && table.At(row)[refined].number != 0 && inGroup(table.At(row)[refined].number))
            {
                auto next = table.At(row)[refined];
                next.number += shift;
                table.Set(row, refined, std::move(next));
            }
        }
    }
    catch (...)
    {
        table.Commit();
        throw;
    }
    table.Commit();
}

std::vector<std::size_t> DuplicateRows(EditTable& table, std::span<const std::size_t> rows, std::int64_t shift)
{
    std::vector<std::size_t> added;
    table.Begin();
    try
    {
        for (const auto row : rows)
            added.push_back(table.Duplicate(row));
        ShiftKeys(table, added, shift);
    }
    catch (...)
    {
        table.Commit();
        throw;
    }
    table.Commit();
    return added;
}

}
