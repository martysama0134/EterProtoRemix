#include "GridView.h"

#include "App.h"
#include "CellEdit.h"
#include "Flags.h"
#include "Fonts.h"
#include "HighlightInput.h"
#include "Icons.h"
#include "Statement.h"
#include "Theme.h"
#include "TokenHelp.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace eterproto::gui {
namespace {

// Cell tints in the theme's colours: edited, added, a country name taken from the root names or the Korean name.
ImU32 DirtyTint()
{
    return Col(CurrentTheme().warn, 0.2f);
}

ImU32 AddedTint()
{
    return Col(CurrentTheme().ok, 0.18f);
}

ImU32 MissingTint()
{
    return Col(CurrentTheme().issue, 0.12f);
}

// Enum, subtype and flags columns: the current cell gets a list arrow at its right end.
bool HasList(const ProtoTab& tab, std::size_t column)
{
    if (column >= tab.proto->columns.size())
        return false;
    const auto kind = tab.proto->columns[column].kind;
    return kind == Kind::Enum || kind == Kind::SubType || kind == Kind::Flags;
}

// What a flag does, on hover of its line in a list.
void TokenTip(const ProtoTab& tab, std::size_t column, const std::string& token)
{
    if (!ImGui::IsItemHovered() || column >= tab.proto->columns.size())
        return;
    const auto help = app::TokenHelp(tab.proto->columns[column], token);
    if (!help.empty())
        ImGui::SetTooltip("%.*s", static_cast<int>(help.size()), help.data());
}

// Table columns (table id, index) already widened for the arrow this session.
std::set<std::pair<ImGuiID, int>> g_fitted;

void Hatch(ImVec2 min, ImVec2 max)
{
    auto* const draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(min, max, true);
    const auto height = max.y - min.y;
    for (auto x = min.x - height; x < max.x; x += 6.0f)
        draw->AddLine({ x, max.y }, { x + height, min.y }, Col(CurrentTheme().muted, 0.25f));
    draw->PopClipRect();
}

// Rows of [on] [column] [ASC/DESC] [up] [down] [x], the last one with [+] and Apply: edits sortDraft, Apply hands it
// to the grid's headers.
void DrawSortPanel(ProtoTab& tab)
{
    const auto em = ImGui::GetFontSize();
    auto& keys = tab.sortDraft;
    std::size_t remove = keys.size();
    std::size_t up = keys.size();
    auto add = false;
    auto apply = false;
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        auto& key = keys[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::Checkbox("##on", &key.on);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled(i == 0 ? "ORDER BY" : "THEN BY");
        ImGui::SameLine(6 * em);
        ColumnCombo("##column", tab, key.column, 13 * em);
        ImGui::SameLine();
        if (ImGui::Button(key.descending ? "DESC" : "ASC", { 3.5f * em, 0 }))
            key.descending = !key.descending;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Click to switch ascending / descending");
        ImGui::SameLine();
        if (ImGui::ArrowButton("##up", ImGuiDir_Up) && i > 0)
            up = i;
        ImGui::SameLine();
        if (ImGui::ArrowButton("##down", ImGuiDir_Down) && i + 1 < keys.size())
            up = i + 1;
        ImGui::SameLine();
        if (IconButton("##remove", "", Icon::Cross))
            remove = i;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Remove this column from the sort");
        if (i + 1 == keys.size())
        {
            ImGui::SameLine();
            if (IconButton("##add", "", Icon::Plus))
                add = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Sort by one more column: it orders the rows that are equal on the ones above");
            ImGui::SameLine();
            if (IconButton("##apply", "Apply", Icon::Check))
                apply = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Sort the grid: the first column sorts first; the next ones order rows that are equal on it");
        }
        ImGui::PopID();
    }
    if (up < keys.size())
        std::swap(keys[up - 1], keys[up]);
    if (remove < keys.size())
        keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(remove));
    if (add || keys.empty())
        keys.push_back({ tab.cell < tab.proto->columns.size() ? tab.cell : tab.columns.front(), false, true });
    if (apply)
    {
        tab.sortPending = true;
        tab.sortOpen = false;
    }
}

// The Where line from the builder or a cell's Filter menu; a condition longer than the line holds is not cut short.
void SetWhere(ProtoTab& tab, const std::string& where)
{
    if (where.size() >= sizeof tab.where)
        return;
    std::memcpy(tab.where, where.c_str(), where.size() + 1);
    tab.filterDirty = true;
}

void Click(ProtoTab& tab, std::size_t row)
{
    const auto& io = ImGui::GetIO();
    if (io.KeyCtrl)
        tab.selected[row] = tab.selected[row] ? 0 : 1;
    else if (io.KeyShift && tab.anchor != kNoColumn)
    {
        const auto from = std::find(tab.view.begin(), tab.view.end(), tab.anchor);
        const auto to = std::find(tab.view.begin(), tab.view.end(), row);
        if (from != tab.view.end() && to != tab.view.end())
        {
            std::fill(tab.selected.begin(), tab.selected.end(), 0);
            for (auto it = std::min(from, to); it <= std::max(from, to); ++it)
                tab.selected[*it] = 1;
        }
    }
    else
    {
        std::fill(tab.selected.begin(), tab.selected.end(), 0);
        tab.selected[row] = 1;
    }
    if (!io.KeyShift)
        tab.anchor = row;
    tab.current = row;
}

}

void DrawFilterBar(App& app, ProtoTab& tab)
{
    const auto& proto = *tab.proto;
    auto changed = false;
    const auto field = [&](const char* label, const char* id, char* buffer, std::size_t size, float width, const char* hint) {
        if (label)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", label);
            ImGui::SameLine();
        }
        ImGui::SetNextItemWidth(width);
        changed |= ImGui::InputTextWithHint(id, hint, buffer, size);
        ImGui::SameLine();
    };
    const auto em = ImGui::GetFontSize();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F) || app.focusSearch)
    {
        ImGui::SetKeyboardFocusHere();
        app.focusSearch = false;
    }
    static const std::string searchHint = std::string(IconGlyph(Icon::Search)) + "  vnum, 100-200 or name";
    field("Search", "##search", tab.search, sizeof tab.search, 16 * em, searchHint.c_str());
    field(proto.key != kNoColumn ? proto.columns[proto.key].Name().c_str() : "Key", "##vfrom", tab.vnumFrom, sizeof tab.vnumFrom, 5 * em, "from");
    field(nullptr, "##vto", tab.vnumTo, sizeof tab.vnumTo, 5 * em, "to");
    // Items have no LEVEL column; their level is the limit whose type is LEVEL.
    if (std::any_of(proto.columns.begin(), proto.columns.end(), [](const Column& column) { return column.label == "LEVEL"; }) || app::HasItemLevel(proto))
    {
        field("Level", "##lfrom", tab.levelFrom, sizeof tab.levelFrom, 3.5f * em, "from");
        field(nullptr, "##lto", tab.levelTo, sizeof tab.levelTo, 3.5f * em, "to");
    }
    for (auto& [column, index] : tab.enumFilters)
    {
        const auto& c = proto.columns[column];
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", c.Name().c_str());
        ImGui::SameLine();
        ImGui::SetNextItemWidth(9 * em);
        const auto preview = index < 0 ? std::string("(all)") : c.tokens->Name(static_cast<std::size_t>(index));
        if (ImGui::BeginCombo(("##enum" + c.Name()).c_str(), preview.c_str()))
        {
            if (ImGui::Selectable("(all)", index < 0))
            {
                index = -1;
                changed = true;
            }
            for (std::size_t i = 0; i < c.tokens->Size(); ++i)
                if (ImGui::Selectable(c.tokens->Name(i).c_str(), index == static_cast<int>(i)))
                {
                    index = static_cast<int>(i);
                    changed = true;
                }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
    }
    if (ImGui::Checkbox("changed only", &tab.changedOnly))
        tab.viewVersion = kNever;
    if (!app.Countries().empty())
    {
        ImGui::SameLine();
        if (ImGui::Checkbox("missing names", &tab.missingOnly))
            tab.viewVersion = kNever;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Only rows whose shown country name comes from the root names or the Korean name.");
    }
    ImGui::SameLine();
    auto korean = app.KoreanNames();
    if (ImGui::Checkbox("KR", &korean))
        app.UseKoreanNames(korean);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("NAME (ITEM_NAME(K) in the item txt) read and written as Korean, code page 949.\n"
                          "Untick when this server keeps other text there: NAME then uses LOCALE_NAME's code page.");
    if (changed)
        tab.filterDirty = true;

    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Where");
    ImGui::SameLine();
    const auto counts = std::to_string(tab.view.size()) + " / " + std::to_string(tab.Table().LiveCount()) + " rows";
    const auto right = ImGui::CalcTextSize(counts.c_str()).x + ImGui::CalcTextSize("Clear").x + ImGui::CalcTextSize("Filter").x + ImGui::CalcTextSize("Sort").x + 10 * em;
    ImGui::SetNextItemWidth(-right);
    const auto bad = !tab.filterError.empty();
    // A condition in force: the line is framed in the accent (in the issue colour when it doesn't parse).
    const auto framed = bad || tab.where[0] != 0;
    if (framed)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Border, bad ? IssueTextColour() : Rgb(CurrentTheme().accent, 0.6f));
    }
    if (bad)
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb(CurrentTheme().issue, 0.18f));
    if (HighlightedInput("##where", "condition like the statement's WHERE, e.g. LEVEL >= 20 AND AI_FLAG HAS AGGR", tab.where, sizeof tab.where,
            ColumnMatcher(*tab.proto)))
        tab.filterDirty = true;
    if (framed)
    {
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }
    if (bad)
    {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tab.filterError.c_str());
    }
    ImGui::SameLine();
    // Neutral like Sort and Clear; tinted with the accent while it is in use (builder open, a condition in force), so
    // it says the grid is filtered.
    const auto inUse = tab.builder.open || tab.where[0] != 0;
    if (inUse)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, Rgb(CurrentTheme().accent, 0.16f));
        ImGui::PushStyleColor(ImGuiCol_Text, Rgb(CurrentTheme().accentText));
    }
    const auto filterPressed = IconButton("##filter", "Filter", Icon::Filter, tab.builder.open);
    if (inUse)
        ImGui::PopStyleColor(2);
    if (filterPressed)
    {
        tab.builder.open = !tab.builder.open;
        if (tab.builder.open)
        {
            // Reopened on the line it left: go on from there; otherwise build on what the line says now.
            if (std::string(tab.where) != tab.builder.written)
            {
                tab.builder.base = tab.where;
                tab.builder.parts.clear();
            }
            tab.builder.written = tab.where;
        }
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Build the Where condition from lists: column, operator, values picked from the data.\n"
                          "The grid filters as you go; what the line said before stays, joined with AND.");
    ImGui::SameLine();
    if (IconButton("##sort", "Sort", Icon::Sort, tab.sortOpen))
    {
        tab.sortOpen = !tab.sortOpen;
        tab.sortDraft = tab.sort;
    }
    if (ImGui::IsItemHovered())
    {
        // LEVEL has no header to show its arrow: the order is spelled out here.
        std::string order;
        for (const auto& key : tab.sort)
            order += (order.empty() ? "" : ", ") + (key.column == app::kLevelColumn ? std::string("LEVEL") : app.ColumnName(tab, key.column)) + (key.descending ? " DESC" : " ASC");
        ImGui::SetTooltip("Sort by several columns, each ascending or descending (Shift+click on headers does it too)%s%s",
            order.empty() ? "" : "\nSorted by ", order.c_str());
    }
    ImGui::SameLine();
    // Its icon takes room from the row count's slack on the right, so the line keeps its other positions.
    if (IconButton("##clear", "Clear", Icon::FilterX))
    {
        tab.search[0] = tab.where[0] = tab.vnumFrom[0] = tab.vnumTo[0] = tab.levelFrom[0] = tab.levelTo[0] = 0;
        for (auto& filter : tab.enumFilters)
            filter.second = -1;
        tab.changedOnly = false;
        tab.missingOnly = false;
        tab.filterDirty = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", counts.c_str());
    if (bad)
        ImGui::TextColored(IssueTextColour(), "%s", tab.filterError.c_str());

    // A line typed by hand (or cleared) while the builder is open is the user's again: the builder closes.
    if (tab.builder.open && std::string(tab.where) != tab.builder.written)
        tab.builder.open = false;
    if (tab.builder.open)
    {
        std::string built;
        DrawConditionBuilder(app, tab, tab.builder, built, nullptr, nullptr);
        const auto target = built.empty() ? tab.builder.base : app::AddCondition(tab.builder.base, built);
        if (target != tab.where)
            SetWhere(tab, target);
        tab.builder.written = tab.where;
        ImGui::Separator();
    }
    if (tab.sortOpen)
    {
        DrawSortPanel(tab);
        ImGui::Separator();
    }
}

void SortView(const App& app, ProtoTab& tab)
{
    // One value list per key, compared key by key.
    struct Key
    {
        bool byText = false;
        bool descending = false;
        std::vector<std::string> texts;
        std::vector<double> numbers;
    };
    const auto& table = tab.Table();
    std::vector<Key> keys;
    for (const auto& sort : tab.sort)
    {
        if (sort.column == app::kLevelColumn)
        {
            auto& key = keys.emplace_back();
            key.descending = sort.descending;
            key.numbers.reserve(tab.view.size());
            for (const auto row : tab.view)
                key.numbers.push_back(static_cast<double>(app::ItemLevel(table, row)));
            continue;
        }
        if (sort.column >= table.ColumnCount())
            continue;
        const auto column = sort.column;
        const auto kind = app.ColumnOf(tab, column).kind;
        auto& key = keys.emplace_back();
        key.byText = kind == Kind::Text || kind == Kind::LocaleName || kind == Kind::Flags;
        key.descending = sort.descending;
        if (key.byText)
        {
            key.texts.reserve(tab.view.size());
            for (const auto row : tab.view)
                key.texts.push_back(app.Display(tab, row, column));
        }
        else
        {
            key.numbers.reserve(tab.view.size());
            for (const auto row : tab.view)
                key.numbers.push_back(kind == Kind::Real ? table.At(row)[column].real : static_cast<double>(table.At(row)[column].number));
        }
    }
    if (keys.empty())
        return;
    std::vector<std::size_t> order(tab.view.size());
    std::iota(order.begin(), order.end(), std::size_t{ 0 });
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        for (const auto& key : keys)
        {
            const auto less = key.byText ? key.texts[a] < key.texts[b] : key.numbers[a] < key.numbers[b];
            const auto greater = key.byText ? key.texts[b] < key.texts[a] : key.numbers[b] < key.numbers[a];
            if (less || greater)
                return key.descending ? greater : less;
        }
        return false;
    });
    std::vector<std::size_t> sorted;
    sorted.reserve(order.size());
    for (const auto index : order)
        sorted.push_back(tab.view[index]);
    tab.view = std::move(sorted);
}

namespace {

constexpr std::size_t kCellBuffer = 1024;

// The one cell being typed into, across frames.
struct CellEditor
{
    ProtoTab* tab = nullptr;
    std::size_t row = kNoColumn;
    std::size_t column = kNoColumn;
    char text[kCellBuffer] = {};
    std::string original;   // the text when editing started: unchanged text is not written
    bool focus = false;     // take the keyboard on this frame's draw
    bool place = false;     // the field just got the keyboard: select all, or put the caret after typed text
    bool selectAll = true;
    int tabbed = 0;         // Tab (+1) or Shift+Tab (-1) wrote the field: edit the next cell
    int drawn = -1;         // the frame the field was last drawn
    std::string error;      // why the last text was refused; the field stays open
};

// The list under a cell's arrow.
struct CellList
{
    ProtoTab* tab = nullptr;
    std::size_t row = kNoColumn;
    std::size_t column = kNoColumn;
    ImVec2 at;
    float width = 0;
    char filter[64] = {};
    bool open = false;   // opened on the next DrawGrid, outside the table's ID scope
};

CellEditor g_edit;
CellList g_list;

void StartEdit(App& app, ProtoTab& tab, std::size_t row, std::size_t column, const std::string* typed = nullptr)
{
    g_edit = {};
    g_edit.tab = &tab;
    g_edit.row = row;
    g_edit.column = column;
    g_edit.original = app.Display(tab, row, column);
    const auto& text = typed ? *typed : g_edit.original;
    const auto length = std::min(text.size(), kCellBuffer - 1);
    std::memcpy(g_edit.text, text.data(), length);
    g_edit.text[length] = 0;
    g_edit.selectAll = typed == nullptr;
    g_edit.focus = true;
    tab.current = row;
    tab.cell = column;
}

// Writes changed text. Refused text keeps the field open, red, with the reason; false then.
bool FinishEdit(App& app)
{
    if (g_edit.tab && g_edit.original != g_edit.text)
    {
        std::optional<std::string> refused;
        app.Guard([&] { refused = WriteCellText(app, *g_edit.tab, g_edit.row, g_edit.column, g_edit.text); });
        if (refused)
        {
            g_edit.error = std::move(*refused);
            g_edit.focus = true;
            g_edit.selectAll = false;
            return false;
        }
    }
    g_edit = {};
    return true;
}

int PlaceCaret(ImGuiInputTextCallbackData* data)
{
    if (!g_edit.place)
        return 0;
    g_edit.place = false;
    if (g_edit.selectAll)
        data->SelectAll();
    else
        data->CursorPos = data->SelectionStart = data->SelectionEnd = data->BufTextLen;
    return 0;
}

// Shown columns in display order (the user can reorder and hide them), as table columns. Inside the table only.
std::vector<std::size_t> DisplayOrder(const ProtoTab& tab)
{
    const auto* const table = ImGui::GetCurrentTable();
    std::vector<std::size_t> order;
    for (int n = 0; n < table->ColumnsCount; ++n)
    {
        const auto index = table->DisplayOrderToIndex[n];
        if (table->Columns[index].IsEnabled && static_cast<std::size_t>(index) < tab.columns.size())
            order.push_back(tab.columns[static_cast<std::size_t>(index)]);
    }
    return order;
}

void MoveCell(ProtoTab& tab, int rows, int columns)
{
    if (rows != 0)
    {
        const auto it = std::find(tab.view.begin(), tab.view.end(), tab.current);
        if (it == tab.view.end())
            return;
        const auto at = std::clamp<std::ptrdiff_t>((it - tab.view.begin()) + rows, 0, static_cast<std::ptrdiff_t>(tab.view.size()) - 1);
        const auto row = tab.view[static_cast<std::size_t>(at)];
        std::fill(tab.selected.begin(), tab.selected.end(), 0);
        tab.selected[row] = 1;
        tab.current = tab.anchor = row;
    }
    if (columns != 0)
    {
        const auto order = DisplayOrder(tab);
        if (order.empty())
            return;
        const auto it = std::find(order.begin(), order.end(), tab.cell);
        const auto at = it == order.end() ? 0 : std::clamp<std::ptrdiff_t>((it - order.begin()) + columns, 0, static_cast<std::ptrdiff_t>(order.size()) - 1);
        tab.cell = order[static_cast<std::size_t>(at)];
    }
    tab.followCurrent = true;
}

// The current cell, or the first shown column of the current row.
std::size_t CurrentCell(const ProtoTab& tab)
{
    if (tab.cell != kNoColumn && std::find(tab.columns.begin(), tab.columns.end(), tab.cell) != tab.columns.end())
        return tab.cell;
    const auto order = DisplayOrder(tab);
    return order.empty() ? kNoColumn : order.front();
}

// A small icon button of the row bar; true when clicked and enabled.
bool BarButton(const char* id, Icon icon, bool enabled, const char* tooltip)
{
    const auto size = ImGui::GetFrameHeight();
    ImGui::BeginDisabled(!enabled);
    const auto pressed = ImGui::InvisibleButton(id, { size * 1.3f, size });
    const auto hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    auto* const draw = ImGui::GetWindowDrawList();
    if (hovered && enabled)
        draw->AddRectFilled(min, max, ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered), 3.0f);
    const auto* const glyph = IconGlyph(icon);
    const auto glyphSize = ImGui::CalcTextSize(glyph);
    draw->AddText({ std::floor((min.x + max.x - glyphSize.x) * 0.5f), std::floor((min.y + max.y - glyphSize.y) * 0.5f) },
        ImGui::GetColorU32(ImGuiCol_Text), glyph);
    ImGui::EndDisabled();
    if (hovered)
        ImGui::SetTooltip("%s", tooltip);
    ImGui::SameLine(0.0f, 2.0f);
    return pressed && enabled;
}

// Type cells (ITEM_TYPE, a mob's TYPE) as a pill coloured by kind, flag cells as small outlined chips: the grid reads
// at a glance. Other cells, NONE and anything without the small font stay plain text.
void DrawCellText(const ProtoTab& tab, std::size_t column, const std::string& text)
{
    auto* const font = SmallFont();
    const auto* const c = column < tab.proto->columns.size() ? &tab.proto->columns[column] : nullptr;
    const auto isType = c && c->kind == Kind::Enum && (c->Name() == "ITEM_TYPE" || c->Name() == "TYPE");
    const auto isFlags = c && c->kind == Kind::Flags;
    if (!font || text.empty() || (!isType && !isFlags) || text == "NONE" || !FontHasGlyphs(font, text))
    {
        if (text == "NONE" && (isType || isFlags))
            ImGui::TextDisabled("NONE");
        else
            ImGui::TextUnformatted(text.c_str());
        return;
    }
    const auto& t = CurrentTheme();
    auto* const draw = ImGui::GetWindowDrawList();
    const auto line = ImGui::GetTextLineHeight();
    const auto at = ImGui::GetCursorScreenPos();
    const auto pad = std::floor(font->FontSize * 0.5f);
    const auto top = at.y + 1.0f;
    const auto bottom = at.y + line - 1.0f;
    const auto textY = std::floor(at.y + (line - font->FontSize) * 0.5f);
    const auto width = [&](std::string_view s) { return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, s.data(), s.data() + s.size()).x; };
    if (isType)
    {
        unsigned colour = t.muted;
        switch (app::TypeChip(text))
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
        const auto w = width(text) + pad * 2;
        draw->AddRectFilled({ at.x, top }, { at.x + w, bottom }, Col(colour, 0.14f), line);
        draw->AddText(font, font->FontSize, { at.x + pad, textY }, Col(colour), text.c_str());
        ImGui::Dummy({ w, line });
        return;
    }
    // Flags: "A | B | C" -> one outlined chip each.
    auto x = at.x;
    std::string_view rest = text;
    while (!rest.empty())
    {
        const auto bar = rest.find('|');
        auto token = rest.substr(0, bar);
        rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
        while (!token.empty() && token.front() == ' ')
            token.remove_prefix(1);
        while (!token.empty() && token.back() == ' ')
            token.remove_suffix(1);
        if (token.empty())
            continue;
        const auto w = width(token) + pad * 2;
        draw->AddRect({ x, top }, { x + w, bottom }, Col(t.line), 4.0f);
        draw->AddText(font, font->FontSize, { x + pad, textY }, Col(t.text2), token.data(), token.data() + token.size());
        x += w + 4.0f;
    }
    ImGui::Dummy({ std::max(0.0f, x - at.x - 4.0f), line });
}

// Under the grid: new row, delete rows, add or drop the new row, reload from disk.
void DrawRowBar(App& app, ProtoTab& tab)
{
    const auto& table = tab.Table();
    const auto keyed = tab.proto->key != kNoColumn;
    const auto draft = tab.draft != kNoColumn && tab.draft < table.Size() && !table.Deleted(tab.draft);
    const auto current = tab.current < table.Size() && !table.Deleted(tab.current);
    const auto anySelected = current || std::any_of(tab.selected.begin(), tab.selected.end(), [](char s) { return s != 0; });
    // While a new row is open only its check mark and cross work: add it or drop it first.
    if (BarButton("##new", Icon::Plus, keyed && !draft, "New row (Insert): the first free vnum after the current row, last in the grid until added"))
        app.Guard([&] { app.NewRow(tab); });
    if (BarButton("##delete", Icon::Minus, anySelected && !draft, "Delete the selected rows (asks first; Ctrl+Delete deletes at once)"))
        app.Guard([&] { app.AskDeleteRows(tab); });
    if (BarButton("##post", Icon::Check, draft, "Add the new row: it takes its place in vnum order"))
        app.Guard([&] { app.CommitDraft(tab); });
    if (BarButton("##cancel", Icon::Cross, draft, "Drop the new row"))
        app.Guard([&] { app.CancelDraft(tab); });
    if (BarButton("##reload", Icon::Reload, !draft, "Reload the files from disk (asks about unsaved edits first)"))
        app.Guard([&] { app.ReloadFiles(); });
    ImGui::SameLine(0.0f, ImGui::GetFontSize());
    if (BarButton("##undo", Icon::Undo, table.UndoDepth() > 0, "Undo (Ctrl+Z)"))
        app.Guard([&] { tab.Table().Undo(); });
    if (BarButton("##redo", Icon::Redo, table.RedoDepth() > 0, "Redo (Ctrl+Y)"))
        app.Guard([&] { tab.Table().Redo(); });
    ImGui::AlignTextToFramePadding();
    // A button may have just added or dropped the draft.
    if (tab.draft != kNoColumn && tab.draft < table.Size() && !table.Deleted(tab.draft) && keyed)
        ImGui::TextDisabled("* new row %lld: fill it in, then the check mark adds it", static_cast<long long>(table.At(tab.draft)[tab.proto->key].number));
    else
        ImGui::TextDisabled("Ctrl+C / Ctrl+V copy and paste rows as tab-separated text");
}

// Keys on the grid when no field has the keyboard: arrows move the current cell, Enter or F2 edits it, typing replaces it.
void GridKeys(App& app, ProtoTab& tab, bool focused)
{
    auto& table = tab.Table();
    if (!focused || ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || g_edit.tab
        || tab.current >= table.Size() || table.Deleted(tab.current))
        return;
    const auto& io = ImGui::GetIO();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
    {
        app.Guard([&] { app.CopyGridRows(tab, DisplayOrder(tab)); });
        return;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
    {
        const auto order = DisplayOrder(tab);
        const auto column = CurrentCell(tab);
        app.Guard([&] { app.PasteGrid(tab, order, column); });
        return;
    }
    if (io.KeyCtrl || io.KeyAlt)
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
        MoveCell(tab, -1, 0);
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
        MoveCell(tab, 1, 0);
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
        MoveCell(tab, -20, 0);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
        MoveCell(tab, 20, 0);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
        MoveCell(tab, 0, -1);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_Tab))
        MoveCell(tab, 0, 1);
    const auto column = CurrentCell(tab);
    if (column == kNoColumn)
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || ImGui::IsKeyPressed(ImGuiKey_F2, false))
    {
        StartEdit(app, tab, tab.current, column);
        return;
    }
    std::string typed;
    for (const auto c : io.InputQueueCharacters)
        if (c > ' ')
        {
            char utf8[5] = {};
            ImTextCharToUtf8(utf8, c);
            typed += utf8;
        }
    if (!typed.empty())
        StartEdit(app, tab, tab.current, column, &typed);
}

// The text field over the edited cell; Enter or a click elsewhere writes it, Escape drops it, Tab writes and goes right.
void DrawEditor(App& app, ProtoTab& tab, float width)
{
    const auto bad = !g_edit.error.empty();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 2.0f, 0.0f });
    if (bad)
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb(CurrentTheme().issue, 0.25f));
    if (g_edit.focus)
    {
        ImGui::SetKeyboardFocusHere();
        g_edit.focus = false;
        g_edit.place = true;
    }
    ImGui::SetNextItemWidth(width);
    ImGui::InputText("##cell", g_edit.text, kCellBuffer, ImGuiInputTextFlags_CallbackAlways, PlaceCaret);
    // The grid has no keyboard navigation, so Tab is ours.
    if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Tab, false))
    {
        g_edit.tabbed = ImGui::GetIO().KeyShift ? -1 : 1;
        ImGui::ClearActiveID();
    }
    if (bad)
        ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    g_edit.drawn = ImGui::GetFrameCount();
    if (bad && (ImGui::IsItemHovered() || ImGui::IsItemActive()))
        ImGui::SetTooltip("%s (Escape puts the old value back)", g_edit.error.c_str());
    if (!ImGui::IsItemDeactivated())
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        g_edit = {};
        return;
    }
    const auto tabbed = g_edit.tabbed;
    g_edit.tabbed = 0;
    if (FinishEdit(app) && tabbed != 0)
    {
        MoveCell(tab, 0, tabbed);
        StartEdit(app, tab, tab.current, tab.cell);
    }
}

void DrawCellList(ProtoTab& tab)
{
    if (g_list.open && g_list.tab == &tab)
    {
        ImGui::OpenPopup("##celllist");
        g_list.open = false;
        g_list.filter[0] = 0;
    }
    const auto em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(g_list.at);
    ImGui::SetNextWindowSizeConstraints({ std::max(g_list.width, 12 * em), 0 }, { std::max(g_list.width, 30 * em), 26 * em });
    if (!ImGui::BeginPopup("##celllist"))
        return;
    auto& table = tab.Table();
    std::vector<Choice> choices;
    const auto kind = g_list.tab == &tab && g_list.row < table.Size() && !table.Deleted(g_list.row) ? ChoicesOf(tab, g_list.row, g_list.column, choices) : ListKind::None;
    // Escape in the filter field would only clear it.
    if (kind == ListKind::None || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-FLT_MIN);
    const auto enter = ImGui::InputTextWithHint("##filter", "filter", g_list.filter, sizeof g_list.filter, ImGuiInputTextFlags_EnterReturnsTrue);
    std::string filter = g_list.filter;
    std::transform(filter.begin(), filter.end(), filter.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const auto shown = [&](const Choice& choice) {
        if (filter.empty())
            return true;
        auto name = choice.name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return name.find(filter) != std::string::npos;
    };
    const auto row = g_list.row;
    const auto column = g_list.column;
    const auto value = table.At(row)[column].number;
    const auto unknown = table.UnknownAt(row, column) != nullptr;
    const auto set = [&](std::int64_t number) {
        auto next = table.At(row)[column];
        next.number = number;
        table.Set(row, column, std::move(next));
    };
    ImGui::Separator();
    if (kind == ListKind::One)
    {
        // Enter in the filter takes the first match.
        auto first = true;
        for (const auto& choice : choices)
        {
            if (!shown(choice))
                continue;
            const auto selected = !unknown && value == choice.number;
            if (ImGui::Selectable(choice.name.c_str(), selected) || (enter && first))
            {
                set(choice.number);
                ImGui::CloseCurrentPopup();
            }
            TokenTip(tab, column, choice.name);
            if (selected && ImGui::IsWindowAppearing())
                ImGui::SetScrollHereY(0.5f);
            first = false;
        }
    }
    else
    {
        // Flags: each click flips one bit and the list stays open; names the schema doesn't define are kept.
        const auto bits = static_cast<std::uint64_t>(value);
        for (const auto& choice : choices)
        {
            if (!shown(choice))
                continue;
            auto on = (bits & static_cast<std::uint64_t>(choice.number)) != 0;
            if (ImGui::Checkbox(choice.name.c_str(), &on))
                set(static_cast<std::int64_t>(bits ^ static_cast<std::uint64_t>(choice.number)));
            TokenTip(tab, column, choice.name);
        }
    }
    ImGui::EndPopup();
}

}

void FlushGridEdit(App& app)
{
    // The field was not drawn this frame (row scrolled or filtered away, tab switched): write what was typed.
    if (!g_edit.tab || g_edit.drawn == ImGui::GetFrameCount() || g_edit.focus)
        return;
    if (g_edit.row >= g_edit.tab->Table().Size() || g_edit.tab->Table().Deleted(g_edit.row) || !FinishEdit(app))
        g_edit = {};
}

bool GridEditing()
{
    return g_edit.tab != nullptr;
}

void ResetGridEdit()
{
    g_edit = {};
    g_list = {};
}

void DrawGrid(App& app, ProtoTab& tab)
{
    const auto& proto = *tab.proto;
    auto& table = tab.Table();
    const auto focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
    if (table.LiveCount() == 0 && proto.key != kNoColumn)
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("No rows yet.");
        ImGui::SameLine();
        if (ImGui::Button("New row (Insert)"))
            app.Guard([&] { app.NewRow(tab); });
    }
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable | ImGuiTableFlags_Sortable | ImGuiTableFlags_SortMulti
        | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_PadOuterX;
    const auto columnCount = static_cast<int>(tab.columns.size());
    // The row bar under the grid keeps its line.
    if (columnCount == 0 || !ImGui::BeginTable(("grid_" + proto.name).c_str(), columnCount, flags, { 0.0f, -ImGui::GetFrameHeightWithSpacing() }))
        return;

    ImGui::TableSetupScrollFreeze(1, 1);
    for (std::size_t i = 0; i < tab.columns.size(); ++i)
    {
        const auto column = tab.columns[i];
        ImGuiTableColumnFlags columnFlags = ImGuiTableColumnFlags_None;
        if (i == 0)
            columnFlags |= ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_DefaultSort;
        ImGui::TableSetupColumn(app.ColumnName(tab, column).c_str(), columnFlags, 0.0f, static_cast<ImGuiID>(column));
    }
    // TableHeadersRow by hand: a country column (all-countries view) shows its flag before its name.
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (std::size_t i = 0; i < tab.columns.size(); ++i)
    {
        if (!ImGui::TableSetColumnIndex(static_cast<int>(i)))
            continue;
        const auto column = tab.columns[i];
        ImGui::PushID(static_cast<int>(i));
        if (column >= tab.proto->columns.size())
        {
            const auto size = FlagSize();
            const auto pos = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({ pos.x + size.x + ImGui::GetStyle().ItemInnerSpacing.x, pos.y });
            ImGui::TableHeader(ImGui::TableGetColumnName(static_cast<int>(i)));
            DrawFlag(ImGui::GetWindowDrawList(), { pos.x, pos.y + (ImGui::GetTextLineHeight() - size.y) * 0.5f }, size,
                tab.source->Countries()[column - tab.proto->columns.size()]);
        }
        else if (const auto language = app.RootLanguage(); column == tab.proto->locale && !language.empty())
        {
            // The root names in country mode: the flag of the language they are in.
            const auto size = FlagSize();
            const auto pos = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({ pos.x + size.x + ImGui::GetStyle().ItemInnerSpacing.x, pos.y });
            ImGui::TableHeader(ImGui::TableGetColumnName(static_cast<int>(i)));
            DrawFlag(ImGui::GetWindowDrawList(), { pos.x, pos.y + (ImGui::GetTextLineHeight() - size.y) * 0.5f }, size, language);
        }
        else
            ImGui::TableHeader(ImGui::TableGetColumnName(static_cast<int>(i)));
        ImGui::PopID();
    }

    // The Sort panel's Apply also sets the headers, so their arrows show the sort and a header click replaces it.
    // LEVEL (items) has no header: the panel's keys are kept as they are rather than read back from the headers.
    auto fromPanel = false;
    if (tab.sortPending)
    {
        tab.sortPending = false;
        fromPanel = true;
        tab.sort.clear();
        auto append = false;
        for (const auto& key : tab.sortDraft)
        {
            if (!key.on)
                continue;
            if (key.column == app::kLevelColumn)
            {
                if (app::HasItemLevel(*tab.proto))
                    tab.sort.push_back(key);
                continue;
            }
            const auto at = std::find(tab.columns.begin(), tab.columns.end(), key.column);
            if (at == tab.columns.end())
                continue;
            tab.sort.push_back(key);
            ImGui::TableSetColumnSortDirection(static_cast<int>(at - tab.columns.begin()), key.descending ? ImGuiSortDirection_Descending : ImGuiSortDirection_Ascending, append);
            append = true;
        }
        if (!append)
            ImGui::TableSetColumnSortDirection(0, ImGuiSortDirection_Ascending, false);
    }
    auto* const specs = ImGui::TableGetSortSpecs();
    const auto headersChanged = specs && specs->SpecsDirty;
    if (headersChanged)
    {
        if (!fromPanel)
        {
            tab.sort.clear();
            for (int i = 0; i < specs->SpecsCount; ++i)
                tab.sort.push_back({ static_cast<std::size_t>(specs->Specs[i].ColumnUserID), specs->Specs[i].SortDirection == ImGuiSortDirection_Descending });
        }
        specs->SpecsDirty = false;
    }
    if (fromPanel || headersChanged)
        app.RefreshView(tab);
    GridKeys(app, tab, focused);

    const auto lineHeight = ImGui::GetTextLineHeight();
    const auto padding = ImGui::GetStyle().CellPadding;
    std::vector<Choice> choices;
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(tab.view.size()));
    if (tab.scrollToCurrent || tab.followCurrent)
    {
        const auto it = std::find(tab.view.begin(), tab.view.end(), tab.current);
        if (it != tab.view.end())
            clipper.IncludeItemByIndex(static_cast<int>(it - tab.view.begin()));
    }
    if (g_edit.tab == &tab)
    {
        // The edited row stays drawn so its field keeps the keyboard.
        const auto it = std::find(tab.view.begin(), tab.view.end(), g_edit.row);
        if (it != tab.view.end())
            clipper.IncludeItemByIndex(static_cast<int>(it - tab.view.begin()));
    }
    while (clipper.Step())
    {
        for (auto index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index)
        {
            const auto row = tab.view[static_cast<std::size_t>(index)];
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(row));
            const auto added = table.Added(row);
            for (std::size_t i = 0; i < tab.columns.size(); ++i)
            {
                if (!ImGui::TableSetColumnIndex(static_cast<int>(i)))
                    continue;
                const auto column = tab.columns[i];
                const auto text = app.Display(tab, row, column);
                const auto* const unknown = table.UnknownAt(row, column);
                const auto issue = tab.cellIssues.find({ row, column });
                const auto hasIssue = issue != tab.cellIssues.end();
                const auto fallback = app.IsFallback(tab, row, column);
                const auto editing = g_edit.tab == &tab && g_edit.row == row && g_edit.column == column;
                const auto current = tab.current == row && tab.cell == column;
                const auto cellMin = ImGui::GetCursorScreenPos();
                const auto cellWidth = ImGui::GetContentRegionAvail().x;
                if (added)
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, AddedTint());
                else if (table.Dirty(row, column))
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, DirtyTint());
                else if (fallback)
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, MissingTint());
                if (unknown)
                    Hatch(cellMin, { cellMin.x + cellWidth, cellMin.y + lineHeight });
                const auto list = current ? ChoicesOf(tab, row, column, choices) : ListKind::None;
                const auto arrow = list == ListKind::None ? 0.0f : lineHeight;
                if (i == 0)
                {
                    const auto selected = tab.selected[row] != 0 || tab.current == row;
                    const auto label = (row == tab.draft ? "* " : "") + (editing ? std::string() : text) + "##row";
                    // The default hover is brighter than the selection, so a row under the mouse looked selected:
                    // hover faint, selection strong.
                    const auto rowSelected = RowSelectedColour();
                    ImGui::PushStyleColor(ImGuiCol_Header, rowSelected);
                    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, selected ? rowSelected : RowHoveredColour());
                    ImGui::PushStyleColor(ImGuiCol_HeaderActive, rowSelected);
                    const auto clicked = ImGui::Selectable(label.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick);
                    ImGui::PopStyleColor(3);
                    // The selected rows carry the accent on their left edge.
                    if (selected)
                    {
                        const auto x = ImGui::GetCurrentTable()->InnerClipRect.Min.x;
                        ImGui::GetWindowDrawList()->AddRectFilled({ x, cellMin.y - padding.y }, { x + 3.0f, cellMin.y + lineHeight + padding.y },
                            Col(CurrentTheme().accent));
                    }
                    if (clicked)
                    {
                        Click(tab, row);
                        const auto hovered = ImGui::TableGetHoveredColumn();
                        if (hovered >= 0 && hovered < columnCount)
                            tab.cell = tab.columns[static_cast<std::size_t>(hovered)];
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && tab.cell != kNoColumn)
                            StartEdit(app, tab, row, tab.cell);
                    }
                    // Right-click: copy the selected rows (this one when it is not among them) for another workspace or a tutorial,
                    // or filter on the clicked cell's value.
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        const auto hovered = ImGui::TableGetHoveredColumn();
                        if (hovered >= 0 && hovered < columnCount)
                            tab.cell = tab.columns[static_cast<std::size_t>(hovered)];
                    }
                    if (ImGui::BeginPopupContextItem("rowmenu"))
                    {
                        if (tab.cell < tab.proto->columns.size())
                        {
                            const auto conditions = app::CellConditions(*tab.proto, tab.cell, app.Display(tab, row, tab.cell));
                            if (ImGui::BeginMenu("Filter", !conditions.empty()))
                            {
                                for (const auto& condition : conditions)
                                    if (ImGui::MenuItem(condition.c_str()))
                                        SetWhere(tab, app::AddCondition(tab.where, condition));
                                ImGui::EndMenu();
                            }
                            ImGui::Separator();
                        }
                        if (!selected)
                            Click(tab, row);
                        if (ImGui::MenuItem("Copy as txt lines"))
                            app.Guard([&] { app.CopyRows(tab, app::SnippetFormat::Text); });
                        if (tab.proto->locale != kNoColumn && ImGui::MenuItem("Copy as names lines"))
                            app.Guard([&] { app.CopyRows(tab, app::SnippetFormat::Names); });
                        if (ImGui::MenuItem("Copy as SQL"))
                            app.Guard([&] { app.CopyRows(tab, app::SnippetFormat::Sql); });
                        ImGui::Separator();
                        if (tab.proto->key != kNoColumn && ImGui::MenuItem("New row", "Insert"))
                            app.Guard([&] { app.NewRow(tab); });
                        if (ImGui::MenuItem("Duplicate rows...", "Ctrl+D"))
                            app.Guard([&] { app.DuplicateRow(tab); });
                        if (ImGui::MenuItem("Delete rows", "Ctrl+Delete"))
                            app.Guard([&] { app.DeleteRows(tab); });
                        ImGui::EndPopup();
                    }
                    if (tab.scrollToCurrent && tab.current == row)
                    {
                        ImGui::SetScrollHereY(0.5f);
                        tab.scrollToCurrent = false;
                    }
                    if (tab.followCurrent && tab.current == row)
                    {
                        // Just enough to show the current cell: below the header row, right of the frozen first column.
                        auto* const grid = ImGui::GetCurrentTable();
                        auto rect = ImRect(cellMin.x, cellMin.y - lineHeight - 2 * padding.y, cellMin.x + cellWidth, cellMin.y + lineHeight + padding.y);
                        ImGuiScrollFlags scroll = ImGuiScrollFlags_KeepVisibleEdgeY;
                        for (std::size_t n = 1; n < tab.columns.size(); ++n)
                            if (tab.columns[n] == tab.cell)
                            {
                                rect.Min.x = grid->Columns[static_cast<int>(n)].MinX - grid->Columns[0].WidthGiven - 2 * padding.x;
                                rect.Max.x = grid->Columns[static_cast<int>(n)].MaxX;
                                scroll |= ImGuiScrollFlags_KeepVisibleEdgeX;
                            }
                        ImGui::ScrollToRect(grid->InnerWindow, rect, scroll);
                        tab.followCurrent = false;
                    }
                    if (editing)
                    {
                        ImGui::SetCursorScreenPos(cellMin);
                        DrawEditor(app, tab, cellWidth - arrow);
                    }
                }
                else if (editing)
                    DrawEditor(app, tab, cellWidth - arrow);
                else if (unknown || hasIssue || fallback)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, hasIssue || unknown ? ImGui::GetColorU32(IssueTextColour()) : ImGui::GetColorU32(ImGuiCol_TextDisabled));
                    ImGui::TextUnformatted(text.c_str());
                    ImGui::PopStyleColor();
                }
                else
                    DrawCellText(tab, column, text);
                if (!editing && fallback && !unknown && !hasIssue && ImGui::IsItemHovered())
                    ImGui::SetTooltip(column < tab.proto->columns.size() ? "No name of its own: the Korean NAME, which a pack writes here"
                                                                         : "No name of its own in this country: the root name, else the Korean NAME");
                if (!editing && (unknown || hasIssue) && ImGui::IsItemHovered())
                {
                    std::string tip = hasIssue ? issue->second : std::string();
                    if (unknown)
                    {
                        std::string names;
                        for (const auto& name : *unknown)
                            names += (names.empty() ? "" : ", ") + name;
                        tip += (tip.empty() ? "" : "\n") + ("not defined in the schema: " + names);
                    }
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                // Room for the arrow, so it never covers the value and the column fits it.
                if (!editing && i != 0 && HasList(tab, column))
                {
                    ImGui::SameLine(0, 0);
                    ImGui::Dummy({ lineHeight + padding.x, 0 });
                }
                if (current)
                {
                    auto* const draw = ImGui::GetWindowDrawList();
                    draw->AddRect({ cellMin.x - padding.x, cellMin.y - padding.y }, { cellMin.x + cellWidth + padding.x, cellMin.y + lineHeight + padding.y },
                        ImGui::GetColorU32(ImGuiCol_NavCursor), 0.0f, 0, 1.5f);
                    if (arrow > 0)
                    {
                        // Like a combo's arrow: the enum / subtype tokens or the flags of this cell.
                        const ImVec2 at{ cellMin.x + cellWidth - arrow, cellMin.y };
                        ImGui::SetCursorScreenPos(at);
                        if (ImGui::InvisibleButton("##list", { arrow, lineHeight }))
                        {
                            if (!g_edit.error.empty())
                                g_edit = {};
                            g_list.tab = &tab;
                            g_list.row = row;
                            g_list.column = column;
                            g_list.at = { cellMin.x - padding.x, cellMin.y + lineHeight + padding.y };
                            g_list.width = cellWidth + 2 * padding.x;
                            g_list.open = true;
                        }
                        draw->AddRectFilled(at, { at.x + arrow, at.y + lineHeight }, ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button));
                        ImGui::RenderArrow(draw, { at.x + arrow * 0.2f, at.y + lineHeight * 0.15f }, ImGui::GetColorU32(ImGuiCol_Text), ImGuiDir_Down, 0.7f);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip(list == ListKind::Bits ? "Pick the flags" : "Pick a value");
                    }
                }
            }
            ImGui::PopID();
        }
    }
    tab.scrollToCurrent = false;
    tab.followCurrent = false;
    auto* const grid = ImGui::GetCurrentTable();
    ImGui::EndTable();
    // imgui.ini keeps the widths from before the arrow had room: widen such a list column once, when it shows.
    for (int n = 0; n < columnCount; ++n)
    {
        auto& c = grid->Columns[n];
        if (!c.IsEnabled || !c.IsVisibleX || !HasList(tab, tab.columns[static_cast<std::size_t>(n)]) || !g_fitted.insert({ grid->ID, n }).second)
            continue;
        if (c.ContentMaxXUnfrozen > c.WorkMaxX + 1.0f)
        {
            // What TableSetColumnWidthAutoAll does for each column.
            c.CannotSkipItemsQueue = 1 << 0;
            c.AutoFitQueue = 1 << 1;
        }
    }
    DrawCellList(tab);
    DrawRowBar(app, tab);
}

}
