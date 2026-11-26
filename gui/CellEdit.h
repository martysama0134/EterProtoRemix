#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace eterproto::gui {

class App;
struct ProtoTab;

// Typed text into a cell, read like a txt cell (tokens for enums and flags; tokens the schema doesn't define are kept);
// the reason when it is refused (a number that isn't one, text the code page can't hold), and then nothing changes.
// One undo step.
std::optional<std::string> WriteCellText(App& app, ProtoTab& tab, std::size_t row, std::size_t column, const std::string& text);

// What a cell's list offers: one token (enum, subtype) or any set of them (flags).
enum class ListKind
{
    None,
    One,
    Bits,
};

struct Choice
{
    std::string name;
    std::int64_t number = 0;   // the value for One, the bit for Bits
};

// The tokens of an enum, subtype (those of the row's type) or flags cell; None for other cells.
ListKind ChoicesOf(const ProtoTab& tab, std::size_t row, std::size_t column, std::vector<Choice>& choices);

}
