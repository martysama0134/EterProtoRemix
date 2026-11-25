#pragma once

#include <eterproto/Context.h>
#include <eterproto/Model.h>

#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// Rows of `from` rewritten as rows of `to` (the same proto in two profiles):
// - columns match by field; numbers, reals and text are copied as they are;
// - enum and subtype values match by token name, so a renumbered table keeps the meaning;
// - flag bits match by name across the columns of one family (ai_flags and ai_flags_ext), so a 64-bit AI_FLAG
//   splits into AiFlags0/AiFlags1 and back.
// A token the target lacks fails the row (ctx row = 1-based row index, column = the target's label); a lenient ctx
// keeps the number or bit instead, unless the target names that number or bit otherwise (keeping it would change the
// meaning): then it is dropped (none or a required column's first token, subtype 0, bit cleared).
// Source columns the target can't hold give one warning each (row 0) when some row has a value; target txt columns with no source are listed in notes ("<label> is new in <target>; left empty").
std::vector<Row> MigrateRows(const Proto& from, const Proto& to, const std::vector<Row>& rows, Context& ctx, std::string_view target,
    std::vector<std::string>* notes = nullptr);

}
