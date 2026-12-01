#pragma once

#include "Themes.h"

#include <imgui.h>

#include <span>
#include <string_view>

namespace eterproto::gui {

// The GUI's themes (app/Themes.h), switched from View > Theme or the start screen; kept in the settings by id.
using Theme = app::Palette;

std::span<const Theme> Themes();
// The theme with that id (removed themes map to their successor), else the first (Neon Noir).
const Theme& FindTheme(std::string_view id);
// Sets ImGui's colours and the ones below. The font is LoadFonts'.
void ApplyTheme(const Theme& theme);
const Theme& CurrentTheme();
// Rounder frames, popups, panels and tabs, a little more padding (the same in every theme); before ScaleAllSizes.
void ApplyStyleSizes();

// The grid's selected and hovered row.
ImU32 RowSelectedColour();
ImU32 RowHoveredColour();
// Unknown tokens and cells with issues.
ImVec4 IssueTextColour();
// Text set apart without meaning trouble: the builder's LEVEL, active controls.
ImVec4 AccentTextColour();

// Windows' "apps use light theme" (Settings > Personalization > Colors); false when it can't be read.
bool SystemPrefersLight();

ImVec4 Rgb(unsigned rgb, float alpha = 1.0f);
ImU32 Col(unsigned rgb, float alpha = 1.0f);

}
