#include "ConditionBuilderView.h"

#include "App.h"
#include "Statement.h"
#include "Icons.h"
#include "Theme.h"

#include <eterproto/Text.h>

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <set>

namespace eterproto::gui {
namespace {

constexpr std::size_t kMaxSuggestions = 5000;

bool InputString(const char* id, std::string& value, float width, const char* hint = "")
{
    char buffer[512];
    const auto length = std::min(value.size(), sizeof buffer - 1);
    std::memcpy(buffer, value.data(), length);
    buffer[length] = 0;
    ImGui::SetNextItemWidth(width);
    if (!ImGui::InputTextWithHint(id, hint, buffer, sizeof buffer))
        return false;
    value = buffer;
    return true;
}

bool Numeric(Kind kind)
{
    return kind == Kind::Number || kind == Kind::Real || kind == Kind::VnumRange;
}

// The column's own tokens when it has a fixed list, else the distinct values its live rows show.
std::vector<std::string> Suggestions(const App& app, const ProtoTab& tab, std::size_t column)
{
    const auto& table = tab.Table();
    if (column == app::kLevelColumn)
    {
        std::set<std::int64_t> levels;
        for (std::size_t row = 0; row < table.Size(); ++row)
            if (!table.Deleted(row))
                levels.insert(app::ItemLevel(table, row));
        std::vector<std::string> values;
        for (const auto level : levels)
            values.push_back(std::to_string(level));
        return values;
    }
    const auto& c = tab.proto->columns[column];
    std::vector<std::string> values;
    if ((c.kind == Kind::Enum || c.kind == Kind::Flags) && c.tokens)
    {
        if (c.kind == Kind::Flags)
            values.push_back("NONE");
        values.insert(values.end(), c.tokens->Names().begin(), c.tokens->Names().end());
        return values;
    }
    std::set<std::string> seen;
    for (std::size_t row = 0; row < table.Size() && seen.size() < kMaxSuggestions; ++row)
    {
        if (table.Deleted(row))
            continue;
        auto shown = app.Display(tab, row, column);
        if (c.kind == Kind::VnumRange)
            shown = std::string(Trim(std::string_view(shown).substr(0, shown.find('~'))));
        seen.insert(std::move(shown));
    }
    values.assign(seen.begin(), seen.end());
    if (Numeric(c.kind))
        std::stable_sort(values.begin(), values.end(), [](const std::string& a, const std::string& b) {
            const auto x = std::strtod(a.c_str(), nullptr);
            const auto y = std::strtod(b.c_str(), nullptr);
            return x < y;
        });
    return values;
}

bool Contains(std::string_view text, std::string_view search)
{
    if (search.empty())
        return true;
    const auto lower = [](char ch) { return static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); };
    return std::search(text.begin(), text.end(), search.begin(), search.end(), [&](char a, char b) { return lower(a) == lower(b); }) != text.end();
}

std::vector<std::size_t> BuilderColumns(const ProtoTab& tab)
{
    std::vector<std::size_t> columns;
    if (app::BuildColumn(*tab.proto, app::kLevelColumn))
        columns.push_back(app::kLevelColumn);
    for (const auto column : tab.columns)
        if (column < tab.proto->columns.size())
            columns.push_back(column);
    return columns;
}

void ResetValues(app::BuildPart& part, const Column& column)
{
    const auto ops = app::BuildOps(column);
    if (std::find(ops.begin(), ops.end(), part.op) == ops.end())
        part.op = ops.front();
    part.value.clear();
    part.value2.clear();
}

// The "..." button after a value: opens the suggested values for this part.
void ValueListButton(const App& app, const ProtoTab& tab, BuilderState& state, int index, bool second)
{
    ImGui::SameLine(0, 2);
    if (ImGui::Button(second ? "...##list2" : "...##list"))
    {
        auto& part = state.parts[static_cast<std::size_t>(index)];
        state.listPart = index;
        state.listSecond = second;
        state.listSearch[0] = 0;
        state.suggestions = Suggestions(app, tab, part.column);
        state.checked.assign(state.suggestions.size(), 0);
        if (app::BuildOpValues(part.op) < 0)
        {
            // A list keeps what is already in it ticked.
            std::set<std::string> current;
            for (std::size_t start = 0; start <= part.value.size();)
            {
                const auto end = std::min(part.value.find(',', start), part.value.size());
                current.insert(std::string(Trim(std::string_view(part.value).substr(start, end - start))));
                start = end + 1;
            }
            for (std::size_t i = 0; i < state.suggestions.size(); ++i)
                state.checked[i] = current.count(state.suggestions[i]) ? 1 : 0;
        }
        ImGui::OpenPopup("##values");
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Pick from the values this column has");
}

void DrawValueList(BuilderState& state)
{
    if (!ImGui::BeginPopup("##values"))
        return;
    if (state.listPart < 0 || static_cast<std::size_t>(state.listPart) >= state.parts.size())
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    auto& part = state.parts[static_cast<std::size_t>(state.listPart)];
    const auto multi = app::BuildOpValues(part.op) < 0;
    const auto em = ImGui::GetFontSize();
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(22 * em);
    auto enter = ImGui::InputTextWithHint("##search", multi ? "search" : "search, Enter takes the first", state.listSearch, sizeof state.listSearch, ImGuiInputTextFlags_EnterReturnsTrue) && !multi;
    ImGui::TextDisabled(multi ? "Suggested values: tick the ones to list" : "Suggested values: click one");
    ImGui::BeginChild("##suggested", { 22 * em, 18 * ImGui::GetTextLineHeightWithSpacing() }, ImGuiChildFlags_Borders);
    for (std::size_t i = 0; i < state.suggestions.size(); ++i)
    {
        const auto& value = state.suggestions[i];
        if (!Contains(value, state.listSearch))
            continue;
        ImGui::PushID(static_cast<int>(i));
        const auto label = value.empty() ? std::string("(empty)") : value;
        if (multi)
        {
            auto on = state.checked[i] != 0;
            if (ImGui::Checkbox(label.c_str(), &on))
                state.checked[i] = on ? 1 : 0;
        }
        else if (ImGui::Selectable(label.c_str()) || enter)
        {
            (state.listSecond ? part.value2 : part.value) = value;
            ImGui::CloseCurrentPopup();
            enter = false;
        }
        ImGui::PopID();
    }
    if (state.suggestions.size() >= kMaxSuggestions)
        ImGui::TextDisabled("(the first %zu values)", kMaxSuggestions);
    ImGui::EndChild();
    if (multi)
    {
        if (ImGui::Button("OK", { 6 * em, 0 }))
        {
            std::string list;
            for (std::size_t i = 0; i < state.suggestions.size(); ++i)
                if (state.checked[i])
                    list += (list.empty() ? "" : ", ") + state.suggestions[i];
            part.value = list;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("Cancel", { 6 * em, 0 }))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

}

bool ColumnCombo(const char* id, const ProtoTab& tab, std::size_t& column, float width)
{
    // A search field, since a mob has about a hundred columns.
    const auto& proto = *tab.proto;
    auto picked = false;
    ImGui::SetNextItemWidth(width);
    const auto level = column == app::kLevelColumn;
    if (level)
        ImGui::PushStyleColor(ImGuiCol_Text, AccentTextColour());
    const auto open = ImGui::BeginCombo(id, app::BuildColumnName(proto, column).c_str(), ImGuiComboFlags_HeightLarge);
    if (level)
        ImGui::PopStyleColor();
    if (level && !open && ImGui::IsItemHovered())
        ImGui::SetTooltip("The item's level: the value of its LEVEL limit (LIMIT_TYPE / LIMIT_VALUE)");
    if (!open)
        return false;
    static char search[64];
    if (ImGui::IsWindowAppearing())
    {
        search[0] = 0;
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    auto enter = ImGui::InputTextWithHint("##find", "search, Enter takes the first", search, sizeof search, ImGuiInputTextFlags_EnterReturnsTrue);
    for (const auto candidate : BuilderColumns(tab))
    {
        const auto name = app::BuildColumnName(proto, candidate);
        if (!Contains(name, search))
            continue;
        const auto isLevel = candidate == app::kLevelColumn;
        if (isLevel)
            ImGui::PushStyleColor(ImGuiCol_Text, AccentTextColour());
        const auto selected = ImGui::Selectable(name.c_str(), candidate == column);
        if (isLevel)
        {
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The item's level: the value of its LEVEL limit (LIMIT_TYPE / LIMIT_VALUE)");
        }
        if (selected || enter)
        {
            column = candidate;
            picked = true;
            if (enter)
                ImGui::CloseCurrentPopup();
            enter = false;
        }
    }
    ImGui::EndCombo();
    return picked;
}

BuilderAction DrawConditionBuilder(App& app, ProtoTab& tab, BuilderState& state, std::string& built, const char* replaceLabel, const char* addLabel)
{
    const auto& proto = *tab.proto;
    const auto em = ImGui::GetFontSize();
    const auto columns = BuilderColumns(tab);
    if (columns.empty())
        return BuilderAction::None;
    // A new row starts on the current cell's column, else the first real one (LEVEL leads the list but isn't a default).
    const auto firstReal = columns.front() == app::kLevelColumn && columns.size() > 1 ? columns[1] : columns.front();
    const auto firstColumn = tab.cell < proto.columns.size() ? tab.cell : firstReal;
    if (state.parts.empty())
    {
        state.parts.emplace_back();
        state.parts.back().column = firstColumn;
        ResetValues(state.parts.back(), *app::BuildColumn(proto, firstColumn));
    }

    std::size_t remove = state.parts.size();
    auto add = false;
    for (std::size_t i = 0; i < state.parts.size(); ++i)
    {
        auto& part = state.parts[i];
        if (!app::BuildColumn(proto, part.column))
        {
            part.column = columns.front();
            ResetValues(part, *app::BuildColumn(proto, part.column));
        }
        const auto& column = *app::BuildColumn(proto, part.column);
        ImGui::PushID(static_cast<int>(i));
        ImGui::Checkbox("##on", &part.on);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Untick to leave this condition out without deleting it");
        ImGui::SameLine();
        if (i == 0)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("WHERE");
            ImGui::SameLine(0, 0);
            ImGui::Dummy({ std::max(0.0f, 3.5f * em - ImGui::CalcTextSize("WHERE").x), 0 });
        }
        else if (ImGui::Button(part.orBefore ? "OR" : "AND", { 3.5f * em, 0 }))
            part.orBefore = !part.orBefore;
        if (i != 0 && ImGui::IsItemHovered())
            ImGui::SetTooltip("Click to switch AND / OR (AND binds first, as in SQL)");

        ImGui::SameLine();
        if (ColumnCombo("##column", tab, part.column, 13 * em))
            ResetValues(part, *app::BuildColumn(proto, part.column));

        ImGui::SameLine();
        ImGui::SetNextItemWidth(10 * em);
        if (ImGui::BeginCombo("##op", app::BuildOpLabel(part.op), ImGuiComboFlags_HeightLarge))
        {
            for (const auto op : app::BuildOps(*app::BuildColumn(proto, part.column)))
                if (ImGui::Selectable(app::BuildOpLabel(op), op == part.op))
                    part.op = op;
            ImGui::EndCombo();
        }

        // A filled-in value the column can't take shows red, and the row is left out.
        const auto values = app::BuildOpValues(part.op);
        const auto filled = values == 0 || !part.value.empty();
        const auto bad = filled && !app::BuildCondition(proto, part) && (values != 2 || !part.value2.empty());
        if (bad)
            ImGui::PushStyleColor(ImGuiCol_Text, IssueTextColour());
        if (values == 1)
        {
            ImGui::SameLine();
            InputString("##value", part.value, 14 * em, "value");
            ValueListButton(app, tab, state, static_cast<int>(i), false);
        }
        else if (values == 2)
        {
            ImGui::SameLine();
            InputString("##value", part.value, 7 * em, "from");
            ValueListButton(app, tab, state, static_cast<int>(i), false);
            ImGui::SameLine();
            ImGui::TextDisabled("and");
            ImGui::SameLine();
            InputString("##value2", part.value2, 7 * em, "to");
            ValueListButton(app, tab, state, static_cast<int>(i), true);
        }
        else if (values < 0)
        {
            ImGui::SameLine();
            InputString("##value", part.value, 22 * em, "values, separated by commas");
            ValueListButton(app, tab, state, static_cast<int>(i), false);
        }
        if (bad)
        {
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextColored(IssueTextColour(), "?");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Not a value of %s: this row is left out", column.Name().c_str());
        }
        DrawValueList(state);

        ImGui::SameLine();
        if (IconButton("##remove", "", Icon::Cross))
            remove = i;
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Delete this condition");
        // The next condition is added from the last one.
        if (i + 1 == state.parts.size())
        {
            ImGui::SameLine();
            if (IconButton("##add", "", Icon::Plus))
                add = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Add a condition (AND; click it to make it OR)");
        }
        ImGui::PopID();
    }
    if (remove < state.parts.size())
        state.parts.erase(state.parts.begin() + static_cast<std::ptrdiff_t>(remove));
    if (add || state.parts.empty())
    {
        app::BuildPart part;
        part.column = firstColumn;
        ResetValues(part, *app::BuildColumn(proto, firstColumn));
        state.parts.push_back(part);
    }

    // Live (no button labels): the caller applies what it builds as it changes.
    const auto text = app::BuildWhere(proto, state.parts);
    if (!addLabel)
    {
        built = text;
        return BuilderAction::None;
    }
    // What it builds and how many rows that matches.
    const auto& table = tab.Table();
    if (text != state.countedText || table.Version() != state.countedVersion)
    {
        state.countedText = text;
        state.countedVersion = table.Version();
        try
        {
            const app::Filter filter(text, table, app.CurrentCodepages());
            std::size_t matches = 0;
            for (std::size_t row = 0; row < table.Size(); ++row)
                matches += !table.Deleted(row) && filter.Match(table, row);
            state.count = std::to_string(matches) + " rows";
        }
        catch (const std::exception& error)
        {
            state.count = error.what();
        }
    }
    auto action = BuilderAction::None;
    ImGui::SameLine();
    ImGui::BeginDisabled(text.empty());
    if (replaceLabel && ImGui::Button(replaceLabel))
        action = BuilderAction::Replace;
    if (replaceLabel)
        ImGui::SameLine();
    if (ImGui::Button(addLabel))
        action = BuilderAction::Add;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (text.empty())
        ImGui::TextDisabled("Fill in a value to build a condition.");
    else
        ImGui::TextDisabled("%s  ->  %s", text.c_str(), state.count.c_str());
    if (action != BuilderAction::None)
        built = text;
    return action;
}

}
