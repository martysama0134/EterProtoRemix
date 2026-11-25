#pragma once

#include <cstdint>

#pragma pack(push, 1)
struct FixtureLimit
{
    std::uint8_t bType;
    long lValue;
};

struct FixtureServerItem
{
    std::uint32_t dwVnum;
    std::uint32_t dwVnumRange;
    char szName[25];
    char szLocaleName[25];
    std::uint8_t bType;
    std::uint8_t bSubType;
    std::uint8_t bSize;
    std::uint32_t dwAntiFlags;
    std::uint32_t dwGold;
    FixtureLimit aLimits[1];
    std::int32_t alValues[2];
    short sAddonType;
    char cLimitIndex;
};
#pragma pack(pop)
