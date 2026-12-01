#include "Icons.h"

#include "IconCodes.h"

#include <imgui.h>

#include <array>
#include <cmath>

namespace eterproto::gui {
namespace {

// Lucide's codepoints sit in the Private Use Area: three UTF-8 bytes each.
struct Glyph
{
    char bytes[4];
};

constexpr Glyph Encode(char32_t c)
{
    return { { static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F)), 0 } };
}

namespace ic = icon_codes;
constexpr std::array kGlyphs{ Encode(ic::kFilter), Encode(ic::kSort), Encode(ic::kPlus), Encode(ic::kCross), Encode(ic::kCheck),
    Encode(ic::kFolder), Encode(ic::kFolderOpen), Encode(ic::kFile), Encode(ic::kFilePlus), Encode(ic::kGlobe), Encode(ic::kBox),
    Encode(ic::kPackage), Encode(ic::kSave), Encode(ic::kSearch), Encode(ic::kChevronDown), Encode(ic::kInfo), Encode(ic::kTrash),
    Encode(ic::kClock), Encode(ic::kMinus), Encode(ic::kReload), Encode(ic::kUndo), Encode(ic::kRedo), Encode(ic::kFilterX) };
static_assert(kGlyphs.size() == static_cast<std::size_t>(Icon::FilterX) + 1);

}

const char* IconGlyph(Icon icon)
{
    return kGlyphs[static_cast<std::size_t>(icon)].bytes;
}

bool IconButton(const char* id, const char* label, Icon icon, bool active)
{
    const auto& style = ImGui::GetStyle();
    const auto* const glyph = IconGlyph(icon);
    const auto glyphWidth = ImGui::CalcTextSize(glyph).x;
    const auto gap = style.ItemInnerSpacing.x;
    const auto hasLabel = label && *label;
    const ImVec2 size = hasLabel ? ImVec2{ style.FramePadding.x * 2 + glyphWidth + gap + ImGui::CalcTextSize(label).x, ImGui::GetFrameHeight() }
                                 : ImVec2{ ImGui::GetFrameHeight(), ImGui::GetFrameHeight() };
    if (active)
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const auto pressed = ImGui::Button(id, size);
    if (active)
        ImGui::PopStyleColor();

    auto* const draw = ImGui::GetWindowDrawList();
    const auto min = ImGui::GetItemRectMin();
    const auto text = ImGui::GetColorU32(ImGuiCol_Text);
    const auto x = hasLabel ? min.x + style.FramePadding.x : min.x + std::floor((size.x - glyphWidth) / 2);
    const auto y = min.y + style.FramePadding.y;
    draw->AddText({ x, y }, text, glyph);
    if (hasLabel)
        draw->AddText({ x + glyphWidth + gap, y }, text, label);
    return pressed;
}

}
