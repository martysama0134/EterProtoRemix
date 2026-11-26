#include "GridView.h"

#include "App.h"

#include <imgui.h>

#include <algorithm>
#include <numeric>
#include <string>
#include <vector>

namespace eterproto::gui {
namespace {

constexpr ImU32 kDirty = IM_COL32(200, 160, 40, 70);
constexpr ImU32 kAdded = IM_COL32(60, 170, 90, 60);
constexpr ImU32 kMissing = IM_COL32(200, 80, 80, 35);   // a country name taken from the root names or the Korean name
constexpr ImU32 kUnknownText = IM_COL32(150, 150, 150, 255);
constexpr ImU32 kIssueText = IM_COL32(255, 110, 110, 255);

void Hatch(ImVec2 min, ImVec2 max)
{
    auto* const draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(min, max, true);
    const auto height = max.y - min.y;
    for (auto x = min.x - height; x < max.x; x += 6.0f)
        draw->AddLine({ x, max.y }, { x + height, min.y }, IM_COL32(140, 140, 140, 60));
    draw->PopClipRect();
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
    field("Search", "##search", tab.search, sizeof tab.search, 16 * em, "vnum, 100-200 or name");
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
    if (changed)
        tab.filterDirty = true;

    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Where");
    ImGui::SameLine();
    const auto counts = std::to_string(tab.view.size()) + " / " + std::to_string(tab.Table().LiveCount()) + " rows";
    const auto right = ImGui::CalcTextSize(counts.c_str()).x + ImGui::CalcTextSize("Clear").x + 4 * em;
    ImGui::SetNextItemWidth(-right);
    const auto bad = !tab.filterError.empty();
    if (bad)
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.55f, 0.12f, 0.12f, 0.8f));
    if (ImGui::InputTextWithHint("##where", "condition like the statement's WHERE, e.g. LEVEL >= 20 AND AI_FLAG HAS AGGR", tab.where, sizeof tab.where))
        tab.filterDirty = true;
    if (bad)
    {
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tab.filterError.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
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
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", tab.filterError.c_str());
    (void)app;
}

void SortView(const App& app, ProtoTab& tab)
{
    if (tab.sortColumn < 0 || static_cast<std::size_t>(tab.sortColumn) >= tab.Table().ColumnCount())
        return;
    const auto column = static_cast<std::size_t>(tab.sortColumn);
    const auto kind = app.ColumnOf(tab, column).kind;
    const auto& table = tab.Table();
    const auto byText = kind == Kind::Text || kind == Kind::LocaleName || kind == Kind::Flags;

    std::vector<std::string> texts;
    std::vector<double> numbers;
    std::vector<std::size_t> order(tab.view.size());
    std::iota(order.begin(), order.end(), std::size_t{ 0 });
    if (byText)
    {
        texts.reserve(tab.view.size());
        for (const auto row : tab.view)
            texts.push_back(app.Display(tab, row, column));
    }
    else
    {
        numbers.reserve(tab.view.size());
        for (const auto row : tab.view)
            numbers.push_back(kind == Kind::Real ? table.At(row)[column].real : static_cast<double>(table.At(row)[column].number));
    }
    const auto descending = tab.sortDescending;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (byText)
            return descending ? texts[b] < texts[a] : texts[a] < texts[b];
        return descending ? numbers[b] < numbers[a] : numbers[a] < numbers[b];
    });
    std::vector<std::size_t> sorted;
    sorted.reserve(order.size());
    for (const auto index : order)
        sorted.push_back(tab.view[index]);
    tab.view = std::move(sorted);
}

void DrawGrid(App& app, ProtoTab& tab)
{
    const auto& proto = *tab.proto;
    auto& table = tab.Table();
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable | ImGuiTableFlags_Sortable
        | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
    const auto columnCount = static_cast<int>(tab.columns.size());
    if (columnCount == 0 || !ImGui::BeginTable(("grid_" + proto.name).c_str(), columnCount, flags))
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
    ImGui::TableHeadersRow();

    if (auto* const specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsDirty)
    {
        tab.sortColumn = specs->SpecsCount > 0 ? static_cast<int>(specs->Specs[0].ColumnUserID) : -1;
        tab.sortDescending = specs->SpecsCount > 0 && specs->Specs[0].SortDirection == ImGuiSortDirection_Descending;
        specs->SpecsDirty = false;
        app.RefreshView(tab);
    }

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(tab.view.size()));
    if (tab.scrollToCurrent)
    {
        const auto it = std::find(tab.view.begin(), tab.view.end(), tab.current);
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
                if (added)
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, kAdded);
                else if (table.Dirty(row, column))
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, kDirty);
                else if (fallback)
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, kMissing);
                if (unknown)
                {
                    const auto min = ImGui::GetCursorScreenPos();
                    Hatch(min, { min.x + ImGui::GetContentRegionAvail().x, min.y + ImGui::GetTextLineHeight() });
                }
                if (i == 0)
                {
                    const auto selected = tab.selected[row] != 0 || tab.current == row;
                    if (ImGui::Selectable((text + "##row").c_str(), selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
                        Click(tab, row);
                    // Right-click: copy the selected rows (this one when it is not among them) for another workspace or a tutorial.
                    if (ImGui::BeginPopupContextItem("rowmenu"))
                    {
                        if (!selected)
                            Click(tab, row);
                        if (ImGui::MenuItem("Copy as txt lines"))
                            app.Guard([&] { app.CopyRows(tab, app::SnippetFormat::Text); });
                        if (tab.proto->locale != kNoColumn && ImGui::MenuItem("Copy as names lines"))
                            app.Guard([&] { app.CopyRows(tab, app::SnippetFormat::Names); });
                        if (ImGui::MenuItem("Copy as SQL"))
                            app.Guard([&] { app.CopyRows(tab, app::SnippetFormat::Sql); });
                        ImGui::EndPopup();
                    }
                    // With the edit panel hidden, a double-click opens it on this row.
                    if (!app.EditPanelShown() && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        app.ShowEditPanel(true);
                    if (tab.scrollToCurrent && tab.current == row)
                    {
                        ImGui::SetScrollHereY(0.5f);
                        tab.scrollToCurrent = false;
                    }
                }
                else if (unknown || hasIssue || fallback)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, hasIssue ? kIssueText : kUnknownText);
                    ImGui::TextUnformatted(text.c_str());
                    ImGui::PopStyleColor();
                }
                else
                    ImGui::TextUnformatted(text.c_str());
                if ((unknown || hasIssue) && ImGui::IsItemHovered())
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
            }
            ImGui::PopID();
        }
    }
    tab.scrollToCurrent = false;
    ImGui::EndTable();
}

}
