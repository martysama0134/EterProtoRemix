#pragma once

#include "Config.h"
#include "EditTable.h"

#include <cstddef>
#include <span>
#include <string>

namespace eterproto::app {

enum class SnippetFormat
{
    Text,    // proto txt lines, no header
    Names,   // names file lines, no header
    Sql,     // an upsert of just these rows
};

// GUI Edit > Copy rows as ...: the rows (table indexes, in the order given) as the file would hold them, so they can be
// pasted into another workspace or a tutorial. Text keeps CP949 names and the names keep their code page; SQL is ASCII.
std::string RowsSnippet(const EditTable& table, std::span<const std::size_t> rows, SnippetFormat format, const SqlConfig& config);

}
