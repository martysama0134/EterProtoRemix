#include "Workspace.h"

#include "Subprocess.h"

#include <eterproto/File.h>
#include <eterproto/ProtoFile.h>
#include <eterproto/Text.h>
#include <eterproto/TextRow.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <span>
#include <system_error>
#include <vector>

namespace eterproto::app {

std::filesystem::path UserProfileDir()
{
    // Returns the size needed, terminator included, when the buffer is too small.
    std::wstring profile(MAX_PATH, L'\0');
    auto length = GetEnvironmentVariableW(L"USERPROFILE", profile.data(), static_cast<DWORD>(profile.size()));
    if (length >= profile.size())
    {
        profile.resize(length);
        length = GetEnvironmentVariableW(L"USERPROFILE", profile.data(), static_cast<DWORD>(profile.size()));
    }
    if (length == 0 || length >= profile.size())
        return {};
    profile.resize(length);
    return profile;
}

namespace {

// The built-in whose headers dir's txt files have, when the default's don't: a folder of r207 txt files saved from a
// packed file (or written by another tool with the same headers) opens with r207 although no eterproto.json says so.
std::optional<std::string> BuiltinByHeaders(const std::filesystem::path& dir)
{
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec))
        return std::nullopt;
    const auto fits = [&](const std::string& name) {
        const auto schema = LoadProfileSchema("builtin:" + name, {});
        auto any = false;
        for (const auto& proto : schema.Protos())
        {
            if (!std::filesystem::is_regular_file(dir / std::filesystem::path(std::u8string(proto.txtFile.begin(), proto.txtFile.end())), ec))
                continue;
            if (TextHeaderMismatch(proto, dir))
                return false;
            any = true;
        }
        return any;
    };
    const std::string fallback(kDefaultProfile);
    if (fits(fallback))
        return std::nullopt;
    std::vector<std::string> fitting;
    for (const auto& listing : ListProfiles({}))
        if (listing.id.builtin && listing.id.name != fallback && fits(listing.id.name))
            fitting.push_back(listing.id.name);
    if (fitting.empty())
        return std::nullopt;
    // Several with the same headers (r199, r207): the one whose own struct has the record size of a packed file here.
    if (fitting.size() > 1)
        for (const auto& name : fitting)
        {
            const auto schema = LoadProfileSchema("builtin:" + name, {});
            for (const auto& proto : schema.Protos())
            {
                if (!proto.binary || !proto.binary->layout)
                    continue;
                const auto content = ReadFile(dir / std::filesystem::path(std::u8string(proto.binary->file.begin(), proto.binary->file.end())));
                if (!content)
                    continue;
                try
                {
                    const auto bytes = std::as_bytes(std::span(*content));
                    const auto payload = proto.binary->container == Container::Item ? ReadItemProto(bytes, proto.binary->key) : ReadMobProto(bytes, proto.binary->key);
                    if (payload.stride == proto.binary->layout->size)
                        return name;
                }
                catch (const std::exception&)
                {
                }
            }
        }
    return fitting.front();
}

}

Workspace ResolveWorkspace(const std::filesystem::path& cwd, const std::filesystem::path& in,
    const std::optional<std::filesystem::path>& explicitConfig, const std::optional<std::string>& schemaArg)
{
    const auto exeDir = ExecutableDir();
    Workspace workspace;
    workspace.config = LoadLayeredConfig(ConfigLayers(UserProfileDir(), exeDir, cwd, in, explicitConfig));
    workspace.search = { cwd, in, exeDir };
    if (schemaArg)
        workspace.ref = *schemaArg;
    else if (!workspace.config.schemaRef.empty())
    {
        workspace.ref = workspace.config.schemaRef;
        if (!workspace.config.schemaBase.empty())
            workspace.search.baseDir = workspace.config.schemaBase;
    }
    else
    {
        // The embedded copy, even when a schemas folder nearby has a file with that name.
        workspace.ref = "builtin:" + std::string(kDefaultProfile);
        workspace.defaulted = true;
        if (const auto builtin = BuiltinByHeaders(in))
        {
            workspace.ref = "builtin:" + *builtin;
            workspace.detected = true;
        }
    }
    return workspace;
}

std::string ProfileReference(const ProfileId& id, const ProfileSearch& search, const std::filesystem::path& folder)
{
    std::error_code ec;
    try
    {
        const auto byName = ResolveProfile(id.name, search);
        if (byName.builtin == id.builtin && (id.builtin || std::filesystem::equivalent(byName.file, id.file, ec)))
            return id.name;
    }
    catch (const std::exception&)
    {
    }
    if (id.builtin)
        return "builtin:" + id.name;
    const auto relative = id.file.lexically_relative(folder);
    if (!relative.empty() && *relative.begin() != "..")
        return PathToUtf8(relative.generic_wstring());
    return PathToUtf8(id.file.generic_wstring());
}

std::optional<std::string> TextHeaderMismatch(const Proto& proto, const std::filesystem::path& dir)
{
    return TextFileHeaderMismatch(proto, dir / std::filesystem::path(std::u8string(proto.txtFile.begin(), proto.txtFile.end())));
}

std::optional<std::string> TextFileHeaderMismatch(const Proto& proto, const std::filesystem::path& file)
{
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec))
        return std::nullopt;
    const auto u8 = file.filename().u8string();
    const std::string name(u8.begin(), u8.end());
    const auto text = ReadFile(file);
    if (!text)
        return name + " cannot be read";
    auto line = std::string_view(*text).substr(0, text->find('\n'));
    if (line.starts_with("\xEF\xBB\xBF"))
        line.remove_prefix(3);
    std::vector<std::string_view> cells;
    for (std::size_t start = 0;;)
    {
        const auto tab = line.find('\t', start);
        cells.push_back(Trim(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start)));
        if (tab == std::string_view::npos)
            break;
        start = tab + 1;
    }
    std::vector<std::string_view> expected;
    for (const auto& column : proto.columns)
        if (column.InText())
            expected.push_back(column.label);
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        const auto actual = i < cells.size() ? cells[i] : std::string_view{};
        if (actual != expected[i])
            return name + ": column " + std::to_string(i + 1) + " is \"" + std::string(actual) + "\", the profile expects \"" + std::string(expected[i]) + "\"";
    }
    if (cells.size() > expected.size())
        return name + " has " + std::to_string(cells.size()) + " columns, the profile expects " + std::to_string(expected.size());
    return std::nullopt;
}

}
