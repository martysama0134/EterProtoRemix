#pragma once

#include <filesystem>
#include <string_view>

namespace eterproto::app {

// Sets "schema" in a workspace eterproto.json, creating the file if needed and keeping every other key in its place.
// A file that cannot be read, parsed or replaced is left as it was and throws ConfigError.
void SetWorkspaceSchema(const std::filesystem::path& file, std::string_view ref);

}
