#include "Theme.h"

#include <array>

namespace eterproto::gui {
namespace {

// Hints (TextDisabled, also the placeholder of empty fields) sit between the text and the background: readable, yet
// not mistaken for typed text.
constexpr std::array kThemes{
    // ImGui's own dark: only the hint colour is changed. The other values draw its swatch.
    Theme{ "dark", "Dark", 0x0f0f0f, 0x1f1f1f, 0x294a7a, 0x4296fa, 0x6e6e80, 0xffffff, 0xa3abb6, 0x4296fa, 0x0a0a0a, false },
    Theme{ "slate", "Slate", 0x1d2125, 0x24292e, 0x2c3238, 0x363d44, 0x3a4148, 0xd9dee3, 0x9ea8b3, 0x2bb3a3, 0x16191c, false },
    Theme{ "amber", "Amber", 0x1e1a15, 0x27221b, 0x312a21, 0x3d3428, 0x4a3f30, 0xeadfca, 0xb5a78e, 0xd9a441, 0x16130f, false },
    Theme{ "light", "Light", 0xf4f5f7, 0xe9ebef, 0xffffff, 0xe3e7ee, 0xc9ced6, 0x1f2328, 0x6b7380, 0x2f6fde, 0xdfe3e9, true },
    // Near-black greys with a muted blue accent.
    Theme{ "black", "Black", 0x1e1e1e, 0x262626, 0x2e2e2e, 0x3a3a3a, 0x4a4a4a, 0xdcdcdc, 0x8a8a8a, 0x5c86bf, 0x161616, false },
    // The Neon Noir palette of the M2 proto web editors: violet blacks, rose accent.
    Theme{ "neonnoir", "Neon Noir", 0x141118, 0x1a1621, 0x100d15, 0x241e2d, 0x2a2434, 0xece9f0, 0x8f8899, 0xe23c6b, 0x100d15, false },
};

const Theme* g_current = &kThemes[0];

ImVec4 Accent(float alpha)
{
    return Rgb(g_current->accent, alpha);
}

}

ImVec4 Rgb(unsigned rgb, float alpha)
{
    return ImVec4(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}

std::span<const Theme> Themes()
{
    return kThemes;
}

const Theme& FindTheme(std::string_view id)
{
    for (const auto& theme : kThemes)
        if (id == theme.id)
            return theme;
    return kThemes[0];
}

void ApplyTheme(const Theme& theme)
{
    g_current = &theme;
    auto& style = ImGui::GetStyle();
    if (theme.light)
        ImGui::StyleColorsLight(&style);
    else
        ImGui::StyleColorsDark(&style);
    auto* const c = style.Colors;
    c[ImGuiCol_TextDisabled] = Rgb(theme.hint);
    // A scrollbar seen at a glance: the hint grey at rest, brighter under the mouse, the accent while dragged.
    c[ImGuiCol_ScrollbarGrab] = Rgb(theme.hint, 0.8f);
    c[ImGuiCol_ScrollbarGrabHovered] = Rgb(theme.text, 0.65f);
    c[ImGuiCol_ScrollbarGrabActive] = Accent(0.9f);
    if (&theme == &kThemes[0])
        return;

    c[ImGuiCol_Text] = Rgb(theme.text);
    c[ImGuiCol_WindowBg] = Rgb(theme.bg);
    c[ImGuiCol_ChildBg] = Rgb(theme.bg, 0.0f);
    c[ImGuiCol_PopupBg] = Rgb(theme.panel, 0.98f);
    c[ImGuiCol_Border] = Rgb(theme.border);
    c[ImGuiCol_FrameBg] = Rgb(theme.frame);
    c[ImGuiCol_FrameBgHovered] = Rgb(theme.frameHover);
    c[ImGuiCol_FrameBgActive] = Rgb(theme.frameHover);
    c[ImGuiCol_TitleBg] = Rgb(theme.title);
    c[ImGuiCol_TitleBgActive] = Rgb(theme.title);
    c[ImGuiCol_MenuBarBg] = Rgb(theme.title);
    c[ImGuiCol_ScrollbarBg] = Rgb(theme.bg);
    c[ImGuiCol_CheckMark] = Accent(1.0f);
    c[ImGuiCol_SliderGrab] = Accent(0.8f);
    c[ImGuiCol_SliderGrabActive] = Accent(1.0f);
    c[ImGuiCol_Button] = Rgb(theme.frame);
    c[ImGuiCol_ButtonHovered] = Accent(0.55f);
    c[ImGuiCol_ButtonActive] = Accent(0.8f);
    c[ImGuiCol_Header] = Accent(0.35f);
    c[ImGuiCol_HeaderHovered] = Accent(0.25f);
    c[ImGuiCol_HeaderActive] = Accent(0.5f);
    c[ImGuiCol_Separator] = Rgb(theme.border);
    c[ImGuiCol_Tab] = Rgb(theme.panel);
    c[ImGuiCol_TabHovered] = Accent(0.55f);
    c[ImGuiCol_TabSelected] = Accent(0.4f);
    c[ImGuiCol_TabSelectedOverline] = Accent(1.0f);
    c[ImGuiCol_TabDimmed] = Rgb(theme.panel);
    c[ImGuiCol_TabDimmedSelected] = Accent(0.25f);
    c[ImGuiCol_TableHeaderBg] = Rgb(theme.panel);
    c[ImGuiCol_TableBorderStrong] = Rgb(theme.border);
    c[ImGuiCol_TableBorderLight] = Rgb(theme.border, 0.6f);
    c[ImGuiCol_TableRowBgAlt] = Rgb(theme.text, 0.03f);
    c[ImGuiCol_NavCursor] = Accent(1.0f);
    c[ImGuiCol_TextSelectedBg] = Accent(0.35f);
    c[ImGuiCol_ResizeGrip] = Accent(0.2f);
    c[ImGuiCol_TextLink] = Accent(1.0f);
}

ImU32 RowSelectedColour()
{
    return ImGui::GetColorU32(Accent(0.55f));
}

ImU32 RowHoveredColour()
{
    return ImGui::GetColorU32(Accent(0.16f));
}

ImVec4 IssueTextColour()
{
    return g_current->light ? ImVec4(0.78f, 0.12f, 0.12f, 1.0f) : ImVec4(1.0f, 0.43f, 0.43f, 1.0f);
}

ImVec4 AccentTextColour()
{
    return Accent(1.0f);
}

}
