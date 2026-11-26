#include "NewWorkspace.h"

#include "Commands.h"
#include "Config.h"
#include "Profiles.h"
#include "Workspace.h"
#include "WorkspaceConfig.h"

#include <eterproto/File.h>
#include <eterproto/Json.h>

#include <stdexcept>
#include <system_error>
#include <utility>

namespace eterproto::app {

std::vector<std::filesystem::path> CreateWorkspace(const std::filesystem::path& dir, const std::vector<const Proto*>& protos,
    const std::string& profileRef)
{
    std::vector<std::pair<std::filesystem::path, std::string>> files;
    for (const auto* const proto : protos)
    {
        files.emplace_back(dir / PathFromUtf8(proto->txtFile), RenderText(*proto, {}));
        if (proto->locale != kNoColumn)
            files.emplace_back(dir / PathFromUtf8(proto->namesFile), RenderNames(*proto, {}));
    }
    std::error_code ec;
    for (const auto& file : files)
        if (std::filesystem::exists(file.first, ec))
            throw std::runtime_error(PathToUtf8(file.first.filename()) + " is already there; pick an empty folder");

    // The folder must reopen with this profile: an eterproto.json there that names another one is a different workspace.
    const auto config = dir / L"eterproto.json";
    auto writeSchema = true;
    if (const auto text = ReadFile(config))
    {
        if (Json::Parse(*text).Find("schema"))
        {
            const auto workspace = ResolveWorkspace(dir, dir, std::nullopt, std::nullopt);
            const auto there = ResolveProfile(workspace.ref, workspace.search);
            const auto wanted = ResolveProfile(profileRef, workspace.search);
            const auto same = there.builtin || wanted.builtin ? there.builtin == wanted.builtin && there.name == wanted.name
                                                              : std::filesystem::equivalent(there.file, wanted.file, ec);
            if (!same)
                throw std::runtime_error("eterproto.json there uses profile " + there.name + "; pick " + there.name + " or another folder");
            writeSchema = false;
        }
    }

    std::vector<std::filesystem::path> written;
    for (const auto& [file, content] : files)
    {
        if (!WriteOutput(file, content))
            throw std::runtime_error("cannot write " + PathToUtf8(file));
        written.push_back(file);
    }
    if (writeSchema)
    {
        SetWorkspaceSchema(config, profileRef);
        written.push_back(config);
    }
    return written;
}

}
