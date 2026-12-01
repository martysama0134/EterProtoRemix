#pragma once

#include "Themes.h"

#include <string_view>

struct ImFont;
struct ImGuiIO;

namespace eterproto::gui {

// Fills the atlas for a theme's font (bundled, or Segoe UI for Classic): the body font with Segoe UI for the scripts
// it lacks, Malgun Gothic for Hangul and Hanja, and the Lucide icons; then bold, title, mono and large icons.
// Clears the atlas first: every ImFont* from before is gone.
void LoadFonts(ImGuiIO& io, float scale, app::ThemeFont font);
// The body font at the same size in bold (Latin, Cyrillic, Greek; no Hangul).
ImFont* BoldFont();
// The body font at 13 px (no Hangul): section labels, tags, chips.
ImFont* SmallFont();
// The bold font at twice the size, for the start screen's title.
ImFont* TitleFont();
// JetBrains Mono, a little smaller: numbers and the version.
ImFont* MonoFont();
// Lucide icons at 40 px, for the start screen (drawn smaller on its cards).
ImFont* IconFont();
// True when the font draws every character of the text (bold and title fonts lack Hangul).
bool FontHasGlyphs(ImFont* font, std::string_view utf8);

// A theme with another font asks for a new atlas; the main loop rebuilds it between frames.
void RequestFontReload(app::ThemeFont font);
// Rebuilds the atlas when asked to (same scale as the last LoadFonts); true when it did, so the renderer drops its
// font texture.
bool ReloadFontsIfRequested(ImGuiIO& io);

}
