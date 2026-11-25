#include "stdafx.h"

#include "ProtoReader.h"
#include "ItemProto.gen.h"
#include "MobProto.gen.h"

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{

std::vector<std::string_view> RowCells(const cCsvTable& table)
{
    std::vector<std::string_view> cells;
    cells.reserve(table.ColCount());
    for (size_t i = 0; i < table.ColCount(); ++i)
        cells.emplace_back(table.AsStringByIndex(i));
    return cells;
}

auto NameLookup(const std::map<int, const char*>& names)
{
    return [&names](std::uint32_t vnum) -> std::optional<std::string_view> {
        const auto it = names.find(static_cast<int>(vnum));
        if (it == names.end())
            return std::nullopt;
        return std::string_view(it->second);
    };
}

std::string_view Vnum(const std::vector<std::string_view>& cells)
{
    return cells.empty() ? std::string_view{} : cells.front();
}

void LogIssues(eterproto::IssueLog& log, const eterproto::Context& ctx, const char* source, std::string_view vnum)
{
    log.Report(ctx, source, vnum, [](const std::string& line) { sys_err("%s", line.c_str()); });
}

}

bool Set_Proto_Mob_Table(TMobTable* mobTable, const cCsvTable& csvTable, const std::map<int, const char*>& nameMap)
{
    static eterproto::IssueLog log;
    eterproto::Context ctx(true);
    const auto cells = RowCells(csvTable);
    const auto result = eterproto::ReadServerRow(eterproto_gen::mob::GetProto(), cells, NameLookup(nameMap), *mobTable, ctx, eterproto_gen::mob::Store);
    LogIssues(log, ctx, "mob_proto.txt", Vnum(cells));
    if (result != eterproto::ServerRead::Stored)
        return false;

    sys_log(0, "MOB #%-5d %-24s level: %-3u rank: %u empire: %d", mobTable->dwVnum, mobTable->szLocaleName, mobTable->bLevel, mobTable->bRank, mobTable->bEmpire);
    return true;
}

bool Set_Proto_Item_Table(TItemTable* itemTable, const cCsvTable& csvTable, const std::map<int, const char*>& nameMap)
{
    static eterproto::IssueLog log;
    eterproto::Context ctx(true);
    const auto cells = RowCells(csvTable);
    const auto result = eterproto::ReadServerRow(eterproto_gen::item::GetProto(), cells, NameLookup(nameMap), *itemTable, ctx, eterproto_gen::item::Store);
    if (result == eterproto::ServerRead::Fatal)
    {
        sys_err("ItemProto Reading Failed : %s", eterproto::DescribeAt(ctx.StopIssue(), "item_proto.txt", Vnum(cells)).c_str());
        exit(1);
    }
    LogIssues(log, ctx, "item_proto.txt", Vnum(cells));
    return result == eterproto::ServerRead::Stored;
}
