#include "HighlightInput.h"

#include "Highlight.h"
#include "Statement.h"
#include "Theme.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace eterproto::gui {
namespace {

bool SameNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto x = a[i] >= 'a' && a[i] <= 'z' ? a[i] - 'a' + 'A' : a[i];
        const auto y = b[i] >= 'a' && b[i] <= 'z' ? b[i] - 'a' + 'A' : b[i];
        if (x != y)
            return false;
    }
    return true;
}

}

std::function<bool(std::string_view)> ColumnMatcher(const Proto& proto)
{
    const auto level = app::HasItemLevel(proto);
    return [&proto, level](std::string_view name) {
        if (level && SameNoCase(name, "LEVEL"))
            return true;
        for (const auto& column : proto.columns)
            if (SameNoCase(name, column.Name()) || SameNoCase(name, column.field))
                return true;
        return false;
    };
}

ImU32 HighlightColour(int kind)
{
    const auto& t = CurrentTheme();
    switch (static_cast<app::HighlightKind>(kind))
    {
    case app::HighlightKind::Keyword:
        return Col(t.gold);
    case app::HighlightKind::Column:
        return Col(t.accentText);
    case app::HighlightKind::Value:
        return Col(t.text);
    case app::HighlightKind::Number:
        return Col(t.c2);
    case app::HighlightKind::String:
        return Col(t.c3);
    case app::HighlightKind::Operator:
        return Col(t.muted);
    case app::HighlightKind::Error:
        return Col(t.issue);
    }
    return Col(t.text);
}

bool HighlightedInput(const char* id, const char* hint, char* buffer, std::size_t size, const std::function<bool(std::string_view)>& isColumn,
    ImGuiInputTextFlags flags)
{
    // The hint is drawn in TextDisabled, so only typed text goes transparent.
    const auto typed = buffer[0] != 0;
    if (typed)
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 0));
    const auto changed = ImGui::InputTextWithHint(id, hint, buffer, size, flags);
    if (typed)
        ImGui::PopStyleColor();

    const auto itemId = ImGui::GetItemID();
    const auto* const state = ImGui::GetActiveID() == itemId ? ImGui::GetInputTextState(itemId) : nullptr;
    const char* const text = state ? state->TextA.Data : buffer;
    const std::size_t length = state ? static_cast<std::size_t>(state->TextLen) : std::strlen(buffer);
    if (length == 0 && !state)
        return changed;

    const auto& style = ImGui::GetStyle();
    auto* const font = ImGui::GetFont();
    const auto fontSize = ImGui::GetFontSize();
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 origin{ min.x + style.FramePadding.x - (state ? state->Scroll.x : 0.0f), min.y + style.FramePadding.y };
    const auto widthTo = [&](std::size_t offset) { return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text, text + offset).x; };
    auto* const draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({ min.x + style.FramePadding.x * 0.5f, min.y }, { max.x - style.FramePadding.x * 0.5f, max.y }, true);
    for (const auto& span : app::HighlightStatement({ text, length }, isColumn))
        draw->AddText(font, fontSize, { origin.x + widthTo(span.begin), origin.y }, HighlightColour(static_cast<int>(span.kind)), text + span.begin,
            text + span.end);
    // ImGui's own cursor went transparent with the text: draw it, blinking like ImGui's.
    if (state)
    {
        const auto blink = !ImGui::GetIO().ConfigInputTextCursorBlink || state->CursorAnim <= 0.0f || std::fmod(state->CursorAnim, 1.20f) <= 0.80f;
        const auto cursor = static_cast<std::size_t>(std::clamp(state->GetCursorPos(), 0, state->TextLen));
        if (blink)
        {
            const auto x = std::floor(origin.x + widthTo(cursor)) + 0.5f;
            draw->AddLine({ x, origin.y - 0.5f }, { x, origin.y + fontSize - 1.5f }, Col(CurrentTheme().text), 1.0f);
        }
    }
    draw->PopClipRect();
    return changed;
}

}
