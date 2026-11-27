#pragma once

#include <imgui.h>

#include <span>
#include <string_view>

namespace eterproto::gui {

// Colour palettes for the whole GUI, switched from View > Theme or the start screen; kept in the settings by id.
struct Theme
{
    const char* id;      // settings value
    const char* label;
    unsigned bg, panel, frame, frameHover, border, text, hint, accent, title;   // 0xRRGGBB
    bool light;
};

std::span<const Theme> Themes();
// The theme with that id, else the first (dark).
const Theme& FindTheme(std::string_view id);
// Sets ImGui's colours (sizes are left alone) and the ones below.
void ApplyTheme(const Theme& theme);

// The grid's selected and hovered row, from the theme's accent.
ImU32 RowSelectedColour();
ImU32 RowHoveredColour();
// Unknown tokens and cells with issues: light red on dark themes, darker on the light one.
ImVec4 IssueTextColour();
// Text set apart without meaning trouble: the builder's LEVEL, the Sort icon's arrow.
ImVec4 AccentTextColour();

ImVec4 Rgb(unsigned rgb, float alpha = 1.0f);

}
