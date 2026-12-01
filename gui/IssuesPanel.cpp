#include "IssuesPanel.h"

#include "App.h"
#include "Theme.h"

#include <imgui.h>

#include <string>

namespace eterproto::gui {

void DrawIssues(App& app, ProtoTab& tab, bool& open)
{
    const auto* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize({ 720, 360 }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos({ viewport->WorkPos.x + viewport->WorkSize.x - 740, viewport->WorkPos.y + viewport->WorkSize.y - 400 }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(1.0f);
    const auto title = "Issues: " + PathToUtf8(tab.source->TextFile().filename()) + " (" + std::to_string(tab.issues.size()) + ")###issues";
    if (!ImGui::Begin(title.c_str(), &open))
    {
        ImGui::End();
        return;
    }
    if (tab.issues.empty())
        ImGui::TextDisabled("No issues.");
    else if (ImGui::BeginTable("issues", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
    {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Row", ImGuiTableColumnFlags_WidthFixed, 110);
        ImGui::TableSetupColumn("Column", ImGuiTableColumnFlags_WidthFixed, 150);
        ImGui::TableSetupColumn("Issue", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 80);
        ImGui::TableHeadersRow();
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(tab.issues.size()));
        auto jump = kNoColumn;
        while (clipper.Step())
        {
            for (auto i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                const auto& issue = tab.issues[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::PushID(i);
                std::string where;
                if (issue.row != kNoColumn && tab.proto->key != kNoColumn)
                    where = tab.proto->columns[tab.proto->key].Name() + " " + tab.Table().FormatCell(issue.row, tab.proto->key);
                else if (issue.fileLine != 0)
                    where = "line " + std::to_string(issue.fileLine);
                else
                    where = "file";
                if (ImGui::Selectable(where.c_str(), tab.current == issue.row && issue.row != kNoColumn, ImGuiSelectableFlags_SpanAllColumns) && issue.row != kNoColumn)
                    jump = issue.row;
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(issue.columnName.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(issue.message.c_str());
                ImGui::TableSetColumnIndex(3);
                if (issue.warning)
                    ImGui::TextDisabled("warning");
                else
                    ImGui::TextColored(IssueTextColour(), issue.live ? "edit" : "error");
            }
        }
        ImGui::EndTable();
        if (jump != kNoColumn)
            app.JumpTo(tab, jump);
    }
    ImGui::End();
}

}
