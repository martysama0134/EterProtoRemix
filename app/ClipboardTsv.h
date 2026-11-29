#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// Grid copy and paste: tab-separated cells, one line per row, the way spreadsheets and database tools put rows on the
// clipboard. A cell with a tab, a line break or a quote is quoted, a quote inside doubled.
std::string TsvClipLine(std::span<const std::string> cells);

// Clipboard text -> lines of cells. Quoted cells may hold tabs and line breaks; \r\n and \n both end a line; a final
// line break adds no empty line.
std::vector<std::vector<std::string>> ParseTsvClip(std::string_view text);

}
