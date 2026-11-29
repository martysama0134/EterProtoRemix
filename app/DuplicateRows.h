#pragma once

#include "EditTable.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace eterproto::app {

// The keys a row holds: its vnum, through vnum + range for an item with a range.
struct KeySpan
{
    std::int64_t first = 0;
    std::int64_t last = 0;

    bool operator==(const KeySpan&) const = default;
};

// The keys every live row holds, but the rows in except.
std::vector<KeySpan> TakenKeys(const EditTable& table, std::span<const std::size_t> except = {});
// The keys of these rows, in their order.
std::vector<KeySpan> GroupKeys(const EditTable& table, std::span<const std::size_t> rows);

// The shift nearest to 0 (a multiple of step, never 0) that puts every span of group on keys no span of taken holds,
// within 1..maxKey; up before down when both are as near. nullopt when there is none.
std::optional<std::int64_t> NearestFreeShift(std::span<const KeySpan> taken, std::span<const KeySpan> group, std::int64_t step,
    std::int64_t maxKey = 0xFFFFFFFFll);
// The first key after from that no span of taken holds (New row: the next free vnum after the current row); nullopt
// past maxKey.
std::optional<std::int64_t> NextFreeKey(std::span<const KeySpan> taken, std::int64_t from, std::int64_t maxKey = 0xFFFFFFFFll);
// The lowest key the shifted group would take that taken already holds; nullopt when every one is free.
std::optional<std::int64_t> FirstTaken(std::span<const KeySpan> taken, std::span<const KeySpan> group, std::int64_t shift);

// Edit > Duplicate rows: a copy of each row at the end of the table with its key moved by shift (ranges kept), and a
// refined vnum that points at one of these rows moved with it, so a copied +0..+9 chain refines into itself.
// One undo step; returns the new rows in the order given.
std::vector<std::size_t> DuplicateRows(EditTable& table, std::span<const std::size_t> rows, std::int64_t shift);
// The rows' keys moved by shift, and their refined vnums that point at one of these rows (by the keys they had). One
// undo step.
void ShiftKeys(EditTable& table, std::span<const std::size_t> rows, std::int64_t shift);

}
