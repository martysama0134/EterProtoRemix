#pragma once

#include "Config.h"
#include "Profiles.h"

#include <filesystem>
#include <optional>
#include <string>

namespace eterproto::app {

// %USERPROFILE%, or empty when it is not set.
std::filesystem::path UserProfileDir();

// The settings and profile a folder uses, as the CLI and the GUI both resolve them.
struct Workspace
{
    AppConfig config;
    ProfileSearch search;
    std::string ref;          // what LoadProfileSchema gets: --schema, "schema", or builtin:<default>
    bool defaulted = false;   // no --schema and no "schema" anywhere
    bool detected = false;    // defaulted, and the folder's txt headers picked a built-in other than the default
};

// Layers %USERPROFILE%, the exe folder, cwd, in and explicitConfig; schemaArg (--schema) wins over "schema". With
// neither, the default built-in, or the built-in whose headers the txt files in `in` have when the default's don't.
Workspace ResolveWorkspace(const std::filesystem::path& cwd, const std::filesystem::path& in,
    const std::optional<std::filesystem::path>& explicitConfig, const std::optional<std::string>& schemaArg);

// How a workspace eterproto.json should name a profile: its name when that name finds the same profile from the
// folder, builtin:<name> for a built-in another file shadows, otherwise its path (relative to the folder when inside).
std::string ProfileReference(const ProfileId& id, const ProfileSearch& search, const std::filesystem::path& folder);

// nullopt when proto's txt file in dir is missing or starts with the header the profile expects; otherwise why not.
std::optional<std::string> TextHeaderMismatch(const Proto& proto, const std::filesystem::path& dir);
// The same for one txt file, whatever its name.
std::optional<std::string> TextFileHeaderMismatch(const Proto& proto, const std::filesystem::path& file);

}
