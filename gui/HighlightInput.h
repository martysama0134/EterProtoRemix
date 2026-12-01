#pragma once

#include <eterproto/Model.h>

#include <imgui.h>

#include <cstddef>
#include <functional>
#include <string_view>

namespace eterproto::gui {

// True for a column name of the proto (label or field, any case), and LEVEL for items (conditions take it).
std::function<bool(std::string_view)> ColumnMatcher(const Proto& proto);

// InputTextWithHint whose text is drawn coloured (keywords, columns, values, numbers, strings, operators, errors)
// while it is typed: ImGui draws it transparent and the colours go on top, with a cursor of our own.
bool HighlightedInput(const char* id, const char* hint, char* buffer, std::size_t size, const std::function<bool(std::string_view)>& isColumn,
    ImGuiInputTextFlags flags = ImGuiInputTextFlags_None);

// The colour of each part, from the theme.
ImU32 HighlightColour(int kind);

}
