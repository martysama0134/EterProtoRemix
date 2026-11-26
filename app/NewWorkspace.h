#pragma once

#include <eterproto/Schema.h>

#include <filesystem>
#include <string>
#include <vector>

namespace eterproto::app {

// GUI File > New workspace: the txt (just the header) and names files of the protos, and an eterproto.json naming the
// profile when the folder has none (one that names another profile refuses). Nothing is written when one of those files
// is already there. Creates dir if needed; returns the files written.
std::vector<std::filesystem::path> CreateWorkspace(const std::filesystem::path& dir, const std::vector<const Proto*>& protos,
    const std::string& profileRef);

}
