#pragma once

struct ImFont;
struct ImGuiIO;

namespace eterproto::gui {

// Segoe UI plus Malgun Gothic merged in, so Hangul names render; the ImGui default font if those files are missing.
void LoadFonts(ImGuiIO& io, float scale);
// Segoe UI Semibold at twice the size, for the start screen's title; nullptr when it is missing.
ImFont* TitleFont();

}
