#include "Profiles.h"

#include "Config.h"

#include <eterproto/File.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <system_error>

namespace eterproto::app {
namespace {

struct BuiltinProfile
{
    std::string_view name;
    const unsigned char* data;
    std::size_t size;
};

#include "ProfilesText.inc"

std::string Lower(std::string_view text)
{
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

const BuiltinProfile* FindBuiltin(std::string_view name)
{
    for (const auto& profile : kBuiltinProfiles)
        if (Lower(profile.name) == Lower(name))
            return &profile;
    return nullptr;
}

std::string Join(const std::set<std::string>& names)
{
    std::string text;
    for (const auto& name : names)
        text += (text.empty() ? "" : ", ") + name;
    return text;
}

std::string BuiltinNames()
{
    std::set<std::string> names;
    for (const auto& profile : kBuiltinProfiles)
        names.emplace(profile.name);
    return Join(names);
}

bool IsPath(std::string_view text)
{
    return text.find_first_of("/\\") != std::string_view::npos || Lower(text).ends_with(".json");
}

bool IsProfileFile(const std::filesystem::path& file)
{
    return Lower(PathToUtf8(file.extension())) == ".json" && Lower(PathToUtf8(file.filename())) != "eterproto.schema.json";
}

std::vector<std::filesystem::path> ProfileFiles(const std::filesystem::path& dir)
{
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec))
        return files;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
        if (entry.is_regular_file(ec) && IsProfileFile(entry.path()))
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    return files;
}

std::optional<std::filesystem::path> FindInDir(const std::filesystem::path& dir, std::string_view name)
{
    for (const auto& file : ProfileFiles(dir))
        if (Lower(PathToUtf8(file.stem())) == Lower(name))
            return file;
    return std::nullopt;
}

ProfileId FileId(const std::filesystem::path& file)
{
    std::error_code ec;
    auto absolute = std::filesystem::absolute(file, ec);
    return { PathToUtf8(file.stem()), ec ? file : absolute.lexically_normal(), false };
}

ProfileId BuiltinId(const BuiltinProfile& profile)
{
    return { std::string(profile.name), {}, true };
}

std::string Identity(const ProfileId& id)
{
    return id.builtin ? "builtin:" + Lower(id.name) : Lower(PathToUtf8(id.file));
}

// How a profile appears in messages: the built-in name or the file name.
std::string Display(const ProfileId& id)
{
    return id.builtin ? id.name : PathToUtf8(id.file.filename());
}

std::vector<std::filesystem::path> SearchDirs(const ProfileSearch& search)
{
    std::vector<std::filesystem::path> dirs;
    std::set<std::string> seen;
    for (const auto* const base : { &search.baseDir, &search.workspace, &search.exeDir })
    {
        if (base->empty())
            continue;
        auto dir = (*base / "schemas").lexically_normal();
        if (seen.insert(Lower(PathToUtf8(dir))).second)
            dirs.push_back(std::move(dir));
    }
    return dirs;
}

struct Lookup
{
    std::vector<std::filesystem::path> dirs;
    std::filesystem::path pathBase;
    bool builtinsOnly = false;
    const ProfileId* skip = nullptr; // the referring profile: a file may extend the built-in it shadows
};

std::string KnownNames(const Lookup& lookup)
{
    std::set<std::string> names;
    for (const auto& profile : kBuiltinProfiles)
        names.emplace(profile.name);
    if (!lookup.builtinsOnly)
        for (const auto& dir : lookup.dirs)
            for (const auto& file : ProfileFiles(dir))
                names.insert(PathToUtf8(file.stem()));
    return Join(names);
}

ProfileId Find(std::string_view ref, const Lookup& lookup)
{
    if (ref.starts_with("builtin:"))
    {
        const auto name = ref.substr(8);
        if (const auto* const profile = FindBuiltin(name))
            return BuiltinId(*profile);
        throw ProfileError("no built-in profile \"" + std::string(name) + "\" (built-in: " + BuiltinNames() + ")");
    }
    if (IsPath(ref))
    {
        if (lookup.builtinsOnly)
            throw ProfileError("a built-in profile can only extend a built-in profile, not \"" + std::string(ref) + "\"");
        auto file = PathFromUtf8(std::string(ref));
        if (file.is_relative())
            file = lookup.pathBase / file;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec))
            throw SchemaReadError("cannot read " + PathToUtf8(file));
        return FileId(file);
    }

    const auto skip = lookup.skip ? Identity(*lookup.skip) : std::string{};
    if (!lookup.builtinsOnly)
        for (const auto& dir : lookup.dirs)
            if (const auto file = FindInDir(dir, ref))
                if (auto id = FileId(*file); Identity(id) != skip)
                    return id;
    if (const auto* const profile = FindBuiltin(ref))
        if (auto id = BuiltinId(*profile); Identity(id) != skip)
            return id;
    throw ProfileError("unknown profile \"" + std::string(ref) + "\" (known: " + KnownNames(lookup) + ")");
}

Json ReadDocument(const ProfileId& id)
{
    std::string text;
    if (id.builtin)
    {
        const auto* const profile = FindBuiltin(id.name);
        text.assign(reinterpret_cast<const char*>(profile->data), profile->size);
    }
    else if (auto content = ReadFile(id.file))
        text = std::move(*content);
    else
        throw ProfileError("cannot read " + PathToUtf8(id.file));
    try
    {
        return Json::Parse(text);
    }
    catch (const JsonError& error)
    {
        throw SchemaError(Display(id) + ": " + error.what());
    }
}

LoadedProfile LoadChain(const ProfileId& id, const ProfileSearch& search, std::vector<ProfileId>& visiting)
{
    for (std::size_t i = 0; i < visiting.size(); ++i)
    {
        if (Identity(visiting[i]) != Identity(id))
            continue;
        std::string cycle;
        for (std::size_t k = i; k < visiting.size(); ++k)
            cycle += visiting[k].name + " -> ";
        throw ProfileError("profile extends cycle: " + cycle + id.name);
    }
    visiting.push_back(id);

    LoadedProfile result;
    result.id = id;
    result.chain.push_back(id);
    result.document = ReadDocument(id);
    if (const auto* const extends = result.document.Find("extends"))
    {
        if (!extends->IsString())
            throw SchemaError(Display(id) + ": extends: expected a profile name or path");
        Lookup lookup;
        lookup.skip = &id;
        if (id.builtin)
            lookup.builtinsOnly = true;
        else
        {
            lookup.pathBase = id.file.parent_path();
            lookup.dirs.push_back(lookup.pathBase);
            for (auto& dir : SearchDirs(search))
                lookup.dirs.push_back(std::move(dir));
        }
        ProfileId baseId;
        try
        {
            baseId = Find(extends->String(), lookup);
        }
        catch (const ProfileError& error)
        {
            throw ProfileError(Display(id) + ": extends: " + error.what());
        }
        auto base = LoadChain(baseId, search, visiting);
        result.document = Json::Merge(base.document, Json::Merge(result.document, Json::Parse(R"({"extends": null})")));
        result.chain.insert(result.chain.end(), base.chain.begin(), base.chain.end());
    }
    if (const auto* const description = result.document.Find("description"); description && description->IsString())
        result.description = description->String();
    visiting.pop_back();
    return result;
}

}

std::string ProfileId::Label() const
{
    return builtin ? name : PathToUtf8(file);
}

ProfileId ResolveProfile(std::string_view nameOrPath, const ProfileSearch& search)
{
    Lookup lookup;
    lookup.dirs = SearchDirs(search);
    lookup.pathBase = search.baseDir;
    return Find(nameOrPath, lookup);
}

LoadedProfile LoadProfile(std::string_view nameOrPath, const ProfileSearch& search)
{
    std::vector<ProfileId> visiting;
    return LoadChain(ResolveProfile(nameOrPath, search), search, visiting);
}

Schema LoadProfileSchema(std::string_view nameOrPath, const ProfileSearch& search, LoadedProfile* info)
{
    auto loaded = LoadProfile(nameOrPath, search);
    std::string label = Display(loaded.chain.front());
    if (loaded.chain.size() > 1)
    {
        label += " (extends ";
        for (std::size_t i = 1; i < loaded.chain.size(); ++i)
            label += (i > 1 ? ", " : "") + Display(loaded.chain[i]);
        label += ")";
    }
    try
    {
        auto schema = Schema::Load(loaded.document);
        if (info)
            *info = std::move(loaded);
        return schema;
    }
    catch (const SchemaError& error)
    {
        throw SchemaError(label + ": " + error.what());
    }
}

std::string ProfileDisplayName(const ProfileListing& listing)
{
    return listing.label.empty() ? listing.id.name : listing.id.name + " (" + listing.label + ")";
}

std::vector<ProfileListing> ListProfiles(const ProfileSearch& search)
{
    std::vector<ProfileListing> list;
    std::set<std::string> seen;
    const auto add = [&](ProfileId id, const std::function<Json()>& read) {
        ProfileListing listing;
        listing.shadowed = !seen.insert(Lower(id.name)).second;
        try
        {
            const auto document = read();
            if (const auto* const description = document.Find("description"); description && description->IsString())
                listing.description = description->String();
            if (const auto* const label = document.Find("label"); label && label->IsString())
                listing.label = label->String();
        }
        catch (const std::exception& error)
        {
            listing.description = std::string("(cannot read: ") + error.what() + ")";
        }
        // The whole chain is loaded: the structs usually come from the profile it extends.
        try
        {
            const auto schema = LoadProfileSchema(id.builtin ? "builtin:" + id.name : PathToUtf8(id.file), search);
            for (const auto& proto : schema.Protos())
                if (proto.binary && proto.binary->layout)
                    listing.structs += (listing.structs.empty() ? "" : ", ") + proto.name + " r" + std::to_string(proto.binary->layout->size);
        }
        catch (const std::exception&)
        {
        }
        listing.id = std::move(id);
        list.push_back(std::move(listing));
    };
    for (const auto& dir : SearchDirs(search))
        for (const auto& file : ProfileFiles(dir))
        {
            auto id = FileId(file);
            add(id, [id] { return ReadDocument(id); });
        }
    for (const auto& profile : kBuiltinProfiles)
    {
        auto id = BuiltinId(profile);
        add(id, [id] { return ReadDocument(id); });
    }
    return list;
}

}
