#include "MassUpdate.h"

#include "App.h"

#include <eterproto/TextRow.h>

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <string_view>

namespace eterproto::gui {
namespace {

bool EqualsNoCase(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return (x >= 'a' && x <= 'z' ? x - 32 : x) == (y >= 'a' && y <= 'z' ? y - 32 : y);
    });
}

bool Numeric(Kind kind)
{
    return kind == Kind::Number || kind == Kind::Real;
}

std::string ValueText(const App& app, const ProtoTab& tab, std::size_t row, std::size_t column, const Value& value, const app::Unknown& unknown)
{
    const auto& c = tab.proto->columns[column];
    if (c.kind == Kind::Text || c.kind == Kind::LocaleName)
        return app::DecodeToUtf8(value.text, const_cast<App&>(app).CurrentCodepages().For(c.kind));
    if (!unknown.empty() && c.kind != Kind::Flags)
        return unknown.front();
    std::string out;
    if (unknown.empty() || value.number != 0)
        WriteCell(c, tab.Table().At(row), value, out);
    for (const auto& name : unknown)
        out += (out.empty() ? "" : c.style.join) + name;
    return out;
}

// The statement again, coloured: keywords, columns, literals.
void ColouredStatement(const Proto& proto, std::string_view text)
{
    static constexpr std::string_view kKeywords[] = { "UPDATE", "SET", "WHERE", "AND", "OR", "NOT", "IN", "BETWEEN", "HAS", "LIKE", "MIN", "MAX", "ROUND", "FLOOR", "CEIL" };
    const ImVec4 keyword(0.78f, 0.57f, 0.92f, 1.0f);
    const ImVec4 column(1.0f, 0.8f, 0.42f, 1.0f);
    const ImVec4 literal(0.76f, 0.91f, 0.55f, 1.0f);
    const ImVec4 plain(0.81f, 0.89f, 1.0f, 1.0f);
    std::size_t i = 0;
    auto first = true;
    const auto piece = [&](std::string_view part, const ImVec4& colour) {
        if (!first)
            ImGui::SameLine(0, 0);
        first = false;
        ImGui::TextColored(colour, "%.*s", static_cast<int>(part.size()), part.data());
    };
    while (i < text.size())
    {
        const auto c = text[i];
        auto end = i + 1;
        if (c == '\'' || c == '"')
        {
            while (end < text.size() && text[end] != c)
                ++end;
            end = std::min(end + 1, text.size());
            const auto part = text.substr(i, end - i);
            auto isColumn = false;
            if (c == '"')
                for (const auto& col : proto.columns)
                    isColumn = isColumn || EqualsNoCase(col.Name(), part.substr(1, part.size() > 1 ? part.size() - 2 : 0));
            piece(part, c == '"' && isColumn ? column : literal);
        }
        else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_')
        {
            while (end < text.size() && ((text[end] >= 'A' && text[end] <= 'Z') || (text[end] >= 'a' && text[end] <= 'z') || (text[end] >= '0' && text[end] <= '9') || text[end] == '_'))
                ++end;
            const auto word = text.substr(i, end - i);
            auto colour = plain;
            for (const auto k : kKeywords)
                if (EqualsNoCase(word, k))
                    colour = keyword;
            for (const auto& col : proto.columns)
                if (EqualsNoCase(word, col.label) || EqualsNoCase(word, col.field))
                    colour = column;
            piece(word, colour);
        }
        else if ((c >= '0' && c <= '9') || c == '.')
        {
            while (end < text.size() && ((text[end] >= '0' && text[end] <= '9') || text[end] == '.'))
                ++end;
            piece(text.substr(i, end - i), literal);
        }
        else
        {
            while (end < text.size() && !((text[end] >= 'A' && text[end] <= 'Z') || (text[end] >= 'a' && text[end] <= 'z') || text[end] == '_' || text[end] == '\'' || text[end] == '"' || (text[end] >= '0' && text[end] <= '9')))
                ++end;
            piece(text.substr(i, end - i), plain);
        }
        i = end;
    }
}

}

void MassUpdate::ResetForm(const ProtoTab& tab)
{
    formProto_ = tab.proto;
    form_ = {};
    form_.column = app::DefaultFormColumn(*tab.proto);
    formDriven_ = true;
    builtFrom_ = "\x01";
}

void MassUpdate::BuildStatement(const ProtoTab& tab)
{
    form_.value = value_;
    builtFrom_ = scope_ == Scope::Filtered ? tab.condition : std::string();
    const auto text = app::FormStatement(*tab.proto, form_, builtFrom_);
    const auto length = std::min(text.size(), sizeof statement_ - 1);
    std::memcpy(statement_, text.data(), length);
    statement_[length] = 0;
}

void MassUpdate::Recompute(App& app)
{
    const std::string text = statement_;
    std::size_t selection = 0;
    ProtoTab* target = nullptr;
    // A failing statement is not retried every frame; editing it (or Preview) tries again.
    if (error_ && text == computedFor_)
        return;
    try
    {
        if (text.find_first_not_of(" \t") == std::string::npos)
        {
            status_.clear();
            error_ = false;
            update_.reset();
            preview_.reset();
            computedFor_ = text;
            return;
        }
        const auto name = app::StatementProto(text);
        for (auto& tab : app.Tabs())
            if (tab.proto->name == name)
                target = &tab;
        if (!target)
            throw app::StatementError(8, "no " + name + "_proto tab is open");
        // "filtered rows" means the rows the grid shows, which "changed only" narrows beyond what a WHERE can say.
        std::vector<char> shown;
        const std::vector<char>* scope = nullptr;
        if (scope_ == Scope::Selected)
            scope = &target->selected;
        else if (target->changedOnly)
        {
            shown.assign(target->Table().Size(), 0);
            for (const auto row : target->view)
                shown[row] = 1;
            scope = &shown;
        }
        selection = std::hash<std::string_view>{}(scope ? std::string_view(scope->data(), scope->size()) : std::string_view{});
        selection ^= (static_cast<std::size_t>(app.CurrentCodepages().locale) << 1) ^ (scope_ == Scope::Selected ? 0x9e3779b9u : 0u);
        if (text == computedFor_ && target == target_ && target->Table().Version() == computedVersion_ && selection == computedSelection_)
            return;
        computedFor_ = text;
        target_ = target;
        computedVersion_ = target->Table().Version();
        computedSelection_ = selection;
        error_ = false;
        update_.emplace(text, target->Table(), app.CurrentCodepages());
        preview_ = update_->Plan(target->Table(), scope);
        status_ = "ok: " + std::to_string(update_->AssignmentCount()) + (update_->AssignmentCount() == 1 ? " assignment, " : " assignments, ") + std::to_string(preview_->rowsMatched)
            + " rows match";
        if (scope_ == Scope::Selected)
            status_ += " (selected rows only)";
        else if (target->changedOnly)
            status_ += " (changed rows shown in the grid only)";
        rows_.clear();
        columns_.clear();
        for (std::size_t i = 0; i < preview_->changes.size(); ++i)
        {
            const auto& change = preview_->changes[i];
            if (rows_.empty() || rows_.back().first != change.row)
                rows_.push_back({ change.row, {} });
            rows_.back().second.push_back(i);
            if (std::find(columns_.begin(), columns_.end(), change.column) == columns_.end())
                columns_.push_back(change.column);
        }
    }
    catch (const app::StatementError& error)
    {
        computedFor_ = text;
        computedVersion_ = target ? target->Table().Version() : static_cast<std::size_t>(-1);
        computedSelection_ = selection;
        target_ = target;
        update_.reset();
        preview_.reset();
        error_ = true;
        status_ = "column " + std::to_string(error.Position()) + ": " + error.what();
    }
}

void MassUpdate::DrawForm(App& app, ProtoTab& tab)
{
    const auto& proto = *tab.proto;
    auto changed = false;
    const auto em = ImGui::GetFontSize();

    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Column");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(12 * em);
    if (ImGui::BeginCombo("##column", proto.columns[form_.column].Name().c_str(), ImGuiComboFlags_HeightLarge))
    {
        // Number columns first: they are what mass updates are for.
        for (const auto pass : { 0, 1 })
        {
            for (std::size_t i = 0; i < proto.columns.size(); ++i)
            {
                const auto& c = proto.columns[i];
                if (i == proto.key || c.kind == Kind::Flags || (!c.InText() && c.kind != Kind::LocaleName) || Numeric(c.kind) != (pass == 0))
                    continue;
                if (ImGui::Selectable(c.Name().c_str(), form_.column == i))
                {
                    form_.column = i;
                    changed = true;
                }
            }
            if (pass == 0)
                ImGui::Separator();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const auto radio = [&](const char* label, bool active) {
        const auto pressed = ImGui::RadioButton(label, active);
        ImGui::SameLine();
        return pressed;
    };
    if (radio("x multiply", form_.op == app::FormOp::Multiply))
        form_.op = app::FormOp::Multiply, changed = true;
    if (radio("+ add", form_.op == app::FormOp::Add))
        form_.op = app::FormOp::Add, changed = true;
    if (radio("= set", form_.op == app::FormOp::Set))
        form_.op = app::FormOp::Set, changed = true;
    if (radio("% percent", form_.op == app::FormOp::Percent))
        form_.op = app::FormOp::Percent, changed = true;
    ImGui::SetNextItemWidth(6 * em);
    changed |= ImGui::InputText("##value", value_, sizeof value_);
    ImGui::SameLine();
    ImGui::TextDisabled("round");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(6 * em);
    static constexpr const char* kRound[] = { "nearest", "down", "up" };
    auto round = static_cast<int>(form_.round);
    if (ImGui::Combo("##round", &round, kRound, 3))
        form_.round = static_cast<app::FormRound>(round), changed = true;

    ImGui::TextDisabled("on");
    ImGui::SameLine();
    const auto selected = static_cast<std::size_t>(std::count(tab.selected.begin(), tab.selected.end(), 1));
    if (radio(("filtered rows (" + std::to_string(tab.view.size()) + ")").c_str(), scope_ == Scope::Filtered))
        scope_ = Scope::Filtered, changed = true;
    if (radio(("selected rows (" + std::to_string(selected) + ")").c_str(), scope_ == Scope::Selected))
        scope_ = Scope::Selected, changed = true;
    changed |= ImGui::Checkbox("skip rows where the value is 0", &form_.skipZero);
    if (changed)
        formDriven_ = true;
    if (formDriven_ && (changed || builtFrom_ != (scope_ == Scope::Filtered ? tab.condition : std::string())))
        BuildStatement(tab);

    if (proto.name == "mob" && proto.columns[form_.column].label == "EXP")
        ImGui::TextDisabled("The game caps EXP per kill (GiveExp: MIN(GetNextExp()/10, exp)). Apply on the server: restart db+game, or /reload p.");
    (void)app;
}

void MassUpdate::DrawStatement(App& app)
{
    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 16);
    if (error_)
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.9f, 0.3f, 0.3f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    if (ImGui::InputText("##statement", statement_, sizeof statement_))
        formDriven_ = false;
    ImGui::PopStyleVar();
    if (error_)
        ImGui::PopStyleColor();
    ImGui::SameLine();
    const auto& history = app.Prefs().history;
    const auto pick = [&](const std::string& line) {
        const auto length = std::min(line.size(), sizeof statement_ - 1);
        std::memcpy(statement_, line.data(), length);
        statement_[length] = 0;
        formDriven_ = false;
    };
    if (ImGui::BeginCombo("##history", "History", ImGuiComboFlags_NoPreview | ImGuiComboFlags_HeightLarge))
    {
        if (const auto* const tab = app.ActiveTab())
        {
            ImGui::SeparatorText("Examples");
            for (const auto& example : app::StatementExamples(tab->Table(), app.CurrentCodepages()))
            {
                if (ImGui::Selectable((example.note + "##" + example.statement).c_str()))
                    pick(example.statement);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", example.statement.c_str());
            }
        }
        ImGui::SeparatorText("History");
        if (history.empty())
            ImGui::TextDisabled("Applied statements show up here.");
        for (const auto& line : history)
            if (ImGui::Selectable(line.c_str()))
                pick(line);
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Examples, history");
    ImGui::SameLine();
    if (ImGui::Button("Where..."))
        ImGui::OpenPopup("##wherebuilder");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Build the statement's WHERE from lists: column, operator, values picked from the data");
    if (ImGui::BeginPopup("##wherebuilder"))
    {
        if (auto* const tab = app.ActiveTab())
        {
            ImGui::TextDisabled("Conditions on %s, added to the statement's WHERE with AND", tab->proto->name.c_str());
            std::string built;
            if (DrawConditionBuilder(app, *tab, where_, built, nullptr, "Add to WHERE") != BuilderAction::None)
            {
                const auto statement = app::AddWhere(statement_, built);
                if (statement.size() < sizeof statement_)
                {
                    std::memcpy(statement_, statement.c_str(), statement.size() + 1);
                    formDriven_ = false;
                }
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }

    if (const auto* const tab = app.ActiveTab())
        ColouredStatement(*(target_ ? target_->proto : tab->proto), statement_);
    if (error_)
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", status_.c_str());
    else if (!status_.empty())
        ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.55f, 1.0f), "%s", status_.c_str());
}

void MassUpdate::DrawPreview(App& app)
{
    const auto canApply = preview_ && update_ && target_ && !preview_->changes.empty();
    if (ImGui::Button("Preview"))
        computedFor_ = "\x01";
    ImGui::SameLine();
    ImGui::BeginDisabled(!canApply);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.45f, 0.78f, 1.0f));
    const auto applyKey = canApply && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Enter);
    if (ImGui::Button("Apply") || applyKey)
        app.Guard([&] {
            update_->Apply(target_->Table(), *preview_);
            app.Prefs().AddHistory(statement_);
            app.Prefs().Save();
            computedFor_ = "\x01";
        });
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (preview_)
        ImGui::TextDisabled("%zu rows, %zu cells change, %zu clamped. Apply (Ctrl+Enter) is one undo step; Ctrl+S saves with a .bak copy.", rows_.size(), preview_->changes.size(), preview_->clampedCount);
    else
        ImGui::TextDisabled("Nothing is written until Apply.");

    if (!preview_ || !target_ || rows_.empty())
        return;
    const auto& tab = *target_;
    const auto& proto = *tab.proto;
    const auto columns = static_cast<int>(2 + columns_.size());
    if (!ImGui::BeginTable("preview", columns, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable))
        return;
    ImGui::TableSetupScrollFreeze(2, 1);
    ImGui::TableSetupColumn(proto.key != kNoColumn ? proto.columns[proto.key].Name().c_str() : "row", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6);
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 11);
    for (const auto column : columns_)
        ImGui::TableSetupColumn(proto.columns[column].Name().c_str(), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 13);
    ImGui::TableHeadersRow();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows_.size()));
    while (clipper.Step())
    {
        for (auto i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            const auto& [row, changes] = rows_[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(proto.key != kNoColumn ? tab.Table().FormatCell(row, proto.key).c_str() : std::to_string(row + 1).c_str());
            ImGui::TableSetColumnIndex(1);
            const auto nameColumn = proto.locale != kNoColumn ? proto.locale : proto.localeFallback;
            if (nameColumn != kNoColumn)
                ImGui::TextUnformatted(app.Display(tab, row, nameColumn).c_str());
            for (const auto index : changes)
            {
                const auto& change = preview_->changes[index];
                const auto at = std::find(columns_.begin(), columns_.end(), change.column) - columns_.begin();
                ImGui::TableSetColumnIndex(static_cast<int>(2 + at));
                const auto before = ValueText(app, tab, row, change.column, change.before, change.unknownBefore);
                const auto after = ValueText(app, tab, row, change.column, change.after, change.unknownAfter);
                ImGui::TextDisabled("%s", before.c_str());
                const auto min = ImGui::GetItemRectMin();
                const auto max = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddLine({ min.x, (min.y + max.y) / 2 }, { max.x, (min.y + max.y) / 2 }, IM_COL32(150, 150, 150, 255));
                ImGui::SameLine();
                ImGui::TextDisabled("->");
                ImGui::SameLine();
                if (change.clamped)
                    ImGui::TextColored(ImVec4(1.0f, 0.42f, 0.42f, 1.0f), "%s (clamped)", after.c_str());
                else
                    ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.4f, 1.0f), "%s", after.c_str());
            }
        }
    }
    ImGui::EndTable();
}

void MassUpdate::Reset()
{
    formProto_ = nullptr;
    target_ = nullptr;
    update_.reset();
    preview_.reset();
    rows_.clear();
    columns_.clear();
    computedFor_ = "\x01";
    error_ = false;
    status_.clear();
}

void MassUpdate::Draw(App& app, bool& open)
{
    auto* const tab = app.ActiveTab();
    if (!tab)
        return;
    const auto* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize({ viewport->WorkSize.x * 0.75f, viewport->WorkSize.y * 0.7f }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({ viewport->WorkPos.x + viewport->WorkSize.x * 0.125f, viewport->WorkPos.y + viewport->WorkSize.y * 0.15f }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    if (!ImGui::Begin(("Mass update (" + tab->proto->name + "_proto)###mass").c_str(), &open))
    {
        ImGui::End();
        return;
    }
    if (formProto_ != tab->proto)
    {
        ResetForm(*tab);
        BuildStatement(*tab);
    }
    ImGui::SeparatorText("A) Form: column, operation, value; the scope is the current filter or the selected rows");
    DrawForm(app, *tab);
    ImGui::SeparatorText("B) Statement: typed like SQL, one proto only; the form above fills it in");
    DrawStatement(app);
    Recompute(app);
    ImGui::SeparatorText("Preview: old -> new, clamped values red");
    DrawPreview(app);
    ImGui::End();
}

}
