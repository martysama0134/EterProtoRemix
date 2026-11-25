#pragma once

#include "Profiles.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace eterproto::app {

enum class ProtoFileKind
{
    Unknown,
    Folder,
    Binary,   // a packed item_proto (MIPX) or mob_proto (MMPT), whatever its name
    Text,     // a proto txt (item_proto.txt, item_proto (1).txt, ...): three or more columns
    Names,    // a names file (item_names.txt, ...): vnum and name
};

struct ProtoFileInfo
{
    ProtoFileKind kind = ProtoFileKind::Unknown;
    std::string proto;   // "item" or "mob" when the file name says which; empty otherwise
};

// Binaries by their first four bytes; other files by their first line: two tab-separated cells make a names file, three
// or more a proto txt. "item" or "mob" in the file name picks the proto.
ProtoFileInfo IdentifyProtoFile(const std::filesystem::path& path);

// The proto a txt holds: guess (from the file name) when it names one of the schema's protos, else the one whose txt
// header the file has. nullptr when neither.
const Proto* ProtoOfText(const Schema& schema, const std::filesystem::path& file, const std::string& guess);

// The names file that goes with a proto txt: dir/<namesFile>, or for a txt named like item_proto (1).txt the
// item_names (1).txt next to it when that exists.
std::filesystem::path NamesFileFor(const std::filesystem::path& txt, const Proto& proto);

struct BinaryProfile
{
    std::string ref;             // what LoadProfileSchema takes
    std::uint32_t stride = 0;    // the record size in the file
    std::string note;            // why the preferred profile was passed over when it doesn't exist; empty otherwise
};

// The profile to read a binary with: preferred (the folder's) when one of its layouts has the file's record size, else
// a profile whose own layout has that size, else any profile that reads it. nullopt when
// none does.
std::optional<BinaryProfile> PickBinaryProfile(const std::filesystem::path& file, const std::string& proto, const std::string& preferred,
    const ProfileSearch& search);

}
