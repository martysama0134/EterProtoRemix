#pragma once

#include <eterproto/Json.h>
#include <eterproto/Schema.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace eterproto::app {

// A profile that cannot be found or whose extends chain loops. The schema it names may still be fine.
class ProfileError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

inline constexpr std::string_view kDefaultProfile = "r156";

// Where profile names are looked up: <baseDir>\schemas, <workspace>\schemas, <exeDir>\schemas, then the built-ins.
// baseDir is the folder of the eterproto.json that named the profile (the cwd for --schema); relative paths start there.
struct ProfileSearch
{
    std::filesystem::path baseDir;
    std::filesystem::path workspace;
    std::filesystem::path exeDir;
};

struct ProfileId
{
    std::string name;            // file stem or built-in name
    std::filesystem::path file;  // empty for a built-in
    bool builtin = false;

    // The name for a built-in, the file path otherwise.
    std::string Label() const;
};

struct LoadedProfile
{
    ProfileId id;
    std::vector<ProfileId> chain; // id first, then what it extends, outermost last
    std::string description;
    Json document;                // the merged schema JSON, without "extends"
};

struct ProfileListing
{
    ProfileId id;
    std::string label;            // "standard", "2026"; empty when the profile file gives none
    std::string description;
    std::string structs;          // what the profile writes, by size: "item r207, mob r292"; empty when it writes no binary
    bool shadowed = false;        // a profile with the same name earlier in the search order wins
};

// nameOrPath: a path (has / or \ or ends with .json, relative to search.baseDir), "builtin:<name>", or a name.
ProfileId ResolveProfile(std::string_view nameOrPath, const ProfileSearch& search);
LoadedProfile LoadProfile(std::string_view nameOrPath, const ProfileSearch& search);
// Schema errors are prefixed with the chain, e.g. "x.json (extends r156): protos.mob...".
Schema LoadProfileSchema(std::string_view nameOrPath, const ProfileSearch& search, LoadedProfile* info = nullptr);
std::vector<ProfileListing> ListProfiles(const ProfileSearch& search);
// "r207 (2026)", or the bare name for a profile without a label.
std::string ProfileDisplayName(const ProfileListing& listing);

}
