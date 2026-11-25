#include "ProtoFiles.h"
#include "Config.h"
#include "Workspace.h"

#include <eterproto/File.h>
#include <eterproto/ProtoFile.h>
#include <eterproto/Schema.h>
#include <eterproto/Text.h>
#include <eterproto/Tsv.h>

#include <algorithm>
#include <fstream>
#include <span>

namespace eterproto::app {
namespace {

std::string Lower(std::string text)
{
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}

std::uint32_t FirstWord(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    unsigned char bytes[4] = {};
    if (!in.read(reinterpret_cast<char*>(bytes), 4))
        return 0;
    return static_cast<std::uint32_t>(bytes[0]) | static_cast<std::uint32_t>(bytes[1]) << 8 | static_cast<std::uint32_t>(bytes[2]) << 16
        | static_cast<std::uint32_t>(bytes[3]) << 24;
}

}

ProtoFileInfo IdentifyProtoFile(const std::filesystem::path& path)
{
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec))
        return { ProtoFileKind::Folder, {} };
    if (!std::filesystem::is_regular_file(path, ec))
        return {};
    const auto word = FirstWord(path);
    if (word == kItemFourCC)
        return { ProtoFileKind::Binary, "item" };
    if (word == kMobFourCC)
        return { ProtoFileKind::Binary, "mob" };
    // The first line's cells: the header of a proto txt or of a names file (or a names line when it has none).
    std::ifstream in(path, std::ios::binary);
    std::string line(64 * 1024, '\0');
    in.read(line.data(), static_cast<std::streamsize>(line.size()));
    line.resize(static_cast<std::size_t>(in.gcount()));
    line.resize(std::min(line.size(), line.find('\n')));
    const auto first = TsvTable::Parse(line);
    std::size_t cells = 0;
    if (first.RowCount() > 0)
        for (const auto cell : first.Row(0))
            cells += !Trim(cell).empty();
    const auto kind = cells >= 3 ? ProtoFileKind::Text : cells == 2 ? ProtoFileKind::Names : ProtoFileKind::Unknown;
    if (kind == ProtoFileKind::Unknown)
        return {};
    const auto name = Lower(PathToUtf8(path.filename()));
    return { kind, name.find("item") != std::string::npos ? "item" : name.find("mob") != std::string::npos ? "mob" : "" };
}

const Proto* ProtoOfText(const Schema& schema, const std::filesystem::path& file, const std::string& guess)
{
    if (const auto* const proto = schema.FindProto(guess); proto && !guess.empty())
        return proto;
    for (const auto& proto : schema.Protos())
        if (!TextFileHeaderMismatch(proto, file))
            return &proto;
    return nullptr;
}

std::filesystem::path NamesFileFor(const std::filesystem::path& txt, const Proto& proto)
{
    const auto dir = txt.parent_path();
    auto name = PathToUtf8(txt.filename());
    const auto lower = Lower(name);
    if (lower != Lower(proto.txtFile))
        if (const auto at = lower.find("proto"); at != std::string::npos)
        {
            name.replace(at, 5, "names");
            std::error_code ec;
            if (std::filesystem::is_regular_file(dir / PathFromUtf8(name), ec))
                return dir / PathFromUtf8(name);
        }
    return dir / PathFromUtf8(proto.namesFile);
}

std::optional<BinaryProfile> PickBinaryProfile(const std::filesystem::path& file, const std::string& proto, const std::string& preferred,
    const ProfileSearch& search)
{
    const auto content = ReadFile(file);
    if (!content)
        throw std::runtime_error("cannot read " + PathToUtf8(file));
    const auto bytes = std::as_bytes(std::span(*content));

    // The record size as the profile's keys decode it, nullopt when they can't.
    const auto strideOf = [&](const Proto& p) -> std::optional<std::uint32_t> {
        if (!p.binary)
            return std::nullopt;
        try
        {
            const auto payload = p.binary->container == Container::Item ? ReadItemProto(bytes, p.binary->key) : ReadMobProto(bytes, p.binary->key);
            return payload.stride;
        }
        catch (const std::exception&)
        {
            return std::nullopt;
        }
    };
    struct Candidate
    {
        std::string ref;
        std::optional<std::uint32_t> stride;
        bool reads = false;
        bool writes = false;   // its own layout has the file's record size
    };
    const auto examine = [&](const std::string& ref) -> std::optional<Candidate> {
        try
        {
            const auto schema = LoadProfileSchema(ref, search);
            const auto* const p = schema.FindProto(proto);
            if (!p || !p->binary)
                return std::nullopt;
            Candidate candidate{ ref, strideOf(*p), false, false };
            if (!candidate.stride)
                return std::nullopt;
            const auto readable = p->binary->Readable();
            candidate.reads = std::any_of(readable.begin(), readable.end(), [&](const Layout* layout) { return layout->size == *candidate.stride; });
            candidate.writes = p->binary->layout->size == *candidate.stride;
            return candidate;
        }
        catch (const std::exception&)
        {
            return std::nullopt;
        }
    };

    // A folder still naming a profile that is gone opens with another one; say so instead of skipping it quietly.
    std::string note;
    if (!preferred.empty())
    {
        try
        {
            ResolveProfile(preferred, search);
        }
        catch (const ProfileError& error)
        {
            note = error.what();
        }
        if (const auto candidate = examine(preferred); candidate && candidate->reads)
            return BinaryProfile{ candidate->ref, *candidate->stride, note };
    }

    std::vector<Candidate> candidates;
    for (const auto& listing : ListProfiles(search))
    {
        if (listing.shadowed)
            continue;
        const auto ref = listing.id.builtin ? "builtin:" + listing.id.name : PathToUtf8(listing.id.file);
        if (const auto candidate = examine(ref))
            candidates.push_back(*candidate);
    }
    for (const auto pass : { 0, 1 })
        for (const auto& candidate : candidates)
            if ((pass == 0 && candidate.writes) || (pass == 1 && candidate.reads))
                return BinaryProfile{ candidate.ref, *candidate.stride, note };
    return std::nullopt;
}

}
