#pragma once

#include "Tsv.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace eterproto {

using NameMap = std::unordered_map<std::uint32_t, std::string>;

struct NamesRead
{
    NameMap names;
    std::vector<std::size_t> badRows;      // 1-based table rows whose vnum is not a number in 0..2^32-1
    std::vector<std::uint32_t> duplicates; // vnums seen more than once (the last line wins)
};

// A line holding only a vnum (its trailing tab is trimmed by the TSV reader) is an empty name on purpose.
inline NamesRead ReadNamesDetailed(const TsvTable& table)
{
    NamesRead read;
    for (std::size_t i = 1; i < table.RowCount(); ++i)
    {
        const auto row = table.Row(i);
        if (row.empty())
            continue;
        const auto vnum = ParseInteger(row[0]);
        if (!vnum || *vnum < 0 || *vnum > 0xFFFFFFFFll)
        {
            read.badRows.push_back(i + 1);
            continue;
        }
        const auto key = static_cast<std::uint32_t>(*vnum);
        const auto [it, inserted] = read.names.insert_or_assign(key, row.size() >= 2 ? std::string(row[1]) : std::string());
        if (!inserted && std::find(read.duplicates.begin(), read.duplicates.end(), key) == read.duplicates.end())
            read.duplicates.push_back(key);
    }
    return read;
}

inline NameMap ReadNames(const TsvTable& table)
{
    return ReadNamesDetailed(table).names;
}

}
