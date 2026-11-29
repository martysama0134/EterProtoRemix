#pragma once

#include <filesystem>
#include <string_view>

namespace eterproto::app {

// Sets "schema" in a workspace eterproto.json, creating the file if needed and keeping every other key in its place.
// A file that cannot be read, parsed or replaced is left as it was and throws ConfigError.
void SetWorkspaceSchema(const std::filesystem::path& file, std::string_view ref);

// Appends folder to "countries" in a workspace eterproto.json when that key is a list without it; true when it did.
// No file, no key, or "countries": true / false: nothing changes (false). Same errors as SetWorkspaceSchema.
bool AddWorkspaceCountry(const std::filesystem::path& file, std::string_view folder);

}
