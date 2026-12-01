#include "EditPanel.h"

#include "App.h"
#include "CellEdit.h"
#include "Fonts.h"
#include "Icons.h"
#include "Theme.h"
#include "TokenHelp.h"

#include <eterproto/TextRow.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace eterproto::gui {
namespace {

constexpr std::size_t kBuffer = 1024;

// Only one field is edited at a time, so one buffer holds its text between frames.
struct FieldState
{
    ImGuiID id = 0;
    char text[kBuffer] = {};
    ProtoTab* tab = nullptr;
    std::size_t row = 0;
    std::size_t column = 0;
    bool edited = false;
};

struct InvalidState
{
    ImGuiID id = 0;
    std::string text;
    std::string message;
};

FieldState g_field;
InvalidState g_invalid;
char g_scratch[kBuffer];

using Groups = std::vector<std::pair<std::string, std::vector<std::size_t>>>;

const Groups& GroupsOf(ProtoTab& tab)
{
    if (!tab.groups.empty())
        return tab.groups;
    Groups groups;
    for (const auto column : tab.columns)
    {
        // Country name columns sit in LOCALE_NAME's group.
        const auto& c = tab.proto->columns[column < tab.proto->columns.size() ? column : tab.proto->locale];
        const auto& name = c.group.empty() ? std::string("Other") : c.group;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& group) { return group.first == name; });
        if (it == groups.end())
            it = groups.insert(groups.end(), { name, {} });
        it->second.push_back(column);
    }
    // Catch-all groups go last.
    std::stable_partition(groups.begin(), groups.end(), [](const auto& group) { return group.first != "Misc" && group.first != "Other"; });
    tab.groups = std::move(groups);
    return tab.groups;
}

void Copy(char* target, const std::string& text)
{
    const auto length = std::min(text.size(), kBuffer - 1);
    std::memcpy(target, text.data(), length);
    target[length] = 0;
}

void Commit(App& app, ProtoTab& tab, std::size_t row, std::size_t column, ImGuiID id, const std::string& text)
{
    if (auto refused = WriteCellText(app, tab, row, column, text))
        g_invalid = { id, text, std::move(*refused) };
    else if (g_invalid.id == id)
        g_invalid = {};
}

void TextField(App& app, ProtoTab& tab, std::size_t row, std::size_t column)
{
    const auto label = "##" + app.ColumnName(tab, column);
    const auto id = ImGui::GetID(label.c_str());
    char* buffer = g_scratch;
    if (g_field.id == id)
        buffer = g_field.text;
    else if (g_invalid.id == id)
        Copy(g_scratch, g_invalid.text);
    else
        Copy(g_scratch, app.Display(tab, row, column));

    const auto invalid = g_invalid.id == id;
    if (invalid)
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb(CurrentTheme().issue, 0.22f));
    ImGui::SetNextItemWidth(-FLT_MIN);
    const auto edited = ImGui::InputText(label.c_str(), buffer, kBuffer);
    if (invalid)
    {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", g_invalid.message.c_str());
    }
    if (ImGui::IsItemActivated())
    {
        g_field.id = id;
        std::memcpy(g_field.text, buffer, kBuffer);
        g_field.tab = &tab;
        g_field.row = row;
        g_field.column = column;
        g_field.edited = false;
    }
    if (g_field.id == id)
        g_field.edited = g_field.edited || edited;
    if (ImGui::IsItemDeactivated())
    {
        if (ImGui::IsItemDeactivatedAfterEdit() || (g_field.id == id && g_field.edited))
            app.Guard([&] { Commit(app, tab, row, column, id, g_field.id == id ? g_field.text : buffer); });
        if (g_field.id == id)
            g_field = {};
    }
}

void EnumField(App& app, ProtoTab& tab, std::size_t row, std::size_t column)
{
    const auto& c = tab.proto->columns[column];
    auto& table = tab.Table();
    const auto* const unknown = table.UnknownAt(row, column);
    const auto value = table.At(row)[column].number;
    const auto preview = unknown ? unknown->front() + "  (not in the schema)" : app.Display(tab, row, column);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (unknown)
        ImGui::PushStyleColor(ImGuiCol_Text, IssueTextColour());   // red like the grid
    const auto open = ImGui::BeginCombo(("##" + c.Name()).c_str(), preview.c_str(), ImGuiComboFlags_HeightLarge);
    if (unknown)
        ImGui::PopStyleColor();
    if (!open)
        return;
    const auto set = [&](std::int64_t number) {
        auto next = table.At(row)[column];
        next.number = number;
        table.Set(row, column, std::move(next));
    };
    if (!c.style.none.empty() && ImGui::Selectable(c.style.none.c_str(), !unknown && IsNoneValue(*c.tokens, c.style, value)))
        set(NoneValue(c.style));
    for (std::size_t i = 0; i < c.tokens->Size(); ++i)
    {
        const auto number = static_cast<std::int64_t>(i) + c.style.base;
        if (ImGui::Selectable(c.tokens->Name(i).c_str(), !unknown && value == number))
            set(number);
    }
    ImGui::EndCombo();
    (void)app;
}

void SubTypeField(App& app, ProtoTab& tab, std::size_t row, std::size_t column)
{
    const auto& c = tab.proto->columns[column];
    auto& table = tab.Table();
    const auto* const group = c.parent == kNoColumn ? nullptr : c.subtypes->Group(table.At(row)[c.parent].number);
    if (!group)
    {
        TextField(app, tab, row, column);
        return;
    }
    const auto* const unknown = table.UnknownAt(row, column);
    const auto value = table.At(row)[column].number;
    const auto preview = unknown ? unknown->front() + "  (not in the schema)" : app.Display(tab, row, column);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (unknown)
        ImGui::PushStyleColor(ImGuiCol_Text, IssueTextColour());
    const auto open = ImGui::BeginCombo(("##" + c.Name()).c_str(), preview.c_str(), ImGuiComboFlags_HeightLarge);
    if (unknown)
        ImGui::PopStyleColor();
    if (!open)
        return;
    for (std::size_t i = 0; i < group->Size(); ++i)
    {
        if (ImGui::Selectable(group->Name(i).c_str(), !unknown && value == static_cast<std::int64_t>(i)))
        {
            auto next = table.At(row)[column];
            next.number = static_cast<std::int64_t>(i);
            table.Set(row, column, std::move(next));
        }
    }
    ImGui::EndCombo();
}

bool Chip(const char* label, bool on, bool unknownToken, bool& first, float right)
{
    const auto& style = ImGui::GetStyle();
    const auto width = ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2;
    // Wrap like words: stay on the line while the chip fits.
    if (!first && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right)
        ImGui::SameLine();
    first = false;
    // On: the accent's tint with its text colour, framed; off: quiet.
    const auto& t = CurrentTheme();
    ImGui::PushStyleColor(ImGuiCol_Button, on && !unknownToken ? Rgb(t.accent, 0.2f) : Rgb(t.raised));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Rgb(t.accent, on ? 0.3f : 0.14f));
    ImGui::PushStyleColor(ImGuiCol_Text, unknownToken ? Rgb(t.text) : on ? Rgb(t.accentText) : Rgb(t.muted));
    ImGui::PushStyleColor(ImGuiCol_Border, Rgb(t.accent, 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, on && !unknownToken ? 1.0f : 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
    const auto pressed = ImGui::Button(label);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
    if (unknownToken)
    {
        const auto min = ImGui::GetItemRectMin();
        const auto max = ImGui::GetItemRectMax();
        auto* const draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(min, max, true);
        for (auto x = min.x - (max.y - min.y); x < max.x; x += 6.0f)
            draw->AddLine({ x, max.y }, { x + (max.y - min.y), min.y }, Col(CurrentTheme().muted, 0.3f));
        draw->PopClipRect();
    }
    return pressed;
}

void FlagsField(ProtoTab& tab, std::size_t row, std::size_t column)
{
    const auto& c = tab.proto->columns[column];
    auto& table = tab.Table();
    const auto bits = static_cast<std::uint64_t>(table.At(row)[column].number);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 5, 1 });
    const auto right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    auto first = true;
    for (std::size_t i = 0; i < c.tokens->Size() && i < 64; ++i)
    {
        const auto bit = std::uint64_t{ 1 } << i;
        if (Chip((c.tokens->Name(i) + "##" + c.Name()).c_str(), (bits & bit) != 0, false, first, right))
        {
            auto next = table.At(row)[column];
            next.number = static_cast<std::int64_t>(bits ^ bit);
            table.Set(row, column, std::move(next));
        }
        if (ImGui::IsItemHovered())
            if (const auto help = app::TokenHelp(c, c.tokens->Name(i)); !help.empty())
                ImGui::SetTooltip("%.*s", static_cast<int>(help.size()), help.data());
    }
    if (const auto* const unknown = table.UnknownAt(row, column))
    {
        const auto names = *unknown;
        for (const auto& name : names)
        {
            if (Chip((name + "  x##unknown" + c.Name()).c_str(), true, true, first, right))
            {
                auto rest = names;
                rest.erase(std::find(rest.begin(), rest.end(), name));
                table.SetUnknown(row, column, std::move(rest));
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s is not defined in the schema; it is kept on save. Click to remove it.", name.c_str());
        }
    }
    ImGui::PopStyleVar();
}

}

void FlushEditPanel(App& app)
{
    // A field whose widget is gone (row changed, tab switched, save shortcut) still commits what was typed.
    if (g_field.id == 0 || ImGui::GetActiveID() == g_field.id)
        return;
    const auto field = g_field;
    g_field = {};
    if (field.edited && field.tab && field.row < field.tab->Table().Size() && !field.tab->Table().Deleted(field.row))
        app.Guard([&] { Commit(app, *field.tab, field.row, field.column, field.id, field.text); });
}

bool EditPanelEditing()
{
    return g_field.id != 0;
}

void ResetEditPanel()
{
    g_field = {};
    g_invalid = {};
}

namespace {

// The X at the top right that hides the panel (View > Edit panel or Ctrl+E brings it back).
void CloseButton(App& app)
{
    const auto size = ImGui::GetFrameHeight();
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - size));
    ImGui::PushStyleColor(ImGuiCol_Button, Rgb(CurrentTheme().raised, 0.0f));
    if (IconButton("##closepanel", "", Icon::Cross))
        app.ShowEditPanel(false);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Hide the edit panel (View > Edit panel or Ctrl+E brings it back)");
}

}

void DrawEditPanel(App& app, ProtoTab& tab)
{
    FlushEditPanel(app);
    auto& table = tab.Table();
    const auto& proto = *tab.proto;
    const auto row = tab.current;
    if (row == kNoColumn || row >= table.Size() || table.Deleted(row))
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Click a row to edit it.");
        CloseButton(app);
        if (proto.key != kNoColumn && ImGui::Button("New row"))
            app.Guard([&] { app.NewRow(tab); });
        return;
    }

    const auto& t = CurrentTheme();
    auto* const draw = ImGui::GetWindowDrawList();
    auto* const label = SmallFont();
    // First line: the vnum as a badge, the type as a pill, new or edited.
    {
        const auto badge = proto.key != kNoColumn ? "#" + table.FormatCell(row, proto.key) : "row " + std::to_string(row + 1);
        auto* const mono = MonoFont();
        const auto at = ImGui::GetCursorScreenPos();
        const auto line = ImGui::GetFrameHeight();
        auto x = at.x;
        const auto pill = [&](const std::string& text, ImFont* font, unsigned fill, float fillAlpha, unsigned ink, float rounding) {
            const auto size = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, text.c_str());
            const ImVec2 min{ x, at.y + (line - size.y) * 0.5f - 3 };
            const ImVec2 max{ x + size.x + 14, min.y + size.y + 6 };
            draw->AddRectFilled(min, max, Col(fill, fillAlpha), rounding);
            draw->AddText(font, font->FontSize, { min.x + 7, min.y + 3 }, Col(ink), text.c_str());
            x = max.x + 8;
        };
        pill(badge, mono, t.raised, 1.0f, t.muted, 5.0f);
        for (std::size_t column = 0; column < proto.columns.size(); ++column)
        {
            const auto& c = proto.columns[column];
            if (c.kind != Kind::Enum || (c.Name() != "ITEM_TYPE" && c.Name() != "TYPE"))
                continue;
            const auto type = app.Display(tab, row, column);
            unsigned colour = t.muted;
            switch (app::TypeChip(type))
            {
            case app::ChipKind::Weapon:
            case app::ChipKind::Monster:
                colour = t.c1;
                break;
            case app::ChipKind::Armor:
            case app::ChipKind::Npc:
                colour = t.c2;
                break;
            case app::ChipKind::Use:
                colour = t.accentText;
                break;
            case app::ChipKind::Material:
            case app::ChipKind::Stone:
                colour = t.c3;
                break;
            case app::ChipKind::None:
                break;
            }
            if (FontHasGlyphs(label, type))
                pill(type, label, colour, 0.14f, colour, line);
            break;
        }
        auto edited = false;
        for (std::size_t column = 0; column < proto.columns.size() && !edited; ++column)
            edited = table.Dirty(row, column);
        if (table.Added(row) || edited)
        {
            const auto* const state = table.Added(row) ? "new" : "edited";
            const auto colour = table.Added(row) ? t.ok : t.warn;
            draw->AddCircleFilled({ x + 3, at.y + line * 0.5f }, 3.0f, Col(colour));
            draw->AddText(label, label->FontSize, { x + 10, at.y + (line - label->FontSize) * 0.5f }, Col(colour), state);
        }
        ImGui::Dummy({ 0, line });
    }
    const auto buttons = ImGui::CalcTextSize("Duplicate").x + ImGui::CalcTextSize("New").x + ImGui::CalcTextSize("Delete").x + ImGui::GetStyle().FramePadding.x * 6 + ImGui::GetStyle().ItemSpacing.x * 3
        + ImGui::GetFrameHeight();
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - buttons));
    if (ImGui::Button("Duplicate"))
        app.Guard([&] { app.DuplicateRow(tab); });
    ImGui::SameLine();
    if (ImGui::Button("New") && proto.key != kNoColumn)
        app.Guard([&] { app.NewRow(tab); });
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, Rgb(t.issue, 0.16f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Rgb(t.issue, 0.3f));
    ImGui::PushStyleColor(ImGuiCol_Text, Rgb(t.issue));
    if (ImGui::Button("Delete"))
        app.Guard([&] {
            const auto at = std::find(tab.view.begin(), tab.view.end(), row);
            const auto next = at == tab.view.end() || at + 1 == tab.view.end() ? kNoColumn : *(at + 1);
            table.Delete(row);
            tab.current = next;
            if (next != kNoColumn)
                tab.selected.assign(tab.selected.size(), 0), tab.selected[next] = 1;
        });
    ImGui::PopStyleColor(3);
    CloseButton(app);
    // The name big, the Korean name under it.
    {
        const auto name = proto.locale != kNoColumn ? app.Display(tab, row, proto.locale) : std::string();
        auto* const title = TitleFont();
        const auto size = ImGui::GetFontSize() * 1.375f;
        if (!name.empty())
        {
            const auto at = ImGui::GetCursorScreenPos();
            if (title && FontHasGlyphs(title, name))
            {
                draw->AddText(title, size, at, Col(t.text), name.c_str());
                ImGui::Dummy({ 0, size });
            }
            else
                ImGui::TextUnformatted(name.c_str());
        }
        std::size_t korean = kNoColumn;
        for (std::size_t column = 0; column < proto.columns.size(); ++column)
            if (proto.columns[column].kind == Kind::Text && column != proto.locale && proto.columns[column].Name().find("NAME") != std::string::npos)
            {
                korean = column;
                break;
            }
        if (korean != kNoColumn)
            ImGui::TextDisabled("%s", app.Display(tab, row, korean).c_str());
    }
    ImGui::Separator();

    ImGui::BeginChild("fields");
    ImGui::PushID(static_cast<int>(row));
    for (const auto& [group, columns] : GroupsOf(tab))
    {
        // Group titles quiet: the fields are the content.
        ImGui::PushStyleColor(ImGuiCol_Header, Rgb(t.raised));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Rgb(t.accent, 0.14f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, Rgb(t.accent, 0.22f));
        ImGui::PushStyleColor(ImGuiCol_Text, Rgb(t.text2));
        if (BoldFont())
            ImGui::PushFont(BoldFont());
        const auto open = ImGui::CollapsingHeader(group.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
        if (BoldFont())
            ImGui::PopFont();
        ImGui::PopStyleColor(4);
        if (!open)
            continue;
        if (!ImGui::BeginTable(group.c_str(), 2, ImGuiTableFlags_SizingStretchProp))
            continue;
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 9.5f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        for (const auto column : columns)
        {
            const auto& c = app.ColumnOf(tab, column);
            const auto name = app.ColumnName(tab, column);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            const auto issue = tab.cellIssues.find({ row, column });
            if (issue != tab.cellIssues.end())
                ImGui::TextColored(Rgb(t.issue), "%s", name.c_str());
            else if (table.Dirty(row, column) && !table.Added(row))
                ImGui::TextColored(Rgb(t.warn), "%s", name.c_str());
            else
                ImGui::TextDisabled("%s", name.c_str());
            if (issue != tab.cellIssues.end() && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", issue->second.c_str());
            ImGui::TableSetColumnIndex(1);
            switch (c.kind)
            {
            case Kind::Enum:
                EnumField(app, tab, row, column);
                break;
            case Kind::SubType:
                SubTypeField(app, tab, row, column);
                break;
            case Kind::Flags:
                FlagsField(tab, row, column);
                break;
            default:
                TextField(app, tab, row, column);
                if (column >= proto.columns.size())
                {
                    // A country name: greyed text is the fallback; an own name can go back to it.
                    if (app.IsFallback(tab, row, column))
                        ImGui::TextDisabled("(fallback: root name, else Korean)");
                    else if (ImGui::SmallButton(("Use fallback##" + name).c_str()))
                        app.Guard([&] { tab.source->ClearName(row, column); });
                }
                break;
            }
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
    ImGui::EndChild();
}

}
