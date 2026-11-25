#include "stdafx.h"
#include "ProtoReader.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

void _sys_err(const char* func, int line, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    std::fprintf(stderr, "[%s:%d] ", func, line);
    std::vfprintf(stderr, format, args);
    std::fputc('\n', stderr);
    va_end(args);
}

void sys_log(unsigned int, const char*, ...)
{
}

// Same body as libthecore/src/utils.c: ProtoReader.cpp clamps item SIZE with it.
int MINMAX(int min, int value, int max)
{
    const int tv = min > value ? min : value;
    return max < tv ? max : tv;
}

namespace
{

template <class T, class Reader>
bool Dump(const std::string& protoFile, const std::string& namesFile, const std::string& outFile, Reader reader)
{
    std::map<int, const char*> names;
    cCsvTable nameData;
    if (nameData.Load(namesFile.c_str(), '\t'))
    {
        nameData.Next();
        while (nameData.Next())
            if (nameData.ColCount() >= 2)
                names[atoi(nameData.AsStringByIndex(0))] = nameData.AsStringByIndex(1);
    }

    cCsvTable data;
    if (!data.Load(protoFile.c_str(), '\t'))
        return false;
    data.Next();

    std::vector<T> rows(data.m_File.GetRowCount() - 1);
    std::memset(rows.data(), 0, sizeof(T) * rows.size());
    std::size_t index = 0;
    while (data.Next())
        reader(&rows[index++], data, names);

    auto* const out = std::fopen(outFile.c_str(), "wb");
    if (!out)
        return false;
    const std::uint32_t header[2] = { static_cast<std::uint32_t>(rows.size()), static_cast<std::uint32_t>(sizeof(T)) };
    std::fwrite(header, sizeof(header), 1, out);
    std::fwrite(rows.data(), sizeof(T), rows.size(), out);
    std::fclose(out);
    return true;
}

}

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::fprintf(stderr, "usage: ProtoDump <conf dir> <out dir>\n");
        return 1;
    }
    const std::string conf = argv[1];
    const std::string out = argv[2];
    const auto mobOk = Dump<TMobTable>(conf + "/mob_proto.txt", conf + "/mob_names.txt", out + "/mob.bin", Set_Proto_Mob_Table);
    const auto itemOk = Dump<TItemTable>(conf + "/item_proto.txt", conf + "/item_names.txt", out + "/item.bin", Set_Proto_Item_Table);
    return mobOk && itemOk ? 0 : 2;
}
