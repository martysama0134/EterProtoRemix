#pragma once

#include <imgui.h>

#include <string_view>

namespace eterproto::gui {

// Draws the flag of a locale (short code, full name or any folder name: the locale table decides) into the rectangle
// at min of the given size, with ImGui's draw list: rectangles, triangles, circles and crosses, no images. A name the
// table doesn't know gets a grey badge with its first two letters.
void DrawFlag(ImDrawList* draw, ImVec2 min, ImVec2 size, std::string_view folderName);

// A flag as an ImGui item (it takes size, so SameLine works after it).
void Flag(std::string_view folderName, ImVec2 size);

// 16 x 11 scaled with the font, the size used in lists and headers.
ImVec2 FlagSize();

}
