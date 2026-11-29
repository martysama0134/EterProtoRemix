#pragma once

#include "ConditionBuilder.h"

#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace eterproto::gui {

class App;
struct ProtoTab;

// The condition builder's rows and its value list; one per grid tab, one for Mass update.
struct BuilderState
{
    std::vector<app::BuildPart> parts;
    bool open = false;   // the grid's panel under the Where line
    // The grid's builder is live: the Where line is base (what it said when the builder opened) AND the built
    // condition. written is the line as the builder last left it; a line typed by hand since closes the builder.
    std::string base;
    std::string written;

    // "Suggested values" of one part: the column's tokens, else the values its rows have.
    int listPart = -1;
    bool listSecond = false;   // the upper bound of a between
    char listSearch[128] = {};
    std::vector<std::string> suggestions;
    std::vector<char> checked;

    // Rows the built condition matches, recomputed when it or the table changes.
    std::string countedText;
    std::size_t countedVersion = std::numeric_limits<std::size_t>::max();
    std::string count;
};

enum class BuilderAction
{
    None,
    Replace,
    Add,
};

// A combo of the tab's own columns with a search field (Enter takes the first match), led by LEVEL on items
// (app::kLevelColumn, in the accent colour). True when one was picked.
bool ColumnCombo(const char* id, const ProtoTab& tab, std::size_t& column, float width);

// Rows of [on] [AND/OR] [column] [operator] [value ...] and the buttons under them. built receives the condition when
// a button is pressed; replaceLabel null hides that button.
BuilderAction DrawConditionBuilder(App& app, ProtoTab& tab, BuilderState& state, std::string& built, const char* replaceLabel, const char* addLabel);

}
