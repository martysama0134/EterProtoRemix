#pragma once

#include <eterproto/Model.h>

#include <string_view>

namespace eterproto::app {

// What a flag token does in game (the common server sources; a server may differ), or empty when unknown. A mob's AI
// flags and its immunities share some names (REFLECT, FALL): the column tells them apart.
std::string_view TokenHelp(const Column& column, std::string_view token);

}
