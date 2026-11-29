#include "Icons.h"

#include "Theme.h"

#include <imgui.h>

#include <cmath>

namespace eterproto::gui {

bool IconButton(const char* id, const char* label, Icon icon, bool active)
{
    const auto& style = ImGui::GetStyle();
    const auto em = ImGui::GetFontSize();
    const auto side = std::floor(em * 0.8f);
    const auto gap = style.ItemInnerSpacing.x;
    const auto hasLabel = label && *label;
    const ImVec2 size = hasLabel ? ImVec2{ style.FramePadding.x * 2 + side + gap + ImGui::CalcTextSize(label).x, ImGui::GetFrameHeight() }
                                 : ImVec2{ ImGui::GetFrameHeight(), ImGui::GetFrameHeight() };
    if (active)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const auto pressed = ImGui::Button(id, size);
    if (active)
        ImGui::PopStyleColor();

    auto* const draw = ImGui::GetWindowDrawList();
    const auto min = ImGui::GetItemRectMin();
    const ImVec2 at{ hasLabel ? min.x + style.FramePadding.x : min.x + std::floor((size.x - side) / 2), min.y + std::floor((size.y - side) / 2) };
    const auto text = ImGui::GetColorU32(ImGuiCol_Text);
    const auto point = [&](float x, float y) { return ImVec2(at.x + x * side, at.y + y * side); };
    const auto thick = std::max(1.4f, side * 0.13f);
    switch (icon)
    {
    case Icon::Filter:
    {
        // A funnel.
        const ImVec2 funnel[] = { point(0, 0.05f), point(1, 0.05f), point(0.62f, 0.5f), point(0.62f, 1), point(0.38f, 0.82f), point(0.38f, 0.5f) };
        draw->AddPolyline(funnel, IM_ARRAYSIZE(funnel), text, ImDrawFlags_Closed, 1.2f);
        break;
    }
    case Icon::Sort:
    {
        // A down arrow beside bars getting shorter.
        const auto arrow = ImGui::GetColorU32(AccentTextColour());
        draw->AddLine(point(0.2f, 0), point(0.2f, 0.9f), arrow, 1.4f);
        draw->AddTriangleFilled(point(0, 0.65f), point(0.4f, 0.65f), point(0.2f, 1), arrow);
        draw->AddLine(point(0.5f, 0.15f), point(1, 0.15f), text, 1.4f);
        draw->AddLine(point(0.5f, 0.5f), point(0.85f, 0.5f), text, 1.4f);
        draw->AddLine(point(0.5f, 0.85f), point(0.7f, 0.85f), text, 1.4f);
        break;
    }
    case Icon::Plus:
        draw->AddLine(point(0.1f, 0.5f), point(0.9f, 0.5f), text, thick);
        draw->AddLine(point(0.5f, 0.1f), point(0.5f, 0.9f), text, thick);
        break;
    case Icon::Cross:
        draw->AddLine(point(0.2f, 0.2f), point(0.8f, 0.8f), text, thick);
        draw->AddLine(point(0.2f, 0.8f), point(0.8f, 0.2f), text, thick);
        break;
    case Icon::Check:
    {
        const ImVec2 check[] = { point(0.05f, 0.5f), point(0.38f, 0.82f), point(0.95f, 0.18f) };
        draw->AddPolyline(check, 3, text, ImDrawFlags_None, thick);
        break;
    }
    }
    if (hasLabel)
        draw->AddText({ at.x + side + gap, min.y + style.FramePadding.y }, text, label);
    return pressed;
}

}
