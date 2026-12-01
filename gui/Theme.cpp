#include "Theme.h"

#include <windows.h>

namespace eterproto::gui {
namespace {

const Theme* g_current = &app::Palettes()[0];

ImVec4 Accent(float alpha)
{
    return Rgb(g_current->accent, alpha);
}

// ImGui's own dark, as before 2.5: only the hint and the scrollbar change.
void ApplyClassic(const Theme& theme)
{
    auto* const c = ImGui::GetStyle().Colors;
    ImGui::StyleColorsDark(&ImGui::GetStyle());
    c[ImGuiCol_TextDisabled] = Rgb(theme.muted);
    c[ImGuiCol_ScrollbarGrab] = Rgb(theme.muted, 0.8f);
    c[ImGuiCol_ScrollbarGrabHovered] = Rgb(theme.text, 0.65f);
    c[ImGuiCol_ScrollbarGrabActive] = Accent(0.9f);
}

}

bool SystemPrefersLight()
{
    DWORD light = 0;
    DWORD size = sizeof light;
    const auto status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
        RRF_RT_REG_DWORD, nullptr, &light, &size);
    return status == ERROR_SUCCESS && light != 0;
}

ImVec4 Rgb(unsigned rgb, float alpha)
{
    return ImVec4(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha);
}

ImU32 Col(unsigned rgb, float alpha)
{
    return ImGui::GetColorU32(Rgb(rgb, alpha));
}

std::span<const Theme> Themes()
{
    return app::Palettes();
}

const Theme& FindTheme(std::string_view id)
{
    return app::FindPalette(id);
}

const Theme& CurrentTheme()
{
    return *g_current;
}

void ApplyTheme(const Theme& theme)
{
    g_current = &theme;
    if (std::string_view(theme.id) == "classic")
    {
        ApplyClassic(theme);
        return;
    }
    auto& style = ImGui::GetStyle();
    if (theme.light)
        ImGui::StyleColorsLight(&style);
    else
        ImGui::StyleColorsDark(&style);
    auto* const c = style.Colors;
    c[ImGuiCol_Text] = Rgb(theme.text);
    c[ImGuiCol_TextDisabled] = Rgb(theme.muted);
    c[ImGuiCol_WindowBg] = Rgb(theme.bg);
    c[ImGuiCol_ChildBg] = Rgb(theme.bg, 0.0f);
    c[ImGuiCol_PopupBg] = Rgb(theme.panel, 0.98f);
    c[ImGuiCol_Border] = Rgb(theme.line);
    c[ImGuiCol_BorderShadow] = Rgb(0, 0.0f);
    c[ImGuiCol_FrameBg] = Rgb(theme.field);
    c[ImGuiCol_FrameBgHovered] = Rgb(theme.raised);
    c[ImGuiCol_FrameBgActive] = Rgb(theme.raised);
    c[ImGuiCol_TitleBg] = Rgb(theme.chrome);
    c[ImGuiCol_TitleBgActive] = Rgb(theme.chrome);
    c[ImGuiCol_MenuBarBg] = Rgb(theme.chrome);
    c[ImGuiCol_ScrollbarBg] = Rgb(theme.bg, 0.0f);
    // A scrollbar seen at a glance: the hint grey at rest, brighter under the mouse, the accent while dragged.
    c[ImGuiCol_ScrollbarGrab] = Rgb(theme.muted, 0.55f);
    c[ImGuiCol_ScrollbarGrabHovered] = Rgb(theme.muted, 0.9f);
    c[ImGuiCol_ScrollbarGrabActive] = Accent(0.9f);
    c[ImGuiCol_CheckMark] = Accent(1.0f);
    c[ImGuiCol_SliderGrab] = Accent(0.8f);
    c[ImGuiCol_SliderGrabActive] = Accent(1.0f);
    c[ImGuiCol_Button] = Rgb(theme.raised);
    c[ImGuiCol_ButtonHovered] = Accent(0.24f);
    c[ImGuiCol_ButtonActive] = Accent(0.4f);
    c[ImGuiCol_Header] = Accent(0.22f);
    c[ImGuiCol_HeaderHovered] = Accent(0.14f);
    c[ImGuiCol_HeaderActive] = Accent(0.32f);
    c[ImGuiCol_Separator] = Rgb(theme.line);
    c[ImGuiCol_SeparatorHovered] = Accent(0.6f);
    c[ImGuiCol_SeparatorActive] = Accent(1.0f);
    c[ImGuiCol_ResizeGrip] = Accent(0.2f);
    c[ImGuiCol_ResizeGripHovered] = Accent(0.5f);
    c[ImGuiCol_ResizeGripActive] = Accent(0.8f);
    c[ImGuiCol_Tab] = Rgb(theme.raised);
    c[ImGuiCol_TabHovered] = Accent(0.24f);
    c[ImGuiCol_TabSelected] = Rgb(theme.panel);
    c[ImGuiCol_TabSelectedOverline] = Accent(1.0f);
    c[ImGuiCol_TabDimmed] = Rgb(theme.raised);
    c[ImGuiCol_TabDimmedSelected] = Rgb(theme.panel);
    c[ImGuiCol_TableHeaderBg] = Rgb(theme.head);
    c[ImGuiCol_TableBorderStrong] = Rgb(theme.line);
    c[ImGuiCol_TableBorderLight] = Rgb(theme.line, 0.6f);
    c[ImGuiCol_TableRowBg] = Rgb(theme.panel, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = Rgb(theme.rowAlt);
    c[ImGuiCol_TextLink] = Rgb(theme.accentText);
    c[ImGuiCol_TextSelectedBg] = Accent(0.35f);
    c[ImGuiCol_DragDropTarget] = Accent(1.0f);
    c[ImGuiCol_NavCursor] = Accent(1.0f);
    c[ImGuiCol_ModalWindowDimBg] = Rgb(0, theme.light ? 0.25f : 0.55f);
}

void ApplyStyleSizes()
{
    auto& style = ImGui::GetStyle();
    style.FrameRounding = 6.0f;
    style.ChildRounding = 8.0f;
    style.PopupRounding = 8.0f;
    style.GrabRounding = 6.0f;
    style.TabRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.WindowRounding = 8.0f;
    style.FramePadding = { 8.0f, 4.0f };
    style.ItemSpacing = { 8.0f, 6.0f };
    style.ItemInnerSpacing = { 6.0f, 4.0f };
    style.CellPadding = { 6.0f, 3.0f };
}

ImU32 RowSelectedColour()
{
    return Col(g_current->sel);
}

ImU32 RowHoveredColour()
{
    return ImGui::GetColorU32(Accent(0.10f));
}

ImVec4 IssueTextColour()
{
    return Rgb(g_current->issue);
}

ImVec4 AccentTextColour()
{
    return Rgb(g_current->accentText);
}

}
